// Black Gate playback. Keep the editor command dispatcher out of this path.
// A save carries its own composition. Opening it must work even when the
// source file was renamed or removed, and must never touch editor recovery.
void player_start() {
	ed.active = false;
	if (original_settings.empty()) {
		original_settings = capture_settings();
	} else {
		// A load can replace an active custom look. Keep the same baseline
		// so returning to Original restores the player's own settings.
		install_settings(original_settings);
	}
	read_preferences();
	if (!pending_world.body.empty()) {
		try {
			std::istringstream input(pending_world.body);
			auto               stack = parse_stack(input);
			require_layer(pending_world.name.empty() || local_world(pending_world.name), "Invalid world name in game save");
			restore_egg_progress(stack);
			auto path = pending_world.name.empty() ? fs::path{} : layer_dir() / pending_world.name;
			replace_world(std::move(stack), path, true);
			notice("Restored game save's world   /   " + (path.empty() ? "Original Black Gate" : ed.active_world));
		} catch (const std::exception& e) {
			notice(string("Could not restore world   /   ") + e.what());
		}
		pending_world = {};
		return;
	}
	// A standalone installation starts with the original campaign. Respect
	// an explicit Play default chosen in a shared World Builder library.
	auto name = startup_file(startup.play);
	if (!name.empty()) {
		switch_layer(layer_dir() / name, true);
		if (!ed.source_path.empty() && ed.stack.info.start) {
			try {
				visit_start(ed.stack.info);
			} catch (const std::exception& e) {
				notice(e.what());
			}
		}
	}
}

void player_library() {
	ed.worlds = true;
	ed.world_hint.clear();
	ed.layer_page = 0;
	try {
		fs::create_directories(layer_dir());
		list_files();
	} catch (const std::exception& e) {
		ed.world_hint = e.what();
	}
	std::cout << "[world] Player worlds   /   " << ed.world_files.size() << (ed.world_files.size() == 1 ? " file" : " files")
			  << std::endl;
}

void player_load(const fs::path& path) {
	// Reconcile validates the complete change and rolls back on failure.
	// The player never writes CURRENT, the original world, or project history.
	replace_world(read_stack(path), path, true);
	ed.worlds     = true;
	ed.layer_page = 0;
	ed.world_hint = ed.message;
	ed.until      = 0;
}

void player_action(int id) {
	try {
		if (id == WorldClose) {
			ed.worlds = false;
			ed.buttons.clear();
			ed.until = 0;
		} else if (id == RestoreBase) {
			player_load({});
		} else if (id == ImportFile) {
			project_dialog(false);
		} else if (id == WorldPrev || id == WorldNext) {
			int last      = std::max(0, int(ed.world_files.size()) - 1) / files_page;
			ed.world_page = std::clamp(ed.world_page + (id == WorldPrev ? -1 : 1), 0, last);
		} else if (id == LayerPrev || id == LayerNext) {
			ed.layer_page = std::clamp(ed.layer_page + (id == LayerPrev ? -1 : 1), 0, last_layer_page());
		} else if (id >= ManageFile && id < ManageFile + files_page) {
			auto path = ed.world_files.at(ed.world_page * files_page + id - ManageFile);
			player_load(path);
		} else if (id >= SeeLayer && id < SeeLayer + layer_rows && !ed.active_world.empty()) {
			int   index  = int(ed.stack.layers.size()) - 1 - ed.layer_page * layer_rows - (id - SeeLayer);
			auto  before = snapshot(), next = before;
			auto& row   = next.layers.at(index);
			row.visible = !row.visible;
			auto label  = row.name + (row.visible ? " visible" : " hidden");
			reconcile(before, next);
			set_stack(std::move(next));
			ed.world_hint = label + "   /   Save your game to keep this choice.";
			std::cout << "[world] Player layer   /   " << label << std::endl;
		}
	} catch (const std::exception& e) {
		ed.world_hint = string("World unchanged   /   ") + e.what();
		std::cout << "[world] " << ed.world_hint << std::endl;
	}
}

bool player_input(const SDL_Event& e) {
	if (!ed.started || !ready()) {
		return false;
	}
	if (e.type == SDL_EVENT_KEY_DOWN) {
		auto key      = e.key.key;
		bool shortcut = (e.key.mod & SDL_KMOD_CTRL) && (key == SDLK_L || key == SDLK_K);
		if (shortcut || (ed.worlds && key == SDLK_ESCAPE)) {
			if (!e.key.repeat) {
				if (ed.worlds) {
					player_action(WorldClose);
				} else {
					player_library();
				}
			}
			return true;
		}
		if (!ed.worlds || (e.key.mod & SDL_KMOD_ALT)) {
			return false;
		}
		if (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN) {
			player_action(key == SDLK_PAGEUP ? WorldPrev : WorldNext);
		}
		return true;
	}
	if (!ed.worlds) {
		return false;
	}
	if (e.type == SDL_EVENT_MOUSE_MOTION) {
		pointer(e.motion.x, e.motion.y, false);
		return false;
	}
	if (e.type == SDL_EVENT_MOUSE_WHEEL) {
		bool layers = ed.px >= ed.width / 2;
		if (e.wheel.y) {
			player_action(layers ? (e.wheel.y > 0 ? LayerPrev : LayerNext) : (e.wheel.y > 0 ? WorldPrev : WorldNext));
		}
		return true;
	}
	if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) {
		pointer(e.button.x, e.button.y, true);
		player_action(ed.hover);
	}
	return e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP || e.type == SDL_EVENT_TEXT_INPUT;
}

void player_panel(Canvas& c) {
	constexpr int w = 846, h = 484;
	int           x = (ed.width - w) / 2, y = (ed.height - h) / 2;
	int           l = x + 22, r = x + 438;
	c.rect(0, 0, ed.width, ed.height, 0x99040e10);
	box(c, x, y, w, h, 0xff142323, border);
	text(c, l, y + 15, "Worlds", 23, gold, Hd_text::title);
	text(c, l + 123, y + 21, "Black Gate", 15, muted);
	button_box(c, x + w - 150, y + 13, 128, 32, WorldClose, "Return   Esc");
	c.rect(l, y + 58, w - 44, 1, border);
	c.rect(x + w / 2, y + 71, 1, 349, border);
	text(c, l, y + 74, "WORLD LIBRARY", 14, teal, Hd_text::bold);
	button_box(c, l + 244, y + 66, 140, 31, ImportFile, "Import .world");
	bool original = ed.active_world.empty();
	button_box(c, l, y + 108, 384, 35, RestoreBase, "Original Black Gate", original);
	text(c, r, y + 74, "CURRENT WORLD", 14, teal, Hd_text::bold);
	string current = original ? "Original Black Gate" : fs::path(ed.active_world).stem().string();
	text(c, r, y + 108, Hd_text::fit(current, 19, 380, Hd_text::bold), 19, gold, Hd_text::bold);
	if (ed.world_files.empty()) {
		text(c, l, y + 174, "Import a .world file to play it here.", 15, muted);
	}
	if (original) {
		text(c, r, y + 164, "The original map has no custom layers.", 15, muted);
	}
	for (int row = 0; row < files_page; ++row) {
		int i = ed.world_page * files_page + row;
		if (i >= int(ed.world_files.size())) {
			break;
		}
		auto& path         = ed.world_files[i];
		int   b            = y + 150 + row * 38;
		bool  current_file = path == ed.source_path;
		box(c, l, b, 384, 34, ed.hover == ManageFile + row ? 0xff344844 : ink, current_file ? teal : border);
		text(c, l + 10, b + 8, Hd_text::fit(path.stem().string(), 15, 292), 15, current_file ? teal : ivory);
		text(c, l + 315, b + 9, current_file ? "Reload" : "Load", 14, current_file ? muted : teal, Hd_text::bold);
		ed.buttons.push_back({l, b, 384, 34, ManageFile + row});
	}
	for (int row = 0; !original && row < layer_rows; ++row) {
		int i = int(ed.stack.layers.size()) - 1 - ed.layer_page * layer_rows - row;
		if (i < 0) {
			break;
		}
		const auto& layer = ed.stack.layers[i];
		int         b     = y + 150 + row * 38;
		box(c, r, b, 384, 34, ed.hover == SeeLayer + row ? 0xff344844 : ink, border);
		layer_eye(c, r + 21, b + 17, layer.visible, SeeLayer + row);
		text(c, r + 44, b + 8, Hd_text::fit(layer.name, 15, 252), 15, layer.visible ? ivory : muted);
		text(c, r + 310, b + 9, layer.visible ? "Visible" : "Hidden", 14, layer.visible ? teal : muted, Hd_text::bold);
		ed.buttons.push_back({r, b, 384, 34, SeeLayer + row});
	}
	auto pages = [&](int left, int page, int last, int back, int next) {
		if (!last) {
			return;
		}
		button_box(c, left, y + 386, 40, 30, back, "<");
		text(c, left + 54, y + 392, to_string(page + 1) + " / " + to_string(last + 1), 14, ivory);
		button_box(c, left + 132, y + 386, 40, 30, next, ">");
	};
	pages(l, ed.world_page, std::max(0, int(ed.world_files.size()) - 1) / files_page, WorldPrev, WorldNext);
	pages(r, ed.layer_page, last_layer_page(), LayerPrev, LayerNext);
	c.rect(l, y + 427, w - 44, 1, border);
	string hint = "Click a layer to show or hide it. Save your game to keep your choices. The world file stays unchanged.";
	text(c, l, y + 446, Hd_text::fit(ed.world_hint.empty() ? hint : ed.world_hint, 14, w - 44), 14,
		 ed.world_hint.empty() ? muted : teal);
}
