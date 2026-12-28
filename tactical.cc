/*
 *  tactical.cc - Tactical combat mode: real time with pause, auto-pause
 *  triggers, standing orders and a visible action gauge.
 *
 *  Copyright (C) 2026 Britannia Relit. Distributed under the GNU GPL, version 2
 *  or later, like Exult.
 */

#ifdef HAVE_CONFIG_H
#	include <config.h>
#endif

#include "tactical.h"

#include "CombatOrder_gump.h"
#include "Configuration.h"
#include "Gump_manager.h"
#include "actions.h"
#include "actors.h"
#include "ammoinf.h"
#include "actor-space.h"
#include "combat.h"
#include "combat_opts.h"
#include "databuf.h"
#include "effects.h"
#include "game.h"
#include "gamemap.h"
#include "gamerend.h"
#include "gamewin.h"
#include "hdtext.h"
#include "ibuf8.h"
#include "lightrender.h"
#include "monstinf.h"
#include "monsters.h"
#include "mouse.h"
#include "paths.h"
#include "ready.h"
#include "schedule.h"
#include "screenframe.h"
#include "shapeinf.h"
#include "spellbook.h"
#include "ucmachine.h"
#include "weaponinf.h"
#include "tqueue.h"
#include <unordered_map>
#include "relit_sounds.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <memory>
#include <set>
#include <tuple>
#include <vector>

namespace {
	struct Pending_order {    // Read from a save before the NPCs exist.
		int npc, kind, target, tx, ty, tz;
	};

	struct State {
		Tactical::Settings         settings;
		Game_object_weak           selected;
		Tactical::Targeting        targeting = Tactical::Targeting::none;
		std::string                reason;    // Why the game paused.
		std::string                message;   // Short feedback.
		uint32                     message_time = 0;
		bool                       engaged      = false;    // Enemies about.
		uint32                     last_enemy   = 0;
		uint32                     quiet_since  = 0;    // Active time without any remaining threat.
		uint32                     last_kill    = 0;    // When an enemy last died in this fight.
		uint32                     scan_time    = 0;
		// Party members can discover the same death several actions apart.
		std::set<Game_object_weak, std::owner_less<Game_object_weak>> reported_deaths;
		uint32                     last_pause   = 0;
		int                        last_trigger = -1;
		bool                       slow         = false;
		bool                       resume_pending = false;
		uint32                     left_combat  = 0;    // When the player last ended combat.
		CombatOrder_gump*          gump           = nullptr;
		int                        gump_x = -1, gump_y = -1;    // Where the player put it; -1: automatic.
		bool                       gump_moved     = false;      // Not yet in the config.
		bool                       world_press    = false;      // The button went down on the world, not a gump.
		std::vector<Pending_order> pending;
	} st;

	const char* const trigger_names[Tactical::trigger_count]
			= {"enemy_sighted", "member_ready", "member_hurt", "member_down", "out_of_ammo", "spell_done", "target_slain"};
	const char* const trigger_labels[Tactical::trigger_count]
			= {"Pause: enemy sighted", "Pause: needs orders", "Pause: member hurt", "Pause: member down",
			   "Pause: no supplies",   "Pause: spell cast",   "Pause: target slain"};

	Game_window* window() {
		return Game_window::get_instance();
	}

	bool is_party(const Actor* actor) {
		return actor && (actor == window()->get_main_actor() || actor->is_in_party());
	}

	bool living(const Actor* actor) {
		return actor && !actor->is_dead() && actor->get_map() == window()->get_map();
	}

	bool can_take_orders(Actor* actor) {
		return living(actor) && is_party(actor) && !actor->get_flag(Obj_flags::asleep) && !actor->get_flag(Obj_flags::paralyzed)
			   && !actor->is_knocked_out() && actor->can_act_charmed();
	}

	// Somebody the party fights: hostile by alignment, or attacking a member.
	bool is_enemy(Actor* actor) {
		if (!living(actor) || is_party(actor)) {
			return false;
		}
		if (Combat_schedule::is_enemy(Actor::good, actor->get_effective_alignment())) {
			return true;
		}
		Game_object* target = actor->get_target();
		Actor*       victim = target ? target->as_actor() : nullptr;
		return victim && is_party(victim);
	}

	std::vector<Actor*> party_members() {
		std::vector<Actor*> result;
		Actor*              list[9];
		const int           count = window()->get_party(list, 1);
		for (int i = 0; i < count; ++i) {
			if (living(list[i])) {
				result.push_back(list[i]);
			}
		}
		return result;
	}

	std::vector<Actor*> enemies_near(int radius) {
		std::vector<Actor*> result;
		Actor_vector        nearby;
		window()->get_main_actor()->find_nearby_actors(nearby, c_any_shapenum, radius);
		for (Actor* actor : nearby) {
			if (is_enemy(actor)) {
				result.push_back(actor);
			}
		}
		return result;
	}

	// Enemies still fighting: alive and not knocked out. An unconscious foe
	// is beaten; the companions finish it off by themselves.
	bool foes_fighting(int radius) {
		for (Actor* foe : enemies_near(radius)) {
			if (!foe->is_knocked_out() && !Combat_schedule::retreating(foe)) {
				return true;
			}
		}
		return false;
	}

	// Use the same rout decision as pursuit and the end-of-fight check.
	bool fleeing_enemy(Actor* actor) {
		return is_enemy(actor) && actor->can_act() && !actor->get_flag(Obj_flags::invisible)
			   && !actor->get_flag(Obj_flags::bg_dont_render) && Combat_schedule::retreating(actor);
	}

	// Enemies engaging the party: a member's live target, or somebody
	// attacking a member.
	bool enemies_engaged() {
		Game_window* gw = window();
		for (Actor* member : party_members()) {
			Game_object* target = member->get_target();
			Actor*       foe    = target ? target->as_actor() : nullptr;
			const auto& order = member->get_combat_order();
			if (order.kind == Combat_order::attack) {
				const auto chosen = order.target.lock();
				if (chosen && chosen->get_map() == gw->get_map() && (!chosen->as_actor() || !chosen->as_actor()->is_dead())) {
					return true;    // The player explicitly ordered pursuit, even beyond sight.
				}
			}
			if (foe && is_enemy(foe) && member->distance(foe) <= 24
				&& (member->get_attack_mode() == Actor::manual || (!foe->is_knocked_out() && !Combat_schedule::retreating(foe)))) {
				return true;
			}
			const int oppressor = member->get_oppressor();
			Actor*    attacker  = oppressor >= 0 ? gw->get_npc(oppressor) : nullptr;
			if (attacker && is_enemy(attacker) && !attacker->is_knocked_out() && !Combat_schedule::retreating(attacker)
				&& attacker->get_target() == member && attacker->distance(member) <= 24) {
				return true;
			}
		}
		// Spawned monsters have no NPC number to store in a party member's
		// oppressor field. Check their actual targets on the engagement tick.
		Actor_vector nearby;
		gw->get_nearby_npcs(nearby);
		for (Actor* attacker : nearby) {
			if (attacker->get_npc_num() >= 0 || attacker->get_schedule_type() != Schedule::combat
				|| !living(attacker) || is_party(attacker) || attacker->is_knocked_out() || Combat_schedule::retreating(attacker)) {
				continue;
			}
			Game_object* target = attacker->get_target();
			Actor*       member = target ? target->as_actor() : nullptr;
			if (is_party(member) && living(member) && member->get_schedule_type() != Schedule::duel && attacker->distance(member) <= 24) {
				return true;
			}
		}
		return false;
	}

	void dirty() {
		window()->set_all_dirty();
	}

	std::string reason_text(Tactical::Trigger trigger, Actor* who, const char* detail) {
		const std::string name = who ? who->get_name() : "Somebody";
		switch (trigger) {
		case Tactical::combat_start:
			return "Enemy sighted";
		case Tactical::member_ready:
			return name + " " + (detail ? detail : "needs orders");
		case Tactical::member_hurt:
			return name + " is badly hurt";
		case Tactical::member_down:
			return name + " " + (detail ? detail : "is down");
		case Tactical::out_of_ammo:
			return name + " " + (detail ? detail : "is out of ammunition");
		case Tactical::spell_done:
			return detail ? name + " " + detail : name + "'s spell is cast";
		case Tactical::target_slain:
			return name + "'s target has fallen";
		default:
			return "Paused";
		}
	}

	void set_slow(bool on) {
		if (on && !(Tactical::enabled() && window()->in_combat())) {
			window()->get_effects()->center_text("Slow motion needs tactical combat");
			return;
		}
		if (st.slow == on) {
			return;
		}
		st.slow = on;
		Game::set_time_scale(on ? 1.0f / std::max(2, st.settings.slow_divisor) : 1.0f);
		Relit_sounds::play(on ? "slowmo" : "resume", on ? 170 : 120);
		if (!Combat::is_paused()) {
			window()->get_effects()->center_text(on ? "Slow motion" : "Normal speed");
		}
		dirty();
	}

	void clear_orders() {
		for (Actor* member : party_members()) {
			member->get_combat_order().clear();
			member->get_combat_order().prompted = false;
		}
	}

	// Pause the game on 'who', or on the nearest member able to act.
	void pause_for(const std::string& reason, Actor* who) {
		st.reason = reason;
		if (!can_take_orders(who)) {
			who = nullptr;
			for (Actor* member : party_members()) {
				if (can_take_orders(member)) {
					who = member;
					break;
				}
			}
		}
		st.selected  = weak_from_obj(who);
		st.targeting = Tactical::Targeting::none;
		Combat::pause(true);
		if (st.gump) {
			st.gump->set_actor(who);
		}
		Tactical::message(reason);
	}

	// The native-resolution overlay.
	constexpr uint32 ivory = 0xfff1e8d6, gold = 0xffd4b781;
	constexpr uint32 green = 0xff83c9ae, red = 0xffdf9b8d, panel = 0xe6111c1c;
	int    hd_layer = -1, hd_width = 0, hd_height = 0;
	size_t hd_stamp = 0;

	struct Floating_result {
		Game_object_weak actor;
		Tile_coord       tile;
		int              offset_x = 0, offset_y = 0;
		uint32           born = 0, colour = 0;
		std::string      text;
	};

	std::vector<Floating_result> floating_results;

	struct Hud_rect {
		int x, y, w, h;

		bool contains(int px, int py) const {
			return px >= x && py >= y && px < x + w && py < y + h;
		}

		bool overlaps(const Hud_rect& o, int gap) const {
			return x < o.x + o.w + gap && x + w + gap > o.x && y < o.y + o.h + gap && y + h + gap > o.y;
		}
	};

	struct Hud_layout {
		int   width, height;
		int   logical_width, logical_height;
		float ratio_x, ratio_y;
		float scale;
		int   left, top, right, bottom;    // The game area, in overlay pixels.

		// Sprite positions use the world scale. A gump uses the world scale
		// for its centre only, with an independent UI scale for its size.
		std::pair<int, int> screen(int gx, int gy) const {
			int sx, sy;
			window()->get_win()->game_to_screen(gx, gy, false, sx, sy);
			return {int(std::lround(sx * ratio_x)), int(std::lround(sy * ratio_y))};
		}

		// (In the world: zoomed with it.)
		std::pair<int, int> world(int gx, int gy) const {
			int sx, sy;
			window()->get_win()->world_to_screen(gx, gy, sx, sy);
			return {int(std::lround(sx * ratio_x)), int(std::lround(sy * ratio_y))};
		}

		Hud_rect gump_box(const TileRect& g) const {
			const auto [cx, cy] = screen(g.x + g.w / 2, g.y + g.h / 2);
			const float f       = CombatOrder_gump::display_scale();
			const int   w = int(std::ceil(g.w * f * ratio_x)), h = int(std::ceil(g.h * f * ratio_y));
			return {cx - w / 2, cy - h / 2, w, h};
		}

		int px(float value) const {
			return int(std::lround(value * scale));
		}
	};

	Hud_layout hud_layout() {
		auto*      gw  = window();
		auto*      win = gw->get_win();
		Hud_layout l{};
		l.logical_width  = win->get_display_width();
		l.logical_height = win->get_display_height();
		SDL_FRect present{};
		SDL_GetRenderLogicalPresentationRect(SDL_GetRenderer(win->get_screen_window()), &present);
		Screen_frame::get().picture_rect(present);    // (Framed full screen: the picture is smaller than the screen.)
		l.width   = present.w > 0 ? int(std::lround(present.w)) : l.logical_width;
		l.height  = present.h > 0 ? int(std::lround(present.h)) : l.logical_height;
		l.ratio_x = l.width / float(std::max(1, l.logical_width));
		l.ratio_y = l.height / float(std::max(1, l.logical_height));
		l.scale   = std::clamp(std::min(l.width / 1024.0f, l.height / 760.0f), 0.7f, 3.0f);
		int left, top, right, bottom;
		win->game_to_screen(0, 0, false, left, top);
		win->game_to_screen(gw->get_width(), gw->get_height(), false, right, bottom);
		l.left   = std::max(0, int(std::lround(left * l.ratio_x)));
		l.top    = std::max(0, int(std::lround(top * l.ratio_y)));
		l.right  = std::min(l.width, int(std::lround(right * l.ratio_x)));
		l.bottom = std::min(l.height, int(std::lround(bottom * l.ratio_y)));
		return l;
	}

	void add_result(Actor* actor, const std::string& text, uint32 colour) {
		if (!actor) {
			return;
		}
		auto*        gw   = window();
		const auto   rect = gw->get_shape_rect(actor);
		const auto   tile = actor->get_tile();
		const uint32 now  = SDL_GetTicks();
		int          stack = 0;
		for (const auto& old : floating_results) {
			if (old.actor.lock().get() == actor && now - old.born < 800) {
				++stack;
			}
		}
		floating_results.push_back(
				{actor->weak_from_this(), tile, rect.x + rect.w / 2 - gw->tile_screen_x(tile.tx),
				 rect.y - gw->tile_screen_y(tile.ty) - 3 - stack * 6, now, colour, text});
		if (floating_results.size() > 32) {
			floating_results.erase(floating_results.begin());
		}
	}

	// The actor under the mouse, when it is over the world.
	Actor* hovered_actor() {
		auto*     gw = window();
		const int mx = Mouse::mouse()->get_mousex();
		const int my = Mouse::mouse()->get_mousey();
		if (mx < 0 || my < 0 || mx >= gw->get_width() || my >= gw->get_height() || gw->get_gump_man()->find_gump(mx, my)) {
			return nullptr;
		}
		Game_object* object = gw->find_object(mx, my);
		Actor*       actor  = object ? object->as_actor() : nullptr;
		return living(actor) ? actor : nullptr;
	}
}    // namespace

namespace Tactical {
	Settings& settings() {
		return st.settings;
	}

	const char* trigger_name(Trigger trigger) {
		return trigger_names[trigger];
	}

	const char* trigger_label(Trigger trigger) {
		return trigger_labels[trigger];
	}

	void load_config(Configuration* config) {
		Settings&      s = st.settings;
		const Settings defaults{};
		for (int i = 0; i < trigger_count; ++i) {
			std::string value;
			config->value(std::string("config/gameplay/combat/tactical/pause_") + trigger_names[i], value,
						  defaults.triggers[i] ? "yes" : "no");
			s.triggers[i] = value != "no";
		}
		config->value("config/gameplay/combat/tactical/hurt_percent", s.hurt_percent, 33);
		s.hurt_percent = std::clamp(s.hurt_percent, 10, 90);
		config->value("config/gameplay/combat/tactical/slow_divisor", s.slow_divisor, 3);
		s.slow_divisor = std::clamp(s.slow_divisor, 2, 4);
		std::string value;
		config->value("config/gameplay/combat/tactical/hover_info", value, "yes");
		s.hover_info = value != "no";
		config->value("config/gameplay/combat/tactical/portrait_gauge", value, "yes");
		s.portrait_gauge = value != "no";
		config->value("config/gameplay/combat/tactical/floating_numbers", value, "yes");
		s.floating_numbers = value != "no";
		config->value("config/gameplay/combat/tactical/hit_stop", value, "yes");
		s.hit_stop = value != "no";
		config->value("config/gameplay/combat/tactical/stagger", value, "yes");
		s.stagger = value != "no";
		config->value("config/gameplay/combat/tactical/gump_x", st.gump_x, -1);
		config->value("config/gameplay/combat/tactical/gump_y", st.gump_y, -1);
	}

	void save_config(Configuration* config) {
		const Settings& s = st.settings;
		for (int i = 0; i < trigger_count; ++i) {
			config->set(std::string("config/gameplay/combat/tactical/pause_") + trigger_names[i], s.triggers[i] ? "yes" : "no", false);
		}
		config->set("config/gameplay/combat/tactical/hurt_percent", s.hurt_percent, false);
		config->set("config/gameplay/combat/tactical/slow_divisor", s.slow_divisor, false);
		config->set("config/gameplay/combat/tactical/hover_info", s.hover_info ? "yes" : "no", false);
		config->set("config/gameplay/combat/tactical/portrait_gauge", s.portrait_gauge ? "yes" : "no", false);
		config->set("config/gameplay/combat/tactical/floating_numbers", s.floating_numbers ? "yes" : "no", false);
		config->set("config/gameplay/combat/tactical/hit_stop", s.hit_stop ? "yes" : "no", false);
		config->set("config/gameplay/combat/tactical/stagger", s.stagger ? "yes" : "no", false);
		config->set("config/gameplay/combat/tactical/gump_x", st.gump_x, false);
		config->set("config/gameplay/combat/tactical/gump_y", st.gump_y, false);
		if (st.slow) {
			Game::set_time_scale(1.0f / std::max(2, s.slow_divisor));
		}
	}

	bool enabled() {
		return Combat::mode == Combat::tactical;
	}

	bool paused() {
		return enabled() && Combat::is_paused();
	}

	bool floating_numbers() {
		return enabled() && st.settings.floating_numbers && Hd_text::available();
	}

	/*
	 *  Triggers.
	 */

	bool auto_pause(Trigger trigger, Actor* who, const char* detail) {
		if (!enabled() || !st.settings.triggers[trigger]) {
			return false;
		}
		Game_window* gw = window();
		if (!who || !is_party(who) || gw->main_actor_dont_move() || gw->get_usecode()->in_usecode()
			|| gw->get_gump_man()->modal_gump_mode() || who->get_schedule_type() == Schedule::duel) {
			return false;
		}
		if (Combat::is_paused()) {
			// A single blow or blast may disable several members in one
			// update. Add serious consequences to the open prompt.
			if (trigger == member_hurt || trigger == member_down) {
				const auto reason = reason_text(trigger, who, detail);
				if (st.reason.find(reason) == std::string::npos) {
					st.reason += "  /  " + reason;
					message(st.reason);
				}
				return true;
			}
			return false;
		}
		if (!gw->in_combat()) {
			// The party is not fighting yet: only an attack on it is worth a
			// pause, and then the party draws its weapons. A player who just
			// sheathed them keeps that choice for a while, unless somebody
			// is hurt.
			if (trigger != combat_start && trigger != member_hurt && trigger != member_down) {
				return false;
			}
			const uint32 now = Game::get_ticks();
			if (trigger == combat_start && st.left_combat && now - st.left_combat < 10000) {
				return false;
			}
			gw->toggle_combat();
			if (!gw->in_combat()) {
				return false;
			}
		}
		// Prompts about the party's next move wait while somebody still
		// fights: none once the last foe has fallen.
		if ((trigger == member_ready || trigger == target_slain || trigger == spell_done || trigger == out_of_ammo)
			&& !foes_fighting(24)) {
			return false;
		}
		// Count only active fighting time. Never hide a new injury or a
		// second incapacitated member behind a previous fighter's alert.
		const uint32 now = gw->get_tqueue()->active_ticks();
		if (int(trigger) == st.last_trigger && now - st.last_pause < 1500 && trigger != member_hurt && trigger != member_down) {
			return false;
		}
		st.last_trigger = trigger;
		st.last_pause   = now;
		// The first pause of a fight starts with the Avatar selected.
		Actor* focus = trigger == combat_start && can_take_orders(gw->get_main_actor()) ? gw->get_main_actor() : who;
		pause_for(reason_text(trigger, who, detail), focus);
		return true;
	}

	void enemy_sighted(Actor* who) {
		if (!enabled()) {
			return;
		}
		st.last_enemy = Game::get_ticks();
		if (st.engaged) {
			return;
		}
		st.engaged = true;
		auto_pause(combat_start, who);
	}

	bool ready_for_orders(Actor* npc) {
		if (!enabled() || !st.settings.triggers[member_ready] || !is_party(npc) || !st.engaged) {
			return false;
		}
		Combat_order& order = npc->get_combat_order();
		if (order.active() || order.prompted || !can_take_orders(npc)) {
			return false;
		}
		if (!foes_fighting(20)) {
			return false;
		}
		order.prompted = true;    // Ask once per idle spell.
		return auto_pause(member_ready, npc);
	}

	void target_lost(Actor* npc) {
		if (!enabled() || !is_party(npc)) {
			return;
		}
		Game_object*  old   = npc->get_target();
		Actor*        act   = old ? old->as_actor() : nullptr;
		Combat_order& order = npc->get_combat_order();
		const bool    slain = act && act->is_dead();
		if (order.kind == Combat_order::attack && order.target.lock().get() == old && (slain || !old)) {
			order.clear();
		}
		if (slain && (st.settings.triggers[target_slain] || npc->get_attack_mode() == Actor::manual)) {
			// Spawned creatures share NPC number -1. Use object identity,
			// including when a delayed cast notices an earlier kill. With
			// kill prompts off, only the first manual fighter needs to ask.
			const bool first = st.reported_deaths.insert(act->weak_from_this()).second;
			order.prompted = !first || st.settings.triggers[target_slain];
			if (first && st.settings.triggers[target_slain]) {
				auto_pause(target_slain, npc);
			}
		}
	}

	void note_health(Actor* actor, int old_hp, int new_hp) {
		if (!enabled() || !actor || old_hp == new_hp) {
			return;
		}
		Game_window* gw = window();
		if (floating_numbers() && actor->get_map() == gw->get_map() && (gw->in_combat() || st.engaged || new_hp < old_hp)
			&& gw->get_game_rect().intersects(gw->get_shape_rect(actor))) {
			const int delta = old_hp - new_hp;
			add_result(actor, (delta > 0 ? "-" : "+") + std::to_string(std::abs(delta)), delta > 0 ? 0xffffce9a : 0xff91dfb1);
		}
		if (is_party(actor) && new_hp > 0 && new_hp < old_hp) {
			const int maximum = std::max(1, actor->get_property(Actor::strength));
			const int percent = st.settings.hurt_percent;
			if (old_hp * 100 >= maximum * percent && new_hp * 100 < maximum * percent) {
				auto_pause(member_hurt, actor);
			}
		}
	}

	void note_member_down(Actor* actor, const char* what) {
		if (!enabled() || !is_party(actor)) {
			return;
		}
		if (actor == window()->get_main_actor() && actor->is_dead()) {
			return;    // The Avatar's death has its own scene.
		}
		auto_pause(member_down, actor, what);
	}

	void note_death(Actor* actor) {
		if (enabled() && is_enemy(actor) && (st.engaged || window()->in_combat())) {
			st.last_kill = Game::get_ticks();
			st.reported_deaths.erase(actor->weak_from_this());    // A resurrected foe can fall again.
		}
	}

	/*
	 *  How blows feel.
	 */

	namespace {
		Game_object_weak shaking;             // Who shakes in a hit-stop,
		uint32           shake_until = 0;     // and till when (real time).
		uint32           last_stop   = 0;

		bool on_screen(Game_object* obj) {
			Game_window* gw = window();
			return obj && obj->get_map() == gw->get_map() && gw->get_game_rect().intersects(gw->get_shape_rect(obj));
		}

		struct Reaction {
			Game_object_weak    actor;
			Tile_coord          from, to;
			uint32              start;
			bool                dodge;
			actor_space::Offset offset;
		};
		std::unordered_map<const Game_object*, Reaction> reactions;

		void react(Actor* victim, Game_object* attacker, bool dodge) {
			if (!victim || !attacker || !victim->can_act() || victim->is_knocked_out() || !on_screen(victim)
				|| victim->get_info().has_strange_movement() || !(victim->get_type_flags() & MOVE_ALL)
				|| (dodge && (reactions.count(victim) || (!victim->can_see_invisible() && attacker->get_flag(Obj_flags::invisible))))) {
				return;
			}
			reactions.insert_or_assign(victim, Reaction{victim->weak_from_this(), attacker->get_center_tile(),
					victim->get_center_tile(), window()->get_tqueue()->active_ticks(), dodge, {}});
		}

		void update_reactions() {
			if (reactions.empty()) {
				return;
			}
			const auto now = window()->get_tqueue()->active_ticks();
			for (auto it = reactions.begin(); it != reactions.end();) {
				auto&      r = it->second;
				const auto actor = r.actor.lock();
				if (!actor || !living(actor->as_actor())) {
					it = reactions.erase(it);
					continue;
				}
				const auto next = actor_space::reaction(r.from, r.to, r.dodge, now - r.start);
				if (r.offset.x != next.x || r.offset.y != next.y) {
					window()->add_dirty(actor.get());
					r.offset = next;
					window()->add_dirty(actor.get());
				}
				if (!next.x && !next.y) {
					it = reactions.erase(it);
				} else {
					++it;
				}
			}
		}

		int footprint(Actor* actor) {
			const Shape_info& info  = actor->get_info();
			const int         frame = actor->get_framenum();
			return info.get_3d_xtiles(frame) * info.get_3d_ytiles(frame);
		}

		bool heavy_blow(Actor* target, int damage) {
			return damage >= std::max(4, target->get_property(Actor::strength) / 4);
		}

		// Staggered by a heavy blow at close quarters: it loses some gauge,
		// and is knocked back a tile if there's room and the one striking
		// is at least its size.
		void stagger(Actor* target, Actor* attacker, unsigned int extra) {
			Game_window* gw = window();
			if (!target->can_act() || target->get_flag(Obj_flags::asleep) || target->get_flag(Obj_flags::paralyzed)
				|| target->is_knocked_out()) {
				return;
			}
			if (auto* combat = dynamic_cast<Combat_schedule*>(target->get_schedule())) {
				if (!combat->stagger(15 + extra)) {
					return;
				}
			}
			if (footprint(target) > footprint(attacker) || (gw->get_moving_barge() && is_party(target))) {
				return;
			}
			const Tile_coord from = target->get_tile();
			const auto       by   = attacker->get_center_tile();
			const auto       here = target->get_center_tile();
			const int dx = std::clamp(Tile_coord::delta(by.tx, here.tx), -1, 1);
			const int dy = std::clamp(Tile_coord::delta(by.ty, here.ty), -1, 1);
			if (!dx && !dy) {
				return;
			}
			Tile_coord to = from + Tile_coord(dx, dy, 0);
			if (target->is_blocked(to) || std::abs(to.tz - from.tz) > 1 || actor_space::blocked(target, to)) {
				return;
			}
			actor_space::displace(target, to, 170);
			target->change_frame(target->get_dir_framenum(target->get_facing_direction(attacker), Actor::standing));
		}
	}    // namespace

	void struck(Actor* target, Game_object* attacker, int damage, int type, int old_hp, int new_hp) {
		if (!target || !attacker || damage <= 0) {
			return;    // (Poison, hunger, a fire underfoot: no blow struck.)
		}
		const Monster_info* minf = target->get_info().get_monster_info_safe();
		int                 kind;
		switch (type) {
		case Weapon_data::normal_damage:
			kind = minf->cant_bleed() ? Impact::bone : Impact::blood;
			break;
		case Weapon_data::fire_damage:
			kind = Impact::fire;
			break;
		case Weapon_data::lightning_damage:
			kind = Impact::shock;
			break;
		default:
			kind = Impact::magic;
			break;
		}
		const bool kill    = new_hp <= 0 && old_hp > 0;
		const bool heavy   = kill || heavy_blow(target, damage);
		Game_render::note_impact(target, kind, attacker, heavy);
		if (heavy && type == Weapon_data::normal_damage && on_screen(target)
			&& !(kill && target->get_flag(Obj_flags::tournament))) {
			Relit_sounds::heavy_hit(target, kind == Impact::bone);
		}
		Game_window* gw  = window();
		Actor*       att = attacker->as_actor();
		if (!heavy && type == Weapon_data::normal_damage && att && !gw->main_actor_dont_move()) {
			react(target, attacker, false);
		}
		if (!heavy || !on_screen(target) || gw->main_actor_dont_move()) {
			return;
		}
		reactions.erase(target);
	}

	// The global clock must keep running through spells, missiles and
	// area damage. Only a confirmed close strike gets a brief accent.
	void melee_contact(Actor* target, Actor* attacker, int hp_before) {
		if (!st.settings.hit_stop || hp_before <= 0 || !attacker || (!is_party(target) && !is_party(attacker))
			|| window()->main_actor_dont_move()) {
			return;
		}
		const int hp = target->get_property(Actor::health);
		const bool down = hp <= 0 || target->is_dead();
		if ((!down && !heavy_blow(target, hp_before - hp)) || !on_screen(target->is_dead() ? attacker : target)) {
			return;
		}
		const uint32 now = SDL_GetTicks();
		if (last_stop && now - last_stop < 450) {
			return;
		}
		last_stop = now;
		Game::hit_stop(down ? 40 : 30);
		if (!down) {
			shaking = weak_from_obj(target);
			shake_until = now + 90;
			window()->add_dirty(target);
		}
	}

	// Only the melee resolver calls this. The attacker may have switched
	// weapons by the time a projectile hits, even at point blank range.
	bool melee_stagger(Actor* target, Actor* attacker, int hp_before, unsigned int extra) {
		const int hp = target->get_property(Actor::health);
		if (!attacker || !enabled() || !st.settings.stagger || hp <= 0 || !heavy_blow(target, hp_before - hp)
			|| !on_screen(target) || window()->main_actor_dont_move() || attacker->get_map() != target->get_map()
			|| attacker->distance(target) > 2) {
			return false;
		}
		stagger(target, attacker, extra);
		return true;
	}

	void glanced(Actor* target, Game_object* attacker) {
		if (target) {
			Game_render::note_impact(target, Impact::glance, attacker, false);
		}
	}

	void fallen(Actor* actor) {
		if (actor && on_screen(actor)) {
			// (As the body lands, once it has gone down; a big one lands
			// harder.)
			Game_render::note_impact(actor, Impact::thud, nullptr, footprint(actor) > 1, 350);
		}
	}

	void dodged(Actor* target, Game_object* attacker) {
		if (attacker && attacker->as_actor() && !window()->main_actor_dont_move()) {
			react(target, attacker, true);
		}
	}

	void apply_reaction(const Game_object* obj, uint32 now, int& x, int& y) {
		if (shake_until && int(shake_until - now) > 0 && obj == shaking.lock().get()) {
			x += (now / 35) % 2 ? 1 : -1;
		} else if (!reactions.empty()) {
			const auto it = reactions.find(obj);
			if (it != reactions.end() && !it->second.actor.expired()) {
				x += it->second.offset.x;
				y += it->second.offset.y;
			}
		}
	}

	void paused_changed(bool now_paused) {
		if (!enabled()) {
			return;
		}
		Game_window* gw = window();
		Relit_sounds::play(now_paused ? "pause" : "resume", 150);
		if (now_paused) {
			if (!can_take_orders(selected())) {
				Actor* who = nullptr;
				for (Actor* member : party_members()) {
					if (can_take_orders(member)) {
						who = member;
						break;
					}
				}
				st.selected = weak_from_obj(who);
			}
			if (st.reason.empty()) {
				st.reason = "Paused";
			}
			if (!st.gump) {
				st.gump = new CombatOrder_gump();
				gw->get_gump_man()->add_gump(st.gump);
			}
			st.gump->set_actor(selected());
		} else {
			if (st.gump) {
				gw->get_gump_man()->close_gump(st.gump);    // Deletes it; gump_closed() clears the pointer.
				st.gump = nullptr;
			}
			// The player could already give all idle manual members orders
			// during this pause. Don't immediately ask again on resume.
			for (Actor* member : party_members()) {
				if (member->get_attack_mode() == Actor::manual && !member->get_target()
					&& !member->get_combat_order().active() && can_take_orders(member)) {
					member->get_combat_order().prompted = true;
				}
			}
			if (st.message == st.reason) {
				st.message.clear();
			}
			st.reason.clear();
			st.targeting = Targeting::none;
		}
		Mouse::mouse()->set_speed_cursor();
		dirty();
	}

	void combat_toggled(bool in_combat) {
		st.reported_deaths.clear();
		st.last_trigger = -1;
		st.quiet_since = 0;
		if (in_combat) {
			st.left_combat = 0;
			return;
		}
		clear_orders();
		st.engaged     = false;
		st.last_kill   = 0;
		st.left_combat = Game::get_ticks();
		set_slow(false);
		st.selected.reset();
		st.targeting = Targeting::none;
	}

	void tick(uint32 now) {
		update_reactions();
		if (shake_until) {    // (A victim shaking in a hit-stop.)
			const auto victim = shaking.lock();
			if (victim && !victim->is_pos_invalid()) {
				window()->add_dirty(victim.get());
			}
			if (!victim || int(SDL_GetTicks() - shake_until) >= 0) {
				shake_until = 0;
				shaking.reset();
			}
		}
		if (st.resume_pending) {
			st.resume_pending = false;
			Combat::resume();
		}
		if (!enabled()) {
			if (st.slow) {
				set_slow(false);
			}
			return;
		}
		if (now - st.scan_time < 300) {
			return;
		}
		st.scan_time = now;
		Game_window* gw = window();
		// Victory can also be a rout with no kills. Start the grace period
		// when the last threat leaves, never while merely drawing weapons.
		const bool engaged = enemies_engaged();
		if ((st.engaged || st.last_kill) && gw->in_combat() && !Combat::is_paused()) {
			const auto active = gw->get_tqueue()->active_ticks();
			if (engaged || foes_fighting(24)) {
				st.quiet_since = 0;
			} else if (!st.quiet_since) {
				st.quiet_since = active;
			} else if (active - st.quiet_since >= 1200 && !gw->main_actor_dont_move() && !gw->get_usecode()->in_usecode()
					   && !gw->get_gump_man()->modal_gump_mode()) {
				gw->toggle_combat();
				st.left_combat = 0;    // A new foe engages at once.
				return;
			}
		}
		if (engaged) {
			enemy_sighted(window()->get_main_actor());
		} else if (st.engaged && now - st.last_enemy > 8000) {
			st.engaged = false;
			for (Actor* member : party_members()) {
				member->get_combat_order().prompted = false;
			}
			if (st.slow && !Combat::is_paused()) {
				set_slow(false);
			}
		}
		if (!window()->in_combat()) {
			st.engaged = false;
			if (st.slow) {
				set_slow(false);
			}
		}
	}

	void reset() {
		st.reported_deaths.clear();
		st.last_trigger = -1;
		reactions.clear();
		shaking.reset();
		shake_until = last_stop = 0;
		st.quiet_since = 0;
		st.gump = nullptr;    // The gump manager deletes all gumps.
		st.selected.reset();
		st.targeting = Targeting::none;
		st.reason.clear();
		st.message.clear();
		st.engaged   = false;
		st.last_kill = 0;
		st.slow      = false;
		st.resume_pending = false;
		st.pending.clear();
		Game::set_time_scale(1.0f);
		floating_results.clear();
		hd_stamp = 0;
	}

	void gump_closed(CombatOrder_gump* gump) {
		if (st.gump == gump) {
			st.gump = nullptr;
		}
		if (st.gump_moved && config) {    // The spot outlives the game.
			st.gump_moved = false;
			config->set("config/gameplay/combat/tactical/gump_x", st.gump_x, false);
			config->set("config/gameplay/combat/tactical/gump_y", st.gump_y, true);
		}
	}

	namespace {
		std::vector<Actor*> combatants() {
			auto* gw     = window();
			auto  actors = party_members();
			const int radius = std::max(24, std::max(gw->get_width(), gw->get_height()) / (2 * c_tilesize) + 4);
			for (Actor* foe : enemies_near(radius)) {
				if (gw->get_game_rect().intersects(gw->get_shape_rect(foe))) {
					actors.push_back(foe);
				}
			}
			return actors;
		}

		std::vector<Hud_rect> actor_boxes(const Hud_layout& l, const std::vector<Actor*>& actors) {
			auto*                 gw = window();
			std::vector<Hud_rect> boxes;
			for (Actor* actor : actors) {
				const auto r = gw->get_shape_rect(actor);
				if (!gw->get_game_rect().intersects(r)) {
					continue;
				}
				const auto [left, top]     = l.world(r.x, r.y);
				const auto [right, bottom] = l.world(r.x + r.w, r.y + r.h);
				boxes.push_back({left, top, right - left, bottom - top});
			}
			return boxes;
		}

		struct Combat_label {
			Actor*      actor;
			int         x, y;
			bool        party;
			int         health, maximum;
			std::string caption, line;
			Hud_rect    box;
		};

		// The panel and the overlay must agree on where stacked labels end up.
		std::vector<Combat_label> layout_labels(const Hud_layout& l, const std::vector<Actor*>& labelled, Actor* shooter) {
			auto* gw = window();
			auto  px = [&](float value) {
				return l.px(value);
			};
			auto occupied = actor_boxes(l, labelled);
			if (st.gump) {
				occupied.push_back(l.gump_box(st.gump->get_rect()));
			}
			std::vector<Combat_label> labels;
			for (Actor* actor : labelled) {
				const auto rect   = gw->get_shape_rect(actor);
				auto [x, y] = l.world(rect.x + rect.w / 2, rect.y);
				// A retreating foe may shout as the player pauses. Leave the
				// overhead text its own row at the current text-effect scale.
				if (gw->get_effects()->has_text_effect(actor)) {
					const int height = 8 + Shape_manager::get_instance()->get_text_height(0);
					const float scale = gw->get_win()->get_ui_scale_factor(Image_window::UiLayerTextEffects);
					y = std::max(l.top, y - int(std::ceil(height * scale * l.ratio_y)));
				}
				if (x < l.left || x >= l.right || y < l.top || y >= l.bottom) {
					continue;
				}
				const bool  party   = is_party(actor);
				const int   health  = actor->get_property(Actor::health);
				const int   maximum = std::max(1, actor->get_property(Actor::strength));
				std::string line    = party ? order_text(actor) : "";
				if (!party && shooter) {
					line = attack_hint(shooter, actor);
				}
				if (actor->get_flag(Obj_flags::asleep)) {
					line = "asleep";
				} else if (actor->get_flag(Obj_flags::paralyzed)) {
					line = "paralysed";
				}
				std::string caption = actor->get_name() + "  " + std::to_string(std::max(0, health));
				if (!party && fleeing_enemy(actor)) {
					caption += "  Fleeing";
				}
				const int         width   = std::clamp(
						std::max(Hd_text::width(caption, px(13), Hd_text::bold), Hd_text::width(line, px(11))) + px(18), px(84),
						px(180));
				const int height = px(line.empty() ? 30 : 42);
				// Prefer a short leader above the sprite. In a crowd try the
				// neighbouring columns before piling labels against the top.
				const int gap = px(4), base = y - height - px(8);
				const int xmin = l.left + gap, xmax = std::max(xmin, l.right - width - gap);
				const int ymin = l.top + gap;
				Hud_rect  label{std::clamp(x - width / 2, xmin, xmax), std::max(ymin, base), width, height};
				int       best = l.width + l.height;
				for (int offset : {0, -1, 1, -2, 2}) {
					Hud_rect test{
							std::clamp(x - width / 2 + offset * (width / 2 + gap), xmin, xmax), std::max(ymin, base), width,
							height};
					while (test.y >= ymin) {
						const int start = test.y;
						for (const auto& old : occupied) {
							if (test.overlaps(old, gap)) {
								test.y = old.y - height - gap;
							}
						}
						if (test.y == start) {
							break;
						}
					}
					const int cost = std::abs(test.x + width / 2 - x) + std::abs(base - test.y);
					if (test.y >= ymin && cost < best) {
						label = test;
						best  = cost;
						if (!cost) {
							break;
						}
					}
				}
				occupied.push_back(label);
				labels.push_back({actor, x, y, party, health, maximum, caption, line, label});
			}
			return labels;
		}
	}    // namespace

	void gump_position(int& x, int& y, int w, int h) {
		// Only run on opening. Never chase the cursor or move a panel that
		// the player is using, and never save an automatic position.
		auto*                 gw         = window();
		auto*                 win        = gw->get_win();
		const auto            l          = hud_layout();
		const auto            panel_size = l.gump_box({0, 0, w, h});
		const auto            actors     = combatants();
		const auto            action     = actor_boxes(l, actors);
		std::vector<Hud_rect> overlays;
		if (Hd_text::available()) {
			for (const auto& label : layout_labels(l, actors, attacker_for_info())) {
				overlays.push_back(label.box);
			}
		}
		// Leave room for the clock and the actual rendered party/shortcut
		// bars, including the split portrait columns.
		overlays.push_back({l.right - l.px(120), l.top, l.px(120), l.px(60)});
		for (Gump* g : *gw->get_gump_man()) {
			if (!g || !g->is_persistent()) {
				continue;
			}
			auto reserve = [&](int layer, const TileRect& bounds) {
				int x0, y0, x1, y1;
				if (layer >= 0 && win->layer_is_visible(layer) && win->layer_to_screen(layer, 0, 0, x0, y0)
					&& win->layer_to_screen(layer, bounds.w, bounds.h, x1, y1)) {
					overlays.push_back(
							{int(x0 * l.ratio_x), int(y0 * l.ratio_y), int((x1 - x0) * l.ratio_x), int((y1 - y0) * l.ratio_y)});
				}
			};
			reserve(g->render_layer, g->layer_bounds);
			reserve(g->render_layer2, g->layer_bounds2);
		}

		// Search all four edges. First avoid covering any actor, then
		// minimise the area obscured and maximise clearance from the fight.
		const int                      pad = l.px(12);
		const int                      dx = panel_size.w / 2 + pad, dy = panel_size.h / 2 + pad;
		const int                      left   = std::min(l.left + dx, (l.left + l.right) / 2);
		const int                      right  = std::max(l.right - dx, left);
		const int                      top    = std::min(l.top + dy, (l.top + l.bottom) / 2);
		const int                      bottom = std::max(l.bottom - dy, top);
		std::tuple<int, int, int, int> best{int(action.size()) + 1, 0, 0, 0};
		auto                           consider = [&](int gx, int gy, bool saved = false) {
			const auto [cx, cy] = l.screen(gx + w / 2, gy + h / 2);
			const Hud_rect box{cx - panel_size.w / 2, cy - panel_size.h / 2, panel_size.w, panel_size.h};
			int            covered = 0, area = 0, ui_area = 0, clearance = std::max(l.width, l.height);
			auto           gap = [&](const Hud_rect& rect, bool actor) {
				const int sx = std::max(rect.x, box.x) - std::min(rect.x + rect.w, box.x + box.w);
				const int sy = std::max(rect.y, box.y) - std::min(rect.y + rect.h, box.y + box.h);
				if (actor) {
					if (sx < 0 && sy < 0) {
						++covered;
						area += sx * sy;
					}
					clearance = std::min(clearance, std::max(sx, sy));
				} else {
					ui_area += std::max(0, pad - sx) * std::max(0, pad - sy);
				}
			};
			for (const auto& r : action) {
				gap(r, true);
			}
			for (const auto& r : overlays) {
				gap(r, false);
			}
			if (saved
				&& (clearance < l.px(48) || ui_area || box.x < l.left || box.y < l.top || box.x + box.w > l.right
					|| box.y + box.h > l.bottom)) {
				return false;
			}
			const auto score = std::make_tuple(covered, area, ui_area, -clearance);
			if (score < best) {
				best = score;
				x    = gx;
				y    = gy;
			}
			return true;
		};
		// With small UI scaling the unscaled origin can be negative even
		// though the rendered panel is fully visible.
		if ((st.gump_x != -1 || st.gump_y != -1) && consider(st.gump_x, st.gump_y, true)) {
			return;
		}

		auto origin = [&](int sx, int sy) {
			int gx, gy;
			win->canvas_to_game(int(std::lround(sx / l.ratio_x)), int(std::lround(sy / l.ratio_y)), false, gx, gy);
			return std::pair<int, int>{gx - w / 2, gy - h / 2};
		};
		const auto [x0, y0] = origin(left, top);
		const auto [x1, y1] = origin(right, bottom);
		for (int gx = x1; gx >= x0; --gx) {
			consider(gx, y1);
			consider(gx, y0);
		}
		for (int gy = y1; gy >= y0; --gy) {
			consider(x1, gy);
			consider(x0, gy);
		}
	}

	void gump_moved(int x, int y) {
		if (x == st.gump_x && y == st.gump_y) {
			return;
		}
		st.gump_x     = x;
		st.gump_y     = y;
		st.gump_moved = true;
	}

	/*
	 *  Selection and orders.
	 */

	Actor* selected() {
		auto object = st.selected.lock();
		Actor* actor = object ? object->as_actor() : nullptr;
		return living(actor) ? actor : nullptr;
	}

	void select(Actor* actor) {
		st.selected  = weak_from_obj(actor);
		st.targeting = Targeting::none;
		if (st.gump) {
			st.gump->set_actor(actor);
		}
		dirty();
	}

	void select_next(int direction) {
		const std::vector<Actor*> members = party_members();
		if (members.empty()) {
			return;
		}
		Actor* current = selected();
		int    index   = -1;
		for (size_t i = 0; i < members.size(); ++i) {
			if (members[i] == current) {
				index = int(i);
			}
		}
		const int count = int(members.size());
		index           = ((index < 0 ? (direction > 0 ? -1 : 0) : index) + direction + count) % count;
		select(members[index]);
	}

	Actor* attacker_for_info() {
		Actor* who = paused() ? selected() : nullptr;
		return who ? who : window()->get_main_actor();
	}

	Targeting targeting() {
		return st.targeting;
	}

	void begin_targeting(Targeting what) {
		Actor* who = selected();
		if (!can_take_orders(who)) {
			message(who ? who->get_name() + " cannot act" : "Nobody selected");
			return;
		}
		st.targeting = what;
		message(what == Targeting::attack ? "Click the enemy " + who->get_name() + " should attack"
										  : "Click where " + who->get_name() + " should go");
		Mouse::mouse()->set_speed_cursor();
		dirty();
	}

	bool give_order(Actor* actor, int kind, Game_object* target, const Tile_coord& tile) {
		if (!actor || !is_party(actor)) {
			return false;
		}
		if (kind != Combat_order::none && !can_take_orders(actor)) {
			message(actor->get_name() + " cannot act");
			return false;
		}
		Game_window*  gw    = window();
		Combat_order& order = actor->get_combat_order();
		if (kind == Combat_order::attack) {
			Actor* foe = target ? target->as_actor() : nullptr;
			if (!target || (foe && (is_party(foe) || foe->is_dead())) || target->get_info().is_body_shape()
				|| target->get_map() != gw->get_map() || (target->get_flag(Obj_flags::invisible) && !actor->can_see_invisible())) {
				Mouse::mouse()->flash_shape(Mouse::redx);
				return false;
			}
		}
		// Repeated clicks must not cancel an attack already paid for.
		const bool repeat = order.active() && order.kind == kind && actor->get_schedule_type() == Schedule::combat
							&& (kind != Combat_order::attack || order.target.lock().get() == target)
							&& (kind != Combat_order::move || order.tile == tile);
		if (repeat) {
			st.targeting = Targeting::none;
			message(actor->get_name() + " keeps the current order");
			Mouse::mouse()->set_speed_cursor();
			return true;
		}
		// Plan before replacing the order. A failed Move must leave both
		// the previous order and the action in progress intact.
		std::unique_ptr<Path_walking_actor_action> route;
		if (kind == Combat_order::move) {
			route = std::make_unique<Path_walking_actor_action>();
			if (!route->walk_to_tile(actor, actor->get_tile(), tile, 1)) {
				Mouse::mouse()->flash_shape(Mouse::blocked);
				message("No way there");
				return false;
			}
		}
		order.clear();
		order.prompted = false;
		order.kind     = static_cast<Combat_order::Kind>(kind);
		if (kind == Combat_order::attack) {
			order.target = weak_from_obj(target);
		} else if (kind == Combat_order::move) {
			order.tile = tile;
		}
		if (actor->get_schedule_type() != Schedule::combat) {
			actor->set_schedule_type(Schedule::combat);
		}
		if (auto* combat = dynamic_cast<Combat_schedule*>(actor->get_schedule())) {
			combat->order_changed();
		}
		switch (kind) {
		case Combat_order::attack:
			actor->set_target(target);
			message(actor->get_name() + " will attack " + target->get_name());
			break;
		case Combat_order::move:
			actor->set_target(nullptr);
			actor->set_action(route.release());
			actor->start(gw->get_std_delay(), 0);
			order.tries = 1;
			message(actor->get_name() + " will move there");
			break;
		case Combat_order::hold:
			actor->set_target(nullptr);
			message(actor->get_name() + " holds position");
			break;
		case Combat_order::defend:
			actor->set_target(nullptr);
			message(actor->get_name() + " defends");
			break;
		case Combat_order::retreat:
			actor->set_target(nullptr);
			message(actor->get_name() + " retreats");
			break;
		default:
			message(actor->get_name() + " acts on their own");
			break;
		}
		st.targeting = Targeting::none;
		if (st.gump) {
			st.gump->update_gump();
		}
		Mouse::mouse()->set_speed_cursor();
		dirty();
		return true;
	}

	std::string order_text(const Actor* actor) {
		if (!actor) {
			return "";
		}
		const Combat_order& order = actor->get_combat_order();
		switch (order.kind) {
		case Combat_order::attack: {
			auto target = order.target.lock();
			return "Attack " + (target ? target->get_name() : std::string("target"));
		}
		case Combat_order::move:
			return "Move";
		case Combat_order::hold:
			return "Hold";
		case Combat_order::defend:
			return "Defend";
		case Combat_order::retreat:
			return "Retreat";
		default: {
			static const char* const tactics[]
					= {"nearest", "weakest", "strongest", "berserk", "protect", "defend", "flank", "flee", "random", "manual"};
			const int mode = actor->get_attack_mode();
			return mode >= 0 && mode < 10 ? std::string("tactic: ") + tactics[mode] : "";
		}
		}
	}

	void open_inventory(Actor* actor) {
		if (!actor) {
			return;
		}
		actor->show_inventory();
	}

	void open_spellbook(Actor* actor) {
		if (!actor) {
			return;
		}
		for (const int spot : {lhand, rhand}) {
			Game_object* obj = actor->get_readied(spot);
			if (obj && obj->get_info().get_shape_class() == Shape_info::spellbook) {
				obj->activate();
				return;
			}
		}
		message(actor->get_name() + " has no spellbook in hand");
	}

	void resume() {
		if (Combat::is_paused()) {
			st.resume_pending = true;    // From the main loop: a gump button may be calling.
		}
	}

	void message(const std::string& text) {
		st.message      = text;
		st.message_time = SDL_GetTicks();
		if (!Hd_text::available() && !text.empty()) {
			window()->get_effects()->center_text(text.c_str());
		}
		dirty();
	}

	/*
	 *  Input while paused.
	 */

	bool handle_click(int x, int y, int button, bool down) {
		if (!paused()) {
			return false;
		}
		Game_window* gw = window();
		// Gumps keep their clicks, and a press on a gump (dragging it, or
		// a button) keeps its release, wherever the mouse is let go.
		if (gw->get_gump_man()->find_gump(x, y) || gw->is_dragging()) {
			if (down) {
				st.world_press = false;
			}
			return false;
		}
		if (down) {
			st.world_press = true;
			return true;    // Act on the release.
		}
		if (!st.world_press) {
			return false;
		}
		st.world_press = false;
		Game_object* object = gw->find_object(x, y);
		Actor*       actor  = object ? object->as_actor() : nullptr;
		if (button == 3) {    // Right: pick a member, or cancel targeting.
			if (st.targeting != Targeting::none) {
				st.targeting = Targeting::none;
				message("");
				Mouse::mouse()->set_speed_cursor();
			} else if (actor && is_party(actor)) {
				select(actor);
			}
			return true;
		}
		if (button != 1) {
			return true;
		}
		if (st.targeting == Targeting::none && actor && is_party(actor)) {
			select(actor);
			return true;
		}
		Actor* who = selected();
		if (!who) {
			Mouse::mouse()->flash_shape(Mouse::redx);
			return true;
		}
		const bool enemy_clicked = actor && !is_party(actor) && !actor->is_dead();
		if (st.targeting != Targeting::move && enemy_clicked) {
			give_order(who, Combat_order::attack, actor);
			return true;
		}
		if (st.targeting == Targeting::attack) {
			Mouse::mouse()->flash_shape(Mouse::redx);    // Wanted an enemy.
			return true;
		}
		// Walk there (within a tile).
		const int        lift = who->get_lift();
		int              tx, ty;
		gw->ground_tile_at(x, y, tx, ty, 4 * lift);
		const Tile_coord dest(tx, ty, lift);
		give_order(who, Combat_order::move, nullptr, dest);
		return true;
	}

	bool key(int keycode, bool down) {
		if (!down || !paused()) {
			return false;
		}
		Actor* who = selected();
		switch (keycode) {
		case SDLK_TAB:
			select_next((SDL_GetModState() & SDL_KMOD_SHIFT) ? -1 : 1);
			return true;
		case SDLK_1:
		case SDLK_2:
		case SDLK_3:
		case SDLK_4:
		case SDLK_5:
		case SDLK_6:
		case SDLK_7:
		case SDLK_8: {
			const std::vector<Actor*> members = party_members();
			const size_t              index   = size_t(keycode - SDLK_1);
			if (index < members.size()) {
				select(members[index]);
			}
			return true;
		}
		case SDLK_A:
			begin_targeting(Targeting::attack);
			return true;
		case SDLK_M:
			begin_targeting(Targeting::move);
			return true;
		case SDLK_H:
			give_order(who, Combat_order::hold);
			return true;
		case SDLK_D:
			give_order(who, Combat_order::defend);
			return true;
		case SDLK_U:
			open_inventory(who);
			return true;
		case SDLK_B:
			open_spellbook(who);
			return true;
		case SDLK_R:
			give_order(who, Combat_order::retreat);
			return true;
		case SDLK_X:
			give_order(who, Combat_order::none);
			return true;
		case SDLK_ESCAPE:
			if (st.targeting != Targeting::none) {
				st.targeting = Targeting::none;
				message("");
				Mouse::mouse()->set_speed_cursor();
				return true;
			}
			return false;
		default:
			return false;
		}
	}

	/*
	 *  Slow motion.
	 */

	bool slow() {
		return st.slow;
	}

	void toggle_slow() {
		set_slow(!st.slow);
	}

	/*
	 *  Rules.
	 */

	static int preview_attack(Actor* attacker, Actor* target, const char*& verb) {
		if (!attacker || !target || attacker == target) {
			return -1;
		}
		int                points;
		int                weapon_shape;
		Game_object*       weapon;
		const Weapon_info* winf = attacker->get_weapon(points, weapon_shape, weapon);
		auto* book = !winf && attacker->get_schedule_type() != Schedule::duel ? Spellbook_object::readied_attack(attacker, false) : nullptr;
		if (book && !book->can_do_spell(attacker)) {
			verb = book->unavailable_reason(attacker);
			return -6;
		}
		const bool casting = book != nullptr;
		const Combat_range range(attacker, weapon_shape, winf, casting);
		const int          dist   = attacker->distance(target);
		const bool         ranged = range.ranged(dist);
		if (!range.in_range(attacker, target, dist)) {
			return -2;
		}
		// Use the same quantity and charge checks as an actual shot.
		// Looking in the pack must never equip or consume anything.
		const Ammo_info* ainf = weapon_shape >= 0 ? ShapeID::get_info(weapon_shape).get_ammo_info() : nullptr;
		if (winf) {
			Game_object* ammo   = nullptr;
			const int    family = winf->get_ammo_consumed();
			const int    need
					= attacker->get_weapon_ammo(weapon_shape, family, winf->get_projectile(), ranged, &ammo, ranged && family >= 0);
			if (need && !ammo) {
				return -4;
			}
			if (need && family >= 0) {
				ainf = ammo->get_info().get_ammo_info();
			}
			if (winf->get_uses() == Weapon_info::poor_thrown || winf->get_uses() == Weapon_info::good_thrown) {
				verb = ranged ? "Throw" : "Melee";
			}
		}
		if (!(ranged && ainf && ainf->no_blocking()) && !range.clear(attacker, target, dist)) {
			return -3;
		}
		if (casting) {
			return -5;    // The spell script determines the outcome.
		}
		if ((winf && winf->autohits()) || (ainf && ainf->autohits())) {
			return 100;
		}
		// As Combat_schedule::attack_target() and Actor::try_to_hit() figure it.
		const bool trg_party = is_party(target);
		const bool att_party = is_party(attacker);
		int        attval    = attacker->get_effective_prop(static_cast<int>(Actor::combat)) + (winf && winf->lucky() ? 3 : 0);
		const int  bias      = trg_party ? Combat::difficulty : (att_party ? -Combat::difficulty : 0);
		attval += 2 * bias;
		if (ainf && ainf->lucky()) {
			attval += 3;
		}
		if (ranged) {
			attval += 6;
			if (winf && winf->get_uses() == Weapon_info::poor_thrown) {
				attval -= dist;
			} else if (winf && winf->get_uses() == Weapon_info::good_thrown) {
				attval -= dist / 2;
			}
		} else {
			attval += attack_bonus(attacker, target);
		}
		const int defval = target->get_effective_prop(static_cast<int>(Actor::combat))
						   + (target->get_flag(Obj_flags::protection) ? 3 : 0) + defence_bonus(target);
		const int wins = std::clamp(16 + attval - defval, 1, 29);    // Of 30 rolls.
		return wins * 100 / 30;
	}

	int hit_chance(Actor* attacker, Actor* target) {
		const char* verb = nullptr;
		return preview_attack(attacker, target, verb);
	}

	std::string attack_hint(Actor* attacker, Actor* target) {
		const char* verb   = nullptr;
		const int   chance = preview_attack(attacker, target, verb);
		switch (chance) {
		case -1:
			return {};
		case -2:
			return "Out of range";
		case -3:
			return "Blocked";
		case -4:
			return "No ammo";
		case -5:
			return "Cast spell";
		case -6:
			return attacker->get_name() + " " + verb;
		default:
			return verb ? std::string(verb) + " " + std::to_string(chance) + "%" : std::to_string(chance) + "% to hit";
		}
	}

	int defence_bonus(const Actor* actor) {
		if (!enabled() || !actor || !is_party(actor)) {
			return 0;
		}
		return actor->get_combat_order().kind == Combat_order::defend ? 3 : 0;
	}

	int attack_bonus(const Actor* attacker, Game_object* target) {
		if (!enabled() || !attacker || !target) {
			return 0;
		}
		Actor* victim = target->as_actor();
		if (!victim || victim->get_info().has_strange_movement()) {
			return 0;
		}
		// Where the attacker stands relative to the way the victim faces.
		const int facing = victim->get_dir_facing();
		const int toward = victim->get_direction(const_cast<Actor*>(attacker));
		return actor_space::angle_bonus(facing, toward);
	}

	unsigned int attack_cost(const Actor* actor, int weapon_shape) {
		constexpr unsigned int base = 30;
		if (!enabled() || !actor || weapon_shape < 0) {
			return base;
		}
		const Shape_info& info = ShapeID::get_info(weapon_shape);
		if (!info.get_weapon_info()) {
			return base;
		}
		if (info.get_ready_type() == both_hands) {
			return base + 6;    // Heavy, two-handed: a slower swing.
		}
		if (info.get_weight() <= 1) {
			return base - 4;    // A knife or a dagger: quick.
		}
		return base;
	}

	int gauge_percent(Actor* actor) {
		if (!enabled() || !actor || !window()->in_combat()) {
			return -1;
		}
		auto* combat = dynamic_cast<Combat_schedule*>(actor->get_schedule());
		if (!combat) {
			return -1;
		}
		const unsigned int cost = std::max(1u, combat->attack_cost());
		return int(std::min(combat->get_gauge(), cost) * 100 / cost);
	}

	/*
	 *  Drawing.
	 */

	void paint() {
		if (!paused()) {
			return;
		}
		Game_window*     gw       = window();
		Image_buffer8*   buffer   = gw->get_win()->get_ib8();
		const Gbuf_stamp previous = buffer->set_gstamp(Gbuf_stamp::constant(Gbuf::unlit_pixel));
		Actor*           who      = selected();
		if (who) {
			who->paint_outline(PROTECT_PIXEL);
			const Combat_order& order  = who->get_combat_order();
			Game_object*        target = order.kind == Combat_order::attack ? order.target.lock().get() : nullptr;
			if (target && target->get_map() == gw->get_map()) {
				target->paint_outline(HIT_PIXEL);
			}
		}
		if (st.targeting != Targeting::none) {
			Actor* hover = hovered_actor();
			if (hover && hover != who && st.targeting == Targeting::attack && !is_party(hover)) {
				hover->paint_outline(HIT_PIXEL);
			}
		}
		buffer->set_gstamp(previous);
	}

	bool paint_overlay() {
		const uint32 now = SDL_GetTicks();
		floating_results.erase(
				std::remove_if(
						floating_results.begin(), floating_results.end(),
						[now](const Floating_result& result) {
							return now - result.born >= 1600;
						}),
				floating_results.end());
		Game_window* gw   = window();
		const bool   show = enabled() && (paused() || gw->in_combat() || !floating_results.empty()) && !gw->main_actor_dont_move();
		if (!show) {
			if (hd_layer < 0) {
				return false;
			}
			gw->destroy_layer(hd_layer);
			hd_layer = -1;
			hd_stamp = 0;
			return true;
		}
		if (!Hd_text::available()) {
			return false;
		}
		auto*            win = gw->get_win();
		const Hud_layout l   = hud_layout();
		if (l.width <= 0 || l.height <= 0) {
			return false;
		}
		if (hd_layer >= 0 && (hd_width != l.width || hd_height != l.height)) {
			gw->destroy_layer(hd_layer);
			hd_layer = -1;
		}
		if (hd_layer < 0) {
			hd_width  = l.width;
			hd_height = l.height;
			hd_stamp  = 0;
			hd_layer  = gw->create_layer("Tactical combat overlay", l.width, l.height, 255, 1, (1 << 18) - 1);
			if (hd_layer < 0) {
				return false;
			}
			gw->layer_set_ui_kind(hd_layer, Image_window::UiLayerTextEffects);
		}
		// SDL applies its logical presentation transform once when compositing:
		// a physical-resolution source mapped over these logical bounds is 1:1.
		gw->layer_set_dest(hd_layer, 0, 0, l.logical_width, l.logical_height);

		const bool is_paused = paused();
		Actor*     who       = selected();
		Actor*     shooter   = attacker_for_info();
		Actor*     hover     = (st.settings.hover_info || is_paused) ? hovered_actor() : nullptr;
		const bool show_message = !st.message.empty() && (now - st.message_time < 2500 || (is_paused && st.message == st.reason));
		int        mouse_x, mouse_y;
		win->game_to_screen(Mouse::mouse()->get_mousex(), Mouse::mouse()->get_mousey(), false, mouse_x, mouse_y);
		mouse_x = int(std::lround(mouse_x * l.ratio_x));
		mouse_y = int(std::lround(mouse_y * l.ratio_y));

		const auto labelled = is_paused ? combatants() : std::vector<Actor*>{};
		// During live combat, mark a companion only when another actor
		// actually covers their torso. Follow the interpolated boot position.
		std::vector<std::pair<int, int>> obscured, fleeing;
		if (!is_paused && gw->in_combat() && !gw->get_gump_man()->gump_mode()) {
			Actor_vector nearby;
			gw->get_nearby_npcs(nearby);
			for (Actor* foe : nearby) {
				if (foe != hover && fleeing_enemy(foe)) {
					const auto r = gw->get_shape_rect(foe);
					if (gw->get_game_rect().intersects(r)) {
						fleeing.push_back(l.world(r.x + r.w / 2, r.y + r.h));
					}
				}
			}
			nearby.push_back(gw->get_main_actor());
			for (Actor* member : party_members()) {
				if (member->get_flag(Obj_flags::invisible) || member->is_knocked_out()) {
					continue;
				}
				int x, y;
				gw->get_shape_location(member, x, y);
				if (!gw->get_game_rect().has_world_point(x, y)) {
					continue;
				}
				// Test nearby sprites only, without picking through scenery.
				for (Actor* other : nearby) {
					if (other == member || !living(other) || other->get_flag(Obj_flags::invisible) || member->distance(other) > 4) {
						continue;
					}
					int ox, oy;
					gw->get_shape_location(other, ox, oy);
					const auto* shape = other->get_shape();
					if (shape && shape->has_point(x - 4 - ox, y - 10 - oy) && member->lt(*other) == 1) {
						obscured.push_back(l.world(x - 4, y + 1));
						break;
					}
				}
			}
		}

		// Upload again only when something shown changed.
		size_t stamp = std::hash<std::string>{}(st.reason + "|" + (show_message ? st.message : ""));
		auto   mix   = [&](size_t value) {
            stamp ^= value + 0x9e3779b9u + (stamp << 6) + (stamp >> 2);
		};
		// (Where the world's corners are: zoomed, everything over it moves.)
		const auto [zoom_left, zoom_top]     = l.world(0, 0);
		const auto [zoom_right, zoom_bottom] = l.world(gw->get_width(), gw->get_height());
		for (int value : {l.width, l.height, zoom_left, zoom_top, zoom_right, zoom_bottom, int(is_paused), int(st.targeting), int(st.slow), int(gw->in_combat()),
						  st.gump ? st.gump->get_x() : -1, st.gump ? st.gump->get_y() : -1,
						  who ? who->get_npc_num() : -1, hover ? hover->get_npc_num() : -1, hover ? mouse_x : 0,
						  hover ? mouse_y : 0}) {
			mix(size_t(value));
		}
		auto mix_actor = [&](Actor* actor) {
			const auto rect = gw->get_shape_rect(actor);
			mix(std::hash<std::string>{}(actor->get_name()));
			mix(std::hash<std::string>{}(order_text(actor)));
			if (shooter && !is_party(actor)) {
				mix(std::hash<std::string>{}(attack_hint(shooter, actor)));
			}
			for (int value :
				 {rect.x, rect.y, rect.w, rect.h, actor->get_property(Actor::health), actor->get_property(Actor::strength),
				  gauge_percent(actor), int(actor->get_flag(Obj_flags::asleep)), int(actor->get_flag(Obj_flags::paralyzed)),
				  int(actor->get_flag(Obj_flags::poisoned)), int(fleeing_enemy(actor))}) {
				mix(size_t(value));
			}
		};
		for (Actor* actor : labelled) {
			mix_actor(actor);
			mix(gw->get_effects()->has_text_effect(actor));
		}
		if (hover) {
			mix_actor(hover);
		}
		mix(obscured.size());
		for (const auto& [x, y] : obscured) {
			mix(x);
			mix(y);
		}
		mix(fleeing.size());
		for (const auto& [x, y] : fleeing) {
			mix(x);
			mix(y);
		}
		mix(floating_results.size());
		if (!floating_results.empty()) {
			mix(now / 33);
		}
		if (hd_stamp == stamp) {
			return false;
		}
		hd_stamp = stamp;
		uint32* pixels = win->layer_argb_buffer(hd_layer);
		if (!pixels) {
			return false;
		}
		Hd_text::Canvas canvas(pixels, l.width, l.height);
		canvas.clear();
		auto px = [&](float value) {
            return l.px(value);
		};
		auto text = [&](const std::string& value, int x, int y, int size, uint32 colour = ivory, Hd_text::Face face = Hd_text::body) {
			canvas.text(value, x, y, px(size), colour, face);
		};
		auto bar = [&](int x, int y, int w, int h, int value, int maximum, uint32 colour) {
			canvas.rect(x, y, w, h, 0xff2a3633);
			canvas.rect(x, y, w * std::clamp(value, 0, std::max(1, maximum)) / std::max(1, maximum), h, colour);
		};

		for (const auto& [x, y] : obscured) {
			const int radius = px(7);
			for (int dx = -radius; dx <= radius; ++dx) {
				const int top = y + (radius - std::abs(dx)) / 2;
				canvas.rect(x + dx, top, 1, px(5), 0xe020160e);
				canvas.rect(x + dx, top + px(1), 1, px(2), 0xfff6d891);
			}
		}
		// Keep the marker below the sprite, clear of rising damage numbers.
		if (!fleeing.empty()) {
			const int w = Hd_text::width("Fleeing", px(12), Hd_text::bold) + px(12);
			const int h = px(19);
			std::vector<Hud_rect> placed;
			for (const auto& [cx, bottom] : fleeing) {
				const int x = std::clamp(cx - w / 2, l.left, std::max(l.left, l.right - w));
				Hud_rect tag{x, bottom + px(3), w, h};
				for (const auto& other : placed) {
					if (tag.overlaps(other, px(1))) {
						tag.y = other.y + h + px(1);
					}
				}
				if (tag.y + h <= l.bottom) {
					canvas.rect(tag.x, tag.y, w, h, panel, px(4));
					text("Fleeing", tag.x + px(6), tag.y + px(2), 12, 0xffffda8c, Hd_text::bold);
					placed.push_back(tag);
				}
			}
		}
		const auto labels = layout_labels(l, labelled, shooter);
		for (const auto& info : labels) {
			const auto& box    = info.box;
			const int   anchor = std::clamp(info.x, box.x + px(5), box.x + box.w - px(5));
			const int   end    = box.y + box.h;
			const int   length = std::max(info.y - end, std::abs(info.x - anchor));
			for (int i = 0; i < length && info.y > end; ++i) {
				canvas.pixel(anchor + (info.x - anchor) * i / length, end + (info.y - end) * i / length, 0x99d8c8b0);
			}
		}
		for (const auto& [actor, x, y, party, health, maximum, caption, line, label] : labels) {
			const uint32 colour = actor == who ? 0xffffe480 : party ? ivory : red;
			const int    rim    = px(1);
			canvas.rect(label.x, label.y, label.w, label.h, actor == who ? gold : 0xda845b36, px(2));
			canvas.rect(label.x + rim, label.y + rim, label.w - 2 * rim, label.h - 2 * rim, actor == who ? 0xff382410 : 0xff20160e);

			text(Hd_text::fit(caption, px(13), label.w - px(12), Hd_text::bold), label.x + px(6), label.y + px(3), 13, colour,
				 Hd_text::bold);
			bar(label.x + px(6), label.y + px(21), label.w - px(12), px(2), health, maximum, party ? green : red);
			if (party) {
				const int gauge = gauge_percent(actor);
				if (gauge >= 0) {
					bar(label.x + px(6), label.y + px(25), label.w - px(12), px(2), gauge, 100, gauge >= 100 ? gold : 0xff8d7a4a);
				}
			}
			if (!line.empty()) {
				text(Hd_text::fit(line, px(11), label.w - px(12)), label.x + px(6), label.y + px(29), 11, 0xffd8c8b0);
			}
		}

		if (!is_paused && st.slow && !show_message) {
			const std::string tag = "SLOW MOTION  1/" + std::to_string(std::max(2, st.settings.slow_divisor));
			const int         w   = Hd_text::width(tag, px(11), Hd_text::bold) + px(16);
			const int         x   = (l.left + l.right - w) / 2;
			canvas.rect(x, l.top + px(10), w, px(22), panel, px(5));
			text(tag, x + px(8), l.top + px(15), 11, gold, Hd_text::bold);
		}
		if (show_message) {
			const auto line = Hd_text::fit(st.message, px(13), std::max(1, l.right - l.left - px(28)));
			const int w = Hd_text::width(line, px(13)) + px(20);
			const int x = (l.left + l.right - w) / 2;
			const int y = l.top + px(12);
			canvas.rect(x, y, w, px(24), panel, px(5));
			text(line, x + px(10), y + px(5), 13, ivory);
		}

		// What the mouse is over.
		if (hover && (gw->in_combat() || is_paused) && (hover != who || !is_paused)) {
			std::vector<std::string> lines;
			lines.push_back(hover->get_name() + (fleeing_enemy(hover) ? "  Fleeing" : ""));
			lines.push_back(
					std::to_string(std::max(0, hover->get_property(Actor::health))) + " / "
					+ std::to_string(hover->get_property(Actor::strength)) + " hp");
			if (is_party(hover)) {
				const int gauge = gauge_percent(hover);
				if (gauge >= 0) {
					lines.push_back(gauge >= 100 ? "ready to act" : "gauge " + std::to_string(gauge) + "%");
				}
				const std::string order = order_text(hover);
				if (!order.empty()) {
					lines.push_back(order);
				}
			} else if (shooter) {
				const auto hint = attack_hint(shooter, hover);
				if (!hint.empty()) {
					lines.push_back(shooter->get_name() + ": " + hint);
				}
			}
			int w = 0;
			for (size_t i = 0; i < lines.size(); ++i) {
				w = std::max(w, Hd_text::width(lines[i], px(i == 0 ? 13 : 12), i == 0 ? Hd_text::bold : Hd_text::body));
			}
			w += px(16);
			const int h = px(8) + px(16) + px(15) * int(lines.size() - 1);
			// Beside the mouse, kept off the command gump wherever it was put.
			int x = mouse_x + px(18);
			int y = mouse_y + px(18);
			if (x + w > l.right - px(4)) {
				x = mouse_x - w - px(10);
			}
			if (y + h > l.bottom - px(4)) {
				y = mouse_y - h - px(10);
			}
			if (st.gump) {
				const Hud_rect gump_box = l.gump_box(st.gump->get_rect());
				if (Hud_rect{x, y, w, h}.overlaps(gump_box, px(4))) {
					const int other_x = x > mouse_x ? mouse_x - w - px(10) : mouse_x + px(18);
					if (!Hud_rect{other_x, y, w, h}.overlaps(gump_box, px(4))) {
						x = other_x;
					} else {
						y = y > mouse_y ? mouse_y - h - px(10) : mouse_y + px(18);
					}
				}
			}
			canvas.rect(x, y, w, h, 0xe0111c1c, px(5));
			canvas.rect(x, y, px(2), h, is_party(hover) ? green : red);
			for (size_t i = 0; i < lines.size(); ++i) {
				text(lines[i], x + px(8), y + px(4) + (i ? px(16) + px(15) * int(i - 1) : 0), i == 0 ? 13 : 12,
					 i == 0 ? (is_party(hover) ? green : red) : ivory, i == 0 ? Hd_text::bold : Hd_text::body);
			}
		}

		// Rising damage and healing numbers.
		for (const auto& result : floating_results) {
			const float age  = (now - result.born) / 1600.0f;
			Tile_coord  tile = result.tile;
			if (auto object = result.actor.lock(); object && object->get_map() == gw->get_map()) {
				tile = object->get_tile();
			}
			const auto [x, y] = l.world(gw->tile_screen_x(tile.tx) + result.offset_x, gw->tile_screen_y(tile.ty) + result.offset_y);
			const int    size   = px(result.text.size() > 5 ? 18 : 28);
			const int    alpha  = int(255 * std::clamp((1.0f - age) / 0.35f, 0.0f, 1.0f));
			const uint32 colour = (result.colour & 0x00ffffffu) | (uint32(alpha) << 24);
			const int    width  = Hd_text::width(result.text, size, Hd_text::bold);
			const int    text_x = std::clamp(x - width / 2, px(8), std::max(px(8), l.width - width - px(8)));
			const int    text_y = std::max(l.top, y - px(22 + 42 * age));
			canvas.rect(text_x - px(6), text_y - px(2), width + px(12), size + px(8), (uint32(alpha * 90 / 100) << 24) | 0x0013201eu, px(5));
			canvas.text(result.text, text_x, text_y, size, colour, Hd_text::bold, true);
		}
		gw->layer_set_dirty(hd_layer);
		return true;
	}

	/*
	 *  Saving.
	 */

	// Attack orders have no destination. Reuse those five bytes so older
	// readers can still skip an unnumbered target and read the next record.
	constexpr uint8 monster_record = 0xfe;

	void write(ODataSource& out) {
		std::vector<Actor*> ordered;
		for (Actor* member : party_members()) {
			if (member->get_combat_order().active()) {
				ordered.push_back(member);
			}
		}
		out.write1(static_cast<uint8>(ordered.size()));
		for (Actor* member : ordered) {
			const Combat_order& order  = member->get_combat_order();
			Game_object*        target = order.target.lock().get();
			Actor*              foe    = target ? target->as_actor() : nullptr;
			out.write2(static_cast<uint16>(member->get_npc_num()));
			out.write1(order.kind);
			out.write2(foe ? static_cast<uint16>(foe->get_npc_num()) : 0xffff);
			if (order.kind == Combat_order::attack && foe && foe->get_npc_num() < 0 && !foe->is_dead()) {
				auto* monster = dynamic_cast<Monster_actor*>(foe);
				if (monster && monster->get_save_index() >= 0 && monster->get_save_index() < 0xffff) {
					out.write2(static_cast<uint16>(monster->get_save_index()));
					out.write2(static_cast<uint16>(monster->get_shapenum()));
					out.write1(monster_record);
					continue;
				}
			}
			out.write2(static_cast<uint16>(order.tile.tx));
			out.write2(static_cast<uint16>(order.tile.ty));
			out.write1(static_cast<uint8>(order.tile.tz));
		}
	}

	void read(IDataSource& in) {
		st.pending.clear();
		const int count = in.read1();
		if (!in.good()) {
			return;    // An older save.
		}
		for (int i = 0; i < count; ++i) {
			Pending_order p{};
			p.npc            = in.read2();
			p.kind           = in.read1();
			const int target = in.read2();
			p.target         = target == 0xffff ? -1 : target;
			p.tx             = in.read2();
			p.ty             = in.read2();
			p.tz             = in.read1();
			if (!in.good()) {
				st.pending.clear();
				return;
			}
			st.pending.push_back(p);
		}
	}

	void restore_orders() {
		Game_window* gw = window();
		for (const Pending_order& p : st.pending) {
			Actor* member = gw->get_npc(p.npc);
			if (!member || !is_party(member) || p.kind <= Combat_order::none || p.kind > Combat_order::retreat) {
				continue;
			}
			Combat_order& order = member->get_combat_order();
			order.clear();
			if (p.kind == Combat_order::attack) {
				Actor* foe = p.target >= 0 ? gw->get_npc(p.target) : nullptr;
				if (p.target < 0 && p.tz == monster_record) {
					for (auto* monster = Monster_actor::get_first_in_world(); monster; monster = monster->get_next_in_world()) {
						if (monster->get_save_index() == p.tx && monster->get_shapenum() == p.ty
							&& monster->get_map() == member->get_map()) {
							foe = monster;
							break;
						}
					}
				}
				if (!foe || foe->is_dead() || is_party(foe)) {
					continue;
				}
				order.target = foe->weak_from_this();
			} else if (p.kind == Combat_order::move) {
				order.tile = Tile_coord(p.tx, p.ty, p.tz);
			}
			order.kind = static_cast<Combat_order::Kind>(p.kind);
		}
		st.pending.clear();
	}

	void report(std::ostream& out) {
		out << "[tactical] mode " << (enabled() ? "tactical" : "other") << " combat " << window()->in_combat() << " paused "
			<< Combat::is_paused() << " engaged " << st.engaged << " last_kill " << st.last_kill << " slow " << st.slow << " selected "
			<< (selected() ? selected()->get_name() : "-") << " targeting " << int(st.targeting) << " reason '" << st.reason
			<< "' game_ticks " << Game::get_ticks() << " real_ticks " << SDL_GetTicks() << " hover "
			<< (hovered_actor() ? hovered_actor()->get_name() : "-") << " mouse " << Mouse::mouse()->get_mousex() << ' '
			<< Mouse::mouse()->get_mousey() << '\n';
		for (int i = 0; i < trigger_count; ++i) {
			out << "[tactical] trigger " << trigger_names[i] << " " << (st.settings.triggers[i] ? "on" : "off") << '\n';
		}
		for (Actor* member : party_members()) {
			const Tile_coord tile = member->get_tile();
			out << "[tactical] " << member->get_name() << " npc " << member->get_npc_num() << " hp "
				<< member->get_property(Actor::health) << "/" << member->get_property(Actor::strength) << " gauge "
				<< gauge_percent(member) << " pos " << tile.tx << " " << tile.ty << " " << tile.tz << " order '"
				<< order_text(member) << "' prompted " << member->get_combat_order().prompted << " target "
				<< (member->get_target() ? member->get_target()->get_name() : "-") << " sched " << member->get_schedule_type() << '\n';
		}
		for (Actor* foe : enemies_near(24)) {
			const Tile_coord tile = foe->get_tile();
			out << "[tactical] enemy " << foe->get_name() << " npc " << foe->get_npc_num() << " hp " << foe->get_property(Actor::health)
				<< " pos " << tile.tx << " " << tile.ty << " " << tile.tz << " target "
				<< (foe->get_target() ? foe->get_target()->get_name() : "-") << " hit% " << hit_chance(attacker_for_info(), foe) << '\n';
		}
		out << std::flush;
	}
}    // namespace Tactical
