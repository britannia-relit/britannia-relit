// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "scenery-depth.h"

namespace relit {
	// Moving barges are assembled from ordinary sprites. Select the piece,
	// never the invisible barge or its passengers and cargo.
	inline Relief vehicle_profile(int shape, int frame, bool si) {
		const int f = frame & 31;
		switch (shape) {
		case 199: return Relief::Mast;
		case 251: return Relief::Sail;
		case 405: return Relief::Hatch;
		case 150: case 680: case 700: return Relief::Deck;
		case 775: case 781: return Relief::ShipRail;
		case 791: case 1017: return Relief::Hull;
		}
		if (si) {
			// SI reuses cart and wagon numbers for people, walls,
			// mountains and creatures. Its figurehead has moved too.
			switch (shape) {
			case 248: return Relief::Prow;
			case 503: return Relief::Deck;
			case 504: return Relief::IceRaft;
			default: return Relief::None;
			}
		}
		switch (shape) {
		case 402: return Relief::Deck;
		case 665: return Relief::Prow;
		case 886: return Relief::Anchor;
		case 301: return f < 4 ? Relief::Harness : Relief::None;
		case 757: return f < 16 ? Relief::Harness : Relief::None;
		case 796: return f < 16 ? Relief::DraftHorse : Relief::None;
		case 652: return f < 8 ? Relief::CartBed : Relief::None;
		case 660: return Relief::CartBed;
		case 773: return Relief::CartRail;
		case 774: return Relief::CartWheel;
		case 436: return Relief::WagonFloor;
		case 437: return Relief::WagonWheel;
		case 976: return Relief::WagonSide;
		case 975: case 977: case 978: return Relief::WagonEnd;
		case 979: return Relief::WagonRoof;
		default: return Relief::None;
		}
	}

	inline bool thin_vehicle_part(Relief r) {
		return r == Relief::Mast || r == Relief::Sail || r == Relief::Harness || r == Relief::CartRail
			   || r == Relief::ShipRail || r == Relief::CartWheel || r == Relief::WagonWheel || r == Relief::WagonRoof;
	}

	inline void vehicle_depth(
			const uint8* pixels, int stride, int w, int h, int left, int above, Relief kind, int frame, const uint8* palette,
			const std::vector<float>& distance, std::vector<float>& z, int nominal) {
		// Shape_info::get_rotated_frame transposes the sprite on quarter
		// turns. Work in the unreflected frame for both axes and hot spots.
		const bool turn = frame & 32;
		const int width = turn ? h : w, rows = turn ? w : h;
		const int pitch = w + 2;
		const auto unit = [](float t) { return std::clamp(t, 0.f, 1.f); };
		const auto arc = [&](float t) { return std::sqrt(unit(1.f - t * t)); };
		const auto light = [&](int x, int y) {
			if (!palette) {
				return .45f;
			}
			const auto* c = palette + 3 * pixels[y * stride + x];
			return (.30f * c[0] + .59f * c[1] + .11f * c[2]) / 255.f;
		};
		// Use the last painted pixel for contact. Wheels and figureheads
		// have padding outside their rims and off-centre hot spots.
		int foot = 0, rim = 0;
		if (kind == Relief::Mast || kind == Relief::Prow || kind == Relief::CartWheel || kind == Relief::WagonWheel) {
			for (int y = 0; y < h; ++y) {
				for (int x = 0; x < w; ++x) {
					if (distance[(y + 1) * pitch + x + 1]) {
						foot = std::max(foot, x + y);
						rim = std::max(rim, (kind == Relief::CartWheel) != turn ? x : y);
					}
				}
			}
		}
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				const int p = (y + 1) * pitch + x + 1;
				if (!distance[p]) {
					continue;
				}
				const float u = (turn ? y : x) + .5f, v = (turn ? x : y) + .5f;
				const float a = u / width, b = v / rows;
				const float dx = turn ? above - y : left - x, dy = turn ? left - x : above - y;
				const float edge = distance[p] - 1.f;
				const float core = 1.f - std::exp(-.51f * edge);
				const float lum = light(x, y);
				auto sample = [&](int i, int j) {
					return distance[p + i + pitch * j] ? light(x + i, y + j) : lum;
				};
				const float grain = std::clamp(lum - .25f * (sample(-1, 0) + sample(1, 0) + sample(0, -1) + sample(0, 1)),
											   -.32f, .32f);
				float rise = 0;
				switch (kind) {
				case Relief::Mast:
				case Relief::Prow: {
					const float up = .5f * (foot - x - y);
					const bool mast = kind == Relief::Mast;
					// The spar reaches beyond the seven-lift collision box.
					// Carved prows lean forward and flare at the head.
					rise = (mast ? up : .81f * up) + unit(up * .5f) * ((mast ? 2.15f : 4.2f) * core - .45f + grain);
					break;
				}
				case Relief::Sail: {
					// Each half is one tile to either side of the mast.
					// Resolve both in mast coordinates so the middle of
					// the cloth has no crease where the sprites overlap.
					const int facing = frame & 3;
					const float along = dx + (facing < 2 ? 8.f : -8.f);
					const float up = dy + (facing == 1 || facing == 2 ? 8.f : -8.f);
					const float span = unit((71.f - along) / 87.f);
					const float bow = 4.f * span * (1.f - span);
					const float billow = frame & 4 ? 1.4f * core : 6.f * bow * arc((up - 20.f) / 27.f);
					rise = std::max(0.f, up) + billow + .85f * grain;
					break;
				}
				case Relief::ShipRail: {
					// A raised gangplank is mounted one lift above the keel.
					// Its cap and the adjoining rail end at the same height.
					const float cap = std::min(12.f, float(nominal));
					const float side = unit((u - .25f * width) / (.75f * width));
					rise = cap * (1.f - .88f * side) + .75f * core + 1.55f * grain;
					break;
				}
				case Relief::Hull:
					// Bow and stern turn the gunwale across the beam.
					rise = std::clamp(dy + .5f, 1.f, 12.f) + .9f * core - .45f + 1.5f * grain;
					break;
				case Relief::Deck:
				case Relief::CartBed:
					// Keep adjacent sheets level under the shared plank pass.
					rise = 4.f + .9f * grain;
					break;
				case Relief::IceRaft:
					rise = 3.75f + .95f * lum + 1.8f * grain;
					break;
				case Relief::Hatch:
					rise = 4.f + 1.25f * arc((edge - 1.f) / 1.7f) + 2.f * grain;
					break;
				case Relief::Anchor:
					rise = .9f + 2.8f * core + 1.1f * lum;
					break;
				case Relief::CartWheel:
				case Relief::WagonWheel: {
					// A wheel is a vertical disc, X-facing on the cart and
					// Y-facing on the wagon. Keep its axis still as it turns.
					const bool cart = kind == Relief::CartWheel;
					const float up = rim + .5f - (cart ? u : v);
					const float hub = arc((a - .5f) * 7.f) * arc((b - .5f) * 7.f);
					const float tyre = arc((edge - .85f) / 1.45f);
					rise = up + unit(up) * (1.7f * hub + .85f * tyre - .45f + 1.35f * grain);
					break;
				}
				case Relief::DraftHorse: {
					// The head is left of the withers in both original views.
					// Shape the back from the silhouette so the animated legs
					// can move while the harness stays at the same height.
					const float spine = unit((.90f - a) * 2.2f);
					const float body = 1.f - std::exp(-.18f * edge);
					const float head = unit((.45f - a) * 4.f);
					rise = spine * (10.5f + 8.5f * body + 4.f * head + .85f * grain);
					break;
				}
				case Relief::Harness:
					rise = 7.f + 2.25f * core + grain;
					break;
				case Relief::CartRail:
					rise = std::clamp(dx + .5f, 0.f, 8.f) + 1.25f * core + 1.4f * grain;
					break;
				case Relief::WagonFloor:
					rise = std::clamp(std::min(dx, dy) + .5f, 0.f, 12.f) + grain;
					break;
				case Relief::WagonEnd:
				case Relief::WagonSide: {
					const float face = kind == Relief::WagonSide ? dy : dx;
					rise = std::clamp(face + .5f, 0.f, 20.f) + core - .45f + 1.55f * grain;
					break;
				}
				case Relief::WagonRoof: {
					// The painted ridge crosses both halves at the same row.
					// Match the eaves and pitch without beveling the join.
					const float slope = b < .29f ? b / .29f : (1.f - b) / .71f;
					rise = 1.f + 12.f * slope + 1.85f * grain;
					break;
				}
				default: break;
				}
				z[p] = std::max(0.f, rise);
			}
		}
	}
}    // namespace relit
