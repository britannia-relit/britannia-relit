#pragma once
#include "gbuffer.h"
#include "canopy.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace relit {
	// The upright axis projects along (-1,-1). The difference x-y measures
	// distance across the tree independently of height. Use the actual opaque
	// span at each height so a tall pine tapers from its skirt to its tip.
	inline void crown_map(
			const std::vector<float>& mask, int w, int h, int left, int above, bool evergreen, std::vector<float>& z,
			std::vector<uint16>& normals, bool bough = false) {
		const int          pitch = w + 2;
		const int          foot  = left + above;
		std::vector<float> widths(std::max(foot, 0) + 1);
		int                peak = 1;
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				if (!mask[(y + 1) * pitch + x + 1]) {
					continue;
				}
				const int   row  = std::max(0, foot - x - y);
				const float side = .5f * std::abs(left - x - above + y);
				widths[row]      = std::max(widths[row], side);
				peak             = std::max(peak, row);
			}
		}
		// Smooth over the small breaks between tiers of foliage. The crown's
		// centre keeps rising all the way to the tip, even on a narrow spire.
		const int          window = std::clamp(peak / 13, 4, 16);
		std::vector<float> radius(widths.size());
		for (int i = 0; i < int(widths.size()); i++) {
			float total = 0, weight = 0;
			for (int k = std::max(0, i - window); k <= std::min(int(widths.size()) - 1, i + window); k++) {
				const float a = window + 1 - std::abs(i - k);
				total += a * widths[k];
				weight += a;
			}
			radius[i] = std::max(2.f, total / weight);
		}
		// Measure foliage density at two scales. Tiny holes between leaves
		// should not become pits, but gaps between separate boughs should.
		std::vector<float> leaves;
		if (!evergreen) {
			std::vector<float> mass(mask.size()), tmp(mask.size());
			for (size_t p = 0; p < mask.size(); ++p) {
				mass[p] = mask[p] > 0.f ? 1.f : 0.f;
			}
			for (int pass = 0; pass < 3; ++pass) {
				const int r = pass == 2 ? 5 : 2;
				for (int step : {1, pitch}) {
					for (int y = 1; y <= h; ++y) {
						for (int x = 1; x <= w; ++x) {
							const int p = y * pitch + x;
							const int u = step == 1 ? x : y, end = step == 1 ? w : h;
							float     sum = 0;
							// Panel boundaries can cut through continuous leaves.
							// Extend the edge there instead of inventing a crease.
							for (int i = -r; i <= r; ++i) {
								const int v = std::clamp(u + i, 1, end);
								if (bough || u + i == v) {
									sum += mass[p + (v - u) * step] * (r + 1 - std::abs(i));
								}
							}
							tmp[p] = sum / float((r + 1) * (r + 1));
						}
					}
					mass.swap(tmp);
				}
				if (pass == 1) {
					leaves = mass;
				}
			}
			for (size_t p = 0; p < mass.size(); ++p) {
				leaves[p] = .45f * leaves[p] + .55f * mass[p];
			}
		}
		// A vertical trunk projects one pixel up and left per unit of
		// height. Restore that slope on conifers and shorter trees, fading
		// back to the existing profile across the larger broadleaf crowns.
		const float compact = std::clamp((110.f - peak) / 16.f, 0.f, 1.f);
		const float rise    = evergreen ? 1.f : .87f + .12f * compact;
		const auto  volume = bough ? std::vector<float>{} : canopy_relief(mask, w, h, left, above, peak, evergreen, radius, leaves);
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				const int p = (y + 1) * pitch + x + 1;
				if (!mask[p]) {
					continue;
				}
				const int   row   = std::max(0, foot - x - y);
				const float t     = float(row) / peak;
				const float side  = .5f * (left - x - above + y);
				const float r     = radius[row];
				const float u     = std::clamp(side / (1.1f * r), -1.f, 1.f);
				const float arc   = std::sqrt(std::max(.01f, 1.f - .96f * u * u));
				const float taper = std::min(1.f, t * 5.f);
				const float along = .5f * row;
				// A curved cross section with a small central rise, and shoulders
				// receding much more than the centre advances. No flat top limit.
				const float depth  = rise * along + taper * r * ((evergreen ? .8f : .7f) * (arc - 1.f) + .115f);
				z[p]               = std::max(0.f, depth);
				const float across = -u * (evergreen ? .8f : .7f);
				float       front  = arc * (.95f - (evergreen ? .68f : 1.04f) * t);
				float       up     = .22f + (evergreen ? .44f : 1.f) * t * t;
				float       nx = front + across, ny = front - across;
				if (!evergreen) {
					const float dx = leaves[bough && x == w - 1 ? p : p + 1] - leaves[bough && !x ? p : p - 1];
					const float dy = leaves[bough && y == h - 1 ? p : p + pitch] - leaves[bough && !y ? p : p - pitch];
					if (bough) {
						// A section attached high on a trunk already has the
						// trunk's lift. Add only its own arch and leaf clusters.
						z[p] = 1.f + 10.f * leaves[p] + 6.f * t * arc;
						nx   = .18f + .3f * across;
						ny   = .18f - .3f * across;
						up   = .92f;
					} else {
						const float cover = std::clamp((t - .18f) * 3.f, 0.f, 1.f) * std::min(1.f, (1.f - t) * 3.f);
						z[p]              = std::max(0.f, depth + cover * (6.f * leaves[p] - 2.2f));
					}
					const float strength = bough ? 2.45f : 2.f * taper;
					nx -= strength * dx;
					ny -= strength * dy;
				}
				if (!bough) {
					// Differentiate the same depth used for parallax. Never
					// borrow height from the clear sky between leaves.
					auto slope = [&](int step) {
						const float a = mask[p - step] ? volume[p - step] : volume[p];
						const float b = mask[p + step] ? volume[p + step] : volume[p];
						return std::clamp(.23f * (b - a), -.58f, .58f);
					};
					z[p]             = std::max(0.f, z[p] + volume[p]);
					const float tilt = .5f * (rise - (evergreen ? .92f : .87f)) * taper;
					nx += tilt - slope(1);
					ny += tilt - slope(pitch);
				}
				normals[y * w + x] = uint16(Gbuf::pack_normal(nx, ny, up));
			}
		}
	}
}    // namespace relit
