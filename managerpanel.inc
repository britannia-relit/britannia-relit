string display_world(const string& name) {
	return name.empty() ? "Original" : name;
}

string world_name(const string& filename) {
	return filename.empty() ? "Original" : fs::path(filename).stem().string();
}

string load_label(const Manager& m) {
	if (m.original) {
		return "Open original";
	}
	if (m.whole) {
		return "Open world";
	}
	if (m.mask && !(m.mask & ~look_parts)) {
		return "Apply settings";
	}
	if (m.replace) {
		return "Replace parts";
	}
	return (m.mask & ~data_parts) ? "Apply changes" : "Add layers";
}

#include "changepanel.inc"

void new_world_panel(Canvas& c) {
	constexpr int width = 614, height = 346;
	auto [x, y]    = pane_position(NewWorldPane, (ed.width - width) / 2, (ed.height - height) / 2, width, height);
	const int left = x + 24;
	c.rect(0, 0, ed.width, ed.height, 0x99040e10);
	box(c, x, y, width, height, 0xff142323, border);
	pane_header(c, NewWorldPane, 56);
	text(c, x + 42, y + 14, "Create new Black Gate world", 24, gold, Hd_text::title);
	button_box(c, x + 554, y + 12, 36, 32, ManageBack, "X");
	c.rect(left, y + 56, width - 48, 1, border);
	text(c, left, y + 72, "Start with the original Black Gate map and settings.", 17, ivory, Hd_text::bold);
	text(c, left, y + 101, "Your new world starts with one empty layer for your edits.", 16, ivory);
	text(c, left, y + 145, "World name", 15, teal, Hd_text::bold);
	box(c, left, y + 171, width - 48, 43, ink, gold);
	ed.buttons.push_back({left, y + 171, width - 48, 43, LayerName});
	auto&  name  = ed.manager.new_name;
	string shown = name + "|";
	while (Hd_text::width(shown, 17) > 467) {
		shown.erase(0, 1);
	}
	text(c, left + 13, y + 182, shown, 17, ivory);
	text(c, x + 525, y + 183, ".world", 16, muted);
	text(c, left, y + 227,
		 Hd_text::fit(
				 ed.world_hint.empty() ? "Up to 36 letters, numbers, spaces, hyphens or underscores." : ed.world_hint, 14,
				 width - 48),
		 14, ed.world_hint.empty() ? muted : red);
	bool backup = modified_world();
	text(c, left, y + 253,
		 backup ? "Your unsaved edits will be saved in a separate backup first." : "Your existing world files will stay intact.",
		 15, backup ? gold : muted);
	button_box(c, x + 232, y + 292, 132, 36, ManageBack, "Cancel   Esc");
	button_box(c, x + 374, y + 292, 216, 36, ManageCreateWorld, "Create and open", true);
}

void manager_panel(Canvas& c) {
	auto&            m = ed.manager;
	if (m.page == Page::NewWorld) {
		new_world_panel(c);
		return;
	}
	if (m.guide) {
		change_panel(c, *m.guide);
		return;
	}
	bool visiting      = m.page == Page::Preview;
	auto [x, y]        = visiting ? pane_position(VisitPane, (ed.width - 850) / 2, ed.height - 78, 850, 56)
								  : pane_position(WorldPane, (ed.width - 850) / 2, (ed.height - 522) / 2, 850, 522);
	const int        l = x + 22, r = x + 435;
	constexpr uint32 custom = 0xff87d8a1, inherited = 0xff92cafa;
	if (m.page == Page::Preview) {
		int b = y;
		box(c, x, b, 850, 56, 0xef142323, teal);
		pane_header(c, VisitPane, 56);
		string caption = m.compare          ? "Original   /   Release V to return"
						 : m.original       ? "Preview original map"
						 : m.source.empty() ? "Preview selected components"
											: load_label(m) + "   /   " + world_name(m.source.filename().string());
		text(c, x + 42, b + 18, Hd_text::fit(ed.world_hint.empty() ? caption : ed.world_hint, 16, 495), 16,
			 ed.world_hint.empty() ? gold : red);
		if (!m.compare && (m.original || !m.source.empty())) {
			button_box(c, x + 546, b + 10, 118, 36, ManageApply, ed.pending == ManageApply ? "Discard edits" : "Apply", true);
		}
		button_box(c, x + 675, b + 10, 155, 36, ManageRevert, "Revert   Esc");
		return;
	}
	c.rect(0, 0, ed.width, ed.height, 0x99040e10);
	box(c, x, y, 850, 522, 0xff142323, border);
	pane_header(c, WorldPane, 56);
	c.rect(l, y + 57, 806, 1, border);
	c.rect(l, y + 458, 806, 1, border);
	string hint;
	if (m.page == Page::Review) {
		string source = world_name(m.source.filename().string());
		button_box(c, x + 534, y + 13, 165, 32, ShowChanges, "Map");
		text(c, x + 40, y + 15, m.whole ? "Compare worlds" : "Review changes", 24, gold, Hd_text::title);
		button_box(c, x + 712, y + 13, 115, 32, ManageBack, "Back   Esc");
		string summary = m.original ? "Return to the original map and its settings. Your saved files will stay intact."
						 : m.whole  ? "Open the complete world with its own layers, terrain and settings."
						 : !(m.mask & ~look_parts) ? "Use this file’s settings. The map and its objects stay in place."
						 : m.replace ? "Replace only the terrain changes included in this file. Keep the rest of the world."
									 : "Add this file’s layers on top of the open world. Existing layers stay in place.";
		if (!m.whole && !m.replace && (m.mask & ~data_parts) && (m.mask & data_parts)) {
			summary = "Add the file’s layers and apply its settings to the open world.";
		}
		if (m.whole && m.contents.info.present()) {
			const auto& fields      = m.contents.info.text;
			string      description = fields[0];
			if (!fields[1].empty()) {
				description += "   /   " + fields[1];
			}
			if (!fields[2].empty()) {
				description += "   /   v" + fields[2];
			}
			if (!fields[3].empty()) {
				description += "   /   " + fields[3];
			}
			text(c, l, y + 58, Hd_text::fit(description, 15, 805), 15, gold);
		}
		text(c, l, y + 82, Hd_text::fit(summary, 16, 805), 16, ivory);
		int a = x + 244, b = x + 534;
		text(c, a, y + 121, "OPEN NOW", 14, muted, Hd_text::bold);
		text(c, b, y + 121, m.whole ? "AFTER OPENING" : "AFTER APPLYING", 14, teal, Hd_text::bold);
		text(c, a, y + 145, Hd_text::fit(world_name(current_title()), 18, 264, Hd_text::bold), 18, ivory, Hd_text::bold);
		text(c, b, y + 145, Hd_text::fit(source, 18, 276, Hd_text::bold), 18, teal, Hd_text::bold);
		for (int i = 0; i < 6; ++i) {
			int  row  = y + 182 + i * 29;
			bool keep = !m.whole && !(m.mask & overview_masks[i]);
			if (i >= 4) {
				const char* key = i == 4 ? "look" : "weather";
				keep = ed.overview.settings.at(key) == m.result.settings.at(key) && ed.overview.rows[i] == m.result.rows[i];
			} else if (ed.overview.rows[i] == "Original" && m.result.rows[i] == "Original") {
				keep = true;
			}
			if (i % 2 == 0) {
				c.rect(l, row - 3, 806, 27, ink, 3);
			}
			text(c, l + 8, row, overview_names[i], 15, ivory);
			text(c, a, row, ed.overview.rows[i], 15, muted);
			string value = m.result.rows[i];
			if (i >= 4 && value == "Custom" && ed.overview.rows[i] == "Custom") {
				value = "Different settings";
			}
			text(c, b, row, keep ? "Unchanged" : value, 15, keep ? muted : teal);
		}
		bool discard = m.whole && modified_world();
		text(c, l, y + 365,
			 discard   ? "Opening this world will discard unsaved changes. Go back to save a copy first."
			 : m.whole ? "Your party stays in place. Saved world files are kept."
					   : "You can undo this change in Layers. Save a copy to keep it.",
			 14, discard ? gold : muted);
		if (!m.original) {
			button_box(c, l, y + 405, 152, 36, ManageOptions, "Choose parts");
			if (m.source.extension() == ".world") {
				button_box(c, l + 160, y + 405, 185, 36, ManageDefault, "Set play default");
			}
		}
		button_box(c, x + 490, y + 405, 135, 36, ManagePreview, "Preview");
		button_box(
				c, x + 635, y + 405, 192, 36, ManageApply, ed.pending == ManageApply ? "Discard edits & open" : load_label(m),
				true);
		auto next = [&](int mode) {
			return (m.whole && ed.active && mode == Resume) ? source : world_name(startup_file(mode));
		};
		hint = "Next launch     Play  /  " + next(startup.play) + "       Editor  /  " + next(startup.edit);
		if (ed.hover == ManageDefault) {
			hint = (startup.edit == DefaultWorld ? "Play and Editor will both start in " : "Play will start in ") + source
				   + ". The open world stays as it is.";
		}
	} else if (m.page == Page::Restore) {
		text(c, x + 40, y + 15, "Which world should this game use?", 25, gold, Hd_text::title);
		text(c, l, y + 82, "The world in your game save differs from the current world.", 18, ivory);
		text(c, l, y + 114, "Your character and quest progress come from the game save in either case.", 15, muted);
		for (int i = 0; i < 2; ++i) {
			int a = i ? r : l;
			box(c, a, y + 168, 391, 205, ink, i ? border : teal);
			text(c, a + 17, y + 190, i ? "Current world" : "Game save", 18, teal, Hd_text::bold);
			auto name = i ? m.source.filename().string() : pending_world.name;
			if (!i && pending_world.modified) {
				name = name.empty() ? "Unsaved world" : name + " + edits";
			}
			text(c, a + 17, y + 230, Hd_text::fit(display_world(name), 16, 355), 16, ivory);
			text(c, a + 17, y + 260, i ? "Use the version selected for this session." : "Includes edits present when you saved.",
				 14, muted);
			button_box(
					c, a + 17, y + 306, 355, 41, i ? ManageLive : ManageSaved, i ? "Use current world" : "Use saved version", !i);
		}
		button_box(c, l, y + 400, 210, 35, RestoreBase, "Use Original instead");
		hint = "This choice only affects this game. Startup settings stay the same.";
	} else {
		bool current = m.source.empty();
		text(c, x + 40, y + 15,
			 m.page == Page::Startup ? "Startup"
			 : current               ? "Current world"
									 : "Choose parts",
			 25, gold, Hd_text::title);
		button_box(c, x + 712, y + 13, 115, 32, ManageBack, m.from_details ? "Compact" : "Back   Esc");
		if (m.page == Page::Startup) {
			text(c, l, y + 79, "What opens next time?", 20, teal, Hd_text::bold);
			text(c, l, y + 113, "Select one option per row. Changes are saved immediately. Your open world stays in place.", 15,
				 muted);
			for (int i = 0; i < 2; ++i) {
				int b = y + 159 + i * 100, mode = i ? startup.edit : startup.play;
				text(c, l, b + 9, i ? "Editor" : "Play", 17, ivory, Hd_text::bold);
				for (int j = 0; j < 3; ++j) {
					int    left  = l + 106 + 235 * j;
					string label = j == Original ? "Original map" : j == DefaultWorld ? "Fixed world" : "Last editor version";
					if (j == DefaultWorld && startup.pinned.empty()) {
						box(c, left, b, 225, 38, ink, border);
						text(c, left + 38, b + 10, "No fixed world yet", 14, muted);
					} else {
						button_box(c, left, b, 225, 38, (i ? ManageEditMode : ManagePlayMode) + j, label, mode == j);
					}
				}
				auto file    = startup_file(mode);
				bool missing = startup_missing(mode);
				text(c, l + 107, b + 48,
					 Hd_text::fit((missing ? "Missing file   /   " : "Will open   /   ") + world_name(file), 15, 683), 15,
					 missing ? red : ivory);
			}
			c.rect(l, y + 355, 806, 1, border);
			text(c, l, y + 376, "Fixed world", 15, teal, Hd_text::bold);
			text(c, l + 140, y + 376, Hd_text::fit(startup.pinned.empty() ? "None" : world_name(startup.pinned), 15, 440), 15,
				 ivory);
			if (!startup.pinned.empty()) {
				button_box(c, x + 635, y + 368, 192, 32, ManageUnpin, "Clear fixed world");
			}
			text(c, l, y + 415, "To choose a fixed world, select it in Saved worlds and click Set play default.", 15, muted);
			hint = "Last editor version follows your latest save or the world you open in the editor.";
		} else {
			string file = current ? current_title() : m.source.filename().string();
			text(c, l + 200, y + 22, Hd_text::fit(file, 16, current ? 365 : 300), 16, ivory);
			if (current && ed.active && !m.from_details) {
				button_box(c, x + 595, y + 13, 105, 32, DetailsCompact, "Compact");
			} else if (current) {
				text(c, x + 612, y + 23,
					 to_string(m.contents.layers.size()) + (m.contents.layers.size() == 1 ? " layer" : " layers"), 14, muted);
			} else if (m.mask) {
				button_box(c, x + 534, y + 13, 165, 32, ShowChanges, "Map");
			}
			button_box(c, l, y + 72, 73, 30, ManageAll, "All");
			button_box(c, l + 81, y + 72, 76, 30, ManageNone, "None");
			if (!current) {
				if (m.available & data_parts) {
					button_box(c, l + 185, y + 72, 165, 30, ManageReplace, "Replace selected", m.replace);
					button_box(c, l + 358, y + 72, 146, 30, ManageImport, "Add on top", !m.replace);
				}
				text(c, x + 562, y + 79, "Unchecked parts stay in place.", 14, muted);
			} else {
				text(c, l + 187, y + 79, "Select parts to preview, export or reset.", 15, muted);
			}
			const char* names[] = {"Terrain generation", "Height changes", "Painted textures",     "Floors",
								   "Buildings",          "Furnishings",    "Light sources",        "Creatures",
								   "NPCs and schedules", "Vegetation",     "Lighting and effects", "Weather and seasons",
								   "Trigger eggs"};
			auto        group   = [&](int a, int b, int index, const string& name) {
				int  mask  = part_groups[index];
				auto color = ed.hover == ManageGroup + index ? gold : teal;
				text(c, a, y + b, name, 14, color, Hd_text::bold);
				ed.buttons.push_back({a, y + b - 4, 252, 24, ManageGroup + index});
				if (current) {
					layer_eye(c, a + 331, y + b + 8, !(m.contents.hidden & mask), ManageVisible + index);
					layer_lock(c, a + 372, y + b + 8, m.contents.locked & mask, ManageLock + index);
				} else if (m.contents.hidden & mask) {
					text(c, a + 286, y + b, "Hidden", 13, gold);
				}
			};
			group(l, 114, 0, "TERRAIN");
			group(l, 256, 1, "ARCHITECTURE");
			group(r, 110, 2, "POPULATION");
			group(r, 198, 3, "ENVIRONMENT");
			group(r, 311, 4, "ATMOSPHERE");
			const int rows[] = {138, 174, 210, 280, 316, 352, 219, 131, 163, 250, 332, 363, 281};
			for (int i = 0; i < PartCount; ++i) {
				int    a = i < LightsPart ? l : r, b = y + rows[i];
				bool   selected = m.mask & bit(i), available = m.available & bit(i);
				bool   setting = !(data_parts & bit(i));
				bool   changed = m.modified & bit(i);
				string state   = available ? "Custom" : current ? "Original" : "Not included";
				uint32 color   = available ? custom : muted;
				if (setting) {
					const string key = i == Generation ? "terrain" : i == Look ? "look" : "weather";
					if (m.inherited & bit(i)) {
						state = "Inherited";
						color = inherited;
					} else if (available && m.contents.settings.at(key) == original_settings.at(key)) {
						state = "Original";
						color = muted;
					}
				} else if (available) {
					state = to_string(m.counts[i]) + " custom";
					if (m.visible[i] != m.counts[i]) {
						state = to_string(m.visible[i]) + " / " + to_string(m.counts[i]) + " shown";
						color = gold;
					}
				}
				if (changed) {
					state = "Modified";
					color = gold;
				}
				if (m.contents.hidden & bit(i)) {
					state = "Hidden";
					color = gold;
				}
				if (ed.hover == ManagePart + i && available) {
					if (!setting) {
						hint = to_string(m.counts[i]) + " records in total. " + to_string(m.counts[i] - m.visible[i])
							   + " in hidden layers.";
					} else {
						string             key = i == Generation ? "terrain" : i == Look ? "look" : "weather";
						std::istringstream input(m.contents.settings.at(key));
						int                n = 0, v = 0, t = 0;
						if (i == Generation) {
							Terrain::Params p;
							input >> n >> v >> p.hills >> p.foothills >> p.reach >> p.clear >> p.ramp;
							std::ostringstream info;
							info << "Relief " << n << "   /   " << (v ? "Raised" : "Shading only") << "   /   Hills " << p.hills
								 << "   /   Foothills " << p.foothills << "   /   Reach " << p.reach << "   /   Clearance "
								 << p.clear << "   /   Ramp " << p.ramp;
							hint = info.str();
						} else if (i == Look) {
							int    ao = 0, water = 0;
							string lut;
							input >> n >> v >> t >> ao >> water >> std::quoted(lut);
							hint = "Bloom " + to_string(n) + "   /   Tilt " + to_string(v) + "   /   Vignette " + to_string(t)
								   + "   /   Occlusion " + to_string(ao) + "   /   Grade " + (lut.empty() ? "None" : lut);
						} else {
							input >> n >> v >> t;
							hint = string(n ? "HD weather" : "Classic weather") + "   /   " + (v ? "Seasons on" : "Seasons off")
								   + "   /   Cloud mode " + to_string(t);
						}
					}
				}
				box(c, a, b, 392, i < LightsPart ? 32 : 29, available && ed.hover == ManagePart + i ? 0xff274342 : ink,
					selected ? 0xff43655a : border);
				box(c, a + 10, b + 9, 14, 14, selected ? teal : ink, available ? teal : border);
				if (selected) {
					c.rect(a + 14, b + 13, 6, 6, ink);
				}
				text(c, a + 34, b + 7, names[i], 14, available ? ivory : muted);
				text(c, a + 380 - Hd_text::width(state, 14), b + 7, state, 14, color);
				if (available || current) {
					ed.buttons.push_back({a, b, 392, i < LightsPart ? 32 : 29, ManagePart + i});
				}
			}
			if (current) {
				box(c, l, y + 403, 233, 36, ink, ed.typing ? gold : border);
				ed.buttons.push_back({l, y + 403, 233, 36, LayerName});
				text(c, l + 9, y + 412,
					 ed.save_name.empty() && !ed.typing ? "Export name or date"
														: Hd_text::fit(ed.save_name + (ed.typing ? "|" : ""), 15, 210),
					 15, muted);
				auto ext = selection_extension(m.mask);
				button_box(c, l + 241, y + 403, 159, 36, ManageExport, "Export " + ext);
				button_box(
						c, l + 435, y + 403, 174, 36, ManageReset, ed.pending == ManageReset ? "Confirm reset" : "Reset selected");
				if (hint.empty()) {
					hint = "Click a heading to select a group. The eye toggles visibility. The padlock protects edits.";
				}
			} else {
				text(c, l, y + 413,
					 !(m.mask & ~look_parts) ? "Apply checked settings only."
					 : m.replace             ? "Replace checked parts only. Keep the rest."
											 : "Add checked layers on top. Apply checked settings.",
					 15, ivory);
				button_box(c, x + 678, y + 403, 149, 36, ManageApply, load_label(m), true);
				if (hint.empty()) {
					hint = "Click a heading to select a group. Hover over settings to see their values.";
				}
			}
			button_box(c, current ? x + 664 : x + 543, y + 403, current ? 163 : 125, 36, ManagePreview, "Preview", current);
		}
	}
	text(c, l, y + 478, Hd_text::fit(ed.world_hint.empty() ? hint : ed.world_hint, 15, 800), 15,
		 ed.world_hint.empty() ? muted : red);
}
