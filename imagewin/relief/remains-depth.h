// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "scenery-depth.h"

namespace relit {
	inline Relief remains_profile(int shape, int frame, bool si) {
		const int f = frame & 31;
		switch (shape) {
		case 415: return Relief::Scrap;
		case 546: return f < (si ? 17 : 16) ? Relief::Shard : Relief::None;
		case 201: return si && f < 21 ? Relief::Debris : Relief::None;
		case 202:
			if (si && f < 9) {
				return f == 1 || f == 3 ? Relief::Ash : Relief::Rubble;
			}
			return Relief::None;
		case 244: return si && f < 3 ? Relief::SmallSkull : Relief::None;
		case 245: return si && f < 3 ? Relief::Skeleton : Relief::None;
		case 794: return si && f < 30 ? Relief::Limb : Relief::None;
		case 799:
			if (si && f < 19) {
				return f == 12 ? Relief::SmallSkull : Relief::Limb;
			}
			return Relief::None;
		default: return Relief::None;
		}
	}

	inline void remains_depth(
			const uint8* pixels, int stride, int w, int h, Relief kind, int frame, const uint8* palette,
			const std::vector<float>& d, std::vector<float>& z) {
		const int pitch = w + 2;
		const bool turn = frame & 32;
		const auto unit = [](float t) { return std::clamp(t, 0.f, 1.f); };
		const auto arc = [&](float t) { return std::sqrt(unit(1.f - t * t)); };
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				const int p = (y + 1) * pitch + x + 1;
				if (!d[p]) {
					continue;
				}
				const float u = (turn ? y + .5f : x + .5f) / (turn ? h : w);
				const float v = (turn ? x + .5f : y + .5f) / (turn ? w : h);
				const int ink = pixels[y * stride + x];
				const auto* c = palette && ink < 224 ? palette + ink * 3 : nullptr;
				const float light = c ? (c[0] + 2 * c[1] + c[2]) / 1020.f : .45f;
				const float edge = d[p] - 1.f;
				const float round = arc(1.f - unit(edge * .32f));
				const float bevel = unit(1.7f * edge);
				float rise = 0.f;
				switch (kind) {
				case Relief::SmallSkull: {
					// Round the vault, taper the jaw and recess the painted
					// sockets. These skulls are much smaller than BG shape 418.
					const float vault = arc((v - .34f) * 1.8f);
					rise = round * (1.3f + 3.15f * vault + 2.1f * (light - .45f));
					break;
				}
				case Relief::Skeleton: {
					// Raise the cage across the separate painted ribs without
					// filling the spaces between them. The third pose is human.
					const bool human = (frame & 31) == 2;
					const float a = u - (human ? .64f : .45f), b = v - (human ? .34f : .32f);
					const float ribs = arc((a + b) * 3.6f) * arc((a - b) * 2.3f);
					rise = (1.3f + 2.3f * light) * round + (ink ? .45f + 3.f * ribs : 0.f);
					break;
				}
				case Relief::Limb:
					rise = (3.15f + 1.4f * light) * round + .9f * unit((edge - 2.f) / 3.f);
					break;
				case Relief::Rubble: {
					// The dark lines are contacts between stones, including
					// the interior of a pile with no transparent gaps.
					const float pile = unit(edge / 8.f);
					rise = 2.7f * pile + bevel * (ink ? 1.1f + 3.4f * light : 0.f);
					break;
				}
				case Relief::Shard:
					rise = bevel * (.6f + .95f * light) + (ink ? .4f * (1.f - v) : 0.f);
					break;
				case Relief::Scrap:
					rise = (1.6f + light) * round + (ink ? .3f : 0.f);
					break;
				default: break;
				}
				z[p] = std::max(0.f, rise);
			}
		}
	}
}    // namespace relit
