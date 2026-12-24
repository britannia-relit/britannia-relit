// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "gbuffer.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace relit {
	// Joined mountain art is flagged bare even on its snowy sections.
	// Keep loose boulders, snow on the ground and cave doors independent.
	inline bool mountain_pixel(uint32 g) {
		const int mat = (g >> 24) & 15;
		return ((g >> 16) & (Gbuf::Bare | Gbuf::Actor | Gbuf::Door | Gbuf::Ground | Gbuf::Unlit)) == Gbuf::Bare
			   && (mat == Gbuf::Stone || mat == Gbuf::Snow);
	}

	// A strip of cavern ceiling can show through the joint between two
	// caps. Only bridge one or two texels bounded by rock on both sides.
	inline bool cave_top(uint32 g) {
		return ((g >> 16) & 0xfff) == (Gbuf::Cave << 8);
	}

	inline int mountain_joint(const uint32* p, int step, int before, int after) {
		if (!before || !after) {
			return 0;
		}
		if (mountain_pixel(p[-step]) && (mountain_pixel(p[step])
				|| (after >= 2 && cave_top(p[step]) && mountain_pixel(p[2 * step])))) {
			return -step;
		}
		if (before >= 2 && mountain_pixel(p[step]) && cave_top(p[-step]) && mountain_pixel(p[-2 * step])) {
			return step;
		}
		return 0;
	}

	// Build one surface across sprite boundaries. The lighting and shadow
	// passes still use their original boxes. Only RGB-D sees the slope.
	class MountainDepth {
		static constexpr uint32 rock = 1u << 16, snow = 1u << 17, land = 1u << 18;
		struct Coverage {
			int total, white;
		};
		std::vector<Coverage> sums;
		std::vector<uint32> samples, last;
		std::vector<uint16> limit;
		std::vector<uint8> height;
		int previous_width = 0, shoulder = 8, summit = 44;
		unsigned tick = 0;

		static float ease(float t) {
			t = std::clamp(t, 0.f, 1.f);
			return t * t * (3.f - 2.f * t);
		}

		void rebuild(int w, int h) {
			// A pixel of exposed terrain limits how fast the slope can
			// rise away from it. Carry the land elevation in the bound
			// itself, so ties between uneven banks cannot form a step.
			// The border and foreground objects impose no height limit.
			const int stride = w + 2;
			limit.assign(stride * (h + 2), 4096);
			sums.resize(stride * (h + 1));
			std::fill_n(sums.begin(), stride, Coverage{});
			for (int y = 0; y < h; ++y) {
				Coverage row{};
				const int start = (y + 1) * stride;
				sums[start] = {};
				for (int x = 0; x < w; ++x) {
					const int p = start + x + 1;
					const auto k = samples[y * w + x];
					row.total += (k & rock) != 0;
					row.white += (k & snow) != 0;
					sums[p] = {row.total + sums[p - stride].total, row.white + sums[p - stride].white};
					if (k & land) {
						limit[p] = (k & 255) * 8;
					} else {
						limit[p] = std::min({4096, limit[p - 1] + 8, limit[p - stride] + 8,
											 limit[p - stride - 1] + 11, limit[p - stride + 1] + 11});
					}
				}
			}
			height.resize(w * h);
			for (int y = h - 1; y >= 0; --y) {
				// Snow painted on a lip also raises the rock below it.
				// A neighbourhood of the whole range ignores isolated flecks.
				const auto* above = sums.data() + std::max(0, y - 28) * stride;
				const auto* below = sums.data() + std::min(h, y + 17) * stride;
				for (int x = w - 1; x >= 0; --x) {
					const int p = (y + 1) * stride + x + 1;
					const int i = y * w + x;
					const auto k = samples[i];
					if (k & land) {
						continue;
					}
					const int bound = std::min({int(limit[p]), limit[p + 1] + 8, limit[p + stride] + 8,
												limit[p + stride - 1] + 11, limit[p + stride + 1] + 11});
					limit[p] = bound;
					if (!(k & rock)) {
						continue;
					}
					const float z = k & 255;
					const float incline = std::max(0.f, bound * .125f - 1.f);
					const float level = z + shoulder;
					const float bend = std::max(0.f, 1.f - std::abs(incline - level) / 18.f);
					float surface = std::min(incline, level) - 4.5f * bend * bend;
					const float high = ease((incline - z + 6.f) / 48.f);
					if (high > 0 && summit) {
						const int l = std::max(0, x - 28), r = std::min(w, x + 17);
						const int area = below[r].total - below[l].total - above[r].total + above[l].total;
						const int cap = below[r].white - below[l].white - above[r].white + above[l].white;
						surface += summit * high * ease((float(cap) / area - .10f) / .78f);
					}
					// Fade the stone grain out at the grass, preserving contact.
					const float grain = (int((k >> 8) & 255) - 128) * .026f;
					surface += grain * ease((incline - z + 20.f) / 22.f);
					height[i] = uint8(std::clamp(int(std::lround(surface)), 0, 255));
				}
			}
		}

	public:
		void tune(const char* path) {
			if (!path || tick++ % 15) {
				return;
			}
			if (auto* file = std::fopen(path, "r")) {
				int lower, upper;
				char extra;
				if (std::fscanf(file, "%4d %4d %c", &lower, &upper, &extra) == 2 && lower >= 0 && lower <= 14
					&& upper >= 0 && upper <= 48 && (lower != shoulder || upper != summit)) {
					shoulder = lower;
					summit = upper;
					previous_width = 0;
				}
				std::fclose(file);
			}
		}

		void apply(uint8* fx, const uint32* scene, const uint8* pixels, const uint8* palette, int pitch, int w, int h) {
			samples.resize(w * h);
			for (int y = 0; y < h; ++y) {
				for (int x = 0; x < w; ++x) {
					int p = y * pitch + x;
					if (cave_top(scene[p])) {
						const int offset = mountain_joint(scene + p, pitch, y, h - 1 - y);
						p += offset ? offset : mountain_joint(scene + p, 1, x, w - 1 - x);
					}
					const auto g = scene[p];
					const int mat = (g >> 24) & 15;
					uint32 key = 0;
					if (mountain_pixel(g)) {
						const auto* c = palette + 3 * pixels[p];
						const int lum = (c[0] + 2 * c[1] + c[2]) / 4;
						key = rock | (mat == Gbuf::Snow ? snow : 0u) | (lum << 8) | (g & 255);
					} else if ((g & (Gbuf::Ground << 16)) || mat == Gbuf::Water) {
						// Match the exported soil, including raised turf and paving.
						key = land | std::max(int(g & 255), int(fx[4 * (y * w + x) + 2]));
					}
					samples[y * w + x] = key;
				}
			}
			if (w != previous_width || samples != last) {
				rebuild(w, h);
				previous_width = w;
				samples.swap(last);
			}
			for (int i = 0; i < w * h; ++i) {
				if (last[i] & rock) {
					fx[4 * i + 2] = height[i];
					fx[4 * i + 3] = 255;    // Absolute height, including zero at the foot.
				}
			}
		}
	};
}    // namespace relit
