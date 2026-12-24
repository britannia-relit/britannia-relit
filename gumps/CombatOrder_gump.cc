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
#include "miscinf.h"
#include "tactical.h"

#include <algorithm>
#include <tuple>

namespace {
	constexpr int button_w = 66, button_h = 13;
	constexpr int gump_width  = 2 * button_w + 12;
	constexpr int first_row_y = 43, row_h = 14;
	constexpr int gump_height = first_row_y + 5 * row_h + 4;

	// Nine-pixel emblems in the game palette, in command order.
	constexpr const char* emblems[][9] = {
			{"      ###", "     #*s#", "    #*s# ", " # #*s#  ", " #g*s#   ", "  #g#    ", " #b#g#   ", "#g# ##   ", " #       "},
			{"    ###  ", "   #bb#  ", "   #bg#  ", "   #bb#  ", "   #bb#  ", "  #bbb#  ", " #bggb#  ", "#bbbbb#  ", "#######  "},
			{"## ### ##", "#s##s##s#", "#*ssssss#", " #*sss## ", " #*s#s## ", " #*sss## ", " #*###s# ", " #s###s# ", "#########"},
			{"    #    ", " ###g### ", "#ggggggg#", "#grrgrrg#", "#ggggggg#", " #rrgrr# ", " #grgrg# ", "  #ggg#  ", "   ###   "},
			{"   ###   ", "   #g#   ", "  #*s*#  ", "   #s#   ", "  #*ss#  ", " #*rrrr# ", " #*rrrr# ", " #rrrrr# ", "  #####  "},
			{"    #    ", "   #*#  *", " * #g#   ", "  #ggg#  ", "##*ggg*##", "  #ggg#  ", "   #g# * ", " * #*#   ", "    #    "},
			{"   #   # ", "  #r# #r#", " #rr##rr#", "#rrrrrrr#", " #rr##rr#", "  #r# #r#", "   #   # ", "         ", "         "},
			{"         ", " ##   ## ", " #r# #r# ", "  #r#r#  ", "   #r#   ", "  #r#r#  ", " #r# #r# ", " ##   ## ", "         "},
			{" ####### ", "  #*gs#  ", "  #ggg#  ", "   #g#   ", "    #    ", "   #*#   ", "  #sgs#  ", "  #ggg#  ", " ####### "},
			{"  #      ", "  #g#    ", "  #gg#   ", "  #ggg#  ", "  #gggg# ", "  #ggg#  ", "  #gg#   ", "  #g#    ", "  #      "}
    };

	class Order_button : public CallbackTextButton<CombatOrder_gump> {
		int id;

	public:
		Order_button(CombatOrder_gump* owner, void (CombatOrder_gump::*command)(), const char* name, int index)
				: CallbackTextButton<CombatOrder_gump>(
						  owner, std::move(command), name, 5 + (index % 2) * (button_w + 2), first_row_y + (index / 2) * row_h,
						  button_w, button_h),
				  id(index) {
			text_x = 13;
		}

		void paint() override {
			Text_button::paint();
			auto*      ib  = gwin->get_win()->get_ib8();
			const auto r   = get_rect();
			const int  off = is_pushed() ? 1 : 0;
			for (int j = 0; j < 9; ++j) {
				for (int i = 0; i < 9; ++i) {
					const char c = emblems[id][j][i];
					if (c == ' ') {
						continue;
					}
					const uint8 colour = c == '*' ? 1 : c == 'g' ? 5 : c == 's' ? 121 : c == 'r' ? 24 : c == 'b' ? 142 : 0;
					ib->put_pixel8(colour, r.x + 3 + i + off, r.y + 2 + j + off);
				}
			}
		}
	};
}    // namespace

// Keep the centre available for targeting even with large UI settings.
// Placement and the gump renderer must use exactly the same scale.
float CombatOrder_gump::display_scale() {
	auto* win = gwin->get_win();
	int left, top, right, bottom;
	win->game_to_screen(0, 0, false, left, top);
	win->game_to_screen(gwin->get_width(), gwin->get_height(), false, right, bottom);
	const float limit = std::min((right - left) * 0.36f / gump_width, (bottom - top) * 0.5f / gump_height);
	return std::min(win->get_ui_scale_factor(Image_window::UiLayerGumps), std::max(1.0f, limit));
}

CombatOrder_gump::CombatOrder_gump()
		: Gump(nullptr, 0, 0, -1, SF_GUMPS_VGA), font(fontManager.get_font("SMALL_BLACK_FONT")),
		  back(0, 0, gump_width, gump_height) {
	static_assert(std::size(emblems) == id_count);
	auto add = [&](int id, void (CombatOrder_gump::*fn)(), const char* name) {
		buttons[id] = std::make_unique<Order_button>(this, fn, name, id);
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
	Tactical::gump_position(x, y, gump_width, gump_height);
}

CombatOrder_gump::~CombatOrder_gump() {
	Tactical::gump_closed(this);
	gwin->add_dirty(get_rect());
}

void CombatOrder_gump::set_pos(int newx, int newy) {
	Gump::set_pos(newx, newy);
	Tactical::gump_moved(x, y);
}

void CombatOrder_gump::make_portrait() {
	// Use the same face and Avatar skin as the conversation window. Keep
	// the original palette indices when fitting the face into its bezel.
	portrait.fill(147);
	if (!actor) {
		return;
	}
	int shape = actor == gwin->get_main_actor() ? 0 : actor->get_face_shapenum();
	int frame = 0;
	if (shape >= 0) {
		shape = Shapeinfo_lookup::GetFaceReplacement(shape);
	}
	if (shape == 0) {
		if (auto* skin = Shapeinfo_lookup::GetSkinInfoSafe(actor)) {
			const bool tattooed = actor->get_flag(Obj_flags::tattooed);
			shape               = tattooed ? skin->alter_face_shape : skin->face_shape;
			frame               = tattooed ? skin->alter_face_frame : skin->face_frame;
		}
	}
	auto* face = shape >= 0 ? ShapeID(shape, frame, SF_FACES_VGA).get_shape() : nullptr;
	if (!face) {
		face = actor->get_shape();
	}
	if (!face || face->get_width() <= 0 || face->get_height() <= 0) {
		return;
	}
	const int     w = face->get_width(), h = face->get_height();
	Image_buffer8 source(w, h);
	source.fill8(147);
	face->paint(&source, face->get_xleft(), face->get_yabove());
	const int extent = std::max({w, h, portrait_size});
	const int pw = w * portrait_size / extent, ph = h * portrait_size / extent;
	for (int j = 0; j < ph; ++j) {
		for (int i = 0; i < pw; ++i) {
			portrait[(j + (portrait_size - ph) / 2) * portrait_size + i + (portrait_size - pw) / 2]
					= source.get_pixel8((2 * i + 1) * w / (2 * pw), (2 * j + 1) * h / (2 * ph));
		}
	}
}

void CombatOrder_gump::set_actor(Actor* who) {
	if (who != actor || !who) {
		actor = who;
		make_portrait();
	}
	refresh_text();
	gwin->add_dirty(get_rect());
}

void CombatOrder_gump::refresh_text() {
	hp          = actor ? actor->get_property(Actor::health) : 0;
	maximum     = actor ? actor->get_property(Actor::strength) : 0;
	gauge       = Tactical::gauge_percent(actor);
	slow_motion = Tactical::slow();
	title       = actor ? actor->get_name() : "Select member";
	status      = Tactical::order_text(actor);
	int active  = -1;
	if (Tactical::targeting() == Tactical::Targeting::attack) {
		status = "Pick foe, Esc";
		active = id_attack;
	} else if (Tactical::targeting() == Tactical::Targeting::move) {
		status = "Pick spot, Esc";
		active = id_move;
	} else if (actor) {
		switch (actor->get_combat_order().kind) {
		case Combat_order::attack:
			active = id_attack;
			if (auto target = actor->get_combat_order().target.lock()) {
				status = "vs " + target->get_name();
			}
			break;
		case Combat_order::move:
			active = id_move;
			break;
		case Combat_order::hold:
			active = id_hold;
			break;
		case Combat_order::defend:
			active = id_defend;
			break;
		case Combat_order::retreat:
			active = id_retreat;
			break;
		default:
			break;
		}
		if (status.rfind("tactic: ", 0) == 0) {
			status = status.substr(8);
			if (font->get_text_width(("Auto: " + status).c_str()) <= gump_width - 52) {
				status = "Auto: " + status;
			}
		}
	}
	for (int i = 0; i < id_count; ++i) {
		const bool lit = i == active || (i == id_slow && slow_motion);
		buttons[i]->Recolor(lit ? 5 : i == id_resume ? 166 : i == id_slow ? 151 : 137);
	}
	for (auto* line : {&title, &status}) {
		if (font->get_text_width(line->c_str()) > gump_width - 52) {
			const int room = gump_width - 52 - font->get_text_width("...");
			while (!line->empty() && font->get_text_width(line->c_str()) > room) {
				line->pop_back();
			}
			*line += "...";
		}
	}
}

void CombatOrder_gump::update_gump() {
	const auto before = std::make_tuple(title, status, hp, maximum, gauge, slow_motion);
	refresh_text();
	if (before != std::tie(title, status, hp, maximum, gauge, slow_motion)) {
		gwin->add_dirty(get_rect());
	}
}

void CombatOrder_gump::paint() {
	auto*      ib = gwin->get_win()->get_ib8();
	const auto r  = get_rect();
	ib->draw_box(x, y, r.w, r.h, 1, 0xFF, 0);
	ib->draw_beveled_box(x + 1, y + 1, r.w - 2, r.h - 2, 1, 144, 137, 135, 146, 147);
	ib->draw_beveled_box(x + 3, y + 3, r.w - 6, 39, 1, 147, 0, 0, 139, 138);
	ib->draw_beveled_box(x + 5, y + 5, 35, 35, 1, 147, 4, 1, 9, 10);
	ib->copy8(portrait.data(), portrait_size, portrait_size, x + 7, y + 7);
	for (int sx : {x + 2, x + r.w - 3}) {
		for (int sy : {y + 2, y + r.h - 3}) {
			ib->fill8(9, 3, 3, sx - 1, sy - 1);
			ib->fill8(4, 2, 2, sx - 1, sy - 1);
			ib->put_pixel8(1, sx - 1, sy - 1);
		}
	}
	auto label = [&](const std::string& line, int top, uint8 colour) {
		uint8 ink[256];
		std::fill_n(ink, 256, colour);
		font->paint_text(ib, line.c_str(), x + 44, y + top, ink);
	};
	label(title, 7, 3);
	if (actor) {
		const auto health = std::to_string(hp) + "/" + std::to_string(maximum);
		label(health, 18, 1);
		const int start = 49 + font->get_text_width(health.c_str());
		const int width = gump_width - start - 8;
		auto      meter = [&](int top, int value, int total, int light, int dark) {
			if (width <= 0) {
				return;
			}
			const int fill = width * std::clamp(value, 0, std::max(1, total)) / std::max(1, total);
			ib->fill8(0, width + 2, 4, x + start - 1, y + top - 1);
			ib->fill8(159, width, 2, x + start, y + top);
			if (fill > 0) {
				ib->fill8(light, fill, 1, x + start, y + top);
				ib->fill8(dark, fill, 1, x + start, y + top + 1);
			}
		};
		meter(gauge < 0 ? 21 : 18, hp, maximum, 20, 23);
		if (gauge >= 0) {
			meter(23, gauge, 100, 3, 6);
		}
	}
	label(status, 29, 135);
	for (auto& button : buttons) {
		button->paint();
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
