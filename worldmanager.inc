// Startup preferences are independent of CURRENT (the editor's last version).
enum StartMode {
	Original,
	DefaultWorld,
	Resume
};

struct Startup {
	int    edit = Resume, play = Original;
	string pinned, last;
	bool   last_missing = false, pinned_missing = false;
};

Startup           startup;
const char* const mode_names[] = {"Original", "My default", "Resume last edit"};

fs::path preferences_path() {
	return fs::path(project()) / (string("START-") + base_id());
}

bool local_world(const string& name) {
	return !name.empty() && fs::path(name).filename() == name && fs::path(name).extension() == ".world";
}

void check_startup_files() {
	auto missing = [](const string& file) {
		std::error_code ec;
		return !file.empty() && !fs::is_regular_file(layer_dir() / file, ec);
	};
	startup.last_missing   = missing(startup.last);
	startup.pinned_missing = missing(startup.pinned);
}

bool startup_missing(int mode) {
	return mode == DefaultWorld ? startup.pinned_missing : mode == Resume && startup.last_missing;
}

void read_preferences() {
	startup = {};
	std::ifstream last(layer_pointer());
	std::getline(last, startup.last);
	if (!local_world(startup.last)) {
		startup.last.clear();
	}
	std::ifstream in(preferences_path());
	int           edit = 0, play = 0;
	string        name;
	if (in >> edit >> play >> std::quoted(name) && edit >= Original && edit <= Resume && play >= Original && play <= Resume) {
		startup.edit = edit;
		startup.play = play;
		if (local_world(name)) {
			startup.pinned = name;
		}
	}
	check_startup_files();
}

void store_preferences(const Startup& choice) {
	auto file = preferences_path(), tmp = file;
	tmp += ed.active ? ".editor.tmp" : ".play.tmp";
	std::ofstream out(tmp);
	out << choice.edit << ' ' << choice.play << ' ' << std::quoted(choice.pinned) << '\n';
	out.close();
	require_layer(bool(out), "Could not write startup preferences");
	fs::rename(tmp, file);
	startup = choice;
	check_startup_files();
	std::cout << "[world] Editor " << mode_names[choice.edit] << ", play " << mode_names[choice.play] << ", default "
			  << choice.pinned << std::endl;
}

// Summarise the visible composition once on entry, never per rendered frame.
constexpr const char* overview_names[] = {"Terrain", "Buildings & items", "NPCs & creatures", "Environment", "Lighting", "Weather"};
constexpr int overview_masks[] = {part_groups[0], part_groups[1], part_groups[2], part_groups[3], bit(Look), bit(WeatherPart)};

// Count the composed world, so overlapping floor and paint edits count
// once per tile and opposing height deltas can cancel across layers.
PartCounts visible_counts(LayerStack& stack) {
	PartCounts totals{};
	auto       view    = compose(stack);
	totals[FloorsPart] = view.floors.size();
	totals[Heights]    = view.heights.size();
	for (const auto& [id, delta] : view.objects) {
		++totals[delta_part(*delta)];
	}
	if (!(stack.hidden & bit(Paint))) {
		std::set<TileKey> painted;
		for (const auto& layer : stack.layers) {
			if (layer.visible) {
				for (const auto& [tile, pixels] : layer.textures) {
					painted.insert(tile);
				}
			}
		}
		totals[Paint] = painted.size();
	}
	return totals;
}

void count_effects(const WorldSettings& settings) {
	for (const auto& [key, value] : settings) {
		int part = setting_part(key);
		if (part == Look || part == WeatherPart) {
			ed.detail_counts[part] = !(ed.stack.hidden & bit(part)) && value != original_settings.at(key);
		}
	}
}

// Brush commits and history swaps touch only the edited corners or tiles.
// The texture journal holds the previous mask after a swap in either direction.
void update_detail_counts(const Edit& change, int sign) {
	if (ed.recount_details || !ed.details || (change.heights.empty() && change.textures.empty())) {
		ed.recount_details = true;
		return;
	}
	for (const auto& [key, delta] : change.heights) {
		int height = 0;
		for (const auto& layer : ed.stack.layers) {
			if (layer.visible) {
				height += height_at(layer.heights, key);
			}
		}
		ed.detail_counts[Heights] += (height != 0) - (height != sign * delta);
	}
	for (const auto& [key, old] : change.textures) {
		bool covered = std::any_of(ed.stack.layers.begin(), ed.stack.layers.end(), [&](const WorldLayer& layer) {
			return &layer != &ed.stack.layers[ed.stack.active] && layer.visible && layer.textures.count(key);
		});
		if (!covered) {
			ed.detail_counts[Paint] += int(active_textures().count(key)) - (old != Texels{});
		}
	}
}

void refresh_detail_counts() {
	if (!ed.recount_details || ed.sculpt.drawing) {
		return;
	}
	if (ed.changes.empty()) {
		ed.detail_counts = visible_counts(ed.stack);
	} else {
		auto current     = snapshot();
		ed.detail_counts = visible_counts(current);
	}
	count_effects(authored_settings());
	ed.recount_details = false;
}

WorldSummary summarize(LayerStack& stack) {
	WorldSummary result;
	auto         totals = visible_counts(stack);
	result.layers       = int(stack.layers.size());
	result.visible      = int(std::count_if(stack.layers.begin(), stack.layers.end(), [](const WorldLayer& layer) {
		return layer.visible;
	}));
	auto settings = effective_settings(stack);
	for (const auto& [key, value] : original_settings) {
		settings.emplace(key, value);
	}
	result.settings = settings;
	auto custom     = [&](const string& key) {
		return settings.count(key) && settings.at(key) != original_settings.at(key);
	};
	auto terrain   = totals[Heights] + totals[Paint];
	result.rows[0] = terrain             ? to_string(terrain) + (terrain == 1 ? " edit" : " edits")
					 : custom("terrain") ? "Custom hills"
										 : "Original";
	auto edits     = totals[Structures] + totals[FloorsPart] + totals[Furniture];
	result.rows[1] = edits ? to_string(edits) + (edits == 1 ? " edit" : " edits") : "Original";
	result.rows[2] = result.rows[3] = "Original";
	auto pair_count                 = [&](int row, int first, const string& name, int second, const string& other) {
		auto plural = [](size_t count, const string& noun) {
			return to_string(count) + " " + noun + (count == 1 ? "" : "s");
		};
		string label;
		if (totals[first]) {
			label = plural(totals[first], name);
		}
		if (totals[second]) {
			label += (label.empty() ? "" : ", ") + plural(totals[second], other);
		}
		if (!label.empty()) {
			result.rows[row] = label;
		}
	};
	pair_count(2, PeoplePart, "NPC", AnimalsPart, "creature");
	pair_count(3, LightsPart, "light", Vegetation, "plant");
	if (totals[EggsPart]) {
		auto& row = result.rows[3];
		row = (row == "Original" ? "" : row + ", ") + to_string(totals[EggsPart]) + (totals[EggsPart] == 1 ? " egg" : " eggs");
	}
	result.rows[4] = custom("look") ? "Custom" : "Original";
	result.rows[5] = custom("weather") ? "Custom" : "Original";
	for (int i = 0; i < 6; ++i) {
		if ((stack.hidden & overview_masks[i]) == overview_masks[i]) {
			result.rows[i] = "Edits hidden";
		}
	}
	return result;
}

void refresh_overview() {
	auto stack        = snapshot();
	ed.overview       = summarize(stack);
	ed.settings_dirty = stack.settings != ed.saved_settings;
}

void open_worlds(bool importing) {
	if (!leave_solo()) {
		return;
	}
	cancel();
	ed.worlds    = true;
	ed.importing = ed.browse_parts = importing;
	read_preferences();
	list_files();
	refresh_overview();
	ed.world_hint.clear();
}

string current_title() {
	if (ed.active_world.empty()) {
		return modified_world() ? "Unsaved world" : "Original";
	}
	return ed.active_world;
}

string startup_file(int mode) {
	return mode == DefaultWorld ? startup.pinned : mode == Resume ? startup.last : string{};
}

string world_payload(LayerStack& stack) {
	for (auto& [k, v] : original_settings) {
		stack.settings.emplace(k, v);
	}
	std::ostringstream buffer;
	encode_stack(buffer, stack);
	return buffer.str();
}

void restore_egg_progress(LayerStack& stack) {
	// Only called for the embedded world or an identical file.
	size_t index = 0;
	for (auto& layer : stack.layers) {
		for (auto& d : layer.data) {
			if (!d.edit.egg) {
				continue;
			}
			if (index >= pending_world.egg_states.size()) {
				return;
			}
			auto state = static_cast<uint8>(pending_world.egg_states[index++]);
			if (state <= static_cast<uint8>(EggState::Spent)) {
				d.edit.egg_state = static_cast<EggState>(state);
			}
			if (d.edit.egg->profile) {
				if (index + 4 > pending_world.egg_states.size()) {
					return;
				}
				uint32 pos = 0;
				for (int shift = 0; shift < 32; shift += 8) {
					pos |= uint32(static_cast<uint8>(pending_world.egg_states[index++])) << shift;
				}
				int x = pos & 4095, y = (pos >> 12) & 4095;
				if (x < c_num_tiles && y < c_num_tiles && !d.edit.egg->muted) {
					d.edit.spawned = Tile_coord(x, y, pos >> 24);
				}
			}
		}
	}
}

void restore_choice(bool saved) {
	if (saved) {
		std::istringstream input(pending_world.body);
		auto               name = pending_world.name;
		require_layer(name.empty() || local_world(name), "Invalid world name in game save");
		auto path    = name.empty() ? fs::path{} : layer_dir() / name;
		bool changed = pending_world.modified;
		if (!changed) {
			try {
				auto version = read_stack(path);
				changed      = world_payload(version) != pending_world.body;
			} catch (const std::exception&) {
				// The embedded version still works if its original file was removed.
				changed = true;
			}
		}
		auto stack = parse_stack(input);
		restore_egg_progress(stack);
		replace_world(std::move(stack), path, true);
		ed.dirty = changed;
		if (!changed) {
			session_world = path.empty() ? "-" : path.string();
		}
		notice("Restored game save's world   /   " + current_title());
	} else {
		auto path = ed.manager.source;
		replace_world(read_stack(path), path, true);
	}
	pending_world = {};
}

void start_world() {
	if (original_settings.empty()) {
		original_settings = capture_settings();
	}
	install_settings(original_settings);
	settings_saved();
	read_preferences();
	string file = session_world;
	if (file.empty() && SDL_getenv("RELIT_LAYER_START")) {
		file = SDL_getenv("RELIT_LAYER_START");
	}
	int mode = ed.active ? startup.edit : startup.play;
	if (file.empty()) {
		auto name = startup_file(mode);
		if (!name.empty()) {
			file = (layer_dir() / name).string();
		} else if (mode == DefaultWorld) {
			notice("No default selected. Opened Original.");
		}
	}
	fs::path path = file == "-" ? fs::path{} : fs::path(file);
	if (pending_world.body.empty()) {
		if (!path.empty()) {
			switch_layer(path, true);
			if (ed.source_path.empty()) {
				auto warning = ed.world_hint;
				open_worlds();
				ed.world_hint = "Opened Original. " + warning;
			}
		}
		return;
	}
	// Compare actual contents, even if an external editor reused the filename.
	try {
		auto current = read_stack(path);
		if (pending_world.name == path.filename().string() && pending_world.body == world_payload(current)) {
			restore_egg_progress(current);
			replace_world(std::move(current), path, true);
			ed.dirty      = pending_world.modified;
			pending_world = {};
			return;
		}
	} catch (const std::exception& e) {
		ed.world_hint = e.what();
	}
	ed.worlds         = true;
	ed.manager.page   = Page::Restore;
	ed.manager.source = path;
	std::cout << "[world] Choose saved or current version" << std::endl;
}

// The same categories drive counts, filtering, preview, export and reset.
int describe(Manager& m) {
	auto& counts = m.counts;
	auto& stack  = m.contents;
	for (auto& layer : stack.layers) {
		auto before = counts;
		counts[Heights] += layer.heights.size();
		counts[Paint] += layer.textures.size();
		for (auto& d : layer.data) {
			counts[delta_part(d)] += std::max<size_t>(1, d.edit.tiles.size());
		}
		if (layer.visible) {
			for (int i = Heights; i < PartCount; ++i) {
				if (!(bit(i) & data_parts)) {
					continue;
				}
				m.visible[i] += counts[i] - before[i];
			}
		}
	}
	for (auto& [key, v] : stack.settings) {
		counts[setting_part(key)] = 1;
	}
	int mask = 0;
	for (int i = 0; i < PartCount; ++i) {
		if (counts[i]) {
			mask |= bit(i);
		}
	}
	return mask;
}

LayerStack filtered(LayerStack stack, int mask, bool protect = false) {
	if (protect) {
		require_layer(!(stack.locked & ~mask), "Unlock the affected group first");
	} else {
		stack.hidden &= mask;
		stack.locked &= mask;
	}
	for (auto& l : stack.layers) {
		auto size = layer_size(l);
		if (!(mask & bit(Heights))) {
			l.heights.clear();
		}
		if (!(mask & bit(Paint))) {
			l.textures.clear();
		}
		l.data.erase(
				std::remove_if(
						l.data.begin(), l.data.end(),
						[&](const Delta& d) {
							return !(mask & bit(delta_part(d)));
						}),
				l.data.end());
		require_layer(!protect || !l.locked || size == layer_size(l), "Unlock the affected layer before replacing its contents");
	}
	for (auto it = stack.settings.begin(); it != stack.settings.end();) {
		if (!(mask & bit(setting_part(it->first)))) {
			it = stack.settings.erase(it);
		} else {
			++it;
		}
	}
	return stack;
}

void inspect_world(const fs::path& source = {}) {
	Manager m;
	m.from_details = source.empty() && ed.manager.from_details;
	m.source    = source;
	m.contents  = source.empty() ? snapshot() : read_stack(source);
	m.available = describe(m);
	m.mask      = m.available;
	m.whole     = source.extension() == ".world" && !ed.importing;
	m.replace   = m.whole || (source.extension() == ".terrain" && !ed.importing);
	if (!source.empty() && ed.importing) {
		m.mask &= data_parts;
	}
	if (source.empty()) {
		// Compare each category against the file, including edits that leave
		// the count unchanged. Never do this in the rendering loop.
		LayerStack saved;
		if (!ed.source_path.empty()) {
			try {
				saved = read_stack(ed.source_path);
			} catch (const std::exception& e) {
				ed.world_hint = e.what();
			}
		}
		for (const auto& [key, value] : m.contents.settings) {
			if (!ed.source_path.empty() && !saved.settings.count(key)) {
				m.inherited |= bit(setting_part(key));
			}
			if (!ed.saved_settings.count(key) || ed.saved_settings.at(key) != value) {
				m.modified |= bit(setting_part(key));
			}
		}
		m.modified |= (saved.hidden ^ m.contents.hidden) | (saved.locked ^ m.contents.locked);
		if (ed.dirty) {
			auto records = [](const LayerStack& stack) {
				std::array<std::ostringstream, PartCount> rows;
				for (const auto& l : stack.layers) {
					if (!l.heights.empty()) {
						rows[Heights] << l.visible;
						write_heights(rows[Heights], l.heights);
					}
					if (!l.textures.empty()) {
						rows[Paint] << l.visible;
						write_textures(rows[Paint], l.textures);
					}
					for (const auto& d : l.data) {
						auto& out = rows[delta_part(d)];
						out << l.visible;
						write_delta(out, d);
					}
				}
				return rows;
			};
			auto before = records(saved), after = records(m.contents);
			for (int i = Heights; i < PartCount; ++i) {
				if (!(bit(i) & data_parts)) {
					continue;
				}
				if (before[i].str() != after[i].str()) {
					m.modified |= bit(i);
				}
			}
		}
	}
	m.page     = Page::Contents;
	ed.manager = std::move(m);
}

bool whole_file(const Manager& m) {
	return m.whole;
}

LayerStack proposed(const Manager& m, const LayerStack& old) {
	if (whole_file(m)) {
		return m.contents;
	}
	if (m.source.empty()) {
		auto next   = filtered(old, m.mask);
		next.hidden = 0;
		return next;
	}
	require_layer(!(old.locked & m.mask), "Unlock the affected group first");
	auto next = m.replace ? filtered(old, all_parts ^ m.mask, true) : old;
	auto part = filtered(m.contents, m.mask);
	for (const auto& [k, v] : part.settings) {
		next.settings[k] = v;
	}
	if (m.mask & data_parts) {
		for (int i = 0; i < int(part.layers.size()); ++i) {
			auto& l = part.layers[i];
			if (!layer_size(l)) {
				continue;
			}
			if (part.active == i || next.layers.size() == old.layers.size()) {
				next.active = int(next.layers.size());
			}
			next.layers.push_back(std::move(l));
		}
	}
	require_layer(next.layers.size() <= max_layers, "Limit of 128 layers per world");
	return next;
}

void review_file(const fs::path& path) {
	if (path.empty()) {
		ed.manager       = Manager{};
		ed.manager.whole = ed.manager.original = true;
		ed.manager.replace                     = true;
	} else {
		inspect_world(path);
	}
	auto& m = ed.manager;
	if (m.whole) {
		m.result = summarize(m.contents);
	} else {
		if (!m.mask) {
			ed.world_hint = "This file has no layers to add.";
			m             = Manager{};
			return;
		}
		// Still allow choosing a subset when the complete file conflicts
		// with locked content. Applying runs the same checks again.
		auto next = proposed(m, snapshot());
		m.result  = summarize(next);
	}
	m.page = Page::Review;
}

void begin_preview(LayerStack before, LayerStack next, bool compare = false) {
	bool dirty = ed.dirty;
	reconcile(before, next);
	// Keep the journal and its unmerged stack together. Ctrl+Z uses
	// the same edit records after returning from a comparison.
	ed.manager.prior          = std::move(ed.stack);
	ed.manager.prior.settings = before.settings;
	ed.manager.journal        = std::move(ed.changes);
	ed.manager.past           = std::move(ed.past);
	ed.manager.future         = std::move(ed.future);
	set_stack(std::move(next));
	ed.dirty      = dirty;
	auto& m       = ed.manager;
	m.before      = std::move(before);
	m.return_page = m.page;
	m.page        = Page::Preview;
	m.compare     = compare;
	std::cout << "[world] Preview" << std::endl;
}

void end_preview(bool apply) {
	auto& m    = ed.manager;
	if (!apply) {
		auto now   = snapshot();
		bool dirty = ed.dirty;
		reconcile(now, m.before);
		set_stack(std::move(m.prior));
		m.before   = {};
		ed.changes = std::move(m.journal);
		ed.past    = std::move(m.past);
		ed.future  = std::move(m.future);
		ed.dirty   = dirty;
		ed.pending = -1;
		ed.world_hint.clear();
		m.page = m.return_page;
		m.compare = false;
		std::cout << "[world] Preview reverted" << std::endl;
	} else if (whole_file(m)) {
		if (modified_world() && ed.pending != ManageApply) {
			ed.pending    = ManageApply;
			ed.world_hint = "Unsaved edits. Click Apply again to replace them.";
			return;
		}
		auto path = m.source;
		replace_world(snapshot(), path);
	} else {
		// Already reconciled. Record the original as a single layer undo.
		ed.undo_layers.push_back(std::move(m.before));
		if (ed.undo_layers.size() > 16) {
			ed.undo_layers.erase(ed.undo_layers.begin());
		}
		ed.redo_layers.clear();
		ed.dirty = true;
		cancel();
		notice("Applied selection   /   Save world to keep it");
	}
}

string selection_extension(int mask) {
	return !(mask & ~terrain_parts) ? ".terrain" : !(mask & ~look_parts) ? ".look" : ".layer";
}

bool can_create_world() {
	return base_id() && string(base_id()) == "black-gate" && !ed.importing;
}

void create_black_gate_world() {
	require_layer(can_create_world(), "Open the Black Gate campaign to create a world.");
	string name = ed.manager.new_name;
	while (!name.empty() && name.back() == ' ') {
		name.pop_back();
	}
	require_layer(!name.empty(), "Enter a name for your new world.");
	require_layer(!fs::exists(layer_dir() / (name + ".world")), "That world name is already in use. Choose another name.");

	// Save pending work separately without changing the open world's source
	// or its undo history. Only switch after both writes have succeeded.
	fs::path backup;
	if (modified_world() || authored_settings() != ed.saved_settings) {
		backup = write_stack(snapshot(), "Backup before " + name);
		std::cout << "[world] Saved pending edits   /   " << backup.filename().string() << std::endl;
	}
	// The same empty stack as Open original inherits the campaign settings.
	LayerStack fresh;
	auto       path = write_stack(fresh, name);
	try {
		replace_world(std::move(fresh), path);
	} catch (...) {
		if (ed.source_path != path) {
			std::error_code ec;
			fs::remove(path, ec);
		}
		throw;
	}
	notice("Created " + path.filename().string() + (backup.empty() ? "" : "   /   Previous edits backed up"));
}

#include "changeguide.inc"

void manager_action(int action) {
	auto& m = ed.manager;
	try {
		if ((action == DetailsExpand || action == ShowChanges) && editing_details()) {
			if (!leave_solo()) {
				return;
			}
			if (ed.selected) {
				cancel();
			}
			ed.world_hint.clear();
			ed.pending = -1;
			if (action == ShowChanges) {
				open_changes(false);
			} else {
				inspect_world();
			}
			m.from_details = true;
			ed.worlds      = true;
			return;
		}
		if (action == DetailsCompact || (action == ManageBack && m.from_details)) {
			if (ed.active && m.page == Page::Contents && m.source.empty() && !m.guide) {
				typing(false);
				ed.world_hint.clear();
				ed.pending               = -1;
				m                        = Manager{};
				ed.worlds                = false;
				ed.details               = true;
				ed.panels.details_folded = false;
			}
			return;
		}
		if (m.page == Page::NewWorld) {
			if (action == ManageBack) {
				typing(false);
				ed.world_hint.clear();
				m.new_name.clear();
				m.page = Page::Library;
			} else if (action == ManageCreateWorld) {
				create_black_gate_world();
			}
			return;
		}
		if (m.guide || action == ShowChanges || action == TravelMap) {
			change_action(action);
			if (m.from_details && !m.guide && m.page == Page::Library) {
				m         = Manager{};
				ed.worlds = false;
			}
			return;
		}
		if (m.page == Page::Restore) {
			if (action == ManageSaved || action == ManageLive) {
				restore_choice(action == ManageSaved);
			} else if (action == RestoreBase) {
				replace_world({}, {}, true);
				pending_world = {};
			}
			return;
		}
		if (m.page == Page::Preview) {
			if (action == ManageRevert || (action == ManageApply && !m.compare && (m.original || !m.source.empty()))) {
				end_preview(action == ManageApply);
			}
			return;
		}
		if (action >= ManageEditMode && action < ManageAll && m.page != Page::Startup) {
			return;
		}
		if (action < ManageStartup) {
			return;
		}
		typing(false);
		ed.world_hint.clear();
		if (ed.pending != action) {
			ed.pending = -1;
		}
		if (action >= ManageGroup && action < ManageLock + 5) {
			int group = (action - ManageGroup) % 10;
			bool compact = editing_details() && action >= ManageVisible;
			if (group >= 5 || (!compact && m.page != Page::Contents)) {
				return;
			}
			int mask = part_groups[group];
			if (action < ManageVisible) {
				m.mask = m.available & mask;
				return;
			}
			if (!m.source.empty() || !leave_solo()) {
				return;
			}
			if (compact && ed.selected) {
				cancel();
			}
			auto old = snapshot(), next = old;
			int& flags = action >= ManageLock ? next.locked : next.hidden;
			if (flags & mask) {
				flags &= ~mask;
			} else {
				flags |= mask;
			}
			int selected = m.mask;
			change_stack(std::move(old), std::move(next));
			if (!compact) {
				inspect_world();
				ed.manager.mask = selected;
			}
			std::cout << "[layers] " << (action >= ManageLock ? "Group protection changed" : "Group visibility changed")
					  << std::endl;
		} else if (action >= ManagePart && action < ManagePart + PartCount) {
			m.mask ^= bit(action - ManagePart) & m.available;
			ed.pending = -1;
		} else if (action >= ManageFile && action < ManageFile + files_page) {
			int i = ed.world_page * files_page + action - ManageFile;
			if (i < int(ed.world_files.size())) {
				review_file(ed.world_files[i]);
			}
		} else if (action == ManageWorlds || action == ManageParts) {
			ed.browse_parts = action == ManageParts;
			list_files();
		} else if (action == ManageNewWorld && m.page == Page::Library && can_create_world()) {
			m.new_name.clear();
			m.page = Page::NewWorld;
			typing(true);
		} else if (action == ManageOriginal) {
			review_file({});
		} else if (action == ManageOptions) {
			m.whole = false;
			m.page  = Page::Contents;
		} else if (action == ManageStartup) {
			read_preferences();
			m.page = Page::Startup;
		} else if (action == ManageBack) {
			if (m.page == Page::Contents && !m.source.empty()) {
				auto path = m.source;
				m         = Manager{};
				review_file(path);
				return;
			}
			m        = Manager{};
			int page = ed.world_page;
			list_files();
			ed.world_page = std::min(page, std::max(0, (int(ed.world_files.size()) - 1) / files_page));
			read_preferences();
			refresh_overview();
		} else if (action == ManageCurrent) {
			inspect_world();
		} else if ((action >= ManageEditMode && action < ManageAll) || action == ManageDefault || action == ManageUnpin) {
			Startup next = startup;
			if (action == ManageDefault) {
				require_layer(m.source.extension() == ".world", "Choose a saved world file");
				next.pinned = m.source.filename().string();
				next.play   = DefaultWorld;
			} else if (action == ManageUnpin) {
				next.pinned.clear();
				if (next.play == DefaultWorld) {
					next.play = Original;
				}
				if (next.edit == DefaultWorld) {
					next.edit = Original;
				}
			} else {
				bool play = action >= ManagePlayMode;
				int  mode = action - (play ? ManagePlayMode : ManageEditMode);
				require_layer(mode != DefaultWorld || !next.pinned.empty(), "Choose a saved world first.");
				(play ? next.play : next.edit) = mode;
			}
			store_preferences(next);
			m      = Manager{};
			m.page = Page::Startup;
		} else if (action == ManageAll || action == ManageNone) {
			m.mask = action == ManageAll ? m.available : 0;
		} else if (action == ManageReplace || action == ManageImport) {
			m.replace = action == ManageReplace;
		} else {
			require_layer(m.mask || whole_file(m), "Select at least one component");
			if (action == ManagePreview) {
				auto old = snapshot(), next = proposed(m, old);
				begin_preview(std::move(old), std::move(next));
			} else if (action == ManageApply || action == ManageReset) {
				if ((action == ManageReset || (whole_file(m) && modified_world())) && ed.pending != action) {
					ed.pending    = action;
					ed.world_hint = action == ManageReset ? "Click again to reset the checked components to Original."
														  : "Unsaved changes. Click again to replace the entire world.";
					return;
				}
				if (whole_file(m) && action == ManageApply) {
					auto path = m.source;
					replace_world(m.contents, path);
				} else {
					auto old       = snapshot();
					auto next      = action == ManageReset ? filtered(old, all_parts ^ m.mask, true) : proposed(m, old);
					bool importing = ed.importing && action == ManageApply;
					auto name      = m.source.filename().string();
					change_stack(std::move(old), std::move(next));
					cancel();
					if (importing) {
						open_layers();
						layer_notice("Added " + name);
					} else {
						notice("World updated   /   Undo in Layers");
					}
				}
			} else if (action == ManageExport) {
				auto ext       = selection_extension(m.mask);
				auto selection = filtered(m.contents, m.mask);
				if (!(m.mask & data_parts)) {
					selection.layers = {WorldLayer{}};
					selection.active = 0;
				}
				selection.hidden = selection.locked = 0;
				auto path                           = write_stack(selection, ed.save_name, ext);
				ed.save_name.clear();
				ed.browse_parts = true;
				ed.world_page   = 0;
				manager_action(ManageBack);
				layer_notice("Exported " + path.filename().string());
			}
		}
	} catch (const std::exception& e) {
		if (editing_details()) {
			notice(e.what());
		} else {
			layer_notice(e.what());
		}
	}
}

// A double-click on a component is a lookup. Keep the selection the first
// click would otherwise have changed in the full export dialog.
bool map_shortcut(int action, bool twice) {
	auto& m = ed.manager;
	if (m.guide) {
		if (action == ChangesPick && twice) {
			manager_action(ChangesTravel);
			return true;
		}
		return false;
	}
	if (ed.naming) {
		return false;
	}
	bool full  = m.page == Page::Contents && m.source.empty();
	bool part  = full && action >= ManagePart && action < ManagePart + PartCount;
	bool group = full && action >= ManageGroup && action < ManageGroup + 5;
	if (part || group) {
		if (!twice) {
			m.prior_mask = m.mask;
			return false;
		}
		m.mask = m.prior_mask;
		action = part ? MapPart + action - ManagePart : MapGroup + action - ManageGroup;
	}
	if (twice && action >= SelectLayer && action < SelectLayer + layer_rows) {
		action = MapLayer + action - SelectLayer;
	}
	ChangeScope scope;
	if (action >= MapLayer && action < MapLayer + layer_rows) {
		int index = int(ed.stack.layers.size()) - 1 - ed.layer_page * layer_rows - (action - MapLayer);
		if (index < 0 || index >= int(ed.stack.layers.size())) {
			return true;
		}
		auto& layer = ed.stack.layers[index];
		scope.layer = index;
		scope.title = (layer.visible ? "Layer   /   " : "Hidden layer   /   ") + layer.name;
	} else if (action >= MapPart && action < MapPart + PartCount) {
		if (!twice) {
			return true;
		}
		constexpr const char* names[] = {"Terrain generation", "Heights", "Paint",  "Floors",   "Buildings", "Furniture", "Lights",
										 "Creatures",          "NPCs",    "Plants", "Lighting", "Weather",   "Eggs"};
		scope.parts                   = bit(action - MapPart);
		scope.title                   = names[action - MapPart];
	} else if (action >= MapGroup && action < MapGroup + 5) {
		if (!twice) {
			return true;
		}
		constexpr const char* names[] = {"Terrain", "Architecture", "Population", "Environment", "Atmosphere"};
		scope.parts                   = part_groups[action - MapGroup];
		scope.title                   = names[action - MapGroup];
	} else {
		return false;
	}
	try {
		typing(false);
		ed.world_hint.clear();
		ed.pending = -1;
		open_changes(false, std::move(scope));
		if (!ed.worlds) {
			m.from_details = true;
			ed.worlds      = true;
		}
	} catch (const std::exception& e) {
		if (ed.worlds) {
			layer_notice(e.what());
		} else {
			notice(e.what());
		}
	}
	return true;
}
