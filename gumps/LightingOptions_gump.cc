/*
Copyright (C) 2026 Britannia Relit

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
*/

#ifdef HAVE_CONFIG_H
#	include <config.h>
#endif

#include "LightingOptions_gump.h"
#include "relithelp.h"

#include "Configuration.h"
#include "Gump_ToggleButton.h"
#include "Gump_button.h"
#include "Gump_manager.h"
#include "Text_button.h"
#include "exult.h"
#include "font.h"
#include "gamewin.h"
#include "items.h"
#include "lightrender.h"
#include "mouse.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {
	// Labels.  (Not yet in exultmsg.txt, so not translated.)
	const char* const Lighting_   = "Lighting:";
	const char* const Quality_    = "Quality:";
	const char* const Bloom_      = "Glow:";
	const char* const TiltShift_  = "Tilt-shift blur:";
	const char* const Vignette_   = "Vignette:";
	const char* const Occlusion_  = "Ambient occlusion:";
	const char* const Water_      = "Water:";
	const char* const Weather_    = "Rain, snow, fog:";
	const char* const Stereo_     = "3D glasses:";
	const char* const Terrain_    = "Hills (test):";
	const char* const Look_       = "Look (LUT):";
	const char* const LookAmount_ = "Look strength:";
	const char* const Crt_        = "CRT screen:";
	const char* const CrtUi_      = "CRT applies to:";
	const char* const CrtFlat_    = "CRT glass:";

	// Leave room for both CRT controls and the footer at 320 by 200.
	constexpr int options_y(int row) {
		return 5 + 11 * row;
	}

	const char* const Motion_     = "Creature motion:";
	const char* const Effects_    = "Effects...";
	const char* const NeedRestart = "(after restart)";

	// The effects page: one per Light_frame::Effect.
	const char* const Effect_labels[Light_frame::Fx_count]
			= {"Grass:",        "Wind and leaves:", "Mist:",          "Wildlife:", "Smoke and fire:",
			   "Footsteps:",    "Wet ground:",      "Indoor daylight:", "Rim light:",
			   "Town, cave detail:", "Moons:"};
}    // namespace

using LightingOptions_button = CallbackTextButton<LightingOptions_gump>;
using LightingTextToggle     = CallbackToggleTextButton<LightingOptions_gump>;
using LightingEffects_button = CallbackTextButton<LightingEffects_gump>;
using LightingEffectToggle   = CallbackToggleTextButton<LightingEffects_gump>;

LightingOptions_gump::LightingOptions_gump() : Modal_gump(nullptr, -1) {
	SetProceduralBackground(TileRect(0, 0, 100, options_y(17) + 2), -1);
	buttons[id_ok] = std::make_unique<LightingOptions_button>(
			this, &LightingOptions_gump::close, GumpStrings::OK(), 25, options_y(16) + 1, 50);
	buttons[id_help] = std::make_unique<LightingOptions_button>(
			this, &LightingOptions_gump::help, "Help", 50, options_y(16) + 1, 40);
	buttons[id_cancel] = std::make_unique<LightingOptions_button>(
			this, &LightingOptions_gump::cancel, GumpStrings::CANCEL(), 75, options_y(16) + 1, 50);
	load_settings();
	build_buttons();
}

void LightingOptions_gump::build_buttons() {
	const std::vector<std::string> original_new = {"Original", "New"};
	const std::vector<std::string> levels       = {GumpStrings::No(), "Low", "Normal", "High"};
	const std::vector<std::string> qualities    = {"Low", "Medium", "High", "Custom"};
	const int                      size         = 60;
	int                            row          = 0;

	buttons[id_lighting] = std::make_unique<LightingTextToggle>(
			this, &LightingOptions_gump::toggle_lighting, original_new, lighting, get_button_pos_for_label(Lighting_),
			options_y(row), size);
	buttons[id_quality] = std::make_unique<LightingTextToggle>(
			this, &LightingOptions_gump::toggle_quality, qualities, quality, get_button_pos_for_label(Quality_),
			options_y(++row), size);
	buttons[id_bloom] = std::make_unique<LightingTextToggle>(
			this, &LightingOptions_gump::toggle_bloom, levels, bloom, get_button_pos_for_label(Bloom_), options_y(++row), size);
	buttons[id_tilt_shift] = std::make_unique<LightingTextToggle>(
			this, &LightingOptions_gump::toggle_tilt_shift, levels, tilt_shift, get_button_pos_for_label(TiltShift_),
			options_y(++row), size);
	buttons[id_vignette] = std::make_unique<LightingTextToggle>(
			this, &LightingOptions_gump::toggle_vignette, levels, vignette, get_button_pos_for_label(Vignette_),
			options_y(++row), size);
	// The shade along walls and under trees, in the corners of rooms (ao.frag).
	const std::vector<std::string> occlusions = {"Off", "Low", "Normal", "Strong"};
	buttons[id_occlusion] = std::make_unique<LightingTextToggle>(
			this, &LightingOptions_gump::toggle_occlusion, occlusions, occlusion, get_button_pos_for_label(Occlusion_),
			options_y(++row), size);
	buttons[id_water] = std::make_unique<LightingTextToggle>(
			this, &LightingOptions_gump::toggle_water, original_new, water, get_button_pos_for_label(Water_), options_y(++row),
			size);
	const std::vector<std::string> weathers = {"Original", "New", "Seasons"};
	buttons[id_weather] = std::make_unique<LightingTextToggle>(
			this, &LightingOptions_gump::toggle_weather, weathers, weather, get_button_pos_for_label(Weather_),
			options_y(++row), size);
	// Red/cyan anaglyph (post.frag), red over the left eye.
	const std::vector<std::string> stereos = {"Off", "Low", "Normal", "Strong"};
	buttons[id_stereo] = std::make_unique<LightingTextToggle>(
			this, &LightingOptions_gump::toggle_stereo, stereos, stereo, get_button_pos_for_label(Stereo_),
			options_y(++row), size);
	// The land rolling in the open, lit as it lies (terrain.h).
	const std::vector<std::string> terrains = {"Off", "Subtle", "Normal", "Bold"};
	buttons[id_terrain] = std::make_unique<LightingTextToggle>(
			this, &LightingOptions_gump::toggle_terrain, terrains, terrain, get_button_pos_for_label(Terrain_),
			options_y(++row), size);
	// The look: a colour look-up table over the finished image (post.frag),
	// one of the .cube files in <DATA>/luts (a file set by its path in the
	// config shows by its name too).
	std::vector<std::string> looks = {"None"};
	for (const std::string& name : look_names) {
		const size_t slash = name.find_last_of("/\\");
		std::string  shown = slash == std::string::npos ? name : name.substr(slash + 1);
		if (shown.size() > 5 && shown.compare(shown.size() - 5, 5, ".cube") == 0) {
			shown.erase(shown.size() - 5);
		}
		looks.push_back(shown);
	}
	buttons[id_look] = std::make_unique<LightingTextToggle>(
			this, &LightingOptions_gump::toggle_look, looks, look, get_button_pos_for_label(Look_), options_y(++row), size);
	const std::vector<std::string> amounts = {"25%", "50%", "75%", "100%"};
	buttons[id_look_strength] = std::make_unique<LightingTextToggle>(
			this, &LightingOptions_gump::toggle_look_strength, amounts, look_strength,
			get_button_pos_for_label(LookAmount_), options_y(++row), size);
	// A cathode-ray tube over the finished image (crt.frag): in the order
	// of Light_frame::crt_names.
	const std::vector<std::string> crts = {"Off", "Home TV", "Arcade", "Studio"};
	buttons[id_crt] = std::make_unique<LightingTextToggle>(
			this, &LightingOptions_gump::toggle_crt, crts, crt, get_button_pos_for_label(Crt_), options_y(++row), size);
	const std::vector<std::string> coverage = {"World", "All"};
	buttons[id_crt_ui] = std::make_unique<LightingTextToggle>(
			this, &LightingOptions_gump::toggle_crt_ui, coverage, crt_ui, get_button_pos_for_label(CrtUi_), options_y(++row), size);
	const std::vector<std::string> glass = {"Curved", "Flat"};
	buttons[id_crt_flat] = std::make_unique<LightingTextToggle>(
			this, &LightingOptions_gump::toggle_crt_flat, glass, crt_flat, get_button_pos_for_label(CrtFlat_), options_y(++row), size);
	buttons[id_effects] = std::make_unique<LightingOptions_button>(
			this, &LightingOptions_gump::effects_page, Effects_, int(label_margin), options_y(++row), 70);

	ResizeWidthToFitWidgets(tcb::span(buttons.data() + id_first, id_count));
	HorizontalArrangeWidgets(tcb::span(buttons.data() + id_ok, 3));
	RightAlignWidgets(tcb::span(buttons.data() + id_first_setting, id_count - id_first_setting));
}

void LightingOptions_gump::load_settings() {
	const Light_frame& f = Light_frame::get();
	lighting             = gwin->is_hd_lighting_on() || !gwin->get_win()->has_hd_lighting() ? 1 : 0;
	if (!gwin->get_win()->has_hd_lighting()) {
		std::string value;
		config->value("config/video/hd_lighting", value, "yes");
		lighting = value == "yes" ? 1 : 0;
	}
	bloom      = f.bloom_level;
	tilt_shift = f.tilt_shift_level;
	vignette   = f.vignette_level;
	occlusion  = f.ao_level;
	water      = f.hd_water ? 1 : 0;
	weather    = f.hd_weather ? (f.seasons ? 2 : 1) : 0;
	stereo     = f.stereo_level;
	motion     = f.swing_motion;
	terrain    = f.terrain_level;
	look_names = Light_frame::lut_names();
	look       = 0;
	if (!f.lut.empty()) {
		auto found = std::find(look_names.begin(), look_names.end(), f.lut);
		if (found == look_names.end()) {
			look_names.push_back(f.lut);
			found = look_names.end() - 1;
		}
		look = int(found - look_names.begin()) + 1;
	}
	look_strength = std::clamp(int(std::lround(f.lut_strength * 4.0f)), 1, 4) - 1;
	crt           = f.crt_kind;
	crt_ui        = f.crt_ui;
	crt_flat      = f.crt_flat;
	std::copy(f.effect_on, f.effect_on + Light_frame::Fx_count, effects);
	quality = Light_frame::quality_of(effects);
}

void LightingOptions_gump::save_settings() {
	Light_frame& f = Light_frame::get();
	f.set_levels(bloom, tilt_shift, vignette);
	f.set_ao(occlusion);
	f.set_stereo(stereo);
	f.swing_motion = motion;
	f.terrain_level = terrain;
	f.hd_water   = water != 0;
	f.hd_weather = weather != 0;
	f.seasons    = weather == 2;
	f.lut        = look > 0 && size_t(look) <= look_names.size() ? look_names[look - 1] : std::string();
	f.lut_strength = float(look_strength + 1) / 4.0f;
	f.crt_ui   = crt_ui != 0;
	f.crt_flat = crt_flat != 0;
	if (crt != f.crt_kind) {    // (Else any tuning by the dev script stays.)
		f.set_crt(crt);
	}
	std::copy(effects, effects + Light_frame::Fx_count, f.effect_on);
	f.quality = Light_frame::quality_of(effects);
	if ((lighting != 0) != gwin->is_hd_lighting_on() && gwin->get_win()->has_hd_lighting()) {
		gwin->toggle_hd_lighting();
	}
	config->set("config/video/hd_lighting", lighting ? "yes" : "no", false);
	f.save_settings(config);
	config->write_back();
	gwin->set_all_dirty();
}

void LightingOptions_gump::toggle_quality(int state) {
	quality = state;
	if (state < 3) {    // (Custom keeps the effects as they are.)
		Light_frame::quality_effects(state, effects);
	}
}

void LightingOptions_gump::effects_page() {
	LightingEffects_gump page(effects, motion);
	gumpman->do_modal_gump(&page, Mouse::hand);
	quality = Light_frame::quality_of(effects);
	buttons[id_quality]->setselection(quality);
	paint();
}

void LightingOptions_gump::close() {
	save_settings();
	done = true;
}

void LightingOptions_gump::help() {
	Relit_help::open("options");
}

void LightingOptions_gump::cancel() {
	done = true;
}

Gump_button* LightingOptions_gump::on_button(int mx, int my) {
	for (auto& btn : buttons) {
		auto found = btn ? btn->on_button(mx, my) : nullptr;
		if (found) {
			return found;
		}
	}
	return Modal_gump::on_button(mx, my);
}

void LightingOptions_gump::paint() {
	Modal_gump::paint();
	for (auto& btn : buttons) {
		if (btn) {
			btn->paint();
		}
	}
	Image_window8* iwin = gwin->get_win();
	int            row  = 0;
	for (const char* label :
		 {Lighting_, Quality_, Bloom_, TiltShift_, Vignette_, Occlusion_, Water_, Weather_, Stereo_, Terrain_, Look_, LookAmount_,
		  Crt_, CrtUi_, CrtFlat_}) {
		font->paint_text(iwin->get_ib8(), label, x + label_margin, y + options_y(row++) + 1);
	}
	if (!iwin->has_hd_lighting()) {
		font->paint_text(iwin->get_ib8(), NeedRestart, x + label_margin, y + options_y(row) + 1);
	}
	gwin->set_painted();
}

/*
 *  The effects page.
 */

LightingEffects_gump::LightingEffects_gump(bool* fx, int& swing) : Modal_gump(nullptr, -1), motion(swing), effects(fx) {
	SetProceduralBackground(TileRect(0, 0, 100, yForRow(Light_frame::Fx_count + 3)), -1);
	const std::vector<std::string> yes_no = {GumpStrings::No(), GumpStrings::Yes()};
	for (int i = 0; i < Light_frame::Fx_count; i++) {
		states[i]                       = effects[i] ? 1 : 0;
		buttons[id_first_effect + i] = std::make_unique<LightingEffectToggle>(
				this, &LightingEffects_gump::toggle, yes_no, states[i], get_button_pos_for_label(Effect_labels[i]),
				yForRow(i), 50);
	}
	const std::vector<std::string> modes = {"Off", "Subtle", "Cinematic"};
	buttons[id_motion] = std::make_unique<LightingEffectToggle>(
			this, &LightingEffects_gump::toggle, modes, motion, get_button_pos_for_label(Motion_),
			yForRow(Light_frame::Fx_count), 60);
	buttons[id_ok] = std::make_unique<LightingEffects_button>(
			this, &LightingEffects_gump::close, GumpStrings::OK(), 25, yForRow(Light_frame::Fx_count + 2), 50);
	buttons[id_help] = std::make_unique<LightingEffects_button>(
			this, &LightingEffects_gump::help, "Help", 50, yForRow(Light_frame::Fx_count + 2), 40);
	buttons[id_cancel] = std::make_unique<LightingEffects_button>(
			this, &LightingEffects_gump::cancel, GumpStrings::CANCEL(), 75, yForRow(Light_frame::Fx_count + 2), 50);
	ResizeWidthToFitWidgets(tcb::span(buttons.data(), id_count));
	HorizontalArrangeWidgets(tcb::span(buttons.data() + id_ok, 3));
	RightAlignWidgets(tcb::span(buttons.data() + id_first_effect, Light_frame::Fx_count + 1));
}

void LightingEffects_gump::toggle(Gump_widget* button) {
	for (int i = 0; i < Light_frame::Fx_count; i++) {
		if (buttons[id_first_effect + i].get() == button) {
			states[i] = buttons[id_first_effect + i]->getselection();
		}
	}
}

void LightingEffects_gump::close() {
	motion = buttons[id_motion]->getselection();
	for (int i = 0; i < Light_frame::Fx_count; i++) {
		effects[i] = states[i] != 0;
	}
	done = true;
}

void LightingEffects_gump::help() {
	Relit_help::open("effects");
}

void LightingEffects_gump::cancel() {
	done = true;
}

Gump_button* LightingEffects_gump::on_button(int mx, int my) {
	for (auto& btn : buttons) {
		auto found = btn ? btn->on_button(mx, my) : nullptr;
		if (found) {
			return found;
		}
	}
	return Modal_gump::on_button(mx, my);
}

void LightingEffects_gump::paint() {
	Modal_gump::paint();
	for (auto& btn : buttons) {
		if (btn) {
			btn->paint();
		}
	}
	Image_window8* iwin = gwin->get_win();
	for (int i = 0; i < Light_frame::Fx_count; i++) {
		font->paint_text(iwin->get_ib8(), Effect_labels[i], x + label_margin, y + yForRow(i) + 1);
	}
	font->paint_text(iwin->get_ib8(), Motion_, x + label_margin, y + yForRow(Light_frame::Fx_count) + 1);
	gwin->set_painted();
}
