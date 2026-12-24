/*
 *  Paths.cc - Various pathfinding clients.
 *
 *  Copyright (C) 2000-2022  The Exult Team
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 */

#ifdef HAVE_CONFIG_H
#	include <config.h>
#endif

#include "paths.h"

#include "Astar.h"
#include "Zombie.h"
#include "actors.h"
#include "combat.h"
#include "game.h"
#include "gamemap.h"
#include "gamewin.h"
#include "ignore_unused_variable_warning.h"
#include "party.h"
#include "schedule.h"

#include <cstdlib>

namespace actor_space {
	static Body body(Actor* actor, const Tile_coord& tile, int frame = -1) {
		const Shape_info& info = actor->get_info();
		if (frame < 0) {
			frame = actor->get_framenum();
		}
		return {tile, info.get_3d_xtiles(frame), info.get_3d_ytiles(frame), std::max(1, info.get_3d_height())};
	}

	static bool cyclops_reach(Actor* attacker) {
		return attacker->get_shapenum() == 501 && (GAME_BG || GAME_SI) && Game::get_modtitle().empty();
	}

	bool melee_contact(Actor* attacker, const Tile_coord& origin, Actor* target) {
		return body(attacker, origin).melee_contact(body(target, target->get_tile()), cyclops_reach(attacker));
	}

	// A step updates the tile before the sprite arrives. Allow only a
	// couple of pixels of settling before starting the wind-up.
	bool drawn_close(Actor* attacker, Actor* target) {
		auto* win = Game_window::get_instance();
		if (!win->is_smooth_walk()) {
			return true;
		}
		const auto now = win->get_frame_ticks();
		const Body a   = body(attacker, attacker->get_tile());
		const Body b   = body(target, target->get_tile());
		Offset     u, v;
		attacker->get_walk_offset(now, u.x, u.y);
		target->get_walk_offset(now, v.x, v.y);
		const auto delta = from_tile(b.tile, a.tile);
		const int  dx    = delta.x + v.x - u.x;
		const int  dy    = delta.y + v.y - u.y;
		return std::max({dx - b.w * c_tilesize, -dx - a.w * c_tilesize, dy - b.h * c_tilesize, -dy - a.h * c_tilesize}) <= 2;
	}

	static Tile_coord planned_stop(Actor* actor) {
		const auto dest = actor->is_moving() ? actor->get_dest() : actor->get_tile();
		// Offscreen paths use negative coordinates.
		return dest.tx < 0 || dest.ty < 0 ? actor->get_tile() : dest;
	}

	static bool fighting(Actor* a) {
		return a->get_schedule_type() == Schedule::combat || a->get_schedule_type() == Schedule::duel;
	}

	static Actor_vector neighbours(const Tile_coord& tile, int radius) {
		Actor_vector group;
		// Invisible and transparent actors still occupy their ground.
		Game_object::find_nearby_actors(group, tile, c_any_shapenum, radius, 32 | 128);
		return group;
	}

	// Snapshot each friendly shot once per path search. A lane is a
	// preference only, so a narrow doorway always remains usable.
	void Nearby::note_shot(Actor* ally) {
		const auto* combat = dynamic_cast<Combat_schedule*>(ally->get_schedule());
		auto*       foe    = combat ? combat->prepared_shot() : nullptr;
		if (!foe) {
			return;
		}
		Zombie      path;
		const auto  target = foe->get_block();
		const auto  origin = ally->get_missile_tile(ally->get_direction(foe));
		Tile_coord  tile;
		bool        done;
		if (path.NewPath(origin, foe->get_center_tile(), nullptr)) {
			while (path.GetNextStep(tile, done) && !target.has_world_point(tile.tx, tile.ty, tile.tz)) {
				shots.push_back(tile);
			}
		}
	}

	Nearby::Nearby(Actor* actor) : mover(body(actor, actor->get_tile())) {
		auto*     window = Game_window::get_instance();
		Actor*    group[EXULT_PARTY_MAX + 1];
		const int count = window->get_party(group, 1);
		others.reserve(count);
		for (int i = 0; i < count; ++i) {
			auto* a = group[i];
			if (a != actor && !a->is_dead() && !a->is_pos_invalid() && a->get_map() == window->get_map()) {
				others.push_back({body(a, a->get_tile()), planned_stop(a), true, false});
				if (actor->is_in_party()) {
					note_shot(a);
				}
			}
		}
	}

	Nearby::Nearby(Actor* actor, const Tile_coord& centre, int radius, const Actor* contact)
			: mover(body(actor, actor->get_tile())) {
		for (auto* a : neighbours(centre, radius)) {
			if (a == actor) {
				continue;
			}
			const bool party = actor->is_in_party() && a->is_in_party();
			const auto dest  = party || fighting(a) ? planned_stop(a) : a->get_tile();
			others.push_back({body(a, a->get_tile()), dest, party, a == contact});
			if (party) {
				note_shot(a);
			}
		}
	}

	int Nearby::party_gap(const Tile_coord& tile) const {
		Body next = mover;
		next.tile = tile;
		int gap   = 2;
		for (const auto& n : others) {
			if (!n.party) {
				continue;
			}
			Body other = n.body;
			if (next.same_level(other)) {
				gap = std::min(gap, next.gap(other));
			}
			if (n.destination != other.tile) {
				other.tile = n.destination;
				if (next.same_level(other)) {
					gap = std::min(gap, next.gap(other));
				}
			}
		}
		return gap;
	}

	// Only destinations are exclusive. A route may cross a reserved spot
	// while it is still empty. The reservation dies with the movement action.
	bool Nearby::reserved(const Tile_coord& tile) const {
		Body next = mover;
		next.tile = tile;
		for (const auto& n : others) {
			if (n.destination != n.body.tile) {
				Body goal = n.body;
				goal.tile = n.destination;
				if (next.same_level(goal) && next.gap(goal) < 0) {
					return true;
				}
			}
		}
		return false;
	}

	// Check the contact ring against live footprints and reserved stops.
	// An opening only permits a fresh path search, never a distant strike.
	bool Nearby::front_full(Actor* attacker, Actor* target) const {
		return !mover.has_contact_spot(body(target, target->get_tile()), cyclops_reach(attacker), [&](const Tile_coord& tile) {
			return !reserved(tile) && cost(tile, tile, true) >= 0;
		});
	}

	int Nearby::cost(const Tile_coord& from, const Tile_coord& to, bool combat, bool finish) const {
		Body next            = mover;
		next.tile            = to;
		const Offset start   = from_tile(from, to);
		int          penalty = 0;
		for (const auto& n : others) {
			const Body& b = n.body;
			if (next.steps_on(from, b)) {
				return -1;
			}
			if (next.same_level(b)) {
				const int gap = next.gap(b);
				if (next.leaves(from, b)) {
					continue;
				}
				if (gap < 0 || (gap == 0 && start.x && start.y && crosses(next, start, b))) {
					return -1;
				}
				// Leave room for another actor to pass. In a narrow corridor
				// or at short weapon reach an adjacent tile remains usable.
				if (gap == 0 && !n.contact) {
					penalty = std::max(penalty, finish ? (n.party ? 9 : 6) : combat || n.party ? 2 : 1);
				}
			}
			if (combat && finish && n.destination != b.tile) {
				Body reserved = b;
				reserved.tile = n.destination;
				if (next.same_level(reserved)) {
					const int gap = next.gap(reserved);
					if (gap <= 0) {
						penalty = std::max(penalty, gap < 0 ? 10 : 5);
					}
				}
			}
		}
		for (const auto& shot : shots) {
			if (next.in_firing_lane(shot)) {
				return penalty + (finish ? 6 : 3);
			}
		}
		return penalty;
	}

	// Knockback and retreat have no walking action. Keep the existing
	// sub-tile position if a blow interrupts a step.
	void displace(Actor* actor, const Tile_coord& to, int duration) {
		auto*            win    = Game_window::get_instance();
		const Tile_coord from   = actor->get_tile();
		Offset           offset = from_tile(from, to);
		int              dx, dy;
		actor->get_walk_offset(win->get_frame_ticks(), dx, dy);
		actor->move(to);
		if (win->is_smooth_walk()) {
			const int lift = (from.tz - to.tz) * 4;
			actor->slide_from(offset.x + dx - lift, offset.y + dy - lift, duration);
		}
	}

	bool blocked(Actor* actor, const Tile_coord& to, int frame, bool teleport) {
		const Body       next  = body(actor, to, frame);
		auto*            win   = Game_window::get_instance();
		const auto       now   = win->get_frame_ticks();
		const Tile_coord from  = teleport ? to : actor->get_tile();
		Offset           start = from_tile(from, to);
		if (!teleport && win->is_smooth_walk()) {
			Offset drawn;
			actor->get_walk_offset(now, drawn.x, drawn.y);
			const int lift = (from.tz - to.tz) * 4;
			start.x += drawn.x - lift;
			start.y += drawn.y - lift;
		}
		// Shape dimensions use three bits per axis (1..8). Include
		// neighbouring anchors whose owners are still finishing a step.
		for (auto* a : neighbours(to, 10)) {
			if (a == actor) {
				continue;
			}
			const Body b = body(a, a->get_tile());
			if (!next.same_level(b)) {
				// A low animal is not a stair. Keep existing bridges usable.
				if (!teleport && next.steps_on(from, b)) {
					return true;
				}
				continue;
			}
			if (!teleport && next.leaves(from, b)) {
				continue;
			}
			if (next.gap(b) < 0) {
				return true;
			}

			Offset other;
			if (win->is_smooth_walk()) {
				a->get_walk_offset(now, other.x, other.y);
			}
			if (crosses(next, start, b, other)) {
				return true;
			}
		}
		return false;
	}
}    // namespace actor_space

/*
 *  Create for given NPC.
 */

Actor_pathfinder_client::Actor_pathfinder_client(Actor* n, int d, bool ign)
		: Pathfinder_client(n->get_type_flags()), dist(d), npc(n), nearby(n, n->get_tile(), 16), ignore_npcs(ign) {}

/*
 *  Figure when to give up.
 */

int Actor_pathfinder_client::get_max_cost(int cost_to_goal    // From estimate_cost().
) const {
	const int    max_cost = 3 * cost_to_goal;
	Game_window* gwin     = Game_window::get_instance();
	// Do at least 3 screens width.
	const int min_max_cost = (gwin->get_width() / c_tilesize) * 2 * 3;
	return max_cost > min_max_cost ? max_cost : min_max_cost;
}

int Actor_pathfinder_client::check_blocking(const Tile_coord& from, const Tile_coord& to) const {
	// In a packed party (e.g. just teleported) the Avatar may have no
	// first step. Prefer an open tile, but allow a companion to yield.
	Game_window* gwin = Game_window::get_instance();
	if (!ignores_npcs() && npc == gwin->get_main_actor() && gwin->walk_in_formation && gwin->is_smooth_walk()
		&& !gwin->in_combat() && from == npc->get_tile()) {
		Game_object* block = Game_object::find_blocking(to);
		if (block && Party_manager::can_yield(block->as_actor())) {
			return 2;
		}
	}
	if (ignores_npcs()) {
		Game_object* block = Game_object::find_blocking(to);
		if (!block) {
			return -1;
		}
		Actor* blk = block->as_actor();
		if (blk) {
			// If the blocking NPC is sitting, kneeling, lying down,
			// or in combat, he is an obstacle.
			const int frnum = blk->get_framenum() & 0xf;
			if ((frnum >= Actor::sit_frame && frnum <= Actor::sleep_frame) || blk->get_schedule_type() == Schedule::combat) {
				return -1;
			}
			// Otherwise, try to avoid non-moving NPCs.
			return blk->get_frame_time() ? 0 : 1;    // Try to avoid them.
		}
	}

	Game_object* block = Game_object::find_door(to);
	if (!block) {
		return -1;
	}
	if (!block->is_closed_door() ||
		// Can't get past locked doors.
		block->get_framenum() % 4 >= 2) {
		return -1;
	}
	// Can't be either end of door.
	const TileRect foot = block->get_footprint();
	if (foot.h == 1 && (to.tx == foot.x || to.tx == FIX_COORD(foot.x + foot.w - 1))) {
		return -1;
	} else if (foot.w == 1 && (to.ty == foot.y || to.ty == FIX_COORD(foot.y + foot.h - 1))) {
		return -1;
	}
	if (foot.has_world_point(from.tx, from.ty)) {
		return -1;    // Don't walk within doorway.
	}
	return 1;    // But try to avoid them.
}

/*
 *  Figure cost going from one tile to an adjacent tile (for pathfinding).
 *
 *  Output: Cost, or -1 if blocked.
 *      The 'tz' field in tile may be modified.
 */

int Actor_pathfinder_client::get_step_cost(
		const Tile_coord& frm,
		Tile_coord&       to    // The tile we're going to.  The 'tz'
								//   field may be modified.
) const {
	Game_window* gwin  = Game_window::get_instance();
	const int    cx    = to.tx / c_tiles_per_chunk;
	const int    cy    = to.ty / c_tiles_per_chunk;
	Map_chunk*   olist = gwin->get_map()->get_chunk(cx, cy);
	const int    tx    = to.tx % c_tiles_per_chunk;    // Get tile within chunk.
	const int    ty    = to.ty % c_tiles_per_chunk;
	int          cost  = 1;
	olist->setup_cache();    // Make sure cache is valid.
	bool water;
	bool poison;    // Get tile info.
	Actor::get_tile_info(nullptr, gwin, olist, tx, ty, water, poison);
	const int  old_lift = to.tz;    // Might climb/descend.
	Tile_coord from(frm);
	if (npc->is_blocked(to, &from)) {
		// Blocked, but check for a door or blocking NPC.
		const int ret = check_blocking(from, to);
		if (ret < 0) {
			return -1;
		} else {
			cost += ret;
		}
	} else {
		const int space = nearby.cost(from, to, false);
		if (space < 0) {
			return -1;
		}
		cost += space;
	}
	if (old_lift != to.tz) {
		cost++;
	}
	cost *= actor_space::travel_cost(from, to);
	if (poison && to.tz == 0) {
		cost *= 2;    // And avoid poison if possible.
	}
	// Get 'flat' shapenum.
	const ShapeID flat     = olist->get_flat(tx, ty);
	const int     shapenum = flat.get_shapenum();
	if (shapenum == 24) {    // Cobblestone path in BlackGate?
		const int framenum = flat.get_framenum();
		if (framenum <= 1) {
			cost--;
		}
	}
	return cost;
}

/*
 *  Estimate cost from one point to another.
 */

int Actor_pathfinder_client::estimate_cost(const Tile_coord& from, const Tile_coord& to) const {
	return actor_space::travel_cost(from, to);
}

/*
 *  Is tile at goal?
 */

bool Actor_pathfinder_client::at_goal(const Tile_coord& tile, const Tile_coord& goal) const {
	if ((goal.tz == -1 ? tile.distance_2d(goal) : tile.distance(goal)) > dist) {
		return false;
	}
	return !dist || npc->get_party_id() < 0 || !nearby.reserved(tile);
}

/*
 *  Estimate cost from one point to another.
 */

int Onecoord_pathfinder_client::estimate_cost(
		const Tile_coord& from,
		const Tile_coord& to    // Should be the goal.
) const {
	if (to.tx == -1) {    // Just care about Y?
		return 2 * std::abs(Tile_coord::delta(from.ty, to.ty));
	} else if (to.ty == -1) {
		return 2 * std::abs(Tile_coord::delta(from.tx, to.tx));
	} else {    // Shouldn't get here.
		return Actor_pathfinder_client::estimate_cost(from, to);
	}
}

/*
 *  Is tile at goal?
 */

bool Onecoord_pathfinder_client::at_goal(const Tile_coord& tile, const Tile_coord& goal) const {
	return (goal.tx == -1 || tile.tx == goal.tx) && (goal.ty == -1 || tile.ty == goal.ty) && (goal.tz == -1 || tile.tz == goal.tz);
}

/*
 *  Client to get offscreen.
 */

Offscreen_pathfinder_client::Offscreen_pathfinder_client(Actor* n, bool ign)
		: Actor_pathfinder_client(n, 0, ign), screen(Game_window::get_instance()->get_win_tile_rect().enlarge(3)),
		  best(-1, -1, -1) {}

/*
 *  Client to get offscreen.
 */

Offscreen_pathfinder_client::Offscreen_pathfinder_client(
		Actor*            n,
		const Tile_coord& b,    // Best offscreen pt. to aim for.
		bool              ign)
		: Actor_pathfinder_client(n, 0, ign), screen(Game_window::get_instance()->get_win_tile_rect().enlarge(3)), best(b) {
	if (best.tx != -1) {    // Scale (roughly) to edge of screen.
		const TileRect scr = Game_window::get_instance()->get_win_tile_rect();
		// Get center.
		const int cx = scr.x + scr.w / 2;
		const int cy = scr.y + scr.h / 2;
		// More than 4 screens away?
		if (best.distance_2d(Tile_coord(cx, cy, 0)) > 4 * scr.w) {
			best.tx = best.ty = -1;
			return;
		}
		if (best.tx > cx + scr.w) {
			// Too far to right of screen.
			best.tx = scr.x + scr.w + 1;
		} else if (best.tx < cx - scr.w) {
			best.tx = scr.x - 1;
		}
		if (best.ty > cy + scr.h) {
			best.ty = scr.y + scr.h + 1;
		} else if (best.ty < cy - scr.h) {
			best.ty = scr.y - 1;
		}
		// Give up if it doesn't look right.
		if (best.distance_2d(Tile_coord(cx, cy, 0)) > scr.w) {
			best.tx = best.ty = -1;
		}
	}
}

/*
 *  Figure cost going from one tile to an adjacent tile (for pathfinding).
 *
 *  Output: Cost, or -1 if blocked.
 *      The 'tz' field in tile may be modified.
 */

int Offscreen_pathfinder_client::get_step_cost(
		const Tile_coord& from,
		Tile_coord&       to    // The tile we're going to.  The 'tz'
								//   field may be modified.
) const {
	int cost = Actor_pathfinder_client::get_step_cost(from, to);
	if (cost == -1) {
		return cost;
	}
	if (best.tx != -1) {    // Penalize for moving away from best.
		if ((to.tx - from.tx) * (best.tx - from.tx) < 0) {
			cost++;
		}
		if ((to.ty - from.ty) * (best.ty - from.ty) < 0) {
			cost++;
		}
	}
	return cost;
}

/*
 *  Estimate cost from one point to another.
 */

int Offscreen_pathfinder_client::estimate_cost(
		const Tile_coord& from,
		const Tile_coord& to    // Should be the goal.
) const {
	if (best.tx != -1) {    // Off-screen goal?
		return Actor_pathfinder_client::estimate_cost(from, best);
	}
	//++++++World-wrapping here????
	int       dx  = from.tx - screen.x;    // Figure shortest dist.
	const int dx1 = screen.x + screen.w - from.tx;
	if (dx1 < dx) {
		dx = dx1;
	}
	int       dy  = from.ty - screen.y;
	const int dy1 = screen.y + screen.h - from.ty;
	if (dy1 < dy) {
		dy = dy1;
	}
	int cost = dx < dy ? dx : dy;
	if (cost < 0) {
		cost = 0;
	}
	if (to.tz != -1 && from.tz != to.tz) {
		cost++;
	}
	return 2 * cost;
}

/*
 *  Is tile at goal?
 */

bool Offscreen_pathfinder_client::at_goal(const Tile_coord& tile, const Tile_coord& goal) const {
	ignore_unused_variable_warning(goal);
	return !screen.has_world_point(tile.tx - tile.tz / 2, tile.ty - tile.tz / 2);    //&&
																					 // Z-coord shouldn't matter.
																					 //		(goal.tz == -1 || tile.tz == goal.tz);
}

/*
 *  Create client for getting within a desired distance of a
 *  destination.
 */

Approach_object_pathfinder_client::Approach_object_pathfinder_client(Actor* from, const Tile_coord& dest, int dist)
		: Actor_pathfinder_client(from, dist, false), destbox(TileRect(dest.tx, dest.ty, 0, 0).enlarge(dist)) {}

/*
 *  Create client for getting within a desired distance of a
 *  destination.
 */

Approach_object_pathfinder_client::Approach_object_pathfinder_client(Actor* from, Game_object* to, int dist)
		: Actor_pathfinder_client(from, dist, false), destbox(to->get_footprint().enlarge(dist)) {}

/*
 *  Is tile at goal?
 */

bool Approach_object_pathfinder_client::at_goal(const Tile_coord& tile, const Tile_coord& goal) const {
	const int dz = tile.tz - goal.tz;    // Got to be on same floor.
	if (dz > 5 || dz < -5) {
		return false;
	}
	return destbox.has_world_point(tile.tx, tile.ty);
}

/*
 *  Create client for getting within a desired distance of a
 *  destination.
 */

Fast_pathfinder_client::Fast_pathfinder_client(Game_object* from, const Tile_coord& dest, int dist, int mf)
		: Pathfinder_client(mf), destbox(TileRect(dest.tx, dest.ty, 0, 0).enlarge(dist)) {
	init(from, nullptr, dist);
}

/*
 *  Create client for getting within a desired distance of an
 *  object.
 */

Fast_pathfinder_client::Fast_pathfinder_client(Game_object* from, Game_object* to, int dist, int mf) : Pathfinder_client(mf) {
	init(from, to, dist);
}

/*
 *  Create client for getting within a desired distance of a
 *  destination.
 */

Fast_pathfinder_client::Fast_pathfinder_client(Actor* from, const Tile_coord& dest, int dist)
		: Pathfinder_client(from->get_type_flags()), destbox(TileRect(dest.tx, dest.ty, 0, 0).enlarge(dist)) {
	init(from, nullptr, dist);
}

/*
 *  Create client for getting within a desired distance of an
 *  object.
 */

Fast_pathfinder_client::Fast_pathfinder_client(Actor* from, Game_object* to, int dist) : Pathfinder_client(from->get_type_flags()) {
	init(from, to, dist);
}

void Fast_pathfinder_client::init(Game_object* from, Game_object* to, int dist) {
	const Shape_info& info1  = from->get_info();
	const int         frame1 = from->get_framenum();
	axtiles                  = info1.get_3d_xtiles(frame1);
	aytiles                  = info1.get_3d_ytiles(frame1);
	aztiles                  = info1.get_3d_height();
	if (to) {    // Where we want to get.
		destbox = to->get_footprint().enlarge(dist);
	}
}

/*
 *  Figure when to give up.
 */

int Fast_pathfinder_client::get_max_cost(int cost_to_goal    // From estimate_cost().
) const {
	int max_cost = 2 * cost_to_goal;    // Don't try too hard.
	if (max_cost < 8) {
		max_cost = 8;
	} else if (max_cost > 64) {
		max_cost = 64;
	}
	return max_cost;
}

/*
 *  Figure cost going from one tile to an adjacent tile (for pathfinding).
 *
 *  Output: Cost, or -1 if blocked.
 *      The 'tz' field in tile may be modified.
 */

int Fast_pathfinder_client::get_step_cost(
		const Tile_coord& from,
		Tile_coord&       to    // The tile we're going to.  The 'tz'
								//   field may be modified.
) const {
	ignore_unused_variable_warning(from);
	Game_window* gwin  = Game_window::get_instance();
	const int    cx    = to.tx / c_tiles_per_chunk;
	const int    cy    = to.ty / c_tiles_per_chunk;
	Map_chunk*   olist = gwin->get_map()->get_chunk(cx, cy);
	const int    tx    = to.tx % c_tiles_per_chunk;    // Get tile within chunk.
	const int    ty    = to.ty % c_tiles_per_chunk;
	olist->setup_cache();    // Make sure cache is valid.
	int new_lift;            // Might climb/descend.
	// Look at 1 tile's height, and step up/down 1.
	if (olist->is_blocked(1, to.tz, tx, ty, new_lift, get_move_flags(), 1, 1)) {
		return -1;
	}
	to.tz = new_lift;    // (I don't think we should do this above...)
	return 1;
}

/*
 *  Estimate cost from one point to another.
 */

int Fast_pathfinder_client::estimate_cost(const Tile_coord& from, const Tile_coord& to) const {
	return from.distance(to);    // Distance() does world-wrapping.
}

/*
 *  Is tile at goal?
 */

bool Fast_pathfinder_client::at_goal(const Tile_coord& tile, const Tile_coord& goal) const {
	const int dz = tile.tz - goal.tz;    // Got to be on same floor.
	if (dz > 5 || dz < -5) {
		return false;
	}
	const TileRect abox(tile.tx - axtiles + 1, tile.ty - aytiles + 1, axtiles, aytiles);
	return abox.intersects(destbox);
}

static void Get_closest_edge(const Block& fromvol, const Block& tovol, Tile_coord& pos1, Tile_coord& pos2) {
	const int ht1 = fromvol.h;
	const int ht2 = tovol.h;
	actor_space::closest_edges(pos1.tx, pos2.tx, fromvol.w, tovol.w);
	actor_space::closest_edges(pos1.ty, pos2.ty, fromvol.d, tovol.d);
	// Needed for sails.
	if (pos2.tz < pos1.tz) {    // Going down?
		pos2.tz += ht2 - 1;
	}
	// Use top tile.
	pos1.tz += ht1 - 1;
}

bool Fast_pathfinder_client::is_grabable_internal(
		Game_object* from, const Tile_coord& ct, const Tile_coord& dt, const Block& tovol, Fast_pathfinder_client& client) {
	ignore_unused_variable_warning(ct);
	Game_map* gmap = Game_window::get_instance()->get_map();

	Block      fromvol = from->get_block();
	Tile_coord src     = from->get_tile();
	Tile_coord dst(dt);
	Get_closest_edge(fromvol, tovol, src, dst);
	src.tz = from->get_lift();

	Astar path;
	if (!path.NewPath(src, dst, &client)) {
		return false;
	}

	Tile_coord t;    // Check each tile.
	bool       done;
	if (path.get_num_steps() == 0) {
		t = from->get_tile();
	} else {
		while (path.GetNextStep(t, done)) {
			if (t != from->get_tile() && !client.at_goal(t, dst) && gmap->is_tile_occupied(t)) {
				return false;    // Blocked.
			}
		}
	}

	if (!client.at_goal(t, dst)) {
		return false;
	}

	const Block srcvol(fromvol);
	fromvol.x += t.tx - src.tx;
	fromvol.y += t.ty - src.ty;
	fromvol.z += t.tz - src.tz;
	dst = dt;
	Get_closest_edge(fromvol, tovol, t, dst);

	Zombie zpath;
	if (!zpath.NewPath(t, dst, nullptr)) {    // Should always succeed.
		return false;
	}

	if (zpath.get_num_steps() == 0) {
		return false;
	}

	while (zpath.GetNextStep(t, done)) {
		Game_object* block;
		if (!tovol.has_world_point(t.tx, t.ty, t.tz) && !srcvol.has_world_point(t.tx, t.ty, t.tz)
			&& !fromvol.has_world_point(t.tx, t.ty, t.tz) && gmap->is_tile_occupied(t)
			&& (block = Game_object::find_blocking(t)) != nullptr &&
			// Ignore all blocking actors and movable objects.
			block->as_actor() == nullptr && !block->is_dragable()) {
			return false;    // Blocked.
		}
	}
	return true;
}

// Need this much for gems in swamp E of Empath Abbey
#define MAX_GRAB_DIST 5

bool Fast_pathfinder_client::is_grabable(
		Game_object* from,    // From this object.
		Game_object* to,      // To this object.
		int          mf) {
	if (from->distance(to) <= 1) {
		return true;    // Already okay.
	}

	for (int i = 1; i <= MAX_GRAB_DIST; i++) {
		Fast_pathfinder_client client(from, to, i, mf);
		if (is_grabable_internal(from, to->get_center_tile(), to->get_tile(), to->get_block(), client)) {
			return true;
		}
	}
	return false;
}

bool Fast_pathfinder_client::is_grabable(
		Game_object*      from,    // From this object.
		const Tile_coord& to,      // To this spot.
		int               mf) {
	if (from->distance(to) <= 1) {
		return true;    // Already okay.
	}

	for (int i = 1; i <= MAX_GRAB_DIST; i++) {
		Fast_pathfinder_client client(from, to, i, mf);
		if (is_grabable_internal(from, to, to, Block(to.tx, to.ty, to.tz, 1, 1, 1), client)) {
			return true;
		}
	}
	return false;
}

bool Fast_pathfinder_client::is_grabable(
		Actor*       from,    // From this object.
		Game_object* to       // To this object.
) {
	if (from->distance(to) <= 1) {
		return true;    // Already okay.
	}

	for (int i = 1; i <= MAX_GRAB_DIST; i++) {
		Fast_pathfinder_client client(from, to, i);
		if (is_grabable_internal(from, to->get_center_tile(), to->get_tile(), to->get_block(), client)) {
			return true;
		}
	}
	return false;
}

bool Fast_pathfinder_client::is_grabable(
		Actor*            from,    // From this object.
		const Tile_coord& to       // To this spot.
) {
	if (from->distance(to) <= 1) {
		return true;    // Already okay.
	}

	for (int i = 1; i <= MAX_GRAB_DIST; i++) {
		Fast_pathfinder_client client(from, to, i);
		if (is_grabable_internal(from, to, to, Block(to.tx, to.ty, to.tz, 1, 1, 1), client)) {
			return true;
		}
	}
	return false;
}

/*
 *  Check for an unblocked straight path.
 *  NOTE1:  This really has nothing to do with Fast_pathfinder_client.
 *  NOTE2:  This version doesn't check the z-coord at all.
 */

bool Fast_pathfinder_client::is_straight_path(
		const Tile_coord& from,    // From this spot.
		const Tile_coord& to       // To this spot.
) {
	Game_map* gmap = Game_window::get_instance()->get_map();

	Zombie path;
	if (!path.NewPath(from, to, nullptr)) {    // Should always succeed.
		return false;
	}
	Tile_coord t;    // Check each tile.
	bool       done;
	while (path.GetNextStep(t, done)) {
		if (t != from && t != to && gmap->is_tile_occupied(t)) {
			return false;    // Blocked.
		}
	}
	return true;    // Looks okay.
}

/*
 *  Check for path from one object to another, using their closest corners.
 */

bool Fast_pathfinder_client::is_straight_path(Game_object* from, Game_object* to) {
	return is_straight_path(from, to, from->get_tile());
}

// Test the same line of attack before committing to a new position.
// The attacker's current footprint will be vacant after the move.
static bool clear_line(Game_object* from, Game_object* to, const Tile_coord& origin, bool missile,
					   Tile_coord* obstruction = nullptr) {
	const Block actual = from->get_block();
	const Block fromvol(
			FIX_COORD(origin.tx - actual.w + 1), FIX_COORD(origin.ty - actual.d + 1), origin.tz, actual.w, actual.d, actual.h);
	const Block tovol = to->get_block();
	Tile_coord  pos1(origin);
	Tile_coord  pos2(to->get_tile());
	if (missile) {
		// Match Projectile_effect::init, translating the launch point to
		// a prospective firing position when evaluating a route.
		const auto here = from->get_tile();
		pos1            = from->get_missile_tile(from->get_direction(to));
		pos1.tx         = FIX_COORD(pos1.tx + origin.tx - here.tx);
		pos1.ty         = FIX_COORD(pos1.ty + origin.ty - here.ty);
		pos1.tz += origin.tz - here.tz;
		pos2 = to->get_center_tile();
	} else {
		Get_closest_edge(fromvol, tovol, pos1, pos2);
	}

	Game_map* gmap = Game_window::get_instance()->get_map();
	Zombie    path;
	if (!path.NewPath(pos1, pos2, nullptr)) {    // Should always succeed.
		return false;
	}
	Tile_coord t;    // Check each tile.
	bool       done;
	while (path.GetNextStep(t, done)) {
		if (tovol.has_world_point(t.tx, t.ty, t.tz)) {
			if (missile) {
				return true;
			}
			continue;
		}
		if (!actual.has_world_point(t.tx, t.ty, t.tz) && !fromvol.has_world_point(t.tx, t.ty, t.tz) && gmap->is_tile_occupied(t)) {
			if (obstruction) {
				*obstruction = t;
			}
			return false;
		}
	}
	return !missile;
}

bool Fast_pathfinder_client::is_straight_path(Game_object* from, Game_object* to, const Tile_coord& origin) {
	return clear_line(from, to, origin, false);
}

// Only a moving ally in the flight path is worth waiting for. A wall,
// stationary ally or enemy is an ordinary obstruction.
bool Fast_pathfinder_client::ally_crossing(Actor* shooter, Game_object* target) {
	Tile_coord tile(-1, -1, 0);
	if (clear_line(shooter, target, shooter->get_tile(), true, &tile) || tile.tx < 0) {
		return false;
	}
	Actor_vector actors;
	Game_object::find_nearby_actors(actors, tile, c_any_shapenum, 8, 32 | 128);
	for (auto* other : actors) {
		if (other != shooter && other != target && other->is_moving() && other->can_act()
			&& other->get_effective_alignment() == shooter->get_effective_alignment()
			&& other->get_block().has_world_point(tile.tx, tile.ty, tile.tz) && other->get_dest() != other->get_tile()) {
			return true;
		}
	}
	return false;
}

bool Fast_pathfinder_client::clear_missile_path(Game_object* from, Game_object* to, const Tile_coord& origin) {
	return clear_line(from, to, origin, true);
}

/*
 *  Create client for getting within a desired distance of a
 *  destination.
 */

Monster_pathfinder_client::Monster_pathfinder_client(
		Actor*            npc,    // 'Monster'.
		const Tile_coord& dest, int dist)
		: Fast_pathfinder_client(npc, dest, dist, npc->get_type_flags()), nearby(npc, npc->get_tile(), 16),
		  intelligence(npc->get_property(Actor::intelligence)) {}

/*
 *  Create client for combat pathfinding.
 */

Monster_pathfinder_client::Monster_pathfinder_client(
		Actor*       attacker,
		int          reach,    // Weapon reach in tiles.
		Game_object* target, bool require_clear_shot, int melee_reach, bool physical)
		: Fast_pathfinder_client(attacker, target, reach, attacker->get_type_flags()),
		  nearby(attacker, target ? target->get_tile() : attacker->get_tile(), 20,
				 target && reach == 1 ? target->as_actor() : nullptr),
		  attacker(attacker), opponent(target), clear_shot(require_clear_shot), physical(physical), reach(reach),
		  melee_reach(melee_reach), intelligence(attacker->get_property(Actor::intelligence)) {}

bool Monster_pathfinder_client::front_full() const {
	return opponent && opponent->as_actor() && nearby.front_full(attacker, opponent->as_actor());
}

bool Monster_pathfinder_client::at_goal(const Tile_coord& tile, const Tile_coord& goal) const {
	if (!opponent) {
		return Fast_pathfinder_client::at_goal(tile, goal);
	}
	const int distance = attacker->distance_from(tile, opponent);
	if (distance > reach || distance < min_distance || nearby.reserved(tile)) {
		return false;
	}
	if (flank && opponent->as_actor()) {
		const auto centre = tile + Tile_coord(-((get_axtiles() - 1) / 2), -((get_aytiles() - 1) / 2), 0);
		if (!actor_space::angle_bonus(opponent->as_actor()->get_dir_facing(), opponent->get_direction(centre))) {
			return false;
		}
	}
	if (melee_reach > 0 && distance <= melee_reach && opponent->as_actor()) {
		return actor_space::melee_contact(attacker, tile, opponent->as_actor()) && is_straight_path(attacker, opponent, tile);
	}
	return !clear_shot
		   || (physical && opponent->as_actor() ? clear_missile_path(attacker, opponent, tile)
												: is_straight_path(attacker, opponent, tile));
}

int Monster_pathfinder_client::estimate_cost(const Tile_coord& from, const Tile_coord& to) const {
	return actor_space::travel_cost(from, to);
}

/*
 *  Figure when to give up.
 */

int Monster_pathfinder_client::get_max_cost(int cost_to_goal    // From estimate_cost().
) const {
	int max_cost = 2 * cost_to_goal;
	// Use intelligence.
	max_cost += intelligence;
	Game_window* gwin = Game_window::get_instance();
	// Limit to 3/4 screen width.
	const int scost = 2 * ((3 * gwin->get_width()) / 4) / c_tilesize;
	if (max_cost > scost) {
		max_cost = scost;
	}
	if (max_cost < 36) {    // But not too small.
		max_cost = 36;
	}
	return max_cost;
}

/*
 *  Figure cost going from one tile to an adjacent tile (for pathfinding).
 *
 *  Output: Cost, or -1 if blocked.
 *      The 'tz' field in tile may be modified.
 */

int Monster_pathfinder_client::get_step_cost(
		const Tile_coord& from,
		Tile_coord&       to    // The tile we're going to.  The 'tz'
								//   field may be modified.
) const {
	if (Map_chunk::is_blocked(get_axtiles(), get_aytiles(), get_aztiles(), from, to, get_move_flags())) {
		return -1;
	}
	const bool finish = opponent && attacker->distance_from(to, opponent) <= reach;
	const int  space  = nearby.cost(from, to, opponent != nullptr, finish);
	return space < 0 ? -1 : actor_space::travel_cost(from, to) + 2 * space;
}
