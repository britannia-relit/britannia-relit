// Settings belong to a world. The initial renderer configuration is the
// fallback for original maps, old files and deliberately omitted settings.
WorldSettings original_settings;
bool          request_open = false;

struct SavedWorld {
	string name, body;
	bool   modified = false;
	string egg_states{};
};

SavedWorld pending_world;

WorldSettings capture_settings() {
	auto&              f = Light_frame::get();
	auto&              t = Terrain::get();
	auto&              p = t.params();
	std::ostringstream terrain, look, weather;
	terrain << std::setprecision(9) << f.terrain_level << ' ' << t.raise_wanted() << ' ' << p.hills << ' ' << p.foothills << ' '
			<< p.reach << ' ' << p.clear << ' ' << p.ramp << ' ' << p.lowlands << ' ' << p.highlands << ' ' << p.wavelength << ' '
			<< p.shading << ' ' << p.dunes << ' ' << p.dune_length;
	look << std::setprecision(9) << f.bloom_level << ' ' << f.tilt_shift_level << ' ' << f.vignette_level << ' ' << f.ao_level
		 << ' ' << f.hd_water << ' ' << std::quoted(f.lut) << ' ' << f.lut_strength;
	for (bool on : f.effect_on) {
		look << ' ' << on;
	}
	weather << f.hd_weather << ' ' << f.seasons << ' ' << f.cloud_mode;
	return {
			{"terrain", terrain.str()},
            {   "look",    look.str()},
            {"weather", weather.str()}
    };
}

// Validate every row during parsing, before touching the map or renderer.
void setting_row(const string& key, const string& value, bool install) {
	auto&              f = Light_frame::get();
	std::istringstream row(value);
	auto               check = [&](bool ok) {
		require_layer(ok && row, "Invalid " + key + " settings");
		row >> std::ws;
		require_layer(row.eof(), "Extra values in " + key);
	};
	auto level = [](int v) {
		return v >= 0 && v <= 3;
	};
	if (key == "terrain") {
		int             strength = 0;
		bool            raise    = false;
		Terrain::Params p;
		row >> strength >> raise >> p.hills >> p.foothills >> p.reach >> p.clear >> p.ramp >> p.lowlands >> p.highlands
				>> p.wavelength >> p.shading >> p.dunes >> p.dune_length;
		check(level(strength) && p.hills >= 0 && p.hills <= 512 && p.foothills >= 0 && p.foothills <= 512 && p.reach >= 0
			  && p.reach <= 256 && p.clear >= 0 && p.clear <= 256 && p.ramp >= 0 && p.ramp <= 256 && p.lowlands >= 0
			  && p.lowlands <= 1 && p.highlands >= 0 && p.highlands <= 1 && p.wavelength >= 1 && p.wavelength <= 2048
			  && p.shading >= 0 && p.shading <= 64 && p.dunes >= 0 && p.dunes <= 512 && p.dune_length >= 1
			  && p.dune_length <= 2048);
		if (install) {
			auto& t         = Terrain::get();
			f.terrain_level = strength;
			t.params()      = p;
			t.set_raise(raise);
			t.invalidate();
			t.sync();
		}
	} else if (key == "look") {
		int    bloom = 0, tilt = 0, vignette = 0, ao = 0;
		bool   water = false, effects[Light_frame::Fx_count]{};
		string lut;
		float  strength = 0;
		row >> bloom >> tilt >> vignette >> ao >> water >> std::quoted(lut) >> strength;
		for (bool& on : effects) {
			row >> on;
		}
		check(level(bloom) && level(tilt) && level(vignette) && level(ao) && strength >= 0 && strength <= 1);
		if (!install && !lut.empty() && lut != "none") {
			auto names = Light_frame::lut_names();
			require_layer(
					lut.find_first_of("/\\\r\n") == string::npos && fs::path(lut).extension() != ".cube"
							&& std::find(names.begin(), names.end(), lut) != names.end(),
					"Missing colour grade. Install the named LUT first.");
		}
		if (install) {
			f.set_levels(bloom, tilt, vignette);
			f.set_ao(ao);
			f.hd_water     = water;
			f.lut          = lut;
			f.lut_strength = strength;
			std::copy(std::begin(effects), std::end(effects), f.effect_on);
			f.quality = Light_frame::quality_of(f.effect_on);
		}
	} else if (key == "weather") {
		bool weather = false, seasons = false;
		int  clouds = 0;
		row >> weather >> seasons >> clouds;
		check(level(clouds));
		if (install) {
			f.hd_weather = weather;
			f.seasons    = seasons;
			f.cloud_mode = clouds;
		}
	} else {
		throw std::runtime_error("Unknown world setting");
	}
}

// A disabled category retains its authored values while the renderer
// uses the corresponding campaign defaults.
WorldSettings effective_settings(const LayerStack& stack) {
	auto settings = stack.settings;
	for (auto& [k, v] : settings) {
		if (stack.hidden & bit(setting_part(k))) {
			v = original_settings.at(k);
		}
	}
	return settings;
}

WorldSettings authored_settings() {
	auto settings = capture_settings();
	for (auto& [k, v] : settings) {
		if (((ed.stack.hidden | ed.stack.locked) & bit(setting_part(k))) && ed.stack.settings.count(k)) {
			v = ed.stack.settings.at(k);
		}
	}
	return settings;
}

void install_settings(const WorldSettings& settings) {
	auto current = capture_settings();
	for (const auto& [key, fallback] : original_settings) {
		const auto& value = settings.count(key) ? settings.at(key) : fallback;
		if (current.at(key) != value) {
			setting_row(key, value, true);
			game()->set_all_dirty();
		}
	}
}

void settings_saved() {
	ed.saved_settings = authored_settings();
	ed.settings_dirty = false;
}

bool modified_world() {
	return ed.dirty || ed.settings_dirty;
}
