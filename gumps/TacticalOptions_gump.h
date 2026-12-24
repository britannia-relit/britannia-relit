/*
 *  TacticalOptions_gump.h - Settings for tactical combat mode.
 *
 *  Copyright (C) 2026 Britannia Relit. Distributed under the GNU GPL, version 2
 *  or later, like Exult.
 */
#ifndef TACTICALOPTIONS_GUMP_H
#define TACTICALOPTIONS_GUMP_H

#include "Modal_gump.h"
#include "tactical.h"

#include <array>
#include <memory>

class Gump_button;
class Gump_widget;

class TacticalOptions_gump : public Modal_gump {
	enum button_ids {
		id_ok = 0,
		id_help,
		id_cancel,
		id_first_setting,
		id_mode = id_first_setting,
		id_trigger_first,
		id_trigger_last = id_trigger_first + Tactical::trigger_count - 1,
		id_hurt_percent,
		id_slow,
		id_hover,
		id_gauge,
		id_numbers,
		id_hit_stop,
		id_stagger,
		id_count
	};

	std::array<std::unique_ptr<Gump_button>, id_count> buttons;

	int  mode;
	int  triggers[Tactical::trigger_count];
	int  hurt_percent;    // Index into 'hurt_choices'.
	int  slow;            // Index into 'slow_choices'.
	bool hover;
	bool gauge;
	bool numbers;
	bool hit_stop;
	bool stagger;

	void build_buttons();
	void load_settings();
	void save_settings();

public:
	TacticalOptions_gump();

	void paint() override;
	void close() override;
	void cancel();
	void help();

	Gump_button* on_button(int mx, int my) override;

	void toggle_mode(int state) {
		mode = state;
	}

	void trigger_toggled(Gump_widget* sender);

	void toggle_hurt(int state) {
		hurt_percent = state;
	}

	void toggle_slow(int state) {
		slow = state;
	}

	void toggle_hover(int state) {
		hover = state != 0;
	}

	void toggle_gauge(int state) {
		gauge = state != 0;
	}

	void toggle_numbers(int state) {
		numbers = state != 0;
	}

	void toggle_hit_stop(int state) {
		hit_stop = state != 0;
	}

	void toggle_stagger(int state) {
		stagger = state != 0;
	}
};

#endif
