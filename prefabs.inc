// Rectangle selections and portable prefabs. Keep the existing delta format
// and use the same validated, reversible stack transaction as layer imports.
constexpr const char* prefab_kinds[] = {"Building", "Interior", "Garden", "Encounter", "Other"};

void measure(Assembly& a, bool selection = false) {
	a.x0 = a.y0 = c_num_tiles;
	a.x1 = a.y1 = -1;
	for (auto& d : a.parts) {
		auto& e = d.edit;
		if (!e.tiles.empty()) {
			for (auto& t : e.tiles) {
				a.include(t.x, t.y);
			}
		} else {
			require_layer(e.after.present && (selection || !e.before.present), "Only added objects can be prefab parts");
			auto p = e.after.tile;
			Item id{d.shape, e.after.frame};
			a.include(p.tx, p.ty);
			a.include(p.tx - id.w() + 1, p.ty - id.h() + 1);
		}
	}
	require_layer(!a.parts.empty(), "Select objects or painted floors first");
	require_layer(a.width() <= 64 && a.depth() <= 64 && a.parts.size() <= 2048, "Choose a smaller area (64 x 64 max)");
}

string group_size(const Assembly& a) {
	return to_string(a.width()) + " × " + to_string(a.depth());
}

string group_count(const Assembly& a) {
	size_t items = 0, tiles = 0;
	for (const auto& d : a.parts) {
		items += d.edit.after.present;
		tiles += d.edit.tiles.size();
	}
	string count;
	if (items) {
		count = to_string(items) + (items == 1 ? " object" : " objects");
	}
	if (tiles) {
		count += (items ? " + " : "") + to_string(tiles) + (tiles == 1 ? " floor tile" : " floor tiles");
	}
	return count;
}

bool group_prop(Game_object* o) {
	return editable(o) && !o->as_actor() && !o->as_terrain() && usable(item(o));
}

void select_area(Game_object* seed = nullptr) {
	auto& g = ed.group;
	try {
		bool  click  = seed || (std::abs(g.px - ed.px) < 4 && std::abs(g.py - ed.py) < 4);
		auto* target = seed ? seed : click ? game()->find_object(ed.mx, ed.my) : nullptr;
		int   l = std::min(g.start.tx, ed.pos.tx), r = std::max(g.start.tx, ed.pos.tx);
		int   t = std::min(g.start.ty, ed.pos.ty), b = std::max(g.start.ty, ed.pos.ty);
		require_layer(r - l < 64 && b - t < 64, "Select at most 64 x 64 tiles");
		auto inside = [&](int x, int y) {
			return click ? x == ed.pos.tx && y == ed.pos.ty : x >= l && x <= r && y >= t && y <= b;
		};
		auto  stack = snapshot();
		auto& layer = stack.layers[stack.active];
		require_layer(layer.visible && !layer.locked, "Select an unlocked visible layer");
		auto                   visible = compose(stack);
		Assembly               a;
		FloorIndex             tiles;
		std::set<Game_object*> picked, recorded;
		if ((click || g.append) && !g.picked.parts.empty()) {
			require_layer(g.layer == stack.active, "Layer changed. Press M to select again");
			for (auto& d : g.picked.parts) {
				if (d.edit.tiles.empty()) {
					a.parts.push_back(d);
					picked.insert(d.edit.object.get());
				}
				for (auto& f : d.edit.tiles) {
					tiles[{ed.map, f.x, f.y}] = f;
				}
			}
		}
		bool hit    = false;
		auto toggle = [&](const Delta& d) {
			auto* obj = d.edit.object.get();
			hit       = true;
			if (picked.insert(obj).second) {
				a.parts.push_back(d);
			} else if (click) {
				a.parts.erase(
						std::remove_if(
								a.parts.begin(), a.parts.end(),
								[&](const Delta& part) {
									return part.edit.object.get() == obj;
								}),
						a.parts.end());
			}
		};
		// Use the rendered position for lifted props. Their ground anchors can
		// fall outside a tight box drawn around the visible sprites.
		auto in_box = [&](Game_object* o) {
			if (click) {
				return o == target;
			}
			if (!o->is_findable() || o->get_lift() >= game()->get_render_skip_lift()) {
				return false;
			}
			auto rect = game()->get_shape_rect(o);
			int  x = rect.x + rect.w / 2, y = rect.y + rect.h / 2;
			return x >= std::min(g.mx, ed.mx) && x <= std::max(g.mx, ed.mx) && y >= std::min(g.my, ed.my)
				   && y <= std::max(g.my, ed.my);
		};
		for (auto& d : layer.data) {
			auto& e   = d.edit;
			auto* obj = e.object.get();
			if (obj) {
				recorded.insert(obj);
			}
			if (e.map != ed.map || ((stack.hidden | stack.locked) & bit(delta_part(d)))) {
				continue;
			}
			if (!e.tiles.empty()) {
				if (target) {
					continue;
				}
				for (auto& tile : e.tiles) {
					if (!inside(tile.x, tile.y)) {
						continue;
					}
					TileKey key{ed.map, tile.x, tile.y};
					auto    it = ed.covers.find(key);
					if (it != ed.covers.end() && it->second > stack.active) {
						continue;
					}
					hit = true;
					if (!click || !tiles.erase(key)) {
						tiles[key] = tile;
					}
				}
			} else if (obj && e.after.present && visible.objects.count(d.revision)) {
				if (e.before.present && !group_prop(obj)) {
					continue;
				}
				if ((!click && !e.before.present && inside(e.after.tile.tx, e.after.tile.ty))
					|| (obj->get_chunk() && in_box(obj))) {
					toggle(d);
				}
			}
		}
		// Unedited game props have no layer record yet. Keep their base
		// identity so moves and deletions can be reversed and reloaded.
		auto original = [&](Game_object* o) {
			if (!o || recorded.count(o) || ed.owners.count(o) || !group_prop(o) || !in_box(o)) {
				return;
			}
			Delta d;
			d.shape   = o->get_shapenum();
			d.quality = o->get_quality();
			if ((stack.hidden | stack.locked) & bit(delta_part(d))) {
				return;
			}
			d.edit.map    = ed.map;
			d.edit.object = shared_from_obj(o);
			d.edit.before = d.edit.after = {true, o->get_tile(), o->get_framenum()};
			toggle(d);
		};
		if (click) {
			original(target);
		} else {
			auto* map = game()->get_map();
			// Include adjacent chunks for elevated and wide sprites.
			for (int cy = std::max(0, t / 16 - 1); cy <= std::min(c_num_chunks - 1, b / 16 + 1); ++cy) {
				for (int cx = std::max(0, l / 16 - 1); cx <= std::min(c_num_chunks - 1, r / 16 + 1); ++cx) {
					if (!map->is_chunk_read(cx, cy)) {
						continue;
					}
					Object_iterator iter(map->get_chunk(cx, cy)->get_objects());
					while (auto* o = iter.get_next()) {
						original(o);
					}
				}
			}
		}
		require_layer(hit, "No editable objects or painted floors here. K switches layers.");
		add_floors(a.parts, tiles);
		if (a.parts.empty()) {
			g.picked = {};
			g.mode   = SelectionMode::Box;
			notice("Selection cleared");
			return;
		}
		measure(a, true);
		int kinds = 0;
		for (auto& d : a.parts) {
			kinds |= bit(delta_part(d));
		}
		g.layer    = stack.active;
		g.category = (kinds & bit(Structures))                      ? 0
					 : (kinds & (bit(AnimalsPart) | bit(EggsPart))) ? 3
					 : (kinds & bit(Vegetation))                    ? 2
																	: 1;
		g.picked   = std::move(a);
		g.mode     = SelectionMode::Selected;
		g.turns    = 0;
		notice("Area selected   /   " + group_count(g.picked) + "   /   " + layer.name);
	} catch (const std::exception& e) {
		notice(e.what());
	}
}

Assembly read_prefab(const fs::path& file) {
	require_layer(fs::file_size(file) < 8 * 1024 * 1024, "Prefab too large");
	auto stack = read_stack(file);
	require_layer(stack.layers.size() == 1, "Expected a single prefab");
	auto& layer = stack.layers.front();
	require_layer(layer.heights.empty() && layer.textures.empty(), "Unsupported prefab terrain");
	Assembly a;
	a.parts    = std::move(layer.data);
	a.category = layer.name;
	a.name     = file.stem().string();
	measure(a);
	return a;
}

void prefab_page(int page) {
	auto& g = ed.group;
	g.page  = std::clamp(page, 0, std::max(0, int(g.files.size()) - 1) / 6);
	g.cards.clear();
	for (int i = 6 * g.page; i < std::min(int(g.files.size()), 6 * g.page + 6); ++i) {
		try {
			g.cards.push_back(read_prefab(g.files[i]));
		} catch (const std::exception& e) {
			Assembly a;
			a.name     = g.files[i].stem().string();
			a.category = e.what();
			g.cards.push_back(std::move(a));
		}
	}
}

// Copies are new placements, never overrides of the original game item.
void portable_part(Delta& d) {
	d.edit.object.reset();
	if (d.edit.before.present) {
		d.edit.before = {};
		d.quality     = d.shape == 338 ? 8 : ShapeID::get_info(d.shape).has_quantity() ? 1 : 0;
	}
}

void save_prefab() {
	auto& g = ed.group;
	require_layer(g.title.find_first_not_of(" ") != string::npos, "Enter a prefab name");
	LayerStack out;
	out.layers[0].name = prefab_kinds[g.category];
	out.layers[0].data = g.picked.parts;
	for (auto& d : out.layers[0].data) {
		portable_part(d);
		for (auto& f : d.edit.tiles) {
			f.before = f.after;
		}
	}
	auto file = write_stack(out, g.title, ".prefab");
	typing(false);
	g.mode = SelectionMode::Selected;
	notice("Prefab saved   /   " + file.filename().string());
}

Tile_coord group_point(const Assembly& a, Tile_coord p, int turns, Tile_coord anchor, int w = 1, int h = 1) {
	int x = p.tx - a.x0, y = p.ty - a.y0, cols = a.width(), rows = a.depth();
	for (int i = 0; i < turns; ++i) {
		const int u = rows - 1 - y + h - 1;
		y           = x;
		x           = u;
		std::swap(cols, rows);
		std::swap(w, h);
	}
	return {anchor.tx - cols + 1 + x, anchor.ty - rows + 1 + y, p.tz};
}

Item turn_item(Item id, int turns) {
	if (!turns) {
		return id;
	}
	if (beast(id.shape) || id.info().is_npc()) {
		id.frame = (id.frame + 16 * turns) % 64;
	} else if (id.shape == 435 && id.frame < 2) {
		id.frame ^= turns & 1;
	} else if (id.shape == 873) {
		id.frame = (id.frame & ~3) | ((id.frame + turns) & 3);
	} else if (perpendicular(id.shape) >= 0 && (turns & 1)) {
		Item other{perpendicular(id.shape), id.frame};
		if (buildable(other) && other.w() == id.h() && other.h() == id.w()) {
			return other;
		}
		id.frame = id.info().get_rotated_frame(id.frame, turns);
	} else if (id.w() != id.h()) {
		id.frame = id.info().get_rotated_frame(id.frame, turns);
	}
	return id;
}

// Roof frames encode their place on the slope. For a full house keep
// the slope together, transposing the sheet on a rectangular quarter turn.
std::pair<Item, Tile_coord> oriented_part(const Assembly& a, const Delta& d, int turns, Tile_coord anchor) {
	auto p = d.edit.after.tile;
	Item src{d.shape, d.edit.after.frame};
	if (turns && category(src.shape) == Roofs && p.tz == 5 && (a.width() == 12 || a.width() == 16)
		&& (a.depth() == 12 || a.depth() == 16)) {
		const auto count = std::count_if(a.parts.begin(), a.parts.end(), [](const Delta& piece) {
			return piece.edit.after.present && category(piece.shape) == Roofs && piece.edit.after.tile.tz == 5;
		});
		if (count == a.width() * a.depth() / 16) {
			auto q = group_point(a, p, 0, anchor);
			if ((turns & 1) && a.width() != a.depth()) {
				src.frame ^= 32;
				q = {anchor.tx + p.ty - a.y1, anchor.ty + p.tx - a.x1, p.tz};
			}
			return {src, q};
		}
	}
	return {d.edit.egg ? src : turn_item(src, turns), group_point(a, p, turns, anchor, src.w(), src.h())};
}

Item turn_floor(Item id, int turns) {
	for (const auto& rug : rugs) {
		if (rug.shape == id.shape) {
			for (int j = 0; j < 9; ++j) {
				if (rug.frames[j] == id.frame) {
					int n = j;
					for (int i = 0; i < turns; ++i) {
						n = (n % 3) * 3 + 2 - n / 3;
					}
					return {id.shape, rug.frames[n]};
				}
			}
		}
	}
	return id;
}

void paste_area(bool erase) {
	auto&       g    = ed.group;
	const bool  move = erase || g.mode == SelectionMode::Move;
	const auto& a    = g.picked;
	require_layer(!a.parts.empty(), "Select an area first");
	auto  old = snapshot(), next = old;
	auto& layer = next.layers[next.active];
	require_layer(layer.visible && !layer.locked, "Select an unlocked visible layer");
	require_layer(!move || next.active == g.layer, "Layer changed. Select again");
	std::set<OriginalKey>  originals;
	std::set<Game_object*> moving;
	std::set<TileKey>      cut;
	for (const auto& d : a.parts) {
		require_layer(!((old.hidden | old.locked) & bit(delta_part(d))), "Group hidden or locked");
		if (!move) {
			continue;
		}
		if (d.edit.before.present) {
			require_layer(
					d.edit.map == ed.map && live(d.edit.object, d.edit.after) && group_prop(d.edit.object.get())
							&& d.edit.object->get_quality() == d.quality,
					"Original changed. Select again");
			require_layer(!erase || empty_container(d.edit.object.get()), "Empty containers before removing them");
			require_layer(originals.insert(original_key(d)).second, "Select identical stacked items separately");
		}
		if (d.edit.object) {
			moving.insert(d.edit.object.get());
		}
		for (const auto& t : d.edit.tiles) {
			cut.emplace(ed.map, t.x, t.y);
		}
	}
	FloorIndex floors;
	auto&      data    = layer.data;
	size_t     removed = 0;
	for (auto it = data.begin(); it != data.end();) {
		auto& e = it->edit;
		if (!e.tiles.empty()) {
			for (const auto& t : e.tiles) {
				TileKey key{e.map, t.x, t.y};
				if (cut.count(key)) {
					++removed;
				} else {
					floors[key] = t;
				}
			}
			it = data.erase(it);
		} else if (e.object && moving.count(e.object.get())) {
			if (!e.before.present) {
				++removed;
			}
			it = data.erase(it);
		} else {
			++it;
		}
	}
	require_layer(removed + originals.size() == cut.size() + moving.size(), "Selection changed. Select again");
	if (erase) {
		for (auto d : a.parts) {
			if (!d.edit.before.present) {
				continue;
			}
			d.edit.object.reset();
			d.edit.after = {};
			d.revision   = ++next_revision;
			data.push_back(std::move(d));
		}
	} else {
		const int turns = g.turns;
		auto      point = [&](Tile_coord p, int w = 1, int h = 1) {
			auto q = group_point(a, p, turns, ed.pos, w, h);
			require_layer(q.tx >= 0 && q.tx < c_num_tiles && q.ty >= 0 && q.ty < c_num_tiles, "Outside the map");
			return q;
		};
		auto base = compose(old);
		for (auto d : a.parts) {
			auto& e = d.edit;
			if (!e.tiles.empty()) {
				for (auto& t : e.tiles) {
					auto    p = point({t.x, t.y, 0});
					TileKey key{ed.map, p.tx, p.ty};
					auto    cover = ed.covers.find(key);
					require_layer(cover == ed.covers.end() || cover->second <= old.active, "Floor covered by a higher layer");
					auto tile = ground(p.tx, p.ty);
					require_layer(safe_floor(tile), "Protected ground or site outside loaded area");
					auto original = base.floors.find(key);
					if (original != base.floors.end()) {
						tile = original->second.before;
					}
					Blocker why;
					auto    state = space(t.after, p, nullptr, 1, 1, 1, 8 * c_tilesize, &why, &moving);
					require_layer(state != Space::protected_tile && state != Space::outside, why.describe());
					floors[key] = {p.tx, p.ty, tile, turn_floor(t.after, turns)};
				}
				continue;
			}
			const auto [dst, p] = oriented_part(a, d, turns, ed.pos);
			require_layer(!e.before.present || (move && dst.shape == d.shape), "Copy this group to rotate it");
			require_layer(p.tx < c_num_tiles && p.ty < c_num_tiles, "Outside the map");
			require_layer(
					e.egg || e.new_person || buildable(dst) || usable(dst), "Unavailable rotated frame for " + label(dst.shape));
			require_layer(p.tx >= dst.w() - 1 && p.ty >= dst.h() - 1 && dst.sprite(), "Missing frame or outside map");
			if (e.egg) {
				for (auto& [key, existing] : base.objects) {
					auto& other = existing->edit;
					require_layer(
							!other.egg || !other.after.present || other.map != ed.map || other.after.tile != p
									|| moving.count(other.object.get()),
							"An egg already uses that tile");
				}
			} else {
				Blocker why;
				auto    state = space(dst, p, nullptr, 0, 0, 0, 8 * c_tilesize, &why, &moving);
				require_layer(state == Space::free, why.describe());
				if (d.behaviour || e.new_person) {
					require_layer(dry(p.tx, p.ty, dst.w(), dst.h()), "Choose dry land");
				}
			}
			if (e.new_person) {
				auto actor = std::make_shared<Person>(*e.new_person);
				for (auto& slot : actor->routine.slots) {
					for (auto& stop : slot.points) {
						stop = point(stop);
					}
				}
				actor->routine.home = p;
				e.new_person        = actor;
			}
			e.map = ed.map;
			e.object.reset();
			e.base_egg.reset();
			e.spawned.reset();
			e.egg_state = EggState::Authored;
			e.after     = {true, p, dst.frame};
			d.shape     = dst.shape;
			d.revision  = ++next_revision;
			data.push_back(std::move(d));
		}
	}
	add_floors(data, floors);
	change_stack(std::move(old), std::move(next));
	const auto msg = erase ? "Selection removed" : move ? "Selection moved" : "Selection placed";
	if (move) {
		cancel();
	}
	notice(msg);
}

void group_action(int a) {
	auto& g = ed.group;
	try {
		if (a == SelectArea || a == OpenPrefabs) {
			cancel();
			ed.automatic = false;
			ed.lift      = 0;
			if (a == SelectArea) {
				g.mode = SelectionMode::Box;
				notice("Click items to toggle or drag a box");
			} else {
				for (const auto& f : fs::directory_iterator(layer_dir())) {
					if (f.is_regular_file() && f.path().extension() == ".prefab") {
						g.files.push_back(f.path());
					}
				}
				std::sort(g.files.begin(), g.files.end());
				prefab_page(0);
				g.mode = SelectionMode::Library;
				notice("Prefab library   /   " + to_string(g.files.size()) + " saved");
			}
		} else if (a == CloseGroup) {
			if (g.mode == SelectionMode::Name) {
				g.mode = SelectionMode::Selected;
				typing(false);
			} else {
				cancel();
			}
		} else if (a == NamePrefab) {
			save_prefab();
		} else if (a == PrefabKind) {
			g.category = (g.category + 1) % std::size(prefab_kinds);
		} else if (a == PrefabPrev || a == PrefabNext) {
			prefab_page(g.page + (a == PrefabNext ? 1 : -1));
		} else if (a == SavePrefab) {
			g.title.clear();
			g.mode = SelectionMode::Name;
			typing(true);
		} else if (a == CopyGroup) {
			g.clipboard = g.picked;
			for (auto& d : g.clipboard.parts) {
				portable_part(d);
			}
			notice("Selection copied   /   Ctrl+V to place");
		} else if (a == MoveGroup) {
			g.mode    = SelectionMode::Move;
			g.turns   = 0;
			ed.pos    = {g.picked.x1, g.picked.y1, 0};
			ed.pinned = true;
		} else if (a == TurnGroup) {
			if (g.mode == SelectionMode::Selected) {
				group_action(MoveGroup);
			}
			g.turns = (g.turns + 1) % 4;
		} else if (a == StampGroup || a == DeleteGroup) {
			paste_area(a == DeleteGroup);
		} else if (a == PasteGroup || (a >= PrefabFirst && a <= PrefabLast)) {
			if (a != PasteGroup) {
				auto& card = g.cards.at(a - PrefabFirst);
				require_layer(!card.parts.empty(), card.category);
				g.clipboard = card;
			}
			require_layer(!g.clipboard.parts.empty(), "Copy an area first");
			cancel();
			g.picked     = g.clipboard;
			g.turns      = 0;
			ed.pinned    = true;
			ed.automatic = false;
			ed.lift = ed.pos.tz = 0;
			g.mode              = SelectionMode::Paste;
			notice("Place selection   /   " + group_size(g.picked));
		}
	} catch (const std::exception& e) {
		notice(e.what());
	}
}

bool group_key(const SDL_KeyboardEvent& k) {
	auto&      g    = ed.group;
	const auto key  = k.key;
	bool       ctrl = k.mod & SDL_KMOD_CTRL;
	if (k.mod & SDL_KMOD_ALT) {
		return false;
	}
	if (g.mode == SelectionMode::Name || g.mode == SelectionMode::Library) {
		if (key == SDLK_ESCAPE) {
			group_action(CloseGroup);
		} else if (g.mode == SelectionMode::Name) {
			if (key == SDLK_BACKSPACE && !g.title.empty()) {
				g.title.pop_back();
			}
			if (key == SDLK_RETURN && !k.repeat) {
				group_action(NamePrefab);
			}
		} else if (key == SDLK_LEFT || key == SDLK_RIGHT) {
			group_action(key == SDLK_LEFT ? PrefabPrev : PrefabNext);
		}
		return true;
	}
	if (ed.typing || ed.worlds || ed.designer || ed.egg_dialog() || ed.help || ed.floor_book || ed.library || ed.panels.folded) {
		return false;
	}
	int act = 0;
	if (!ctrl && key == SDLK_M) {
		act = SelectArea;
	} else if (!ctrl && key == SDLK_U) {
		act = OpenPrefabs;
	} else if (ctrl && key == SDLK_V && !g.clipboard.parts.empty()) {
		act = PasteGroup;
	} else if (g.mode == SelectionMode::Selected) {
		if (ctrl && (key == SDLK_C || key == SDLK_D)) {
			group_action(CopyGroup);
			if (key == SDLK_D) {
				group_action(PasteGroup);
			}
			return true;
		}
		if (!ctrl && key == SDLK_DELETE) {
			act = DeleteGroup;
		} else if (!ctrl && key == SDLK_R) {
			group_action(MoveGroup);
			act = TurnGroup;
		} else if (!ctrl && key == SDLK_RETURN) {
			act = MoveGroup;
		}
	} else if (g.mode == SelectionMode::Move || g.mode == SelectionMode::Paste) {
		if (!ctrl && key == SDLK_R) {
			act = TurnGroup;
		} else if (!ctrl && key == SDLK_RETURN) {
			act = StampGroup;
		}
	}
	if (act && !k.repeat) {
		group_action(act);
	}
	return act != 0;
}
