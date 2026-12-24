/*
 *  CombatOrder_gump.h - Tactical combat: the command gump shown while
 *  combat is paused.
 *
 *  Copyright (C) 2026 Britannia Relit. Distributed under the GNU GPL, version 2
 *  or later, like Exult.
 */
#ifndef COMBATORDER_GUMP_H
#define COMBATORDER_GUMP_H

#include "Gump.h"

#include <array>
#include <memory>
#include <string>

class Actor;
class Font;
class Basic_button;

/*
 *  Orders for the selected party member. The gump is persistent (the world
 *  keeps its clicks for targeting) and event driven: no modal loop, so the
 *  auto-pause and touch builds behave the same.
 */
class CombatOrder_gump : public Gump {
	enum button_ids {
		id_attack = 0,
		id_move,
		id_hold,
		id_defend,
		id_item,
		id_spell,
		id_retreat,
		id_clear,
		id_slow,
		id_resume,
		id_count
	};

	std::array<std::unique_ptr<Basic_button>, id_count> buttons;
	std::shared_ptr<Font>                               font;
	TileRect                                            back;    // Background, local coordinates.
	Actor*                                              actor = nullptr;
	std::string                                         title;
	std::string                                         status;

	constexpr static int                             portrait_size = 32;
	std::array<uint8, portrait_size * portrait_size> portrait{};
	int                                              hp = 0, maximum = 0, gauge = -1;
	bool                                             slow_motion = false;

	void make_portrait();
	void refresh_text();

public:
	CombatOrder_gump();
	~CombatOrder_gump() override;

	static float display_scale();
	void set_actor(Actor* who);

	Actor* get_actor() const {
		return actor;
	}

	void         paint() override;
	void         update_gump() override;
	Gump_button* on_button(int mx, int my) override;
	TileRect     get_rect() const override;
	bool         has_point(int sx, int sy) const override;

	bool is_persistent() const override {
		return true;
	}

	bool is_draggable() const override {
		return true;    // Dragged by its title or the gaps between the buttons.
	}

	void set_pos(int newx, int newy) override;    // Remembers the spot (Tactical).
	using Gump::set_pos;

	// Buttons.
	void attack();
	void move();
	void hold();
	void defend();
	void item();
	void spell();
	void retreat();
	void clear();
	void slow();
	void resume();
};

#endif
