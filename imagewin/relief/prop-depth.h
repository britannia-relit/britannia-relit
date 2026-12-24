// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "scenery-depth.h"

namespace relit {
	// Match the drawn frames only. Both games use 789 for different
	// props and several SI shapes end with empty placeholder frames.
	inline Relief prop_profile(int shape, int frame, bool si) {
		const int f = frame & 31;
		if (shape == 431) {
			return f < (si ? 3 : 6) ? Relief::HandBellows : Relief::None;
		}
		if (shape == 692) {
			return f < (si ? 3 : 2) ? Relief::Lute : Relief::None;
		}
		if (shape == 752) {
			return f < 2 ? Relief::MusicBox : Relief::None;
		}
		if (!si) {
			switch (shape) {
			case 155: return f == 0 ? Relief::Ferryman : Relief::None;
			case 177: return f < 5 ? Relief::Alembic : Relief::None;
			case 411: return f < 4 ? Relief::Conveyor : Relief::None;
			case 709: return f == 0 ? Relief::CuttingBlock : Relief::None;
			case 710: return f == 0 ? Relief::LogSaw : Relief::None;
			case 734: return f < 13 ? Relief::Guillotine : Relief::None;
			case 743: return f < 9 ? Relief::StrengthTester : Relief::None;
			case 888: return f < 2 ? Relief::Horn : Relief::None;
			case 933: return f < 4 ? Relief::MillSaw : Relief::None;
			case 410: return f < 4 ? Relief::MiningMachine : Relief::None;
			case 685: return f < 4 ? Relief::Mechanism : Relief::None;
			case 711: return f < 8 ? Relief::Millstone : Relief::None;
			case 789: return f == 0 ? Relief::SwordStone : Relief::None;
			case 1013: return f < 5 ? Relief::RockingHorse : Relief::None;
			default: return Relief::None;
			}
		}
		switch (shape) {
		case 249: return f < 2 ? Relief::Oracle : Relief::None;
		case 262: return f < 4 ? Relief::BlackrockSerpent : Relief::None;
		case 286: return f < 4 ? Relief::HandDrum : Relief::None;
		case 456: return f < 12 ? Relief::FluxAnalyzer : Relief::None;
		case 555: return f < 19 ? Relief::Jawbone : Relief::None;
		case 577: return f < 7 ? Relief::Nest : Relief::None;
		case 610: return f < 6 ? Relief::Scale : Relief::None;
		case 614: return f < 6 ? Relief::MusicPlayer : Relief::None;
		case 655: return f < 30 ? Relief::Planet : Relief::None;
		case 759: return f < 24 ? Relief::Bell : Relief::None;
		case 789: return f < 6 ? Relief::Assimilator : Relief::None;
		case 790: return f < 12 ? Relief::Engine : Relief::None;
		case 838: return f < 2 ? Relief::BirdCage : Relief::None;
		case 934: return f < 2 ? Relief::MagicTelescope : Relief::None;
		case 1005: return f < 6 ? Relief::Bellows : Relief::None;
		// The surround is four joined stone pieces. Preserve their exact
		// spans while the grate and the feed belt animate independently.
		case 1007: return f < 4 ? Relief::Fortress : Relief::None;
		case 1010: return f < 7 ? Relief::FurnaceGrate : Relief::None;
		case 1019: return f < 13 ? Relief::FeedBelt : Relief::None;
		default: return Relief::None;
		}
	}

	// All heights are relative to the object's lift. The renderer caches
	// the result per frame and differentiates it inside the painted mask.
	inline void prop_depth(
			const uint8* pixels, int stride, int w, int h, int left, int above, Relief kind, int frame, const uint8* palette,
			const std::vector<float>& distance, std::vector<float>& z) {
		const bool turn = frame & 32;
		const int f = frame & 31, pitch = w + 2;
		const int width = turn ? h : w, rows = turn ? w : h;
		const auto unit = [](float t) { return std::clamp(t, 0.f, 1.f); };
		const auto arc = [&](float t) { return std::sqrt(unit(1.f - t * t)); };
		const auto length = [](float a, float b) { return std::sqrt(a * a + b * b); };
		// Distance down the outside of a circular rim along the (1,1)
		// projection. Within the lip the top is free to rise or recede.
		const auto drop = [&](float a, float b, float radius) {
			return std::max(0.f, .5f * (a + b) - .707107f * radius * arc(.707107f * (a - b) / radius));
		};
		int foot = 0;
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				if (distance[(y + 1) * pitch + x + 1]) {
					foot = std::max(foot, x + y);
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
				const float east = (turn ? above : left) + .5f - u, south = (turn ? left : above) + .5f - v;
				const float up = .5f * (foot - x - y);
				const float thick = .125f * (4.f * distance[p] + distance[p - 1] + distance[p + 1]
											 + distance[p - pitch] + distance[p + pitch]);
				const float round = 1.f - std::exp(-.55f * (thick - .65f));
				const auto* c = palette ? palette + 3 * pixels[y * stride + x] : nullptr;
				const float tone = c ? (c[0] + 2 * c[1] + c[2]) / 1020.f - .4f : 0.f;
				float rise = 0.f;
				switch (kind) {
				case Relief::Ferryman: {
					// The long blue oar crosses in front of the cloak.
					const bool oar = c && c[2] > c[0] + 32;
					const float hood = arc(length(u - 21.f, v - 6.f) / 5.5f);
					rise = oar ? 8.f + .35f * (14.f - v) : .59f * up + 4.f * round + 3.f * hood;
					break;
				}
				case Relief::Alembic: {
					// Keep the glass interior clear and the coil above the
					// globe. The three legs end at different screen rows.
					const float dx = u - 23.f, dy = v - 21.5f;
					if (v < 10.f && u > 17.f) {
						rise = 19.f + 1.7f * round - .25f * v;
					} else if (length(dx, dy) < 14.5f) {
						rise = 12.f - .36f * (dx + dy) + 3.f * round;
					} else if (u < 10.f && v < 27.f) {
						rise = .8f * u;
					} else {
						rise = std::min(12.f, (u < 20.f ? 42.5f : 50.5f) - v);
					}
					break;
				}
				case Relief::MiningMachine: {
					// The cutter changes the crop on the left. Register both
					// wheel centres to the fixed rear of the machine.
					const float a = 62.5f - east;
					const float across = (a - 20.f) / 15.f;
					const float rim = arc(across);
					const float axle = v - 43.f - .34f * (a - 20.f);
					const float housing = std::min(11.f, south) + 2.4f * round - .12f * (v - 30.f);
					if (axle < -10.f * rim && v > 9.f + .23f * a) {
						rise = 8.f + 7.f * rim + 1.3f * round;
					} else {
						const float side = axle < -10.f * rim ? axle + 30.f : axle;
						const float r = length(across, side / 10.f);
						rise = 8.f - .75f * side + 1.8f * arc((r - .82f) / .16f) + 2.4f * arc(r / .23f);
					}
					rise += (housing - rise) * unit((a - 31.f) / 8.f);
					rise = std::min(rise, south + .6f * round);
					break;
				}
				case Relief::Mechanism: {
					const float rim = length((u - 20.f) / 23.f, (v - 14.f) / 14.f);
					if (v < 17.f) {
						rise = 19.f + 4.f * arc((rim - .88f) / .23f) + 2.f * round;
					} else {
						// The red bearings and pale linkage move across
						// the fixed front of the housing.
						const bool rod = c && (c[0] > c[1] + 65 || c[2] > c[1] + 22);
						const float piston = arc((v - 31.f) / 5.f) * unit((u - 14.f) / 4.f) * unit((37.f - u) / 4.f);
						rise = std::min(18.f, .58f * south) + (rod ? 2.5f : 3.2f * piston);
					}
					break;
				}
				case Relief::Millstone: {
					const float dx = u - 16.f, dy = v - 16.f;
					const float r = length(dx, dy);
					const float base = std::min({5.f, east, south});
					const float rim = 10.f - drop(dx, dy, 15.8f) - .55f * arc((r - 16.f) / 1.2f);
					rise = v < 32.f && u < 36.f && r < 21.f ? std::max(base, rim) + 3.5f * arc(r / 4.f) : base;
					rise += 1.45f * tone;
					break;
				}
				case Relief::SwordStone: {
					const float along = .5f * (u + v), side = u - v;
					const float rock = 10.f * arc(length(u - 18.f, v - 17.f) / 14.f) + 2.f * round + 1.4f * tone;
					const float blade = 23.f - .78f * along + arc(side / 2.1f);
					rise = along < 14.f && (std::abs(side) < 3.f || along < 7.f) ? std::max(rock, blade) : rock;
					break;
				}
				case Relief::RockingHorse: {
					// The low point slides along the curved runners as
					// the rocking horse tips. Never lift the contact row.
					const float high = rows - .5f - v;
					const float runner = arc((high - 3.f) / 2.5f);
					rise = .6f * high + unit(high / 5.f) * 3.2f * round + .9f * runner + .55f * tone;
					rise = std::min(high, rise);
					break;
				}
				case Relief::Oracle: {
					// The sprites overlap. Project both onto one continuous
					// surface and remove the torso lift before stamping.
					const float lift = f == 1 ? 16.f : 0.f;
					const float level = lift + .5f * (east + south);
					rise = .93f * (level - 2.f) + 2.4f * (round - .6f) + .75f * tone - lift;
					break;
				}
				case Relief::BlackrockSerpent:
					rise = 1.2f + 2.8f * round + arc(length(u - .5f * width, v - 3.f) / 3.f);
					break;
				case Relief::HandDrum:
					if (f == 1 || f == 2) {
						// Two loose beaters, both orientations.
						rise = .65f + 3.4f * round;
					} else {
						const float dx = u - 5.5f, dy = v - 5.5f;
						rise = 5.f - drop(dx, dy, 5.f) + .9f * arc((length(dx, dy) - 4.4f) / .95f);
					}
					break;
				case Relief::FluxAnalyzer: {
					const float r = length(19.f - east, 12.f - south);
					const float globe = 3.f + 7.f * arc(r / 9.f);
					rise = std::max(globe, 1.5f + 4.2f * round) + tone;
					if (south < 3.f) {
						rise = std::max(0.f, south);
					}
					break;
				}
				case Relief::Jawbone:
					rise = .75f + 3.2f * round + 2.1f * std::max(0.f, tone);
					break;
				case Relief::Nest:
					if (f < 3) {
						const float r = length((u - 9.5f) / 9.5f, (v - 8.5f) / 8.5f);
						rise = 1.3f + 3.2f * arc((r - .72f) / .36f) + 1.1f * tone;
					} else {
						// The remaining frames are small, separate eggs.
						rise = 3.6f * arc(2.f * length(u / width - .5f, v / rows - .5f));
					}
					break;
				case Relief::Scale: {
					// The moving arm changes the bounds of the sprite.
					// Measure the base and pivot from the fixed hot spot.
					const float base = std::min({3.f, east, rows - .5f - v});
					const float pivot = length(east - 20.f, south - 15.f);
					if (east > 26.f || south > 19.f) {
						rise = 13.f + 3.f * round;
					} else {
						rise = std::max(base, std::min(east, rows - .5f - v) * .68f) + 3.f * arc(pivot / 7.f);
					}
					break;
				}
				case Relief::Planet: {
					// The sun and the large planet are single discs. In a
					// group the distance field separates the orbiting moons.
					if (f < 6 || f >= 24) {
						const float radius = .5f * width;
						rise = .66f * radius * arc(length(u - radius, v - radius) / radius);
					} else {
						rise = 1.45f * thick;
					}
					break;
				}
				case Relief::Bell: {
					// The mount stays at the same lift through three cycles
					// of eight poses, including the inverted bell.
					const int pose = f % 8;
					const float axis = pose == 2 ? rows - v : pose == 1 || pose == 3 ? u : v;
					const float lip = arc((axis - (pose == 1 || pose == 3 ? 23.f : rows - 3.f)) / 2.2f);
					const float swing = pose == 2 ? .32f : pose == 1 || pose == 3 ? 0.f : -.34f;
					rise = 9.f + swing * std::max(0.f, axis - 4.f) + 2.6f * round + 1.1f * lip;
					break;
				}
				case Relief::Assimilator: {
					// Raised bell mouth, recessed throat and low front vent.
					const float dx = u - 13.f, dy = v - 13.f;
					const float r = length(dx, dy);
					const float shell = 21.f - drop(dx, dy, 12.5f);
					const float lip = 1.5f * arc((r - 12.f) / 1.5f);
					const float throat = unit((12.f - r) / 5.f) * (4.f + 6.f * arc(length(dx - 4.f, dy - 4.f) / 8.f));
					rise = std::max(std::min(5.f, south), shell + lip - throat);
					if (v > 46.f) {
						rise = std::min(rise, 1.8f + 3.f * unit(-tone + .45f));
					}
					break;
				}
				case Relief::Engine: {
					const float axis = .5f * (u + v), cross = u - v;
					const float dial = length((axis - 11.5f) / 9.f, (cross - 2.f) / 6.f);
					rise = std::max(0.f, 16.f - .63f * axis) + 2.f * round + 1.7f * arc((dial - .95f) / .24f);
					rise = std::min(rise, 2.f + south);
					break;
				}
				case Relief::BirdCage: {
					const float edge = std::min(width - .5f - u, rows - .5f - v);
					const float door = f == 0 && u < 6.f ? 1.f : 0.f;
					rise = std::min(10.f, edge) + .6f * round + door;
					break;
				}
				case Relief::MagicTelescope: {
					const float a = u / width, b = v / rows;
					const float barrel = arc((a + b - .98f) / (f == 0 ? .16f : .23f));
					const float lens = length((a - .84f) * width, (b - .14f) * rows);
					if (a + b < 1.24f) {
						rise = 10.f + 8.f * a + 5.5f * barrel + 1.7f * arc((lens - 5.7f) / 1.8f) - 4.f * arc(lens / 5.f);
					} else {
						rise = std::min(12.f, .8f * (rows - .5f - v)) + 1.8f * round;
					}
					break;
				}
				case Relief::Conveyor: {
					// Level belt over the three rollers. Only the seam travels.
					const float axle = std::min({std::abs(u - 7.f), std::abs(u - 30.f), std::abs(u - 54.f)});
					const float roller = 2.4f * arc(axle / 4.5f);
					rise = v < 9.f ? 4.f - .85f * unit(v - 7.f) + .65f * tone : .65f + roller;
					rise = std::min(rise, rows - .5f - v);
					break;
				}
				case Relief::LogSaw:
					rise = v < 6.f ? 3.8f + round : v > 11.f ? .35f + round : 1.45f + round;
					break;
				case Relief::MillSaw: {
					const float fall = std::max({0.f, 7.f - east, 7.f - south});
					const float blade = f == 0 && u > 3.f && u < 9.f && v < 16.f ? 3.f * unit(2.f * tone) : 0.f;
					rise = 9.5f - 1.2f * fall + blade + .7f * tone;
					break;
				}
				case Relief::HandBellows: {
					const float base = rows - .5f - v;
					const float leather = 1.5f * round + .75f * tone;
					rise = std::min(base, .54f * base + leather);
					break;
				}
				case Relief::CuttingBlock:
					rise = 4.5f + round + .8f * tone;
					break;
				case Relief::Guillotine: {
					// The sliding blade and the crossbar follow the guides
					// down the screen diagonal. The lower block stays fixed.
					const float rails = .5f * (rows - .5f - v);
					const bool blade = c && c[2] > 115 && std::abs(int(c[0]) - c[2]) < 40;
					rise = rails + .8f * round + (blade ? 1.f : .55f * tone);
					break;
				}
				case Relief::StrengthTester: {
					const float bell = arc(length(u - 6.f, v - 5.f) / 6.f);
					const float slider = arc(length(u - 49.f + 5.f * f, v - 49.f + 5.f * f) / 2.7f);
					rise = .48f * south + 3.4f * bell + 1.4f * slider + round;
					break;
				}
				case Relief::Lute: {
					// The neck changes direction in the third SI pose.
					const float cx = f == 1 ? 5.f : f == 2 ? 15.5f : 5.5f;
					const float cy = f == 1 ? 16.f : 13.f;
					const float bowl = arc(length(u - cx, v - cy) / 5.5f);
					rise = (1.85f + 2.8f * bowl) * round + .55f * tone;
					break;
				}
				case Relief::Horn: {
					// The coiled horn opens at the top, the shell at the foot.
					const float bell = arc((v - (f ? 5.f : 24.f)) / 6.f);
					rise = (3.f + 1.7f * bell) * round + 1.25f * tone;
					break;
				}
				case Relief::MusicBox: {
					const float lid = f ? 2.6f * unit((4.5f - v) / 3.f) : 0.f;
					rise = 2.65f + lid + .85f * round + .65f * tone;
					break;
				}
				case Relief::MusicPlayer: {
					const float mouth = length((u - v) / 8.5f, (u + v - 21.f) / 22.f);
					const float flare = 2.4f * arc((mouth - .83f) / .22f) - 2.f * arc(mouth);
					rise = .65f * up + 2.3f * round + flare + .5f * tone;
					break;
				}
				case Relief::FurnaceGrate: {
					const float rim = std::min({u, v, width - u, rows - v});
					const float groove = arc((v - 14.f) / 2.5f);
					rise = 4.f - unit(rim - 3.f) * (.6f + 1.65f * groove - .6f * tone);
					break;
				}
				case Relief::FeedBelt: {
					// The animated load extends past the left edge of the
					// belt. Its hot spot stays fixed relative to the rails.
					const bool load = c && c[0] > c[1] + 20 && c[1] > c[2] + 15;
					const float roller = arc((std::fmod(south, 3.f) - 1.5f) / 1.5f);
					rise = east < 8.f ? 4.f + .65f * tone : 3.2f + .55f * roller;
					if (load) {
						rise += 3.f * round + tone;
					}
					break;
				}
				case Relief::Bellows: {
					const float base = std::min(3.f, rows - .5f - v);
					if (f < 3) {
						// Two leather cylinders compress in opposite phases.
						const auto cylinder = [&](float centre, float stroke) {
							const float dx = 21.f - east + stroke, dy = centre - south + stroke;
							const float fall = drop(dx, dy, 8.f);
							const float r = length(dx, dy);
							const float wall = unit(9.f - length(dx - fall, dy - fall));
							const float cap = 11.f + stroke - fall + arc((r - 7.f) / 1.3f);
							return wall * cap;
						};
						const float stroke = (1 - f) * 2.f;
						rise = std::max({base, cylinder(46.f, stroke), cylinder(21.f, -stroke)}) + .75f * tone;
						rise = std::min(rise, rows - .5f - v);
					} else {
						rise = std::min(base + 5.5f * round, rows - .5f - v);
					}
					break;
				}
				default: break;
				}
				// Suspended bells and separate orbital bodies have no
				// floor contact. Their placement is supplied by the game.
				if (kind != Relief::Bell && kind != Relief::Planet && kind != Relief::RockingHorse) {
					rise = std::min(rise, up);
				}
				z[p] = std::max(0.f, rise);
			}
		}
	}
}    // namespace relit
