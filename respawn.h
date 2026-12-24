/*
 *  respawn.h - Remembered defeats: monsters slain from a monster egg stay
 *  gone for a while (or for good), and their corpses stay while the lair
 *  is empty.
 *
 *  Copyright (C) 2026 Britannia Relit. Distributed under the GNU GPL, version 2
 *  or later, like Exult.
 *
 *  Monster eggs hatch temporary monsters whenever the Avatar comes back
 *  into their area. This keeps a record per egg (its tile, map and the
 *  monster shape it spawns): how many it hatched in the current batch and
 *  how many of those died. Survivors the party merely walked away from
 *  come back as before; once the whole batch is slain the egg stays
 *  dormant for the chosen time. Monsters carry their egg's key in their
 *  attributes, so the link survives saving. 'As original' leaves the
 *  game's behaviour untouched.
 */
#ifndef RESPAWN_H
#define RESPAWN_H

#include "common_types.h"

#include <iosfwd>
#include <optional>
#include <string>

class Actor;
class Tile_coord;
class Configuration;
class IDataSource;
class ODataSource;

namespace Respawn {
struct Key {
	int map, tx, ty, tz, shape;

	bool operator<(const Key& o) const {
		if (map != o.map) {
			return map < o.map;
		}
		if (tx != o.tx) {
			return tx < o.tx;
		}
		if (ty != o.ty) {
			return ty < o.ty;
		}
		if (tz != o.tz) {
			return tz < o.tz;
		}
		return shape < o.shape;
	}
};

struct Record {
	uint8  spawned        = 0;    // Monsters created at the batch's first hatch.
	uint8  killed         = 0;    // Of those, how many died (any cause).
	uint8  flags          = 0;    // Bit 0: hostile (evil or chaotic) when created or slain.
	uint32 defeated_hours = 0;    // Game hours when 'killed' reached 'spawned'.
};

enum Flag : uint8 {
	hostile = 1
};

struct Settings {
	int cooldown_days = 7;    // 0: as original; -1: never; else game days.
	int peaceful_days = 7;    // Non-hostile batches return after this at most.
};

Settings& settings();
bool      enabled();    // cooldown_days != 0
void      load_config(Configuration* config);
void      save_config(Configuration* config);
// The options gump's choices: 0 original, 1 a day, 2 three days, 3 a week, 4 never.
int         days_for_choice(int choice);
int         choice_for_days(int days);
std::string name_for_days(int days);

// What a hatching egg may create now. 'count' holds the egg's roll going
// in and the number to create coming out.
enum class Verdict { fresh, survivors, dormant };
Verdict decide(const Key& key, int& count);
void    tag(Actor* monster, const Key& key, bool counts);    // Link it to its egg.
void    note_death(Actor* monster);                          // From Monster_actor::die.
bool    keep_body(const Actor* monster);                     // Its corpse stays.
// Count live members of this batch. If any are present, also report the first one's tile on request.
int                present(const Key& key, Tile_coord* first = nullptr);
bool    survivors_pending(const Key& key);                   // Some are missing: hatch without a roll.
bool    is_permanent(int shape);                             // Slain for good (data/respawn.txt).
std::optional<Key> key_of(const Actor* monster);
const Record*      find(const Key& key);
std::string        describe(const Key& key);    // The record's state, for listings.

void reset();    // The world is being cleared.
void write(ODataSource& out);
void read(IDataSource& in);
void report(std::ostream& out);
}    // namespace Respawn

#endif
