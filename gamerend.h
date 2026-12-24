/*
 *  gamerend.h - Rendering methods.
 *
 *  Copyright (C) 1998-1999  Jeffrey S. Freedman
 *  Copyright (C) 2000-2022  The Exult Team
 *  Modified 2026 for the Britannia Relit fork (HD lighting, smooth walking).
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

#ifndef GAMEREND_H
#define GAMEREND_H 1

class Game_object;
class Tile_coord;
struct Gbuf_stamp;
struct Point_light;

#include <cstddef>
#include <set>
#include <vector>

/*
 *  A helper-class for rendering.
 */
class Game_render {
	unsigned long render_seq = 0;     // For marking rendered objects.
	int           skip       = 31;    // Set for each render.  We skip
									  //   painting at or above this.
	int bbox_palindex = -1;
	// Windows glowing tonight (someone's home and has a light lit).
	std::set<const Game_object*> lit_windows;

public:
	// For the dev script ('ordercheck'): if set, everything painted is noted
	// here, in the order it's painted.
	static std::vector<Game_object*>* paint_log;
	// Likewise: how many groups ordered round in a circle were painted (since
	// set to 0), and the most things in one.
	static int circles;
	static int biggest_circle;
	// (For 'ordercmp': circles cut wherever the painter comes into them, as
	// Exult did.)
	static bool plain_order;

	void paint_terrain_only(int start_chunkx, int start_chunky, int stop_chunkx, int stop_chunky);
	// Render the map & objects.
	int paint_map(int x, int y, int w, int h);
	// Paint "flat" scenery in a chunk.
	void paint_chunk_flats(int cx, int cy, int xoff, int yoff);
	void paint_chunk_flat_rles(int cx, int cy, int xoff, int yoff);
	//              // Paint blackness in a dungeon
	// void paint_dungeon_black(int cx, int cy, int xoff, int yoff, int
	// index=0);
	// Paint objects in given chunk at
	//   given lift.
	int paint_chunk_objects(int cx, int cy);
	// Paint an obj. after dependencies.
	void paint_object(Game_object* obj);

private:
	// Those being ordered by paint_object, and how many it has come to in
	// this render.
	std::vector<Game_object*> order_stack;
	unsigned int              order_next = 0;
	// Put order_stack's objects from 'first' on, each of which is to be
	// painted before another of them, in the order to paint them.
	void paint_group(std::size_t first);
	// Paint an obj. by itself.
	void paint_one(Game_object* obj);

public:
	// Render dungeon blackness
	void paint_blackness(int start_chunkx, int start_chunky, int stop_chunkx, int stop_chunky, int index = 0);
	int  get_light_strength(const Game_object* obj, const Game_object* av) const;
	// Lights for the lighting renderer: light sources on and near the
	// screen and lights the party carries.  Nearest to the Avatar first.
	void collect_lights(std::vector<Point_light>& lights);

	// Give a G-buffer stamp the glow of a magical shape (hd_lights.txt).
	// Output: false if the shape isn't magical.
	static bool apply_magic_glow(Gbuf_stamp& s, int shape);
	// Give a G-buffer stamp an enchantment's glow of the given hue (0-1).
	static void apply_aura(Gbuf_stamp& s, float hue, int glow);
	// The hue (0-1) of the enchantment shown on an actor, or < 0 if none.
	static float enchantment_hue(const Game_object* actor);
	// Is this object part of a ship (on a barge that floats)?
	bool is_ship_part(const Game_object* obj) const;
	// Someone's been struck in combat (for sparks, blood, a flash): what
	// kind of blow (lightrender.h, Impact::Kind), by whom (the spray flies
	// away from them; may be null), whether it was a heavy one, and a delay
	// before it shows (a body hitting the ground).
	static void note_impact(
			const Game_object* actor, int kind, const Game_object* from = nullptr, bool heavy = false, int delay_ms = 0);
	// An explosion scorched the ground round tile 't' ('radius' in tiles).
	static void note_scorch(const Tile_coord& t, float radius);
	// True if the lighting renderer takes over drawing this breath projectile.
	static bool note_dragon_breath(Game_object* source, const Tile_coord& dst, int travel_ms);

	bool is_window_lit(const Game_object* obj) const {
		return lit_windows.count(obj) != 0;
	}

	void increment_bbox_index();

	void set_bbox_index(int index) {
		bbox_palindex = index;
	}

	int get_bbox_index() {
		return bbox_palindex;
	}
};

#endif
