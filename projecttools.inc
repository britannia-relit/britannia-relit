// File dialogs may complete on another thread. Only the main thread touches
// the game, selection, archives or world stack.
struct Transfer {
	std::mutex guard;
	bool       pending = false, ready = false, writing = false;
	string     file, error, payload;
};

Transfer transfer;

void SDLCALL chosen_file(void*, const char* const* files, int) {
	std::lock_guard<std::mutex> hold(transfer.guard);
	if (!files) {
		transfer.error = SDL_GetError();
	} else if (*files) {
		transfer.file = *files;
	}
	transfer.ready = true;
}

void atomic_copy(const fs::path& dest, const string& contents) {
	auto temp = dest;
	temp += ".relit-" + to_string(SDL_GetTicksNS()) + ".tmp";
	try {
		std::ofstream out;
		out.exceptions(std::ios::badbit | std::ios::failbit);
		out.open(temp, std::ios::binary);
		out.write(contents.data(), contents.size());
		out.close();
		fs::rename(temp, dest);
	} catch (...) {
		std::error_code ec;
		fs::remove(temp, ec);
		throw;
	}
}

void project_dialog(bool writing) {
	static const SDL_DialogFileFilter filters[] = {
			{"Relit world",                     "world"},
            {"Relit parts", "layer;terrain;look;prefab"}
    };
	{
		std::lock_guard<std::mutex> hold(transfer.guard);
		require_layer(!transfer.pending, "Close the file picker first");
		if (writing) {
			auto stack       = saved_snapshot();
			stack.info       = ed.properties;
			transfer.payload = world_payload(stack);
		}
		transfer.pending = true;
		transfer.writing = writing;
	}
	if (writing) {
		SDL_ShowSaveFileDialog(chosen_file, nullptr, SDL_GetKeyboardFocus(), filters, 1, "My world.world");
	} else {
		SDL_ShowOpenFileDialog(chosen_file, nullptr, SDL_GetKeyboardFocus(), filters, authoring ? 2 : 1, nullptr, false);
	}
}

void player_load(const fs::path& path);

void finish_transfer() {
	string file, error, payload;
	bool   writing;
	{
		std::lock_guard<std::mutex> hold(transfer.guard);
		if (!transfer.ready) {
			return;
		}
		file.swap(transfer.file);
		error.swap(transfer.error);
		payload.swap(transfer.payload);
		writing          = transfer.writing;
		transfer.pending = transfer.ready = false;
	}
	require_layer(error.empty(), error);
	if (file.empty()) {
		return;
	}
	fs::path path(file);
	if (!authoring) {
		require_layer(!writing && lower(path.extension().string()) == ".world", "Choose a .world file");
		auto     stack = read_stack(path);
		fs::path local = path;
		if (!fs::equivalent(path.parent_path(), layer_dir()) || path.extension() != ".world") {
			local = write_stack(stack, path.stem().string().substr(0, 50));
		}
		list_files();
		player_load(local);
		return;
	}
	if (writing) {
		if (path.extension() != ".world") {
			path += ".world";
		}
		require_layer(!fs::exists(path), "Choose a new file name to keep the previous version");
		atomic_copy(path, payload);
		notice("Exported " + path.filename().string());
		return;
	}
	const string ext = lower(path.extension().string());
	require_layer(
			ext == ".world" || ext == ".prefab" || ext == ".layer" || ext == ".terrain" || ext == ".look",
			"Choose a Relit world, layer, prefab, terrain or look file");
	auto stack = read_stack(path);
	if (ext == ".prefab") {
		read_prefab(path);
	}
	auto name  = path.stem().string().substr(0, 50);
	auto local = write_stack(stack, name, ext);
	ed.tools   = false;
	if (ext == ".prefab") {
		group_action(OpenPrefabs);
	} else {
		open_worlds();
		ed.browse_parts = ext != ".world";
		list_files();
		review_file(local);
	}
	notice("Imported " + local.filename().string());
}

fs::path recovery_file() {
	return fs::path(project()) / "recovery"
		   / (string(base_id())
			  + (SDL_getenv("RELIT_LAYER_PLAY") && string(SDL_getenv("RELIT_LAYER_PLAY")) == "1" ? "-play" : "-editor") + ".world");
}

fs::path pending_snapshot() {
	return recovery_file().string() + ".pending";
}

void clear_pending_snapshot() {
	std::error_code ec;
	fs::remove(pending_snapshot(), ec);
	ed.last_recovery.clear();
	ed.next_recovery = 0;
}

void offer_recovery() {
	std::error_code ec;
	if (!fs::is_regular_file(pending_snapshot(), ec) || !fs::is_regular_file(recovery_file(), ec)) {
		return;
	}
	// Keep an interrupted session safe even if the user edits before recovering.
	try {
		auto saved = write_stack(read_stack(recovery_file()), "Recovered");
		clear_pending_snapshot();
		notice("Recovered unsaved work   /   W to open " + saved.filename().string());
		std::cout << "[world] Recovered unsaved work in " << saved << std::endl;
	} catch (const std::exception& e) {
		notice(Hd_text::fit(e.what(), 15, 680));
	}
}

bool new_properties() {
	auto& p        = ed.properties;
	auto& previous = ed.stack.info;
	return ed.tools
		   && (p.text != previous.text || p.start != previous.start || p.image != previous.image
			   || (p.start && (p.hour != previous.hour || p.minute != previous.minute || p.weather != previous.weather)));
}

void apply_properties() {
	if (!new_properties()) {
		return;
	}
	auto old = snapshot(), next = old;
	next.info = ed.properties;
	change_stack(std::move(old), std::move(next));
}

bool ready();

void project_tick() {
	try {
		finish_transfer();
		if ((!modified_world() && !new_properties()) || ed.manager.page == Page::Restore || ed.manager.page == Page::Preview
			|| ed.sculpt.drawing || ed.painting || ed.painting_items || ed.group.dragging || !ready()) {
			return;
		}
		const auto now = SDL_GetTicks();
		if (now < ed.next_recovery) {
			return;
		}
		const auto* seconds = SDL_getenv("RELIT_AUTOSAVE_SECONDS");
		ed.next_recovery    = now + 1000 * std::clamp(seconds ? std::atoi(seconds) : 120, 1, 3600);
		auto stack          = saved_snapshot();
		if (ed.tools) {
			stack.info = ed.properties;
		}
		auto payload = world_payload(stack);
		if (payload == ed.last_recovery) {
			return;
		}
		auto dest = recovery_file();
		fs::create_directories(dest.parent_path());
		if (fs::exists(dest)) {
			auto prior = dest;
			prior += ".previous";
			fs::copy_file(dest, prior, fs::copy_options::overwrite_existing);
		}
		atomic_copy(dest, payload);
		atomic_copy(pending_snapshot(), "unsaved\n");
		ed.last_recovery = std::move(payload);
		std::cout << "[world] Recovery saved " << dest << std::endl;
	} catch (const std::exception& e) {
		notice(Hd_text::fit(e.what(), 15, 680));
	}
}

void check_project() {
	auto  stack  = snapshot();
	auto  view   = compose(stack);
	auto& issues = ed.issues;
	issues.clear();
	ed.issue_page = 0;
	auto report   = [&](Tile_coord p, const string& message) {
		if (issues.size() < 250) {
			issues.emplace_back(p, message);
		}
	};
	std::map<TileKey, int>                   painted;
	std::map<std::tuple<int, int, int>, int> solids;
	std::map<std::pair<int, int>, bool>      walking;
	auto                                     clear = [&](int x, int y) {
		if (x < 0 || y < 0 || x >= c_num_tiles || y >= c_num_tiles) {
			return false;
		}
		auto [it, first] = walking.emplace(std::make_pair(x, y), false);
		if (first) {
			Tile_coord p(x, y, 0);
			ensure(game()->get_map(), p);
			auto* obj  = Game_object::find_blocking(p);
			it->second = (obj && (obj->as_actor() || obj->get_info().is_door())) || !Map_chunk::is_blocked(p, 3, MOVE_WALK, 0, 0);
		}
		return it->second;
	};
	for (const auto& l : stack.layers) {
		if (l.visible && !(stack.hidden & bit(FloorsPart))) {
			for (auto& d : l.data) {
				auto& e = d.edit;
				if (e.map != ed.map) {
					continue;
				}
				for (auto& f : e.tiles) {
					if (++painted[{e.map, f.x, f.y}] == 2) {
						report({f.x, f.y, 0}, "Overlapping floor layers");
					}
				}
			}
		}
	}
	// Flood-fill changed walkable floor patches. Doors are traversable
	// here and get a separate clearance check below.
	std::set<std::pair<int, int>> rooms;
	for (const auto& [key, f] : view.floors) {
		if (std::get<0>(key) == ed.map && clear(f.x, f.y)) {
			rooms.emplace(f.x, f.y);
		}
		if (rooms.size() >= 65536) {
			report({f.x, f.y, 0}, "Large map. Room checks limited to 65536 tiles");
			break;
		}
	}
	while (!rooms.empty()) {
		std::vector<std::pair<int, int>> region{*rooms.begin()};
		rooms.erase(rooms.begin());
		bool exit = false;
		for (size_t i = 0; i < region.size(); ++i) {
			auto [x, y] = region[i];
			for (auto [u, v] : {
						 std::pair{ 1,  0},
                         {-1,  0},
                         { 0,  1},
                         { 0, -1}
            }) {
				if (rooms.erase({x + u, y + v})) {
					region.emplace_back(x + u, y + v);
				} else if (!view.floors.count({ed.map, x + u, y + v}) && clear(x + u, y + v)) {
					exit = true;
				}
			}
		}
		if (!exit && region.size() >= 4) {
			report({region[0].first, region[0].second, 0}, "Enclosed floor has no walkable exit");
		}
	}
	for (auto& [key, d] : view.objects) {
		auto& e = d->edit;
		if (!e.after.present || e.map != ed.map) {
			continue;
		}
		auto p = e.after.tile;
		if (e.egg) {
			auto& v = *e.egg;
			if (!v.muted
				&& ((v.type() == Egg_object::teleport && (v.a & 255) == 255)
					|| (v.type() == Egg_object::intermap && (v.a & 255) == ed.map))
				&& v.c == 0) {
				int x = (v.a >> 8) % 12 * 256 + (v.b & 255), y = (v.a >> 8) / 12 * 256 + (v.b >> 8);
				if (!clear(x, y)) {
					report(p, "Blocked teleport destination");
				}
			}
			continue;
		}
		if (e.new_person) {
			const auto& routine = e.new_person->routine;
			for (int i = 0; i < (routine.daily ? 4 : 1); ++i) {
				auto& activity = routine.slots[i];
				if (activity.points.empty()) {
					continue;
				}
				std::vector<Tile_coord>       queue{p};
				std::set<std::pair<int, int>> reached{
						{p.tx, p.ty}
                };
				int limit = std::min(8192, static_cast<int>(activity.points.size()) * 1024 + 1024);
				for (size_t k = 0; k < queue.size() && int(queue.size()) < limit; ++k) {
					auto from = queue[k];
					for (auto [u, v] : {
								 std::pair{ 1,  0},
                                 {-1,  0},
                                 { 0,  1},
                                 { 0, -1}
                    }) {
						int x = from.tx + u, y = from.ty + v;
						if (!reached.count({x, y}) && clear(x, y)) {
							reached.emplace(x, y);
							queue.emplace_back(x, y, 0);
						}
					}
				}
				for (auto stop : activity.points) {
					if (!reached.count({stop.tx, stop.ty})) {
						report(stop, e.new_person->name + "   /   Check route to stop");
					}
				}
			}
			continue;
		}
		Item   id{d->shape, e.after.frame};
		string name = label(id.shape);
		if (!id.sprite()) {
			report(p, "Missing art for " + name);
			continue;
		}
		if (id.info().is_door()) {
			bool accessible = false;
			for (int i = 0; i < std::max(id.w(), id.h()); ++i) {
				if (id.w() > 1 ? clear(p.tx - i, p.ty - 1) && clear(p.tx - i, p.ty + 1)
							   : clear(p.tx - 1, p.ty - i) && clear(p.tx + 1, p.ty - i)) {
					accessible = true;
				}
			}
			if (!accessible) {
				report(p, "Door has no clear approach on both sides");
			}
			continue;
		}
		if (d->behaviour || !id.info().is_solid() || !id.height()) {
			continue;
		}
		bool overlap = false, supported = !p.tz;
		for (int x = p.tx - id.w() + 1; x <= p.tx; ++x) {
			for (int y = p.ty - id.h() + 1; y <= p.ty; ++y) {
				if (x < 0 || y < 0) {
					continue;
				}
				for (int z = p.tz; z < p.tz + id.height(); ++z) {
					auto [at, first] = solids.emplace(std::make_tuple(x, y, z), id.shape);
					if (!first) {
						// The placement tool allows sconces to occupy the wall.
						const int other = at->second;
						if (!((id.shape == 435 && category(other) == Walls) || (other == 435 && category(id.shape) == Walls))) {
							overlap = true;
						}
					}
				}
				if (!supported && Game_object::find_blocking({x, y, p.tz - 1})) {
					supported = true;
				}
			}
		}
		if (overlap) {
			report(p, "Solid objects overlap   /   " + name);
		}
		if (!supported && delta_part(*d) == Furniture) {
			report(p, "Check support under " + name);
		}
	}
	ed.checking = true;
	std::cout << "[world] Check complete   /   " << issues.size() << (issues.size() == 1 ? " warning" : " warnings") << std::endl;
}

void project_action(int a) {
	try {
		if (ed.closing) {
			if (a == ExitCancel) {
				ed.closing = false;
				return;
			}
			if (a == ExitSave) {
				ed.closing = false;
				apply_properties();
				save_layer("");
				if (modified_world()) {
					return;
				}
			} else if (a != ExitDiscard) {
				return;
			}
			clear_pending_snapshot();
			quitting_time = QUIT_TIME_YES;
			return;
		}
		typing(false);
		ed.info_field = -1;
		if (a == ProjectTools) {
			ed.properties = ed.stack.info;
			ed.tools      = true;
			ed.checking   = false;
		} else if (a == ProjectBack) {
			if (ed.checking) {
				ed.checking = false;
			} else {
				apply_properties();
				ed.tools = false;
			}
		} else if (a == InfoSave) {
			apply_properties();
			ed.tools     = false;
			ed.save_name = ed.properties.text[0];
			save_layer(ed.save_name);
			if (!modified_world()) {
				open_worlds();
			}
		} else if (a >= InfoFirst && a < InfoFirst + 4) {
			ed.info_field = a - InfoFirst;
			typing(true);
		} else if (a == StartHere) {
			auto p = game()->get_main_actor()->get_tile();
			require_layer(ed.map == 0 && p.tz == 0, "Choose ground level on the main map");
			ed.properties.start  = p;
			ed.properties.hour   = game()->get_clock()->get_hour();
			ed.properties.minute = game()->get_clock()->get_minute();
		} else if (a == NextWeather) {
			ed.properties.weather = (ed.properties.weather + 2) % 8 - 1;
		} else if (a == ClearStart) {
			ed.properties.start.reset();
		} else if (a == UseStart) {
			apply_properties();
			visit_start(ed.properties);
			cancel();
		} else if (a == CaptureShot) {
			auto pixels = game()->get_win()->mini_screenshot();
			require_layer(bool(pixels), "No preview available");
			string       img;
			const string hex = "0123456789abcdef";
			for (int i = 0; i < 96 * 60; ++i) {
				img += hex[pixels[i] >> 4];
				img += hex[pixels[i] & 15];
			}
			ed.properties.image = std::move(img);
		} else if (a == RunChecks) {
			check_project();
		} else if (a == IssuePrev) {
			ed.issue_page = std::max(0, ed.issue_page - 1);
		} else if (a == IssueNext) {
			ed.issue_page = std::min(std::max(0, int(ed.issues.size()) - 1) / 8, ed.issue_page + 1);
		} else if (a >= IssueFirst && a < IssueFirst + 8) {
			auto pos = ed.issues.at(ed.issue_page * 8 + a - IssueFirst).first;
			apply_properties();
			chart_jump(pos);
			cancel();
		} else if (a == ExportFile || a == ImportFile) {
			apply_properties();
			project_dialog(a == ExportFile);
		} else if (a == OpenFolder) {
			auto path = fs::absolute(layer_dir()).generic_string();
#ifdef _WIN32
			path = "/" + path;
#endif
			require_layer(SDL_OpenURL(("file://" + path).c_str()), "Could not open the worlds folder");
		} else if (a == RecoverWorld) {
			apply_properties();
			auto path = recovery_file();
			require_layer(fs::is_regular_file(path), "No recovery snapshot yet");
			auto local = write_stack(read_stack(path), "Recovered");
			ed.tools   = false;
			open_worlds();
			review_file(local);
		}
	} catch (const std::exception& e) {
		notice(Hd_text::fit(e.what(), 15, 660));
	}
}

void project_key(const SDL_KeyboardEvent& k) {
	if (ed.closing) {
		if (k.repeat) {
			return;
		}
		if (k.key == SDLK_D) {
			project_action(ExitDiscard);
		}
		if (k.key == SDLK_S) {
			project_action(ExitSave);
		}
		if (k.key == SDLK_ESCAPE) {
			project_action(ExitCancel);
		}
		return;
	}
	if (k.key == SDLK_ESCAPE) {
		project_action(ProjectBack);
	} else if (k.key == SDLK_TAB) {
		project_action(InfoFirst + (ed.info_field + 1) % 4);
	} else if (k.key == SDLK_BACKSPACE && ed.info_field >= 0) {
		auto& s = ed.properties.text[ed.info_field];
		if (!s.empty()) {
			s.pop_back();
		}
	} else if (k.key == SDLK_RETURN && !k.repeat && !ed.checking) {
		project_action(InfoSave);
	}
}
