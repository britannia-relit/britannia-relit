// Authoring data is kept apart from game objects. Only changing the stack
// reconciles two compositions. The renderer never visits these records.
using OriginalKey = std::tuple<int, int, int, int, int, int, int>;
using FloorIndex  = std::map<TileKey, FloorTile>;

OriginalKey original_key(const Delta& d) {
	const auto& p = d.edit.before;
	return {d.edit.map, p.tile.tx, p.tile.ty, p.tile.tz, d.shape, p.frame, d.quality};
}

void add_floors(Deltas& out, const FloorIndex& tiles) {
	int map = -1;
	for (const auto& [key, t] : tiles) {
		if (map != std::get<0>(key)) {
			map = std::get<0>(key);
			out.emplace_back();
			out.back().edit.map = map;
		}
		out.back().edit.tiles.push_back(t);
	}
}

int scenery_part(int shape) {
	if (shape == 889 || ShapeID::get_info(shape).is_light_source()) {
		return LightsPart;
	}
	if (category(shape) >= 0) {
		return Structures;
	}
	auto name = lower(label(shape));
	if (matches(name, {"tree", "grass", "bush", "plant", "flower", "hedge", "shrub", "fern", "mushroom", "vine"})) {
		return Vegetation;
	}
	return Furniture;
}

int delta_part(const Delta& d) {
	if (d.edit.egg) {
		return EggsPart;
	}
	if (!d.edit.tiles.empty()) {
		return FloorsPart;
	}
	if (d.edit.new_person || d.edit.old_person) {
		return PeoplePart;
	}
	if (d.behaviour) {
		return AnimalsPart;
	}
	return scenery_part(d.shape);
}

struct Composition {
	std::map<uint64_t, Delta*> objects;
	FloorIndex                 floors;
	Terrain::Heights           heights;
};

Composition compose(LayerStack& stack) {
	Composition                     result;
	std::map<OriginalKey, uint64_t> originals;
	for (auto& layer : stack.layers) {
		if (!layer.visible) {
			continue;
		}
		if (!(stack.hidden & bit(Heights))) {
			accumulate_heights(result.heights, layer.heights);
		}
		for (auto& d : layer.data) {
			if (stack.hidden && (stack.hidden & bit(delta_part(d)))) {
				continue;
			}
			auto& e = d.edit;
			if (!e.tiles.empty()) {
				for (auto& t : e.tiles) {
					result.floors[{e.map, t.x, t.y}] = t;
				}
				continue;
			}
			if (e.before.present) {
				auto& lower = originals[original_key(d)];
				if (lower) {
					result.objects.erase(lower);
				}
				lower = d.revision;
			}
			result.objects.emplace(d.revision, &d);
		}
	}
	return result;
}

// Fold the journal without consuming it. Saving must not break Ctrl+Z.
// Originals and floor tiles always reference the immutable base, even
// when an edit started from a lower layer's replacement.
LayerStack snapshot(size_t omit = 0) {
	auto stack = ed.stack;
	stack.settings = authored_settings();
	for (const auto& [obj, index] : ed.egg_rows) {
		auto& e = stack.layers[ed.owners.at(obj)].data[index].edit;
		if (e.egg->profile) {
			e.spawned = static_cast<PersonEgg*>(obj)->location();
		}
		if (!e.egg->muted) {
			e.egg_state = !obj->get_chunk() ? EggState::Spent : obj->as_egg()->is_hatched() ? EggState::Hatched : EggState::Ready;
		}
	}
	if (ed.changes.size() <= omit) {
		return stack;
	}
	auto&                          data = stack.layers[stack.active].data;
	std::map<Game_object*, Delta>  originals;
	std::map<Game_object*, size_t> indices;
	FloorIndex                     base, tiles;
	for (int i = 0; i < int(stack.layers.size()); ++i) {
		auto& layer = stack.layers[i];
		for (auto& d : layer.data) {
			auto& e = d.edit;
			if (e.object && e.before.present && layer.visible) {
				originals[e.object.get()] = d;
			}
			for (auto& t : e.tiles) {
				TileKey key{e.map, t.x, t.y};
				base.emplace(key, t);
				if (i == stack.active) {
					tiles[key] = t;
				}
			}
		}
	}
	data.erase(
			std::remove_if(
					data.begin(), data.end(),
					[](auto& d) {
						return !d.edit.tiles.empty();
					}),
			data.end());
	for (size_t i = 0; i < data.size(); ++i) {
		if (data[i].edit.object) {
			indices[data[i].edit.object.get()] = i;
		}
	}
	auto fold = [&](const Edit& e) {
		auto* obj        = e.object.get();
		auto [at, first] = indices.emplace(obj, data.size());
		if (first) {
			auto prior = originals.find(obj);
			if (prior != originals.end()) {
				data.push_back(prior->second);
			} else {
				data.push_back({e});
				auto& d = data.back();
				if (auto* p = person(obj); p && e.before.present && !e.old_person) {
					d.edit.old_person = std::make_shared<Person>(*p);
				}
				d.shape   = d.edit.old_person ? d.edit.old_person->body : obj->get_shapenum();
				d.quality = person(obj) && e.before.present ? obj->as_actor()->get_npc_num()
							: e.before.present              ? e.original_quality
															: obj->get_quality();
				// A slain enemy still belongs to the authored world.
				if (pet(obj) || (enemy(d.shape) && obj->as_actor() && obj->as_actor()->get_attribute("relit_animal") == 3)) {
					d.behaviour = obj->as_actor()->get_attribute("relit_animal");
				}
			}
		}
		auto& d      = data[at->second];
		d.revision   = ++next_revision;
		d.edit.after = e.after;
		if (!e.after.present) {
			d.edit.new_person.reset();
		} else if (auto* p = person(obj)) {
			d.edit.new_person = std::make_shared<Person>(*p);
			if (!d.edit.before.present) {
				d.shape = p->body;
			}
		}
	};
	for (size_t i = 0; i < ed.changes.size() - omit; ++i) {
		const auto& e = ed.changes[i];
		if (e.object) {
			fold(e);
		}
		for (auto& part : e.parts) {
			fold({part.obj, e.map, {}, part.pos});
		}
		for (auto& t : e.tiles) {
			TileKey key{e.map, t.x, t.y};
			auto [it, first] = base.emplace(key, t);
			auto& entry      = tiles[key];
			entry            = {t.x, t.y, it->second.before, t.after};
		}
	}
	data.erase(
			std::remove_if(
					data.begin(), data.end(),
					[](auto& d) {
						return !d.edit.before.present && !d.edit.after.present;
					}),
			data.end());
	add_floors(data, tiles);
	return stack;
}

Deltas live_changes() {
	auto   stack  = snapshot();
	auto   active = compose(stack);
	Deltas net;
	for (auto& [id, d] : active.objects) {
		net.push_back(*d);
	}
	return net;
}

size_t layer_size(const WorldLayer& layer) {
	size_t count = layer.heights.size() + layer.textures.size();
	for (const auto& d : layer.data) {
		count += std::max<size_t>(1, d.edit.tiles.size());
	}
	return count;
}

void index_stack() {
	ed.recount_details = true;
	ed.owners.clear();
	ed.muted_eggs.clear();
	ed.egg_rows.clear();
	ed.covers.clear();
	ed.counts.clear();
	auto view = compose(ed.stack);
	for (int i = 0; i < int(ed.stack.layers.size()); ++i) {
		auto& layer = ed.stack.layers[i];
		ed.counts.push_back(layer_size(layer));
		for (auto& d : layer.data) {
			if (!layer.visible || !view.objects.count(d.revision)) {
				d.edit.object.reset();
				d.edit.base_egg.reset();
			} else if (d.edit.object) {
				ed.owners[d.edit.object.get()] = i;
				if (d.edit.egg) {
					ed.egg_rows.emplace(d.edit.object.get(), &d - layer.data.data());
				}
				if (d.edit.egg && d.edit.egg->muted) {
					ed.muted_eggs.push_back(d.edit.object);
				}
			}
			if (layer.visible && !(ed.stack.hidden & bit(FloorsPart))) {
				for (const auto& t : d.edit.tiles) {
					ed.covers[{d.edit.map, t.x, t.y}] = i;
				}
			}
		}
	}
}

bool can_edit(Game_object* target, const Edit* stroke) {
	if (!base_id()) {
		return true;
	}
	const int focus = ed.stack.active;
	auto      fail  = [](const string& reason) {
		notice(ed.sidebar ? reason : reason + "   /   K opens Layers");
		return false;
	};
	auto& layer = ed.stack.layers[focus];
	if (!layer.visible || layer.locked) {
		return fail(layer.name + (layer.locked ? " is locked" : " is hidden"));
	}
	if (ed.stack.hidden || ed.stack.locked) {
		int affected = 0;
		if (stroke) {
			if (!stroke->tiles.empty()) {
				affected |= bit(FloorsPart);
			}
			for (auto& p : stroke->parts) {
				affected |= bit(scenery_part(p.obj->get_shapenum()));
			}
		} else if (ed.sculpt.active) {
			affected = bit(ed.sculpt.texture ? Paint : Heights);
		} else if (ed.designer || npc_brush() || (target && person(target))) {
			affected = bit(PeoplePart);
		} else if (target || ed.brush) {
			int shape = target ? target->get_shapenum() : ed.brush.shape;
			affected  = bit(beast(shape) ? AnimalsPart : scenery_part(shape));
		}
		if (affected & (ed.stack.hidden | ed.stack.locked)) {
			notice("Group hidden or locked   /   W then Details & export");
			return false;
		}
	}
	auto it = ed.owners.find(target);
	if (it != ed.owners.end() && it->second != focus) {
		auto& owner = ed.stack.layers[it->second];
		if (owner.locked) {
			return fail(owner.name + " is locked");
		}
		// New props and people belong to their creator. Base objects can be
		// overridden from a higher layer without modifying the lower record.
		if (it->second > focus || std::any_of(owner.data.begin(), owner.data.end(), [&](const Delta& d) {
				return d.edit.object.get() == target && !d.edit.before.present;
			})) {
			return fail("Select " + owner.name + " to edit this item");
		}
	}
	if (stroke) {
		for (const auto& t : stroke->tiles) {
			auto cover = ed.covers.find({stroke->map, t.x, t.y});
			if (cover != ed.covers.end() && cover->second > focus) {
				return fail("Covered by " + ed.stack.layers[cover->second].name);
			}
		}
	}
	return true;
}

bool same_tile(const FloorTile& a, const FloorTile& b) {
	return a.before.shape == b.before.shape && a.before.frame == b.before.frame && a.after.shape == b.after.shape
		   && a.after.frame == b.after.frame;
}

// Only detach objects whose winning record changes. In particular a lighting
// toggle must not reroll animals, interrupt patrols or move a player's inventory.
void reconcile(LayerStack& before, LayerStack& after) {
	auto   old = compose(before), now = compose(after);
	accumulate_heights(now.heights, old.heights, -1);
	Deltas remove, add;
	for (auto& [id, d] : old.objects) {
		if (!now.objects.count(id)) {
			remove.push_back(*d);
		}
	}
	for (auto& [id, d] : now.objects) {
		auto found = old.objects.find(id);
		if (found == old.objects.end()) {
			add.push_back(*d);
		} else {
			d->edit.object = found->second->edit.object;
			d->edit.base_egg  = found->second->edit.base_egg;
			d->edit.egg_state = found->second->edit.egg_state;
			d->edit.spawned   = found->second->edit.spawned;
		}
	}
	for (auto it = old.floors.begin(); it != old.floors.end();) {
		auto match = now.floors.find(it->first);
		if (match != now.floors.end() && same_tile(match->second, it->second)) {
			now.floors.erase(match);
			it = old.floors.erase(it);
		} else {
			++it;
		}
	}
	add_floors(remove, old.floors);
	add_floors(add, now.floors);
	check_detach(remove);
	size_t     undone = 0, done = 0;
	const bool dirty = ed.dirty;
	try {
		for (auto it = remove.rbegin(); it != remove.rend(); ++it) {
			install_delta(*it, false);
			++undone;
		}
		resolve(add);
		preserve_inventory(add);
		for (auto& d : add) {
			install_delta(d, true);
			++done;
			if (d.edit.object) {
				now.objects.at(d.revision)->edit = d.edit;
			}
		}
	} catch (...) {
		while (done) {
			install_delta(add[--done], false);
		}
		while (undone) {
			install_delta(remove[remove.size() - undone--], true);
		}
		ed.dirty = dirty;
		throw;
	}
	// A filled container retained by the game save supersedes its empty
	// placeholder. Never unload the inventory as part of a layer operation.
	for (auto& layer : after.layers) {
		if (layer.visible) {
			layer.data.erase(
					std::remove_if(
							layer.data.begin(), layer.data.end(),
							[&](auto& d) {
								return now.objects.count(d.revision) && !d.edit.object;
							}),
					layer.data.end());
		}
	}
	if (!now.heights.empty()) {
		Terrain::get().adjust(now.heights);
		game()->set_all_dirty();
	}
	if (!remove.empty() || !add.empty()) {
		Terrain::get().invalidate();
		game()->set_all_dirty();
	}
	std::cout << "[layers] Changed " << remove.size() << " out, " << add.size() << " in" << std::endl;
}

void set_stack(LayerStack next) {
	for (auto& [k, v] : original_settings) {
		next.settings.emplace(k, v);
	}
	install_settings(effective_settings(next));
	ed.stack = std::move(next);
	reset_paint_cache();
	ed.changes.clear();
	ed.past.clear();
	ed.future.clear();
	ed.redo_end.reset();
	index_stack();
}

// Solo changes the live composition, never the saved visibility flags.
bool solo_active() {
	return !ed.before_solo.empty();
}

void restore_visibility(LayerStack& stack) {
	require_layer(stack.layers.size() == ed.before_solo.size(), "Layer list changed during Solo");
	for (size_t i = 0; i < stack.layers.size(); ++i) {
		stack.layers[i].visible = ed.before_solo[i];
	}
}

LayerStack saved_snapshot() {
	auto stack = snapshot();
	if (solo_active()) {
		restore_visibility(stack);
	}
	return stack;
}

void clear_pending_snapshot();
void save_layer(string name) {
	try {
		require_layer(
				!ed.painting && !ed.placing && (!ed.selected || (ed.source.tile == ed.pos && ed.source.frame == ed.brush.frame)),
				"Place or cancel the current preview first");
		auto path = write_stack(saved_snapshot(), name);
		remember_path(path);
		ed.source_path = path;
		settings_saved();
		ed.dirty        = false;
		ed.active_world = path.filename().string();
		clear_pending_snapshot();
		ed.save_name.clear();
		if (ed.managing) {
			ed.pending    = -1;
			ed.world_hint = "World saved   /   " + ed.active_world;
		} else if (!ed.sculpt.active && !ed.sidebar && !ed.details) {
			cancel();
		}
		notice("World saved   /   " + ed.active_world);
	} catch (const std::exception& e) {
		ed.world_hint = e.what();
		notice(ed.world_hint);
	}
}

void focus_layer();

void replace_world(LayerStack next, const fs::path& path, bool startup = false) {
	auto old = snapshot();
	reconcile(old, next);
	set_stack(std::move(next));
	ed.source_path = path;
	ed.before_solo.clear();
	settings_saved();
	ed.undo_layers.clear();
	ed.redo_layers.clear();
	focus_layer();
	ed.dirty        = false;
	ed.active_world = path.filename().string();
	ed.save_name.clear();
	cancel();
	notice(path.empty() ? "Base world restored" : "World loaded   /   " + ed.active_world);
	if (!startup) {
		// A confirmed switch or a backed-up new world resolves pending edits.
		// On startup the marker still belongs to the interrupted session.
		clear_pending_snapshot();
		if (ed.active && (path.empty() || path.parent_path() == layer_dir())) {
			remember_path(path);
		} else {
			session_world = path.empty() ? "-" : path.string();
		}
	}
}

void switch_layer(const fs::path& path, bool startup = false) {
	try {
		replace_world(read_stack(path), path, startup);
	} catch (const std::exception& e) {
		ed.world_hint = e.what();
		notice("World unchanged   /   " + ed.world_hint);
	}
}

constexpr int layer_rows = 6;

int last_layer_page() {
	return (int(ed.stack.layers.size()) - 1) / layer_rows;
}

void focus_layer() {
	ed.layer_page = (int(ed.stack.layers.size()) - 1 - ed.stack.active) / layer_rows;
}

void layer_notice(const string& text) {
	ed.world_hint = text;
	std::cout << "[layers] " << text << std::endl;
}

// The sidebar stays open across tool changes. Only the full manager,
// play-mode comparisons and naming dialogs own the editor's input.
bool show_sidebars() {
	return ed.active && !ed.worlds && !ed.designer && !ed.egg_dialog() && !ed.library && !ed.floor_book && !ed.help;
}

bool editing_layers() {
	return ed.sidebar && show_sidebars();
}

bool editing_details() {
	return ed.details && show_sidebars();
}

// Capture the original visibility once, even when the user auditions
// several layers. Reconcile only the differences, just like the eye controls.
bool show_solo(int target) {
	try {
		auto              before = snapshot(), next = before;
		std::vector<bool> original;
		bool              restore = target < 0;
		if (restore) {
			restore_visibility(next);
		} else {
			require_layer(target < int(next.layers.size()), "Unknown layer");
			for (int i = 0; i < int(next.layers.size()); ++i) {
				if (!solo_active()) {
					original.push_back(next.layers[i].visible);
				}
				next.layers[i].visible = i == target;
			}
			next.active = target;
		}
		bool switched = before.active != next.active;
		bool dirty    = ed.dirty;
		reconcile(before, next);
		// If we are still editing the same visible layer, retain its
		// unmerged records and journal so a toggle doesn't consume Undo.
		const int active = next.active;
		if (!switched && before.layers[active].visible && next.layers[active].visible) {
			if (!ed.changes.empty()) {
				auto&                      raw = ed.stack.layers[active];
				std::map<uint64_t, Object> live;
				for (const auto& d : next.layers[active].data) {
					if (d.edit.object) {
						live.emplace(d.revision, d.edit.object);
					}
				}
				for (auto& d : raw.data) {
					auto it = live.find(d.revision);
					if (it != live.end()) {
						d.edit.object = it->second;
					}
				}
				next.layers[active] = std::move(raw);
			}
			ed.stack = std::move(next);
			reset_paint_cache();
			index_stack();
			ed.counts[active] = layer_size(before.layers[active]);
		} else {
			set_stack(std::move(next));
		}
		ed.dirty = dirty || switched;
		if (restore) {
			ed.before_solo.clear();
		} else if (!original.empty()) {
			ed.before_solo = std::move(original);
		}
		ed.pending = -1;
		ed.world_hint.clear();
		if (ed.transfer && !ed.owners.count(ed.transfer.get())) {
			ed.transfer.reset();
		}
		std::cout << "[layers] Solo " << (restore ? "off" : "on   /   " + ed.stack.layers[active].name) << std::endl;
		return true;
	} catch (const std::exception& e) {
		if (editing_layers()) {
			notice(e.what());
		} else {
			layer_notice(e.what());
		}
		return false;
	}
}

bool leave_solo() {
	return !solo_active() || show_solo(-1);
}

void layer_view(bool compact) {
	ed.compact_layers = compact;
	ed.sidebar        = compact && ed.active;
	ed.worlds = ed.managing  = !ed.sidebar;
	ed.panels.folded         = NoPane;
	ed.panels.sidebar_folded = false;
	ed.pending               = -1;
	ed.world_hint.clear();
	ed.menu = 0;
}

void close_layers() {
	if (!leave_solo()) {
		return;
	}
	ed.sidebar = ed.managing = ed.worlds = false;
	ed.transfer.reset();
	ed.pending = -1;
	ed.world_hint.clear();
	ed.panels.sidebar_folded = false;
	ed.panels.folded         = NoPane;
}

void open_layers() {
	auto picked = ed.selected;
	if (picked || ed.library || ed.floor_book || ed.help || ed.importing || (ed.worlds && !ed.managing)) {
		cancel();
	}
	ed.painting = false;
	typing(false);
	ed.manager = Manager{};
	layer_view(ed.compact_layers);
	focus_layer();
	if (ed.compact_layers && !picked) {
		return;
	}
	ed.counts.clear();
	auto current = snapshot();
	for (auto& l : current.layers) {
		ed.counts.push_back(layer_size(l));
		if (picked && std::any_of(l.data.begin(), l.data.end(), [&](const Delta& d) {
				return d.edit.object == picked;
			})) {
			ed.transfer   = picked;
			ed.world_hint = "Pick a destination for " + label(picked->get_shapenum()) + " from " + l.name;
		}
	}
}

// Materialize recent strokes only at a layer boundary. Ordinary brush
// events keep the small per-stroke journal, even on large maps.
void checkpoint_strokes() {
	if (ed.past.empty()) {
		return;
	}
	size_t entries = 0, omit = 0;
	for (const auto& l : ed.stack.layers) {
		entries += layer_size(l);
	}
	size_t count = std::min({ed.past.size(), size_t(16), size_t(200000) / (entries + 1) + 1});
	auto   end   = ed.undo_layers.size();
	for (size_t n = 1; n <= count; ++n) {
		auto& stroke = ed.past[ed.past.size() - n];
		if (stroke.heights.empty() && stroke.textures.empty()) {
			++omit;
		}
		auto  earlier = snapshot(omit);
		auto& layer   = earlier.layers[earlier.active];
		for (size_t j = 1; j <= n; ++j) {
			auto& e = ed.past[ed.past.size() - j];
			accumulate_heights(layer.heights, e.heights, -1);
			for (const auto& [key, texels] : e.textures) {
				if (texels == Texels{}) {
					layer.textures.erase(key);
				} else {
					layer.textures[key] = texels;
				}
			}
		}
		ed.undo_layers.push_back(std::move(earlier));
	}
	std::reverse(ed.undo_layers.begin() + end, ed.undo_layers.end());
	if (ed.undo_layers.size() > 16) {
		ed.undo_layers.erase(ed.undo_layers.begin(), ed.undo_layers.end() - 16);
	}
}

void change_stack(LayerStack old, LayerStack next, int history = 0) {
	require_layer(!next.layers.empty() && next.layers.size() <= max_layers, "Limit of 128 layers per world");
	reconcile(old, next);
	if (history < 0) {
		if (ed.redo_end && !ed.future.empty()) {
			ed.redo_layers.push_back(std::move(*ed.redo_end));
		}
		ed.undo_layers.pop_back();
	} else if (history > 0) {
		ed.redo_layers.pop_back();
	} else {
		ed.redo_layers.clear();
		checkpoint_strokes();
	}
	auto& undo = history < 0 ? ed.redo_layers : ed.undo_layers;
	undo.push_back(std::move(old));
	size_t entries = 0;
	for (size_t n = 0; n < undo.size(); ++n) {
		for (auto& l : undo[undo.size() - 1 - n].layers) {
			entries += layer_size(l);
		}
		if (n >= 15 || entries > 200000) {
			undo.erase(undo.begin(), undo.end() - n - 1);
			break;
		}
	}
	set_stack(std::move(next));
	if (ed.transfer && !ed.owners.count(ed.transfer.get())) {
		ed.transfer.reset();
	}
	ed.dirty = true;
	focus_layer();
}

// A merge keeps the top version of each original and each floor tile.
// Independently placed objects remain independent, including stacked props.
WorldLayer merge_layers(const WorldLayer& below, const WorldLayer& above) {
	LayerStack pair;
	pair.layers       = {below, above};
	auto       result = compose(pair);
	WorldLayer merged{below.name};
	for (auto& [id, d] : result.objects) {
		merged.data.push_back(*d);
	}
	add_floors(merged.data, result.floors);
	for (const auto& entry : result.heights) {
		require_layer(std::abs(entry.second) <= height_limit, "Merged height exceeds the layer limit");
	}
	merged.heights = std::move(result.heights);
	merged.textures = below.textures;
	for (const auto& [key,texels]:above.textures) {
		overpaint(merged.textures[key],texels);
	}
	return merged;
}

int delta_group(const Delta& d) {
	if (d.edit.egg) {
		return 6;
	}
	return !d.edit.tiles.empty()                                            ? 0
		   : d.edit.new_person || d.edit.old_person                         ? 5
		   : d.behaviour                                                    ? 4
		   : d.shape == 889 || ShapeID::get_info(d.shape).is_light_source() ? 3
		   : category(d.shape) >= 0                                         ? 1
																			: 2;
}

void split_categories(LayerStack& stack) {
	std::vector<WorldLayer> groups
			= {{"Ground and floors"}, {"Buildings"}, {"Furnishings"}, {"Lighting"}, {"Creatures"}, {"NPCs and schedules"}};
	auto& layer = stack.layers[stack.active];
	groups[0].heights = std::move(layer.heights);
	groups[0].textures = std::move(layer.textures);
	for (auto& d : layer.data) {
		int i = delta_group(d);
		if (i == int(groups.size())) {
			groups.push_back({"Trigger eggs"});
		}
		groups[i].data.push_back(std::move(d));
	}
	auto where = stack.layers.erase(stack.layers.begin() + stack.active);
	stack.layers.insert(where, std::make_move_iterator(groups.begin()), std::make_move_iterator(groups.end()));
	stack.active += 2;
}

// Transfer the authored record, keeping the live actor or prop intact.
void transfer_item(LayerStack& stack) {
	auto& dest = stack.layers[stack.active];
	require_layer(ed.transfer && dest.visible, "Choose a visible layer");
	for (auto& source : stack.layers) {
		auto it = std::find_if(source.data.begin(), source.data.end(), [](auto& d) {
			return d.edit.object == ed.transfer;
		});
		if (it == source.data.end()) {
			continue;
		}
		require_layer(&source != &dest, "Choose a different destination layer");
		require_layer(!source.locked, "Unlock " + source.name + " first");
		if (it->edit.before.present) {
			require_layer(
					std::none_of(
							dest.data.begin(), dest.data.end(),
							[&](auto& d) {
								return d.edit.before.present && original_key(d) == original_key(*it);
							}),
					"That layer already edits this original object");
		}
		auto revision = it->revision;
		dest.data.push_back(std::move(*it));
		source.data.erase(it);
		require_layer(compose(stack).objects.count(revision), "A higher layer would hide this edit");
		return;
	}
	throw std::runtime_error("Select the item on the map again");
}

void open_worlds(bool importing = false);

void toggle_world_panels() {
	if (ed.naming) {
		return;
	}
	if (editing_layers() && editing_details() && !ed.panels.sidebar_folded && !ed.panels.details_folded) {
		close_layers();
		if (!ed.sidebar) {
			ed.details = false;
		}
		return;
	}
	if (!show_sidebars()) {
		ed.compact_layers = true;
		open_layers();
	} else if (!ed.sidebar) {
		layer_view(true);
		focus_layer();
	}
	ed.details               = true;
	ed.panels.details_folded = ed.panels.sidebar_folded = false;
}

void finish_layer_name() {
	if (!ed.naming) {
		return;
	}
	ed.naming = 0;
	typing(false);
	if (ed.sidebar) {
		ed.worlds = ed.managing = false;
	}
}

void stack_action(int a) {
	if (a == Layers && !ed.managing) {
		if (editing_layers()) {
			close_layers();
		} else {
			open_layers();
		}
		return;
	}
	if (a == LayerCancel || (a == WorldClose && ed.naming)) {
		finish_layer_name();
		ed.world_hint.clear();
		return;
	}
	if (ed.naming && a != LayerUse) {
		return;
	}
	if (a == WorldClose || a == Layers) {
		close_layers();
		return;
	}
	if (a == Worlds || a == LayerImport) {
		open_worlds(a == LayerImport);
		return;
	}
	if (a == LayerCompact) {
		if (ed.compact_layers) {
			// Refresh counts just once when expanding after live edits.
			ed.compact_layers = false;
			open_layers();
		} else {
			layer_view(true);
		}
		return;
	}
	if (a == LayerSolo) {
		if (solo_active()) {
			leave_solo();
		} else {
			show_solo(ed.stack.active);
		}
		return;
	}
	if (a == LayerSave) {
		save_layer("");
		return;
	}
	if (a == None || a < 0) {
		return;
	}
	if (a != ed.pending) {
		ed.pending = -1;
		ed.world_hint.clear();
	}
	auto        focused = ed.stack.active;
	int         total   = int(ed.stack.layers.size());
	if (a == LayerPrev || a == LayerNext) {
		ed.layer_page = std::clamp(ed.layer_page + (a == LayerNext ? 1 : -1), 0, last_layer_page());
		return;
	}
	if (solo_active() && a >= SelectLayer && a < SelectLayer + layer_rows) {
		int index = total - 1 - ed.layer_page * layer_rows - (a - SelectLayer);
		if (index != focused && index >= 0) {
			show_solo(index);
		}
		return;
	}
	// Deliberate layer mutations act on the normal stack. End isolation
	// before recording history, changing the order, or toggling an eye.
	if (!leave_solo()) {
		return;
	}
	const auto& active = ed.stack.layers[focused];
	try {
		if (a == LayerNew || a == LayerRename || a == LayerExport) {
			require_layer(a != LayerRename || !active.locked, "Unlock the layer to rename it");
			ed.managing = ed.worlds = true;
			ed.naming             = a;
			ed.layer_text         = a == LayerNew ? "Layer " + to_string(total + 1) : active.name;
			ed.replace_layer_name = true;
			typing(true);
			return;
		}
		if (a == LayerUse) {
			if (!ed.naming) {
				return;
			}
			require_layer(valid_layer_name(ed.layer_text), "Enter a layer name");
			a = ed.naming;
			if (a == LayerExport) {
				LayerStack output;
				output.layers[0]         = snapshot().layers[focused];
				output.layers[0].visible = true;
				auto file                = write_stack(output, ed.layer_text, ".layer");
				finish_layer_name();
				layer_notice("Exported " + file.filename().string());
				return;
			}
		}
		if (a == LayerUndo || a == LayerRedo) {
			if (!(a == LayerUndo ? ed.past : ed.future).empty()) {
				history(a == LayerRedo);
				layer_notice(ed.message);
				return;
			}
			auto& history = a == LayerUndo ? ed.undo_layers : ed.redo_layers;
			require_layer(!history.empty(), a == LayerUndo ? "No layer changes to undo" : "No layer changes to redo");
			change_stack(snapshot(), history.back(), a == LayerUndo ? -1 : 1);
			layer_notice(a == LayerUndo ? "Layer change undone" : "Layer change redone");
			return;
		}
		auto   old = snapshot(), next = old;
		auto&  list  = next.layers;
		auto&  layer = list[focused];
		string message;
		if (next.locked && (a == LayerMerge || a == LayerDelete || a == LayerTransfer || a == LayerSplit || a == LayerCopy)) {
			auto unlocked = [&](const WorldLayer& row) {
				if (!row.heights.empty() && (next.locked & bit(Heights))) {
					return false;
				}
				if (!row.textures.empty() && (next.locked & bit(Paint))) {
					return false;
				}
				for (auto& d : row.data) {
					if (next.locked & bit(delta_part(d))) {
						return false;
					}
				}
				return true;
			};
			require_layer(
					unlocked(layer) && (a != LayerMerge || !focused || unlocked(list[focused - 1]))
							&& (a != LayerTransfer || unlocked(list[ed.owners.at(ed.transfer.get())])),
					"Unlock the affected group first");
		}
		if (a >= SelectLayer && a < LockLayer + layer_rows) {
			int index = total - 1 - ed.layer_page * layer_rows - (a - SelectLayer) % 10;
			if (index < 0 || index >= total) {
				return;
			}
			auto& row = list[index];
			if (a >= LockLayer) {
				row.locked = !row.locked;
				message    = row.name + (row.locked ? " locked" : " unlocked");
			} else if (a >= SeeLayer) {
				row.visible = !row.visible;
				message     = row.name + (row.visible ? " visible" : " hidden");
			} else {
				if (focused == index) {
					return;
				}
				next.active = index;
				// Selection commits pending edits, but has no effect on the scene.
				checkpoint_strokes();
				if (ed.redo_end && !ed.future.empty()) {
					ed.redo_layers.push_back(std::move(*ed.redo_end));
				}
				set_stack(std::move(next));
				ed.dirty = true;
				layer_notice("Selected " + ed.stack.layers[index].name);
				return;
			}
		} else if (a == LayerNew) {
			list.insert(list.begin() + focused + 1, WorldLayer{ed.layer_text});
			++next.active;
			message = "Created " + ed.layer_text;
		} else if (a == LayerCopy) {
			auto copy   = layer;
			copy.name   = layer.name.substr(0, 55) + " copy";
			copy.locked = copy.visible = false;
			for (auto& d : copy.data) {
				d.edit.object.reset();
				d.edit.egg_state = EggState::Authored;
				d.edit.spawned.reset();
				d.revision       = ++next_revision;
			}
			list.insert(list.begin() + focused + 1, std::move(copy));
			++next.active;
			message = "Created a hidden copy. Hide the original to compare versions.";
		} else {
			require_layer(!layer.locked, "Unlock this layer first");
			if (a == LayerTransfer) {
				transfer_item(next);
				message = "Moved item to " + layer.name;
			} else if (a == LayerRename) {
				layer.name = ed.layer_text;
				message    = "Renamed to " + layer.name;
			} else if (a == LayerUp || a == LayerDown) {
				int to = focused + (a == LayerUp ? 1 : -1);
				require_layer(to >= 0 && to < total, "Already at the end of the stack");
				std::swap(list[focused], list[to]);
				next.active = to;
			} else if (a == LayerDelete) {
				if (layer_size(layer) && ed.pending != a) {
					ed.pending = a;
					layer_notice("Click Delete again to remove " + layer.name);
					return;
				}
				message = "Deleted " + layer.name;
				list.erase(list.begin() + focused);
				if (list.empty()) {
					list.emplace_back();
				}
				next.active = std::max(0, focused - 1);
			} else if (a == LayerMerge) {
				require_layer(focused > 0, "The base world is read-only");
				require_layer(
						layer.visible && list[focused - 1].visible && !list[focused - 1].locked,
						"Show and unlock both layers to merge");
				list[focused - 1] = merge_layers(list[focused - 1], layer);
				list.erase(list.begin() + focused);
				--next.active;
				message = "Merged into " + list[next.active].name;
			} else if (a == LayerSplit) {
				require_layer(layer.visible, "Show this layer first");
				split_categories(next);
				message = "Sorted this layer into six editable categories";
			} else {
				return;
			}
		}
		int page = ed.layer_page;
		change_stack(std::move(old), std::move(next));
		if (a == LayerTransfer) {
			ed.transfer.reset();
		}
		if (a >= SeeLayer && a < LockLayer + layer_rows) {
			ed.layer_page = page;
		}
		finish_layer_name();
		ed.pending = -1;
		layer_notice(message.empty() ? "Moved " + ed.stack.layers[ed.stack.active].name : message);
	} catch (const std::exception& e) {
		if (editing_layers()) {
			notice(e.what());
		} else {
			layer_notice(e.what());
		}
	}
}

bool stack_key(const SDL_KeyboardEvent& k) {
	auto code = k.key;
	if (ed.naming) {
		if (code == SDLK_ESCAPE) {
			stack_action(LayerCancel);
		} else if (code == SDLK_RETURN || code == SDLK_KP_ENTER) {
			stack_action(LayerUse);
		} else if (code == SDLK_BACKSPACE) {
			if (ed.replace_layer_name) {
				ed.layer_text.clear();
			} else if (!ed.layer_text.empty()) {
				ed.layer_text.pop_back();
			}
			ed.replace_layer_name = false;
		} else if (code == SDLK_A && (k.mod & SDL_KMOD_CTRL)) {
			ed.replace_layer_name = true;
		}
		return true;
	}
	if (k.repeat) {
		return true;
	}
	int row = int(ed.stack.layers.size()) - 1 - ed.stack.active - layer_rows * ed.layer_page;
	if (code == SDLK_ESCAPE || code == SDLK_K || code == SDLK_RETURN) {
		stack_action(WorldClose);
	} else if (code == SDLK_TAB) {
		stack_action(LayerCompact);
	} else if (code == SDLK_W) {
		stack_action(Worlds);
	} else if (code == SDLK_N) {
		stack_action(LayerNew);
	} else if (code == SDLK_F2) {
		stack_action(LayerRename);
	} else if (code == SDLK_DELETE) {
		stack_action(LayerDelete);
	} else if (code == SDLK_PAGEUP || code == SDLK_PAGEDOWN) {
		stack_action(code == SDLK_PAGEUP ? LayerPrev : LayerNext);
	} else if (code == SDLK_SPACE) {
		focus_layer();
		stack_action(SeeLayer + (row % layer_rows + layer_rows) % layer_rows);
	} else if (k.mod & SDL_KMOD_CTRL) {
		if (code == SDLK_Z) {
			stack_action(LayerUndo);
		}
		if (code == SDLK_Y) {
			stack_action(LayerRedo);
		}
		if (code == SDLK_S) {
			stack_action(LayerSave);
		}
		if (code == SDLK_D) {
			stack_action(LayerCopy);
		}
		if (code == SDLK_UP || code == SDLK_DOWN) {
			stack_action(code == SDLK_UP ? LayerUp : LayerDown);
		}
	} else if (code == SDLK_UP || code == SDLK_DOWN) {
		int i = row + ed.layer_page * layer_rows + (code == SDLK_UP ? -1 : 1);
		if (i >= 0 && i < int(ed.stack.layers.size())) {
			ed.layer_page = i / layer_rows;
			stack_action(SelectLayer + i % layer_rows);
		}
	}
	return true;
}
