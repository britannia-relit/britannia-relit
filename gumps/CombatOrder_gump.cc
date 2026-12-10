/*
 *  CombatOrder_gump.cc - Tactical combat: the command gump shown while
 *  combat is paused.
 *
 *  Copyright (C) 2026 Britannia Relit. Distributed under the GNU GPL, version 2
 *  or later, like Exult.
 */

#ifdef HAVE_CONFIG_H
#	include <config.h>
#endif

#include "CombatOrder_gump.h"

#include "Text_button.h"
#include "actors.h"
#include "font.h"
#include "gamewin.h"
#include "ibuf8.h"
#include "tactical.h"

using Order_button = CallbackTextButton<CombatOrder_gump>;

namespace {
	constexpr int gump_width  = 128;
	constexpr int column_x[2] = {4, 65};
	constexpr int button_w    = 59;
	constexpr int button_h    = 11;
	constexpr int first_row_y = 26;
	constexpr int row_h       = 13;
	constexpr int rows        = 5;
	constexpr int gump_height = first_row_y + rows * row_h + 2;
	// The procedural look of Exult's option gumps.
	constexpr uint8 border     = 0;
	constexpr uint8 background = 142;
	constexpr uint8 highlight  = 140;
	constexpr uint8 highlight2 = 138;
	constexpr uint8 shadow     = 144;
}    // namespace

CombatOrder_gump::CombatOrder_gump()
		: Gump(nullptr, 0, 0, -1, SF_GUMPS_VGA), font(fontManager.get_font("SMALL_BLACK_FONT")),
		  back(0, 0, gump_width, gump_height) {
	auto add = [&](int id, void (CombatOrder_gump::*fn)(), const char* name) {
		buttons[id] = std::make_unique<Order_button>(
				this, std::move(fn), name, column_x[id % 2], first_row_y + (id / 2) * row_h, button_w, button_h);
	};
	add(id_attack, &CombatOrder_gump::attack, "Attack");
	add(id_move, &CombatOrder_gump::move, "Move");
	add(id_hold, &CombatOrder_gump::hold, "Hold");
	add(id_defend, &CombatOrder_gump::defend, "Defend");
	add(id_item, &CombatOrder_gump::item, "Item");
	add(id_spell, &CombatOrder_gump::spell, "Spell");
	add(id_retreat, &CombatOrder_gump::retreat, "Retreat");
	add(id_clear, &CombatOrder_gump::clear, "Clear");
	add(id_slow, &CombatOrder_gump::slow, "Slow");
	add(id_resume, &CombatOrder_gump::resume, "Resume");
	// Where the player last put it, else the bottom right corner of the
	// game area, clear of the fight.
	x = gwin->get_width() - gump_width - 4;
	y = gwin->get_height() - gump_height - 4;
	Tactical::gump_position(x, y, gump_width, gump_height);
	set_actor(Tactical::selected());
}

CombatOrder_gump::~CombatOrder_gump() {
	Tactical::gump_closed(this);
	gwin->add_dirty(get_rect());
}

void CombatOrder_gump::set_pos(int newx, int newy) {
	Gump::set_pos(newx, newy);
	Tactical::gump_moved(x, y);
}

void CombatOrder_gump::set_actor(Actor* who) {
	actor = who;
	refresh_text();
	gwin->add_dirty(get_rect());
}

void CombatOrder_gump::refresh_text() {
	if (!actor) {
		title  = "Nobody selected";
		status = "Click a companion";
		return;
	}
	title = actor->get_name();
	while (!title.empty() && font->get_text_width(title.c_str()) > gump_width - 8) {
		title.pop_back();
	}
	std::string order = Tactical::order_text(actor);
	if (order.rfind("tactic: ", 0) == 0) {
		order = order.substr(8);    // Just the tactic's name here.
	}
	if (Tactical::targeting() == Tactical::Targeting::attack) {
		status = "Click enemy, Esc";
	} else if (Tactical::targeting() == Tactical::Targeting::move) {
		status = "Click spot, Esc";
	} else {
		status = std::to_string(actor->get_property(Actor::health)) + "/" + std::to_string(actor->get_property(Actor::strength))
				 + " hp  " + order;
	}
	while (!status.empty() && font->get_text_width(status.c_str()) > gump_width - 8) {
		status.pop_back();
	}
}

void CombatOrder_gump::update_gump() {
	const std::string old_title  = title;
	const std::string old_status = status;
	refresh_text();
	if (old_title != title || old_status != status) {
		gwin->add_dirty(get_rect());
	}
}

void CombatOrder_gump::paint() {
	Image_buffer8* ib = gwin->get_win()->get_ib8();
	TileRect       r  = get_rect();
	ib->draw_box(r.x, r.y, r.w, r.h, 1, 0xFF, border);
	ib->draw_beveled_box(r.x + 1, r.y + 1, r.w - 2, r.h - 2, 1, background, highlight, highlight2, shadow, shadow);
	font->paint_text(ib, title.c_str(), r.x + 4, r.y + 4);
	font->paint_text(ib, status.c_str(), r.x + 4, r.y + 14);
	for (auto& button : buttons) {
		if (button) {
			button->paint();
		}
	}
	gwin->set_painted();
}

Gump_button* CombatOrder_gump::on_button(int mx, int my) {
	for (auto& button : buttons) {
		if (button) {
			if (Gump_button* found = button->on_button(mx, my)) {
				return found;
			}
		}
	}
	return nullptr;
}

TileRect CombatOrder_gump::get_rect() const {
	TileRect r = back;
	r.x += x;
	r.y += y;
	return r;
}

bool CombatOrder_gump::has_point(int sx, int sy) const {
	return get_rect().has_point(sx, sy);
}

void CombatOrder_gump::attack() {
	Tactical::begin_targeting(Tactical::Targeting::attack);
}

void CombatOrder_gump::move() {
	Tactical::begin_targeting(Tactical::Targeting::move);
}

void CombatOrder_gump::hold() {
	Tactical::give_order(actor, Combat_order::hold);
}

void CombatOrder_gump::defend() {
	Tactical::give_order(actor, Combat_order::defend);
}

void CombatOrder_gump::item() {
	Tactical::open_inventory(actor);
}

void CombatOrder_gump::spell() {
	Tactical::open_spellbook(actor);
}

void CombatOrder_gump::retreat() {
	Tactical::give_order(actor, Combat_order::retreat);
}

void CombatOrder_gump::clear() {
	Tactical::give_order(actor, Combat_order::none);
}

void CombatOrder_gump::slow() {
	Tactical::toggle_slow();
}

void CombatOrder_gump::resume() {
	Tactical::resume();
}
