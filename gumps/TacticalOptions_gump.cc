/*
 *  TacticalOptions_gump.cc - Settings for tactical combat mode.
 *
 *  Copyright (C) 2026 Britannia Relit. Distributed under the GNU GPL, version 2
 *  or later, like Exult.
 */

#ifdef HAVE_CONFIG_H
#	include <config.h>
#endif

#include "TacticalOptions_gump.h"
#include "relithelp.h"

#include "Configuration.h"
#include "Gump_ToggleButton.h"
#include "Gump_button.h"
#include "Gump_manager.h"
#include "Text_button.h"
#include "combat_opts.h"
#include "exult.h"
#include "font.h"
#include "game.h"
#include "gamewin.h"
#include "items.h"

#include <string>
#include <vector>

namespace {
	class Strings : public GumpStrings {};

	const int hurt_choices[] = {25, 33, 50};
	const int slow_choices[] = {2, 3, 4};

	const char* mode_label = "Combat mode:";
	const char* hurt_label = "Hurt means below:";
	const char* slow_label = "Slow motion runs at:";
	const char* hover_label = "Health and hit chance under the mouse:";
	const char* gauge_label = "Action gauge on the portraits:";
	const char* numbers_label = "Damage as rising numbers:";
	const char* hit_stop_label = "Brief pause on heavy melee hits:";
	const char* stagger_label = "Heavy blows knock back:";

	constexpr int small_size = 44;
	constexpr int large_size = 85;
}    // namespace

using Options_button = CallbackTextButton<TacticalOptions_gump>;
using Options_toggle = CallbackToggleTextButton<TacticalOptions_gump>;

TacticalOptions_gump::TacticalOptions_gump() : Modal_gump(nullptr, -1) {
	SetProceduralBackground(TileRect(0, 0, 100, yForRow(16)), -1);
	buttons[id_ok] = std::make_unique<Options_button>(this, &TacticalOptions_gump::close, Strings::OK(), 25, yForRow(15), 50);
	buttons[id_help] = std::make_unique<Options_button>(
			this, &TacticalOptions_gump::help, "Help", 50, yForRow(15), 40);
	buttons[id_cancel]
			= std::make_unique<Options_button>(this, &TacticalOptions_gump::cancel, Strings::CANCEL(), 75, yForRow(15), 50);
	load_settings();
	build_buttons();
}

void TacticalOptions_gump::close() {
	save_settings();
	done = true;
}

void TacticalOptions_gump::help() {
	Relit_help::open("combat");
}

void TacticalOptions_gump::cancel() {
	done = true;
}

Gump_button* TacticalOptions_gump::on_button(int mx, int my) {
	for (auto& button : buttons) {
		Gump_button* found = button ? button->on_button(mx, my) : nullptr;
		if (found) {
			return found;
		}
	}
	return Modal_gump::on_button(mx, my);
}

void TacticalOptions_gump::load_settings() {
	const Tactical::Settings& s = Tactical::settings();
	mode                        = static_cast<int>(Combat::mode);
	if (mode < 0 || mode > 2) {
		mode = 0;
	}
	for (int i = 0; i < Tactical::trigger_count; ++i) {
		triggers[i] = s.triggers[i] ? 1 : 0;
	}
	hurt_percent = 1;
	for (size_t i = 0; i < std::size(hurt_choices); ++i) {
		if (hurt_choices[i] == s.hurt_percent) {
			hurt_percent = int(i);
		}
	}
	slow = 1;
	for (size_t i = 0; i < std::size(slow_choices); ++i) {
		if (slow_choices[i] == s.slow_divisor) {
			slow = int(i);
		}
	}
	hover   = s.hover_info;
	gauge   = s.portrait_gauge;
	numbers  = s.floating_numbers;
	hit_stop = s.hit_stop;
	stagger  = s.stagger;
}

void TacticalOptions_gump::build_buttons() {
	const std::vector<std::string> yesNo = {Strings::No(), Strings::Yes()};
	int                            row   = 0;

	const std::vector<std::string> modes = {"Real time", "Space pauses", "Tactical"};
	buttons[id_mode]                     = std::make_unique<Options_toggle>(
            this, &TacticalOptions_gump::toggle_mode, modes, mode, get_button_pos_for_label(mode_label), yForRow(row), large_size);

	for (int i = 0; i < Tactical::trigger_count; ++i) {
		const auto trigger            = static_cast<Tactical::Trigger>(i);
		buttons[id_trigger_first + i] = std::make_unique<Options_toggle>(
				this, &TacticalOptions_gump::trigger_toggled, yesNo, triggers[i],
				get_button_pos_for_label(Tactical::trigger_label(trigger)), yForRow(++row), small_size);
	}

	std::vector<std::string> hurt;
	for (const int percent : hurt_choices) {
		hurt.push_back(std::to_string(percent) + "%");
	}
	buttons[id_hurt_percent] = std::make_unique<Options_toggle>(
			this, &TacticalOptions_gump::toggle_hurt, std::move(hurt), hurt_percent, get_button_pos_for_label(hurt_label),
			yForRow(++row), small_size);

	std::vector<std::string> speeds;
	for (const int divisor : slow_choices) {
		speeds.push_back("1/" + std::to_string(divisor));
	}
	buttons[id_slow] = std::make_unique<Options_toggle>(
			this, &TacticalOptions_gump::toggle_slow, std::move(speeds), slow, get_button_pos_for_label(slow_label), yForRow(++row),
			small_size);

	buttons[id_hover] = std::make_unique<Options_toggle>(
			this, &TacticalOptions_gump::toggle_hover, yesNo, hover ? 1 : 0, get_button_pos_for_label(hover_label), yForRow(++row),
			small_size);
	buttons[id_gauge] = std::make_unique<Options_toggle>(
			this, &TacticalOptions_gump::toggle_gauge, yesNo, gauge ? 1 : 0, get_button_pos_for_label(gauge_label), yForRow(++row),
			small_size);
	buttons[id_numbers] = std::make_unique<Options_toggle>(
			this, &TacticalOptions_gump::toggle_numbers, yesNo, numbers ? 1 : 0, get_button_pos_for_label(numbers_label),
			yForRow(++row), small_size);
	buttons[id_hit_stop] = std::make_unique<Options_toggle>(
			this, &TacticalOptions_gump::toggle_hit_stop, yesNo, hit_stop ? 1 : 0, get_button_pos_for_label(hit_stop_label),
			yForRow(++row), small_size);
	buttons[id_stagger] = std::make_unique<Options_toggle>(
			this, &TacticalOptions_gump::toggle_stagger, yesNo, stagger ? 1 : 0, get_button_pos_for_label(stagger_label),
			yForRow(++row), small_size);

	ResizeWidthToFitWidgets(tcb::span(buttons.data() + id_first_setting, id_count - id_first_setting));
	HorizontalArrangeWidgets(tcb::span(buttons.data() + id_ok, 3));
	RightAlignWidgets(tcb::span(buttons.data() + id_first_setting, id_count - id_first_setting));
}

void TacticalOptions_gump::trigger_toggled(Gump_widget* sender) {
	for (int i = 0; i < Tactical::trigger_count; ++i) {
		if (buttons[id_trigger_first + i].get() == sender) {
			triggers[i] = sender->getselection();
		}
	}
}

void TacticalOptions_gump::save_settings() {
	Tactical::Settings& s = Tactical::settings();
	for (int i = 0; i < Tactical::trigger_count; ++i) {
		s.triggers[i] = triggers[i] != 0;
	}
	s.hurt_percent     = hurt_choices[hurt_percent];
	s.slow_divisor     = slow_choices[slow];
	s.hover_info       = hover;
	s.portrait_gauge   = gauge;
	s.floating_numbers = numbers;
	s.hit_stop         = hit_stop;
	s.stagger          = stagger;
	Tactical::save_config(config);

	const Combat::Mode old_mode = Combat::mode;
	Combat::mode                = static_cast<Combat::Mode>(mode);
	if (old_mode == Combat::tactical && Combat::mode != Combat::tactical) {
		Combat::resume();
		Tactical::reset();
	}
	const std::string str = Combat::mode == Combat::tactical ? "tactical" : Combat::mode == Combat::keypause ? "keypause" : "original";
	config->set("config/gameplay/combat/mode", str, false);
	config->write_back();
	gwin->set_all_dirty();
}

void TacticalOptions_gump::paint() {
	Modal_gump::paint();
	for (auto& button : buttons) {
		if (button) {
			button->paint();
		}
	}
	Image_window8* iwin = gwin->get_win();
	int            row  = 0;
	font->paint_text(iwin->get_ib8(), mode_label, x + label_margin, y + yForRow(row) + 1);
	for (int i = 0; i < Tactical::trigger_count; ++i) {
		font->paint_text(
				iwin->get_ib8(), Tactical::trigger_label(static_cast<Tactical::Trigger>(i)), x + label_margin, y + yForRow(++row) + 1);
	}
	font->paint_text(iwin->get_ib8(), hurt_label, x + label_margin, y + yForRow(++row) + 1);
	font->paint_text(iwin->get_ib8(), slow_label, x + label_margin, y + yForRow(++row) + 1);
	font->paint_text(iwin->get_ib8(), hover_label, x + label_margin, y + yForRow(++row) + 1);
	font->paint_text(iwin->get_ib8(), gauge_label, x + label_margin, y + yForRow(++row) + 1);
	font->paint_text(iwin->get_ib8(), numbers_label, x + label_margin, y + yForRow(++row) + 1);
	font->paint_text(iwin->get_ib8(), hit_stop_label, x + label_margin, y + yForRow(++row) + 1);
	font->paint_text(iwin->get_ib8(), stagger_label, x + label_margin, y + yForRow(++row) + 1);
	gwin->set_painted();
}
