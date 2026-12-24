// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "scenery-depth.h"

namespace relit {
	inline bool weapon_relief(Relief r) {
		return r >= Relief::Sword && r <= Relief::Shot;
	}

	// Loose objects only. Actor::paint_weapon uses the actor stamp, and
	// thrown weapons use separate direction frames starting at eight.
	inline Relief weapon_profile(int shape, int frame, bool si) {
		const int f = frame & 31;
		switch (shape) {
		case 417: case 554: case 556: case 558: case 568: case 722: case 723:
			return f == 0 || f >= 24 ? Relief::ArrowBundle : Relief::None;
		case 560: case 948:
			return !si && (f == 0 || f >= 24) ? Relief::ArrowBundle : Relief::None;
		case 591:
			if (si) {
				return f == 0 || f >= 24 ? Relief::ArrowBundle : Relief::None;
			}
			return f == 0 ? Relief::Dagger : Relief::None;    // Main gauche.
		case 565:
			return !si && f == 0 ? Relief::Shot : Relief::None;
		case 581:
			return !si && f < 8 ? Relief::Shot : Relief::None;
		case 668:
			// The sword blank changes colour as it heats, and BG also
			// has a second set of frames after the blade is shaped.
			return f < (si ? 5 : 16) ? Relief::Sword : Relief::None;
		case 615:
			return !si && f < 2 ? Relief::Dagger : Relief::None;
		case 548:
			// SI sceptre and BG Hoe of Destruction.
			if (si) {
				return f < 2 ? Relief::Wand : Relief::None;
			}
			return f == 0 ? Relief::HandTool : Relief::None;
		case 452: case 476:
			return si && f < 2 ? Relief::Wand : Relief::None;
		}
		if (f != 0) {
			return Relief::None;
		}
		switch (shape) {
		case 547: case 551: case 567: case 599: case 602: case 604: case 608: case 637:
			return Relief::Sword;
		case 564: case 594: case 636:
			return Relief::Dagger;
		case 592: case 603:
			return Relief::Polearm;
		case 552: case 593: case 601:
			return Relief::Axe;
		case 557: case 590: case 600: case 623: case 659:
			return Relief::Hammer;
		case 596:
			return Relief::Flail;
		case 597: case 606:
			return Relief::Bow;
		case 598:
			return Relief::Crossbow;
		case 553: case 563: case 629: case 630: case 771: case 792:
			return Relief::Wand;
		case 474: case 549: case 622: case 662:
			return Relief::Cord;
		case 589: case 605: case 618: case 620: case 624: case 625: case 626:
			return Relief::HandTool;
		}
		if (si) {
			switch (shape) {
			case 231: case 520: case 535: case 710: case 806: return Relief::Sword;
			case 241: case 489: case 640: case 926: return Relief::Wand;
			case 508: case 942: return Relief::Hammer;
			case 711: return Relief::Bow;
			case 990: return Relief::Axe;
			}
		} else {
			switch (shape) {
			case 278: return Relief::Musket;
			case 559: case 635: case 707: return Relief::Sword;
			case 561: return Relief::Dagger;
			case 550: case 562: case 614: return Relief::HandTool;
			case 647: return Relief::Crossbow;
			case 885: return Relief::Wand;
			}
		}
		return Relief::None;
	}

	// Work in the painted mask, independent of the collision box. Many
	// shafts are only one coloured pixel between two dark outlines.
	inline void weapon_depth(
			const uint8* pixels, int stride, int w, int h, Relief kind, int frame, const uint8* palette,
			const std::vector<float>& d, std::vector<float>& z) {
		const bool turn = frame & 32;
		const int width = turn ? h : w, rows = turn ? w : h, pitch = w + 2;
		const auto unit = [](float t) { return std::clamp(t, 0.f, 1.f); };
		const auto arc = [&](float t) { return std::sqrt(unit(1.f - t * t)); };
		const auto along = [&](float a, float b) {
			if (rows > 2 * width) {
				return b;
			}
			return width > 2 * rows ? a : .5f * (a + b);
		};
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				const int p = (y + 1) * pitch + x + 1;
				if (!d[p]) {
					continue;
				}
				const float u = (turn ? y : x) + .5f, v = (turn ? x : y) + .5f;
				const float a = u / width, b = v / rows, t = along(a, b);
				const int ink = pixels[y * stride + x];
				const auto* c = palette ? palette + ink * 3 : nullptr;
				// Palette cycling animates colour, never the relief.
				const float detail = c && ink < 224 ? (c[0] + 2 * c[1] + c[2]) / 1020.f - .4f : 0.f;
				const float edge = d[p] - 1.f;
				const float core = unit(edge * .68f);
				const float roll = arc(1.f - core);
				const float bevel = unit(edge * 1.65f);
				const float body = unit(edge / 3.f);
				float rise = 0.f;
				switch (kind) {
				case Relief::Sword:
				case Relief::Dagger: {
					// From point to pommel, including the vertical swords
					// and horizontal blank. Keep the two blade facets shallow.
					const bool short_blade = kind == Relief::Dagger;
					const float guard = short_blade ? .57f : width > 2 * rows ? .76f : .71f;
					const float bar = arc((t - guard) * std::max(width, rows) / 1.6f);
					const float pommel = arc((t - .93f) / .075f);
					const float blade = (.8f * bevel + .9f * core + .25f * body) * unit(t * 9.f);
					const float grip = (1.9f + .62f * pommel) * roll;
					rise = (t < guard ? blade : grip) + 1.15f * bar * bevel;
					break;
				}
				case Relief::Polearm: {
					const float head = width > 35 ? .36f : .24f;
					const float collar = arc((t - head) * width / 1.4f);
					rise = t < head ? .85f * bevel + 1.35f * core : 1.85f * roll;
					rise += .7f * collar * bevel;
					break;
				}
				case Relief::Axe:
				case Relief::Hammer: {
					// The double axe and mace stand vertically in the art.
					const float pos = width == 16 && rows == 17 ? b : t;
					const float head = unit((.52f - pos) * 7.f);
					const float crown = kind == Relief::Axe ? .9f * bevel + 2.2f * body : 2.3f * roll + 1.3f * body;
					rise = head * crown + (1.f - head) * 2.f * roll;
					break;
				}
				case Relief::Flail:
					// Ball, fine chain and diagonal handle.
					rise = b > .69f ? 3.8f * arc(1.f - body) : a < .4f ? .38f + .8f * bevel : 1.9f * roll;
					break;
				case Relief::Bow: {
					const float grip = arc((t - .5f) / .14f);
					// The upright bow has a vertical string on the right.
					// The other string runs between the tips at opposite corners.
					const bool string = rows > width ? u > width - 1.f : std::abs(u - v) < 1.f;
					rise = string && !ink ? .75f * arc(2.f * t - 1.f) : (1.65f + grip) * roll;
					break;
				}
				case Relief::Crossbow: {
					const float stock = width > rows ? arc((u - .5f * width) / 3.f) : arc((a + b - 1.f) * 5.f);
					rise = 1.3f * roll + 1.45f * stock * bevel + .55f * body;
					break;
				}
				case Relief::Musket:
					rise = a < .32f ? 2.3f * roll + .6f * body : 1.85f * roll;
					break;
				case Relief::Wand:
					rise = 1.8f * roll + unit((.35f - t) * 6.f) * (1.1f * body + .55f * bevel);
					break;
				case Relief::Cord:
					rise = .95f * roll + 1.25f * body;
					break;
				case Relief::HandTool:
					rise = 1.7f * roll + .8f * body;
					break;
				case Relief::ArrowBundle: {
					// Frame 24 is a single shaft. In larger bundles adjacent
					// shafts sometimes share a colour. Keep a shallow groove
					// between them, fading out at the tips and feathers.
					const float bundle = unit(((frame & 31) - 24.f) / 7.f);
					const float stack = bundle * arc(2.f * a - 1.f);
					const float groove = ink ? arc((std::fmod(u, 2.5f) - 1.25f) / .85f) : 1.f;
					const float shaft = unit((b - .12f) * 7.f) * unit((.86f - b) * 7.f);
					rise = 1.3f * roll + stack * bevel * (1.8f - 1.35f * groove * shaft);
					break;
				}
				case Relief::Shot:
					rise = 1.45f * bevel + 1.4f * body;
					break;
				default: break;
				}
				// Diagonal centres often have only 0.414 pixels of inset.
				// Lift the painted line without thickening the black outline.
				if (ink != 0) {
					rise += .36f + .35f * detail;
				}
				z[p] = std::max(0.f, rise);
			}
		}
	}
}    // namespace relit
