// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "scenery-depth.h"

namespace relit {
	inline Relief fire_profile(int shape, int frame, bool si) {
		const int f = frame & 31;
		switch (shape) {
		case 825: return f < (si ? 10 : 9) ? Relief::Campfire : Relief::None;
		case 895: return f < 16 ? Relief::Flame : Relief::None;
		case 739: return f < (si ? 4 : 8) ? Relief::Firepit : Relief::None;
		// Both resting oil flasks. Keep the throwing directions separate.
		case 782: return !si && f < 2 ? Relief::Vessel : Relief::None;
		case 159: return si && f > 0 && f < 17 ? Relief::FireJet : Relief::None;
		case 289: return si && f < 12 ? Relief::Flame : Relief::None;
		case 561: return si && f < 16 ? Relief::Flame : Relief::None;
		case 796: return si && f < 4 ? Relief::RoastingSpit : Relief::None;
		case 992: return si && f < 12 ? Relief::BurningUrn : Relief::None;
		default: return Relief::None;
		}
	}

	// Project up from the base of the painted flame. Local thickness rounds
	// each tongue and vanishes at a spark. Cycling fire colours never move it.
	inline void fire_depth(
			int w, int h, int left, int above, Relief kind, int frame,
			const std::vector<float>& d, std::vector<float>& z) {
		const int f = frame & 31, pitch = w + 2;
		const bool turn = frame & 32;
		const auto unit = [](float t) { return std::clamp(t, 0.f, 1.f); };
		const auto arc = [&](float t) { return std::sqrt(unit(1.f - t * t)); };
		int foot = 0;
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				if (d[(y + 1) * pitch + x + 1]) {
					foot = std::max(foot, x + y);
				}
			}
		}
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				const int p = (y + 1) * pitch + x + 1;
				if (!d[p]) {
					continue;
				}
				const float east = turn ? above - y : left - x;
				const float south = turn ? left - x : above - y;
				const float up = .5f * (foot - x - y);
				const float core = 1.f - std::exp(-.38f * (d[p] - 1.f));
				// Taper from the broad base to the separated tips. The
				// diagonal cross section rounds even a narrow fork of fire.
				const float plume = .97f * std::max(0.f, up - 1.5f) + 4.5f * core;
				float rise = plume;
				switch (kind) {
				case Relief::Campfire:
					// Cold fuel, coals, ignition and then the open flame.
					if (f < 3) {
						rise = (2.4f + .7f * f) * core;
					} else if (f >= 6 && f <= 8) {
						// The last sparks narrow to a single diagonal line.
						rise = .92f * up + 1.85f * core;
					} else if (f == 9) {
						rise = std::max(3.2f * core, .48f * plume);
					}
					break;
				case Relief::FireJet:
					// Horizontal jet. Align the nozzle across shrinking frames.
					rise = 5.f + .52f * (south - 10.f) + 2.5f * core + .8f * arc((east - 34.f) / 3.f);
					break;
				case Relief::RoastingSpit: {
					// The supporting stones, coals and spit have different
					// heights. The last frame has just the stones and coals.
					const float radius = std::hypot(east - 12.f, south - 12.f);
					const float stones = 1.65f + 2.4f * arc((radius - 12.f) / 4.f);
					const float coals = 2.1f + 5.3f * arc(radius / 9.f);
					const float shaft = 10.5f + .42f * (south - 21.f) + 2.6f * core;
					const float metal = f == 3 ? 0.f : unit((south - 14.f) * .32f);
					rise = std::max(stones, coals) * (1.f - metal) + shaft * metal;
					break;
				}
				case Relief::BurningUrn: {
					// Relative to the hotspot, the lip stays at (13,13) even
					// when the flame changes the bounds of the frame.
					const float side = .707107f * (east - south);
					const float rim = std::hypot(east - 13.f, south - 13.f);
					const float bowl = 8.3f * arc(side / 10.5f) + 1.3f * arc((rim - 7.f) / 1.5f);
					rise = std::max(bowl, 8.f + .78f * (up - 10.f) + 2.7f * core);
					break;
				}
				default: break;
				}
				if (kind != Relief::FireJet) {
					const bool flame = kind == Relief::Flame || (kind == Relief::Campfire && f >= 3 && f <= 8);
					rise = std::min(rise, up * (flame ? 1.55f : 1.15f));
				}
				z[p] = std::max(0.f, rise);
			}
		}
	}
}    // namespace relit
