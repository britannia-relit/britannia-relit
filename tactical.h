/*
 *  tactical.h - Tactical combat mode: real time with pause, auto-pause
 *  triggers, standing orders and a visible action gauge.
 *
 *  Copyright (C) 2026 Britannia Relit. Distributed under the GNU GPL, version 2
 *  or later, like Exult.
 *
 *  The simulation is untouched: Combat_schedule keeps its organic,
 *  dexterity-driven action gauge and the original rules. Tactical mode only
 *  changes when the player is asked for input (the game pauses itself on
 *  the moments that matter), what a party member does next (a standing
 *  order consulted before the member's own tactic) and what the player
 *  can see (the gauge, health, hit chances, damage numbers).
 */
#ifndef TACTICAL_H
#define TACTICAL_H

#include "common_types.h"
#include "tiles.h"

#include <iosfwd>
#include <string>

class Actor;
class Configuration;
class Game_object;
class IDataSource;
class ODataSource;
class CombatOrder_gump;

namespace Tactical {
// Auto-pause triggers, each one switchable (config/gameplay/combat/tactical).
enum Trigger {
	combat_start = 0,    // An enemy is sighted (the party is engaged).
	member_ready,        // A party member needs help choosing what to do.
	member_hurt,         // A party member fell below 'hurt_percent' health.
	member_down,         // A party member fell, or was put to sleep or paralysed.
	out_of_ammo,         // A party member's weapon ran out of ammunition or charges.
	spell_done,          // A party member finished casting a spell.
	target_slain,        // A party member's target fell.
	trigger_count
};

struct Settings {
	bool triggers[trigger_count] = {true, true, true, true, true, false, false};
	int  hurt_percent            = 33;      // 'member_hurt' fires below this health fraction.
	int  slow_divisor            = 3;       // Slow motion runs time at 1/n.
	bool hover_info              = true;    // Health and hit chance under the mouse.
	bool portrait_gauge          = true;    // The action gauge on the party portraits.
	bool floating_numbers        = true;    // Damage and healing as rising numbers.
	bool hit_stop                = true;    // Brief pause on heavy melee hits (any combat mode).
	bool stagger                 = true;    // Heavy melee blows knock back and slow (tactical rules).
};

Settings&   settings();
const char* trigger_name(Trigger trigger);     // Config key.
const char* trigger_label(Trigger trigger);    // For the options gump.
void        load_config(Configuration* config);
void        save_config(Configuration* config);

bool enabled();             // Combat::mode == Combat::tactical.
bool paused();              // Enabled, and combat is paused.
bool floating_numbers();    // Rising damage numbers replace the classic text.

// Triggers (true when the game paused for it).
bool auto_pause(Trigger trigger, Actor* who, const char* detail = nullptr);
void enemy_sighted(Actor* who);
bool ready_for_orders(Actor* npc);    // The 'member_ready' prompt.
void target_lost(Actor* npc);                          // npc's target died or vanished.
void note_health(Actor* actor, int old_hp, int new_hp);
void note_member_down(Actor* actor, const char* what);
void note_death(Actor* actor);    // From Actor::die(), before the dead flag is set.
void paused_changed(bool now_paused);    // From Combat::pause() / resume().
void combat_toggled(bool in_combat);     // From Game_window::toggle_combat().
void tick(uint32 now);                   // From the main loop.
void reset();                            // The world is being cleared.
void gump_closed(CombatOrder_gump* gump);
void gump_position(int& x, int& y, int w, int h);    // Choose a clear spot for the command gump on each pause.
void gump_moved(int x, int y);                       // The player dragged it.

// Selection and orders while paused.
Actor*      selected();
void        select(Actor* actor);
void        select_next(int direction);
Actor*      attacker_for_info();    // Whose hit chances to show.

enum class Targeting { none, attack, move };
Targeting   targeting();
void        begin_targeting(Targeting what);
bool        give_order(Actor* actor, int kind, Game_object* target = nullptr, const Tile_coord& tile = Tile_coord(-1, -1, 0));
std::string order_text(const Actor* actor);
void        open_inventory(Actor* actor);
void        open_spellbook(Actor* actor);
void        resume();
void        message(const std::string& text);

// Input while paused; true when consumed. x, y are game coordinates.
bool handle_click(int x, int y, int button, bool down);
bool key(int keycode, bool down);

// Slow motion (time at 1/slow_divisor while enemies are about).
bool slow();
void toggle_slow();

// Every hit can cause sparks, blood or a flash. Only confirmed heavy
// melee hits can briefly pause the clock. In tactical mode they can
// also knock the victim back a tile and cost it gauge.
void struck(Actor* target, Game_object* attacker, int damage, int type, int old_hp, int new_hp);
void melee_contact(Actor* target, Actor* attacker, int hp_before);
void glanced(Actor* target, Game_object* attacker);    // Off its armour.
void fallen(Actor* actor);                             // Its body drops (from Actor::die).
bool melee_stagger(Actor* target, Actor* attacker, int hp_before, unsigned int extra = 0);
void dodged(Actor* target, Game_object* attacker);
void apply_reaction(const Game_object* obj, uint32 now, int& x, int& y);

// Rules.
int          hit_chance(Actor* attacker, Actor* target);    // Percent; -1 unknown, -2 out of range, -3 blocked, -4 no ammo.
std::string  attack_hint(Actor* attacker, Actor* target);
int          defence_bonus(const Actor* actor);             // The 'defend' order.
int          attack_bonus(const Actor* attacker, Game_object* target);    // Flanking.
unsigned int attack_cost(const Actor* actor, int weapon_shape);           // Gauge an attack costs.
int          gauge_percent(Actor* actor);                                 // 0-100, or -1.

// Drawing.
void paint();            // World-space marks (8-bit).
bool paint_overlay();    // Native-resolution overlay; true when it changed.

// Orders travel with the save (gamewin.dat).
void write(ODataSource& out);
void read(IDataSource& in);
void restore_orders();    // Once the NPCs exist.

void report(std::ostream& out);
}    // namespace Tactical

#endif
