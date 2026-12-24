#pragma once
#include <algorithm>
#include <cmath>

namespace relit {
	// Heights along the sculpted foliage, in the unreflected original art.
	// Blend nearby landmarks instead of extruding the entire outline to the
	// collision box. Thin tips retain height even at the edge of a silhouette.
	struct HedgePoint {
		float x, y, z;
	};

	template <int N>
	inline float hedge_curve(const HedgePoint (&points)[N], float x, float y) {
		float z = 0, weight = 0;
		for (const auto& p : points) {
			const float dx = x - p.x, dy = y - p.y, k = 1.f / (32.f + dx * dx + dy * dy);
			z += p.z * k * k;
			weight += k * k;
		}
		return z / weight;
	}

	inline float hedge_height(int f, float x, float y, float branch, float light, float along) {
		constexpr static HedgePoint elephant[] = {
				{ 1, 25, 26},
                { 6, 28, 23},
                { 6, 14, 30},
                {16,  9, 35},
                {24,  9, 34},
                {38,  5, 30},
                {45, 12, 25},
                {19, 22, 25},
				{31, 21, 24},
                {45, 25, 21},
                {55, 30, 18},
                {31, 33, 19},
                {37, 43, 13},
                {45, 53,  6},
                {54, 61,  0}
        };
		constexpr static HedgePoint dolphin[] = {
				{ 1, 18, 30},
                {11, 16, 32},
                {20, 13, 35},
                {22, 24, 29},
                {35,  8, 34},
                {41,  1, 35},
                {41, 17, 29},
				{47, 24, 23},
                {50, 33, 15},
                {46, 41,  9},
                {29, 43,  6},
                {39, 46,  6},
                {51, 46,  5},
                {59, 53,  0}
        };
		constexpr static HedgePoint owl[] = {
				{ 5, 11, 32},
                {14,  8, 35},
                {24,  3, 36},
                {12, 18, 29},
                { 6, 25, 23},
                {21, 23, 24},
                {29, 17, 26},
				{18, 34, 17},
                {29, 35, 15},
                {33, 44, 10},
                {40, 46,  7},
                {45, 56,  0},
                {32, 54,  4}
        };
		constexpr static HedgePoint small[] = {
				{ 1, 27, 15},
                { 8, 21, 20},
                {16, 21, 17},
                {19,  3, 25},
                {26, 11, 22},
				{24, 23, 16},
                {33, 20, 13},
                {24, 32,  9},
                {33, 35,  5},
                {36, 39,  0}
        };
		float z = f == 0   ? hedge_curve(elephant, x, y)
				  : f == 1 ? hedge_curve(dolphin, x, y)
				  : f == 2 ? hedge_curve(owl, x, y)
						   : hedge_curve(small, x, y);
		float t = std::clamp(along / 5.f, 0.f, 1.f);
		return (z + 4.4f * (branch - .53f) + 2.5f * (light - .3f)) * t * (2.f - t);
	}

	// The large brass tube and its smaller finder share an axis, with
	// separate circular cross sections. The mount sits behind both tubes.
	inline float telescope_height(float x, float y, float along, float light) {
		float axis = x - y, cross = x + y;
		auto  cylinder = [](float d) {
			return std::sqrt(std::max(0.f, 1.f - d * d));
		};
		if (cross < 55.f && axis < 5.f) {
			return 15.f + .18f * (axis + 48.f) + 3.6f * cylinder((cross - 49.f) / 5.5f);
		}
		if (cross < 75.f || (axis > 7.f && cross < 78.f)) {
			const float rim = axis > 45.f ? 1.15f : 0.f;
			return 12.f + .188f * (axis + 54.f) + 6.4f * cylinder((cross - 65.f) / 10.f) + rim;
		}
		const float stand = std::max(0.f, 18.f - .53f * (cross - 78.f));
		return std::min(along * 1.6f, stand + 2.6f * cylinder((axis + 8.f) / 8.f) + light);
	}

	// The animated highlights all lie on the water plane used by Water_of.
	// Follow the front wall down the projection diagonal to the paving.
	// The two recessed portions of the rim have shorter side walls.
	inline bool basin_water(int ink) {
		return (ink >= 76 && ink <= 86) || (ink >= 224 && ink <= 231);
	}

	inline float basin_height(
			bool water, int x, int y, const unsigned char* pixels, int stride, int w, int h, float light, float ink) {
		if (water) {
			return 8.f;
		}
		int length = 0;
		while (length < 7 && x + length + 1 < w && y + length + 1 < h
			   && pixels[(y + length + 1) * stride + x + length + 1] != 255) {
			++length;
		}
		// Lower stone course, recessed side, then a rounded coping.
		constexpr float section[] = {0.f, 2.2f, 3.5f, 5.f, 7.4f, 9.2f, 9.9f, 9.35f};
		const float carving = 1.3f * (light - .45f) + 1.25f * (ink - light);
		return length == 0 ? 0.f : section[length] + carving;
	}
}    // namespace relit
