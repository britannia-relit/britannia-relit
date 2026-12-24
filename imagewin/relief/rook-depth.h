#pragma once
#include <algorithm>
#include <cmath>

namespace relit {
	// The flight path can climb hundreds of pixels. Keep disparity within
	// eye.glsl's 96-pixel search, without bending the bird's screen trajectory.
	inline int rook_depth(int z) {
		return z <= 64 ? std::max(0, z) : 64 + int(std::lround(30.f * (1.f - std::exp(-(z - 64) / 30.f))));
	}

	struct RookFoot {
		int x = -1, y = -1;
	};

	// Prefer an exposed shoulder of the canopy. Both feet need support and
	// the body should read against open space, even for an asymmetric crown.
	template <class Solid>
	RookFoot rook_foot(int w, int h, bool fence, bool right, Solid solid) {
		RookFoot  foot;
		int       best = 100000;
		const int goal = fence ? w / 2 : (right ? 3 * w / 4 : w / 4);
		for (int y = 0; y < (fence ? h : (h * 3 + 3) / 4); ++y) {
			for (int x = 1; x + 1 < w; ++x) {
				if (!solid(x, y) || !solid(x - 1, y) || !solid(x + 1, y)) {
					continue;
				}
				int cost = std::abs(goal - x) + std::abs(y - (fence ? 0 : h / 4));
				for (int j = std::max(0, y - 8); j < y; ++j) {
					for (int i = std::max(0, x - 3); i <= std::min(w - 1, x + 3); ++i) {
						cost += solid(i, j) ? 3 : 0;
					}
				}
				if (cost < best) {
					best = cost;
					foot = {x, y};
				}
			}
		}
		return foot;
	}
}    // namespace relit
