#pragma once
#include "gbuffer.h"
#include "crown.h"
#include <vector>
#include <cmath>
#include <algorithm>
#include <cstdint>

#include "armour-depth.h"
#include "fire-depth.h"
#include "furniture-depth.h"
#include "remains-depth.h"
#include "natural-depth.h"
#include "prop-depth.h"
#include "surface-normal.h"
#include "vehicle-depth.h"
#include "weapon-depth.h"

namespace relit {
	// The wisp animation bobs by changing its hot spot. Infer the altitude
	// from that offset rather than the two-lift collision height.
	inline float wisp_height(int w, int h, int left, int above) {
		return std::max(9.f, .5f * (left + above) - .25f * (w + h));
	}

	// Heights are relative to the pose's own ground, so a moving or flying
	// actor can reuse a map across tiles, lifts, partial repaints and scrolling.
	struct CreatureDepth {
		int                 w = 0, h = 0;
		std::vector<uint8>  height;
		std::vector<uint16> normals;
		int                 opaque = 0, peak = 0;
		bool                normals_only = false;
		bool                cave = false;
		bool                sculpted = false;
		float               shadow_x = 0, shadow_y = 0;
		bool                mounted = false, thin = false;
		Relief              support_kind = Relief::None;
		// Relative to the sprite hot spot. The lit part of a candle
		// or lantern can be several lifts above its collision box.
		float               light_x = 0, light_y = 0, light_z = 0;
		std::vector<uint8>  luminous;

		void locate_light(const uint8* pixels, int stride, int left, int above, const uint8* palette) {
			// A stable daylight palette keeps the source in place through
			// fades and flicker. Restrict the search to the upper fixture.
			const int threshold = std::max(0, peak - std::max(3, peak / 3));
			float weight = 0;
			luminous.resize(w * h);
			for (int y = 0; y < h; ++y) {
				for (int x = 0; x < w; ++x) {
					const int i = y * w + x;
					if (!normals[i] || height[i] < threshold) {
						continue;
					}
					const auto* c = palette + 3 * pixels[y * stride + x];
					const float bright = std::max({c[0], c[1], c[2]}) / 255.f;
					const float k = bright * bright * bright;
					luminous[i] = bright >= .52f;
					light_x += (x - left + .5f) * k;
					light_y += (y - above + .5f) * k;
					light_z += height[i] * k;
					weight += k;
				}
			}
			if (weight > 0) {
				light_x /= weight;
				light_y /= weight;
				light_z /= weight;
			}
			if (std::none_of(luminous.begin(), luminous.end(), [](uint8 v) { return v != 0; })) {
				luminous.clear();
			}
		}

		void build(
				const uint8* pixels, int stride, int width, int rows, int left, int above, int footprint_x, int footprint_y,
				int nominal, Relief relief = Relief::None, int first = 255, int frame = 0, const uint8* palette = nullptr,
				int joins = 0) {
			w      = width;
			h      = rows;
			opaque = peak = 0;
			mounted = relief == Relief::Picture || relief == Relief::Harp
					  || relief == Relief::TrophySouth || relief == Relief::TrophyEast;
			support_kind = mounted || relief == Relief::StandingTrophy ? relief : Relief::None;
			thin = mounted || relief == Relief::Fixture || relief == Relief::Vessel || relief == Relief::ParrotStand
				   || thin_vehicle_part(relief);
			light_x = light_y = light_z = 0;
			luminous.clear();
			height.assign(w * h, 0);
			normals.assign(w * h, 0);
			normals_only = surface_profile(relief);
			cave = relief == Relief::CaveRock;
			sculpted = sculpted_profile(relief);
			if (normals_only) {
				opaque = surface_normals(
						normals.data(), height.data(), pixels, stride, w, h, left, above, nominal, first, palette, relief, frame);
				if (opaque) {
					peak = *std::max_element(height.begin(), height.end());
				}
				return;
			}
			// Chamfer distance to transparent space measures local thickness.
			// Include a transparent border around even tightly cropped poses.
			const int          pitch = w + 2;
			std::vector<float> d(pitch * (h + 2), 0.f);
			for (int y = 0; y < h; y++) {
				for (int x = 0; x < w; x++) {
					int p = (y + 1) * pitch + x + 1;
					if (pixels[stride * y + x] >= first) {
						continue;
					}
					++opaque;
					d[p] = std::min({d[p - 1] + 1.f, d[p - pitch] + 1.f, d[p - pitch - 1] + 1.4142f, d[p - pitch + 1] + 1.4142f});
				}
			}
			for (int y = h; y > 0; y--) {
				for (int x = w; x > 0; x--) {
					int p = y * pitch + x;
					d[p]  = std::min(
							{d[p], d[p + 1] + 1.f, d[p + pitch] + 1.f, d[p + pitch - 1] + 1.4142f, d[p + pitch + 1] + 1.4142f});
				}
			}
			// Prone figures and stones rise locally from the ground in
			// every direction. Smooth the distance field before curving it
			// to avoid a ridge along the centre of each arm, leg or rock.
			std::vector<float> z(d.size());
			const bool         tree = relief == Relief::Crown || relief == Relief::Pine || relief == Relief::Bough;
			if (tree) {
				crown_map(d, w, h, left, above, relief == Relief::Pine, z, normals, relief == Relief::Bough);
			} else if (relief >= Relief::CaveRock && relief <= Relief::Pumpkin) {
				if (!natural_depth(pixels, stride, w, h, left, above, relief, frame, palette, d, z, nominal, joins)) {
					opaque = 0;
					return;
				}
			} else if (relief >= Relief::Ferryman && relief <= Relief::Bellows) {
				prop_depth(pixels, stride, w, h, left, above, relief, frame, palette, d, z);
			} else if (weapon_relief(relief)) {
				weapon_depth(pixels, stride, w, h, relief, frame, palette, d, z);
			} else if (relief >= Relief::Shield && relief <= Relief::Gorget) {
				armour_depth(pixels, stride, w, h, relief, frame, palette, d, z);
			} else if (relief >= Relief::Campfire && relief <= Relief::BurningUrn) {
				fire_depth(w, h, left, above, relief, frame, d, z);
			} else if (relief >= Relief::SmallSkull && relief <= Relief::Scrap) {
				remains_depth(pixels, stride, w, h, relief, frame, palette, d, z);
			} else if (relief >= Relief::Mast && relief <= Relief::WagonRoof) {
				vehicle_depth(pixels, stride, w, h, left, above, relief, frame, palette, d, z, nominal);
			} else if (relief >= Relief::Step && relief <= Relief::Carpet) {
				furniture_depth(pixels, stride, w, h, left, above, relief, frame, palette, d, z, nominal);
			} else if (scenery_name(relief)) {
				scenery_depth(pixels, stride, w, h, left, above, relief, frame, palette, d, z, nominal);
			} else if (relief == Relief::Cyclops) {
				// The five-lift collision box undershoots the head and shoulders.
				// Project up along (-1,-1) from the midpoint of the planted toes,
				// seven pixels above the hot spot in the stock walking frames.
				// Keep this independent of padding, stride and reflection.
				constexpr float foot = 7.f;
				for (int y = 0; y < h; ++y) {
					for (int x = 0; x < w; ++x) {
						const int p = (y + 1) * pitch + x + 1;
						if (!d[p]) {
							continue;
						}
						const float rise = .5f * (left - x + above - y);
						const float up   = std::max(0.f, rise - foot);
						// Round the surface without tracing every pixel stair on
						// the silhouette. Ease the extra thickness out at the feet.
						const float core = .5f * d[p] + .125f * (d[p - 1] + d[p + 1] + d[p - pitch] + d[p + pitch]);
						const float t    = std::min(1.f, up / 13.f);
						const float skin = 8.f * (1.f - std::exp(-core / 5.f));
						z[p]             = std::min(44.f, up + skin * t * t * (3.f - 2.f * t));
					}
				}
			} else if (relief == Relief::Wisp) {
				const float mid    = wisp_height(w, h, left, above);
				const float radius = std::min(4.f, .5f * std::min(w, h));
				for (int y = 0; y < h; ++y) {
					for (int x = 0; x < w; ++x) {
						const int p = (y + 1) * pitch + x + 1;
						if (!d[p]) {
							continue;
						}
						const float dx = x + .5f - .5f * w, dy = y + .5f - .5f * h;
						// Front of the orb and the taper of the extended rays
						// on the star-shaped frame. The rim floats with the core.
						const float shell = std::sqrt(std::max(0.f, radius * radius - dx * dx - dy * dy));
						z[p]              = mid - .32f * (dx + dy) + 1.2f * shell;
					}
				}
			} else if (relief == Relief::Alligator) {
				// The long axis is on the ground, including when a frame is
				// reflected. Local thickness separates the back from the legs,
				// toes, jaws and tapering tail without lifting the whole pose.
				const float top    = std::clamp(.8f * nominal, 3.f, 8.f);
				float       weight = 0;
				shadow_x = shadow_y = 0;
				for (int y = 0; y < h; y++) {
					for (int x = 0; x < w; x++) {
						const int p = (y + 1) * pitch + x + 1;
						if (!d[p]) {
							continue;
						}
						const float width = (4 * d[p] + d[p - 1] + d[p + 1] + d[p - pitch] + d[p + pitch]) * .125f;
						const float t     = std::max(0.f, width - 1.15f);
						z[p]              = top * (1.f - std::exp(-.105f * t * t));
						// Centre the contact shadow under the torso, independent
						// of facing and the length of the tail in this pose.
						weight += z[p];
						shadow_x += (x - left + z[p]) * z[p];
						shadow_y += (y - above + z[p]) * z[p];
					}
				}
				if (weight > 0) {
					shadow_x /= weight;
					shadow_y /= weight;
				}
			} else if (relief == Relief::Reeds || relief == Relief::Weeds || relief == Relief::Pads) {
				// Upright stalks run up the projected diagonal. Measure the
				// actual root and tip of this frame, including reflected art.
				int foot = 0, tip = w + h;
				for (int y = 0; y < h; ++y) {
					for (int x = 0; x < w; ++x) {
						if (!d[(y + 1) * pitch + x + 1]) {
							continue;
						}
						foot = std::max(foot, x + y);
						tip  = std::min(tip, x + y);
					}
				}
				const float span = std::max(1, foot - tip);
				const float high = relief == Relief::Reeds ? std::min(32.f, .45f * span) : std::min(10.f, .31f * span);
				for (int y = 0; y < h; ++y) {
					for (int x = 0; x < w; ++x) {
						const int p = (y + 1) * pitch + x + 1;
						if (!d[p]) {
							continue;
						}
						const float arch = 1.f - std::exp(-.55f * (d[p] - .75f));
						const float t    = float(foot - x - y) / span;
						// Individual pads sit low on the pool. Leaves around a
						// stalk curve outward while the root stays at ground level.
						z[p] = relief == Relief::Pads ? 3.f * arch : high * t + 2.5f * arch * std::min(1.f, t * 5.f);
					}
				}
			} else if (relief != Relief::None) {
				const bool         rock   = relief == Relief::Stone;
				std::vector<float> smooth = d, tmp(d.size());
				const int          passes = rock ? std::clamp(std::min(w, h) / 4, 2, 12) : 2;
				for (int i = 0; i < passes; ++i) {
					for (int y = 1; y <= h; ++y) {
						for (int x = 1; x <= w; ++x) {
							const int p = y * pitch + x;
							tmp[p]      = .25f * (smooth[p - 1] + 2.f * smooth[p] + smooth[p + 1]);
						}
					}
					for (int y = 1; y <= h; ++y) {
						for (int x = 1; x <= w; ++x) {
							const int p = y * pitch + x;
							smooth[p]   = .25f * (tmp[p - pitch] + 2.f * tmp[p] + tmp[p + pitch]);
						}
					}
				}
				const float radius = std::max(1.f, *std::max_element(smooth.begin(), smooth.end()));
				const float high   = rock ? std::clamp(.65f * radius + .55f * nominal, 2.f, 23.f)
										  : std::clamp(1.42f * radius + 1.f, 2.f, 11.f);
				for (int y = 1; y <= h; ++y) {
					for (int x = 1; x <= w; ++x) {
						const int p = y * pitch + x;
						if (!d[p]) {
							continue;
						}
						float t = std::clamp((smooth[p] - .32f) / radius, 0.f, 1.f);
						// A broad crown for stones, softer local lobes for bodies.
						z[p] = high * t * (1.f + (rock ? .87f : .38f) * (1.f - t));
					}
				}
			} else {
				// The feet and tail of a broad pose extend across the ground.
				const float foot      = .25f * (footprint_x + footprint_y) - .5f;
				const float reach     = std::max(0.f, .5f * (left + above) - foot);
				const float body      = std::max(2.f, .78f * nominal + .22f * std::min(reach, nominal + 24.f));
				const float thickness = std::max(1.5f, body * .21f);
				for (int y = 0; y < h; y++) {
					for (int x = 0; x < w; x++) {
						const int p = (y + 1) * pitch + x + 1;
						if (!d[p]) {
							continue;
						}
						const float rise = .5f * (left - x + above - y);
						const float up   = std::max(0.f, rise - .80f * foot);
						// Smoothly approach the anatomical height. Thick areas bow
						// forward, thin legs and trailing tips stay close to the floor.
						const float t      = 1.f - std::exp(-1.32f * up / body);
						const float bulge  = 1.f - std::exp(-(d[p] - .45f) / thickness);
						const float ground = std::clamp((rise + 1.f) / (2.f + .30f * foot), 0.f, 1.f);
						z[p]               = ground * body * (.78f * t + (.27f + .21f * t) * bulge);
					}
				}
			}
			for (int y = 0; y < h; y++) {
				for (int x = 0; x < w; x++) {
					const int p = (y + 1) * pitch + x + 1;
					if (!d[p]) {
						continue;
					}
					const int value   = std::clamp(int(std::lround(z[p])), 0, 255);
					height[y * w + x] = uint8(value);
					peak              = std::max(peak, value);
				}
			}
			if (tree) {
				return;
			}
			// Differentiate only within the sprite. For screen coordinates
			// (X-Z,Y-Z) the cross product is (-zx,-zy,1+zx+zy).
			for (int y = 0; y < h; y++) {
				for (int x = 0; x < w; x++) {
					const int p = (y + 1) * pitch + x + 1;
					if (!d[p]) {
						continue;
					}
					auto slope = [&](int step) {
						float a = d[p - step] ? z[p - step] : z[p];
						float b = d[p + step] ? z[p + step] : z[p];
						return (b - a) * (mounted ? .46f : cave || thin ? .38f : relief == Relief::None ? .36f : .25f);
					};
					const float dx = slope(1), dy = slope(pitch);
					normals[y * w + x] = uint16(Gbuf::pack_normal(-dx, -dy, std::max(.32f, 1.f + dx + dy)));
				}
			}
			if (relief == Relief::Fixture && palette) {
				locate_light(pixels, stride, left, above, palette);
			}
		}
	};

	struct CreaturePose {
		const CreatureDepth* map = nullptr;
		int                  x = 0, y = 0;
		bool                 decal     = false;    // Colour only, conform to the visible surface.
		bool                 spectral  = false;    // Palette transforms belong to an actor's body.
		int                  part_lift = 0;        // Already included in a joined silhouette.

		bool stamp(const Gbuf_stamp& s, uint32* surface, uint32* normal, int sx, int sy, int count, const uint32* support = nullptr) const {
			if (!map || ((s.flags & Gbuf::Actor) && (s.material & Gbuf::Held))) {
				return false;
			}
			int col = sx - x, row = sy - y;
			if (col < 0 || row < 0 || row >= map->h || col + count > map->w) {
				return false;
			}
			const int start = row * map->w + col;
			if (map->cave) {
				// The original face and rear surface still control seepage and
				// shadow thickness. Never invert the span at a carved recess.
				for (int i = 0; i < count; ++i) {
					if (const auto n = map->normals[start + i]) {
						const int front = std::clamp(s.za + map->height[start + i], 0, 255);
						const int back = std::min(front, int((surface[i] >> 8) & 255));
						uint32 flags = surface[i] & 0xffff0000u;
						if (s.joined_east && s.joined_south && front < s.zb) {
							const auto side = s.xb - sx - i > s.yb - sy ? Gbuf::Face_east : Gbuf::Face_south;
							flags = (flags & ~(Gbuf::Face_mask << 16)) | (side << 16);
						}
						surface[i] = flags | front | (back << 8);
						normal[i] = (normal[i] & 0xffff0000u) | n;
					}
				}
				return true;
			}
			if (map->normals_only) {
				// Keep both depths, face, finish and glow. The shader already
				// recognizes doors. Mark the other mapped solid surfaces.
				const uint32 tag = (s.flags & Gbuf::Door) ? 0u : (uint32(Gbuf::Mapped) << 24);
				for (int i = 0; i < count; ++i) {
					if (const auto n = map->normals[start + i]) {
						surface[i] |= tag;
						normal[i] = (normal[i] & 0xffff0000u) | n;
					}
				}
				return true;
			}
			const int base  = std::max(0, s.za - part_lift);
			const uint32 tag = map->sculpted && (s.material & 15) == Gbuf::Solid ? uint32(Gbuf::Mapped) << 24 : 0u;
			for (int i = 0; i < count; i++) {
				if (map->sculpted && !map->normals[start + i]) {
					continue;
				}
				int dz     = map->height[start + i];
				int top    = base + dz;
				if (map->mounted && support) {
					const uint32 wall = support[i];
					const int face = (wall >> 16) & Gbuf::Face_mask;
					const int z = wall & 255;
					// Only attach to a nearby solid wall face. A free-standing
					// harp keeps its own grounding and the gaps between strings.
					if ((face == Gbuf::Face_east || face == Gbuf::Face_south)
						&& ((wall >> 24) & 15) == Gbuf::Solid && z >= base && std::abs(z - top) <= 6) {
						const bool trophy = map->support_kind == Relief::TrophySouth || map->support_kind == Relief::TrophyEast;
						top = trophy ? std::max(top, z + 1) : z + 1 + (top >= z + 2);
					}
				}
				// The castle's winged orb is placed one lift above bare
				// floor. Seat its plinth without lowering a raised display.
				int bottom = base;
				if (map->support_kind == Relief::StandingTrophy && support && dz < 8
					&& ((support[i] >> 16) & (Gbuf::Face_mask | Gbuf::Actor | Gbuf::Unlit)) == Gbuf::Face_top) {
					const int gap = base - int(support[i] & 255);
					if (gap > 0 && gap <= 4) {
						bottom -= gap;
						top -= (gap * (8 - dz) + 4) / 8;
					}
				}
				int back   = std::max(bottom, top - (map->thin ? 1 : 1 + int(.55f * dz)));
				surface[i] = (surface[i] & 0xffff0000u) | tag | uint32(std::min(top, 255)) | (uint32(std::min(back, 255)) << 8);
				uint32 glow = normal[i] & 0xffff0000u;
				if (s.glow && !s.glow_kind && !map->luminous.empty()) {
					glow = map->luminous[start + i] ? uint32(s.glow) << 16 : 0;
				}
				normal[i] = glow | map->normals[start + i];
			}
			return true;
		}
	};

	inline thread_local CreaturePose painted_pose, ground_pose;
}    // namespace relit
