// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "scenery-depth.h"

namespace relit {
	// Only the matching artwork is shared. In Serpent Isle, 160 is a gate,
	// 685 is a grapevine and 1021 is a berry bush.
	inline Relief natural_profile(int shape, int frame, bool si) {
		const int f = frame & 31;
		switch (shape) {
		case 163:
			return f <= 2 ? Relief::StandingStone : Relief::Boulder;
		case 634:
			return Relief::StandingStone;
		case 894:
			if (f == 0 || f == 5) {
				return Relief::Boulder;
			}
			return f >= 2 && f <= 4 ? Relief::StandingStone : Relief::Marble;
		case 309: case 315:
			return Relief::Fallen;
		case 313:
			return Relief::Stump;
		case 314:
			return Relief::Weeds;
		case 320:
			return Relief::Briar;
		case 321:
			return f == 11 ? Relief::Fallen : Relief::Reeds;
		case 323:
			return Relief::Reeds;
		case 423:
			return Relief::Crop;
		case 611:
			return si ? Relief::None : Relief::Pads;
		case 671: case 960: case 993:
			return Relief::Mushroom;
		case 672:
			return Relief::Shrub;
		case 673: case 999:
			return Relief::LeafyPlant;
		case 922:
			return f >= 2 && f <= 22 ? Relief::Sapling : Relief::Briar;
		}
		if (si) {
			switch (shape) {
			case 154: return Relief::Blades;
			case 467: case 685: return Relief::LeafyPlant;
			case 1021: return Relief::Briar;
			}
		} else {
			switch (shape) {
			case 160: return Relief::LeafyPlant;
			case 302: return Relief::Pumpkin;
			case 669: return Relief::Cactus;
			case 817: return f == 1 ? Relief::Cactus : Relief::Mushroom;
			}
		}
		return Relief::None;
	}

	// Keep the wall's original depth at the lip, foot and sprite boundary.
	// Only the exposed faces limit the rise along the projected diagonal.
	inline float cave_height(int east, int south, int nominal, int joins, float edge, float relief) {
		// At an inside corner the visible wall is the union of the two
		// faces. Extending the top across the opening leaves a hanging wedge.
		const int side = joins == 3 ? std::max(east, south) : std::min(joins & 1 ? nominal : east, joins & 2 ? nominal : south);
		const int rise = std::clamp(side, 0, nominal);
		const float fade = std::clamp(std::min({edge - 1.f, float(rise - 1), float(nominal - rise)}) / 3.f, 0.f, 1.f);
		return rise + fade * std::clamp(relief, -2.5f, 2.5f);
	}

	// Runs only on a frame cache miss. The distance field has a one-pixel
	// transparent border. Use the same border for all neighbouring samples.
	inline bool natural_depth(
			const uint8* pixels, int stride, int w, int h, int left, int above, Relief kind, int frame, const uint8* palette,
			const std::vector<float>& d, std::vector<float>& z, int nominal, int joins) {
		const int pitch = w + 2;
		std::vector<float> tone(d.size());
		int ink = -1, second = -1;
		bool textured = false;
		float mean = 0;
		int count = 0;
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				const int p = (y + 1) * pitch + x + 1;
				if (!d[p]) {
					continue;
				}
				const int index = pixels[y * stride + x];
				if (ink < 0) {
					ink = index;
				} else if (index != ink && second < 0) {
					second = index;
				} else if (index != ink && index != second) {
					textured = true;
				}
				const auto* c = palette ? palette + index * 3 : nullptr;
				tone[p] = c ? (c[0] + 2 * c[1] + c[2]) / 1020.f : .4f;
				mean += tone[p];
				++count;
			}
		}
		// The dark one- and two-ink cavern cutouts are occluders.
		if (!count || (kind == Relief::CaveRock && !textured)) {
			return false;
		}
		mean /= count;
		auto blur = [pitch](const std::vector<float>& field, int p) {
			return (4 * field[p] + field[p - 1] + field[p + 1] + field[p - pitch] + field[p + pitch]) * .125f;
		};
		if (kind == Relief::CaveRock) {
			for (int y = 0; y < h; ++y) {
				for (int x = 0; x < w; ++x) {
					const int p = (y + 1) * pitch + x + 1;
					if (d[p]) {
						const float detail = 9.f * (blur(tone, p) - mean) + 1.5f * (tone[p] - mean);
						z[p] = cave_height(left + 1 - x, above + 1 - y, nominal, joins, d[p], detail);
					}
				}
			}
			return true;
		}

		// Each connected clump gets its own foot and width. A second
		// mushroom in the same sprite must not stand on the first one.
		std::vector<uint8> visited(d.size());
		std::vector<int> clump;
		for (int seed = 0; seed < int(d.size()); ++seed) {
			if (!d[seed] || visited[seed]) {
				continue;
			}
			clump.clear();
			clump.push_back(seed);
			visited[seed] = 1;
			int foot = 0, tip = w + h;
			float radius = 1;
			for (size_t j = 0; j < clump.size(); ++j) {
				const int p = clump[j], sum = p % pitch + p / pitch - 2;
				foot = std::max(foot, sum);
				tip = std::min(tip, sum);
				radius = std::max(radius, blur(d, p));
				for (int step : {-pitch - 1, -pitch, -pitch + 1, -1, 1, pitch - 1, pitch, pitch + 1}) {
					if (d[p + step] && !visited[p + step]) {
						visited[p + step] = 1;
						clump.push_back(p + step);
					}
				}
			}
			const int root = std::min(foot, left + above);
			const float span = std::max(1.f, .5f * (root - tip));
			for (int p : clump) {
				const int x = p % pitch - 1, y = p / pitch - 1;
				const int index = pixels[y * stride + x];
				const float up = std::max(0.f, .5f * (root - x - y));
				const float thick = std::max(0.f, blur(d, p) - .45f);
				const float t = thick / radius;
				const float dome = t * (2.f - t);
				const float bend = 1.f - std::exp(-.55f * thick);
				const float grain = tone[p] - mean;
				float rise = 0;
				switch (kind) {
				case Relief::StandingStone: {
					const float high = std::min(.85f * span, 1.24f * nominal);
					const float shoulder = std::clamp(up / std::max(1.f, high), 0.f, 1.f);
					rise = high * shoulder * (1.55f - .55f * shoulder) * (.66f + .34f * dome) + 2.8f * grain;
					break;
				}
				case Relief::Crop:
					// The brown square under young crops is painted soil.
					if (index >= 141 && index <= 147) {
						continue;
					}
					rise = .83f * std::max(0.f, up - 2.f) + 2.1f * bend + 1.3f * grain;
					break;
				case Relief::Blades:
					// Grass covers a whole patch. Each blade rises from its
					// own base, not from the far corner of the entire tile.
					rise = 2.2f + 1.6f * bend + 5.2f * grain + 2.f * (tone[p] - blur(tone, p));
					break;
				case Relief::Cactus:
					rise = .84f * up + 4.f * bend + 1.6f * grain;
					break;
				case Relief::LeafyPlant:
					rise = std::min(23.f, .62f * up) + 3.2f * bend + 1.6f * grain;
					break;
				case Relief::Mushroom:
					// Broad caps over a small stem. Thin pieces of a cluster
					// stay low, regardless of the parent frame's box height.
					rise = (.84f * radius + 1.3f) * dome + std::min(.23f * up, 2.f) + 1.3f * grain;
					break;
				case Relief::Pumpkin:
					// Green tendrils run along the ground outside the fruit.
					rise = (index >= 163 && index <= 177 && thick < 2.f) ? bend
							: std::min(13.f, radius + 1.f) * dome + 1.7f * grain;
					if ((frame & 31) >= 6) {
						rise *= .55f;    // Collapsed fruit.
					}
					break;
				default:
					break;
				}
				z[p] = std::clamp(rise, 0.f, up * 1.1f);
			}
		}
		return true;
	}
}    // namespace relit
