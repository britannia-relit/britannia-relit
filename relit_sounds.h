/*
 *  relit_sounds.h - Britannia Relit's own sounds.
 *
 *  Copyright (C) 2026  Britannia Relit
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
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
 */

#ifndef RELIT_SOUNDS_H
#define RELIT_SOUNDS_H

#include <string>

class Actor;
class Game_object;
class Tile_coord;

/*
 *  Sounds of our own: thunder, footsteps, bird wings and forest birdsong,
 *  the sleep time-lapse, the flying carpet, tactical combat's pause and slow
 *  motion, a ship under way.  Each is a few takes, <DATA>/relit_sounds/
 *  <name>_<n>.ogg (n from 0), one picked at random each time (never the
 *  same twice running).  At the sound effects' volume; config
 *  config/audio/effects/relit_sounds (yes) and .../footsteps (on by default in unmodded Black Gate and Serpent Isle).
 */
namespace Relit_sounds {
	// Shared world effects use the original games' terrain and creature IDs.
	bool supported_game();
	bool is_wolf(int shape);

	// Is there a take of 'name'?
	bool have(const std::string& name);

	// Play a take of 'name', volume 0-255. False if no sound started.
	bool play(const std::string& name, int volume = 255);

	// Keep 'name' playing round and round at 'volume' (0-255), starting it
	// if it isn't; volume 0 stops it.
	void loop(const std::string& name, int volume);
	void stop_loop(const std::string& name);

	// Avoid starting a second ambient loop during dialogue.
	bool exploration_ambience_playing();

	// These loops supply their own outdoor bird and insect ambience.
	bool outdoor_ambience_playing();
	bool skara_brae_playing();

	// Use the seasonal clock even if HD lighting is disabled.
	bool nighttime();
	void tree_sounds(const Tile_coord* perch, bool dense, bool fair);

	// Played instruments are local world sounds, independent of the score.
	bool play_instrument(Game_object* obj, int track);
	bool musician_playing(Game_object* obj, bool start);

	// One arrival call for a newly placed pack.
	void wolf_spawned(Actor* wolf);
	// Interrupt any nearby howl as soon as a wolf starts its strike.
	void wolf_attack();
	void wolf_down(const Actor* wolf);

	// A snake strikes even when its bite misses.
	bool snake_strike(const Actor* snake);

	// Replace the scheduled weapon sound only when the jet has its own audio.
	bool has_dragon_jet(const Actor* dragon);
	void dragon_jet(const Actor* dragon);

	// A sitting frog on a nearby bank, positioned at its drawn tile.
	bool frog_ribbit(const Tile_coord& source, int distance);
	// Leave a short gap before the next background cricket chirp.
	bool frog_recently_called();

	// Nearby attacks briefly quiet outdoor wildlife. Combat layers follow
	// actual contact, independently of tactical pause and hit-stop settings.
	void disturbance(const Tile_coord& source);
	bool wildlife_quiet(Tile_coord* source = nullptr);
	void heavy_hit(const Actor* target, bool bone);
	void reset_combat();

	// A tile movement. Use the Avatar's cadence for the party.
	void footstep(const Actor* act);

	// Check the Avatar’s final pose after smooth walking adjusts sideways strides.
	void update_footsteps();

	// A moving ship or carpet loops its sound
	// ("ship", "carpet"), and stops it a moment after it stops.
	void update();

	// The sound a footstep there makes ("step_grass", ...; "" none).
	std::string footstep_name(const Actor* act);
}    // namespace Relit_sounds

#endif
