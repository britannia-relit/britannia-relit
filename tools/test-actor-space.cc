// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdlib>
#include <iostream>

#include "actor-space.h"

using namespace actor_space;

static void check(bool result, const char* message) {
	if (!result) {
		std::cerr << "Actor spacing failure: " << message << '\n';
		std::exit(1);
	}
}

int main() {
	const Tile_coord source(c_num_tiles - 1, 0, 0), victim(0, 0, 0);
	check(reaction(source, victim, false, 50).x == 2, "recoil away across seam");
	check(reaction(victim, source, false, 50).x == -2, "opposite recoil");
	check(reaction(source, victim, true, 50).x == 0 && reaction(source, victim, true, 50).y == 2, "sidestep");
	check(reaction(source, victim, true, 180).y == 0 && reaction(source, victim, false, 180).x == 0, "return to rest");
	check(reaction(source, source, true, 50).x == 0, "no direction for same tile");
	for (int facing = 0; facing < 8; ++facing) {
		for (int turn = -4; turn <= 4; ++turn) {
			const int bonus = std::abs(turn) <= 1 ? 0 : std::abs(turn) == 2 ? 1 : 2;
			check(angle_bonus(facing, (facing + turn + 8) % 8) == bonus, "front, side and rear attack positions");
		}
	}
	const Body giant{{0, 0, 0}, 3, 3, 5};
	const Body fighter{{0, 0, 0}, 1, 1, 4};
	// The ice dragon keeps the same south-east anchor when it turns.
	// A companion at the far end of the new wing blocks only that view.
	const Body ice_dragon{{4, 0, 0}, 3, 5, 3};
	const Body turned{ice_dragon.tile, 5, 3, 3};
	check(!crosses(ice_dragon, {}, fighter), "clear before turning");
	check(crosses(turned, {}, fighter), "rotation covers the distant companion");
	const Body beyond{{c_num_tiles - 1, 0, 0}, 1, 1, 4};
	check(!crosses(turned, {}, beyond), "adjacent to the rotated footprint");
	check(crosses(turned, {}, beyond, {c_tilesize, 0}), "wait for the companion to finish stepping clear");

	auto closed_ring = [](const Body& mover, const Body& target, bool cyclops, int expected) {
		int examined = 0;
		check(!mover.has_contact_spot(target, cyclops, [&](const Tile_coord&) {
			++examined;
			return false;
		}), "a full ring cannot accept a replacement");
		check(examined == expected, "only valid contact anchors are considered");
	};
	closed_ring(fighter, fighter, false, 8);
	closed_ring(fighter, giant, false, 16);
	closed_ring(giant, fighter, true, 4);
	check(fighter.has_contact_spot(fighter, false, [](const Tile_coord& tile) {
		return tile.tx == c_num_tiles - 1 && tile.ty == 0;
	}), "a vacancy across the seam opens the front");
	check(!giant.has_contact_spot(fighter, true, [](const Tile_coord& tile) {
		return tile.tx == 1 && tile.ty == 1;
	}), "an unaligned free corner cannot invite a cyclops strike");
	check(fighter.in_firing_lane({0, 0, 3}), "shot crosses head height");
	check(!fighter.in_firing_lane({0, 0, 4}), "shot passes overhead");
	check(!fighter.in_firing_lane({1, 0, 1}), "adjacent lane remains open");
	check(giant.in_firing_lane({c_num_tiles - 2, 0, 1}), "shot across wrapped footprint");
	for (int x = -6; x <= 6; ++x) {
		for (int y = -6; y <= 6; ++y) {
			const Body foe{{FIX_COORD(x), FIX_COORD(y), 0}, 1, 1, 4};
			check(fighter.melee_contact(foe) == (std::max(std::abs(x), std::abs(y)) == 1), "only the first ring");
			const bool in_front = (x == -1 && (y == -3 || y == 1)) || (y == -1 && (x == -3 || x == 1));
			check(giant.melee_contact(foe) == in_front, "large attackers need an aligned target");
			const bool palms = (x == -2 && (y == -3 || y == 1)) || (y == 0 && (x == -3 || x == 1));
			check(giant.melee_contact(foe, true) == palms, "cyclops hand alignment, including across seams");
		}
	}
	check(!fighter.melee_contact({{1, 0, 4}, 1, 1, 4}), "separate floors cannot trade blows");
	check(fighter.melee_contact({{3, 1, 1}, 3, 3, 5}), "contact with the edge of a large target");
	for (int x : {0, 100, c_num_tiles - 1}) {
		for (int y : {0, 100, c_num_tiles - 1}) {
			const Tile_coord from(x, y, 0);
			for (int dx = -1; dx <= 1; ++dx) {
				for (int dy = -1; dy <= 1; ++dy) {
					const Tile_coord step(FIX_COORD(x + dx), FIX_COORD(y + dy), 0);
					check(travel_cost(from, step) == (dx && dy ? 3 : dx || dy ? 2 : 0), "step cost");
					check(travel_cost(from, step) == travel_cost(step, from), "symmetric across world seams");
				}
			}
		}
	}
	for (int offset = -8; offset <= 8; ++offset) {
		for (int width = 1; width <= 5; ++width) {
			short a = 0, b = FIX_COORD(offset);
			short c = b, d = a;
			closest_edges(a, b, 1, width);
			closest_edges(c, d, width, 1);
			check(a == d && b == c, "same closest edges from both sides");
			check(Tile_coord::delta(a, b) == (offset < 0 ? offset : std::max(0, offset - width + 1)),
				  "aligned edges of large creatures across the seam");
		}
	}
	const Body hero{{0, 0, 0}, 1, 1, 4};
	const Body wolf{{2, 1, 0}, 2, 2, 2};
	const Body dragon{{4, 1, 0}, 3, 3, 5};
	check(hero.gap(wolf) == 0 && hero.gap(dragon) == 1, "south-east anchors");
	check(wolf.gap(dragon) < 0 && dragon.gap(wolf) < 0, "large bodies intersect even at different anchors");
	check(hero.gap({{0, 0, 0}, 3, 3, 5}) < 0, "shared anchor");
	check(!hero.same_level({{0, 0, 4}, 1, 1, 4}), "separate floors");
	check(hero.same_level({{0, 0, 3}, 1, 1, 1}), "partial vertical intersection");
	const Body high{{1, 0, 1}, 1, 1, 4};
	const Body small{{1, 0, 0}, 1, 1, 1};
	check(high.steps_on(hero.tile, small), "cannot use a small creature as a stair");
	check(!high.steps_on({0, 0, 1}, small), "may stay on the upper floor");

	const Body corner{{1, 1, 0}, 1, 1, 4};
	const Body south{{0, 1, 0}, 1, 1, 4};
	check(!crosses(hero, {}, corner), "touching edges are legal");
	check(crosses(corner, {-8, -8}, south), "diagonal cannot cut through a stationary actor");
	check(crosses(corner, {-8, -8}, south, {8, -8}), "opposing diagonals");
	check(!crosses(corner, {-8, -8}, {{3, 1, 0}, 1, 1, 4}, {-8, -8}), "parallel paths with room between them");
	check(crosses(hero, {}, wolf, {-3, 0}), "partially vacated tile");
	check(!crosses(hero, {0, -8}, wolf, {0, -8}), "side by side in a passage");
	check(crosses(hero, {}, {{2, 0, 0}, 1, 1, 4}, {-9, 0}), "an unfinished step longer than a tile");
	check(!crosses(hero, {}, {{2, 0, 0}, 1, 1, 4}, {-8, 0}), "tile just vacated");
	check(!crosses(hero, {-16, -16}, {{-2, 0, 0}, 1, 1, 4}), "empty corner of a diagonal sweep");

	const Body west{{c_num_tiles - 1, 0, 0}, 1, 1, 4};
	check(from_tile(west.tile, hero.tile).x == -8, "wrapped west step");
	check(hero.gap(west) == 0, "wrapped footprint");
	check(crosses(hero, {-8, 0}, west), "wrapped crossing");
	const Body large{{3, 3, 0}, 3, 3, 5};
	check(large.leaves({2, 3, 0}, {{2, 3, 0}, 3, 3, 5}), "overlapping spawns can separate");
	check(!large.leaves({4, 3, 0}, {{2, 3, 0}, 3, 3, 5}), "cannot deepen existing overlap");

	for (int x = -5; x <= 5; ++x) {
		for (int y = -5; y <= 5; ++y) {
			for (int w = 1; w <= 4; ++w) {
				for (int h = 1; h <= 4; ++h) {
					const Body b{{x, y, 0}, w, h, 2};
					check((wolf.gap(b) < 0) == crosses(wolf, {}, b), "stationary sweep matches footprint");
					for (int dx : {-8, 0, 8}) {
						for (int dy : {-8, 0, 8}) {
							const Offset u{dx, dy}, v{-dy, dx};
							check(crosses(wolf, u, b, v) == crosses(b, v, wolf, u),
								  "changing actor order must not affect crossing");
						}
					}
				}
			}
		}
	}
	return 0;
}
