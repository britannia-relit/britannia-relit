// SPDX-License-Identifier: GPL-2.0-or-later
// Indexed sampling shared by the cyclops stride, turn and attack.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace relit::swing {
	constexpr int     size = 80, origin = 68;
	constexpr uint8_t clear = 255;
	using Pixels            = std::array<uint8_t, size * size>;

	inline bool skin(int v) {
		return v >= 178 && v <= 191;
	}

}    // namespace relit::swing

namespace relit::gait {
	using swing::clear;
	using swing::Pixels;
	using swing::size;

	// Signed chamfer distance in thirds of a pixel. Blend the outlines of
	// two registered views independently of their painted surface, so that
	// a passing arm has a single silhouette even against the background.
	using Field = std::array<int16_t, size * size>;

	inline void distance_field(const Pixels& src, Field& d) {
		d.fill(96);
		for (int j = 1; j < size - 1; ++j) {
			for (int i = 1; i < size - 1; ++i) {
				const int k = j * size + i;
				for (int delta : {-1, 1, -size, size}) {
					if ((src[k] == clear) != (src[k + delta] == clear)) {
						d[k] = 1;
					}
				}
			}
		}
		for (int sign : {1, -1}) {
			for (int i = size + 1; i < size * (size - 1) - 1; ++i) {
				const int k = sign > 0 ? i : size * size - 1 - i;
				d[k]        = std::min(
                        {int(d[k]), d[k - sign] + 3, d[k - sign * size] + 3, d[k - sign * (size - 1)] + 4,
								d[k - sign * (size + 1)] + 4});
			}
		}
		for (int i = 0; i < size * size; ++i) {
			if (src[i] == clear) {
				d[i] = -d[i];
			}
		}
	}

	// Mix lightness before rounding to a palette entry. The numbered
	// ramps in this shape run from light to dark. A single moving edge
	// can cover skin, outline and cloth in the same footprint.
	struct Paint {
		float   weight = 0, light = 0, cloth = 0, peak = 0, outline = 0;
		uint8_t ink     = clear;
		bool    uniform = true;

		void add(uint8_t c, float w) {
			if (c == clear || w <= 0) {
				return;
			}
			if (ink != clear && ink != c) {
				uniform = false;
			}
			if (w > peak) {
				ink  = c;
				peak = w;
			}
			weight += w;
			if (c == 0) {
				outline += w;
			}
			if (swing::skin(c)) {
				light += w * (192 - c);
			} else if (c >= 109 && c <= 116) {
				light += w * (1 + 1.4f * (116 - c));
				cloth += w;
			} else if (c == 15) {
				light += 16 * w;
			} else if (c != 0) {
				light += w * 2.35f;
			}
		}

		uint8_t finish() const {
			if (uniform || peak >= .92f * weight) {
				return ink;
			}
			const float softness = 1 - peak / weight;
			const float average  = light / weight;
			// Counter lost contrast on fractional texels without sharpening the original keys.
			const float value = average + softness * std::clamp(.24f * (average - 7.f), -1.6f, 1.35f) - outline * .85f;
			if (value < .8f || outline > .62f * weight) {
				return 0;
			}
			if (value > 15.f) {
				return 15;
			}
			if (cloth > .44f * weight) {
				return uint8_t(std::clamp(116 - int(std::round((value - 1) / 1.4f)), 109, 116));
			}
			if (!swing::skin(ink) && ink != 0 && ink != 15 && value < 5) {
				return ink;
			}
			return uint8_t(std::clamp(192 - int(std::round(value)), 178, 191));
		}
	};

	inline Pixels contours(const Pixels& a, const Pixels& b, float t) {
		// Only ink newly exposed edges. Fade out the extra outline
		// as we reach the original painted boundary on either side.
		const float ink_width = 1.6f * (4 * t * (1 - t));
		Field       da, db;
		distance_field(a, da);
		distance_field(b, db);
		Pixels out;
		out.fill(clear);
		for (int y = 1; y < size - 1; y++) {
			for (int x = 1; x < size - 1; x++) {
				const int k = y * size + x;
				// Boundary pixels all start at +/-1. Include the local
				// slope so a whole run of pixels does not flip at t = .5.
				auto edge = [k](const Field& d) {
					return .52f * d[k] + .12f * (d[k - 1] + d[k + 1] + d[k - size] + d[k + size]);
				};
				const float dist = edge(da) * (1 - t) + edge(db) * t;
				if (dist < 0) {
					continue;
				}
				Paint paint;
				paint.add(a[k], 1 - t);
				paint.add(b[k], t);
				out[k] = paint.finish();
				if (dist < ink_width && std::abs(da[k] - db[k]) > 4 && (a[k] == clear || b[k] == clear)) {
					out[k] = 0;
				}
			}
		}
		return out;
	}

	// Close only enclosed cracks of at most four pixels. Start at the
	// top-left pixel of each candidate and stop as soon as it opens out.
	// Keep the original dark seam between overlapping limbs.
	inline void seal_cracks(Pixels& pixels) {
		for (int k = size + 1; k < size * (size - 1) - 1; ++k) {
			if (pixels[k] != clear || k % size == 0 || k % size == size - 1 || pixels[k - size] == clear
				|| pixels[k - 1] == clear) {
				continue;
			}
			int   group[5] = {k}, count = 1;
			Paint paint;
			for (int i = 0; i < count && count < 5; ++i) {
				for (int offset : {-size, -1, 1, size}) {
					const int j = group[i] + offset;
					if (pixels[j] != clear) {
						paint.add(pixels[j], .125f);
					} else if (j < k || j >= size * (size - 1) || j % size == size - 1 || j % size == 0) {
						count = 5;
						break;
					} else if (std::find(group, group + count, j) == group + count) {
						group[count++] = j;
						if (count == 5) {
							break;
						}
					}
				}
			}
			if (count <= 4) {
				const auto shade = paint.outline > 0 ? 0 : paint.finish();
				for (int i = 0; i < count; ++i) {
					pixels[group[i]] = shade;
				}
			}
		}
	}
}    // namespace relit::gait
