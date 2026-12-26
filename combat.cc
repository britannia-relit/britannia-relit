/*
 *  combat.h - Combat scheduling.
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

#include "combat.h"

#include "Astar.h"
#include "Audio.h"
#include "Gump_manager.h"
#include "actions.h"
#include "actors.h"
#include "ammoinf.h"
#include "animate.h"
#include "cheat.h"
#include "combat_opts.h"
#include "tactical.h"
#include "effects.h"
#include "exult.h"
#include "game.h"
#include "gameclk.h"
#include "gamemap.h"
#include "gamewin.h"
#include "items.h"
#include "monstinf.h"
#include "objs.h"
#include "paths.h"
#include "ready.h"
#include "relit_sounds.h"
#include "shapeinf.h"
#include "spellbook.h"
#include "touchui.h"
#include "ucmachine.h"
#include "ucsched.h"
#include "ucscriptop.h"
#include "usefuns.h"
#include "weaponinf.h"

#include <array>
#include <limits>
#include <unordered_map>
#include <memory>

using std::cout;
using std::endl;
using std::list;
using std::rand;

unsigned long Combat_schedule::battle_time     = static_cast<unsigned long>(-30000);
unsigned long Combat_schedule::battle_end_time = 0;

bool         Combat::paused                 = false;
int          Combat::difficulty             = 0;
Combat::Mode Combat::mode                   = Combat::tactical;
bool         Combat::show_hits              = false;
bool         Combat::charmed_more_difficult = false;

extern bool combat_trace;

bool Combat_range::physical_missile(const Weapon_info* weapon, const Ammo_info* ammo) {
	return weapon && !weapon->no_blocking() && !weapon->explodes() && !weapon->returns() && !weapon->uses_charges()
		   && weapon->get_usecode() <= 0 && weapon->get_damage_type() == Weapon_data::normal_damage
		   && (!ammo
			   || (!ammo->no_blocking() && !ammo->explodes() && !ammo->returns() && !ammo->is_homing()
				   && ammo->get_damage_type() == Weapon_data::normal_damage));
}

Combat_range::Combat_range(Game_object* actor, int weapon_shape, const Weapon_info* weapon, bool casting) {
	if (casting) {
		// Directed book spells require a clear lane. Manual usecode spells
		// and innate abilities keep their own targeting rules.
		reach         = 0;
		limit         = 12;
		projectile    = true;
		physical      = false;
		through_walls = false;
		return;
	}
	const auto* monster = actor->get_info().get_monster_info();
	reach               = weapon ? weapon->get_range() : (monster ? monster : Monster_info::get_default())->get_reach();
	limit               = actor->get_effective_range(weapon, reach);
	projectile          = weapon && weapon->get_uses() == Weapon_info::ranged;

	// Preserve the collision exemption of magical missiles.
	physical      = false;
	through_walls = weapon && weapon->no_blocking();
	if (!through_walls && (projectile || limit > reach) && weapon) {
		Game_object* ammo   = nullptr;
		const int    family = weapon->get_ammo_consumed();
		const int    proj   = weapon->get_projectile();
		actor->get_weapon_ammo(weapon_shape, family, proj, true, &ammo, family >= 0);
		const int   shape = ammo ? ammo->get_shapenum() : (proj >= 0 ? proj : weapon_shape);
		const auto* info  = ShapeID::get_info(shape).get_ammo_info();
		physical          = physical_missile(weapon, info);
		through_walls    = info && info->no_blocking();
	}
}

bool Combat_range::in_range(Game_object* actor, Game_object* target, int distance) const {
	if (distance > limit) {
		return false;
	}
	return ranged(distance) || !actor->as_actor() || !target || !target->as_actor()
		   || actor_space::melee_contact(actor->as_actor(), actor->get_tile(), target->as_actor());
}

bool Combat_range::clear(Game_object* actor, Game_object* target, int distance) const {
	if (physical && ranged(distance) && actor->as_actor() && target && target->as_actor()) {
		return Fast_pathfinder_client::clear_missile_path(actor, target, actor->get_tile());
	}
	return !needs_clear_path(distance) || Fast_pathfinder_client::is_straight_path(actor, target);
}

/*
 *  Is a given ammo shape in a given family.
 */

bool In_ammo_family(int shnum, int family) {
	if (shnum == family) {
		return true;
	}
	const Ammo_info* ainf = ShapeID::get_info(shnum).get_ammo_info();
	return ainf != nullptr && ainf->get_family_shape() == family;
}

/*
 *  Start music for combat.
 *  If continuous is true, the music will not be stopped when combat ends.
 */

void Combat_schedule::start_music_combat(Combat_song song, bool continuous) {
#ifdef DEBUG
	cout << "Audio subsystem request: Combat Music start " << int(song) << endl;
#endif
	if (!Audio::get_ptr()) {
		return;
	}

	int num = -1;

	switch (song) {
	case CSBattle_Over:
		num = Audio::game_music(9);
		break;

	case CSAttacked1:
		num = Audio::game_music(11);
		break;

	case CSAttacked2:
		num = Audio::game_music(12);
		break;

	case CSVictory:
		num = Audio::game_music(15);
		break;

	case CSRun_Away:
		num = Audio::game_music(16);
		break;

	case CSDanger:
		num = Audio::game_music(10);
		break;

	case CSHidden_Danger:
		num = Audio::game_music(18);
		break;

	case CSAvatar_died:
		// In the original this plays when the Avatar dies in combat and the
		// game reloads. As we have almost instant load times, this makes no
		// sense to play.
		num = Audio::game_music(17);
		break;

	default:
		CERR("Error: Unable to Find combat track for song " << song << ".");
		return;    // Unknown song
	}

	Audio::get_ptr()->start_music(num, continuous);
}

/*
 *  Check for nearby hostiles and play danger music if needed.
 */

void Combat_schedule::danger_music() {
	Game_window* gwin = Game_window::get_instance();
	if (gwin->in_combat()) {
		return;    // Already in combat, let combat music handle it
	}

	MyMidiPlayer* player = Audio::get_ptr()->get_midi();
	if (!player) {
		return;
	}
	const bool nearby_hostile = gwin->is_hostile_nearby();
	const int  current_track  = player->get_current_track();

	// Check if any combat music is currently playing
	bool is_combat_music_playing
			= (current_track == CSBattle_Over || current_track == CSDanger || current_track == CSAttacked1
			   || current_track == CSAttacked2 || current_track == CSVictory || current_track == CSRun_Away
			   || current_track == CSAvatar_died || current_track == CSHidden_Danger);

	if (nearby_hostile && !is_combat_music_playing) {
		// Hostiles nearby but not playing danger music
		start_music_combat(CSDanger, false);
	} else if (!nearby_hostile && (current_track == CSDanger || current_track == CSAttacked1 || current_track == CSAttacked2)) {
		// Escaped hostiles - switch to hidden danger
		start_music_combat(CSHidden_Danger, false);
	}
}

/*
 *  Start music if battle has recently started.
 */

void Combat_schedule::start_battle() {
	if (started_battle) {
		return;
	}
	if (npc->is_in_party() || npc == gwin->get_main_actor()) {
		Tactical::enemy_sighted(npc);    // Tactical mode may pause here.
	}
	// But only if Avatar is main char.
	if (gwin->get_camera_actor() != gwin->get_main_actor()) {
		return;
	}
	const unsigned long curtime = Game::get_ticks();
	// If this is the avatar, and it has been at least .5 minute since last
	// start, then change music. This allows the danger music to be heard.
	Game_object* target = npc->get_target();
	if (npc == gwin->get_main_actor() && curtime - battle_time >= 30000 && (!opponents.empty() || (target && target->as_actor()))) {
		start_music_combat((rand() % 2) ? CSAttacked1 : CSAttacked2, false);
		battle_time     = curtime;
		battle_end_time = curtime - 1;
	}
	started_battle = true;
}

/*
 *  This (static) method is called when a monster dies.  It checks to
 *  see if there are still hostile NPC's around.  If not, it plays
 *  'victory' music.
 */

void Combat_schedule::monster_died() {
	if (battle_end_time >= battle_time) {    // Battle raging?
		return;                              // No, it's over.
	}
	Actor_vector nearby;    // Get all nearby NPC's.
	gwin->get_nearby_npcs(nearby);
	for (auto* actor : nearby) {
		if (!actor->is_dead() && !actor->is_knocked_out() && actor->get_effective_alignment() >= Actor::evil
			&& !retreating(actor)) {
			return;    // Still possible enemies.
		}
	}
	battle_end_time = Game::get_ticks();
	// Figure #seconds battle lasted.
	const unsigned long len  = (battle_end_time - battle_time) / 1000;
	const bool          hard = len > 15u && (rand() % 60u < len);
	start_music_combat(hard ? CSBattle_Over : CSVictory, false);
}

// These shapes have different meanings in SI and in mods.
static bool bg_creature(Actor* actor, int shape) {
	return GAME_BG && actor->get_shapenum() == shape && Game::get_modtitle().empty() && !actor->is_in_party()
		   && actor->get_schedule_type() != Schedule::duel;
}

static bool wounded_retreat(Actor* npc) {
	const int hp = npc->get_property(Actor::health);
	if (hp <= 0 || hp >= 3 || bg_creature(npc, 528) || npc->is_tactical_skeleton()
		|| hp >= npc->get_property(Actor::strength) || npc == Game_window::get_instance()->get_main_actor()
		|| npc->get_attack_mode() == Actor::berserk || npc->get_attack_mode() == Actor::manual
		|| npc->get_schedule_type() == Schedule::duel || !(npc->get_type_flags() & MOVE_ALL)) {
		return false;
	}
	// Ordinary BG pirates and cyclopes keep fighting at 1-2 HP. Marking
	// them routed also made the party stand down before the last hit.
	// Named encounters (including the Dagger Isle cyclops) and explicit
	// Flee orders have their own rules.
	if (GAME_BG && (npc->get_shapenum() == 401 || npc->get_shapenum() == 501) && npc->is_tactical_monster()) {
		return false;
	}
	const auto* info = npc->get_info().get_monster_info();
	return !info || !info->cant_die();
}

bool Combat_schedule::should_retreat() const {
	return wounded_retreat(npc);
}

bool Combat_schedule::retreating(Actor* actor) {
	if (Tactical::enabled() && actor->is_in_party() && actor->get_combat_order().active()) {
		return actor->get_combat_order().kind == Combat_order::retreat;
	}
	return actor->get_attack_mode() == Actor::flee || (actor->can_act() && wounded_retreat(actor));
}

// A change of allegiance also invalidates standing orders. Nearby NPCs
// do not include the Avatar or necessarily every companion.
void Combat_schedule::stop_attacking_npc(Game_object* npc, bool changed_sides) {
	Actor_vector nearby;
	gwin->get_nearby_npcs(nearby);
	if (changed_sides) {
		Actor*    party[9];
		const int count = gwin->get_party(party, 1);
		nearby.insert(nearby.end(), party, party + count);
		if (Actor* actor = npc->as_actor()) {
			actor->get_combat_order().clear();
			actor->set_attack_target(nullptr, -1);
		}
	}
	for (auto* actor : nearby) {
		if (changed_sides) {
			// A scripted cast can already have a separate pending attack.
			Game_object* pending = nullptr;
			Tile_coord   tile;
			if (actor->get_attack_target(pending, tile) && pending == npc) {
				actor->set_attack_target(nullptr, -1);
			}
			auto& order = actor->get_combat_order();
			if (order.kind == Combat_order::attack && order.target.lock().get() == npc) {
				order.clear();
			}
		}
		if (actor->get_target() == npc) {
			actor->set_target(nullptr);
		}
	}
}

/*
 *  This (static) method is called to stop attacking a given NPC.
 *  This can happen because the NPC died or fell asleep.
 */

void Combat_schedule::stop_attacking_invisible(Game_object* npc) {
	Actor_vector nearby;    // Get all nearby NPC's.
	gwin->get_nearby_npcs(nearby);
	for (auto* actor : nearby) {
		if (actor->get_target() == npc && !actor->can_see_invisible()) {
			actor->set_target(nullptr);
		}
	}
}

/*
 *  Can a given shape teleport? summon?  turn invisible?
 */

static bool Can_teleport(Actor* npc) {
	if (npc->get_flag(Obj_flags::no_spell_casting)) {
		return false;
	}
	return npc->get_info().can_teleport();
}

static bool Can_summon(Actor* npc) {
	if (npc->get_flag(Obj_flags::no_spell_casting)) {
		return false;
	}
	return npc->get_info().can_summon();
}

static bool Can_be_invisible(Actor* npc) {
	if (npc->get_flag(Obj_flags::no_spell_casting)) {
		return false;
	}
	return npc->get_info().can_be_invisible();
}

/*
 *  Certain monsters (wisps, mages) can teleport during battle.
 */

bool Combat_schedule::teleport() {
	Game_object* trg = npc->get_target();    // Want to get close to targ.
	if (!trg) {
		return false;
	}
	const unsigned int curtime = gwin->get_tqueue()->active_ticks();
	if (teleport_time && static_cast<int>(curtime - teleport_time) < 0) {
		return false;
	}
	teleport_time   = curtime + 2000 + rand() % 2000;
	Tile_coord dest = trg->get_tile();
	dest.tx += 4 - rand() % 8;
	dest.ty += 4 - rand() % 8;
	dest = Map_chunk::find_spot(dest, 3, npc, 1);
	if (dest.tx == -1 || actor_space::blocked(npc, dest, -1, true)) {
		return false;    // No spot found.
	}
	Tile_coord src = npc->get_tile();
	if (dest.distance(src) > 7 && rand() % 2 != 0) {
		return false;    // Got to give Avatar a chance to
	}
	//   get away.
	// Create fire-field where he was.
	src.tz = npc->get_chunk()->get_highest_blocked(src.tz, src.tx % c_tiles_per_chunk, src.ty % c_tiles_per_chunk);
	if (src.tz < 0) {
		src.tz = 0;
	}
	const Shape_info& inf       = npc->get_info();
	const bool        fire_safe = inf.get_monster_info_safe()->get_immune() & (1 << Weapon_data::fire_damage);
	eman->add_effect(std::make_unique<Fire_field_effect>(src, npc->get_property(Actor::intelligence), fire_safe));
	const int sfx = Audio::game_sfx(43);
	Audio::get_ptr()->play_sound_effect(sfx, npc);    // The weird noise.
	// check line of sight now to give it the appearance of the spell
	// failing as in the original
	if (!Fast_pathfinder_client::is_straight_path(npc, trg)) {
		return true;
	}
	npc->move(dest.tx, dest.ty, dest.tz);
	// Show the stars.
	eman->add_effect(std::make_unique<Sprites_effect>(7, npc, 0, 0, 0, 0));
	return true;
}

/*
 *  Some monsters can do the "summon" spell.
 */

bool Combat_schedule::summon() {
	Game_object* trg = npc->get_target();
	if (!Fast_pathfinder_client::is_straight_path(npc, trg)) {
		return false;
	}
	ucmachine->call_usecode(SummonSpellUsecode, npc, Usecode_machine::double_click);
	npc->start_std();    // Back into queue.
	return true;
}

/*
 *  Some can turn invisible.
 */

bool Combat_schedule::be_invisible() {
	Object_sfx::Play(npc, Audio::game_sfx(44));
	gwin->get_effects()->add_effect(std::make_unique<Sprites_effect>(12, npc, 0, 0, 0, 0, 0, -1));
	npc->set_flag(Obj_flags::invisible);
	npc->add_dirty();
	npc->start_std();    // Back into queue.
	return true;
}

/*
 *  Off-screen?
 */

inline bool Off_screen(Game_window* gwin, Game_object* npc) {
	// See if off screen.
	const Tile_coord t      = npc->get_tile();
	const TileRect   screen = gwin->get_win_tile_rect().enlarge(2);
	return !screen.has_world_point(t.tx, t.ty);
}

bool Combat_schedule::is_enemy(int align, int other) {
	switch (align) {
	case Actor::good:
		return other == Actor::evil || other == Actor::chaotic;
	case Actor::evil:
		return other == Actor::good || other == Actor::chaotic;
	case Actor::neutral:
		return false;
	case Actor::chaotic:
		return other == Actor::evil || other == Actor::good;
	}
	return true;    // This should never happen.
}

// Automatic attacks stop at knockout. An explicit attack order can
// still finish its designated opponent, including a sleeping target.
static bool skip_defeated(Actor* attacker, Actor* foe) {
	if (!foe || !foe->is_knocked_out() || !Tactical::enabled() || attacker->get_schedule_type() == Schedule::duel
		|| attacker->get_attack_mode() == Actor::manual) {
		return false;
	}
	const auto& order = attacker->get_combat_order();
	return !attacker->is_in_party() || order.kind != Combat_order::attack || order.target.lock().get() != foe;
}

// Do not pursue a routed enemy, even if a parting shot drops it.
// A parting blow in contact is fine. Only an explicit attack pursues a fleeing foe.
static bool avoid_chase(Actor* actor, Actor* foe, const Combat_range& range) {
	if (skip_defeated(actor, foe)) {
		return true;
	}
	if (!foe || !actor->is_in_party() || actor->get_schedule_type() == Schedule::duel
		|| actor->get_attack_mode() == Actor::manual
		|| (Tactical::enabled() && actor->get_combat_order().kind == Combat_order::attack)
		|| (!foe->is_knocked_out() && !Combat_schedule::retreating(foe))) {
		return false;
	}
	const int dist = actor->distance(foe);
	return (Tactical::enabled() && dist > 1) || !range.in_range(actor, foe, dist) || !range.clear(actor, foe, dist);
}

bool Combat_schedule::suitable_spell_target(Actor* target) const {
	if (!spellbook) {
		return true;
	}
	// Explicit attack orders keep their chosen victim. A manual cast via
	// the spellbook gump never consults the combat scheduler.
	const auto& order = npc->get_combat_order();
	if (npc->get_attack_mode() == Actor::manual
		|| (Tactical::enabled() && order.kind == Combat_order::attack && order.target.lock().get() == target)) {
		return true;
	}
	if (!spellbook->can_affect(target)) {
		return false;
	}
	return last_status_spell != spellbook->attack_spell() || last_spell_target.lock().get() != target
		   || gwin->get_tqueue()->active_ticks() >= retry_spell_at;
}

void Combat_schedule::remember_spell_target(Actor* target) {
	if (!target || !spellbook->is_status_spell()) {
		last_status_spell = -1;
		return;
	}
	// If a status stuck, can_affect already excludes the victim. After
	// two attempts on the same foe give other targets a turn.
	const auto now = gwin->get_tqueue()->active_ticks();
	const bool repeated = last_status_spell == prepared_spell && last_spell_target.lock().get() == target;
	last_status_spell = prepared_spell;
	last_spell_target = weak_from_obj(target);
	retry_spell_at = repeated ? now + 8000 : 0;
}

/*
 *  Find nearby opponents in the 9 surrounding chunks.
 */

void Combat_schedule::find_opponents() {
	opponents.clear();
	Game_window* gwin = Game_window::get_instance();
	Actor_vector nearby;
	Actor_vector sleeping;    // Get all nearby NPC's.
	gwin->get_nearby_npcs(nearby);
	Actor* avatar = gwin->get_main_actor();
	nearby.push_back(avatar);    // Incl. Avatar!
	const bool charmed_avatar = Combat::charmed_more_difficult && avatar->get_effective_alignment() != Actor::good;
	// See if we're a party member.
	const bool in_party      = npc->is_in_party() || npc == avatar;
	const int  npc_align     = npc->get_effective_alignment();
	const bool see_invisible = npc->can_see_invisible();
	for (auto* actor : nearby) {
		if (actor->is_dead() || skip_defeated(npc, actor) || (!see_invisible && actor->get_flag(Obj_flags::invisible))) {
			continue;    // Dead or invisible.
		}
		if (is_enemy(npc_align, actor->get_effective_alignment())) {
			if (actor->get_flag(Obj_flags::asleep)) {
				// sleeping
				sleeping.push_back(actor);
				if (combat_trace) {
					cout << npc->get_name() << " pushed back(asleep,1) " << actor->get_name() << endl;
				}
			} else {
				opponents.push_back(actor->weak_from_this());
				if (combat_trace) {
					cout << npc->get_name() << " pushed back(1) " << actor->get_name() << endl;
				}
			}
		} else if (in_party && actor != npc && npc_align != actor->get_effective_alignment()) {
			// A neutral actor may be attacking the party. Verify the live
			// target before treating them as hostile.
			auto* target = actor->get_target();
			auto* victim = target ? target->as_actor() : nullptr;
			if (victim && (victim == avatar || victim->is_in_party()) && !victim->is_dead()
				&& victim->get_effective_alignment() == npc_align) {
				opponents.push_back(actor->weak_from_this());
			}
		}
	}
	// None found?  Use Avatar's if same effective alignment
	if (opponents.empty() && in_party && avatar->get_effective_alignment() == npc_align) {
		Game_object* opp    = avatar->get_target();
		Actor*       oppnpc = opp ? opp->as_actor() : nullptr;
		if (oppnpc && oppnpc != npc && !oppnpc->is_dead() && !oppnpc->is_in_party()
			&& (see_invisible || !oppnpc->get_flag(Obj_flags::invisible)) && oppnpc->get_effective_alignment() != npc_align
			&& oppnpc->get_schedule_type() == Schedule::combat) {
			opponents.push_back(oppnpc->weak_from_this());
			if (combat_trace) {
				cout << npc->get_name() << " pushed back (4) " << oppnpc->get_name() << endl;
			}
		}
	}
	// Still none? Try the sleeping/unconscious foes.
	if (opponents.empty() && !sleeping.empty() && (npc != avatar || charmed_avatar)) {
		for (auto* act : sleeping) {
			opponents.push_front(weak_from_obj(act));
		}
		if (combat_trace) {
			cout << npc->get_name() << " pushed back asleep opponents" << endl;
		}
	}
	if (spellbook) {
		opponents.remove_if([this](const auto& weak) {
			const auto foe = weak.lock();
			return !foe || !suitable_spell_target(foe->as_actor());
		});
	}
	if (in_party && !opponents.empty()) {
		int                points, shape;
		Game_object*       item;
		const Weapon_info* info = npc->get_weapon(points, shape, item);
		const Combat_range range(npc, shape, info, spellbook != nullptr);
		opponents.remove_if([&](const auto& weak) {
			const auto foe = weak.lock();
			return !foe || avoid_chase(npc, foe->as_actor(), range);
		});
	}
}

/*
 *  Find weakest opponent.
 *
 *  Output: ->attacker in opponents, or opponents.end() if not found.
 */

std::list<Game_object_weak>::iterator Combat_schedule::find_weakest_opponent() {
	int  least_hp       = std::numeric_limits<int>::max();
	int  nearest        = 0;
	auto least_opp_link = opponents.end();
	for (auto it = opponents.begin(); it != opponents.end(); ++it) {
		const Actor_shared opp = std::static_pointer_cast<Actor>(it->lock());
		if (!opp) {
			continue;
		}
		const int hp   = opp->get_property(Actor::health);
		const int dist = npc->distance(opp.get());
		if (hp < least_hp || (hp == least_hp && dist < nearest)) {
			least_hp       = hp;
			nearest        = dist;
			least_opp_link = it;
		}
	}
	return least_opp_link;
}

/*
 *  Find strongest opponent.
 *
 *  Output: ->attacker in opponents, or opponents.end() if not found.
 */

std::list<Game_object_weak>::iterator Combat_schedule::find_strongest_opponent() {
	int  best_str      = -100;
	auto best_opp_link = opponents.end();
	for (auto it = opponents.begin(); it != opponents.end(); ++it) {
		const Actor_shared opp = std::static_pointer_cast<Actor>(it->lock());
		if (!opp) {
			continue;
		}
		// TODO: Maybe look at current health instead? Or perhaps use a
		// more complex metric, maybe based on the amount of experience
		// gained from defeating the NPC?
		int str = opp->get_property(Actor::strength);
		if (str > best_str) {
			best_str      = str;
			best_opp_link = it;
		}
	}
	return best_opp_link;
}

// Oppressor numbers survive disengagement and spawned actors often
// share the number -1. Count current allied targets once per decision.
static std::unordered_map<Game_object*, int> attack_pressure(Actor* npc) {
	std::unordered_map<Game_object*, int> pressure;
	auto*                                 window = Game_window::get_instance();
	Actor_vector                          nearby;
	window->get_nearby_npcs(nearby);
	nearby.push_back(window->get_main_actor());
	for (auto* ally : nearby) {
		auto* target = ally->get_target();
		if (target && ally != npc && !ally->is_dead() && ally->can_act()
			&& ally->get_effective_alignment() == npc->get_effective_alignment() && ally->get_attack_mode() != Actor::flee
			&& ally->distance(target) <= 16) {
			++pressure[target];
		}
	}
	return pressure;
}

// Melee fighters give a nearby threat to a friendly archer a
// head start in target selection. Do not abandon an adjacent opponent.
static bool threatens_archer(Actor* fighter, Actor* enemy) {
	if (fighter->distance(enemy) > 5 || !enemy->can_act()) {
		return false;
	}
	auto* target = enemy->get_target();
	auto* ally   = target ? target->as_actor() : nullptr;
	if (!ally || ally == fighter || ally->is_dead() || enemy->distance(ally) > 2
		|| ally->get_effective_alignment() != fighter->get_effective_alignment()) {
		return false;
	}
	int         points;
	const auto* bow = ally->get_weapon(points);
	return bow && bow->get_uses() == Weapon_info::ranged;
}

// Explicit protection takes precedence over assisting another companion.
static int protection_priority(Actor* npc, Actor* enemy) {
	auto* target = enemy ? enemy->get_target() : nullptr;
	auto* ally   = target ? target->as_actor() : nullptr;
	if (!ally || ally == npc || ally->is_dead() || !enemy->can_act()
		|| (!ally->is_in_party() && ally != Game_window::get_instance()->get_main_actor())
		|| ally->get_effective_alignment() != npc->get_effective_alignment()) {
		return 0;
	}
	if (ally->is_combat_protected()) {
		return 2;
	}
	return !ally->can_act() || ally->get_property(Actor::health) * 3 <= ally->get_effective_prop(Actor::strength)
		   || (Tactical::enabled() && threatens_archer(npc, enemy));
}

// Only the return to guard counts as recovery. Changing actions or
// taking a new order ends the opening without a separate timer.
class Weapon_recovery final : public Frames_actor_action {
public:
	using Frames_actor_action::Frames_actor_action;
};

bool Combat_schedule::exposed_to(Actor* attacker) const {
	if (state == approach && dynamic_cast<Weapon_recovery*>(npc->get_action())) {
		return true;
	}
	if (state != strike && state != fire) {
		return false;
	}
	const auto target = shot_target.lock();
	auto*      other  = target ? target->as_actor() : nullptr;
	return other && other != attacker && other == npc->get_target() && other->can_act()
		   && other->get_effective_alignment() == attacker->get_effective_alignment();
}

static bool sees_opening(Actor* npc, Actor* foe) {
	if (!foe || !Tactical::enabled() || npc->is_in_party() || npc->get_schedule_type() == Schedule::duel
		|| !npc->is_sentient() || bg_creature(npc, 528) || bg_creature(npc, 501) || bg_creature(npc, 537)) {
		return false;
	}
	const auto* combat = dynamic_cast<Combat_schedule*>(foe->get_schedule());
	return combat && combat->exposed_to(npc);
}

std::list<Game_object_weak>::iterator Combat_schedule::find_nearest_opponent(bool flank) {
	const bool assist = npc->is_in_party() && Tactical::enabled() && !npc->get_combat_order().active();
	bool guard = !flank && npc->get_schedule_type() != Schedule::duel
				 && (assist || (!npc->is_in_party() && npc->get_info().get_shape_class() == Shape_info::human));
	if (guard) {
		int         points;
		const auto* equipped = npc->get_weapon(points);
		guard = !equipped || equipped->get_uses() != Weapon_info::ranged;
	}
	auto pressure = attack_pressure(npc);
	int  best     = std::numeric_limits<int>::max();
	auto choice   = opponents.end();
	for (auto it = opponents.begin(); it != opponents.end(); ++it) {
		const auto opp = std::static_pointer_cast<Actor>(it->lock());
		if (!opp) {
			continue;
		}
		const int dist  = npc->distance(opp.get());
		const int count = pressure[opp.get()];
		int       score = dist + (flank ? (count ? -3 : 0) : std::min(count, 3) * 2);
		if (dist <= 1 && !flank) {
			score -= guard ? 10 : 4;
		} else if (guard && threatens_archer(npc, opp.get())) {
			// The archer returning fire still needs a guard.
			const bool returning_fire = opp->get_target()->as_actor()->get_target() == opp.get();
			if (!assist || count <= int(returning_fire)) {
				score -= assist && returning_fire ? 6 : 4;
			}
		}
		// Prefer a nearby opening without abandoning a current fight.
		if (!flank && dist <= 5 && count < 2 && sees_opening(npc, opp.get())) {
			score -= 3;    // Slightly outweigh one ally's pressure.
		}
		if (retreating(opp.get()) || !opp->can_act()) {
			score += 32;
		}
		if (score < best) {
			best   = score;
			choice = it;
		}
	}
	return choice;
}

std::list<Game_object_weak>::iterator Combat_schedule::find_random_opponent() {
	const auto pressure = attack_pressure(npc);
	auto       choice   = opponents.end();
	int        count    = 0;
	for (auto it = opponents.begin(); it != opponents.end(); ++it) {
		const auto opp = it->lock();
		if (opp && !pressure.count(opp.get()) && rand() % ++count == 0) {
			choice = it;
		}
	}
	return choice == opponents.end() ? find_nearest_opponent() : choice;
}

list<Game_object_weak>::iterator Combat_schedule::find_protected_attacker(bool announce) {
	if (!npc->is_in_party() && npc != gwin->get_main_actor()) {
		return opponents.end();
	}
	int  priority  = 0;
	int  best_dist = 0;
	auto best_opp  = opponents.end();
	for (auto it = opponents.begin(); it != opponents.end(); ++it) {
		const auto opp     = std::static_pointer_cast<Actor>(it->lock());
		const int  urgency = protection_priority(npc, opp.get());
		if (!urgency) {
			continue;
		}
		const int dist = npc->distance(opp.get()) + opp->distance(opp->get_target());
		if (urgency > priority || (urgency == priority && dist < best_dist)) {
			priority  = urgency;
			best_dist = dist;
			best_opp  = it;
		}
	}
	if (announce && priority && failures < 5 && yelled && rand() % 2) {
		if (npc->is_goblin()) {
			npc->say(goblin_will_help);
		} else if (can_yell) {
			npc->say(first_will_help, last_will_help);
		}
	}
	return best_opp;
}

/*
 *  Find a foe.
 *
 *  Output: Opponent that was found.
 */

Game_object* Combat_schedule::find_foe(int mode    // Mode to use.
) {
	if (combat_trace) {
		cout << "'" << npc->get_name() << "' is looking for a foe" << endl;
	}
	const int new_align = npc->get_effective_alignment();
	if (new_align != alignment) {
		// Alignment changed.
		opponents.clear();
		alignment = new_align;
	}
	Actor*     avatar         = gwin->get_main_actor();
	const bool charmed_avatar = Combat::charmed_more_difficult && avatar->get_effective_alignment() != Actor::good;
	// Remove any that died.
	opponents.erase(
			std::remove_if(
					opponents.begin(), opponents.end(),
					[this, avatar, charmed_avatar](const Game_object_weak& curr) {
						const Actor_shared actor = std::static_pointer_cast<Actor>(curr.lock());
						return !actor || actor->is_dead() || skip_defeated(npc, actor.get()) || !suitable_spell_target(actor.get())
							   || (actor->get_flag(Obj_flags::invisible) && !npc->can_see_invisible())
							   || (npc == avatar && !charmed_avatar && actor->get_flag(Obj_flags::asleep));
					}),
			opponents.end());
	if (opponents.empty()) {      // No more from last scan?
		find_opponents();         // Find all nearby.
		if (practice_target) {    // For dueling.
			return practice_target;
		}
	}
	if (opponents.empty()) {
		// Nothing to do but give up
		return nullptr;
	}
	auto new_opp_link = opponents.end();
	switch (static_cast<Actor::Attack_mode>(mode)) {
	case Actor::weakest:
		new_opp_link = find_weakest_opponent();
		break;
	case Actor::strongest:
		new_opp_link = find_strongest_opponent();
		break;
	case Actor::nearest:
		new_opp_link = find_nearest_opponent();
		break;
	case Actor::protect:
		new_opp_link = find_protected_attacker();
		if (new_opp_link == opponents.end()) {
			new_opp_link = find_nearest_opponent();
		}
		break;
	case Actor::random:
		new_opp_link = find_random_opponent();
		break;
	case Actor::berserk:
		// Berserk seems to alternate between finding random enemies and
		// finding nearest opponent in the originals. Guessing this is done
		// randomly.
		if (rand() % 2 == 0) {
			new_opp_link = find_random_opponent();
		} else {
			new_opp_link = find_nearest_opponent();
		}
		break;
	case Actor::defend: {
		// TODO: Need to see how it works in the original, but a preliminary
		// analysis suggests there are no effects on actual chance of hitting
		// enemies, or of being hit by them.
		// For now, I am picking nearest enemy when NPC is strong, and weakest
		// enemy otherwise. This gives the illusion of working by boosting
		// survivability.
		const int max_hp  = npc->get_effective_prop(Actor::strength);
		const int curr_hp = npc->get_effective_prop(Actor::health);
		if (max_hp <= 2 * curr_hp) {
			// More than half health
			new_opp_link = find_nearest_opponent();
		} else {
			// Less than half health
			new_opp_link = find_weakest_opponent();
		}
		break;
	}
	case Actor::flank: {
		new_opp_link = find_nearest_opponent(true);
		break;
	}
	default:    // Default to first in list.
		new_opp_link = opponents.begin();
		break;
	}
	Actor_shared new_opponent;
	if (new_opp_link != opponents.end()) {
		new_opponent = std::static_pointer_cast<Actor>(new_opp_link->lock());
		opponents.erase(new_opp_link);
	}
	return new_opponent ? new_opponent.get() : nullptr;
}

/*
 *  Find a foe.
 *
 *  Output: Opponent that was found.
 */

inline Game_object* Combat_schedule::find_foe() {
	if (npc->get_attack_mode() == Actor::manual) {
		return nullptr;    // Find it yourself.
	}
	// Reacquire from the live encounter when a target is lost. Duel
	// schedules keep their own list of practice partners.
	if (npc->get_schedule_type() != Schedule::duel) {
		opponents.clear();
	}
	return find_foe(static_cast<int>(npc->get_attack_mode()));
}

static bool poison_tile(Actor* npc, const Tile_coord& pos) {
	if (pos.tz) {
		return false;
	}
	bool  water, poison;
	auto* window = Game_window::get_instance();
	auto* chunk  = window->get_map()->get_chunk(pos.tx / c_tiles_per_chunk, pos.ty / c_tiles_per_chunk);
	Actor::get_tile_info(npc, window, chunk, pos.tx % c_tiles_per_chunk, pos.ty % c_tiles_per_chunk, water, poison);
	return poison;
}

/*
 *  Back off if we're closer than our weapon's range.
 */

void Combat_schedule::back_off(Actor* npc, Game_object* attacker) {
	const auto order = npc->get_combat_order().kind;
	if (!npc->can_act() || npc->get_attack_mode() == Actor::manual || order == Combat_order::hold || order == Combat_order::defend
		|| order == Combat_order::move || order == Combat_order::retreat) {
		return;
	}
	int                points;
	int                weapon_shape;
	Game_object*       weapon;
	const Weapon_info* winf          = npc->get_weapon(points, weapon_shape, weapon);
	const Combat_range range(npc, weapon_shape, winf);
	const int          attacker_dist = npc->distance(attacker);
	// A light hit should never push a melee fighter out of contact.
	if (!range.projectile || attacker_dist >= std::min(3, range.limit)) {
		return;
	}
	Game_object*       opponent      = npc->get_target();
	if (order == Combat_order::attack && opponent && Tactical::enabled()) {
		const int dist = npc->distance(opponent);
		if (range.in_range(npc, opponent, dist) && range.clear(npc, opponent, dist)) {
			return;
		}
	}
	const auto* combat = dynamic_cast<Combat_schedule*>(npc->get_schedule());
	if (combat && combat->state == fire) {
		return;    // Finish aiming.
	}
	const Tile_coord npc_tile      = npc->get_tile();
	const Tile_coord centre        = npc->get_center_tile();
	const Tile_coord attacker_tile = attacker->get_center_tile();
	int              dx            = Tile_coord::delta(attacker_tile.tx, centre.tx);
	int              dy            = Tile_coord::delta(attacker_tile.ty, centre.ty);
	dx                             = dx < 0 ? -1 : dx > 0 ? 1 : 0;
	dy                             = dy < 0 ? -1 : dy > 0 ? 1 : 0;
	Tile_coord spots[3];
	if (dx) {
		if (dy) {
			spots[0] = npc_tile + Tile_coord(dx, 0, 0);
			spots[1] = npc_tile + Tile_coord(dx, dy, 0);
			spots[2] = npc_tile + Tile_coord(0, dy, 0);
		} else {
			spots[0] = npc_tile + Tile_coord(dx, 0, 0);
			spots[1] = npc_tile + Tile_coord(dx, -1, 0);
			spots[2] = npc_tile + Tile_coord(dx, 1, 0);
		}
	} else {    // dx == 0;
		spots[0] = npc_tile + Tile_coord(0, dy, 0);
		spots[1] = npc_tile + Tile_coord(-1, dy, 0);
		spots[2] = npc_tile + Tile_coord(1, dy, 0);
	}
	const actor_space::Nearby nearby(npc, npc_tile, 10);
	Actor_vector              threats;
	npc->find_nearby_actors(threats, c_any_shapenum, 5, 32 | 128);
	int best = -1, best_cost = 0;
	for (int k = 0; k < 3; ++k) {
		auto& spot = spots[k];
		if (npc->is_blocked(spot) || actor_space::blocked(npc, spot) || nearby.reserved(spot)
			|| npc->distance_from(spot, attacker) <= attacker_dist
			|| (opponent && npc->distance_from(spot, opponent) > range.limit)
			|| (opponent && !range.through_walls
				&& !(range.physical && opponent->as_actor() ? Fast_pathfinder_client::clear_missile_path(npc, opponent, spot)
															: Fast_pathfinder_client::is_straight_path(npc, opponent, spot)))) {
			continue;
		}
		// Avoid poison and the reach of another nearby attacker.
		if (poison_tile(npc, spot) || std::any_of(threats.begin(), threats.end(), [&](Actor* other) {
				return other != npc && other != attacker && other->can_act() && !other->is_dead()
					   && (other->get_target() == npc || is_enemy(npc->get_effective_alignment(), other->get_effective_alignment()))
					   && npc->distance_from(spot, other) <= attacker_dist;
			})) {
			continue;
		}
		const int cost = nearby.cost(npc_tile, spot, true, true);
		if (cost >= 0 && (best < 0 || cost < best_cost)) {
			best      = k;
			best_cost = cost;
		}
	}
	if (best < 0) {
		return;
	}
	actor_space::displace(npc, spots[best], 170);
	const int dir = npc->get_facing_direction(attacker);
	npc->change_frame(npc->get_dir_framenum(dir, Actor::standing));
	if (combat_trace) {
		cout << npc->get_name() << " is backing off" << endl;
	}
}

// When a shot is obstructed, check at most two steps to either side
// before the general search can send an archer forward into the scrum.
class Firing_lane final : public Monster_pathfinder_client {
	Tile_coord origin;
	Tile_coord side;

public:
	Firing_lane(Actor* archer, Game_object* foe, int limit)
			: Monster_pathfinder_client(archer, limit, foe, true, 0, true), origin(archer->get_tile()),
			  side(origin.get_neighbor((archer->get_direction(foe) + 2) % 8)) {
		prefer_position(std::min(3, limit), false);
	}

	int get_step_cost(const Tile_coord& from, Tile_coord& to) const override {
		const int dx = Tile_coord::delta(origin.tx, to.tx), dy = Tile_coord::delta(origin.ty, to.ty);
		if (std::max(std::abs(dx), std::abs(dy)) > 2
			|| dx * Tile_coord::delta(origin.ty, side.ty) != dy * Tile_coord::delta(origin.tx, side.tx)) {
			return -1;
		}
		return Monster_pathfinder_client::get_step_cost(from, to);
	}

	int estimate_cost(const Tile_coord&, const Tile_coord&) const override {
		return 0;    // Choose the cheapest open lane, not the one nearest the victim.
	}
};

static bool seek_flank(Actor* npc, Game_object* foe) {
	if (npc->get_attack_mode() == Actor::flank) {
		return true;
	}
	if (npc->is_in_party() || npc->get_schedule_type() == Schedule::duel || npc->distance(foe) <= 1) {
		return false;
	}
	if (bg_creature(npc, 537)) {
		return true;    // Wolves circle in from the side.
	}
	if (!npc->is_sentient() || bg_creature(npc, 528) || bg_creature(npc, 501)) {
		return false;
	}
	if (npc->distance(foe) <= 5 && sees_opening(npc, foe->as_actor())) {
		return true;    // The target has already committed to another attack.
	}
	Actor_vector nearby;
	foe->find_nearby_actors(nearby, c_any_shapenum, 3, 32 | 128);
	for (auto* ally : nearby) {
		if (ally != npc && ally->get_target() == foe && ally->can_act() && !Combat_schedule::retreating(ally)
			&& ally->get_effective_alignment() == npc->get_effective_alignment() && ally->distance(foe) <= 1) {
			return true;
		}
	}
	return false;
}

// Prefer a firing lane with breathing room, or a flank that is worth
// the detour. The ordinary attack path remains the fallback in tight spaces.
static bool preferred_position(
		Actor* npc, Game_object* foe, const Combat_range& range, bool clear_shot, int max_steps, Astar& path) {
	auto*      victim = foe->as_actor();
	const auto order  = npc->get_combat_order().kind;
	if (!victim || !(npc->get_type_flags() & MOVE_ALL) || npc->get_attack_mode() == Actor::manual
		|| npc->get_schedule_type() == Schedule::duel || order == Combat_order::hold || order == Combat_order::defend
		|| (range.projectile && order == Combat_order::attack && Tactical::enabled())) {
		return false;
	}
	// A voluntary retreat every time a melee foe winds up can prevent
	// any exchange of blows. Take the clear shot once pinned in contact.
	if (Tactical::enabled() && range.projectile && npc->distance(victim) == 1) {
		const auto* combat = dynamic_cast<Combat_schedule*>(victim->get_schedule());
		if (combat && combat->swinging_at(npc) && range.clear(npc, victim, 1)) {
			return false;
		}
	}
	const bool flank   = !range.projectile && !victim->get_info().has_strange_movement() && seek_flank(npc, foe);
	const int  minimum = range.projectile ? std::min(3, range.limit) : 0;
	if (!flank && minimum < 2) {
		return false;
	}
	Monster_pathfinder_client cost(npc, flank ? 1 : range.limit, foe, clear_shot, flank ? range.reach : 0, range.physical);
	cost.prefer_position(minimum, flank);
	const auto pos  = npc->get_tile();
	const auto goal = foe->get_tile();
	if (cost.at_goal(pos, goal) || !path.NewPath(pos, goal, &cost) || path.get_num_steps() > max_steps) {
		return false;
	}
	path.use_path_endpoint();
	return path.get_num_steps() > 0;
}

// A short pursuit can pass a moving foe before the normal halfway
// check. Stop before taking another step once a real attack is possible.
// Deliberate flanks and firing positions still use their chosen endpoint.
class Pursuit_action final : public Approach_actor_action {
	Combat_range range;

public:
	Pursuit_action(PathFinder* path, Game_object* target, const Combat_range& profile)
			: Approach_actor_action(path, target), range(profile) {}

	int handle_event(Actor* actor) override {
		auto* foe = actor->get_target();
		if (!foe || !foe->as_actor() || foe->as_actor()->is_dead()) {
			return 0;
		}
		if (avoid_chase(actor, foe->as_actor(), range)) {
			actor->set_target(nullptr);
			return 0;
		}
		const int dist = actor->distance(foe);
		if (range.in_range(actor, foe, dist) && range.clear(actor, foe, dist)) {
			return 0;
		}
		return Approach_actor_action::handle_event(actor);
	}
};

/*
 *  Handle the 'approach' state.
 */

void Combat_schedule::approach_foe() {
	int                points;
	const Weapon_info* winf     = npc->get_weapon(points, weapon_shape, weapon);
	const Combat_range range(npc, weapon_shape, winf, spellbook != nullptr);
	Game_object*       opponent = npc->get_target();

	if (opponent && avoid_chase(npc, opponent->as_actor(), range)) {
		npc->set_target(nullptr);
		opponent = nullptr;
	}
	// Find opponent.
	if (!opponent && !(opponent = find_foe())) {
		// Try the fighter's own tactic first. A full gauge between two
		// valid targets is not a request for player input.
		if (Tactical::enabled() && npc->is_in_party() && npc->get_attack_mode() == Actor::manual) {
			Tactical::ready_for_orders(npc);
			npc->start(200, 400);
			return;    // Manual members wait instead of giving up and following.
		}
		failures++;
		if (failures >= 3 && gauge_full()) {
			Tactical::ready_for_orders(npc);
		}
		npc->start(200, 400);    // Try again in 2/5 sec.
		return;                  // No one left to fight.
	}
	if (npc->get_target() != opponent) {
		blocked_tries = 0;
		repositioned  = false;
		npc->set_target(opponent);
	}
	const bool               ordered = Tactical::enabled() && npc->is_in_party() && npc->get_combat_order().active();
	const Actor::Attack_mode mode = npc->get_attack_mode();
	Game_window*             gwin = Game_window::get_instance();
	if (!ordered && should_retreat()) {
		run_away();
		return;
	}
	// Reconsider only before walking. A skeleton can roll a distant
	// berserk target even while another opponent is within arm's reach.
	const int  distance = npc->distance(opponent);
	const bool skeleton = (mode == Actor::nearest || mode == Actor::berserk) && npc->is_tactical_skeleton();
	if (!ordered && !range.projectile && !spellbook && opponent->as_actor() && npc->get_schedule_type() != Schedule::duel
		&& ((mode == Actor::nearest && distance >= 3) || (skeleton && distance > 1))
		&& !range.in_range(npc, opponent, distance)) {
		if (auto* close = find_foe_in_reach(true)) {
			npc->set_target(close);
			blocked_tries = 0;
			repositioned  = false;
			if (gauge_full()) {
				start_strike();
			} else {
				npc->start_std();
			}
			return;
		}
	}
	if (rand() % 4 == 0 && Can_teleport(npc) &&    // Try 1/4 to teleport.
		teleport()) {
		start_battle();
		npc->start_std();
		return;
	}
	auto             path = std::make_unique<Astar>();
	const Tile_coord pos  = npc->get_tile();
	int              dist;
	bool             check_path;
	bool             crowded         = false;
	bool             pursue          = false;
	auto             approach_target = [&](Game_object* candidate) {
		const bool contact = !spellbook && candidate->as_actor() && !range.projectile;
		dist               = range.approach_distance(npc->distance(candidate), contact);
		check_path = range.needs_clear_path(dist);
		if (range.projectile && range.physical && candidate->as_actor() && !repositioned
			&& npc->get_schedule_type() != Schedule::duel && npc->distance(candidate) <= range.limit
			&& !range.clear(npc, candidate, npc->distance(candidate))) {
			Firing_lane lane(npc, candidate, range.limit);
			if (path->NewPath(pos, candidate->get_tile(), &lane) && path->get_num_steps() > 0) {
				path->use_path_endpoint();
				repositioned = true;
				pursue       = false;
				dist         = -1;
				return true;
			}
		}
		Monster_pathfinder_client cost(npc, dist, candidate, check_path, contact ? range.reach : 0, range.physical);
		// Reuse the pathfinder's footprint snapshot. While the front is
		// packed, poll for vacancies without doing a full path search.
		const bool melee = contact && dist <= range.reach;
		if (melee && Tactical::enabled() && npc->get_schedule_type() != Schedule::duel
			&& npc->distance(candidate) <= 3 && pos.tz == candidate->get_tile().tz && cost.front_full()) {
			if (candidate == opponent) {
				crowded = true;
			}
			return false;
		}
		if (!path->NewPath(pos, candidate->get_tile(), &cost)) {
			return false;
		}
		path->use_path_endpoint();
		pursue = candidate->as_actor() != nullptr;
		// Fill a newly opened position directly instead of circling again.
		if (!spellbook && (range.projectile || (melee && !blocked_tries))) {
			auto better = std::make_unique<Astar>();
			if (preferred_position(npc, candidate, range, check_path, path->get_num_steps() + 3, *better)) {
				path         = std::move(better);
				pursue       = false;
				repositioned = true;
			}
		}
		// Follow the selected side or firing lane to its actual endpoint.
		if (melee || range.projectile) {
			dist = -1;
		}
		return true;
	};
	bool reached = approach_target(opponent);
	if (!reached) {
		++failures;
		++blocked_tries;
		// A temporary obstruction is common. Try alternatives only after
		// another look at this target, and commit only to a usable path.
		if (blocked_tries >= 2 && (!crowded || blocked_tries % 5 == 0) && !ordered && mode != Actor::manual
			&& npc->get_schedule_type() != Schedule::duel
			&& !(mode == Actor::protect && protection_priority(npc, opponent->as_actor()))) {
			find_opponents();
			opponents.remove_if([opponent](const auto& weak) {
				return weak.lock().get() == opponent;
			});
			for (int tries = 0; tries < 2 && !opponents.empty(); ++tries) {
				auto choice = find_nearest_opponent(mode == Actor::flank);
				if (choice == opponents.end()) {
					break;
				}
				const auto candidate = choice->lock();
				opponents.erase(choice);
				if (candidate && approach_target(candidate.get())) {
					opponent = candidate.get();
					npc->set_target(opponent);
					reached = true;
					break;
				}
			}
		}
	}
	if (reached) {
		blocked_tries = 0;
	} else {
		// A second-line destination never grants permission to attack.
		const bool waiting = opponent->as_actor() && !spellbook && !range.projectile;
		bool       moving  = false;
		if (waiting && npc->distance(opponent) > 3) {
			Monster_pathfinder_client outside(npc, 3, opponent);
			outside.prefer_position(2, false);
			moving = path->NewPath(pos, opponent->get_tile(), &outside);
			if (moving) {
				path->use_path_endpoint();
				dist       = -1;
				check_path = false;
			}
		}
		if (!moving) {
			// Leave room for normal congestion and short detours. Keep the
			// player's target pinned even when the approach has stalled.
			if (ordered && !crowded && blocked_tries == 5 && npc->get_combat_order().kind == Combat_order::attack) {
				Tactical::auto_pause(Tactical::member_ready, npc, "cannot reach the target");
			}
			if (ordered || (waiting && npc->distance(opponent) <= 4)) {
				failures = 0;
				if (!npc->get_info().has_strange_movement()) {
					npc->change_frame(npc->get_dir_framenum(npc->get_facing_direction(opponent), Actor::ready_frame));
				}
			}
			npc->start(200, crowded ? 120 : 400);
			return;
		}
	}
	failures = 0;      // Clear count.  We succeeded.
	start_battle();    // Music if first time.
	if (combat_trace) {
		cout << npc->get_name() << " is pursuing " << opponent->get_name() << endl;
	}
	// First time (or 256th), visible?
	if (!yelled && gwin->add_dirty(npc)) {
		yelled++;
		if (can_yell && rand() % 2) {    // Half the time.
			if (npc->is_goblin()) {      // Goblin?
				npc->say(goblin_to_battle);
			} else if (can_yell) {
				npc->say(first_to_battle, last_to_battle);
			}
		}
	}
	const int extra_delay = 0;
	// Walk there, & check half-way.
	if (pursue) {
		npc->set_action(new Pursuit_action(path.release(), opponent, range));
	} else {
		npc->set_action(new Approach_actor_action(path.release(), opponent, dist, check_path));
	}
	// Start walking.  Delay a bit if
	//   opponent is off-screen.
	npc->start(
			gwin->get_std_delay(), extra_delay + (Off_screen(gwin, opponent) ? 5 * gwin->get_std_delay() : gwin->get_std_delay()));
}

/*
 *  Check for a useful weapon at a given ready-spot.
 */

static Game_object* Get_usable_weapon(
		Actor* npc,
		int    index    // Ready-spot to check.
) {
	Game_object* bobj = npc->get_readied(index);
	if (!bobj) {
		return nullptr;
	}
	const Shape_info&  info = bobj->get_info();
	const Weapon_info* winf = info.get_weapon_info();
	if (!winf) {
		return nullptr;    // Not a weapon.
	}
	Game_object* aobj;    // Check ranged first.
	int need_ammo = npc->get_weapon_ammo(bobj->get_shapenum(), winf->get_ammo_consumed(), winf->get_projectile(), true, &aobj);
	if (need_ammo) {
		if (!aobj) {    // Try melee.
			need_ammo = npc->get_weapon_ammo(bobj->get_shapenum(), winf->get_ammo_consumed(), winf->get_projectile(), false, &aobj);
		}
		if (need_ammo && !aobj) {
			return nullptr;
		}
	}
	if (info.get_ready_type() == both_hands && npc->get_readied(rhand) != nullptr) {
		return nullptr;    // Needs two free hands.
	}
	return bobj;
}

/*
 *  Swap weapon with the one in the belt.
 *
 *  Output: 1 if successful.
 */

static int Swap_weapons(Actor* npc) {
	int          index = belt;
	Game_object* bobj  = Get_usable_weapon(npc, index);
	if (!bobj) {
		index = back_2h;
		bobj  = Get_usable_weapon(npc, index);
		if (!bobj) {
			// Do thorough search for NPC's.
			if (!npc->is_in_party()) {
				return npc->ready_best_weapon();
			} else {
				return 0;
			}
		}
	}
	Game_object*       oldweap = npc->get_readied(lhand);
	Game_object_shared oldweaponshared;
	if (oldweap) {
		oldweaponshared = oldweap->shared_from_this();
		npc->remove(oldweap);
	}
	const Game_object_shared bobjshared = bobj->shared_from_this();
	npc->remove(bobj);
	npc->add(bobj, true);    // Should go into weapon hand.
	if (oldweap) {           // Put old where new one was.
		npc->add_readied(oldweap, index, true, true);
	}
	return 1;
}

// Only change the wind-up. Recovery and gauge costs keep their normal timing.
static int melee_delay(Actor* npc, int delay) {
	if (npc->is_in_party() || npc->get_schedule_type() == Schedule::duel || npc->get_info().has_strange_movement()) {
		return delay;
	}
	const auto& info  = npc->get_info();
	const int   frame = npc->get_framenum();
	const int   area  = info.get_3d_xtiles(frame) * info.get_3d_ytiles(frame);
	if (bg_creature(npc, 537)) {
		return std::max(1, delay - delay / 6);
	}
	if (bg_creature(npc, 501) || area >= 6) {
		return delay + delay / 5;
	}
	if (area >= 4) {
		return delay + delay / 10;
	}
	if (area == 1 && !npc->is_sentient() && info.get_3d_height() <= 2) {
		return std::max(1, delay - delay / 6);
	}
	return delay;
}

// Percentages of the animation tick. Only a blow that already qualifies
// as heavy can inflict extra gauge loss. Damage and reach stay data-driven.
struct Weapon_timing {
	int          windup = 100;
	int          recovery = 100;
	unsigned int stagger = 0;
};

static Weapon_timing weapon_timing(Actor* actor, int shape, bool ranged) {
	if (!actor || !Tactical::enabled() || actor->get_schedule_type() == Schedule::duel
		|| !(GAME_BG || GAME_SI) || !Game::get_modtitle().empty()) {
		return {};
	}
	if (ranged) {
		if (shape == 597 || shape == 606 || (GAME_SI && shape == 711)) {
			return {125, 100};    // Bows
		}
		return {};
	}
	switch (shape) {
	case 594:
	case 564:
	case 636:
		return {75, 70};    // Daggers
	case 592:
		return {85, 110};    // Spear thrust
	case 552:
	case 593:
	case 601:
		return {110, 120, 3};    // Axes
	case 557:
	case 600:
	case 623:
		return {120, 130, 6};    // Hammers
	default:
		if (GAME_BG && shape == 561) {
			return {75, 70};
		}
		if (GAME_SI && (shape == 508 || shape == 942)) {
			return {120, 130, 6};
		}
		return {};    // Sword cadence
	}
}

Game_object* Combat_schedule::prepared_shot() const {
	if (!Tactical::enabled() || state != fire || spellbook || weapon_shape < 0 || !npc->can_act()) {
		return nullptr;
	}
	const auto target = shot_target.lock();
	if (!target || target.get() != npc->get_target() || target->get_map() != npc->get_map()
		|| (target->as_actor() && target->as_actor()->is_dead())) {
		return nullptr;
	}
	const Combat_range range(npc, weapon_shape, ShapeID::get_info(weapon_shape).get_weapon_info());
	const int          distance = npc->distance(target.get());
	return range.physical && range.ranged(distance) && distance <= range.limit ? target.get() : nullptr;
}

bool Combat_schedule::swinging_at(Actor* victim) const {
	return state == strike && npc->can_act() && npc->get_target() == victim && shot_target.lock().get() == victim;
}

bool Combat_schedule::stagger(unsigned int points) {
	// Give the victim one normal wind-up to recover. Hits still do full
	// damage, and a suppressed push cannot become a defensive step.
	const unsigned int now = gwin->get_tqueue()->active_ticks();
	if (staggered && now - last_stagger < 800) {
		return false;
	}
	staggered    = true;
	last_stagger = now;
	dex_points   = dex_points > points ? dex_points - points : 0;
	return true;
}

void Combat_schedule::spell_interrupted(Actor* caster, const char* cause, bool paid) {
	if (paid) {
		if (auto* schedule = dynamic_cast<Combat_schedule*>(caster->get_schedule())) {
			schedule->spell_cast = false;    // Do not announce a successful cast at the next pause.
		}
	}
	if (caster->is_in_party()) {
		const auto message = caster->get_name() + (paid ? "'s spell interrupted (cost spent)" : "'s spell cancelled (no cost)") + " - " + cause;
		std::clog << "[combat] " << message << std::endl;
		Tactical::message(message);
	}
}

void Combat_schedule::cancel_attack() {
	Usecode_script::cancel_cast(npc);
	if (state == fire && spellbook) {
		spell_interrupted(npc, "caster disabled");
	}
	if (state != strike && state != fire) {
		return;
	}
	state = approach;
	shot_target.reset();
	aim_checks = passing_checks = 0;
	target_alignment = prepared_spell = -1;
	npc->set_action(nullptr);
}

void Combat_schedule::interrupt_swing(bool refund) {
	if (refund && state == strike && Tactical::enabled() && npc->get_schedule_type() != Schedule::duel) {
		const auto cost = attack_cost();
		dex_points      = std::min(cost, dex_points + cost / 2);
	}
	state = approach;
}

static int attack_sound(Actor* npc, int weapon_shape, const Weapon_info* winf) {
	int sfx = -1;
	if (winf && winf->get_sfx() >= 0) {
		const int  slot = winf->get_sfx();
		const auto key  = std::to_string(weapon_shape) + "/" + std::to_string(slot);
		// A skeletal dragon casts the same lightning spell as other actors.
		// Scope its breath to the caster as well as the weapon and sound slot.
		sfx = Audio::combat_sfx("breath/" + std::to_string(npc->get_shapenum()) + "/" + key);
		if (sfx < 0) {
			sfx = Audio::combat_sfx("weapon/" + key, slot);
		}
	}
	if (sfx < 0) {
		const Monster_info* minf = ShapeID::get_info(npc->get_shapenum()).get_monster_info();
		if (minf) {
			const auto monster = "monster/" + std::to_string(npc->get_shapenum()) + "/";
			const int  slot    = minf->get_hitsfx();
			sfx                = slot < 0 ? slot : Audio::combat_sfx(monster + std::to_string(slot), slot);
			// Some creatures have neither a swing nor a monster sample.
			// Only their natural attack may use the optional action pack entry.
			if (sfx < 0 && (!winf || weapon_shape == npc->get_shapenum())) {
				sfx = Audio::combat_sfx(monster + "silent");
			}
		}
	}
	const int shape = npc->get_shapenum();
	const bool snake = shape == 530 || (GAME_SI && (shape == 832 || shape == 882));
	if (snake && (!winf || weapon_shape == shape) && !(GAME_SI && Audio::is_action_sfx(sfx))
		&& Relit_sounds::snake_strike(npc)) {
		return -1;
	}
	return sfx;
}

// A target can walk away between the wind-up and the contact frame.
// Stop the sequence immediately on the next animation tick and replan.
class Melee_actor_action final : public Frames_actor_action {
	Game_object_weak target;
	int              direction;
	int              facing;
	bool             adjusted = false;
	int              weapon;
	size_t           swing_frame;
	bool             voiced = false;
	bool             recovering = false;

	// One compass step can cross the boundary between two sprites.
	// Keep the same attack and never redirect the committed frame.
	bool facing_target(Actor* actor, Game_object* foe) {
		if (!(actor->get_type_flags() & MOVE_ALL)) {
			return true;
		}
		const int toward = actor->get_facing_direction(foe);
		const int next   = actor->get_dir_framenum(toward, 0);
		// A large body may have been unable to turn into a crowded
		// space. At impact require the actual facing of the last frame.
		if (get_index() > swing_frame && !actor->get_info().has_strange_movement()
			&& actor->get_dir_framenum(0) != facing) {
			return false;
		}
		if (next == facing) {
			return !adjusted || !actor_space::angle_bonus(direction, toward);
		}
		if (adjusted || get_index() > swing_frame || actor_space::angle_bonus(direction, toward)
			|| !Tactical::enabled() || actor->get_schedule_type() == Schedule::duel) {
			return false;
		}
		signed char frames[12];
		const int   count = actor->get_attack_frames(weapon, false, toward, frames);
		if (!replace_remaining(frames, count)) {
			return false;
		}
		adjusted = true;
		facing   = next;
		return true;
	}

public:
	Melee_actor_action(const signed char* frames, int count, int delay, Game_object* foe, int weapon_shape, int dir)
			: Frames_actor_action(frames, count, delay), target(weak_from_obj(foe)), direction(dir), facing(frames[0] & 48),
			  weapon(weapon_shape), swing_frame(count - 1) {}

	int handle_event(Actor* actor) override {
		if (recovering) {
			return 0;
		}
		const auto foe = target.lock();
		if (!foe || actor->get_target() != foe.get() || foe->as_actor()->is_dead() || skip_defeated(actor, foe->as_actor())
			|| !actor_space::melee_contact(actor, actor->get_tile(), foe->as_actor())
			|| !Fast_pathfinder_client::is_straight_path(actor, foe.get()) || !facing_target(actor, foe.get())) {
			if (auto* sched = dynamic_cast<Combat_schedule*>(actor->get_schedule())) {
				// A natural attack against a retreating target can lose
				// contact even on the last tick. Retain half the gauge for
				// a fresh attempt, never extend the reach of this swing.
				const bool retry = foe && weapon <= 0 && actor->is_monster() && !actor->is_in_party()
								   && actor->distance(foe.get()) > 1;
				sched->interrupt_swing((get_index() <= swing_frame || retry) && foe && actor->get_target() == foe.get());
			}
			if (!actor->get_info().has_strange_movement()) {
				actor->change_frame(actor->get_dir_framenum(Actor::ready_frame));
				// Let the return to guard show before a new turn or swing.
				recovering = true;
				return 80;
			}
			return 0;
		}
		// Give a creature's call two frames to build before contact. Only
		// start it once the wind-up has passed the same checks as a swing.
		if (get_index() == (swing_frame ? swing_frame - 1 : 0) && actor->is_monster()) {
			const auto cue = "melee-call/" + std::to_string(actor->get_shapenum()) + "/" + std::to_string(weapon);
			const int  sfx = Audio::combat_sfx(cue);
			if (sfx >= 0) {
				Object_sfx::Play(actor, sfx, 0);
				voiced = true;
			}
		}
		// Ordinary swings start one frame before contact.
		if (!voiced && get_index() == swing_frame) {
			const auto* info = weapon >= 0 ? ShapeID::get_info(weapon).get_weapon_info() : nullptr;
			const int   sfx  = attack_sound(actor, weapon, info);
			if (sfx >= 0) {
				Object_sfx::Play(actor, sfx, 0);
			}
		}
		return Frames_actor_action::handle_event(actor);
	}
};

/*
 *  Begin a strike at the opponent.
 */

void Combat_schedule::start_strike() {
	Game_object*       opponent = npc->get_target();
	const Weapon_info* winf = weapon_shape >= 0 ? ShapeID::get_info(weapon_shape).get_weapon_info() : nullptr;
	const Combat_range range(npc, weapon_shape, winf, spellbook != nullptr);
	const int          dist   = npc->distance(opponent);
	const bool         ranged = range.ranged(dist);
	if (!suitable_spell_target(opponent->as_actor()) || avoid_chase(npc, opponent->as_actor(), range)) {
		npc->set_target(nullptr);
		state = approach;
		npc->start_std();
		return;
	}
	if (!range.in_range(npc, opponent, dist)) {
		state          = approach;
		passing_checks = 0;
		approach_foe();    // Get a path.
		return;
	} else if (spellbook || ranged) {
		bool weapon_dead = false;
		if (spellbook) {
			prepared_spell = spellbook->attack_spell();
			weapon_dead    = prepared_spell < 0 || !spellbook->can_do_spell(npc);
		} else if (winf) {
			// See if we can fire spell/projectile.
			Game_object* ammo = nullptr;
			const int    need_ammo
					= npc->get_weapon_ammo(weapon_shape, winf->get_ammo_consumed(), winf->get_projectile(), ranged, &ammo);
			if (need_ammo && !ammo && !npc->ready_ammo()) {
				weapon_dead = true;
			}
		}
		if (weapon_dead) {
			if (npc->get_schedule_type() != Schedule::duel) {
				// Give automatic equipment changes a chance before interrupting.
				if (spellbook || Swap_weapons(npc)) {
					Combat_schedule::set_weapon();
				} else {
					set_hand_to_hand();
					if (npc->is_in_party()) {
						Tactical::auto_pause(Tactical::out_of_ammo, npc);
					}
				}
			}
			if (!npc->get_info().has_strange_movement()) {
				npc->change_frame(npc->get_dir_framenum(Actor::standing));
			}
			state = approach;
			npc->set_target(nullptr);
			npc->start(200, 500);
			return;
		}
		state = fire;    // Clear to go.
	} else {
		state = strike;
	}
	if (shot_target.lock().get() != opponent) {
		passing_checks = 0;
	}
	shot_target      = weak_from_obj(opponent);
	target_alignment = opponent->as_actor() ? opponent->as_actor()->get_effective_alignment() : -1;
	if (!range.clear(npc, opponent, dist)) {
		state = approach;
		approach_foe();
		return;
	}
	blocked_tries = 0;
	failures      = 0;
	if (!spellbook && !repositioned
		&& ((range.projectile && dist < 3) || (state == strike && npc->get_attack_mode() == Actor::flank))) {
		auto path = std::make_unique<Astar>();
		if (preferred_position(npc, opponent, range, range.needs_clear_path(dist), 3, *path)) {
			repositioned = true;
			state        = approach;
			npc->set_action(new Approach_actor_action(path.release(), opponent, -1, false));
			npc->start_std();
			return;
		}
	}
	const bool melee = state == strike && opponent->as_actor();
	// A passing foe may only be adjacent for one walking tick. Keep the
	// gauge ready for at most two checks in case its path is blocked.
	if (melee && Tactical::enabled() && npc->get_schedule_type() != Schedule::duel) {
		auto*      victim = opponent->as_actor();
		const auto dest   = victim->get_dest();
		if (passing_checks < 2 && victim->is_moving() && dest.tx >= 0 && dest.ty >= 0 && victim->distance_from(dest, npc) > 1) {
			++passing_checks;
			state = approach;
			npc->start(80, 80);
			return;
		}
	}
	if (melee && !actor_space::drawn_close(npc, opponent->as_actor())) {
		state = approach;
		npc->start(40, 40);
		return;
	}
	if (!started_battle) {
		start_battle();    // Play music if first time.
	}
	// Some battle cries. Guessing at where to do it, and how often.
	if (yelled && !(rand() % 20)) {
		if (npc->is_goblin()) {
			npc->say(first_goblin_taunt, last_goblin_taunt);
		} else if (can_yell) {
			npc->say(first_taunt, last_taunt);
		}
	}
	if (combat_trace) {
		cout << npc->get_name() << " attacks " << opponent->get_name() << endl;
	}
	// Committing to attack breaks an ordinary hostile's concealment.
	// Start its cooldown here so the party has time to answer.
	if (npc->get_flag(Obj_flags::invisible) && npc->is_tactical_monster()) {
		npc->clear_flag(Obj_flags::invisible);
		npc->add_dirty();
		invisible_time = gwin->get_tqueue()->active_ticks();
	}
	// Reapers use north-facing art. Slimes have no attack frames.
	// Keep the intended firing bearing independent of the displayed pose.
	shot_bearing = ranged ? npc->get_direction(opponent) : npc->get_facing_direction(opponent);
	const int dir = (npc->get_type_flags() & MOVE_ALL) ? shot_bearing : static_cast<int>(north);
	repositioned   = false;
	passing_checks = 0;
	aim_checks     = 0;
	signed char frames[12];    // Get frames to show.
	const int   cnt = npc->get_attack_frames(weapon_shape, ranged, dir, frames);
	const int   base = melee ? melee_delay(npc, gwin->get_std_delay()) : gwin->get_std_delay();
	const auto  timing = weapon_timing(npc, weapon_shape, ranged);
	const int   speed = std::max(1, base * timing.windup / 100);
	if (cnt && melee) {
		npc->set_action(new Melee_actor_action(frames, cnt, speed, opponent, weapon_shape, dir));
	} else if (cnt) {
		npc->set_action(new Frames_actor_action(frames, cnt, speed));
	}
	npc->start();    // Get back into time queue.
	if (Relit_sounds::is_wolf(npc->get_shapenum())) {
		Relit_sounds::wolf_attack();
	}
	// Ranged sounds belong to the successful launch, including wands
	// and innate magic. Spellbooks use their own script's release cue.
	if (!ranged && !spellbook && !(cnt && melee)) {
		const int sfx = attack_sound(npc, weapon_shape, winf);
		if (sfx >= 0) {
			Object_sfx::Play(npc, sfx, (cnt / 2) * speed);
		}
	}
	dex_points -= attack_cost();
}

/*
 *  This static method causes the NPC to attack a given target/tile
 *  using the given weapon shape as weapon. This does not add
 *  an attack animation; rather, it is the actual strike attempt.
 *
 *  This function is called from (a) an intrinsic, (b) a script opcode
 *  or (c) the combat schedule.
 *
 *  Output: Returns false the attack cannot be realized (no ammo,
 *  out of range, etc.) or if a melee attack misses, true otherwise.
 */

bool Combat_schedule::attack_target(
		Game_object*      attacker,    // Who/what is attacking.
		Game_object*      target,      // Who/what is being attacked.
		const Tile_coord& tile,        // What tile is under fire, if no target.
		int               weapon,      // What is being used as weapon.
		// or < 0 for none.
		bool combat    // We got here from combat schedule.
) {
	// Bail out if no attacker or if no target and no valid tile.
	if (!attacker || (!target && tile.tx == -1)) {
		return false;
	}

	// Do not proceed if target is dead.
	Actor* att = attacker->as_actor();
	if (att && (att->is_dead() || (combat && !att->can_act()))) {
		return false;
	}
	if (combat && att && target && skip_defeated(att, target->as_actor())) {
		return false;
	}
	const bool flash_mouse = !combat && att && gwin->get_main_actor() == att && att->get_attack_mode() != Actor::manual;

	const Shape_info&  info = ShapeID::get_info(weapon);
	const Weapon_info* winf = weapon >= 0 ? info.get_weapon_info() : nullptr;

	const Combat_range range(attacker, weapon, winf);
	const int          family = winf ? winf->get_ammo_consumed() : -1;
	int                proj   = winf ? winf->get_projectile() : -1;
	const int          dist   = target ? attacker->distance(target) : attacker->distance(tile);
	const bool         ranged = range.ranged(dist);
	if (!range.in_range(attacker, target, dist)) {
		// We are out of range.
		if (flash_mouse) {
			Mouse::mouse()->flash_shape(Mouse::outofrange);
		}
		return false;
	}

	// Another fighter may have stepped into the swing during wind-up.
	// Recheck before spending ammunition, charges or the thrown weapon.
	if (att && target && !range.clear(attacker, target, dist)) {
		if (flash_mouse) {
			Mouse::mouse()->flash_shape(Mouse::blocked);
		}
		return false;
	}

	// See if we need ammo.
	Game_object*             ammo      = nullptr;
	const int                need_ammo = attacker->get_weapon_ammo(weapon, family, proj, ranged, &ammo);
	const Game_object_shared ammo_keep = shared_from_obj(ammo);
	if (need_ammo && !ammo) {
		if (flash_mouse) {
			Mouse::mouse()->flash_shape(Mouse::outofammo);
		}
		// We don't have ammo, so bail out.
		return false;
	}

	// proj == -3 means use weapon shape for projectile sprite.
	if (proj == -3) {
		proj = weapon;
	}
	const Ammo_info* ainf;
	int              basesprite;
	if (need_ammo && family >= 0) {
		// ammo should be nonzero here.
		ainf       = ammo->get_info().get_ammo_info();
		basesprite = ammo->get_shapenum();
	} else {
		ainf       = info.get_ammo_info();
		basesprite = weapon;
	}
	if (ainf) {
		const int sprite = ainf->get_sprite_shape();
		if (sprite == -3) {
			proj = basesprite;
		} else if (sprite != -1 && sprite != ainf->get_family_shape()) {
			proj = sprite;
		}
	} else {
		ainf = Ammo_info::get_default();    // So we don't need to keep
											// checking.
	}

	// By now, proj should be >=0 or -1 for none.
	assert(proj >= -1);
	if (!winf) {    // So we don't have to keep checking.
		winf = Weapon_info::get_default();
	}
	if (need_ammo) {
		// We should only ever get here for containers and NPCs.
		// Also, ammo should never be zero in this branch.
		bool       need_new_weapon = false;
		const bool ready           = att ? att->find_readied(ammo) >= 0 : false;

		// Time to use up ammo.
		if (winf->uses_charges()) {
			if (ammo->get_info().has_quality()) {
				ammo->set_quality(ammo->get_quality() - need_ammo);
			}
			if (winf->delete_depleted() && (!ammo->get_quality() || !ammo->get_info().has_quality())) {
				// Call unready usecode if needed.
				if (att) {
					att->remove(ammo);
				}
				ammo->remove_this();
				need_new_weapon = true;
			}
		} else {
			const int quant = ammo->get_quantity();
			// Call unready usecode if needed.
			if (att && quant == need_ammo) {
				att->remove(ammo);
			}
			ammo->modify_quantity(-need_ammo, &need_new_weapon);
		}

		if (att && need_new_weapon && ready) {
			// Readied weapon was depleted; we need a new one.
			if (winf->returns() || ainf->returns()) {
				// Weapon will return, so wait for it.
				if (combat) {
					// We got here due to combat schedule.
					auto* sched = dynamic_cast<Combat_schedule*>(att->get_schedule());
					if (sched) {    // May not need this check.
						sched->set_state(wait_return);
					}
				}
			}
			// Try readying ammo first.
			else if (att && !att->ready_ammo()) {
				// Need new weapon.
				att->ready_best_weapon();
				// Tell schedule about it.
				att->get_schedule()->set_weapon(true);
			}
		}
	}

	if (att && (ranged || target)) {
		Relit_sounds::disturbance(att->get_tile());
	}
	Actor*     trg       = target ? target->as_actor() : nullptr;
	const bool trg_party = trg ? trg->is_in_party() : false;
	const bool att_party = att ? att->is_in_party() : false;
	int        attval    = att ? att->get_effective_prop(static_cast<int>(Actor::combat)) : 0;
	// These two give the correct statistics:
	attval += (winf->lucky() ? 3 : 0);
	attval += (ainf->lucky() ? 3 : 0);
	const int bias = trg_party ? Combat::difficulty : (att_party ? -Combat::difficulty : 0);
	attval += 2 * bias;    // Apply all bias to the attack value.
	if (!ranged) {
		attval += Tactical::attack_bonus(att, target);    // Flanking, in tactical mode.
	}
	if (ranged) {
		const int uses = winf->get_uses();
		attval += 6;
		// This seems reasonably close to how the originals do it,
		// although the error bands of the statistics are too wide here.
		if (uses == Weapon_info::poor_thrown) {
			attval -= dist;
		} else if (uses == Weapon_info::good_thrown) {
			attval -= dist / 2;
		}
		// We need to pass the attack value here to guard against
		// the possibility of the attacker's combat be lowered
		// (e.g., due to being paralyzed) while the projectile is
		// in flight and before it hits.
		std::unique_ptr<Projectile_effect> projectile;
		if (target) {
			projectile = std::make_unique<Projectile_effect>(
					attacker, target, weapon, ammo ? ammo->get_shapenum() : proj, proj, attval);
		} else {
			projectile
					= std::make_unique<Projectile_effect>(attacker, tile, weapon, ammo ? ammo->get_shapenum() : proj, proj, attval);
		}
		gwin->get_effects()->add_effect(std::move(projectile));
		if (combat && att && !(weapon == 857 && Relit_sounds::has_dragon_jet(att))) {
			const int sfx = attack_sound(att, weapon, winf);
			if (sfx >= 0) {
				Object_sfx::Play(att, sfx, 0);
			}
		}
		return true;
	} else if (target) {
		// Do nothing when attacking tiles in melee.
		bool autohit = winf->autohits() || ainf->autohits();
		// godmode effects:
		if (cheat.in_god_mode()) {
			autohit = trg_party ? false : (att_party ? true : autohit);
		}
		if (!autohit && !target->try_to_hit(attacker, attval)) {
			// The cyclops's hands still meet on a dodge. Play the air
			// clap at the attacker, without the body impact at the target.
			if (att && att->is_monster()) {
				const auto cue = "melee-miss/" + std::to_string(att->get_shapenum()) + "/" + std::to_string(weapon);
				const int  sfx = Audio::combat_sfx(cue);
				if (sfx >= 0) {
					Object_sfx::Play(att, sfx, 0);
				}
			}
			Tactical::dodged(trg, attacker);
			return false;    // Missed.
		}
		// Avatar/Party was hit, in case the background music is CSDanger, play
		// attack music.
		Actor* target_actor = target->as_actor();
		if (target == gwin->get_main_actor() || (target_actor != nullptr && target_actor->is_in_party())) {
			MyMidiPlayer* player = Audio::get_ptr()->get_midi();
			if (player && player->get_current_track() == CSDanger) {
				start_music_combat(CSAttacked1, false);
			}
		}
		// if (weapon == 704)    // Powder keg.
		if (info.is_explosive()) {    // Powder keg.
									  // Blow up *instead*.
			target->play_hit_sfx(weapon, false);
			const Tile_coord offset(0, 0, target->get_info().get_3d_height() / 2);
			eman->add_effect(std::make_unique<Explosion_effect>(target->get_tile() + offset, target, 0, weapon, -1, attacker));
		} else {
			const Game_object_shared tgt_obj = target->shared_from_this();
			const auto               before  = target->get_tile();
			const int                hp      = trg ? trg->get_property(Actor::health) : 0;
			auto*                    result  = target->weapon_impact(attacker, weapon, ammo ? ammo->get_shapenum() : -1, false);
			if (trg && (trg->get_property(Actor::health) < hp || trg->is_dead())) {
				Tactical::melee_contact(trg, att, hp);
			}
			// One movement per impact. Even a blocked stagger precludes
			// a separate defensive step around the obstruction.
			if (trg && result && !trg->is_dead() && trg->get_tile() == before && trg->get_property(Actor::health) < hp
				&& !Tactical::melee_stagger(trg, att, hp, weapon_timing(att, weapon, false).stagger)) {
				back_off(trg, attacker);
			}
		}
		return true;
	}
	return false;
}

/*
 *  Run away.
 */

void Combat_schedule::run_away() {
	Game_window* gwin = Game_window::get_instance();
	fleed++;
	const auto   start = npc->get_tile();
	Actor_vector actors, threats, friends;
	npc->find_nearby_actors(actors, c_any_shapenum, 16, 32 | 128);
	const auto align = npc->get_effective_alignment();
	for (auto* other : actors) {
		if (other == npc || other->is_dead() || !other->can_act()
			|| (other->get_flag(Obj_flags::invisible) && !npc->can_see_invisible())) {
			continue;
		}
		if (is_enemy(align, other->get_effective_alignment()) || other->get_target() == npc || other == npc->get_target()) {
			threats.push_back(other);
		} else if (
				other->get_effective_alignment() == align && other->get_attack_mode() != Actor::flee
				&& other->get_combat_order().kind != Combat_order::retreat) {
			friends.push_back(other);
		}
	}
	if (threats.empty()) {
		npc->start(200, 400);    // Stay safe until recalled or threatened again.
		return;
	}
	auto clearance = [&](const Tile_coord& pos) {
		int closest = 100;
		for (auto* other : threats) {
			closest = std::min(closest, npc->distance_from(pos, other));
		}
		return closest;
	};
	const int  initial = clearance(start);
	const bool wounded = npc->get_property(Actor::health) * 3 <= npc->get_effective_prop(Actor::strength);
	const bool regroup = Tactical::enabled() && npc->get_schedule_type() != Schedule::duel
						 && (wounded || wounded_retreat(npc) || npc->get_combat_order().kind == Combat_order::retreat);
	if (regroup && initial >= 4) {
		// Once safe, hold until a foe closes again. A clear shot aimed
		// at us is still a threat, even beyond normal melee pursuit.
		const bool under_fire = std::any_of(threats.begin(), threats.end(), [&](Actor* foe) {
			if (foe->get_target() != npc) {
				return false;
			}
			int points, shape;
			Game_object* item;
			const auto* info = foe->get_weapon(points, shape, item);
			const Combat_range range(foe, shape, info, !info && Spellbook_object::readied_attack(foe));
			const int distance = foe->distance(npc);
			return range.ranged(distance) && distance <= range.limit && range.clear(foe, npc, distance);
		});
		const bool supported = std::any_of(friends.begin(), friends.end(), [&](Actor* ally) {
			return npc->distance(ally) <= 2 && !retreating(ally)
				   && ally->get_property(Actor::health) * 2 > ally->get_effective_prop(Actor::strength);
		});
		if (!under_fire && (regrouped || supported || initial >= 6)) {
			regrouped = true;
			npc->start(200, 300);
			return;
		}
	}
	regrouped = false;
	// Check every step of each short escape route, then reassess.
	const actor_space::Nearby nearby(npc, start, 12);
	auto safe_step = [&](Tile_coord& from, Tile_coord& to) {
		if (npc->is_blocked(to, &from) || (from == start && actor_space::blocked(npc, to)) || clearance(to) < initial) {
			return -1;
		}
		return poison_tile(npc, to) ? -1 : nearby.cost(from, to, true, true);
	};
	int        best    = std::numeric_limits<int>::min();
	Tile_coord dest    = start;
	for (int dir = 0; dir < 8; ++dir) {
		// On a square grid running sideways can increase tile distance
		// just as quickly as running away. Prefer the outward heading.
		int direction = 0;
		for (auto* threat : threats) {
			if (npc->distance(threat) == initial) {
				const int turn = std::abs(npc->get_direction(threat) - dir);
				direction += std::min(turn, 8 - turn) - 2;
			}
		}
		auto from = start;
		for (int step = 1; step <= 5; ++step) {
			auto to = from.get_neighbor(dir);
			const int space = safe_step(from, to);
			if (space < 0) {
				break;
			}
			from = to;
			if (nearby.reserved(to)) {
				continue;
			}
			int support = 0;
			for (auto* ally : friends) {
				support = std::max(support, 8 - npc->distance_from(to, ally));
			}
			int score = 32 * (clearance(to) - initial) + 12 * direction + 2 * support - space;
			for (auto* threat : threats) {
				score += std::min(10, npc->distance_from(to, threat));
			}
			if (score > best) {
				dest = to;
				best = score;
			}
		}
	}
	// The shortest route behind a companion often bends around them.
	// Allow one detour step and give up at most one tile of clearance.
	std::unique_ptr<Astar> cover;
	if (regroup && wounded) {
		Tile_coord goal = start;
		int safest = std::max(initial + 1, clearance(dest) - 1);
		for (auto* ally : friends) {
			if ((npc->is_in_party() && !ally->is_in_party()) || retreating(ally)
				|| ally->get_property(Actor::health) * 2 <= ally->get_effective_prop(Actor::strength)) {
				continue;
			}
			for (auto* threat : threats) {
				if (npc->distance(threat) != initial) {
					continue;
				}
				const int away = (ally->get_direction(threat) + 4) % 8;
				auto      tile = ally->get_tile();
				for (int step = 1; step <= 2; ++step) {
					tile = tile.get_neighbor(away);
					if (start.distance(tile) <= 5 && clearance(tile) >= safest && !nearby.reserved(tile)
						&& !actor_space::blocked(npc, tile, -1, true)) {
						safest = clearance(tile);
						goal   = tile;
					}
				}
			}
		}
		if (goal != start) {
			Actor_pathfinder_client route(npc);
			auto path = std::make_unique<Astar>();
			if (path->NewPath(start, goal, &route) && path->get_num_steps() <= 6) {
				auto       check = *path;
				Tile_coord from = start, to;
				bool       done;
				while (check.GetNextStep(to, done) && safe_step(from, to) >= 0) {
					from = to;
				}
				if (from == goal) {
					cover = std::move(path);
				}
			}
		}
	}
	if (cover) {
		npc->set_action(new Path_walking_actor_action(cover.release()));
		npc->start(gwin->get_std_delay(), 0);
	} else if (dest != start) {
		npc->walk_to_tile(dest, gwin->get_std_delay(), 0);
	} else {
		npc->start(200, 300);
		return;
	}
	if (fleed == 1 && !npc->get_flag(Obj_flags::tournament) && rand() % 3 && gwin->add_dirty(npc)) {
		yelled++;
		if (npc->is_goblin()) {
			if (rand() % 4) {
				npc->say(goblin_flee_screaming);
			} else {
				npc->say(first_goblin_flee, last_goblin_flee);
			}
		} else if (can_yell) {
			if (rand() % 4) {
				npc->say(flee_screaming);
			} else {
				npc->say(first_flee, last_flee);
			}
		}
	}
}

/*
 *  Set weapon 'max_range' and 'ammo'.  Ready a new weapon if needed.
 */

void Combat_schedule::set_weapon(bool removed    // The weapon was just removed.
) {
	int points;
	spellbook               = nullptr;
	const Weapon_info* info = npc->get_weapon(points, weapon_shape, weapon);
	if (!removed &&
		// Not dragging?
		!gwin->is_dragging() &&
		// And not dueling?
		npc->get_schedule_type() != Schedule::duel && state != wait_return) {    // And not waiting for boomerang.
		if (!info && !(spellbook = Spellbook_object::readied_attack(npc))) {
			auto* empty = Spellbook_object::readied_attack(npc, false);
			const char* reason = empty && npc->is_in_party() && !waiting_for_supplies ? empty->unavailable_reason(npc) : nullptr;
			npc->ready_best_weapon();
			info = npc->get_weapon(points, weapon_shape, weapon);
			if (reason && !info) {
				// The last cast and the need for supplies are one decision,
				// even with both optional and essential prompts enabled.
				const std::string detail = spell_cast ? std::string("cast a spell and ") + reason : reason;
				const auto trigger = spell_cast && !Tactical::settings().triggers[Tactical::out_of_ammo]
						? Tactical::spell_done : Tactical::out_of_ammo;
				if (!Tactical::auto_pause(trigger, npc, detail.c_str())) {
					Tactical::message(npc->get_name() + " " + detail);
				}
			}
		} else {
			npc->ready_best_shield();
		}
	}
	waiting_for_supplies = !info && !spellbook && npc->is_in_party() && npc->get_schedule_type() != Schedule::duel
						   && Spellbook_object::readied_attack(npc, false);
	if (!info && !spellbook && !waiting_for_supplies) {
		set_hand_to_hand();
	}
	if (state == strike || state == fire) {
		state = approach;    // Got to restart attack.
	}
}

/*
 *  Set for hand-to-hand combat (no weapon).
 */

void Combat_schedule::set_hand_to_hand() {
	spellbook    = nullptr;
	weapon       = nullptr;
	weapon_shape = -1;
	// Keep a utility book available for manual casting.
	Game_object* weapon = npc->get_readied(lhand);
	if (weapon && !weapon->as_spellbook()) {
		const Game_object_shared keep = weapon->shared_from_this();
		npc->remove(weapon);
		if (!npc->add_readied(weapon, belt, true) && !npc->add_readied(weapon, back_2h, true)
			&& !npc->add_readied(weapon, back_shield, true) && !npc->add_readied(weapon, rhand, true)
			&& !npc->add_readied(weapon, backpack, true)) {
			npc->add(weapon, false, false, true);
		}
	}
}

/*
 *  See if we need a new opponent.
 */

inline int Need_new_opponent(Game_window* gwin, Actor* npc) {
	Game_object* opponent = npc->get_target();
	Actor*       act;
	const bool   see_invisible = npc->can_see_invisible();
	// Nonexistent or dead?
	if (!opponent || ((act = opponent->as_actor()) != nullptr && (act->is_dead() || skip_defeated(npc, act))) ||
		// Or invisible?
		(!see_invisible && opponent->get_flag(Obj_flags::invisible))) {
		return 1;
	}
	// See if off screen.
	return Off_screen(gwin, opponent) && !Off_screen(gwin, npc);
}

/*
 *  Create.
 */

Combat_schedule::Combat_schedule(Actor* n, Schedule_types prev_sched)
		: Schedule(n), state(initial), prev_schedule(prev_sched), practice_target(nullptr), weapon(nullptr), weapon_shape(-1),
		  spellbook(nullptr), yelled(0), started_battle(false), fleed(0), failures(0), teleport_time(0),
		  summon_time(0), dex_points(0), alignment(n->get_effective_alignment()), spell_cast(false) {
	Combat_schedule::set_weapon();
	// Cache some data.
	can_yell                   = npc->can_speak();
	// Each ability waits its full cooldown on entering combat.
	summon_time = invisible_time = gwin->get_tqueue()->active_ticks();
}

/*
 *  Previous action is finished.
 */

void Combat_schedule::now_what() {
	Game_window* gwin = Game_window::get_instance();
	if (state == initial) {    // Do NOTHING in initial state so
		//   usecode can, e.g., set opponent.
		// Way far away (50 tiles)?
		if (npc->distance(gwin->get_camera_actor()) > 50) {
			npc->set_dormant();
			return;    // Just go dormant.
		}
		state = approach;
		npc->start(200, 200);
		return;
	}
	if (!npc->can_act()) {
		cancel_attack();
		npc->start(200, 1000);    // Check again in a second.
		return;
	}
	// Running away?
	const bool ordered = Tactical::enabled() && npc->is_in_party() && npc->get_combat_order().active();
	if (!ordered && npc->get_attack_mode() == Actor::flee) {
		// If not in combat, stop running.
		const Monster_info* minf = npc->get_info().get_monster_info();
		if (minf && minf->cant_die()) {
			npc->set_attack_mode(Actor::nearest);
		} else if (fleed > 2 && !gwin->in_combat() && npc->get_party_id() >= 0) {
			// WARNING:  Destroys ourself.
			npc->set_schedule_type(Schedule::follow_avatar);
		} else {
			run_away();
		}
		return;
	}
	if (state == approach && spell_cast) {
		// Script operands are not animation frames. Wait only for this
		// cast's queued work, then allow one normal recovery beat.
		if (Usecode_script::casting(npc)) {
			npc->start_std();
			return;
		}
		// Resolve the next cast's supplies at completion, before issuing
		// any optional spell notification. Keep the normal recovery beat.
		if (spellbook && !Spellbook_object::readied_attack(npc) && Spellbook_object::readied_attack(npc, false)) {
			Combat_schedule::set_weapon();
		}
		spell_cast = false;
		if (!npc->get_info().has_strange_movement()) {
			npc->change_frame(npc->get_dir_framenum(Actor::ready_frame));
		}
		if (!waiting_for_supplies) {
			Tactical::auto_pause(Tactical::spell_done, npc);
		}
		npc->start_std();
		return;
	}
	// Also guard against direct alignment changes during an animation.
	if ((state == strike || state == fire) && target_alignment >= 0 && npc->get_schedule_type() != Schedule::duel) {
		const auto old = shot_target.lock();
		Actor* victim = old ? old->as_actor() : nullptr;
		if (victim && victim == npc->get_target() && victim->get_effective_alignment() != target_alignment
			&& !is_enemy(npc->get_effective_alignment(), victim->get_effective_alignment())) {
			npc->get_combat_order().clear();
			npc->set_target(nullptr);
		}
	}
	// Check if opponent still breathes.
	if (Need_new_opponent(gwin, npc)) {
		if (state == fire && spellbook) {
			spell_interrupted(npc, "target lost");
		}
		blocked_tries = 0;
		repositioned  = false;
		Tactical::target_lost(npc);    // Tactical: 'target slain' pause, order upkeep.
		npc->set_target(nullptr);
		state = approach;
	}
	// A bookmark can change without an equipment event.
	if (state == approach && npc->get_schedule_type() != Schedule::duel && (weapon_shape < 0 || spellbook)
		&& (waiting_for_supplies || spellbook != Spellbook_object::readied_attack(npc))) {
		Combat_schedule::set_weapon();
	}
	if (state == approach && waiting_for_supplies) {
		const auto kind = npc->get_combat_order().kind;
		if (ordered && (kind == Combat_order::move || kind == Combat_order::retreat) && follow_order()) {
			return;
		}
		npc->set_target(nullptr);
		npc->start(200, 800);
		return;
	}
	if (state == approach && spellbook && npc->get_target() && !suitable_spell_target(npc->get_target()->as_actor())) {
		npc->set_target(nullptr);
	}
	// Tactical mode: the player's standing order comes first.
	if (state == approach && follow_order()) {
		return;
	}
	Game_object* opponent = npc->get_target();
	if (opponent) {
		npc->get_combat_order().prompted = false;    // Busy: may be asked again later.
	}
	switch (state) {    // Note:  state's action has finished.
	case approach:
		if (!opponent) {
			approach_foe();
		} else if (!ordered && should_retreat()) {
			run_away();
		} else if (gauge_full()) {
			if (!ordered && npc->is_in_party() && npc->get_attack_mode() == Actor::protect
				&& npc->get_schedule_type() != Schedule::duel) {
				const int priority = protection_priority(npc, opponent->as_actor());
				if (priority < 2) {
					find_opponents();
					auto threat = find_protected_attacker(false);
					if (threat != opponents.end()) {
						const auto enemy = threat->lock();
						if (enemy && protection_priority(npc, enemy->as_actor()) > priority) {
							npc->set_target(enemy.get());
							blocked_tries = 0;
							repositioned  = false;
						}
					}
				}
			}
			const int effint = npc->get_effective_prop(Actor::intelligence);
			const auto now    = gwin->get_tqueue()->active_ticks();
			if (now - invisible_time >= 4500 && !npc->get_flag(Obj_flags::invisible) && Can_be_invisible(npc)
				&& rand() % 300 < effint) {
				(void)be_invisible();
				invisible_time = now;
				dex_points -= attack_cost();
			} else if (now - summon_time >= 4000 && Can_summon(npc) && rand() % 600 < effint && summon()) {
				summon_time = now;
				dex_points -= attack_cost();
			} else {
				start_strike();
			}
		} else {
			dex_points += npc->get_property(Actor::dexterity);
			npc->start_std();
		}
		break;
	case strike: {    // He hasn't moved away?
		state = approach;
		// Back into queue.
		npc->start_std();
		const Actor_shared safenpc = std::static_pointer_cast<Actor>(npc->shared_from_this());
		// Change back to ready frame.
		const auto timing = weapon_timing(npc, weapon_shape, false);
		const int  delay  = std::max(1, gwin->get_std_delay() * timing.recovery / 100);
		// Neither slime nor BG sea serpent?
		if (!npc->get_info().has_strange_movement()) {
			auto frame = static_cast<signed char>(npc->get_dir_framenum(Actor::ready_frame));
			npc->set_action(new Weapon_recovery(&frame, 1, delay));
		} else if (!npc->is_slime()) {    // Sea serpent?
			const std::array frames{
					static_cast<signed char>(npc->get_dir_framenum(3)), static_cast<signed char>(npc->get_dir_framenum(2)),
					static_cast<signed char>(npc->get_dir_framenum(1))};
			npc->set_action(new Frames_actor_action(frames.data(), frames.size(), delay));
		}
		npc->start(delay, delay);
		// A melee swing must never turn into a throw when the foe moves.
		const auto* winf = weapon_shape >= 0 ? ShapeID::get_info(weapon_shape).get_weapon_info() : nullptr;
		if (!opponent || shot_target.lock().get() != opponent || (winf && npc->distance(opponent) > winf->get_range())) {
			break;
		}
		if (attack_target(npc, opponent, Tile_coord(-1, -1, 0), weapon_shape, true)) {
			// Strike but once at objects.
			Game_object* newtarg = safenpc->get_target();
			if (newtarg && !newtarg->as_actor()) {
				safenpc->set_target(nullptr);
			}
			return;    // We may no longer exist!
		}
		break;
	}
	case fire: {    // Range weapon.
		bool launched = false;
		failures = 0;
		state    = approach;
		if (spellbook) {
			// Recheck before spending mana or reagents. Never substitute
			// a different bookmark or victim during the wind-up.
			auto* book = Spellbook_object::readied_attack(npc);
			const Combat_range range(npc, -1, nullptr, true);
			if (!book || book != spellbook || book->attack_spell() != prepared_spell) {
				spell_interrupted(npc, "spell or supplies changed");
				Combat_schedule::set_weapon();
			} else if (!opponent || shot_target.lock().get() != opponent || opponent->get_map() != npc->get_map()
					   || !suitable_spell_target(opponent->as_actor()) || avoid_chase(npc, opponent->as_actor(), range)) {
				spell_interrupted(npc, "target changed");
			} else {
				const int dist = npc->distance(opponent);
				if (range.in_range(npc, opponent, dist) && range.clear(npc, opponent, dist)) {
					spell_cast = book->do_spell(npc, true);
					if (spell_cast) {
						remember_spell_target(opponent->as_actor());
						npc->start_std();
						return;
					}
				} else {
					spell_interrupted(npc, "shot blocked or out of range");
				}
			}
		} else {
			// A prepared throw cannot become a stab when the target closes.
			// Recover normally and face the target on the next attack.
			const auto*        info = weapon_shape >= 0 ? ShapeID::get_info(weapon_shape).get_weapon_info() : nullptr;
			const Combat_range range(npc, weapon_shape, info);
			// Only allow movement within the current sprite's forward arc.
			// A cancelled aim keeps the ammunition and uses normal recovery.
			const bool fixed = npc->is_slime() || !(npc->get_type_flags() & MOVE_ALL);
			const int facing = fixed ? shot_bearing : npc->get_dir_facing();
			const bool reaim = opponent && range.physical
							   && (shot_target.lock().get() != opponent
								   || (opponent->as_actor()
									   && actor_space::angle_bonus(facing, npc->get_direction(opponent))));
			if (reaim && !fixed && !npc->get_info().has_strange_movement()) {
				npc->change_frame(npc->get_dir_framenum(npc->get_direction(opponent), Actor::ready_frame));
			} else if (!reaim && opponent && range.ranged(npc->distance(opponent)) && !avoid_chase(npc, opponent->as_actor(), range)) {
				// Keep the drawn pose briefly if a friendly fighter is crossing.
				// Release still goes through the normal range, line and ammo checks.
				if (Tactical::enabled() && npc->get_schedule_type() != Schedule::duel && range.physical
					&& range.projectile && opponent->as_actor() && aim_checks < 3 && npc->distance(opponent) <= range.limit
					&& Fast_pathfinder_client::ally_crossing(npc, opponent)) {
					++aim_checks;
					state = fire;
					npc->start(80, 80);
					return;
				}
				launched = attack_target(npc, opponent, Tile_coord(-1, -1, 0), weapon_shape, true);
			}
		}

		const int delay = gwin->get_std_delay();
		// Change back to ready frame.
		// Neither slime nor BG sea serpent?
		if (!npc->get_info().has_strange_movement()) {
			auto frame = static_cast<signed char>(npc->get_dir_framenum(Actor::ready_frame));
			if (launched) {
				npc->set_action(new Weapon_recovery(&frame, 1, delay));
			} else {
				npc->set_action(new Frames_actor_action(&frame, 1, delay));
			}
		} else if (!npc->is_slime()) {    // Sea serpent?
			const std::array frames{
					static_cast<signed char>(npc->get_dir_framenum(3)), static_cast<signed char>(npc->get_dir_framenum(2)),
					static_cast<signed char>(npc->get_dir_framenum(1))};
			npc->set_action(new Frames_actor_action(frames.data(), frames.size(), delay));
		}
		npc->start(gwin->get_std_delay(), delay);

		// Strike but once at objects.
		Game_object* newtarg = npc->get_target();
		if (newtarg && !newtarg->as_actor()) {
			npc->set_target(nullptr);
			return;    // We may no longer exist!
		}
		break;
	}
	case wait_return:    // Boomerang should have returned.
		state = approach;
		dex_points += npc->get_property(Actor::dexterity);
		npc->start_std();
		break;
	default:
		break;
	}
	if (failures > 5 && npc != gwin->get_camera_actor()) {
		// Too many failures.  Give up for now.
		if (combat_trace) {
			cout << npc->get_name() << " is giving up" << endl;
		}
		if (npc->get_party_id() >= 0) {
			// Party member.
			npc->walk_to_tile(gwin->get_main_actor()->get_tile(), gwin->get_std_delay());
			// WARNING: Destroys ourself.
			npc->set_schedule_type(Schedule::follow_avatar);
			// There is not much else we can safely do in this function.
			return;
		}
		if (!gwin->get_game_rect().intersects(gwin->get_shape_rect(npc))) {
			// Off screen?  Stop trying.
			gwin->get_tqueue()->remove(npc);
			npc->set_dormant();
		} else if (npc->get_alignment() == Actor::good && prev_schedule != Schedule::combat) {
			// Return to normal schedule.
			// WARNING: May destroy ourself.
			// Save npc pointer as a precaution.
			auto* safe_npc = npc;
			npc->update_schedule(gclock->get_hour() / 3);
			if (safe_npc->get_schedule_type() == Schedule::combat) {
				safe_npc->set_schedule_type(prev_schedule);
			}
			// There is not much else we can safely do in this function.
			return;
		} else {
			// Wander randomly.
			const Tile_coord t    = npc->get_tile();
			const int        dist = 2 + rand() % 3;
			const int        newx = t.tx - dist + rand() % (2 * dist);
			const int        newy = t.ty - dist + rand() % (2 * dist);
			// Wait a bit.
			npc->walk_to_tile(newx, newy, t.tz, 2 * gwin->get_std_delay(), rand() % 1000);
		}
	}
}

/*
 *  Npc just went dormant (probably off-screen).
 */

void Combat_schedule::im_dormant() {
	if (npc->get_effective_alignment() == Actor::good && prev_schedule != npc->get_schedule_type() && npc->is_monster()) {
		// Good, so end combat.
		npc->set_schedule_type(prev_schedule);
	}
}

/*
 *  Leaving combat.
 */

void Combat_schedule::ending(int /* newtype */
) {
	Game_window* gwin = Game_window::get_instance();
	if (gwin->get_main_actor() == npc &&
		// Not if called from usecode.
		!gwin->get_usecode()->in_usecode()) {
		// See if being a coward.
		find_opponents();
		bool found = false;    // Find a close-by enemy.
		for (auto& opponent : opponents) {
			const Actor_shared opp = std::static_pointer_cast<Actor>(opponent.lock());
			if (opp && opp->distance(npc) < (c_screen_tile_size / 2 - 2) && Fast_pathfinder_client::is_grabable(npc, opp.get())) {
				found = true;
				break;
			}
		}
		if (found) {
			start_music_combat(CSRun_Away, false);
		}
	}
}

/*
 *  Create duel schedule.
 */

Duel_schedule::Duel_schedule(Actor* n) : Combat_schedule(n, duel), start(n->get_tile()), attacks(0) {
	started_battle = true;    // Avoid playing music.
}

/*
 *  Ready a bow-and-arrows.
 */

void Ready_duel_weapon(
		Actor* npc,
		int    wshape,    // Weapon shape.
		int    ashape     // Ammo shape, or -1.
) {
	Game_map*    gmap = Game_window::get_instance()->get_map();
	Game_object* weap = npc->get_readied(lhand);
	if (!weap || weap->get_shapenum() != wshape) {
		// Need a bow.
		Game_object_shared newweap;
		Game_object_shared keep;
		Game_object_shared newkeep;
		Game_object*       found = npc->find_item(wshape, c_any_qual, c_any_framenum);
		if (found) {    // Have it?
			newweap = found->shared_from_this();
			newweap->remove_this(&newkeep);
		} else {    // Create new one.
			newweap = gmap->create_ireg_object(wshape, 0);
		}
		if (weap) {    // Remove old item.
			weap->remove_this(&keep);
		}
		npc->add(newweap.get(), true);    // Should go in correct spot.
		if (weap) {
			npc->add(weap, true);
		}
	}
	if (ashape == -1) {    // No ammo needed.
		return;
	}
	// Now provide 1-3 arrows.
	Game_object* aobj = npc->get_readied(quiver);
	if (aobj) {
		aobj->remove_this();    // Toss current ammo.
	}
	const Game_object_shared arrows = gmap->create_ireg_object(ashape, 0);
	const int                extra  = rand() % 3;    // Add 1 or 2.
	if (extra) {
		arrows->modify_quantity(extra);
	}
	npc->add(arrows.get(), true);    // Should go to right spot.
}

/*
 *  Find dueling opponents.
 */

void Duel_schedule::find_opponents() {
	opponents.clear();
	attacks         = 0;
	practice_target = nullptr;
	const int r     = rand() % 3;
	if (r == 0) {    // First look for practice targets.
		// Archery target:
		practice_target = npc->find_closest(735);
		if (practice_target) {    // Need bow-and-arrows.
			Ready_duel_weapon(npc, 597, 722);
		}
	}
	if (!practice_target) {    // Fencing dummy or dueling opponent.
		Ready_duel_weapon(npc, 602, -1);
		if (r == 1) {
			practice_target = npc->find_closest(860);
		}
	}
	Combat_schedule::set_weapon();
	if (practice_target) {
		npc->set_target(practice_target);
		return;    // Just use that.
	}
	Actor_vector vec;    // Find all nearby NPC's.
	npc->find_nearby_actors(vec, c_any_shapenum, 24);
	for (auto* opp : vec) {
		Game_object* oppopp = opp->get_target();
		if (opp != npc && opp->get_schedule_type() == duel && (!oppopp || oppopp == npc)) {
			opponents.push_back(opp->weak_from_this());
		}
	}
}

/*
 *  Previous action is finished.
 */

void Duel_schedule::now_what() {
	if (state == strike || state == fire) {
		attacks++;
		// Practice target full?
		if (practice_target && practice_target->get_shapenum() == 735 && practice_target->get_framenum() > 0
			&& practice_target->get_framenum() % 3 == 0) {
			attacks = 0;    // Break off.
			//++++++Should walk there.
			practice_target->change_frame(0);
		}
	} else {
		Combat_schedule::now_what();
		return;
	}
	if (attacks % 8 == 0) {    // Time to break off.
		npc->set_target(nullptr);
		Tile_coord pos = start;
		pos.tx += rand() % 24 - 12;
		pos.ty += rand() % 24 - 12;
		// Find a free spot.
		const Tile_coord dest = Map_chunk::find_spot(pos, 3, npc, 1);
		if (dest.tx == -1 || !npc->walk_path_to_tile(dest, gwin->get_std_delay(), rand() % 2000)) {
			// Failed?  Try again a little later.
			npc->start(250, rand() % 3000);
		}
	} else {
		Combat_schedule::now_what();
	}
}

/*
 *  Pause/unpause while in combat.
 */

void Combat::toggle_pause() {
	if (!gwin->in_combat()) {
		return;    // Not in combat.
	}
	if (!paused && mode == original) {
		return;    // Not doing that sort of thing.
	}
	if (paused) {
		resume();
		if (mode != tactical) {    // (Tactical mode has its own display.)
			eman->center_text(get_text_msg(0x730 - msg_file_start));    // "Combat resumed"
		}
	} else {
		pause(mode == tactical);
	}
}

/*
 *  Pause.
 */

void Combat::pause(bool quiet) {
	if (paused) {
		return;
	}
	gwin->get_tqueue()->pause(Game::get_ticks());
	if (!quiet) {
		eman->center_text(get_text_msg(0x731 - msg_file_start));    // "Combat paused"
	}
	paused = true;
	if (touchui != nullptr) {
		touchui->hideGameControls();
	}
	Tactical::paused_changed(true);
}

/*
 *  Resume.
 */

void Combat::resume() {
	if (!paused) {
		return;
	}
	gwin->get_tqueue()->resume(Game::get_ticks());
	paused = false;
	if (touchui != nullptr) {
		touchui->showGameControls();
	}
	Tactical::paused_changed(false);
}

/*
 *  Tactical mode: gauge points an attack with the readied weapon costs.
 */

unsigned int Combat_schedule::attack_cost() const {
	return Tactical::attack_cost(npc, weapon_shape);
}

/*
 *  Tactical mode: the player gave or cleared an order. Think again at once,
 *  cancel the old wind-up before its target can be replaced.
 */

void Combat_schedule::order_changed() {
	passing_checks = aim_checks = 0;
	regrouped = false;
	failures      = 0;
	blocked_tries = 0;
	repositioned  = false;
	if (state == wait_return) {
		return;
	}
	state = approach;
	npc->set_action(nullptr);
	npc->start(gwin->get_std_delay(), 1);
}

/*
 *  Tactical mode: find an enemy the readied weapon can reach from here,
 *  with a clear line of fire; nearest first.
 */

Game_object* Combat_schedule::find_foe_in_reach(bool immediate_threat) {
	int                points;
	const Weapon_info* winf = npc->get_weapon(points, weapon_shape, weapon);
	const Combat_range range(npc, weapon_shape, winf, spellbook != nullptr);
	find_opponents();    // Enemies can enter reach or disappear between Hold ticks.
	Game_object* best      = nullptr;
	int          best_dist = immediate_threat ? 2 : range.limit + 1;
	for (auto& opp : opponents) {
		const Actor_shared actor = std::static_pointer_cast<Actor>(opp.lock());
		if (!actor || actor->is_dead() || (immediate_threat && (!actor->can_act() || retreating(actor.get())))) {
			continue;
		}
		const int dist = npc->distance(actor.get());
		if (dist < best_dist && range.in_range(npc, actor.get(), dist) && range.clear(npc, actor.get(), dist)) {
			best      = actor.get();
			best_dist = dist;
		}
	}
	return best;
}

/*
 *  Tactical mode: act on the party member's standing order.
 *
 *  Output: true if this tick was handled here.
 */

bool Combat_schedule::follow_order() {
	if (!Tactical::enabled() || !(npc->is_in_party() || npc == gwin->get_main_actor())) {
		return false;
	}
	Combat_order& order = npc->get_combat_order();
	if (!order.active() || npc->get_schedule_type() == Schedule::duel) {
		return false;
	}
	switch (order.kind) {
	case Combat_order::attack: {
		Game_object* target = order.target.lock().get();
		Actor*       act    = target ? target->as_actor() : nullptr;
		if (!target || (act && (act->is_dead() || act->is_in_party())) || target->get_map() != gwin->get_map()
			|| (target->get_flag(Obj_flags::invisible) && !npc->can_see_invisible())) {
			npc->set_target(nullptr);
			order.clear();
			return false;
		}
		if (npc->get_target() != target) {
			npc->set_target(target);    // Pursue it, however far it went.
		}
		return false;    // Then fight as usual.
	}
	case Combat_order::move: {
		if (npc->distance(order.tile) <= 1) {
			order.clear();
			return false;
		}
		npc->set_target(nullptr);
		if (order.tries < 3 && npc->walk_path_to_tile(order.tile, gwin->get_std_delay(), 0, 1)) {
			++order.tries;
			return true;
		}
		order.clear();
		order.prompted = true;
		if (Tactical::auto_pause(Tactical::member_ready, npc, "cannot reach the destination")) {
			npc->start_std();
			return true;
		}
		return false;
	}
	case Combat_order::hold:
	case Combat_order::defend: {
		Game_object* target = nullptr;
		if (order.kind == Combat_order::hold) {
			target = find_foe_in_reach();
		}
		npc->set_target(target);
		if (target && gauge_full()) {
			start_strike();    // In reach, so no approaching.
		} else {
			if (!gauge_full()) {
				dex_points += npc->get_property(Actor::dexterity);
			}
			if (!npc->get_info().has_strange_movement()) {
				const int dir = target ? npc->get_direction(target) : npc->get_dir_facing();
				npc->change_frame(npc->get_dir_framenum(dir, Actor::ready_frame));
			}
			npc->start_std();
		}
		return true;
	}
	case Combat_order::retreat:
		npc->set_target(nullptr);
		run_away();
		return true;
	default:
		return false;
	}
}
