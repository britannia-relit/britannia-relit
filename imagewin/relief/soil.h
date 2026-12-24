#pragma once
#include "gbuffer.h"
#include "paving.h"
#include <algorithm>
#include <cmath>
#include <bitset>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#ifdef _OPENMP
#	include <omp.h>
#endif

namespace relit {
	// Periodic value noise. Only build the height textures once. The world
	// wraps at 24576 pixels, an exact number of repeats of this tile.
	struct SoilTile {
		struct Sample {
			float dirt, sand, turf;
		};

		Sample samples[256][256];

		static float noise(int x, int y, int step, unsigned seed) {
			auto lattice = [&](int a, int b) {
				unsigned k = seed + unsigned(a & 255) + 256u * unsigned(b & 255);
				k          = (k ^ (k >> 16)) * 0x7feb352du;
				k          = (k ^ (k >> 15)) * 0x846ca68bu;
				return float((k ^ (k >> 16)) & 65535u) / 65535.f - .5f;
			};
			auto smooth = [](float f) {
				return f * f * (3.f - 2.f * f);
			};
			const int   a = x / step * step, b = y / step * step;
			const float u = smooth(float(x - a) / step), v = smooth(float(y - b) / step);
			const float l = lattice(a, b) * (1 - u) + lattice(a + step, b) * u;
			const float r = lattice(a, b + step) * (1 - u) + lattice(a + step, b + step) * u;
			return l * (1 - v) + r * v;
		}

		SoilTile() {
			for (int y = 0; y < 256; y++) {
				for (int x = 0; x < 256; x++) {
					const float broad = noise(x, y, 32, 211), bank = noise(x, y, 16, 729);
					const float clod = noise(x, y, 8, 521), grit = noise(x, y, 4, 125);
					const float phase  = (19 * x - 6 * y) * (6.2831853f / 256.f) + 3.f * bank + 2.f * broad;
					const float ripple = std::sin(phase) + .17f * std::sin(2 * phase + .6f);
					// Short directional tufts, with the lay changing between clumps.
					// Integer spatial frequencies close both axes at the world seam.
					const float blades = (38 * x - 22 * y) * (6.2831853f / 256.f) + 5.f * clod + 2.f * grit;
					const float turf   = 2.65f + 1.5f * bank + 1.1f * clod + .57f * grit + (.28f + .24f * bank) * std::sin(blades)
										 + .28f * noise(x, y, 2, 23);
					samples[y][x]
							= {2.3f + 2.f * bank + 2.7f * clod + .8f * grit,
							   3.f + 4.4f * broad + 1.6f * bank + (.52f + .44f * clod) * ripple + .34f * grit, turf};
				}
			}
		}
	};

	enum class Cover : uint8 {
		Skip,
		Water,
		Turf,
		Earth,
		Rut,
		Paving,
		Tile,
		Flagstone,
		Carpet,
		Planks
	};

	struct GroundSample {
		Cover kind;
		uint8 lum, wet;
		Paver stone;
		float height;
	};

	// Rolling 9x9 coverage. Missing samples (actors, walls, clipped view)
	// have no vote. Tracks always count as soil, even on their bright rims.
	struct GroundMix {
		int land = 0, grass = 0, sand = 0;

		void add(const GroundMix& m, int sign) {
			land += m.land * sign;
			grass += m.grass * sign;
			sand += m.sand * sign;
		}

		void add(const GroundSample& p, int sign) {
			if (p.kind < Cover::Turf || p.kind >= Cover::Paving) {
				return;
			}
			land += sign;
			grass += sign * (p.kind == Cover::Turf);
			if (p.kind == Cover::Earth) {
				sand += sign * std::clamp(int(p.lum) - 71, 0, 44);
			}
		}
	};

	// Height is measured above the original ground. Derive the lighting
	// normals from the same unrounded field the stereo pass uses for depth.
	// Zero X marks an untouched normal. The tilt limit keeps written X above zero.
	// Spare VR effect alpha codes, between glass (up to 246) and mountains
	// (255). A one-pixel stone lip can be crossed by taller blades of grass.
	enum CurbContact : uint8 {
		NoContact,
		TurfNear = 247,
		TurfFoot,
		StoneFoot
	};

	struct GroundResult {
		uint8 depth, nx, ny, contact;
	};

	inline bool soil_patch(
			GroundResult* result, const uint32* scene, const uint32* normals, const uint8* pixels, const uint8* palette, int pitch,
			int w, int h, int wx, int wy, bool detail) {
		static const SoilTile tile;
		uint8                 lum[256];
		bool                  neutral[256];
		for (int k = 0; k < 256; k++) {
			const auto* c = palette + 3 * k;
			lum[k]        = uint8((77 * c[0] + 150 * c[1] + 29 * c[2]) >> 8);
			neutral[k]    = std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]}) < 32;
		}
		constexpr int                                 radius = 4;
		const int                                     stride = w + 2 * radius + 2;
		static thread_local std::vector<GroundSample> cover;
		static thread_local std::vector<GroundMix>    columns;
		cover.assign(stride * (h + 2 * radius + 2), {Cover::Skip, 0, 8, Paver::None, 0.f});
		columns.assign(stride, {});
		auto* start = cover.data() + (radius + 1) * (stride + 1);
		auto* col   = columns.data() + radius + 1;
		bool  water = false, land = false;
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				const int      p = y * pitch + x;
				const uint32   g = scene[p];
				const unsigned m = (g >> 24) & 15;
				const unsigned flags = (g >> 16) & 255;
				const bool flagstone = m == Gbuf::Polished && ((g >> 24) & Gbuf::Mapped);
				const bool planks = plank_ink(normals[p]) && plank_top(g);
				if (flags != Gbuf::Ground && !planks && !(flagstone && flags == Gbuf::Face_top)) {
					continue;
				}
				const auto idx   = pixels[p];
				Paver      stone = m == Gbuf::Solid ? paving_profile(g, normals[p]) : Paver::None;
				Cover      kind;
				if (planks) {
					kind = Cover::Planks;
				} else if (m == Gbuf::Solid && carpet_ink(normals[p])) {
					kind = Cover::Carpet;
				} else if (m == Gbuf::Grass || curb_grass(stone, idx)) {
					kind = Cover::Turf;
				} else if (m == Gbuf::Sand) {
					kind = Cover::Earth;
				} else if (m == Gbuf::Track) {
					kind = Cover::Rut;
				} else if (m == Gbuf::Water) {
					kind = Cover::Water;
				} else if (m == Gbuf::Polished) {
					kind = flagstone ? Cover::Flagstone : Cover::Tile;
				}
				// Grey, flat paving only. Avoid wood and walls.
				else if (m == Gbuf::Solid && !(g >> 24 & Gbuf::Dusted) && neutral[idx]) {
					kind = Cover::Paving;
				} else {
					continue;
				}
				auto& t = start[y * stride + x];
				t.kind  = kind;
				t.lum   = lum[idx];
				if (kind == Cover::Paving && idx >= 120 && idx <= 135) {
					t.stone = stone;
				}
				if (kind == Cover::Water) {
					t.wet = 0;
					water = true;
				} else {
					land = true;
				}
			}
		}
		if (!land) {
			return false;
		}

		// Distance to the surf in all directions, including diagonal coasts.
		if (water) {
			for (int y = 0; y < h; y++) {
				for (int x = 0; x < w; x++) {
					auto* p = start + y * stride + x;
					p->wet  = std::min(
							int(p->wet), 1 + std::min({p[-1].wet, p[-stride - 1].wet, p[-stride].wet, p[-stride + 1].wet}));
				}
			}
			for (int y = h - 1; y >= 0; y--) {
				for (int x = w - 1; x >= 0; x--) {
					auto* p = start + y * stride + x;
					p->wet  = std::min(int(p->wet), 1 + std::min({p[1].wet, p[stride - 1].wet, p[stride].wet, p[stride + 1].wet}));
				}
			}
		}

		for (int y = 0; y < radius; y++) {
			for (int x = 0; x < w; x++) {
				col[x].add(start[y * stride + x], 1);
			}
		}
		for (int y = 0; y < h; y++) {
			auto* row = start + y * stride;
			for (int x = 0; x < w; x++) {
				col[x].add(row[x + radius * stride], 1);
				col[x].add(row[x - (radius + 1) * stride], -1);
			}
			GroundMix mix;
			for (int x = 0; x < radius; x++) {
				mix.add(col[x], 1);
			}
			for (int x = 0; x < w; x++) {
				mix.add(col[x + radius], 1);
				mix.add(col[x - radius - 1], -1);
				auto* p = row + x;
				if (p->kind < Cover::Turf || (p->wet <= 1 && p->kind != Cover::Planks)) {
					continue;
				}
				const int z     = scene[y * pitch + x] & 255;
				auto      value = [&](int d) {
					return p[d].kind == p->kind ? int(p[d].lum) : int(p->lum);
				};
				const float avg      = .25f * (value(-1) + value(1) + value(-stride) + value(stride));
				const float contrast = p->lum - avg;
				if (p->kind == Cover::Carpet) {
					// The weave spans the complete floor. Follow the bright
					// border in the art without introducing an eight-pixel seam.
					const float thread = ((wx + x + 2 * (wy + y)) & 2) ? .095f : -.095f;
					const float trim = std::clamp((p->lum - 56.f) / 102.f, 0.f, 1.f);
					p->height = .82f + thread + .78f * trim + std::clamp(.002f * contrast, -.12f, .12f);
					result[y * w + x].depth = uint8(std::min(255, z + int(p->height + .5f)));
					continue;
				}
				if (p->kind == Cover::Planks) {
					// Follow the darker line between boards, in either
					// orientation. A long joint is deeper than a fleck of
					// grain. Sample across tile boundaries, even over water.
					const float across = .25f * (value(-2) + value(-1) + value(1) + value(2));
					const float along = .25f * (value(-2 * stride) + value(-stride) + value(stride) + value(2 * stride));
					const float seam = std::clamp((std::abs(across - along) - 4.f) / 30.f, 0.f, 1.f);
					const float groove = std::clamp((-contrast - 2.f) / 17.f, 0.f, 1.f);
					const float grain = std::clamp(contrast * .012f, -.16f, .32f);
					p->height = 1.18f + grain - groove * (.42f + .60f * seam);
					result[y * w + x].depth = uint8(std::min(255, z + int(p->height + .5f)));
					continue;
				}
				// Follow the original joints across tile and cache boundaries.
				// Flagstones have pale mortar around darker stones. Glazed
				// tiles use a dark seam with a highlight on the opposite lip.
				if (p->kind == Cover::Flagstone || p->kind == Cover::Tile) {
					const float broad = .25f * (value(-2) + value(2) + value(-2 * stride) + value(2 * stride));
					const float ridge = .6f * contrast + .4f * (p->lum - broad);
					if (p->kind == Cover::Flagstone) {
						const float joint = std::clamp((ridge - 3.f) / 26.f, 0.f, 1.f);
						const float rim = std::clamp(-contrast / 24.f, 0.f, 1.f);
						p->height = 1.65f - 1.45f * joint + .34f * rim;
					} else {
						p->height = 1.1f + std::clamp(.032f * ridge, -.95f, .52f);
					}
					result[y * w + x].depth = uint8(std::min(255, z + int(p->height + .5f)));
					continue;
				}
				// Match the foot of the curb to the turf on either side of
				// the joint. The diagonal samples catch the corner tiles.
				auto& out = result[y * w + x];
				if (p->kind == Cover::Turf || p->stone >= Paver::Block) {
					const bool grass   = p->kind == Cover::Turf;
					auto       touches = [&](int d) {
						return grass ? p[d].stone >= Paver::Block : p[d].kind == Cover::Turf;
					};
					if (touches(-1) || touches(1) || touches(-stride) || touches(stride)) {
						out.contact = grass ? TurfFoot : StoneFoot;
					} else if (
							grass
							&& (touches(-stride - 1) || touches(-stride + 1) || touches(stride - 1) || touches(stride + 1)
								|| touches(-2) || touches(2) || touches(-2 * stride) || touches(2 * stride))) {
						out.contact = TurfNear;
					}
				}
				auto elevation = [&](int u, int v) {
					const auto& t = tile.samples[(wy + v + z) & 255][(wx + u + z) & 255];
					float       height;
					if (p->kind == Cover::Paving) {
						// Pick up joints in the painted stone, not a second grid.
						height = 1.35f + .24f * (t.dirt - 2.3f) + std::clamp(.024f * contrast, -1.f, 1.f);
						if (p->stone != Paver::None) {
							height = paving_height(p->stone, wx + u + z, wy + v + z, pixels[y * pitch + x], height);
						}
					} else {
						const float inv   = 1.f / mix.land;
						const float grass = .8f * mix.grass * inv + .2f * (p->kind == Cover::Turf);
						const float sand  = .8f * mix.sand * inv / 44.f
											+ (p->kind == Cover::Earth ? .2f * std::clamp((avg - 71.f) / 44.f, 0.f, 1.f) : 0.f);
						const float dirt  = 1.f - grass - sand;
						const float rut   = p->kind == Cover::Rut ? std::clamp((avg - 75.f) * .043f, -1.7f, .44f) : 0.f;
						const float grain = p->kind == Cover::Turf ? .008f : .020f - .012f * sand;
						height = grass * t.turf + dirt * (t.dirt + rut) + sand * t.sand + std::clamp(contrast * grain, -.9f, 1.1f);
					}
					// Meet grass at its own height. Where a block meets the
					// carriageway, seat the bottom edge just above the road.
					if (out.contact == StoneFoot) {
						height = 2.45f + .12f * (height - 3.5f);
					} else if (p->stone == Paver::Block) {
						auto road = [&](int d) {
							return p[d].kind == Cover::Paving && p[d].stone == Paver::None;
						};
						if (road(1) || road(-1) || road(stride) || road(-stride)) {
							height = 1.75f + .12f * (height - 2.f);
						}
					}
					if (out.contact == TurfFoot) {
						height = 2.45f + .35f * (height - 2.45f);
					}
					const float cap = p->stone >= Paver::Block ? 5.f : 7.f;
					return std::clamp(height, 0.f, cap) * ((p->wet - 1) / 7.f);
				};
				p->height = elevation(x, y);
				// Continue the periodic grain across the viewport boundary.
				// Keep the padding out of material votes.
				auto extend = [&](int d, int u, int v) {
					p[d].height = elevation(u, v);
				};
				if (x == 0) {
					extend(-1, x - 1, y);
				}
				if (x == w - 1) {
					extend(1, x + 1, y);
				}
				if (y == 0) {
					extend(-stride, x, y - 1);
				}
				if (y == h - 1) {
					extend(stride, x, y + 1);
				}
				result[y * w + x].depth = uint8(std::min(255, z + int(p->height + .5f)));
			}
		}
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				auto* p = start + y * stride + x;
				if (p->kind < Cover::Turf || (p->wet <= 1 && p->kind != Cover::Planks)) {
					continue;
				}
				const uint32 n  = normals[y * pitch + x];
				const int    nx = int(n & 255) - 128, ny = int((n >> 8) & 255) - 128;
				const int    slope = std::max(std::abs(nx), std::abs(ny)) + std::min(std::abs(nx), std::abs(ny)) / 2;
				if (slope >= 92) {
					continue;
				}
				const float strength = (p->kind >= Cover::Tile             ? .55f
										: p->stone != Paver::None            ? .43f
										: detail && p->kind != Cover::Turf ? .46f
																		   : .80f)
									   * std::min(64, 92 - slope);
				auto        height   = [&](int d) {
					const auto& q = p[d];
					if (p->kind >= Cover::Tile || q.kind >= Cover::Tile) {
						return p->kind == q.kind ? q.height : p->height;
					}
					if ((p->stone >= Paver::Block && q.kind == Cover::Turf)
						|| (p->kind == Cover::Turf && q.stone >= Paver::Block)) {
						return q.height;
					}
					if (p->stone == Paver::None && q.stone != Paver::None) {
						return p->height;
					}
					if (q.kind == Cover::Skip && q.height > 0.f) {
						return q.height;
					}
					if (q.kind < Cover::Turf || ((p->kind == Cover::Paving) != (q.kind == Cover::Paving))) {
						return p->height;
					}
					return q.height;
				};
				auto tilt = [&](int original, int d) {
					const float delta = std::clamp((height(-d) - height(d)) * strength, -56.f, 56.f);
					// Scale only the added grain, even on saturated slopes.
					// Preserve the underlying terrain tilt and the cut stone bevel.
					const float grain = p->stone == Paver::None ? .90f : 1.f;
					return uint8(128.5f + original + grain * delta);
				};
				result[y * w + x].nx = tilt(nx, 1);
				result[y * w + x].ny = tilt(ny, stride);
			}
		}
		return true;
	}

	// Cache world-aligned patches. The halo covers the seven-pixel water fade
	// plus one sample for the central difference. Compare the actual input
	// planes, including the halo, so an actor moving through a boundary or
	// a changed palette cannot leave a stale silhouette in a neighbouring tile.
	struct TerrainPatch {
		int                       x = 0, y = 0, w = 0, h = 0;
		bool                      visible = false;
		std::vector<uint32>       scene, normals;
		std::vector<uint8>        index;
		std::vector<GroundResult> result;
		std::bitset<256>          used;

		bool matches(int u, int v, int width, int height, int pitch, const uint32* g, const uint32* n, const uint8* pixels) const {
			if (x != u || y != v || w != width || h != height) {
				return false;
			}
			for (int j = 0; j < h; j++) {
				if (std::memcmp(index.data() + j * w, pixels + j * pitch, w)
					|| std::memcmp(scene.data() + j * w, g + j * pitch, w * sizeof(uint32))
					|| std::memcmp(normals.data() + j * w, n + j * pitch, w * sizeof(uint32))) {
					return false;
				}
			}
			return true;
		}
	};

	struct NoSurfaceWork {
		void operator()() const {}
	};

	// The two independent passes can run while other cores rebuild the soil.
	// Keep the distance field on the render thread so its cache stays warm.
	template <class Effects = NoSurfaceWork, class Roofs = NoSurfaceWork>
	inline bool soil_relief(
			uint8* fx, uint8* dest, const uint32* scene, const uint32* normals, const uint8* pixels, const uint8* palette,
			int pitch, int w, int h, int wx, int wy, bool detail, Effects effects = {}, Roofs roofs = {}) {
		constexpr int                                 side = 64, halo = 8;
		const int                                     across = (w + side - 1) / side + 1, down = (h + side - 1) / side + 1;
		static thread_local std::vector<TerrainPatch> cache;
		static thread_local uint8                     colours[768];
		static thread_local bool                      hd = false;
		if (hd != detail) {
			cache.clear();
			hd = detail;
		}
		// Animation cycles part of the day palette, including water. Drop
		// only patches using changed colours, including cached offscreen slots.
		if (std::memcmp(palette, colours, sizeof(colours))) {
			std::bitset<256> changed;
			for (int i = 0; i < 256; i++) {
				if (std::memcmp(palette + 3 * i, colours + 3 * i, 3)) {
					changed.set(i);
				}
			}
			for (auto& t : cache) {
				if ((t.used & changed).any()) {
					t.w = 0;
				}
			}
			std::memcpy(colours, palette, sizeof(colours));
		}
		cache.resize(across * down);
		// Each world-aligned block owns a different slot, including clipped
		// borders. Pass the caller's cache explicitly to every worker.
		auto&     slots   = cache;
		const int first_x = -(wx & (side - 1)), first_y = -(wy & (side - 1));
		const int columns = (w - first_x + side - 1) / side, tiles = columns * ((h - first_y + side - 1) / side);
		auto      patch = [&](int tx, int ty) -> TerrainPatch& {
			const int u = (wx + tx) / side, v = (wy + ty) / side;
			return slots[((v % down + down) % down) * across + (u % across + across) % across];
		};
		auto prepare = [&](int k) {
			const int tx = first_x + (k % columns) * side, ty = first_y + (k / columns) * side;
			auto&     t  = patch(tx, ty);
			const int x0 = std::max(0, tx - halo), y0 = std::max(0, ty - halo);
			const int tw = std::min(w, tx + side + halo) - x0, th = std::min(h, ty + side + halo) - y0;
			const int offset = y0 * pitch + x0;
			if (t.matches(wx + x0, wy + y0, tw, th, pitch, scene + offset, normals + offset, pixels + offset)) {
				return 1;
			}
			t.x = wx + x0;
			t.y = wy + y0;
			t.w = tw;
			t.h = th;
			t.scene.resize(tw * th);
			t.normals.resize(tw * th);
			t.index.resize(tw * th);
			for (int j = 0; j < th; j++) {
				const int from = offset + j * pitch;
				std::memcpy(t.scene.data() + j * tw, scene + from, tw * sizeof(uint32));
				std::memcpy(t.normals.data() + j * tw, normals + from, tw * sizeof(uint32));
				std::memcpy(t.index.data() + j * tw, pixels + from, tw);
			}
			t.used.reset();
			for (int i = 0; i < tw * th; i++) {
				const uint32 g = t.scene[i];
				if ((((g >> 16) & 255) == Gbuf::Ground && ((g >> 24) & 15) != Gbuf::Water)
					|| ((g >> 24) & (Gbuf::Mapped | 15)) == (Gbuf::Mapped | Gbuf::Polished) || plank_ink(t.normals[i])) {
					t.used.set(t.index[i]);
				}
			}
			t.result.assign(tw * th, {});
			t.visible = soil_patch(
					t.result.data(), t.scene.data(), t.normals.data(), t.index.data(), palette, tw, tw, th, t.x, t.y, detail);
			return 0;
		};
		auto apply = [&](int k) {
			const int   tx = first_x + (k % columns) * side, ty = first_y + (k / columns) * side;
			const auto& t = patch(tx, ty);
			if (!t.visible) {
				return false;
			}
			const int x0 = t.x - wx, y0 = t.y - wy, tw = t.w;
			for (int y = std::max(ty, 0); y < std::min(ty + side, h); y++) {
				for (int x = std::max(tx, 0); x < std::min(tx + side, w); x++) {
					const int   sample = (y - y0) * tw + x - x0;
					const auto& r = t.result[sample];
					const int   i = 4 * (y * w + x);
					if (fx && r.depth && !fx[i + 2] && !fx[i + 3]) {
						fx[i + 2] = r.depth;
						fx[i + 3] = r.contact;
					}
					if (r.nx && !fx && cobble_ink(t.normals[sample])) {
						// Halve only the added road texture in 2D. Keep the terrain
						// slope and leave the cached full-strength VR normal intact.
						const int nx = t.normals[sample] & 255, ny = (t.normals[sample] >> 8) & 255;
						dest[i]     = uint8(nx + (int(r.nx) - nx) / 2);
						dest[i + 1] = uint8(ny + (int(r.ny) - ny) / 2);
					} else if (r.nx) {
						dest[i]     = r.nx;
						dest[i + 1] = r.ny;
					}
				}
			}
			return true;
		};
		int  reused  = 0;
		bool visible = false;
#ifdef _OPENMP
		// Leave CPU time for the OpenXR compositor and game. One worker or
		// a build without OpenMP runs the same passes in serial order.
		const int workers = std::min(5, omp_get_max_threads());
#	pragma omp parallel num_threads(workers) reduction(+ : reused) reduction(|| : visible)
#endif
		{
			// Roofs write the low two bytes of each surface and normal.
			// Effects own the effect plane and the high material/tag bytes.
#ifdef _OPENMP
#	pragma omp for schedule(static, 1) nowait
#endif
			for (int job = 0; job < 2; job++) {
				if (job == 0) {
					effects();
				} else {
					roofs();
				}
			}
#ifdef _OPENMP
#	pragma omp for schedule(dynamic, 2)
#endif
			for (int k = 0; k < tiles; k++) {
				reused += prepare(k);
			}
			// Wait for fire, mountains and glass before filling empty depth
			// samples. Neighbouring patches share input halos, never output.
#ifdef _OPENMP
#	pragma omp for schedule(static)
#endif
			for (int k = 0; k < tiles; k++) {
				visible |= apply(k);
			}
		}
		static const bool trace = std::getenv("VR_TRACE_SOIL") != nullptr;
		static int        tick  = 0;
		if (trace && tick++ % 30 == 0) {
			std::fprintf(stderr, "VR terrain reused %d/%d patches\n", reused, tiles);
		}
		return visible;
	}
}    // namespace relit
