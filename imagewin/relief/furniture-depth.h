// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "scenery-depth.h"

namespace relit {
	// Keep the game-specific aliases here. In SI one of the rope ladders
	// became a book, and the other became a basin.
	inline Relief furniture_profile(int shape, int frame, bool si) {
		const int f = frame & 31;
		switch (shape) {
		case 677:
			return !si && f == 0 ? Relief::WheatSack : Relief::None;    // SI stockings.
		case 1023:
			return !si && f < 6 ? Relief::Hay : Relief::None;    // SI Silver Tree.
		case 261:
			return f < 16 ? Relief::Loom : Relief::None;
		case 651:
			return f < 4 ? Relief::SpinningWheel : Relief::None;
		case 689:
			return f < 2 ? Relief::Harpsichord : Relief::None;
		case 690:
			if (si && (f == 1 || f == 2)) {
				return Relief::InstrumentStand;
			}
			return f == 0 ? Relief::Xylophone : Relief::None;
		case 949: case 950:
			return f < 3 ? Relief::WinchDrum : Relief::None;
		case 801:
			return f == 0 || (si && f == 1) ? Relief::Backpack : Relief::None;
		case 802:
			return f <= 1 ? Relief::Bag : Relief::None;
		case 803:
			return f == 0 || (si && f == 1) ? Relief::Basket : Relief::None;
		case 810:
			// A watering can shares the bucket shape. SI adds two brass
			// buckets followed by a solid rectangle of transform ink.
			if (f == 6) {
				return Relief::WateringCan;
			}
			return f < 6 || (si && f <= 8) ? Relief::Bucket : Relief::None;
		case 995:
			return f <= 5 ? Relief::Cauldron : Relief::None;
		case 258:
			return f == 0 ? Relief::Keg : Relief::None;
		case 434:
			return f == 0 ? Relief::Cask : Relief::None;
		case 656:
			return f == 0 ? Relief::WinePress : f == 1 ? Relief::WineTub : Relief::None;
		case 740:
			return si && f < 14 ? Relief::WinePress : Relief::None;    // BG well winch.
		case 282: case 821:
			return Relief::Picture;
		case 311: case 409:
			// The winged orb stands on a plinth. The other trophies
			// project from one of the two visible faces of a wall.
			if (shape == 311 && f == 0) {
				return Relief::StandingTrophy;
			}
			return (shape == 311) != bool(frame & 32) ? Relief::TrophySouth : Relief::TrophyEast;
		case 702:
			return !si && f < 4 ? Relief::Cannon : Relief::None;
		case 703:
			return !si && f == 0 ? Relief::Cannonball : Relief::None;
		case 745:
			return Relief::Harp;
		case 691:
			return si ? Relief::None : Relief::Harp;    // BG lyre, SI goblin.
		case 506:
			return si ? Relief::Harp : Relief::None;
		case 307: case 336: case 338: case 435: case 481: case 526: case 595: case 701: case 889: case 997:
			return Relief::Fixture;
		case 535:
			return si ? Relief::None : Relief::Fixture;
		case 340: case 616: case 628: case 681: case 682: case 824: case 839:
			return Relief::Vessel;
		case 754:
			return si ? Relief::None : Relief::Vessel;
		case 300:
			return Relief::Utensil;
		case 388:
			return si ? Relief::None : Relief::Utensil;    // SI stair tiles.
		case 377:
			return Relief::Food;
		case 658:
			return !si && f < 3 ? Relief::Dough : Relief::None;    // SI automaton.
		case 404:
			return si && f < 5 ? Relief::Meal : Relief::None;
		case 944:
			return f < 3 ? Relief::Dish : Relief::Vessel;
		case 717:
			return Relief::Dish;
		case 178: case 797:
			return Relief::Paper;
		case 707: case 715:
			return si ? Relief::Paper : Relief::None;
		case 675:
			if (f == 10) {
				return Relief::ParrotStand;
			}
			// A desk set mixes papers and pens with upright accessories.
			return f == 2 || (f >= 6 && f <= 13) || f == 20 ? Relief::Paper : Relief::DeskItem;
		case 761:
			return Relief::Book;
		case 385: case 386: case 387: case 426: case 427: case 428: case 429: case 430: case 973: case 974:
			return Relief::Step;
		case 240:
			return si ? Relief::Stairwell : Relief::None;
		case 705:
			return si ? Relief::Book : Relief::Ladder;
		case 714:
			return si ? Relief::None : Relief::Ladder;
		case 283: case 407:
			return Relief::Desk;
		case 333: case 406: case 633: case 847: case 890: case 964: case 971: case 1000: case 1002: case 1003: case 1018:
			return Relief::Table;
		case 786:
			return si ? Relief::Table : Relief::None;
		case 1001:
			return si ? Relief::None : Relief::Table;
		case 292:
			// Later frames are parts of thrones, equipment and beds.
			return f < 16 ? Relief::Seat : Relief::None;
		case 897:
			return ((f >= 2 && f < 14) || (si && f == 20)) ? Relief::Seat : Relief::None;
		case 873:
			return Relief::Seat;
		case 858: case 919:
			return Relief::Shelf;
		case 642:
			return Relief::Book;
		case 522: case 800:
			return Relief::Chest;
		case 188: case 483:
			return Relief::Rug;
		case 186: case 187: case 190: case 269: case 294: case 413: case 733: case 750: case 758: case 850:
			return Relief::Carpet;
		default:
			return Relief::None;
		}
	}

	// Shape 377 shares its frame order between games. Work in the painted
	// bounds, since the two games place the same food at different offsets.
	inline float food_height(Relief kind, int frame, float x, float y, float edge, float grain) {
		const int f = frame & 31;
		const auto unit = [](float t) { return std::clamp(t, 0.f, 1.f); };
		const auto dome = [&](float cx, float cy, float rx, float ry) {
			const float a = (x - cx) / rx, b = (y - cy) / ry;
			return std::sqrt(unit(1.f - a * a - b * b));
		};
		// Follow the local thickness even on narrow links, bones and stems.
		const float skin = std::sqrt(unit((edge + .18f) / 2.7f));
		const float body = dome(.46f, .44f, .51f, .52f);
		float rise;
		if (kind == Relief::Dough) {
			// Loose flour, kneaded dough, a small roll.
			rise = f == 0 ? 1.5f * skin : (f == 1 ? 5.3f : 3.6f) * body + skin;
		} else if (kind == Relief::Meal) {
			if (f < 2) {
				// Leave the plate thin at the rim and round the meat above it.
				rise = 1.25f + 6.f * dome(.53f, f ? .5f : .65f, .34f, .3f) + .65f * skin;
			} else if (f == 2) {
				rise = 2.f * skin + 3.5f * dome(.7f, .7f, .26f, .29f);
			} else {
				rise = (f == 3 ? 4.8f : 3.f) * body + skin;
			}
		} else {
			switch (f) {
			case 0: case 1: case 2: case 3:    // Bread and rolls.
				rise = 2.3f * skin + (f == 2 ? 2.f : 3.7f) * body;
				break;
			case 4: case 5: case 26: case 27:    // Pies, cheese wheel and wedge.
				rise = (f == 27 ? 2.8f : 4.4f) * skin + 1.7f * body;
				break;
			case 7: case 15: case 17: case 19: case 22:    // Narrow links and bunches.
				rise = 4.8f * skin;
				break;
			case 8: case 10: case 11: case 14: {    // Joints, on the bone.
				const float meat = f == 14 ? dome(.72f, .42f, .29f, .53f)
								 : f == 10 ? dome(.50f, .65f, .47f, .35f)
										   : dome(.61f, .56f, .40f, .44f);
				rise = 2.3f * skin + 5.3f * meat;
				break;
			}
			case 12: case 13:    // Narrow tops over a broad bulb.
				rise = 2.f * skin + 4.f * dome(.47f, .61f, .47f, .36f);
				break;
			case 18: {    // Three tapering carrots beneath the leaves.
				const float t = unit((y - .36f) / .64f);
				const auto root = [&](float centre, float radius) {
					const float side = (x - centre) / (radius * (1.f - .58f * t));
					return std::sqrt(unit(1.f - side * side));
				};
				const float roots = std::max({root(.37f + .08f * t, .09f), root(.455f + .24f * t, .115f),
											  root(.593f + .39f * t, .112f)});
				const float leaves = 3.9f * dome(.46f, .26f, .45f, .25f);
				rise = 1.8f * skin + std::max(leaves, 4.2f * roots * (1.f - .7f * t) * unit(12.f * (y - .29f)));
				break;
			}
			case 20: case 21: case 28: {    // Squash, pumpkin and melon.
				const float shell = f == 20 ? dome(.665f, .48f, .335f, .49f) : body;
				const float ribs = f == 28 ? 0.f : .55f * std::cos(31.f * x + 3.f * y * (1.f - y));
				rise = 1.8f * skin + (6.6f + ribs) * shell;
				break;
			}
			case 23:    // Raised ribs arch over a rack of meat.
				rise = skin * (4.4f + 1.05f * std::cos(24.f * (x - .62f * y))) + 1.3f * body;
				break;
			case 6: case 24: case 25:
				rise = 2.1f * skin + 1.35f * body;
				break;
			default:
				rise = 1.7f * skin + 4.f * body;
				break;
			}
		}
		return rise + .85f * grain;
	}

	// Build in the original sprite coordinates. The near faces of the
	// projected box are at X = left - x and Y = above - y. The smaller
	// value is the visible height of a vertical face along that ray.
	inline void furniture_depth(
			const uint8* pixels, int stride, int w, int h, int left, int above, Relief kind, int frame, const uint8* palette,
			const std::vector<float>& distance, std::vector<float>& z, int nominal) {
		const int pitch = w + 2;
		// Projected verticals run along (1,1). Anchor small objects
		// to their last painted pixel, including off-centre hot spots.
		int foot = 0;
		// The horizontal cask rests on its end rim. The tap projects
		// past that contact point and must stay clear of the floor.
		const bool foot_limit = kind >= Relief::Backpack && kind <= Relief::WinePress && kind != Relief::Cask;
		const bool food = kind == Relief::Food || kind == Relief::Dough || kind == Relief::Meal;
		const bool upright = food || foot_limit || kind == Relief::WheatSack || kind == Relief::Hay
							 || kind == Relief::Vessel || kind == Relief::Fixture || kind == Relief::DeskItem
							 || kind == Relief::ParrotStand || kind == Relief::StandingTrophy;
		if (upright) {
			for (int y = 0; y < h; ++y) {
				for (int x = 0; x < w; ++x) {
					if (distance[(y + 1) * pitch + x + 1]) {
						foot = std::max(foot, x + y);
					}
				}
			}
		}
		const auto unit = [](float t) { return std::clamp(t, 0.f, 1.f); };
		const auto round_bar = [&](float offset, float radius) {
			const float r = offset / radius;
			return std::sqrt(unit(1.f - r * r));
		};
		const auto light = [&](int x, int y) {
			if (!palette) {
				return .35f;
			}
			const auto* c = palette + 3 * pixels[y * stride + x];
			return (.30f * c[0] + .59f * c[1] + .11f * c[2]) / 255.f;
		};
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				const int p = (y + 1) * pitch + x + 1;
				if (!distance[p]) {
					continue;
				}
				const float u = x + .5f, v = y + .5f;
				const float edge = distance[p] - 1.f;
				const float face = std::max(0.f, std::min(left - x, above - y) + .5f);
				const float lum = light(x, y);
				auto neighbour = [&](int dx, int dy) {
					return distance[p + dx + dy * pitch] ? light(x + dx, y + dy) : lum;
				};
				const float grain = std::clamp(lum - .25f * (neighbour(1, 0) + neighbour(-1, 0)
															+ neighbour(0, 1) + neighbour(0, -1)), -.28f, .28f);
				const float bevel = unit(1.f - edge * .66f);
				float rise = 0;
				switch (kind) {
				case Relief::Step: {
					// Each sprite is one tread with its own lift. Roll the
					// nosing into the riser without tilting the level tread.
					const float nose = unit(1.f - std::abs(face - nominal) * .5f);
					rise = std::min(face, float(nominal)) - .64f * nose * nose - .52f * bevel + .94f * grain;
					break;
				}
				case Relief::Stairwell: {
					// SI's flush stair openings contain a whole descending
					// flight painted into the floor. Keep the lip near ground.
					const int f = frame & 31;
					const bool across = f < 8 ? (f & 2) == 0 : (f & 1) == 0;
					const float t = across ? u / w : v / h;
					const float along = (f & 4) ? 1.f - t : t;
					const float step = along * 4.f;
					rise = .55f + .38f * std::floor(step) + .35f * round_bar(std::fmod(step, 1.f) - .55f, .5f) + grain;
					break;
				}
				case Relief::Ladder: {
					// The ladder is assembled from short segments. Follow
					// the slant of the ropes and the three-pixel rung spacing.
					const float run = w > h ? v : u;
					const float cross = (w > h ? u : v) - .32f * run;
					const float rail = std::max(round_bar(cross - 1.f, 1.4f), round_bar(cross - 17.f, 1.4f));
					const float rung = round_bar(std::fmod(run, 3.f) - 1.5f, 1.6f);
					rise = std::min(face + .7f, nominal - 1.55f + std::max(1.65f * rail, 1.32f * rung)) + grain;
					break;
				}
				case Relief::Table:
				case Relief::Desk:
				case Relief::Shelf: {
					const float lip = unit(1.f - std::abs(face - nominal) * .62f);
					rise = std::min(face, float(nominal)) - .48f * lip - .64f * bevel + 1.3f * grain;
					if (kind == Relief::Desk && face >= nominal) {
						// Inset writing pad and the surrounding timber rail.
						const float rim = std::min({u, v, face - nominal});
						rise += .46f * round_bar(rim - 2.f, 1.55f) - .23f * unit(rim - 3.f);
					} else if (kind == Relief::Shelf && face < nominal) {
						// Recess the strip between the top and bottom rails.
						const float slot = unit(nominal - face) * unit(face - .5f);
						// Book spines occupy the narrow facing strip. Leave the
						// shelf top free for separate books placed by the game.
						const float along = (w > h ? u : v) + face;
						const float group = std::fmod(along, 12.f);
						const float gap = std::min({group, std::abs(group - 3.f), std::abs(group - 7.f),
												 std::abs(group - 9.f), 12.f - group});
						rise += slot * (.82f * unit(gap) - .68f * unit(1.f - 2.4f * lum));
					}
					break;
				}
				case Relief::Seat: {
					// The back can project beyond the seat's collision box.
					// Orient it with the facing, including reflected art.
					const int dir = (frame & 3) ^ ((frame & 32) ? 3 : 0);
					const float along = dir & 1 ? u : v;
					const float extent = dir & 1 ? w : h;
					const float back = unit((extent * .52f - along) / std::max(1.f, extent * .42f));
					const float seat = std::max(4.f, nominal * .75f);
					rise = std::min(face, seat + back * (std::min(17.f, extent * .83f) - seat));
					rise += .62f * unit(edge * .55f) - .35f * bevel + 1.12f * grain;
					break;
				}
				case Relief::Picture:
				case Relief::Harp: {
					// The wall's world coordinate stays fixed across a row
					// (or column). Follow it all the way to the upper corners.
					const bool wide = w > h;
					const float wall = wide ? above - y + 1 : left - x + 1;
					const float drop = wide ? h - 1 - y : w - 1 - x;
					if (kind == Relief::Picture) {
						rise = wall + .35f + .91f * round_bar(edge - 1.f, 1.45f) + .38f * grain;
					} else {
						// Harps also stand on the floor. Keep the thin strings
						// behind the thicker carved frame.
						rise = drop + unit(drop) * (1.45f * unit(edge / 2.f) + .48f * grain);
					}
					break;
				}
				case Relief::ParrotStand:
				case Relief::StandingTrophy: {
					// The post runs diagonally from the last painted foot.
					// Keep the narrow shaft, broaden the foot and round the
					// bird (or the winged orb) independently of the stand.
					const float up = .5f * (foot - x - y);
					const float span = std::max(1.f, .5f * foot);
					const float scale = std::min(1.f, 18.f / span);
					const float core = 1.f - std::exp(-.55f * edge);
					const float body = kind == Relief::ParrotStand ? 2.45f : 4.f;
					rise = scale * up + unit(up * .55f) * (body * core - .45f + .7f * grain);
					break;
				}
				case Relief::TrophySouth:
				case Relief::TrophyEast: {
					// The hot spot is two tiles out from the wall. The
					// plaque follows that plane, while the neck and muzzle
					// reach into the room, even past the foot of the wall.
					const bool south = kind == Relief::TrophySouth;
					const float wall = (south ? above - y : left - x) - 16.f;
					const float reach = south ? v / h : u / w;
					const float bulge = 1.f - std::exp(-.46f * edge);
					rise = std::max(wall + 1.f, 5.f - 4.5f * reach) + (.8f + 4.f * reach) * bulge + .8f * grain;
					break;
				}
				case Relief::Cannon: {
					// Rotate into the gun's local coordinates with the muzzle
					// at the start. Wheels are projected on either side of
					// the barrel. The far wheel is partly hidden by the axle.
					const bool wide = frame & 1;
					const bool horizontal = wide != bool(frame & 32);
					const float across = (horizontal ? v / h : u / w) * 37.f;
					const float along = horizontal ? u / w : v / h;
					const float run = ((frame & 3) == 1 || (frame & 3) == 2) ? 1.f - along : along;
					const float axis = wide ? 20.5f / 46.f : 17.5f / 42.f;
					const float axle = (run - axis) * (wide ? 46.f : 42.f);
					if (across >= 9 && across < 16 && run < .77f) {
						const float bore = across - 12.5f;
						const float band = round_bar(run - .065f, .05f) + round_bar(run - .625f, .065f);
						rise = 9.f - .65f * bore + (2.6f + .9f * band) * round_bar(bore, 3.8f);
					} else if (across < 9 || (across >= 21 && std::abs(axle) < 10.f)) {
						const float spoke = across - (across < 9 ? 9.f : 29.f);
						const float radius = std::hypot(spoke, .86f * axle);
						const float rim = round_bar(radius - 7.f, 1.65f);
						const float hub = round_bar(radius, 2.65f);
						// The last row is padding. The near rim touches
						// the deck on the preceding row in every facing.
						rise = unit(35.5f - across) * (7.5f - spoke + .86f * rim + 1.35f * hub);
					} else {
						// Timber trails slope from the axle to the ground.
						rise = 7.f * unit((1.f - run) / (1.f - axis)) + .7f * unit(edge);
					}
					rise += .88f * grain;
					break;
				}
				case Relief::Cannonball: {
					const float dx = 2.f * u / w - 1.f, dy = 2.f * v / h - 1.f;
					const float r = .5f * std::min(w, h);
					rise = r * (.58f + std::sqrt(unit(1.f - dx * dx - dy * dy)) - .33f * (dx + dy));
					break;
				}
				case Relief::Fixture:
				case Relief::Vessel:
				case Relief::DeskItem: {
					// Measure the cross-section perpendicular to the stem.
					// Neighbouring bottles never share a silhouette, even
					// if the renderer clips them to the same scanline.
					const float up = .5f * (foot - x - y);
					int a = 0, b = 0;
					const int step = pitch - 1;
					while (a < 9 && distance[p - (a + 1) * step]) ++a;
					while (b < 9 && distance[p + (b + 1) * step]) ++b;
					const float radius = .5f * (a + b + 1);
					const float curve = round_bar(.5f * (a - b), radius);
					const float skin = std::min(radius, 3.5f) * curve;
					const float contact = unit(up * .8f);
					rise = up + contact * (.68f * skin - .65f + .45f * grain);
					if (kind == Relief::DeskItem) {
						rise = std::min(rise, float(std::max(2, nominal)));
					}
					break;
				}
				case Relief::Dish: {
					const float lip = round_bar(edge - 1.f, 1.4f);
					rise = .66f + 1.15f * lip + .25f * grain;
					break;
				}
				case Relief::Utensil:
					rise = .8f + .62f * unit(edge) + .42f * lum;
					break;
				case Relief::Food:
				case Relief::Dough:
				case Relief::Meal: {
					const bool turn = frame & 32;
					rise = food_height(kind, frame, turn ? v / h : u / w, turn ? u / w : v / h, edge, grain);
					rise = std::min(rise, .98f * (foot - x - y));
					break;
				}
				case Relief::Paper:
					rise = .55f + .34f * unit(edge) + .24f * grain;
					break;
				case Relief::Book: {
					// A lift is four pixels. A flat book rests just one or
					// two pixels above the desk. Upright volumes expose a spine.
					const bool reflected = frame & 32;
					const int width = reflected ? h : w, rows = reflected ? w : h;
					const float across = reflected ? v / h : u / w;
					const bool open = width > rows * 1.45f;
					const float t = open ? std::abs(2.f * across - 1.f) : across;
					const float page = round_bar(t - .5f, .5f);
					rise = .85f + .95f * page - .52f * bevel + .36f * grain;
					if (!open && rows >= width + 3) {
						rise += .44f * std::min(face, 8.f);
					}
					break;
				}
				case Relief::Backpack:
				case Relief::Basket: {
					// These baskets have a hinged lid and clasp. SI also
					// supplies a second orientation of both closed containers.
					const bool pack = kind == Relief::Backpack;
					const float along = w > h ? u : v;
					const float across = w > h ? v : u;
					const float seam = pack ? 9.f : 7.5f;
					const float roll = round_bar(across - (pack ? 6.2f : 4.5f), pack ? 5.2f : 4.5f);
					const float flap = round_bar(along - 7.7f, 7.6f);
					const float clasp = round_bar(along - 8.5f, 1.45f) * round_bar(across - seam, 1.5f);
					const float straps = pack ? round_bar(std::abs(along - 8.5f) - 5.f, 1.2f) : 0.f;
					rise = (1.3f + 3.f * roll + .8f * flap + clasp + .75f * straps
							- .65f * round_bar(across - seam, 1.f) + .65f * grain) * (.57f + .43f * unit(edge));
					break;
				}
				case Relief::Bag: {
					// A narrow tied neck and a soft belly that falls away
					// towards the seam, regardless of which way the bag lies.
					const float knot = round_bar(.5f * (u + v) - 2.2f, 1.6f);
					const float belly = round_bar(.5f * (u + v) - 6.9f, 4.f);
					rise = (.6f + 3.9f * belly + 2.1f * knot) * std::sqrt(unit(.18f + .31f * edge)) + .6f * grain;
					break;
				}
				case Relief::WateringCan: {
					const float a = w > h ? u : v, b = w > h ? v : u;
					const float body = round_bar(a - 12.f, 5.f) * round_bar(b - 5.f, 5.5f);
					const float spout = round_bar(b - .49f * a - 1.6f, 2.f);
					rise = 1.6f + std::max(3.8f * body, a < 8.f ? 1.6f * spout : .9f) + grain;
					break;
				}
				case Relief::Bucket:
				case Relief::Cauldron:
				case Relief::WineTub: {
					// Cast a ray from the circular mouth down the projected
					// (1,1) axis. Its intersection with the near rim starts
					// the outside wall. Only the inside follows the fill level.
					const int f = frame & 31;
					const bool tub = kind == Relief::WineTub;
					const bool pot = kind == Relief::Cauldron;
					const bool empty = pot ? f == 0 || f == 5 : !tub && (f == 0 || f == 7);
					const float centre = tub ? 16.f : pot ? (f == 5 ? 8.4f : 9.5f) : 5.f;
					const float radius = centre - (tub ? 1.2f : .8f);
					const float top = tub ? 10.f : pot ? 8.f : f >= 7 ? 5.f : 3.8f;
					const float dx = u - centre, dy = v - centre;
					const float r = std::sqrt(dx * dx + dy * dy);
					const float side = .7071f * (dx - dy);
					const float drop = std::max(0.f, .5f * (dx + dy) - .7071f * radius * round_bar(side, radius));
					const float inside = unit((radius - r - .35f) / (empty ? .62f * radius : 1.5f));
					const float lip = round_bar(r - radius, tub ? 1.5f : 1.f);
					const float wall = unit(drop) * unit(top - drop);
					const float bulge = round_bar(drop - .5f * top, .5f * top);
					rise = top - drop - inside * (empty ? .66f * top : 1.f) + .8f * lip
						   + wall * ((pot ? 1.25f : .45f) * bulge + .54f * round_bar(drop - top + 1.5f, 1.f))
						   + grain * (.8f - .6f * inside);
					if (pot && f != 5) {
						// The far foot and the handle lie on opposite sides
						// of the diagonal, at different distances from the floor.
						const float a = (frame & 32) ? v : u, b = (frame & 32) ? u : v;
						if (b > 21.f && a < 14.f) {
							rise = std::min(rise, 24.5f - b);
						} else if (.7071f * (a - b) > radius) {
							rise = 5.f + .7f * edge;
						}
					}
					break;
				}
				case Relief::Keg:
				case Relief::Cask: {
					// The horizontal cask is turned through the other axis.
					// Intersect the convex staves with the flat end plane,
					// carrying the two iron hoops around the same curve.
					const bool stand = kind == Relief::Keg;
					const bool swap = stand == bool(frame & 32);
					const float across = swap ? v : u, along = swap ? u : v;
					const float dx = across - 18.5f;
					const float arc = round_bar(dx, 18.5f);
					const float end = 40.f + .30f * dx - 10.5f * arc;
					const float inset = end - along;
					const float hoops = std::max(round_bar(inset - 1.8f, 1.7f), round_bar(inset - 25.5f, 1.7f));
					const float staves = 10.5f * arc - .30f * dx + 1.3f * round_bar(inset - 14.f, 14.f);
					const float head = 40.f - along;
					rise = (stand ? 14.f : 11.f) + std::min(staves, head) + hoops + .85f * grain;
					if (stand && (across >= 37.f || along >= 40.f + .30f * dx + 11.f * arc)) {
						rise = std::min(4.5f, face) + .55f * grain;
					}
					if (along >= 46.f && std::abs(across - 21.5f) < 2.5f) {
						rise = (stand ? 7.f : 4.f) + round_bar(across - 21.5f, 2.5f);    // Tap.
					}
					break;
				}
				case Relief::WinePress: {
					// Register to the hotspot. The moving handle and juice
					// change the crop of SI's press during its 14-frame cycle.
					const float a = 40.f + ((frame & 32) ? v - above : u - left);
					const float b = 40.f + ((frame & 32) ? u - left : v - above);
					const float brace = round_bar(b - 14.f - std::max(0.f, a - 24.f) * .68f, 3.6f);
					const float post = round_bar(a - 33.5f, 3.8f);
					const float rim = std::max(std::abs(a - 17.f), std::abs(b - 18.f));
					rise = std::min(4.f, face);
					if (a < 31.f && b < 32.f) {
						rise = 9.5f - std::max(0.f, rim - 9.f) - 3.5f * unit((8.f - rim) * .42f);
					}
					if (b < 13.f && a < 24.f) {
						if (std::min(w, h) < 41) {
							// Hand wheel on the static press.
							const float dx = a - 9.f, dy = b - 9.f;
							const float r = std::sqrt(dx * dx + dy * dy);
							rise = 13.f + 1.6f * round_bar(r - 5.2f, 1.4f) + 2.f * round_bar(r, 2.4f);
						} else {
							// Open hopper on the animated press.
							const float rim_dist = std::max(std::abs(a - 16.f), std::abs(b - 4.5f));
							rise = 14.f - 3.5f * unit((4.5f - rim_dist) * .55f);
						}
					} else if (brace > 0.f && a < 35.f) {
						rise = 11.f + 2.6f * brace;
					} else if (post > 0.f && b < 33.f) {
						rise = std::min(11.f, 33.f - b) + 1.5f * post;
					}
					rise += .8f * grain;
					break;
				}
				case Relief::WheatSack:
				case Relief::Hay: {
					// Smooth local thickness before rounding the stuffing.
					// Loose straw, corners and the narrow tie stay low.
					const float thick = .125f * (4.f * distance[p] + distance[p - 1] + distance[p + 1]
												 + distance[p - pitch] + distance[p + pitch]) - .7f;
					const bool sack = kind == Relief::WheatSack;
					const bool sheaf = !sack && (frame & 31) >= 4;
					const float radius = sack ? 8.f : sheaf ? 9.f : 14.f;
					const float roll = round_bar(std::max(0.f, radius - thick), radius);
					const float seam = round_bar(edge - 1.6f, 1.25f);
					const float fibre = sack ? .65f * grain + .45f * seam : 1.4f * grain + 1.1f * (lum - .45f);
					rise = (sack ? 5.3f : sheaf ? 8.f : 12.f) * roll + fibre;
					if (sheaf) {
						const float along = w > h ? u : v;
						const float tie = round_bar(along - ((frame & 31) == 4 ? 23.f : 21.f), 2.f);
						rise *= 1.f - .32f * tie;
					}
					rise = std::min(rise, .5f * (foot - x - y));
					break;
				}
				case Relief::Loom: {
					// The long rails are on top. Their ends turn down the
					// projected diagonal to the two feet. The warp is behind
					// the moving shuttle and the horizontal beater.
					const float a = (frame & 32) ? v : u, b = (frame & 32) ? u : v;
					const float right = std::max(0.f, a - 26.f), front = std::max(0.f, b - 30.f);
					const float post = round_bar(std::min(std::abs(a - 4.f), std::abs(a - 26.f)), 2.4f);
					// The two games share these palette indices for the
					// orange warp and the shuttle crossing the threads.
					const int ink = pixels[y * stride + x];
					const bool warp = ink == 38;
					if (a >= 10.f && a < 25.f && b >= 6.f && b < 27.f && (b < 17.f || b >= 20.f)) {
						rise = warp ? 8.5f : ink == 11 ? 10.f : 10.8f;
					} else if (a >= 11.f && a < 26.f && b >= 30.f && b < 38.f) {
						rise = warp ? 7.5f : 5.f;
					} else {
						rise = 13.f - std::max(right, front) + .75f * post - .52f * bevel;
					}
					rise = std::min(face, rise + .75f * grain);
					break;
				}
				case Relief::SpinningWheel: {
					const float a = (frame & 32) ? v : u, b = (frame & 32) ? u : v;
					const float dx = (a - 12.f) / 11.6f, dy = (b - 8.f) / 6.6f;
					const float r = std::sqrt(dx * dx + dy * dy);
					if (r < 1.13f && b < 15.f) {
						const float hub = round_bar(r, .28f), rim = round_bar(r - .85f, .27f);
						rise = 10.2f - .71f * (b - 8.f) + 1.4f * hub + 1.1f * rim;
					} else if (a > 27.f && b < 12.f) {
						rise = 15.f - .78f * b + 1.4f * round_bar(a - 29.5f, 2.f);
					} else {
						rise = std::min(6.f, 21.5f - b) + .75f * unit(edge);
					}
					rise += .65f * grain;
					break;
				}
				case Relief::Harpsichord: {
					// Frame one is the transposed keyboard with one extra
					// pixel on a foot. Reflection can turn either pose again.
					const bool swap = bool(frame & 1) != bool(frame & 32);
					const float a = swap ? v : u, b = swap ? u : v;
					const float rim = round_bar(edge - 1.4f, 1.5f);
					if (b >= 20.f && b < 25.f && a >= 4.f && a < 24.f) {
						rise = 6.9f + .7f * round_bar(b - 22.5f, 2.6f) + (lum < .35f ? .95f : 0.f);
					} else if (b >= 25.f || a >= 26.f) {
						rise = std::min(30.5f - b, 29.5f - a);
					} else {
						const float strings = b < 15.f && b > 5.f && a > 7.f && a < 23.f ? 1.f : 0.f;
						rise = 9.f + 1.1f * rim - strings * (2.5f - 1.4f * lum);
					}
					rise += .8f * grain;
					break;
				}
				case Relief::Xylophone: {
					const float a = (frame & 32) ? v : u, b = (frame & 32) ? u : v;
					const float end = 11.f - .32f * a;
					const float bar = round_bar(std::fmod(a, 3.f) - 1.f, 1.35f);
					// Each bar ends a little sooner. Two diagonal trestles
					// continue below the bars to different contact points.
					if (b < end) {
						rise = 6.f + 1.4f * bar + .7f * round_bar(b - 2.f, 2.3f);
					} else {
						rise = std::min(5.5f, (a > 16.f ? 11.5f : 15.5f) - b);
					}
					rise += .65f * grain;
					break;
				}
				case Relief::InstrumentStand: {
					// SI's two extra instrument frames share a round head
					// with a narrow stand extending beyond it.
					const float a = h > w ? u : v, b = h > w ? v : u;
					const float dx = a - 6.5f, dy = b - 6.5f;
					const float r = std::sqrt(dx * dx + dy * dy);
					rise = r <= 6.7f ? 8.f + round_bar(r - 5.8f, 1.f) + 1.4f * round_bar(r, 5.f)
									 : std::min(7.f, 18.5f - b) + .55f * unit(edge);
					rise += .65f * grain;
					break;
				}
				case Relief::WinchDrum: {
					// The two orientations of the chain drum share a fixed
					// axle. Rotation changes the links and crank, not the feet.
					const float a = w > h ? u : v, b = w > h ? v : u;
					const float roll = round_bar(b - 12.f, 8.5f);
					const float flange = round_bar(std::abs(a - 14.f) - 6.5f, 1.8f);
					if (b >= 20.f) {
						rise = 24.5f - b;
					} else if (a > 25.f) {
						rise = 6.f + 1.5f * roll - .4f * (b - 12.f);
					} else {
						rise = 6.f + 5.5f * roll - .35f * (b - 12.f) + flange;
					}
					rise += 1.35f * grain;
					break;
				}
				case Relief::Chest: {
					// Both orientations share the same lid section. Shear the
					// hardware down the front so the straps follow the box.
					const float across = w > h ? v : u;
					const float length = float(std::max(w, h) - 6);
					const float along = (w > h ? u : v) - std::max(0.f, across - 9.f);
					const float end = std::min(along, length - along);
					const float arch = round_bar(across - 4.5f, 4.65f);
					const float strap = round_bar(end - 2.5f, 1.05f);
					const float hinge = round_bar(end - 3.f, 1.6f) * round_bar(across - 1.2f, 1.1f);
					const float lock = round_bar(along - length * .5f, 1.65f) * round_bar(across - 9.7f, 1.7f);
					const float front = std::max(0.f, 15.f - across);
					const float lid = 4.68f + 3.65f * arch * unit(end + .5f);
					rise = std::min({front, lid, face + 1.f}) - .50f * bevel + .75f * grain
						   + std::max({.86f * strap, 1.25f * hinge, 1.65f * lock});
					break;
				}
				case Relief::Rug:
				case Relief::Carpet: {
					// Joined pieces have no hem at internal tile boundaries.
					const float hem = kind == Relief::Rug ? .52f * bevel : 0.f;
					const float weave = ((x + 2 * y) & 2) ? .095f : -.095f;
					rise = nominal + .82f + weave + .42f * grain + .78f * unit((lum - .22f) * 2.5f) - hem;
					break;
				}
				default:
					break;
				}
				if (foot_limit) {
					// Limit the near edge in local space. The stamp adds the
					// supporting floor or tabletop lift exactly once.
					rise = std::min(rise, .5f * (foot - x - y));
				}
				z[p] = std::max(0.f, rise);
			}
		}
	}
}    // namespace relit
