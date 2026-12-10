/*
 *  Npctime.h - Timed-even handlers for NPC's.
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

#ifndef NPCTIME_H
#define NPCTIME_H 1

#include "tiles.h"
#include "tqueue.h"

#include <map>
#include <memory>
#include <string>

class Game_window;
class Game_object;
class Actor;
class Npc_hunger_timer;
class Npc_poison_timer;
class Npc_sleep_timer;
class Npc_invisibility_timer;
class Npc_protection_timer;
class Npc_bleed_timer;
class Npc_flag_timer;

/*
 *  List of references to timers for an NPC.
 */
class Npc_timer_list {
	using unique_flag_timer = std::unique_ptr<Npc_flag_timer>;
	std::weak_ptr<Game_object>              npc;
	std::unique_ptr<Npc_hunger_timer>       hunger;
	std::unique_ptr<Npc_poison_timer>       poison;
	std::unique_ptr<Npc_sleep_timer>        sleep;
	std::unique_ptr<Npc_invisibility_timer> invisibility;
	std::unique_ptr<Npc_protection_timer>   protection;
	std::map<int, unique_flag_timer>        flags;
	std::unique_ptr<Npc_bleed_timer>        bleed;

	void start_flag(int flag);
	void stop_hunger();
	void stop_poison();
	void stop_sleep();
	void stop_invisibility();
	void stop_protection();
	void stop_flag(int flag);
	void stop_bleeding();

	std::shared_ptr<Actor> get_npc() const;

public:
	friend class Npc_hunger_timer;
	friend class Npc_poison_timer;
	friend class Npc_sleep_timer;
	friend class Npc_invisibility_timer;
	friend class Npc_protection_timer;
	friend class Npc_flag_timer;
	friend class Npc_bleed_timer;
	Npc_timer_list(Actor* n);
	~Npc_timer_list();
	void start_hunger();
	void start_poison();
	void start_sleep();
	void start_invisibility();
	void start_protection();
	void start_might();
	void start_curse();
	void start_charm();
	void start_paralyze();
	void start_bleeding();
};

/*
 *  Party idle talk.  Now and then, while the party is just walking about
 *  (no gump or conversation open, no fight on, the Avatar free to move),
 *  the usecode function named 'party_idle' in the patch usecode is called
 *  with the Avatar as 'item' and event Usecode_machine::party_idle, so a
 *  script can have the companions say something to each other.  Nothing
 *  happens without such a function; config/gameplay/party_talk_seconds is
 *  the rough spacing between calls (the actual wait is half to one and a
 *  half times that; 0 turns it off).  Once the Avatar has stood on the
 *  same tile for config/gameplay/party_bored_seconds (30; 0 for never) the
 *  function is called with event party_bored instead: the companions have
 *  got bored.  That is meant to be rare: one roll per standstill, won one
 *  time in config/gameplay/party_bored_chance (3), and never within
 *  config/gameplay/party_bored_cooldown seconds (600) of the last one, so a
 *  scene's own walking about cannot start another on top of it.
 */
class Party_talk_timer : public Time_sensitive {
	int           fun_id   = -1;
	int           interval = 0;    // Seconds between calls, about.
	int           bored    = 0;    // Seconds of standing still before 'bored'.
	int           bored_cooldown = 600;    // Seconds between bored scenes at least.
	int           bored_chance   = 3;      // One standstill in this many gets a scene.
	unsigned long last_bored     = 0;      // When the last bored scene started (ms).
	unsigned long quiet_until    = 0;      // The engine's own companion chatter holds off till then.
	unsigned long next     = 0;    // Earliest time of the next call (ms).
	Tile_coord    still_at;        // Where the Avatar has been standing...
	unsigned long still_since = 0;    // ...and since when (ms).
	bool          bored_done  = false;    // Bored was sent for this standstill.

	int           poked    = -1;    // Event to send at the next check (dev).

	static Party_talk_timer the_timer;
	bool                    ok_now() const;
	void                    handle_event(unsigned long curtime, uintptr udata) override;

public:
	static void start();    // Called when a game has been set up.
	// Call the function at the next check (dev), with this event.
	static void poke(bool bored = false);
	// What stops a call right now ("" if nothing).
	static std::string why_not();
	static bool active() {
		return the_timer.fun_id >= 0 && the_timer.interval > 0;
	}
	// A scene or exchange is playing: the companions' built-in remarks
	// (hunger, the cold, catching up) wait.
	static bool quiet();
};

#endif /* INCL_NPCTIME */
