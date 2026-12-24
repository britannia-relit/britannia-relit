// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "scenery-depth.h"
#include <algorithm>
#include <cmath>

namespace relit {
	// Material response in game pixels before taking surface gradients.
	// Use the original day palette, independent of torches, weather or fades.
	inline float surface_rise(Relief kind, const uint8* c) {
		const float lum = (.30f * c[0] + .59f * c[1] + .11f * c[2]) / 255.f;
		const int range = std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]});
		const bool brass = c[0] > 120 && c[1] > 80 && c[2] < c[1] / 2;
		const float metal = range < 10 ? .38f * std::clamp((lum - .12f) * 8.f, 0.f, 1.f) : brass ? .45f : 0.f;
		switch (kind) {
		case Relief::Wall: {
			// Grey infill and pale plaster sit behind the warm beams.
			// Keep red brick courses together instead of raising highlights.
			const float wood = std::clamp((c[0] - c[2] - 22.f) / 22.f, 0.f, 1.f);
			return 1.65f * std::min(lum, .62f) + wood * .44f + .29f * std::clamp((lum - .14f) * 6.f, 0.f, 1.f);
		}
		case Relief::Fortress:
		case Relief::Pillar:
			// Compress the bright stone faces and deepen dark mortar.
			return 1.45f * lum + .72f * std::clamp((lum - .17f) * 5.f, 0.f, 1.f);
		case Relief::Window:
			// Saturated panes and pale reflections are behind the leading.
			// Translucency-table pixels never participate in the map.
			return (range > 68 || lum > .75f) ? .06f : .52f + 1.45f * lum;
		case Relief::Shutter:
		case Relief::Crate:
			// Deep slots between the slats, with flatter board faces.
			return 1.52f * std::min(lum, .62f) + .42f * std::clamp((lum - .08f) * 7.f, 0.f, 1.f) + metal;
		case Relief::Fence:
			// Thin rails have exposed edges on both sides. Keep the
			// grain shallow so the edge roll remains visible.
			return 1.65f * std::min(lum, .72f) + .5f * metal;
		case Relief::BridgeRail:
			// Boards along the span with a slight lip around iron studs.
			return 1.85f * std::min(lum, .72f) + .72f * metal;
		case Relief::Barrel:
			return 1.15f * std::min(lum, .8f) + (range < 10 ? metal : 0.f);
		case Relief::Marble:
			return 1.20f * lum;
		default:
			return std::min(lum, .62f) * 2.45f + metal;
		}
	}

	// A barrel's circular top projects toward the upper left. Down the
	// staves the front normal turns continuously around the diagonal axis.
	inline uint16 barrel_normal(int x, int y, int w, int h, int nominal, bool open, float du, float dv) {
		const float radius = std::max(2.f, .5f * (std::min(w, h) - nominal));
		const float u = (x - .5f * (w - nominal - 1)) / radius;
		const float v = (y - .5f * (h - nominal - 1)) / radius;
		const float r = std::sqrt(u * u + v * v);
		if (r < .95f) {
			const float lip = std::clamp((r - .60f) * 2.6f, 0.f, .85f) * (open ? -1.f : 1.f);
			return uint16(Gbuf::pack_normal(u * lip + .38f * du, v * lip + .38f * dv, 1.f));
		}
		const float across = std::clamp(.7071f * (u - v), -.99f, .99f);
		const float front = std::sqrt(1.f - across * across);
		const float along = .5f * (u + v) - .7071f * front;
		const float bend = .24f * std::clamp(1.f - 2.f * along * radius / nominal, 0.f, 1.f);
		const float rib = .30f * (du - dv);
		return uint16(Gbuf::pack_normal(front + across + rib, front - across - rib, std::max(0.f, bend - .45f * (du + dv))));
	}

	inline int surface_normals(
			uint16* out, uint8* heights, const uint8* pixels, int stride, int w, int h, int left, int above, int nominal,
			int first, const uint8* palette, Relief kind, int frame) {
		if (!palette) {
			return 0;
		}
		float rise[256];
		for (int i = 0; i < 256; ++i) {
			rise[i] = surface_rise(kind, palette + 3 * i);
		}
		const bool joined = kind == Relief::Wall || kind == Relief::Fortress || kind == Relief::Marble || kind == Relief::BridgeRail;
		const bool window = kind == Relief::Window;
		// In this projection one step down moves both screen coordinates
		// by one. The cross-grain direction depends on the visible face.
		int opaque = 0;
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				const int ink = pixels[y * stride + x];
				if (ink >= first) {
					continue;
				}
				++opaque;
				const int east = left + 1 - x, south = above + 1 - y;
				const int z = std::min({nominal, east, south});
				// Keep the cached mask usable by height queries too. The span
				// writer preserves the original surface and its exact thickness.
				heights[y * w + x] = uint8(std::clamp(z, 0, 255));
				const bool top = z == nominal;
				const bool side = !top && east <= south;
				const float centre = rise[ink];
				auto sample = [&](int dx, int dy) {
					const int u = x + dx, v = y + dy;
					if (u < 0 || u >= w || v < 0 || v >= h || pixels[v * stride + u] >= first) {
						// Repeat the edge across a wall seam. Openwork rolls
						// toward the gap without sampling the scenery behind it.
						return joined ? centre : window ? .06f : centre - .36f;
					}
					const int ex = east - dx, sy = south - dy;
					const bool cap = nominal <= std::min(ex, sy);
					if (kind != Relief::Barrel && (cap != top || (!top && (ex <= sy) != side))) {
						return centre;
					}
					return rise[pixels[v * stride + u]];
				};
				auto slope = [&](int dx, int dy) {
					const float inner = sample(-dx, -dy) - sample(dx, dy);
					const float outer = sample(-2 * dx, -2 * dy) - sample(2 * dx, 2 * dy);
					const float gradient = joined ? .36f * inner + .19f * outer : .48f * inner + .13f * outer;
					const float limit = kind == Relief::Fortress ? .72f : .62f;
					return std::clamp(gradient, -limit, limit);
				};
				if (kind == Relief::Barrel) {
					out[y * w + x] = barrel_normal(x, y, w, h, std::max(1, nominal), frame & 1, slope(1, 0), slope(0, 1));
					continue;
				}
				// Blend into the existing soft bevel along the top and the
				// exposed end. The normal plane represents the upper hemisphere.
				auto bevel = [z, kind](int d) {
					const float falloff = kind == Relief::Fortress ? .29f : kind == Relief::Pillar ? .20f : .4f;
					const float f = std::max(0.f, 1.f - falloff * float(d - z));
					return f * f;
				};
				float nx = bevel(east), ny = bevel(south), nz = bevel(nominal);
				if (top) {
					if (kind == Relief::Marble) {
						nx = ny = 0.f;
					}
					nx += slope(1, 0);
					ny += slope(0, 1);
				} else {
					if (side) {
						ny += slope(0, 1);
					} else {
						nx += slope(1, 0);
					}
					nz += std::max(0.f, .10f - slope(1, 1));
				}
				out[y * w + x] = uint16(Gbuf::pack_normal(nx, ny, nz));
			}
		}
		return opaque;
	}
}
