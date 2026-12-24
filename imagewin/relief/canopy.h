#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace relit {
	// Build a rounded volume behind the original leaf clusters. Use the
	// projection axes of the trunk, not the rectangular bounds of the art.
	// The field is computed only when the sprite enters the pose cache.
	inline std::vector<float> canopy_relief(
			const std::vector<float>& mask, int w, int h, int left, int above, int peak, bool pine,
			const std::vector<float>& widths, const std::vector<float>& leaves) {
		const int          pitch = w + 2, foot = left + above;
		std::vector<float> depth(mask.size());
		const float        span = *std::max_element(widths.begin(), widths.end());
		if (span < 8 || peak < 45 || std::max(w, h) > 88) {
			return depth;
		}
		auto ease = [](float x) {
			x = std::clamp(x, 0.f, 1.f);
			return x * x * (3.f - 2.f * x);
		};
		// Find the lower skirt above the narrow trunk and the centre of
		// mass. Open branches receive much less volume than solid foliage.
		int skirt = peak;
		for (int row = peak / 6; row <= peak; ++row) {
			if (widths[row] > .5f * span) {
				skirt = row;
				break;
			}
		}
		if (peak - skirt < 20) {
			return depth;
		}
		float sum = 0, cx = 0, cy = 0;
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				const int p = (y + 1) * pitch + x + 1;
				if (!mask[p] || foot - x - y < skirt) {
					continue;
				}
				const float k = pine ? 1.f : leaves[p];
				cx += k * x;
				cy += k * y;
				sum += k;
			}
		}
		if (sum < 150.f) {
			return depth;
		}
		cx /= sum;
		cy /= sum;
		const float strength   = (pine ? .55f : 1.f) * ease(sum / (.70f * span * (peak - skirt)));
		const float skirtWidth = std::max(8.f, .20f * (peak - skirt));
		const float height     = std::max(10.f, .56f * (peak - skirt));
		const float clump      = std::clamp(.54f * span, 5.f, 12.f);

		// Pick centres inside the drawing, separated by roughly one bough.
		// Large opaque patches get the deepest lobes. Holes, bark and sparse
		// twigs should never be inflated just to complete a sphere.
		struct Patch {
			float x, y, r;
		};

		std::vector<Patch> patches;
		std::vector<float> score(mask.size());
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				const int p = (y + 1) * pitch + x + 1;
				if (!mask[p] || foot - x - y < skirt) {
					continue;
				}
				const float cover = pine ? 1.f : leaves[p];
				const float dx = x - cx, dy = y - cy;
				score[p] = cover * (1.f + .26f * std::min(mask[p], 6.f)) / (1.f + .00022f * (dx * dx + dy * dy));
			}
		}
		for (int j = 0; j < 12; ++j) {
			const auto best = std::max_element(score.begin(), score.end());
			if (*best < .81f) {
				break;
			}
			const int   i = int(best - score.begin());
			const int   x = i % pitch - 1, y = i / pitch - 1;
			const float r = clump * (.78f + .28f * ease((*best - .8f) / 1.4f));
			patches.push_back({float(x), float(y), r});
			const int reach = int(r * 1.65f) + 1;
			for (int v = std::max(0, y - reach); v <= std::min(h - 1, y + reach); ++v) {
				for (int u = std::max(0, x - reach); u <= std::min(w - 1, x + reach); ++u) {
					const float d2 = (x - u) * (x - u) + (y - v) * (y - v);
					score[(v + 1) * pitch + u + 1] *= ease((d2 / (r * r) - .65f) * .5f);
				}
			}
		}
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				const int p = (y + 1) * pitch + x + 1;
				if (!mask[p]) {
					continue;
				}
				const float row   = foot - x - y;
				const float taper = ease((row - skirt + 4) / skirtWidth) * ease((peak - row - .14f * peak) / (.30f * peak));
				if (taper <= 0) {
					continue;
				}
				const float side  = .5f * ((x - cx) - (y - cy)) / span;
				const float along = ((x - cx) + (y - cy)) / height;
				const float q0    = 1.f - .90f * side * side - .80f * along * along;
				const float shell = std::sqrt(.5f * (q0 + std::sqrt(q0 * q0 + .0144f)));
				float       tuft  = 0;
				for (const auto& b : patches) {
					const float dx = x - b.x, dy = y - b.y;
					const float q = (dx * dx + dy * dy - .18f * (dx + dy) * (dx + dy)) / (b.r * b.r);
					// Blend overlapping lobes without a crease where their
					// heights intersect. A cubic norm keeps their shape.
					const float a = ease(1.f - .80f * q);
					tuft += a * a * a;
				}
				tuft              = std::cbrt(tuft);
				const float cover = pine ? 1.f : ease((leaves[p] - .23f) / .66f);
				depth[p]          = strength * taper
									* (span * (.76f * shell - .36f) * (.3f + .7f * cover) + clump * (.59f * tuft - .18f) * cover);
			}
		}
		return depth;
	}
}    // namespace relit
