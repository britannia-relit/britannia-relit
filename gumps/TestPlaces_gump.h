/*
Copyright (C) 2026 Britannia Relit

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
*/

#ifndef TESTPLACES_GUMP_H
#define TESTPLACES_GUMP_H

#include "Modal_gump.h"
#include "tiles.h"

#include <memory>
#include <string>
#include <vector>

class Gump_button;

/*
 *  A window for testing (F8): go to places round the world (towns, and
 *  spots for trying out the lighting), set the time of day, copy where the
 *  Avatar is to the clipboard (as a dev-script line, "tp x y z; time h m"),
 *  and show or hide the clock in the corner.
 */
class TestPlaces_gump : public Modal_gump {
	int                                       page = 0;    // 0 towns, 1 other places.
	std::vector<std::unique_ptr<Gump_button>> common;      // Always shown.
	std::vector<std::unique_ptr<Gump_button>> places[2];    // Each page's places.
	std::string                               status;      // What was copied.
	Tile_coord                                chosen{-1, -1, -1};

public:
	TestPlaces_gump();
	~TestPlaces_gump() override;

	// Where to go, once the window's closed (tx -1 if nowhere).
	Tile_coord get_chosen() const {
		return chosen;
	}

	void paint() override;
	void help();

	void close() override {
		done = true;
	}

	void show_page(int p) {
		page = p;
		paint();
	}

	void go_to(int index);
	void set_time(int hour, int minute);
	void set_weather(int kind);    // -1 auto (the seasons), 0 clear, 1 rain, 2 storm, 3 snow, 4 blizzard, 5 fog.
	void set_season(int season);   // Climate::Season: go to the middle of it.
	void set_ground(int kind);     // 0 dry, 1 wet, 2 snowy, 3 icy.
	void set_clouds(int mode);     // Light_frame::cloud_mode.
	void set_moons(int day);       // Held as on that day of their month (1-28), or -1 as the days go.
	void set_terrain(int level);   // Relief (terrain.h): 0 off, 1 subtle, 2 normal, 3 bold; 4 the contours view on or off; 5 raised or only lit.
	void copy_position();
	void toggle_clock(int state);
	Gump_button* on_button(int mx, int my) override;
};

#endif
