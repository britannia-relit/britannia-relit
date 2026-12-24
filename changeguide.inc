// Browse the visible differences between two authored stacks. Game save
// progress, ambient actors and the live position of a patrol are not edits.
enum class ChangeKind {
	Added,
	Removed,
	Edited,
	Ground
};

struct ChangePoint {
	Tile_coord tile;
	ChangeKind kind;
	string     title, layer;
	int        count = 1;
};

constexpr int chart_size = 384, change_rows = 6;
constexpr int travel_size = 512, travel_step = c_num_tiles / travel_size;
constexpr int travel_margin = 6, travel_header = 42;
static_assert(c_num_tiles % travel_size == 0);

struct ChangeScope {
	int    parts = all_parts, layer = -1;
	string title;
};

struct ChangeGuide {
	ChangeScope               scope;
	std::optional<Tile_coord> picked;
	bool                      map_clicked = false, travel = false, destination = false;
	Page                     from  = Page::Library;
	bool                     local = false, visiting = false, saved = false;
	int                      filter = ChangesAll, selected = 0, left = 0, top = 0, globals = 0;
	int                      map = 0;
	Tile_coord               start;
	std::vector<ChangePoint> points;
	std::vector<int>         matches;
	int                      ground_locations = 0;

	struct Pin {
		int x, y, index, count = 1;
		int label_x = 0, label_y = 0, label_width = 0;
	};

	std::vector<Pin>    pins;
	std::vector<uint32> pixels;

	bool incoming() const {
		return from == Page::Review || (from == Page::Contents && scope.parts == all_parts && scope.layer < 0);
	}

	const ChangePoint& at(int i) const {
		return points[matches[i]];
	}

	const ChangePoint& focus() const {
		return at(selected);
	}

	Tile_coord target() const {
		return picked ? *picked : matches.empty() ? start : focus().tile;
	}

	int offset(int value, int origin) const {
		return travel ? value / travel_step : local ? (value - origin) * 8 + 4 : value / 8;
	}
};

string coordinates(Tile_coord pos) {
	return to_string(pos.tx) + ", " + to_string(pos.ty);
}

Textures visible_paint(const LayerStack& stack) {
	Textures result;
	if (!(stack.hidden & bit(Paint))) {
		for (auto& layer : stack.layers) {
			if (layer.visible) {
				for (auto& [tile, mask] : layer.textures) {
					overpaint(result[tile], mask);
				}
			}
		}
	}
	return result;
}

// Keep repeated new props separate. A carried or moved original has a
// stable identity on the base map. For additions compare the on-disk fields,
// including the complete dialogue and schedule, without runtime serials.
void compare_objects(ChangeGuide& guide, LayerStack& before, Composition& old, LayerStack& after, Composition& now) {
	std::map<uint64_t, string> owners;
	for (auto* stack : {&before, &after}) {
		for (const auto& layer : stack->layers) {
			for (const auto& d : layer.data) {
				owners[d.revision] = layer.name;
			}
		}
	}
	auto record = [](const Delta& d) {
		std::ostringstream line;
		write_delta(line, d);
		return line.str();
	};
	std::map<string, std::vector<const Delta*>> added;
	std::map<OriginalKey, const Delta*>         originals;
	for (const auto& [id, d] : old.objects) {
		if (d->edit.map != guide.map) {
			continue;
		}
		if (d->edit.before.present) {
			originals[original_key(*d)] = d;
		} else {
			added[record(*d)].push_back(d);
		}
	}
	auto emit = [&](const Delta& d, const Pos& from, const Pos& to) {
		if (!from.present && !to.present) {
			return;
		}
		string name  = d.edit.egg ? (d.edit.egg->muted ? "muted " : "") + lower(egg_classes[d.edit.egg->type()].name) + " egg"
					   : d.edit.new_person ? d.edit.new_person->name
					   : d.edit.old_person ? d.edit.old_person->name
										   : label(d.shape);
		auto   point = [&](Tile_coord p, ChangeKind kind, const string& verb) {
			guide.points.push_back({p, kind, verb + name, owners[d.revision]});
		};
		if (!from.present) {
			point(to.tile, ChangeKind::Added, "Added ");
		} else if (!to.present) {
			point(from.tile, ChangeKind::Removed, "Removed ");
		} else if (from.tile != to.tile) {
			point(to.tile, ChangeKind::Edited, "Moved ");
			point(from.tile, ChangeKind::Removed, "Moved from here / ");
		} else {
			point(to.tile, ChangeKind::Edited, "Edited ");
		}
	};
	for (const auto& [id, d] : now.objects) {
		auto& e = d->edit;
		if (e.map != guide.map) {
			continue;
		}
		if (e.before.present) {
			auto found = originals.find(original_key(*d));
			if (found == originals.end()) {
				emit(*d, e.before, e.after);
			} else {
				auto& prior = *found->second;
				if (record(prior) != record(*d)) {
					emit(*d, prior.edit.after, e.after);
				}
				originals.erase(found);
			}
		} else {
			auto& match = added[record(*d)];
			if (match.empty()) {
				emit(*d, e.before, e.after);
			} else {
				match.pop_back();
			}
		}
	}
	for (auto& [key, items] : added) {
		for (auto* d : items) {
			emit(*d, d->edit.after, {});
		}
	}
	for (auto& [key, d] : originals) {
		emit(*d, d->edit.after, d->edit.before);
	}
}

// Coalesce each kind of brush edit per 16x16 chunk. A pin always points
// to an actual changed tile, even for long, hollow or disjoint strokes.
template <class Map, class Same>
void compare_ground(ChangeGuide& guide, const Map& old, const Map& now, const string& title, Same same) {
	std::map<std::pair<int, int>, size_t> areas;
	auto                                  mark = [&](const TileKey& tile) {
		auto [map, x, y] = tile;
		if (map != guide.map) {
			return;
		}
		auto [it, first] = areas.emplace(std::make_pair(x / 16, y / 16), guide.points.size());
		if (first) {
			guide.points.push_back({Tile_coord(x, y, 0), ChangeKind::Ground, title, ""});
		} else {
			++guide.points[it->second].count;
		}
	};
	for (const auto& [key, v] : old) {
		if (!now.count(key)) {
			mark(key);
		}
	}
	for (const auto& [key, v] : now) {
		auto prior = old.find(key);
		if (prior == old.end() || !same(prior->second, v)) {
			mark(key);
		}
	}
}

void collect_changes(ChangeGuide& guide, LayerStack& before, LayerStack& after) {
	auto old = compose(before), now = compose(after);
	compare_objects(guide, before, old, after, now);
	compare_ground(guide, old.floors, now.floors, "Floor tiles", same_tile);
	auto equal = [](const auto& a, const auto& b) {
		return a == b;
	};
	compare_ground(guide, old.heights, now.heights, "Terrain heights", equal);
	compare_ground(guide, visible_paint(before), visible_paint(after), "Painted textures", equal);
	auto a = effective_settings(before), b = effective_settings(after);
	for (auto& [key, base] : original_settings) {
		if ((a.count(key) ? a.at(key) : base) != (b.count(key) ? b.at(key) : base)) {
			++guide.globals;
		}
	}
	std::stable_sort(guide.points.begin(), guide.points.end(), [&](const auto& a, const auto& b) {
		return a.tile.distance(guide.start) < b.tile.distance(guide.start);
	});
}

// Use the active campaign's terrain index directly. Reading these flats
// doesn't populate every game chunk or run any of the map's triggers.
void chart_background(ChangeGuide& guide) {
	Palette day;
	day.load(PALETTES_FLX, PATCH_PALETTES, PALETTE_DAY);
	auto*                          map = guide.destination ? game()->get_map(guide.map) : game()->get_map();
	std::map<Shape_frame*, uint32> colors;
	auto                           sample = [&](int x, int y, const uint8** pixels = nullptr) -> uint32 {
		int id = map->get_terrain_num(x / 16, y / 16);
		if (id < 0 || id >= map->get_num_chunk_terrains()) {
			return 0xff12262c;
		}
		auto* land = Game_map::get_terrain(id);
		if (!land) {
			return 0xff12262c;
		}
		auto flat = land->get_flat(x % 16, y % 16);
		if ((flat.get_framenum() & 31) >= flat.get_num_frames()) {
			return 0xff192a28;
		}
		auto* f = flat.get_shape();
		if (!f || f->is_empty()) {
			return 0xff192a28;
		}
		if (f->is_rle()) {
			return 0xff574f3d;
		}
		if (pixels) {
			*pixels = f->get_data();
		}
		auto [it, first] = colors.emplace(f, 0);
		if (first) {
			int r = 0, g = 0, b = 0;
			for (int i = 0; i < 64; i += 3) {
				auto k = f->get_data()[i];
				r += day.get_red(k);
				g += day.get_green(k);
				b += day.get_blue(k);
			}
			// Reduce saturated ocean blues so pins remain easy to spot.
			if (b > g * 2 && b > r * 2) {
				it->second = 0xff102f44;
			} else {
				it->second = 0xff000000u | ((r / 7 + 9) << 16) | ((g / 7 + 20) << 8) | (b / 7 + 22);
			}
		}
		return it->second;
	};
	const int size = guide.travel ? travel_size : chart_size;
	guide.pixels.resize(size * size);
	if (guide.local) {
		for (int y = 0; y < size / 8; ++y) {
			for (int x = 0; x < size / 8; ++x) {
				// One game tile occupies exactly eight pixels in the close-up.
				// Retain the terrain texture under the pins at native resolution.
				const uint8* pixels = nullptr;
				uint32       color  = sample(guide.left + x, guide.top + y, &pixels);
				for (int v = 0; v < 8; ++v) {
					auto* row = &guide.pixels[(8 * y + v) * size + 8 * x];
					if (!pixels || color == 0xff102f44) {
						std::fill_n(row, 8, color);
						continue;
					}
					for (int u = 0; u < 8; ++u) {
						auto k = pixels[v * 8 + u];
						row[u] = 0xff000000u | ((day.get_red(k) * 3 + 9) << 16) | ((day.get_green(k) * 3 + 20) << 8)
								 | (day.get_blue(k) * 3 + 22);
					}
				}
			}
		}
	} else {
		const int step = c_num_tiles / size;
		for (int y = 0; y < size; ++y) {
			for (int x = 0; x < size; ++x) {
				uint32 sum = 0;
				for (int j : {step / 4, step * 3 / 4}) {
					for (int i : {step / 4, step * 3 / 4}) {
						sum += (sample(x * step + i, y * step + j) & 0xfcfcfc) >> 2;
					}
				}
				guide.pixels[y * size + x] = 0xff000000u | sum;
			}
		}
	}
}

void chart_focus(ChangeGuide& guide, bool rebuild = false) {
	auto pos = guide.target();
	if (guide.local
		&& (rebuild || pos.tx < guide.left + 2 || pos.ty < guide.top + 2 || pos.tx >= guide.left + 46
			|| pos.ty >= guide.top + 46)) {
		guide.left = std::clamp(int(pos.tx) - 24, 0, c_num_tiles - 48);
		guide.top  = std::clamp(int(pos.ty) - 24, 0, c_num_tiles - 48);
		rebuild    = true;
	}
	if (!rebuild && !guide.pixels.empty()) {
		return;
	}
	chart_background(guide);
	guide.pins.clear();
	std::map<std::pair<int, int>, size_t> occupied;
	for (int i = 0; i < int(guide.matches.size()); ++i) {
		auto tile = guide.at(i).tile;
		int  x = guide.offset(tile.tx, guide.left), y = guide.offset(tile.ty, guide.top);
		const int size = guide.travel ? travel_size : chart_size;
		if (x < 0 || x >= size || y < 0 || y >= size) {
			continue;
		}
		int step           = guide.travel ? 4 : guide.local ? 8 : 9;
		auto [it, new_pin] = occupied.emplace(std::make_pair(x / step, y / step), guide.pins.size());
		if (new_pin) {
			guide.pins.push_back({x, y, i});
		} else {
			++guide.pins[it->second].count;
		}
	}
	if (guide.local || guide.travel) {
		return;
	}
	// Reserve space for each pin and avoid covering its neighbours with
	// a count. In dense areas retain the points and skip crowded labels.
	std::vector<bool> used(chart_size * chart_size);
	auto              reserve = [&](int left, int top, int width, int height, bool check) {
		for (int pass = check ? 0 : 1; pass < 2; ++pass) {
			for (int y = std::max(0, top); y < std::min(chart_size, top + height); ++y) {
				for (int x = std::max(0, left); x < std::min(chart_size, left + width); ++x) {
					if (pass) {
						used[y * chart_size + x] = true;
					} else if (used[y * chart_size + x]) {
						return false;
					}
				}
			}
		}
		return true;
	};
	for (auto& pin : guide.pins) {
		reserve(pin.x - 12, pin.y - 12, 25, 25, false);
	}
	for (auto& pin : guide.pins) {
		if (pin.count < 2) {
			continue;
		}
		int w = Hd_text::width(to_string(pin.count), 13, Hd_text::bold) + 10;
		int t = std::clamp(pin.y - 10, 0, chart_size - 21);
		for (int l : {pin.x + 14, pin.x - w - 14}) {
			if (l < 0 || l + w > chart_size || !reserve(l - 1, t - 1, w + 2, 23, true)) {
				continue;
			}
			pin.label_x     = l;
			pin.label_y     = t;
			pin.label_width = w;
			break;
		}
	}
}

void chart_filter(ChangeGuide& guide, int filter) {
	guide.filter = filter;
	guide.picked.reset();
	guide.map_clicked = false;
	guide.matches.clear();
	guide.ground_locations = 0;
	for (int i = 0; i < int(guide.points.size()); ++i) {
		bool ground = guide.points[i].kind == ChangeKind::Ground;
		guide.ground_locations += ground;
		if (filter == ChangesAll || (filter == ChangesGround) == ground) {
			guide.matches.push_back(i);
		}
	}
	guide.selected = 0;
	if (guide.matches.empty()) {
		guide.local = false;
	}
	chart_focus(guide, true);
}

// Inspect a copy of one layer, including its ground edits, without touching
// the active layer, Solo, visibility switches or the live objects.
LayerStack map_layer(LayerStack& stack, int index) {
	LayerStack result;
	if (index >= 0) {
		result.layers.front()         = std::move(stack.layers.at(index));
		result.layers.front().visible = true;
	}
	return result;
}

void open_changes(bool saved, ChangeScope scope = {}) {
	auto& m      = ed.manager;
	auto  guide  = std::make_shared<ChangeGuide>();
	guide->map   = game()->get_map()->get_num();
	guide->from  = m.guide ? m.guide->from : m.page;
	guide->start = m.guide ? m.guide->start : game()->get_main_actor()->get_tile();
	guide->saved = saved;
	guide->scope = m.guide ? m.guide->scope : std::move(scope);
	guide->travel = !guide->incoming() && (editing_details() || m.from_details || ed.managing || !guide->scope.title.empty());
	auto current  = snapshot();
	if (guide->incoming()) {
		auto next = proposed(m, current);
		collect_changes(*guide, current, next);
	} else {
		auto base = saved ? read_stack(ed.source_path) : LayerStack{};
		auto& filter = guide->scope;
		if (filter.layer >= 0) {
			// Layers have names but no persistent IDs. Match duplicate names
			// by occurrence rather than silently comparing with a neighbour.
			const auto& name       = current.layers.at(filter.layer).name;
			int         occurrence = 0, previous = -1;
			for (int i = 0; i < filter.layer; ++i) {
				occurrence += current.layers[i].name == name;
			}
			for (int i = 0; saved && i < int(base.layers.size()); ++i) {
				if (base.layers[i].name == name && occurrence-- == 0) {
					previous = i;
					break;
				}
			}
			base    = map_layer(base, previous);
			current = map_layer(current, filter.layer);
		} else if (filter.parts != all_parts) {
			base    = filtered(std::move(base), filter.parts);
			current = filtered(std::move(current), filter.parts);
		}
		collect_changes(*guide, base, current);
	}
	chart_filter(*guide, ChangesAll);
	std::cout << "[changes] " << guide->points.size() << " locations, " << guide->globals << " settings"
			  << (guide->scope.title.empty() ? "" : "   /   " + guide->scope.title) << std::endl;
	m.guide = std::move(guide);
	m.page  = Page::ChangeMap;
}

// Search around the target, keeping the marked tile in view and avoiding
// walls, water and contact effects. Skip automatic egg activation on arrival.
void chart_jump(const Tile_coord& target, bool returning = false, bool exact = false) {
	auto* avatar = game()->get_main_actor();
	for (int radius = returning || exact ? 0 : 1; radius <= 10; ++radius) {
		for (int dy = -radius; dy <= radius; ++dy) {
			for (int dx = -radius; dx <= radius; ++dx) {
				if (std::max(std::abs(dx), std::abs(dy)) != radius) {
					continue;
				}
				int x = target.tx + dx, y = target.ty + dy;
				if (x < 0 || x >= c_num_tiles || y < 0 || y >= c_num_tiles) {
					continue;
				}
				Tile_coord spot(x, y, returning ? target.tz : 0);
				if ((returning || exact) && spot == avatar->get_tile()) {
					return;
				}
				ensure(game()->get_map(), spot);
				auto floor = ground(x, y);
				if (!floor || floor.info().has_contact_effect()
					|| Map_chunk::is_blocked(spot, avatar->get_info().get_3d_height(), MOVE_WALK, 0, 0)) {
					continue;
				}
				game()->teleport_party(spot, true);
				game()->set_all_dirty();
				std::cout << "[changes] " << (returning ? "Returned" : "Visited") << " " << coordinates(target) << " from "
						  << coordinates(spot) << std::endl;
				return;
			}
		}
	}
	throw std::runtime_error("No walkable ground nearby. Choose another spot.");
}

// Interpret the first click in its original projection. SDL delivers
// the second click after the world view has already zoomed in.
void pick_map_position(ChangeGuide& g) {
	const auto& f = ed.panels.frames[MapPane];
	int         x = ed.px - f.x - 22, y = ed.py - f.y - 75;
	if (x < 0 || y < 0 || x >= chart_size || y >= chart_size) {
		return;
	}
	int match = -1, best = 8 * 8;
	for (const auto& pin : g.pins) {
		if (g.local) {
			if (pin.x / 8 == x / 8 && pin.y / 8 == y / 8) {
				match = pin.index;
				break;
			}
			continue;
		}
		if (x >= pin.label_x && x < pin.label_x + pin.label_width && y >= pin.label_y && y < pin.label_y + 21) {
			match = pin.index;
			break;
		}
		int dx = x - pin.x, dy = y - pin.y;
		int dist = dx * dx + dy * dy;
		if (dist < best) {
			best  = dist;
			match = pin.index;
		}
	}
	if (match >= 0) {
		g.selected = match;
		g.picked.reset();
	} else {
		g.picked = g.local ? Tile_coord(g.left + x / 8, g.top + y / 8, 0) : Tile_coord(x * 8 + 4, y * 8 + 4, 0);
	}
	g.map_clicked = true;
	if (!g.local) {
		g.local = true;
		chart_focus(g, true);
	}
	std::cout << "[changes] Map position " << coordinates(g.target()) << std::endl;
}

// Scoped maps snap to the nearest visible marker. The toolbar map
// uses the identical projection with an empty set of pins.
std::optional<Tile_coord> travel_target(const ChangeGuide& g, const ChangeGuide::Pin** hit = nullptr) {
	const auto& f = ed.panels.frames[TravelPane];
	int         x = ed.px - f.x - travel_margin, y = ed.py - f.y - travel_header;
	if (x < 0 || y < 0 || x >= travel_size || y >= travel_size) {
		return {};
	}
	if (g.local) {
		return Tile_coord(g.left + x / 8, g.top + y / 8, 0);
	}
	int                     best    = 37;
	const ChangeGuide::Pin* nearest = nullptr;
	for (const auto& pin : g.pins) {
		int dx = x - pin.x, dy = y - pin.y;
		if (dx * dx + dy * dy < best) {
			best    = dx * dx + dy * dy;
			nearest = &pin;
		}
	}
	if (nearest) {
		if (hit) {
			*hit = nearest;
		}
		return g.at(nearest->index).tile;
	}
	return Tile_coord(x * travel_step + travel_step / 2, y * travel_step + travel_step / 2, 0);
}

void change_action(int action) {
	auto& m = ed.manager;
	if (action == TravelMap) {
		auto guide    = std::make_shared<ChangeGuide>();
		guide->travel = true;
		chart_background(*guide);
		ed.painting = false;
		ed.pending  = -1;
		ed.world_hint.clear();
		typing(false);
		m.guide   = std::move(guide);
		m.page    = Page::ChangeMap;
		ed.worlds = true;
		return;
	}
	if (m.guide && m.guide->travel) {
		if (action == TravelPick) {
			auto target = travel_target(*m.guide);
			if (!target) {
				return;
			}
			ed.world_hint.clear();
			m.guide->picked = target;
			chart_jump(*target, false, true);
			ed.pinned = ed.fine = false;
			// Drop a move preview at the old location without closing the map.
			if (ed.selected) {
				ed.selected.reset();
				ed.brush     = {};
				ed.masonry   = false;
				ed.automatic = true;
			}
			return;
		}
		if (action != ChangesBack) {
			return;
		}
		m.page = m.guide->from;
		m.guide.reset();
		ed.worlds = ed.managing || m.page != Page::Library;
		ed.world_hint.clear();
		return;
	}
	ed.world_hint.clear();
	ed.pending = -1;
	typing(false);
	if (action == ShowChanges) {
		open_changes(false);
		return;
	}
	auto& g = *m.guide;
	if (action == ChangesBack || action == ChangesReturn) {
		if (g.visiting) {
			if (g.incoming()) {
				end_preview(false);
			}
			g.visiting = false;
			if (g.incoming() || action == ChangesReturn) {
				chart_jump(g.start, true);
			}
		} else if (action == ChangesReturn) {
			chart_jump(g.start, true);
		} else {
			m.page = g.from;
			m.guide.reset();
		}
		return;
	}
	if (action == ChangesDone && g.visiting && !g.incoming()) {
		if (ed.managing && !leave_solo()) {
			return;
		}
		cancel();
		return;
	}
	if (g.visiting && action != ChangesNext && action != ChangesPrev) {
		return;
	}
	if (action == ChangesSaved || action == ChangesBase) {
		open_changes(action == ChangesSaved);
		return;
	}
	if (action >= ChangesAll && action <= ChangesGround) {
		chart_filter(g, action);
		return;
	}
	if (action == ChangesPick || (action == ChangesTravel && !g.map_clicked)) {
		pick_map_position(g);
		return;
	}
	g.map_clicked = false;
	if (action == ChangesWorld || action == ChangesLocal) {
		g.local = action == ChangesLocal;
		chart_focus(g, true);
		return;
	}
	bool jumping = action == ChangesJump || action == ChangesTravel;
	int  n = int(g.matches.size()), index = g.selected;
	if (!n && !(jumping && g.picked)) {
		return;
	}
	if (action == ChangesNext || action == ChangesPrev) {
		if (!g.picked) {
			index = (g.selected + n + (action == ChangesNext ? 1 : -1)) % n;
		}
	} else if (action >= ChangesRow && action < ChangesRow + change_rows) {
		index = g.selected / change_rows * change_rows + action - ChangesRow;
	} else if (!jumping) {
		return;
	}
	if (!jumping && index >= n) {
		return;
	}
	if (g.visiting || jumping) {
		bool preview = g.incoming() && !g.visiting;
		if (preview) {
			auto old = snapshot(), next = proposed(m, old);
			begin_preview(std::move(old), std::move(next));
		}
		try {
			bool free_tile = jumping && g.picked.has_value();
			chart_jump(free_tile ? *g.picked : g.at(index).tile, false, action == ChangesTravel || free_tile);
		} catch (...) {
			if (preview) {
				end_preview(false);
			}
			throw;
		}
		g.visiting = true;
	}
	if (!jumping) {
		g.picked.reset();
	}
	g.selected = index;
	chart_focus(g);
}
