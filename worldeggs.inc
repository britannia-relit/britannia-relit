// World Builder trigger overlay and editor. GPL-2.0-or-later.

bool pad_trigger(int criteria) {
	return criteria == Egg_object::avatar_footpad || criteria == Egg_object::party_footpad;
}

const char* egg_method(const Egg_object& egg) {
	if (egg.get_type() == Egg_object::path) {
		return "Destination marker only";
	}
	constexpr const char* methods[]
			= {"Cached in  /  Avatar in the loaded area",
			   "Party member nearby",
			   "Avatar nearby",
			   "Avatar leaves the area",
			   "Avatar must step on the outlined tile",
			   "Party member must step on the outlined pad",
			   "Object placed in the area",
			   "External signal from another trigger"};
	return methods[egg.get_criteria()];
}

// Two screen pixels per shell pixel. The same silhouette is used for picking.
constexpr const char* shell[]
		= {"       ####       ", "      #hhhl#      ", "     #hhhlll#     ", "    #hwhllsll#    ", "   #hwwhllsslm#   ",
		   "   #hwhllllllm#   ", "  #hwhllsllllmm#  ", "  #hhllllllssmm#  ", " #hhllsslllsmmmD# ", " #hllsssllllmmmD# ",
		   " #hlllsllllmmmmD# ", "#hhllllllsmmmmmmD#", "#hllsllllmmmsmmmD#", "#hllllllmmmsssmmD#", "#hlssllmmmmmsmmDD#",
		   "#llsslmmmsmmmmmDD#", " #lllmmmmmmmsmDD# ", " #lmmmmssmmmmDDD# ", "  #mmmsmmmmmDDD#  ", "  #mmmmmmDDDDD#   ",
		   "   ##DDDDDDDD#    ", "     ########     "};
constexpr int egg_width = 36, egg_height = 2 * std::size(shell);

bool EggMarker::hit() const {
	const int u = ed.px - x + egg_width / 2, v = ed.py - y + egg_height;
	return u >= 0 && u < egg_width && v >= 0 && v < egg_height && shell[v / 2][u / 2] != ' ';
}

void draw_shell(Canvas& c, int x, int y, uint32 color, bool hot) {
	c.rect(x - 18, y - 6, 36, 10, 0x90081118, 5);
	for (int j = 0; j < egg_height / 2; ++j) {
		for (int i = 0; i < egg_width / 2; ++i) {
			const char p = shell[j][i];
			if (p == ' ') {
				continue;
			}
			int a = x - egg_width / 2 + 2 * i, b = y - egg_height + 2 * j;
			if (p == '#') {
				c.rect(a, b, 2, 2, hot ? ivory : 0xff24192b);
				continue;
			}
			c.rect(a, b, 2, 2, color);
			switch (p) {
			case 'w':
				c.rect(a, b, 2, 2, 0xfffff8e9);
				break;
			case 'h':
				c.rect(a, b, 2, 2, 0x9ffff6df);
				break;
			case 'l':
				c.rect(a, b, 2, 2, 0x42fff2d6);
				break;
			case 's':
				c.rect(a, b, 2, 2, 0xb51b0a23);
				break;
			case 'D':
				c.rect(a, b, 2, 2, 0x70160930);
				break;
			}
		}
	}
}

const Delta* authored_egg(const Object& object) {
	auto row = ed.egg_rows.find(object.get());
	if (row == ed.egg_rows.end()) {
		return nullptr;
	}
	return &ed.stack.layers[ed.owners.at(object.get())].data[row->second];
}

Tile_coord egg_tile(const Object& object) {
	const auto* d = authored_egg(object);
	return d ? d->edit.after.tile : object->get_tile();
}

void decorate_shell(Canvas& c, int x, int y, const Delta* d) {
	if (!d) {
		return;
	}
	if (!d->edit.before.present) {
		// Stagger the four-point glints above the shell.
		for (int i = 0; i < 3; i++) {
			int phase = (SDL_GetTicks() / 65 + i * 5) % 16;
			int size  = 2 + std::min(phase, 15 - phase) / 2;
			int u = x + (i - 1) * 12, v = y - egg_height - 2 - phase - (i == 1 ? 7 : 0);
			c.rect(u - size, v - 1, 2 * size + 1, 3, 0xcc412a13);
			c.rect(u - 1, v - size - 1, 3, 2 * size + 3, 0xcc412a13);
			c.rect(u - size, v, 2 * size + 1, 1, gold);
			c.rect(u, v - size - 1, 1, 2 * size + 3, ivory);
			if (size >= 4) {
				c.rect(u - 1, v - 1, 3, 3, 0xffffef94);
			}
		}
	}
	if (d->edit.egg->muted) {
		for (int r : {3, 1}) {
			for (int i = -14; i <= 14; i++) {
				for (int sign : {-1, 1}) {
					c.rect(x + i - r, y - 20 + sign * i - r, 2 * r + 1, 2 * r + 1, r == 3 ? ink : 0xffff5048);
				}
			}
		}
	}
}

// Use weak references to the last painted markers. Never activate an egg or
// keep a chunk resident just because its details are open.
bool click_egg(bool twice) {
	for (auto i = ed.eggs.rbegin(); i != ed.eggs.rend(); ++i) {
		if (!i->hit() || i->object.expired()) {
			continue;
		}
		if (!twice) {
			return true;
		}
		ed.inspecting.push_back(i->object);
	}
	ed.egg_index = 0;
	return !ed.inspecting.empty();
}

// Match Chunk_cache::update_egg. Some eggs watch only the boundary tiles.
void trigger_area(Canvas& c, const Egg_object& egg) {
	const auto   area  = egg.get_area();
	const uint32 color = egg_classes[egg.get_type()].color;
	const uint32 rgb   = color & 0x00ffffff;
	for (int j = 0; j < area.h; ++j) {
		for (int i = 0; i < area.w; ++i) {
			const bool left = i == 0, right = i == area.w - 1, top = j == 0, bottom = j == area.h - 1;
			if (!egg.is_solid_area() && !(left || right || top || bottom)) {
				continue;
			}
			int gx, gy;
			game()->get_shape_location(Tile_coord(area.x + i, area.y + j, egg.get_lift()), gx, gy);
			// Clip to the map before projection so the tint stops at the letterbox.
			const int x0 = gx + 1 - c_tilesize, y0 = gy + 1 - c_tilesize;
			if (gx < 0 || gy < 0 || x0 >= game()->get_width() || y0 >= game()->get_height()) {
				continue;
			}
			auto [x, y] = screen(std::max(0, x0), std::max(0, y0));
			auto [u, v] = screen(std::min(gx + 1, game()->get_width()), std::min(gy + 1, game()->get_height()));
			c.rect(x, y, u - x, v - y, rgb | (egg.is_solid_area() ? 0x42000000u : 0x80000000u));
			line_box(c, x, y, u - x, v - y, rgb | 0x30000000u);
			if (left && x0 >= 0) {
				c.rect(x, y, 2, v - y, color);
			}
			if (right && gx < game()->get_width()) {
				c.rect(u - 2, y, 2, v - y, color);
			}
			if (top && y0 >= 0) {
				c.rect(x, y, u - x, 2, color);
			}
			if (bottom && gy < game()->get_height()) {
				c.rect(x, v - 2, u - x, 2, color);
			}
		}
	}
}

Object draw_eggs(Canvas& c) {
	// Allow for lift, raised terrain, and a shell standing above its tile.
	auto bounds = game()->get_win_tile_rect().enlarge(14);
	bounds.x    = FIX_COORD(bounds.x);
	bounds.y    = FIX_COORD(bounds.y);
	Chunk_intersect_iterator chunks(bounds);
	TileRect                 tiles;
	int                      cx, cy;
	while (chunks.get_next(tiles, cx, cy)) {
		auto* chunk = game()->get_map()->get_chunk_unsafe(cx, cy);
		if (!chunk) {
			continue;
		}
		Object_iterator objects(chunk->get_objects());
		while (auto* object = objects.get_next()) {
			auto* egg = object->as_egg();
			if (!egg || egg->get_type() < 1 || egg->get_type() > Egg_object::intermap) {
				continue;
			}
			int gx, gy;
			game()->get_shape_location(egg, gx, gy);
			auto [x, y] = screen(gx - c_tilesize / 2, gy - c_tilesize / 2);
			if (x < -egg_width / 2 || x >= ed.width + egg_width / 2 || y < 0 || y - egg_height >= ed.height) {
				continue;
			}
			ed.eggs.push_back({weak_from_obj(egg), x, y});
		}
	}
	for (auto& weak : ed.muted_eggs) {
		auto  object = weak.lock();
		auto* d      = authored_egg(object);
		if (!d || d->edit.map != ed.map) {
			continue;
		}
		int gx, gy;
		game()->get_shape_location(d->edit.after.tile, gx, gy);
		auto [x, y] = screen(gx - c_tilesize / 2, gy - c_tilesize / 2);
		if (x >= -egg_width && x < ed.width + egg_width && y >= 0 && y < ed.height + egg_height) {
			ed.eggs.push_back({weak, x, y});
		}
	}
	std::stable_sort(ed.eggs.begin(), ed.eggs.end(), [](const EggMarker& a, const EggMarker& b) {
		return a.y < b.y;
	});
	const EggMarker* hover = nullptr;
	int              hits  = 0;
	if (!ed.menu && !ed.over_ui && !ed.placing_egg) {
		for (const auto& marker : ed.eggs) {
			if (marker.hit()) {
				hover = &marker;
				++hits;
			}
		}
	}
	auto hovered = hover ? hover->object.lock() : Object{};
	if (hovered && hovered->get_chunk()) {
		trigger_area(c, *hovered->as_egg());
	}
	for (const auto& marker : ed.eggs) {
		auto object = marker.object.lock();
		if (!object) {
			continue;
		}
		const auto& style  = egg_classes[object->as_egg()->get_type()];
		draw_shell(c, marker.x, marker.y, style.color, &marker == hover);
		decorate_shell(c, marker.x, marker.y, authored_egg(object));
	}
	if (ed.placing_egg && !ed.over_ui) {
		int gx, gy;
		game()->get_shape_location(ed.pos, gx, gy);
		auto [x, y] = screen(gx - c_tilesize / 2, gy - c_tilesize / 2);
		draw_shell(c, x, y, egg_classes[Egg_object::weather].color, true);
	}
	if (hovered) {
		auto        object = hovered;
		auto&       egg    = *object->as_egg();
		const auto& style  = egg_classes[egg.get_type()];
		const int   w      = 356;
		int         x      = std::clamp(hover->x - w / 2, 10, ed.width - w - 10);
		int         y      = hover->y - egg_height - 65;
		if (y < 65) {
			y = hover->y + 10;
		}
		box(c, x, y, w, 56, ink, style.color);
		text(c, x + 12, y + 7, string(style.name) + " egg", 15, style.color, Hd_text::bold);
		text(c, x + 166, y + 8, hits > 1 ? "Double-click for " + to_string(hits) + " eggs" : "Double-click to inspect", 13, muted);
		auto* d = authored_egg(object);
		text(c, x + 12, y + 29, d && d->edit.egg->muted ? "Muted   /   Double-click to enable" : egg_method(egg), 14);
		return object;
	}
	return {};
}

string egg_effect(const Egg_object& egg) {
	const auto [a, b, d] = egg.get_egg_data();
	const int low = a & 255, high = a >> 8;
	switch (egg.get_type()) {
	case Egg_object::jukebox:
	case Egg_object::soundsfx:
		return string(egg.get_type() == Egg_object::jukebox ? "Music track " : "Sound effect #") + to_string(low)
			   + ((high & 1) ? "    /    Loop" : "    /    Play once");
	case Egg_object::voice:
		return "Speech track " + to_string(low);
	case Egg_object::usecode: {
		std::ostringstream out;
		out << "Function ";
		if (*egg.get_str1()) {
			out << egg.get_str1();
		} else {
			out << "0x" << std::hex << (egg.get_usecode() & 65535) << std::dec;
		}
		out << "    /    Quality " << egg.get_quality();
		return out.str();
	}
	case Egg_object::missile: {
		constexpr const char* directions[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
		int                   dir          = b & 255;
		return "Weapon #" + to_string(a) + "    /    " + (dir < 8 ? directions[dir] : "Target party") + "    /    Delay "
			   + to_string(b >> 8) + " ticks";
	}
	case Egg_object::teleport:
	case Egg_object::intermap:
		if (egg.get_type() == Egg_object::teleport && low != 255) {
			return "Destination egg #" + to_string(low);
		}
		return "Map " + to_string(egg.get_type() == Egg_object::intermap ? low : ed.map) + "    X "
			   + to_string(high % 12 * c_tiles_per_schunk + (b & 255)) + "    Y "
			   + to_string(high / 12 * c_tiles_per_schunk + (b >> 8)) + "    Lift " + to_string(d & 255);
	case Egg_object::weather: {
		constexpr const char* weather[] = {"Clear", "Snow", "Storm", "Sparkles", "Fog", "Overcast", "Clouds"};
		string                name      = low < 7 ? weather[low] : "Weather #" + to_string(low);
		if (low == 0) {
			return name;
		}
		return name + "    /    " + (high ? to_string(high) + " game minutes" : "Continuous");
	}
	case Egg_object::path:
		return "Path marker #" + to_string(egg.get_quality());
	case Egg_object::button:
		return "Activate external eggs within " + to_string(low) + " tiles";
	default:
		return "Unknown";
	}
}

struct SpawnRoutine {
	const char* name;
	const char* description;
};

// Initial behaviour assigned by Monster_actor::create, separate from the egg's trigger.
SpawnRoutine spawn_routine(int id) {
	switch (id) {
	case Schedule::combat:
		return {"Combat", "Seeks and attacks enemies."};
	case Schedule::horiz_pace:
		return {"Horizontal pace", "Paces east and west."};
	case Schedule::vert_pace:
		return {"Vertical pace", "Paces north and south."};
	case Schedule::talk:
		return {"Talk", "Approaches the Avatar to talk."};
	case Schedule::dance:
		return {"Dance", "Moves about and dances."};
	case Schedule::eat:
		return {"Eat", "Looks for food and eats."};
	case Schedule::farm:
		return {"Farm", "Works the fields with a scythe."};
	case Schedule::tend_shop:
		return {"Tend shop", "Stays near the shop and responds to its bell."};
	case Schedule::miner:
		return {"Mine", "Looks for ore and works it with a pick."};
	case Schedule::hound:
		return {"Hound", "Follows the Avatar when nearby."};
	case Schedule::stand:
		return {"Stand", "No movement routine is assigned."};
	case Schedule::loiter:
		return {"Loiter", "Walks to random nearby spots within about 12 tiles of spawn."};
	case Schedule::wander:
		return {"Wander", "Picks random destinations within 128 tiles of spawn on each axis."};
	case Schedule::blacksmith:
		return {"Blacksmith", "Works at the forge and anvil."};
	case Schedule::sleep:
		return {"Sleep", "Looks for a bed and sleeps."};
	case Schedule::wait:
		return {"Wait", "Waits in place for another order."};
	case Schedule::sit:
		return {"Sit", "Finds a seat and sits down."};
	case Schedule::graze:
		return {"Graze", "Wanders locally and stops to graze."};
	case Schedule::bake:
		return {"Bake", "Prepares dough and bakes bread."};
	case Schedule::sew:
		return {"Sew", "Uses cloth and sewing tools."};
	case Schedule::shy:
		return {"Shy", "Keeps away from the Avatar."};
	case Schedule::lab:
		return {"Lab", "Works with laboratory equipment."};
	case Schedule::thief:
		return {"Thief", "Tries to steal from the Avatar."};
	case Schedule::waiter:
		return {"Waiter", "Takes orders and serves food."};
	case Schedule::special:
		return {"Special", "No standard movement routine is assigned."};
	case Schedule::kid_games:
		return {"Play", "Plays games with nearby children."};
	case Schedule::eat_at_inn:
		return {"Eat at inn", "Sits at a table and waits for food."};
	case Schedule::duel:
		return {"Duel", "Practises combat with a partner or target."};
	case Schedule::preach:
		return {"Preach", "Addresses a congregation."};
	case Schedule::patrol:
		return {"Patrol", "Follows numbered path markers and carries out their orders."};
	case Schedule::desk_work:
		return {"Desk work", "Finds a desk and works there."};
	case Schedule::follow_avatar:
		return {"Follow Avatar", "Travels with the Avatar."};
	case Schedule::walk_to_schedule:
		return {"Walk to schedule", "Travels to the next scheduled activity."};
	case Schedule::street_maintenance:
		return {"Street maintenance", "Tends lamps and shutters."};
	case Schedule::arrest_avatar:
		return {"Arrest", "Approaches the Avatar to make an arrest."};
	default:
		if (id >= Schedule::first_scripted_schedule) {
			return {"Scripted", "The installed mod defines this behaviour."};
		}
		return {"Unknown", "No standard behaviour for this schedule."};
	}
}

void profile_card(Canvas& c, int x, int y, int w, const Person& p) {
	box(c, x, y, 100, 115, ink, border);
	stamp(c, {p.body, 0}, x + 3, y + 3, 94, 109, false, People::sprite(p, 0), 4.0);
	x += 113;
	w -= 113;
	text(c, x, y + 5, Hd_text::fit(p.name, 18, w, Hd_text::bold), 18, ivory, Hd_text::bold);
	text(c, x, y + 34, string("Custom NPC   /   ") + People::roles[p.role], 14, teal);
	text(c, x, y + 60, p.routine.daily ? "Daily schedule" : People::movements[p.routine.slots[0].mode], 14, muted);
	text(c, x, y + 86, Hd_text::fit(p.greeting, 14, w), 14, ivory);
}

void spawn_card(Canvas& c, int x, int y, int w, const Egg_object& egg) {
	const auto [a, b, d] = egg.get_egg_data();
	const Item asset{egg.get_monster_shape(), d ? b & 255 : b >> 10};
	const bool valid = asset && asset.shape < art().get_num_shapes();
	const bool actor = valid && asset.info().is_npc();
	box(c, x, y, 112, 118, ink, border);
	auto* sprite = valid ? asset.sprite() : nullptr;
	if (sprite && !sprite->is_empty()) {
		stamp(c, asset, x + 5, y + 5, 102, 108, false, sprite, 5.0);
	} else {
		text(c, x + 18, y + 48, "No artwork", 14, muted);
	}
	x += 128;
	w -= 128;
	text(c, x, y, Hd_text::fit(valid ? label(asset.shape) : "Unknown spawn", 19, w, Hd_text::bold), 19, ivory, Hd_text::bold);
	text(c, x, y + 25, "Shape " + to_string(asset.shape) + "    /    Frame " + to_string(asset.frame), 14, muted);
	if (!actor) {
		text(c, x, y + 55, "Creates an item at the egg’s location.", 14, teal);
		return;
	}
	constexpr const char* alignment[] = {"Default alignment", "Good", "Evil", "Chaotic"};
	const int             count = egg.get_monster_count(), schedule = a >> 8;
	text(c, x, y + 45, string(count > 1 ? "Count 1–" : "Count ") + to_string(count) + "    /    " + alignment[a & 3], 14, muted);
	const auto routine = spawn_routine(schedule);
	text(c, x, y + 68, "Schedule " + to_string(schedule) + "    /    " + routine.name, 15, teal, Hd_text::bold);
	string line  = routine.description;
	size_t split = line.size();
	while (Hd_text::width(line.substr(0, split), 14) > w) {
		split = line.rfind(' ', split - 1);
		if (split == string::npos) {
			break;
		}
	}
	text(c, x, y + 89, line.substr(0, split), 14);
	if (split < line.size()) {
		text(c, x, y + 107, line.substr(split + 1), 14);
	}
}

// Fields are built from the draft for both drawing and input. Only Apply
// or a direct inspector command can change the live trigger registry.
struct EggControl {
	string                   name;
	int                      value, maximum;
	std::function<void(int)> set;
	string                   display;
};

void egg_destination(EggSpec& v, int x, int y) {
	v.a = (v.a & 255) | ((x / 256 + y / 256 * 12) << 8);
	v.b = (x & 255) | ((y & 255) << 8);
}

std::vector<EggControl> egg_controls(EggDraft& draft) {
	auto&                   v = draft.spec;
	auto&                   t = draft.tile;
	std::vector<EggControl> fields;
	auto                    field = [&](string name, int value, int max, std::function<void(int)> set, string title = "") {
		fields.push_back({name, value, max, std::move(set), title});
	};
	auto bits = [&](string name, int& word, int shift, int mask, int max, string title = "") {
		field(
				name, (word >> shift) & mask, max,
				[&word, shift, mask](int n) {
					word = (word & ~(mask << shift)) | (n << shift);
				},
				title);
	};
	constexpr const char* methods[] = {"Area loaded",   "Party near",   "Avatar near", "Avatar leaves",
									   "Avatar on pad", "Party on pad", "Item placed", "External signal"};
	bits("Trigger", v.flags, 4, 7, 7, methods[(v.flags >> 4) & 7]);
	bits("Distance", v.flags, 10, 31, 31, pad_trigger((v.flags >> 4) & 7) ? "Ignored on pads" : "");
	bits("Chance %", v.chance, 0, 255, 100);
	field("Tile X", t.tx, c_num_tiles - 1, [&t](int n) {
		t.tx = n;
	});
	field("Tile Y", t.ty, c_num_tiles - 1, [&t](int n) {
		t.ty = n;
	});
	field("Lift", t.tz, 255, [&t](int n) {
		t.tz = n;
	});
	int low = v.a & 255;
	switch (v.type()) {
	case Egg_object::monster: {
		if (v.profile) {
			break;
		}
		auto [shape, frame] = v.spawn_item();
		field(
				"Shape", shape, art().get_num_shapes() - 1,
				[&v, frame](int n) {
					v.c = n;
					v.b = frame;
				},
				shape < art().get_num_shapes() ? label(shape) : "");
		field("Frame", frame, 63, [&v, shape](int n) {
			v.c = shape;
			v.b = n;
		});
		if (shape >= art().get_num_shapes() || !ShapeID::get_info(shape).is_npc()) {
			break;
		}
		bits("Max count", v.a, 2, 63, 63);
		constexpr const char* align[] = {"Default", "Good", "Evil", "Chaotic"};
		bits("Alignment", v.a, 0, 3, 3, align[low & 3]);
		bits("Schedule", v.a, 8, 255, 31, spawn_routine(v.a >> 8).name);
		break;
	}
	case Egg_object::jukebox:
	case Egg_object::soundsfx:
	case Egg_object::voice:
		bits(v.type() == Egg_object::soundsfx ? "Sound ID" : "Track", v.a, 0, 255, 255);
		if (v.type() != Egg_object::voice) {
			bits("Loop", v.a, 8, 1, 1, v.a & 256 ? "On" : "Off");
		}
		break;
	case Egg_object::usecode:
		field(
				"Function ID", v.b, 65535,
				[&v](int n) {
					v.b = n;
					v.function.clear();
				},
				v.function);
		bits("Quality", v.a, 0, 255, 255);
		break;
	case Egg_object::missile: {
		constexpr const char* directions[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW", "Party"};
		bits("Weapon", v.a, 0, 65535, art().get_num_shapes() - 1, v.a < art().get_num_shapes() ? label(v.a) : "");
		bits("Direction", v.b, 0, 255, 8, (v.b & 255) < 9 ? directions[v.b & 255] : "");
		bits("Delay ticks", v.b, 8, 255, 255);
		break;
	}
	case Egg_object::teleport:
	case Egg_object::intermap: {
		if (v.type() == Egg_object::teleport) {
			bits("Path ID", v.a, 0, 255, 255, low == 255 ? "Coordinates" : "Marker");
			if (low != 255) {
				break;
			}
		} else {
			bits("Map", v.a, 0, 255, host() == "Black Gate" ? 0 : 3);
		}
		int x = (v.a >> 8) % 12 * 256 + (v.b & 255), y = (v.a >> 8) / 12 * 256 + (v.b >> 8);
		field("Target X", x, c_num_tiles - 1, [&v, y](int n) {
			egg_destination(v, n, y);
		});
		field("Target Y", y, c_num_tiles - 1, [&v, x](int n) {
			egg_destination(v, x, n);
		});
		bits("Target lift", v.c, 0, 255, 255);
		break;
	}
	case Egg_object::weather: {
		constexpr const char* weather[] = {"Clear", "Snow", "Storm", "Sparkles", "Fog", "Overcast", "Clouds"};
		bits("Weather", v.a, 0, 255, 6, low < 7 ? weather[low] : "");
		bits("Minutes", v.a, 8, 255, 255, v.a < 256 ? "Continuous" : "");
		break;
	}
	case Egg_object::path:
		bits("Path ID", v.a, 0, 255, 254);
		break;
	case Egg_object::button:
		bits("Radius", v.a, 0, 255, 255);
		break;
	}
	return fields;
}

// The egg picker owns its search and page. Opening it must not start
// a placement brush or change the item library's last selection.
constexpr int egg_page_size = 16;

void egg_filter() {
	auto&      b     = *ed.egg_draft->library;
	const auto query = lower(b.query);
	b.results.clear();
	b.page = 0;
	// Show a range of shapes first. A search keeps all matching frames together.
	std::set<int>       shown;
	std::vector<size_t> variants;
	for (size_t i = 0; i < b.choices.size(); ++i) {
		if (b.choices[i].search.find(query) != string::npos) {
			if (query.empty() && b.tab == EggItems && !shown.insert(b.choices[i].item.shape).second) {
				variants.push_back(i);
			} else {
				b.results.push_back(i);
			}
		}
	}
	b.results.insert(b.results.end(), variants.begin(), variants.end());
}

void egg_catalog(int tab) {
	auto& b  = ed.egg_draft->library.emplace();
	b.tab    = tab;
	auto add = [&](Item item, string title, string detail, string terms, std::shared_ptr<const Person> npc = {}) {
		b.choices.push_back({item, title, detail, lower(title + " " + detail + " " + terms), npc});
	};
	if (tab == EggPeople) {
		auto stack = snapshot();
		auto live  = compose(stack);
		for (const auto& layer : stack.layers) {
			for (const auto& d : layer.data) {
				const auto& e = d.edit;
				if (!e.new_person || !e.after.present || !live.objects.count(d.revision)) {
					continue;
				}
				auto& p = *e.new_person;
				add({p.body, 0}, p.name, People::roles[p.role], layer.name, e.new_person);
			}
		}
	} else if (tab == EggEnemies) {
		for (int shape : enemies) {
			Item item{shape, 0};
			if (buildable(item)) {
				add(item, label(shape), "Hostile   /   #" + to_string(shape), "enemy monster evil");
			}
		}
	} else if (tab == EggAnimals) {
		for (int shape : animals) {
			// Shape 477 is a named campaign character, not a generic fox.
			if (shape == 477 || shape >= art().get_num_shapes() || Assets::foreign(shape)) {
				continue;
			}
			Item item{shape, 0};
			if (item.info().is_npc() && buildable(item)) {
				add(item, label(shape), "Shape " + to_string(shape), "");
			}
		}
	} else if (ed.egg_draft->spec.type() == Egg_object::missile) {
		for (int s = 150; s < art().get_num_shapes(); ++s) {
			Item item{s, 0};
			if (Assets::foreign(s) || item.info().is_npc() || !item.info().get_weapon_info() || !item.sprite()
				|| item.sprite()->is_empty()) {
				continue;
			}
			add(item, label(s), "Weapon " + to_string(s), "");
		}
	} else {
		prepare_catalog();
		for (const auto& e : ed.catalog) {
			add(e.id, e.title, "#" + to_string(e.id.shape) + "  /  " + to_string(e.id.frame), e.search + " " + groups[e.category]);
		}
	}
	if (tab != EggItems || ed.egg_draft->spec.type() == Egg_object::missile) {
		std::stable_sort(b.choices.begin(), b.choices.end(), [](const auto& a, const auto& b) {
			return a.title < b.title;
		});
	}
	egg_filter();
	typing(true);
	std::cout << "[eggs] Library " << b.results.size() << " "
			  << (tab == EggPeople                                   ? "custom NPCs"
				  : tab == EggEnemies                                ? "enemies"
				  : tab == EggAnimals                                ? "animals"
				  : ed.egg_draft->spec.type() == Egg_object::missile ? "weapons"
																	 : "items")
			  << std::endl;
}

int egg_last_page(const EggBrowser& b) {
	return std::max(0, int(b.results.size()) - 1) / egg_page_size;
}

void egg_pick_asset(int id) {
	auto& d = *ed.egg_draft;
	auto& b = *d.library;
	auto& v = d.spec;
	if (id == EggBack) {
		typing(false);
		d.library.reset();
	} else if (id >= EggItems && id <= EggPeople) {
		egg_catalog(id);
	} else if (id == EggClear) {
		b.query.clear();
		egg_filter();
		typing(true);
	} else if (id == EggSearch) {
		typing(true);
	} else if (id == EggPagePrev || id == EggPageNext) {
		b.page = std::clamp(b.page + (id == EggPagePrev ? -1 : 1), 0, egg_last_page(b));
	} else if (id >= EggChoiceFirst && id < EggChoiceFirst + egg_page_size) {
		size_t i = b.page * egg_page_size + id - EggChoiceFirst;
		if (i >= b.results.size()) {
			return;
		}
		auto& pick = b.choices[b.results[i]];
		if (v.type() == Egg_object::missile) {
			v.a = pick.item.shape;
		} else {
			bool was_npc = bool(v.profile);
			bool was_enemy = !was_npc && enemy(v.spawn_item().shape);
			v.profile    = pick.profile;
			v.c          = pick.item.shape;
			v.b          = pick.item.frame;
			if (v.profile || was_npc || !(v.a & 252)) {
				v.a = (Schedule::loiter << 8) | 4;
			}
			// Keep the user's count. Switching back to a pet must not carry
			// the enemy's aggression into its new schedule.
			if (b.tab == EggEnemies && !was_enemy) {
				v.a = (Schedule::combat << 8) | (v.a & 252) | Actor::evil;
			} else if (was_enemy && b.tab != EggEnemies) {
				v.a = (Schedule::loiter << 8) | (v.a & 252);
			}
		}
		std::cout << "[eggs] Selected " << pick.title << " #" << pick.item.shape << ":" << pick.item.frame << std::endl;
		typing(false);
		d.library.reset();
		d.focus = -1;
		d.digits.clear();
		d.error.clear();
	}
}

void egg_open_picker() {
	auto& d = *ed.egg_draft;
	auto& v = d.spec;
	if (v.type() == Egg_object::monster || v.type() == Egg_object::missile) {
		egg_catalog(
				v.profile                                                         ? EggPeople
				: v.type() == Egg_object::monster && enemy(v.spawn_item().shape)  ? EggEnemies
				: v.type() == Egg_object::monster && animal(v.spawn_item().shape) ? EggAnimals
																				  : EggItems);
		return;
	}
	if (v.type() != Egg_object::teleport && v.type() != Egg_object::intermap) {
		return;
	}
	auto g    = std::make_shared<ChangeGuide>();
	g->travel = g->destination = true;
	g->map                     = v.type() == Egg_object::intermap ? v.a & 255 : ed.map;
	if (g->map < 0 || g->map > (host() == "Black Gate" ? 0 : 3)) {
		d.error = "Choose a campaign map first";
		return;
	}
	if (v.type() == Egg_object::intermap || (v.a & 255) == 255) {
		g->picked = Tile_coord((v.a >> 8) % 12 * 256 + (v.b & 255), (v.a >> 8) / 12 * 256 + (v.b >> 8), v.c & 255);
	}
	chart_background(*g);
	d.destination = std::move(g);
}

void egg_zoom(bool local) {
	auto& d = *ed.egg_draft;
	auto& g = *d.destination;
	if (g.local == local) {
		return;
	}
	if (local) {
		auto          t    = travel_target(g).value_or(g.picked.value_or(d.tile));
		constexpr int span = travel_size / 8;
		g.left             = std::clamp(int(t.tx) - span / 2, 0, c_num_tiles - span);
		g.top              = std::clamp(int(t.ty) - span / 2, 0, c_num_tiles - span);
	}
	g.local = local;
	chart_background(g);
}

void egg_wheel(int direction) {
	auto& d = *ed.egg_draft;
	if (d.destination) {
		egg_zoom(direction > 0);
	} else if (d.library) {
		egg_pick_asset(direction > 0 ? EggPagePrev : EggPageNext);
	}
}

void egg_map_action(int id) {
	auto& d = *ed.egg_draft;
	if (id == EggBack) {
		d.destination.reset();
	} else if (id == EggZoom) {
		egg_zoom(!d.destination->local);
	} else if (id == TravelPick) {
		auto t = travel_target(*d.destination);
		if (!t) {
			return;
		}
		auto& v = d.spec;
		if (v.type() == Egg_object::teleport) {
			v.a = 255;
		}
		egg_destination(v, t->tx, t->ty);
		d.destination.reset();
		d.error.clear();
		d.focus = -1;
		d.digits.clear();
		std::cout << "[eggs] Target " << coordinates(*t) << " lift " << (v.c & 255) << std::endl;
	}
}

void egg_library(Canvas& c, const EggDraft& d) {
	const auto&   b       = *d.library;
	const bool    weapons = d.spec.type() == Egg_object::missile;
	constexpr int w = 824, h = 542;
	auto [x, y] = pane_position(EggLibraryPane, (ed.width - w) / 2, (ed.height - h) / 2, w, h);
	box(c, x, y, w, h, 0xff142323, border);
	pane_header(c, EggLibraryPane, 54);
	button_box(c, x + 40, y + 12, 70, 31, EggBack, "Back");
	text(c, x + 126, y + 13, weapons ? "Choose weapon" : "Choose spawn", 22, gold, Hd_text::title);
	if (!weapons) {
		button_box(c, x + 322, y + 12, 80, 31, EggItems, "Items", b.tab == EggItems);
		button_box(c, x + 409, y + 12, 99, 31, EggEnemies, "Enemies", b.tab == EggEnemies);
		button_box(c, x + 515, y + 12, 121, 31, EggAnimals, "Animals", b.tab == EggAnimals);
		button_box(c, x + 644, y + 12, 159, 31, EggPeople, "Custom NPCs", b.tab == EggPeople);
	}
	int l = x + 21;
	box(c, l, y + 61, 462, 34, ink, ed.typing ? gold : border);
	ed.buttons.push_back({l, y + 61, 462, 34, EggSearch});
	text(c, l + 11, y + 69,
		 b.query.empty() ? b.tab == EggPeople ? "Search by name, role or layer" : "Search by name or shape number" : b.query + "|",
		 15, b.query.empty() ? muted : ivory);
	button_box(c, l + 470, y + 61, 66, 34, EggClear, "Clear");
	text(c, l + 555, y + 70, to_string(b.results.size()) + (b.results.size() == 1 ? " result" : " results"), 14, teal);
	int    first = b.page * egg_page_size;
	string hint  = b.tab == EggEnemies  ? "Enemies start with Evil alignment and Combat. You can adjust both after selection."
				   : b.tab == EggPeople ? "Choose a copy with its own dialogue and routine. The original stays in place."
										: "Click a picture to use it. Scroll for more choices.";
	for (int i = 0; i < egg_page_size && first + i < int(b.results.size()); ++i) {
		const auto& e = b.choices[b.results[first + i]];
		int         a = l + i % 4 * 197, z = y + 112 + i / 4 * 92, id = EggChoiceFirst + i;
		bool        hot      = ed.hover == id;
		auto        picked   = weapons ? Item{d.spec.a, 0} : d.spec.spawn_item();
		bool        selected = e.profile ? d.spec.profile && d.spec.profile->name == e.title && d.spec.profile->body == e.item.shape
										 : !d.spec.profile && picked.shape == e.item.shape && picked.frame == e.item.frame;
		box(c, a, z, 190, 85, hot ? 0xff304843 : selected ? 0xff1e3c36 : ink, hot ? gold : selected ? teal : border);
		ed.buttons.push_back({a, z, 190, 85, id});
		auto* sprite = e.profile ? People::sprite(*e.profile, 0) : e.item.sprite();
		if (sprite) {
			stamp(c, e.item, a + 4, z + 5, 62, 75, false, sprite, 4.0);
		}
		text(c, a + 70, z + 20, Hd_text::fit(e.title, 14, 114, Hd_text::bold), 14, hot ? gold : ivory, Hd_text::bold);
		text(c, a + 70, z + 45, e.detail, 13, muted);
		if (hot) {
			hint = e.title + "   /   " + e.detail + (e.profile ? "   /   " + e.profile->job : "");
		}
	}
	if (b.results.empty()) {
		text(c, l, y + 153,
			 b.tab == EggPeople && b.query.empty() ? "No custom NPCs in visible layers. Create and place one with N."
												   : "No matches. Try a different search.",
			 16, ivory);
	}
	int end = y + h - 48;
	text(c, l, end + 6, Hd_text::fit(hint, 14, 565), 14, muted);
	button_box(c, x + 609, end, 45, 31, EggPagePrev, "<");
	string pages = to_string(b.page + 1) + " / " + to_string(egg_last_page(b) + 1);
	text(c, x + 706 - Hd_text::width(pages, 14) / 2, end + 6, pages, 14, ivory);
	button_box(c, x + 758, end, 45, 31, EggPageNext, ">");
}

void apply_egg(bool remove) {
	auto&       draft  = *ed.egg_draft;
	const auto& v      = draft.spec;
	auto        object = ed.inspecting.empty() ? Object{} : ed.inspecting[ed.egg_index].lock();
	require_layer(base_id() && (object || ed.inspecting.empty()), "Egg no longer loaded");
	if (!leave_solo()) {
		throw std::runtime_error("Exit Solo first");
	}
	auto  old = snapshot(), next = old;
	auto& layer = next.layers[next.active];
	require_layer(layer.visible && !layer.locked, "Select a visible, unlocked layer");
	require_layer(!((next.locked | next.hidden) & bit(EggsPart)), "Show and unlock Environment in Details");
	auto owner = ed.owners.find(object.get());
	if (owner != ed.owners.end() && owner->second != next.active) {
		throw std::runtime_error("Select layer " + next.layers[owner->second].name + " first");
	}
	auto& rows = layer.data;
	auto  it   = std::find_if(rows.begin(), rows.end(), [&](const Delta& d) {
		return object && d.edit.egg && d.edit.object == object;
	});
	if (remove) {
		require_layer(it != rows.end(), "No custom edit to remove");
		rows.erase(it);
	} else {
		validate_egg(v);
		require_layer(
				!((v.flags & 32768) && ((v.flags >> 4) & 7) == Egg_object::party_near),
				"For Party near, turn off Auto-reset or choose Avatar near.");
		if (it == rows.end()) {
			require_layer(
					!object || (object->get_chunk() && object->get_map() == game()->get_map()), "Original egg no longer loaded");
			rows.emplace_back();
			it           = rows.end() - 1;
			it->shape    = object ? object->get_shapenum() : 275;
			it->edit.map = ed.map;
			if (object) {
				it->quality     = egg_identity(*object->as_egg());
				it->edit.before = {true, object->get_tile(), object->get_framenum()};
			}
		}
		it->revision = ++next_revision;
		it->edit.object.reset();
		it->edit.spawned.reset();
		it->edit.egg_state = EggState::Authored;
		it->edit.egg       = std::make_shared<EggSpec>(v);
		int frame          = v.type() == Egg_object::path                         ? 6
							 : object && object->as_egg()->get_type() == v.type() ? object->get_framenum()
																				  : 0;
		it->edit.after     = {true, draft.tile, frame};
	}
	const string message = remove ? "Egg edit removed" : v.muted ? "Egg muted" : "Egg enabled";
	change_stack(std::move(old), std::move(next));
	std::cout << "[eggs] " << message << " at " << coordinates(draft.tile);
	if (!remove && v.type() == Egg_object::monster) {
		std::cout << " lift " << draft.tile.tz << " spawn #" << v.spawn_item().shape << " flags " << v.flags << " chance "
				  << v.chance << " count " << ((v.a & 255) >> 2);
	}
	std::cout << std::endl;
	ed.inspecting.clear();
	ed.egg_draft.reset();
	notice(message);
}

// Exercise the real trigger by taking the final step, including the usual
// chance, time, lift and respawn rules. Never force a hatch from the inspector.
bool spawn_pad(const Egg_object& egg) {
	return egg.get_chunk() && egg.get_type() == Egg_object::monster && pad_trigger(egg.get_criteria());
}

void walk_onto_pad(const Object& obj) {
	if (!obj || !spawn_pad(*obj->as_egg()) || obj->get_map() != game()->get_map()) {
		return;
	}
	auto*      avatar = game()->get_main_actor();
	const auto dest   = obj->get_tile();
	ed.inspecting.clear();
	if (avatar->get_tile() == dest) {
		notice("Already on the pad. Step off and walk back.");
	} else if (!avatar->walk_path_to_tile(dest, game()->get_std_delay(), 0, 0)) {
		notice("No path onto the pad. Check the tile and lift.");
	} else {
		pause_world(false);
		notice("Walking onto pad at " + coordinates(dest));
	}
}

void egg_action(int id) {
	if (ed.egg_draft && ed.egg_draft->library) {
		return egg_pick_asset(id);
	}
	if (ed.egg_draft && ed.egg_draft->destination) {
		return egg_map_action(id);
	}
	if (!base_id()) {
		return;
	}
	if (id == EggCancel) {
		ed.egg_draft.reset();
		if (ed.inspecting.empty()) {
			ed.until = 0;
		}
		return;
	}
	const bool direct = !ed.egg_draft;
	if (direct) {
		if (id == EggWalk && !ed.inspecting.empty()) {
			return walk_onto_pad(ed.inspecting[ed.egg_index].lock());
		}
		if (ed.inspecting.empty() || (id != EggEdit && id != EggMute && id != EggRemove)) {
			return;
		}
		auto obj = ed.inspecting[ed.egg_index].lock();
		if (!obj) {
			return;
		}
		auto& draft = ed.egg_draft.emplace();
		auto* d     = authored_egg(obj);
		draft.spec  = d ? *d->edit.egg : egg_spec(*obj->as_egg());
		draft.tile  = egg_tile(obj);
		if (id == EggEdit) {
			if (d && ed.owners.at(obj.get()) != ed.stack.active) {
				draft.error = "Select layer " + ed.stack.layers[ed.owners.at(obj.get())].name + " to edit this egg";
			}
			return;
		}
	}
	auto& draft = *ed.egg_draft;
	auto& v     = draft.spec;
	draft.focus = -1;
	draft.digits.clear();
	draft.error.clear();
	if (id == EggMute) {
		v.muted = !v.muted;
	}
	if (id == EggApply || id == EggRemove || (id == EggMute && direct)) {
		try {
			apply_egg(id == EggRemove);
		} catch (const std::exception& e) {
			draft.error = e.what();
		}
		return;
	}
	if (id == EggNight) {
		v.flags ^= 1 << 7;
	}
	if (id == EggOnce) {
		v.flags ^= 1 << 8;
	}
	if (id == EggReset) {
		v.flags ^= 1 << 15;
	}
	if (id == EggHatched) {
		v.flags ^= 1 << 9;
	}
	if (id > EggType && id <= EggType + 11 && v.type() != id - EggType) {
		v.flags = (v.flags & ~15) | (id - EggType);
		v.a = v.b = v.c = 0;
		v.function.clear();
		v.profile.reset();
		switch (v.type()) {
		case Egg_object::monster:
			v.a = (Schedule::loiter << 8) | 4;
			v.c = 971;
			break;
		case Egg_object::missile:
			v.a = 604;
			v.b = 8 | (10 << 8);
			break;
		case Egg_object::weather:
			v.a = 3 | (10 << 8);
			break;
		case Egg_object::button:
			v.a = 5;
			break;
		case Egg_object::teleport:
		case Egg_object::intermap:
			v.a = v.type() == Egg_object::teleport ? 255 : 0;
			egg_destination(v, (draft.tile.tx + 8) % c_num_tiles, draft.tile.ty);
			break;
		default:
			break;
		}
	}
	if (id == EggBrowse || (id > EggType && id <= EggType + 11)) {
		egg_open_picker();
		return;
	}
	if (id >= EggField && id < EggItems) {
		auto fields = egg_controls(draft);
		int  index = (id - EggField) / 3, dir = (id - EggField) % 3 - 1;
		if (index >= int(fields.size())) {
			return;
		}
		auto& f     = fields[index];
		draft.focus = index;
		if (dir) {
			f.set(std::clamp(f.value + dir * (SDL_GetModState() & SDL_KMOD_SHIFT ? 10 : 1), 0, f.maximum));
		}
	}
}

void egg_key(SDL_Keycode code) {
	auto& d = *ed.egg_draft;
	if (d.destination) {
		if (code == SDLK_ESCAPE) {
			egg_map_action(EggBack);
		} else if (code == SDLK_Z || code == SDLK_SPACE) {
			egg_map_action(EggZoom);
		}
		return;
	}
	if (d.library) {
		if (code == SDLK_ESCAPE) {
			egg_pick_asset(EggBack);
		} else if (code == SDLK_RETURN || code == SDLK_KP_ENTER) {
			egg_pick_asset(EggChoiceFirst);
		} else if (code == SDLK_BACKSPACE && !d.library->query.empty()) {
			d.library->query.pop_back();
			egg_filter();
		} else if (code == SDLK_PAGEUP || code == SDLK_PAGEDOWN) {
			egg_pick_asset(code == SDLK_PAGEUP ? EggPagePrev : EggPageNext);
		}
		return;
	}
	if (code == SDLK_ESCAPE) {
		return egg_action(EggCancel);
	}
	if (code == SDLK_RETURN || code == SDLK_KP_ENTER) {
		return egg_action(EggApply);
	}
	auto fields = egg_controls(d);
	if (code == SDLK_TAB) {
		return egg_action(EggField + 3 * ((d.focus + 1) % int(fields.size())) + 1);
	}
	if (d.focus < 0 || d.focus >= int(fields.size())) {
		return;
	}
	if (code == SDLK_LEFT || code == SDLK_RIGHT) {
		return egg_action(EggField + 3 * d.focus + (code == SDLK_RIGHT ? 2 : 0));
	}
	auto& f = fields[d.focus];
	if (code == SDLK_BACKSPACE) {
		if (!d.digits.empty()) {
			d.digits.pop_back();
		}
	} else if (code >= SDLK_0 && code <= SDLK_9) {
		if (d.digits.size() >= 5) {
			return;
		}
		d.digits += char('0' + code - SDLK_0);
	} else {
		return;
	}
	int n = d.digits.empty() ? 0 : std::stoi(d.digits);
	if (n > f.maximum) {
		d.digits.pop_back();
		d.error = "Maximum for " + f.name + " is " + to_string(f.maximum);
		return;
	}
	d.error.clear();
	f.set(n);
}

void egg_form(Canvas& c) {
	auto& draft = *ed.egg_draft;
	if (draft.library) {
		return egg_library(c, draft);
	}
	if (draft.destination) {
		travel_panel(c, *draft.destination);
		const auto& f = ed.panels.frames[TravelPane];
		int         w = f.w, y = f.y + f.h + 6;
		if (y + 34 <= ed.height) {
			box(c, f.x, y, w, 32, ink, border);
			text(c, f.x + 12, y + 7,
				 draft.destination->local ? "Click a tile to set X and Y. Scroll down for the world."
										  : "Scroll up over a location for precise placement.",
				 14, ivory);
			text(c, f.x + w - 103, y + 7, "Lift " + to_string(draft.spec.c & 255), 14, teal);
		}
		return;
	}
	auto&     v     = draft.spec;
	const int w = 748, h = 532;
	auto [x, y] = pane_position(EggPane, (ed.width - w) / 2, (ed.height - h) / 2, w, h);
	box(c, x, y, w, h, 0xff142323, border);
	pane_header(c, EggPane, 54);
	text(c, x + 42, y + 13, ed.inspecting.empty() ? "New trigger egg" : "Edit trigger egg", 23, gold, Hd_text::title);
	text(c, x + 290, y + 18, Hd_text::fit(ed.stack.layers[ed.stack.active].name, 15, 285), 15, muted);
	button_box(c, x + w - 139, y + 12, 119, 30, EggMute, v.muted ? "Muted" : "Enabled", !v.muted);
	for (int i = 1; i <= 11; i++) {
		int a = x + 20 + (i - 1) % 6 * 119, b = y + 56 + (i - 1) / 6 * 36;
		button_box(c, a, b, 114, 31, EggType + i, egg_classes[i].name, v.type() == i);
	}
	int l = x + 21, r = x + 384;
	text(c, l, y + 142, "Activation and position", 16, teal, Hd_text::bold);
	text(c, r, y + 142, egg_classes[v.type()].name, 16, egg_classes[v.type()].color, Hd_text::bold);
	const bool spawn = v.type() == Egg_object::monster, missile = v.type() == Egg_object::missile;
	const bool travel = v.type() == Egg_object::teleport || v.type() == Egg_object::intermap;
	if (spawn || missile || travel) {
		button_box(
				c, r + 169, y + 132, 172, 31, EggBrowse,
				spawn     ? "Choose spawn..."
				: missile ? "Choose weapon..."
						  : "Pick on map...");
	}
	if (v.profile) {
		profile_card(c, r, y + 177, 342, *v.profile);
	}
	auto fields = egg_controls(draft);
	for (int i = 0; i < int(fields.size()); i++) {
		const auto& f = fields[i];
		int         a = i < 6 ? l : r, b = y + 170 + i % 6 * 38, id = EggField + i * 3;
		text(c, a, b + 7, f.name, 14, muted);
		button_box(c, a + 99, b, 30, 31, id, "-");
		string value = to_string(f.value);
		if (!f.display.empty()) {
			value += "  " + f.display;
		}
		button_box(c, a + 133, b, 174, 31, id + 1, Hd_text::fit(value, 14, 163, Hd_text::bold), draft.focus == i);
		button_box(c, a + 311, b, 30, 31, id + 2, "+");
	}
	string tip;
	switch (v.type()) {
	case Egg_object::path:
		tip = "Destination only. Match the teleport’s path ID.";
		break;
	case Egg_object::teleport:
		tip = (v.a & 255) == 255 ? "Uses coordinates. Pick on map to change." : "Linked path. Map selection replaces the link.";
		break;
	case Egg_object::usecode:
		tip = "Enter the decimal ID of an existing function.";
		break;
	case Egg_object::weather:
		tip = "Zero minutes keeps the weather active.";
		break;
	case Egg_object::button:
		tip = "Activates external triggers in range.";
		break;
	case Egg_object::missile:
	case Egg_object::monster:
		if (v.profile) {
			text(c, r, y + 315, "Spawns one copy with dialogue and routine.", 14, teal);
			tip = "The source NPC stays in place.";
		} else {
			auto item = missile ? Item{v.a, 0} : v.spawn_item();
			if (item.shape < art().get_num_shapes() && item.frame < 64 && item.sprite()) {
				if (!missile && item.info().is_npc()) {
					stamp(c, item, r, y + 362, 45, 38);
					text(c, r + 54, y + 372, "Creature   /   Uses count and schedule", 14, muted);
				} else {
					int top = y + (missile ? 285 : 252), h = missile ? 101 : 130;
					box(c, r, top, 105, h, ink, border);
					stamp(c, item, r + 4, top + 4, 97, h - 8, false, nullptr, 4.0);
					text(c, r + 119, top + 18, Hd_text::fit(label(item.shape), 16, 220, Hd_text::bold), 16, ivory, Hd_text::bold);
					text(c, r + 119, top + 48, missile ? "Missile weapon" : "Item   /   One per activation", 14, teal);
				}
			} else {
				tip = "Choose a valid shape and frame.";
			}
		}
		break;
	}
	text(c, r, y + 367, tip, 14, muted);
	auto toggle = [&](int i, int id, int mask, string name) {
		bool on = (v.flags & mask) != 0;
		button_box(c, l + 179 * i, y + 407, 169, 32, id, name + (on ? "  On" : "  Off"), on);
	};
	toggle(0, EggNight, 128, "Night only");
	toggle(1, EggOnce, 256, "One-shot");
	toggle(2, EggReset, 32768, "Auto-reset");
	toggle(3, EggHatched, 512, "Hatched");
	c.rect(l, y + 454, w - 42, 1, border);
	string hint = "Click a value to type. Shift changes by 10.";
	if (v.muted) {
		hint = "Muted. Click Muted above to enable this egg.";
	} else if (spawn && pad_trigger((v.flags >> 4) & 7)) {
		hint = "Step on the pad at its exact lift. For a radius, use Avatar near.";
	} else if (spawn && ((v.flags >> 4) & 7) == Egg_object::avatar_near) {
		hint = "Walk into range from outside. Already inside? Leave and return.";
	}
	text(c, l, y + 482, Hd_text::fit(draft.error.empty() ? hint : draft.error, 14, 465), 14, draft.error.empty() ? muted : red);
	button_box(c, x + w - 245, y + 473, 103, 37, EggCancel, "Cancel");
	button_box(c, x + w - 133, y + 473, 112, 37, EggApply, ed.inspecting.empty() ? "Add egg" : "Apply", true);
}

// Use the egg's own spawn record. A nearby wolf from another egg does not count.
string spawn_status(const Egg_object& egg, const Delta* record, Tile_coord t) {
	if (record && record->edit.egg->muted) {
		return "Muted";
	}
	if (!egg.get_probability()) {
		return "Chance is zero";
	}
	if (record && record->edit.egg->profile) {
		if (auto pos = static_cast<const PersonEgg&>(egg).location()) {
			return "Alive at " + coordinates(*pos);
		}
	} else {
		const int shape = egg.get_monster_shape();
		if (shape < 0 || shape >= art().get_num_shapes() || !ShapeID::get_info(shape).is_npc()) {
			return {};
		}
		if (!egg.get_monster_count()) {
			return "Max count is zero";
		}
		const Respawn::Key key{ed.map, t.tx, t.ty, t.tz, shape};
		if (const auto* batch = egg.is_once() ? nullptr : Respawn::find(key); batch && batch->spawned) {
			Tile_coord first;
			if (int count = Respawn::present(key, &first)) {
				return to_string(count) + " alive    /    " + (count > 1 ? "First at " : "At ") + coordinates(first) + "    Lift "
					   + to_string(first.tz);
			}
			if (batch->killed >= batch->spawned && Respawn::enabled()) {
				return Respawn::describe(key);
			}
		}
	}
	if (egg.is_hatched() && !egg.is_auto_reset()) {
		return "Already hatched. Auto-reset is off.";
	}
	int hour = game()->get_clock()->get_hour();
	if (egg.is_nocturnal() && hour > 4 && hour < 21) {
		return "Waiting for night";
	}
	return egg.is_hatched() ? "No live spawn tracked" : "Waiting for trigger";
}

void egg_panel(Canvas& c) {
	if (ed.egg_draft) {
		egg_form(c);
		return;
	}
	auto object = ed.inspecting[ed.egg_index].lock();
	const auto* record   = authored_egg(object);
	bool        disabled = record && record->edit.egg->muted;
	if (!object || (!disabled && (!object->get_chunk() || object->get_map() != game()->get_map()))) {
		ed.inspecting.clear();
		notice("Egg is no longer loaded");
		return;
	}
	const auto& egg      = *object->as_egg();
	const auto& style    = egg_classes[egg.get_type()];
	const auto  t        = egg_tile(object);
	const auto  area     = egg.get_area();
	const auto [a, b, d] = egg.get_egg_data();
	const bool spawn     = egg.get_type() == Egg_object::monster;
	int        gx, gy;
	game()->get_shape_location(t, gx, gy);
	const int mx = screen(gx - c_tilesize / 2, gy - c_tilesize / 2).first;
	const int w = 478, h = spawn ? 518 : 410;
	auto [x, y] = pane_position(EggPane, mx < ed.width / 2 ? ed.width - w - 16 : 16, (ed.height - h) / 2, w, h);
	if (!disabled) {
		trigger_area(c, egg);
	}
	// Lift the selected marker clear of its own tile, even for one-tile pads.
	auto [left, top]     = screen(gx + 1 - c_tilesize, gy + 1 - c_tilesize);
	auto [right, bottom] = screen(gx + 1, gy + 1);
	line_box(c, left, top, right - left, bottom - top, ivory, 2);
	draw_shell(c, mx, top - 4, style.color, true);
	decorate_shell(c, mx, top - 4, record);
	box(c, x, y, w, h, 0xff142323, border);
	pane_header(c, EggPane, 70);
	draw_shell(c, x + 54, y + 59, style.color, false);
	decorate_shell(c, x + 54, y + 59, record);
	text(c, x + 77, y + 12, string(style.name) + " egg", 24, style.color, Hd_text::title);
	text(c, x + 77, y + 43,
		 "Map " + to_string(ed.map) + "    X " + to_string(t.tx) + "    Y " + to_string(t.ty) + "    Lift " + to_string(t.tz), 14,
		 muted);
	button_box(c, x + w - 124, y + 19, 58, 32, OnlineHelp, "Help");
	button_box(c, x + w - 58, y + 19, 38, 32, EggClose, "X");
	c.rect(x + 20, y + 74, w - 40, 1, border);
	auto row = [&](int offset, const string& name, const string& value, uint32 color = ivory) {
		text(c, x + 21, y + offset, name, 14, muted);
		text(c, x + 138, y + offset, Hd_text::fit(value, 14, w - 157, Hd_text::bold), 14, color, Hd_text::bold);
	};
	if (spawn) {
		if (record && record->edit.egg->profile) {
			profile_card(c, x + 21, y + 88, w - 42, *record->edit.egg->profile);
		} else {
			spawn_card(c, x + 21, y + 88, w - 42, egg);
		}
		c.rect(x + 20, y + 226, w - 40, 1, border);
	} else {
		row(90, "Effect", egg_effect(egg));
	}
	int start = spawn ? 240 : 132;
	row(start, "Trigger", egg_method(egg), teal);
	string size = disabled ? "Muted" : "None";
	if (area.w && area.h) {
		size = to_string(area.w) + " × " + to_string(area.h) + " tiles";
		if (area.w > 2 && area.h > 2) {
			size += egg.is_solid_area() ? "    /    Full area" : "    /    Perimeter";
		}
	}
	row(start + 26, "Trigger area", size, style.color);
	row(start + 52, "Distance", to_string(egg.get_distance()) + "    /    Chance " + to_string(egg.get_probability()) + "%");
	row(start + 78, "Timing", egg.is_nocturnal() ? "Night only    /    21:00 to 05:00" : "Any time");
	row(start + 104, "Flags",
		string(egg.is_once() ? "One-shot on" : "One-shot off")
				+ (egg.is_auto_reset() ? "    /    Auto-reset on" : "    /    Auto-reset off"));
	row(start + 130, "State",
		string(disabled           ? "Muted"
			   : egg.is_hatched() ? "Hatched"
								  : "Unhatched")
				+ "    /    "
				+ (!record                       ? "Original"
				   : record->edit.before.present ? "Edited original"
												 : "Custom egg"),
		disabled ? red : ivory);
	c.rect(x + 20, y + start + 160, w - 40, 1, border);
	const string status = spawn ? spawn_status(egg, record, t) : "";
	if (!status.empty()) {
		row(start + 172, "Spawn status", status, gold);
	} else {
		row(start + 172, "Egg",
			"Class " + to_string(egg.get_type()) + "    /    Shape " + to_string(egg.get_shapenum()) + "    /    Frame "
					+ to_string(egg.get_framenum()));
	}
	if (!(base_id() && record && !disabled && spawn_pad(egg) && ed.inspecting.size() > 1)) {
		row(start + 198, "Data 1 / 2 / 3", to_string(a) + "    /    " + to_string(b) + "    /    " + to_string(d));
	}
	if (base_id()) {
		button_box(c, x + 21, y + h - 45, 68, 31, EggEdit, "Edit", true);
		button_box(c, x + 95, y + h - 45, 80, 31, EggMute, disabled ? "Enable" : "Mute");
		if (record) {
			button_box(c, x + 181, y + h - 45, 92, 31, EggRemove, record->edit.before.present ? "Restore" : "Remove");
		}
	} else {
		text(c, x + 21, y + h - 38, "Read only    /    Esc to close", 14, muted);
	}
	if (base_id() && record && !disabled && spawn_pad(egg)) {
		const bool stack = ed.inspecting.size() > 1;
		button_box(
				c, x + (stack ? 315 : 294), y + h - (stack ? 82 : 45), 142, 31, EggWalk,
				ed.paused ? "Resume + walk" : "Walk onto pad", true);
	}
	if (ed.inspecting.size() > 1) {
		button_box(c, x + w - 195, y + h - 45, 38, 31, EggPrev, "<");
		text(c, x + w - 141, y + h - 38, to_string(ed.egg_index + 1) + " of " + to_string(ed.inspecting.size()), 14, gold);
		button_box(c, x + w - 58, y + h - 45, 38, 31, EggNext, ">");
	}
}
