/*
 *  rooflighting.cc - Continuous roof slopes, tile relief and eaves.
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "rooflighting.h"

#include "gbuffer.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstring>

namespace {
	using Piece = Roof_lighting::Piece;
	using Cover = Roof_lighting::Cover;
	constexpr int piece_size = Roof_lighting::piece_size;
	constexpr int cell_size  = 4;
	constexpr int cells      = piece_size / cell_size;
	constexpr int rim        = 3;    // The art extends past the nominal footprint.

	struct Slope {
		float rise, dx, dy;
	};

	// Heights in game pixels. Keep the dark joints in the original art
	// and compress painted reflections, particularly on rounded clay.
	float tile_height(Cover cover, float light) {
		switch (cover) {
		case Cover::Clay: {
			const float t = std::clamp((light - .06f) / .48f, 0.f, 1.f);
			return 1.65f * t * (2.f - t);
		}
		case Cover::Slate:
			return 1.05f * std::clamp((light - .17f) / .35f, 0.f, 1.f);
		case Cover::Wood:
			return 1.12f * std::clamp((light - .11f) / .31f, 0.f, 1.f);
		case Cover::Thatch:
			return 1.25f * light;
		default:
			return 2.f * light;
		}
	}

	// One footprint for all pieces with the same top Z. Include off-screen
	// pieces so that the ridges stay put as the camera scrolls.
	class Footprint {
		int                left, top, width, height;
		std::vector<int>   sum;
		std::vector<float> z;

		// Integral image of occupied cells. The far corner is exclusive.
		int area(int x0, int y0, int x1, int y1) const {
			return sum[y1 * width + x1] - sum[y1 * width + x0] - sum[y0 * width + x1] + sum[y0 * width + x0];
		}

	public:
		void build(const Piece* first, const Piece* last) {
			left      = first->x;
			top       = first->y;
			int right = left, bottom = top;
			for (auto p = first; p != last; ++p) {
				left   = std::min(left, p->x);
				top    = std::min(top, p->y);
				right  = std::max(right, p->x);
				bottom = std::max(bottom, p->y);
			}
			width  = (right - left + cell_size - 1) / cell_size + cells + 1;
			height = (bottom - top + cell_size - 1) / cell_size + cells + 1;
			sum.assign(size_t(width) * height, 0);
			z.assign(sum.size(), 0.0f);
			for (auto p = first; p != last; ++p) {
				const int start = (p->y - top) / cell_size * width + (p->x - left) / cell_size;
				for (int j = 1; j <= cells; ++j) {
					std::fill_n(&sum[start + j * width + 1], cells, 1);
				}
			}
			for (int y = 1; y < height; ++y) {
				for (int x = 1; x < width; ++x) {
					const int k = y * width + x;
					sum[k] += sum[k - 1] + sum[k - width] - sum[k - width - 1];
				}
			}
			// In the projected art, the far slope spans half as many pixels
			// as the near slope. Grow that rectangle until it reaches an
			// eave, even on L-shaped buildings. Cap very large roof spans.
			constexpr float rise_per_cell = 1.6f * 0.60f;
			for (int y = 1; y < height - 1; ++y) {
				for (int x = 1; x < width - 1; ++x) {
					const int limit = std::min({20, 2 * x, 2 * y, width - x - 1, height - y - 1});
					for (int r = 1; r <= limit; ++r) {
						const int back = (r + 1) / 2;
						if (area(x - back, y - back, x + r, y + r) != (back + r) * (back + r)) {
							break;
						}
						z[y * width + x] = rise_per_cell * r;
					}
				}
			}
		}

		void translate(int dx, int dy) {
			left += dx;
			top += dy;
		}

		bool contains(int x, int y) const {
			if (x < left || y < top) {
				return false;
			}
			const int i = (x - left) / cell_size, j = (y - top) / cell_size;
			return i < width - 1 && j < height - 1 && area(i, j, i + 1, j + 1) != 0;
		}

		// Bilinear interpolation cannot exceed the highest grid corner.
		float peak(const Piece& piece) const {
			const int start = (piece.y - top) / cell_size * width + (piece.x - left) / cell_size;
			float highest = 0;
			for (int j = 0; j <= cells; ++j) {
				const auto* row = z.data() + start + j * width;
				highest = std::max(highest, *std::max_element(row, row + cells + 1));
			}
			return highest;
		}

		// Bilinear height and its derivatives at the centre of a game pixel.
		Slope sample(int x, int y) const {
			x -= left;
			y -= top;
			const int   k = y / cell_size * width + x / cell_size;
			const float u = (x % cell_size + 0.5f) / cell_size;
			const float v = (y % cell_size + 0.5f) / cell_size;
			const float a = z[k], b = z[k + 1], c = z[k + width], d = z[k + width + 1];
			const float dx = (b - a) * (1 - v) + (d - c) * v;
			const float dy = (c - a) * (1 - u) + (d - b) * u;
			return {a + (c - a) * v + dx * u, dx, dy};
		}
	};

	// Cache the final height and normal of each painted roof pixel. Keep
	// the input border as well: the tile relief uses four neighbouring
	// pixels, including those just outside an exposed eave.
	struct Tile {
		struct Pixel {
			uint8 x, y, z, nx, ny;
			bool  eave, mapped;

			void write(uint8* surface, uint8* normals, const uint32* source, int out, int p) const {
				surface[out] = z;
				if (mapped) {
					surface[out + 3] |= Gbuf::Mapped;
				}
				if (eave) {
					surface[out + 1] = std::min(int((source[p] >> 8) & 255), std::max(0, z - 1));
				}
				normals[out]     = nx;
				normals[out + 1] = ny;
			}
		};
		std::vector<Pixel> paint;
		std::vector<uint32> surface;
		std::vector<uint8> index;
		std::bitset<256> colours;
		int left = 0, top = 0, right = 0, bottom = 0;

		bool reuse(int x, int y, int width, int height, const uint32* src, int pitch, const uint8* pixels,
				   const std::bitset<256>& changed) {
			constexpr int pad = rim + 1;
			const int x0 = std::max(-pad, -x), y0 = std::max(-pad, -y);
			const int x1 = std::min(piece_size + pad, width - x), y1 = std::min(piece_size + pad, height - y);
			const int w = x1 - x0, h = y1 - y0;
			const int start = (y + y0) * pitch + x + x0;
			bool same = left == x0 && right == x1 && top == y0 && bottom == y1 && (colours & changed).none();
			for (int j = 0; same && j < h; ++j) {
				const int row = start + j * pitch;
				same = !std::memcmp(index.data() + j * w, pixels + row, w)
					   && !std::memcmp(surface.data() + j * w, src + row, w * sizeof(uint32));
			}
			if (same) {
				return true;
			}
			left = x0;
			right = x1;
			top = y0;
			bottom = y1;
			paint.clear();
			colours.reset();
			surface.resize(w * h);
			index.resize(w * h);
			for (int j = 0; j < h; ++j) {
				const int row = start + j * pitch;
				std::copy_n(src + row, w, surface.data() + j * w);
				std::copy_n(pixels + row, w, index.data() + j * w);
			}
			for (uint8 i : index) {
				colours.set(i);
			}
			return false;
		}
	};

	// A ridge depends on every piece on this storey, including pieces
	// outside the viewport. A camera translation preserves that geometry.
	struct Storey {
		std::vector<Piece> layout;
		std::vector<Tile>  tiles;
		std::vector<float> peaks;
		Footprint          roof;

		void update(const Piece* first, const Piece* last) {
			const size_t count = last - first;
			if (layout.size() == count) {
				const int dx = first->x - layout.front().x, dy = first->y - layout.front().y;
				if (std::equal(first, last, layout.begin(), [dx, dy](const Piece& a, const Piece& b) {
						return a.x == b.x + dx && a.y == b.y + dy && a.top == b.top && a.cover == b.cover;
					})) {
					if (dx || dy) {
						roof.translate(dx, dy);
						layout.assign(first, last);
					}
					return;
				}
			}
			layout.assign(first, last);
			tiles.clear();
			tiles.resize(count);
			roof.build(first, last);
			peaks.resize(count);
			for (size_t i = 0; i < count; ++i) {
				peaks[i] = first[i].top + roof.peak(first[i]) + 2.f;    // Include tile relief.
			}
		}
	};
}

float Roof_lighting::flight_height(float x, float y, float cruising) const {
	float z = cruising;
	for (const auto& roof : ridges) {
		// Allow for the four-pixel dip of the wing beat and the wing tips.
		const float high = roof.z + 12.f;
		if (high <= z) {
			continue;
		}
		// Rising also shifts the silhouette up and left. Test the entire
		// projected climb and start lifting before the bat reaches an eave.
		const float dx = std::max(roof.x - (x - cruising), (x - high) - (roof.x + piece_size));
		const float dy = std::max(roof.y - (y - cruising), (y - high) - (roof.y + piece_size));
		z = std::max(z, high - .58f * std::max(0.f, std::max(dx, dy) - 12.f));
	}
	return z;
}

void Roof_lighting::apply(
		uint8* surface, uint8* normals, int width, int height, int origin_x, int origin_y,
		const uint32* source, int pitch, const uint8* pixels, const uint8* palette) const {
	ridges.clear();
	if (pieces.empty()) {
		return;
	}
	auto sorted = pieces;
	std::sort(sorted.begin(), sorted.end(), [](const Piece& a, const Piece& b) { return a.top < b.top; });
	static thread_local std::vector<Storey> storeys;
	static thread_local uint8 old_palette[768]{};
	std::bitset<256> changed;
	if (std::memcmp(old_palette, palette, 768)) {
		for (int i = 0; i < 256; ++i) {
			if (std::memcmp(old_palette + 3 * i, palette + 3 * i, 3)) {
				changed.set(i);
			}
		}
		std::memcpy(old_palette, palette, 768);
	}
	size_t level = 0;
	const auto end = sorted.data() + sorted.size();
	for (auto first = sorted.data(); first != end;) {
		const int base = first->top;
		auto      last = first + 1;
		while (last != end && last->top == base) {
			++last;
		}
		if (level == storeys.size()) {
			storeys.emplace_back();
		}
		auto& storey = storeys[level++];
		storey.update(first, last);
		for (auto piece = first; piece != last; ++piece) {
			ridges.push_back({world_x + piece->x, world_y + piece->y, storey.peaks[piece - first]});
		}
		const Footprint& roof = storey.roof;

		// A perched bird covers the tiles underneath it. Use the footprint
		// at its feet to raise the whole depth interval and ease out in flight.
		for (const Bird& bird : birds) {
			if (bird.base != base || bird.flight >= flight_fade || !roof.contains(bird.feet_x, bird.feet_y)) {
				continue;
			}
			const float rise = roof.sample(bird.feet_x, bird.feet_y).rise;
			const float fade = 1.0f - float(bird.flight) / flight_fade;
			const int   lift = int(std::lround((rise + std::min(1.0f, rise)) * fade));
			for (int j = 0; j < bird.h; ++j) {
				for (int i = 0; i < bird.w; ++i) {
					const int x = bird.x + origin_x + i, y = bird.y + origin_y + j;
					if (x < 0 || x >= width || y < 0 || y >= height || bird.pixels[j * bird.w + i] == 255) {
						continue;
					}
					const uint32 p = source[y * pitch + x];
					if (((p >> 24) & 15) != Gbuf::Person || !((p >> 16) & Gbuf::Actor)) {
						continue;
					}
					const int out = 4 * (y * width + x);
					surface[out]     = std::min(255, int(p & 255) + lift);
					surface[out + 1] = std::min(255, int((p >> 8) & 255) + lift);
				}
			}
		}

		for (auto piece = first; piece != last; ++piece) {
			const int x0 = piece->x + origin_x, y0 = piece->y + origin_y;
			auto& tile = storey.tiles[piece - first];
			if (x0 + piece_size + rim <= 0 || y0 + piece_size + rim <= 0 || x0 - rim >= width || y0 - rim >= height) {
				// Drop clipped tiles so they cannot miss palette changes.
				tile = {};
				continue;
			}
			if (tile.reuse(x0, y0, width, height, source, pitch, pixels, changed)) {
				for (const auto& ink : tile.paint) {
					const int x = x0 + ink.x - rim, y = y0 + ink.y - rim;
					ink.write(surface, normals, source, 4 * (y * width + x), y * pitch + x);
				}
				continue;
			}
			for (int y = std::max(y0 - rim, 0); y < std::min(y0 + piece_size + rim, height); ++y) {
				for (int x = std::max(x0 - rim, 0); x < std::min(x0 + piece_size + rim, width); ++x) {
					const int p = y * pitch + x;
					if (((source[p] >> 24) & 15) != Gbuf::Roof || int(source[p] & 255) != base) {
						continue;
					}
					const int ex = x - std::clamp(x, x0, x0 + piece_size - 1);
					const int ey = y - std::clamp(y, y0, y0 + piece_size - 1);
					const int edge = std::max(std::abs(ex), std::abs(ey));
					const int out = 4 * (y * width + x);
					// Keep the painted tile relief. Never pull the brightness
					// of a tree, actor or different storey into a roof normal.
					auto relief = [&](int q) {
						if ((source[q] & 0x0f0000ffu) != (source[p] & 0x0f0000ffu)) {
							q = p;
						}
						const uint8* col = palette + 3 * pixels[q];
						return tile_height(piece->cover, float(col[0] + 2 * col[1] + col[2]) / 1020.f);
					};
					const bool mapped = piece->cover != Cover::Plain;
					const float centre = relief(p);
					float sx, sy;
					int front;
					if (edge) {
						// Another piece owns a shared seam. Only exposed
						// eaves turn down, by at most two game pixels.
						if (roof.contains(x - origin_x, y - origin_y)) {
							continue;
						}
						front = std::max(0, base - (edge + 1) / 2);
						sx = -0.55f * ex / edge;
						sy = -0.55f * ey / edge;
					} else {
						const Slope slope = roof.sample(x - origin_x, y - origin_y);
						sx = slope.dx * 0.19f;
						sy = slope.dy * 0.19f;
						front = std::min(255, base + int(slope.rise + centre - .25f));
					}
					auto gradient = [&](int step, float tilt) {
						const float a = relief(p - step), b = relief(p + step);
						if (!mapped) {
							return .275f * (b - a);
						}
						// Along a slope the lower edge overlaps the next course.
						// Bias the normal towards that lip without shifting the
						// ridge or adding a repeating pattern across pieces.
						const float down = std::clamp(-5.f * tilt, -1.f, 1.f);
						const float lip = piece->cover == Cover::Slate ? .23f : piece->cover == Cover::Thatch ? 0.f : .12f;
						const float bend = .44f * (b - a) + lip * down * (a + b - 2.f * centre);
						return std::clamp(bend, -.62f, .62f);
					};
					if (x > 0 && x + 1 < width) {
						sx += gradient(1, sx);
					}
					if (y > 0 && y + 1 < height) {
						sy += gradient(pitch, sy);
					}
					const uint32 normal = Gbuf::pack_normal(-sx, -sy, 1.0f);
					tile.paint.push_back({uint8(x - x0 + rim), uint8(y - y0 + rim), uint8(front), uint8(normal),
										  uint8(normal >> 8), edge != 0, mapped});
					tile.paint.back().write(surface, normals, source, out, p);
				}
			}
		}
		first = last;
	}
	storeys.resize(level);
}
