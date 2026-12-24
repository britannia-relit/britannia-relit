// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace relit::rig {
	struct Point {
		float x, y;

		Point operator+(Point b) const {
			return {x + b.x, y + b.y};
		}

		Point operator-(Point b) const {
			return {x - b.x, y - b.y};
		}

		Point operator*(float f) const {
			return {x * f, y * f};
		}
	};

	// Joint positions are specified in native pixels. The two sides of a
	// row can move in opposite directions, e.g. shoulders during a twist.
	struct Row {
		float y, left, right;
		Point a, b;

		Point offset(float x) const {
			return a + (b - a) * std::clamp((x - left) / (right - left), 0.f, 1.f);
		}
	};

	template <std::size_t N>
	struct Skeleton {
		std::array<Row, N> rows;    // Top to bottom in the rest pose.

		// A rigid detail such as an eye can follow one joint without
		// stretching as the surrounding joints turn.
		Point pin{}, translation{};
		float radius = 0;

		Point offset(Point p) const {
			if (radius > 0) {
				const Point v = p - pin;
				const float f = std::clamp((v.x * v.x + v.y * v.y - radius * radius) / (2 * radius * 4 + 16), 0.f, 1.f);
				if (!f) {
					return translation;
				}
				if (f < 1) {
					return translation + (weighted_offset(p) - translation) * f;
				}
			}
			return weighted_offset(p);
		}

		Point weighted_offset(Point p) const {
			if (p.y <= rows.front().y) {
				return rows.front().offset(p.x);
			}
			for (std::size_t i = 1; i < N; ++i) {
				const Row &a = rows[i - 1], &b = rows[i];
				if (p.y <= b.y) {
					const float f   = (p.y - a.y) / (b.y - a.y);
					const Point top = a.offset(p.x);
					return top + (b.offset(p.x) - top) * f;
				}
			}
			return rows.back().offset(p.x);
		}

		// Inverse skinning avoids holes in a stretched joint. Use the
		// nearest indexed texel to keep outlines and palette cycling intact.
		template <int Width, int Height>
		std::array<uint8_t, Width * Height> skin(const std::array<uint8_t, Width * Height>& src, uint8_t clear) const {
			std::array<uint8_t, Width * Height> dst;
			for (int y = 0; y < Height; ++y) {
				for (int x = 0; x < Width; ++x) {
					const Point p{float(x), float(y)};
					const Point d  = offset(p - offset(p) * .5f);
					const int   sx = x - int(std::round(d.x)), sy = y - int(std::round(d.y));
					dst[y * Width + x] = sx >= 0 && sx < Width && sy >= 0 && sy < Height ? src[sy * Width + sx] : clear;
				}
			}
			return dst;
		}
	};
}    // namespace relit::rig
