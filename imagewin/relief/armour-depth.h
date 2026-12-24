// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "scenery-depth.h"

namespace relit {
	// Loose equipment. The two tilted shield views are also placed directly
	// on the map. Paper dolls and equipped poses do not go through this path.
	inline Relief armour_profile(int shape, int frame, bool si) {
		const int f = frame & 31;
		switch (shape) {
		case 543: case 545: case 572: case 609: case 663:
			return f < 3 ? Relief::Shield : Relief::None;
		case 578:
			return f < 3 ? Relief::SpikedShield : Relief::None;
		case 490: case 729:
			return si && f < 3 ? Relief::Shield : Relief::None;
		case 585: case 586:
			if (si) {
				return f < 3 ? Relief::Shield : Relief::None;
			}
			return f ? Relief::None : shape == 585 ? Relief::Boots : Relief::Gorget;
		case 383: return f <= int(si) ? Relief::Helm : Relief::None;
		case 542: return f < (si ? 3 : 1) ? Relief::Helm : Relief::None;
		case 1004: return f < (si ? 5 : 1) ? Relief::Helm : Relief::None;
		case 579: return f <= int(si) ? Relief::Gauntlets : Relief::None;
		case 587: return f < (si ? 7 : 2) ? Relief::Boots : Relief::None;
		}
		if (f) {
			return Relief::None;
		}
		switch (shape) {
		case 539: case 541: return Relief::Helm;
		case 638: return si ? Relief::Cuirass : Relief::Helm;
		case 569: case 570: case 571: case 573: case 666: case 836: return Relief::Cuirass;
		case 574: case 575: case 576: case 686: return Relief::Leggings;
		case 580: case 835: return Relief::Gauntlets;
		case 584: return Relief::Gorget;
		case 353: return si ? Relief::None : Relief::Leggings;
		case 582: case 843: return si ? Relief::None : Relief::Gorget;
		case 588: return si ? Relief::None : Relief::Boots;
		case 419: return si ? Relief::Cuirass : Relief::None;
		case 996: return si ? Relief::Gorget : Relief::None;
		case 1001: return si ? Relief::Gauntlets : Relief::None;
		case 1013: return si ? Relief::Helm : Relief::None;
		default: return Relief::None;
		}
	}

	inline void armour_depth(
			const uint8* pixels, int stride, int w, int h, Relief kind, int frame, const uint8* palette,
			const std::vector<float>& d, std::vector<float>& z) {
		const bool turn = frame & 32;
		const int width = turn ? h : w, rows = turn ? w : h, pitch = w + 2;
		const auto unit = [](float t) { return std::clamp(t, 0.f, 1.f); };
		const auto arc = [&](float t) { return std::sqrt(unit(1.f - t * t)); };
		const float radius = std::max(1.f, *std::max_element(d.begin(), d.end()) - 1.f);
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				const int p = (y + 1) * pitch + x + 1;
				if (!d[p]) {
					continue;
				}
				const float u = ((turn ? y : x) + .5f) / width, v = ((turn ? x : y) + .5f) / rows;
				const int ink = pixels[y * stride + x];
				const auto* c = palette && ink < 224 ? palette + ink * 3 : nullptr;
				const float tone = c ? (c[0] + 2 * c[1] + c[2]) / 1020.f - .4f : 0.f;
				const float edge = d[p] - 1.f, bevel = unit(1.7f * edge);
				const float roll = arc(1.f - unit(edge * .39f));
				const float shell = arc(1.f - unit(edge / radius));
				float rise = 0.f;
				switch (kind) {
				case Relief::Shield:
				case Relief::SpikedShield: {
					// The upright views are sheared along opposite axes. Keep
					// the rim parallel to the face and seat its lower edge.
					const int view = frame & 31;
					const float along = view == 1 ? v : u;
					const float tilt = view ? 4.5f * unit(1.f - along * 1.16f) : 0.f;
					const float rim = arc((edge - 1.f) / .77f);
					const float boss = arc((u - .5f) * 5.f) * arc((v - .5f) * 5.f);
					rise = tilt + (view ? 2.45f : 3.65f) * shell + .85f * rim
						   + (kind == Relief::SpikedShield ? 2.8f : .45f) * boss + .38f * tone * bevel;
					break;
				}
				case Relief::Helm: {
					// Let thin plumes and horns follow their own contours.
					const float cap = arc((v - .42f) * 1.85f);
					rise = (2.1f + 3.35f * cap) * shell + .75f * roll + 1.65f * tone * bevel;
					break;
				}
				case Relief::Cuirass: {
					const float chest = arc((v - .43f) * 2.5f);
					const float shoulder = arc((v - .22f) * 5.f) * unit(5.f * std::abs(u - .5f));
					const float neck = arc((u - .5f) * 5.f) * unit(1.5f - 6.f * v);
					rise = (2.4f + 2.7f * chest - 1.8f * neck) * shell + (1.f + shoulder) * roll + tone * bevel;
					break;
				}
				case Relief::Leggings:
					rise = (2.85f + arc((v - .53f) * 7.f)) * roll + .7f * tone * bevel;
					break;
				case Relief::Boots:
					rise = (3.3f - .95f * v) * roll + .85f * tone * bevel;
					break;
				case Relief::Gauntlets:
					rise = (2.3f + .7f * arc((v - .43f) * 4.f)) * roll + .7f * tone * bevel;
					break;
				case Relief::Gorget:
					rise = 2.2f * roll + .6f * tone * bevel;
					break;
				default: break;
				}
				// Single-pixel fingers and fastening straps have no inset.
				z[p] = std::max(0.f, rise + (ink ? .32f : 0.f));
			}
		}
	}
}    // namespace relit
