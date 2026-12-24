// World Builder persistence, included in World_editor's private namespace.
// Keep the full applied edits independent of the bounded undo stack. Fold them
// by object identity and tile, so each file stands on the specified base alone.
void require_layer(bool ok, const string& reason = "Invalid world file") {
	if (!ok) {
		throw std::runtime_error(reason);
	}
}

fs::path layer_dir() {
	return fs::path(project()) / "worlds";
}

fs::path layer_pointer() {
	return fs::path(project()) / (string("CURRENT-") + base_id());
}

string token(int shape) {
	return string(Assets::foreign(shape) ? "si:" : "base:") + to_string(Assets::id(shape));
}

int shape_token(const string& value) {
	size_t sep = value.find(':');
	require_layer(sep != string::npos && sep + 1 < value.size() && value.size() <= 12);
	int id = 0;
	for (char c : value.substr(sep + 1)) {
		require_layer(c >= '0' && c <= '9' && id < 10000);
		id = id * 10 + c - '0';
	}
	if (value.substr(0, sep) == "si") {
		throw std::runtime_error("This file requires Serpent Isle art. Only campaign artwork is enabled.");
	}
	require_layer(value.substr(0, sep) == "base" && id < art().get_num_shapes() && !Assets::foreign(id), "Unknown campaign shape");
	return id;
}

// Explicit launch choices apply only until the player selects a version.
string session_world;

void remember_path(const fs::path& path) {
	session_world = path.empty() ? "-" : path.string();
	auto current = layer_pointer(), tmp = current;
	tmp += ed.active ? ".edit.tmp" : ".play.tmp";
	std::ofstream out(tmp);
	out << (path.empty() ? "-" : path.filename().string()) << '\n';
	out.close();
	if (out) {
		fs::rename(tmp, current);
	}
}

void write_point(std::ostream& out, const Pos& p) {
	out << ' ' << p.present;
	if (p.present) {
		out << ' ' << p.tile.tx << ' ' << p.tile.ty << ' ' << p.tile.tz << ' ' << p.frame;
	}
}

struct EggClass {
	const char* name;
	uint32      color;
};

// Indexed by Egg_object::Egg_types. Fields and mirrors have their own visible artwork.
constexpr EggClass egg_classes[] = {
		{     "Unknown", 0xffc7c7c7},
        {       "Spawn", 0xffef5348},
        {       "Music", 0xff5d96ff},
        {"Sound effect", 0xff34e1ed},
		{      "Speech", 0xffff86be},
        {     "Usecode", 0xffb788ff},
        {     "Missile", 0xffff9034},
        {    "Teleport", 0xff45e2a1},
		{     "Weather", 0xffd0e8ff},
        {        "Path", 0xffffda54},
        {      "Button", 0xffa4de42},
        {  "Change map", 0xffed51da}
};

EggSpec egg_spec(const Egg_object& egg) {
	auto [a, b, c]  = egg.get_egg_data();
	const int flags = egg.get_type() | (egg.get_criteria() << 4) | (egg.is_nocturnal() << 7) | (egg.is_once() << 8)
					  | (egg.is_hatched() << 9) | (egg.get_distance() << 10) | (egg.is_auto_reset() << 15);
	return {flags, egg.get_probability(), a, b, c, false, egg.get_str1()};
}

// Distinguish overlapping originals even when they share the same shell.
// Hatching during play must not change the identity of a trigger.
int egg_identity(const Egg_object& egg) {
	const auto v   = egg_spec(egg);
	uint32     key = v.flags & ~(1 << 9);
	for (int n : {v.chance, v.a, v.b, v.c}) {
		key = key * 65599u + n;
	}
	for (unsigned char ch : v.function) {
		key = key * 257u + ch;
	}
	return key & 0x7fffffff;
}

void validate_egg(const EggSpec& v) {
	require_layer(
			v.flags >= 0 && v.flags <= 65535 && v.type() >= 1 && v.type() <= Egg_object::intermap && v.chance >= 0
					&& v.chance <= 100,
			"Invalid trigger or chance");
	for (int n : {v.a, v.b, v.c}) {
		require_layer(n >= 0 && n <= 65535, "Invalid egg parameters");
	}
	require_layer(v.function.size() <= 255 && v.function.find_first_of("\r\n") == string::npos, "Invalid function name");
	if (v.profile) {
		require_layer(
				v.type() == Egg_object::monster && v.c == v.profile->body && v.b == 0 && People::validate(*v.profile).empty()
						&& v.profile->face < Shape_manager::get_instance()->get_file(SF_FACES_VGA).get_num_shapes(),
				"Invalid custom NPC spawn");
	}
	if (v.type() == Egg_object::monster) {
		auto [shape, frame] = v.spawn_item();
		require_layer(
				shape > 0 && shape < art().get_num_shapes() && frame < 64 && art().get_shape(shape, frame)
						&& ShapeID::get_info(shape).get_shape_class() != Shape_info::hatchable,
				"Choose a valid spawn shape and frame");
	} else if (v.type() == Egg_object::missile) {
		require_layer(
				v.a < art().get_num_shapes() && (v.b & 255) <= 8 && (v.b >> 8) > 0, "Choose a weapon, direction and nonzero delay");
	} else if (v.type() == Egg_object::intermap || (v.type() == Egg_object::teleport && (v.a & 255) == 255)) {
		require_layer(
				(v.a >> 8) < 144 && (v.type() != Egg_object::intermap || (v.a & 255) <= (host() == "Black Gate" ? 0 : 3)),
				"Destination outside this campaign");
	}
}

void write_delta(std::ostream& out, const Delta& d) {
	auto& e = d.edit;
	if (!e.tiles.empty()) {
		for (auto& t : e.tiles) {
			out << "floor " << e.map << ' ' << t.x << ' ' << t.y << ' ' << token(t.before.shape) << ' ' << t.before.frame << ' '
				<< token(t.after.shape) << ' ' << t.after.frame << '\n';
		}
		return;
	}
	out << (e.egg && e.egg->profile        ? "egg-npc"
			: e.egg                        ? "egg"
			: e.new_person || e.old_person ? "npc"
			: d.behaviour                  ? (enemy(d.shape) ? "enemy" : "animal")
										   : "prop")
		<< ' ' << e.map << ' ' << token(d.shape) << ' ' << d.quality;
	write_point(out, e.before);
	write_point(out, e.after);
	if (e.egg) {
		const auto& v = *e.egg;
		out << ' ' << v.flags << ' ' << v.chance << ' ' << v.a << ' ' << v.b << ' ' << v.c << ' ' << v.muted << ' '
			<< std::quoted(v.function);
		if (v.profile) {
			out << ' ';
			People::write_person(out, *v.profile);
		}
	}
	if (d.behaviour) {
		out << ' ' << d.behaviour;
	}
	if (e.new_person) {
		const auto& p = *e.new_person;
		out << ' ';
		People::write_person(out, p);
	}
	out << '\n';
}

string header(int version = 2) {
	return "RELIT-WORLD " + to_string(version) + " " + base_id();
}

bool compatible(const string& id) {
	return id == header() || id == header(1) || id == header(3) || id == header(4) || id == header(5) || id == header(6)
		   || id == header(7) || id == header(8);
}

constexpr int max_layers = 128;

bool valid_layer_name(const string& name) {
	return !name.empty() && name.size() <= 64 && name.find_first_not_of(' ') != string::npos
		   && std::all_of(name.begin(), name.end(), [](unsigned char c) {
				  return c >= 32 && c < 127;
			  });
}

#include "worldsettings.inc"

void encode_stack(std::ostream& out, const LayerStack& stack) {
	const bool relief  = std::any_of(stack.layers.begin(), stack.layers.end(), [](const WorldLayer& layer) {
		return !layer.heights.empty();
	});
	const bool painted = std::any_of(stack.layers.begin(), stack.layers.end(), [](const WorldLayer& layer) {
		return !layer.textures.empty();
	});
	const bool eggs    = ((stack.hidden | stack.locked) & bit(EggsPart))
						 || std::any_of(stack.layers.begin(), stack.layers.end(), [](const WorldLayer& layer) {
							 return std::any_of(layer.data.begin(), layer.data.end(), [](const Delta& d) {
								 return bool(d.edit.egg);
							 });
							});
	const bool profiles = eggs && std::any_of(stack.layers.begin(), stack.layers.end(), [](const WorldLayer& layer) {
							  return std::any_of(layer.data.begin(), layer.data.end(), [](const Delta& d) {
								  return d.edit.egg && d.edit.egg->profile;
							  });
						  });
	out << header(
			stack.info.present()                                        ? 8
			: profiles                                                  ? 7
			: eggs                                                      ? 6
			: (!stack.settings.empty() || stack.hidden || stack.locked) ? 5
			: painted                                                   ? 4
			: relief                                                    ? 3
																		: 2)
		<< '\n';
	if (stack.info.present()) {
		auto& info = stack.info;
		out << "info";
		for (const auto& field : info.text) {
			out << ' ' << std::quoted(field);
		}
		out << ' ' << bool(info.start);
		if (info.start) {
			out << ' ' << info.start->tx << ' ' << info.start->ty << ' ' << info.hour << ' ' << info.minute << ' ' << info.weather;
		}
		out << '\n';
		for (size_t i = 0; i < info.image.size(); i += 192) {
			out << "picture " << info.image.substr(i, 192) << '\n';
		}
	}
	if (stack.hidden || stack.locked) {
		out << "groups " << stack.hidden << ' ' << stack.locked << '\n';
	}
	for (const auto& [key, value] : stack.settings) {
		setting_row(key, value, false);
		out << "setting " << key << ' ' << value << '\n';
	}
	size_t count = 0, tiles = 0;
	for (int i = 0; i < int(stack.layers.size()); ++i) {
		const auto& layer = stack.layers[i];
		require_layer(valid_layer_name(layer.name), "Invalid layer name");
		out << "layer " << layer.visible << ' ' << layer.locked << ' ' << (i == stack.active) << ' ' << std::quoted(layer.name)
			<< '\n';
		write_heights(out, layer.heights);
		write_textures(out, layer.textures);
		tiles += layer.heights.size() + layer.textures.size();
		for (const auto& d : layer.data) {
			++count;
			tiles += d.edit.tiles.size();
			write_delta(out, d);
		}
	}
	out << "end\n";
	require_layer(
			count <= 100000 && tiles <= 1000000 && out.tellp() < 64 * 1024 * 1024, "World too large. Export individual layers");
}

fs::path write_stack(const LayerStack& stack, string name, const string& ext = ".world") {
	if (name.empty()) {
		auto now = std::time(nullptr);
		char stamp[48];
		std::strftime(stamp, sizeof stamp, "%Y-%m-%d_%H-%M-%S", std::localtime(&now));
		name = stamp;
	}
	for (char& c : name) {
		if (!std::isalnum(static_cast<unsigned char>(c)) && c != ' ' && c != '-' && c != '_') {
			c = '_';
		}
	}
	auto path = layer_dir() / (name + ext);
	for (int n = 2; fs::exists(path); ++n) {
		path = layer_dir() / (name + "-" + to_string(n) + ext);
	}
	auto tmp = path;
	tmp += ".tmp";
	try {
		std::ofstream out;
		out.exceptions(std::ios::failbit | std::ios::badbit);
		out.open(tmp);
		encode_stack(out, stack);
		out.close();
		fs::rename(tmp, path);
	} catch (...) {
		std::error_code ec;
		fs::remove(tmp, ec);
		throw;
	}
	return path;
}

Tile_coord read_tile(std::istream& in, bool flat = false) {
	int x = 0, y = 0, z = 0;
	in >> x >> y;
	if (!flat) {
		in >> z;
	}
	require_layer(in && x >= 0 && x < c_num_tiles && y >= 0 && y < c_num_tiles && z >= 0 && z <= 255);
	return Tile_coord(x, y, z);
}

Pos read_point(std::istream& in) {
	Pos p{};
	in >> p.present;
	if (p.present) {
		p.tile = read_tile(in);
		in >> p.frame;
		require_layer(in && p.frame >= 0 && p.frame < 64);
	}
	return p;
}

Item read_surface(std::istream& in, bool original = false) {
	string key;
	int    f = -1;
	in >> key >> f;
	Item tile{shape_token(key), f};
	require_layer(
			!(tile.shape >= 52 && tile.shape <= 63 && f >= 16 && f <= 24 && !SDL_getenv("RELIT_RUG_DYES")),
			"This world requires the dyed carpet tiles");
	require_layer(
			in && f >= 0 && ((f < 32 && safe_floor(tile)) || (original && f < 64 && baked_piece(tile))),
			"Invalid floor or missing source");
	return tile;
}

LayerStack parse_stack(std::istream& in) {
	LayerStack stack;
	string        line;
	require_layer(bool(std::getline(in, line)), "Empty world file");
	if (!compatible(line)) {
		std::istringstream check(line);
		string             kind, campaign;
		int                version = 0;
		check >> kind >> version >> campaign;
		require_layer(kind == "RELIT-WORLD" && version > 0, "Not a Relit world file");
		require_layer(version <= 8, "This world requires a newer version of Britannia Relit");
		throw std::runtime_error("This file uses a different base world");
	}
	const bool metadata  = line == header(8);
	bool       have_info = false;
	const bool profiles  = metadata || line == header(7);
	const bool eggs     = profiles || line == header(6);
	const bool settings = eggs || line == header(5);
	const bool painted  = settings || line == header(4);
	const bool relief = painted || line == header(3);
	const bool legacy = line == header(1);
	if (!legacy) {
		stack.layers.clear();
		stack.active = -1;
	}
	size_t                              count = 0, tiles = 0;
	std::map<int, size_t>               floors;
	std::set<std::tuple<int, int, int>> seen;
	bool                                ended = false;
	while (std::getline(in, line)) {
		require_layer(!ended && line.size() <= 4096 && count <= 100000 && tiles <= 1000000);
		if (line == "end") {
			ended = true;
			continue;
		}
		std::istringstream row(line);
		string             kind, shape;
		int                m = -1;
		row >> kind;
		if (kind == "info") {
			require_layer(metadata && !have_info && stack.layers.empty());
			have_info  = true;
			auto& info = stack.info;
			for (auto& field : info.text) {
				row >> std::quoted(field);
				require_layer(
						row && field.size() <= 128 && field.find_first_of("\r\n") == string::npos, "Invalid world properties");
			}
			bool start = false;
			row >> start;
			if (start) {
				info.start = read_tile(row, true);
				row >> info.hour >> info.minute >> info.weather;
				require_layer(
						info.hour >= 0 && info.hour < 24 && info.minute >= 0 && info.minute < 60 && info.weather >= -1
								&& info.weather <= 6,
						"Invalid starting time or weather");
			}
			require_layer(bool(row));
			row >> std::ws;
			require_layer(row.eof());
			continue;
		}
		if (kind == "picture") {
			string pixels;
			row >> pixels;
			require_layer(
					have_info && stack.layers.empty() && stack.info.image.size() < 11520 && pixels.size() == 192
							&& pixels.find_first_not_of("0123456789abcdef") == string::npos,
					"Invalid world preview");
			stack.info.image += pixels;
			continue;
		}
		if (kind == "groups") {
			require_layer(settings && stack.layers.empty() && !stack.hidden && !stack.locked);
			row >> stack.hidden >> stack.locked;
			require_layer(row && !((stack.hidden | stack.locked) & ~all_parts));
			row >> std::ws;
			require_layer(row.eof());
			continue;
		}
		if (kind == "setting") {
			string key, value;
			row >> key >> std::ws;
			std::getline(row, value);
			require_layer(settings && stack.layers.empty() && stack.settings.emplace(key, value).second);
			setting_row(key, value, false);
			continue;
		}
		if (kind == "layer") {
			bool       selected = false;
			WorldLayer layer;
			row >> layer.visible >> layer.locked >> selected >> std::quoted(layer.name);
			require_layer(
					!legacy && row && valid_layer_name(layer.name) && stack.layers.size() < max_layers, "Invalid layer header");
			row >> std::ws;
			require_layer(row.eof());
			if (selected) {
				require_layer(stack.active < 0);
				stack.active = int(stack.layers.size());
			}
			stack.layers.push_back(std::move(layer));
			floors.clear();
			seen.clear();
			continue;
		}
		require_layer(!stack.layers.empty(), "Missing layer header");
		auto& net = stack.layers.back().data;
		row >> m;
		require_layer(row && m >= 0 && m <= (host() == "Black Gate" ? 0 : 3), "Unknown map");
		if (kind == "texture") {
			++tiles;
			require_layer(painted && read_texture(row, m, stack.layers.back().textures), "Invalid terrain texture or missing artwork");
		} else if (kind == "height") {
			++tiles;
			require_layer(relief && read_height(row, m, stack.layers.back().heights), "Invalid terrain delta");
		} else if (kind == "floor") {
			++tiles;
			auto t = read_tile(row, true);
			require_layer(seen.emplace(m, t.tx, t.ty).second);
			auto old = read_surface(row, true), tile = read_surface(row);
			auto [it, first] = floors.emplace(m, net.size());
			if (first) {
				++count;
				net.emplace_back();
				net.back().edit.map = m;
			}
			net[it->second].edit.tiles.push_back({t.tx, t.ty, old, tile});
		} else {
			++count;
			net.emplace_back();
			auto& d = net.back();
			auto& e = d.edit;
			e.map   = m;
			row >> shape >> d.quality;
			d.shape            = shape_token(shape);
			e.original_quality = d.quality;
			e.before           = read_point(row);
			e.after            = read_point(row);
			require_layer(e.before.present || e.after.present);
			if (kind == "egg" || (profiles && kind == "egg-npc")) {
				EggSpec v;
				row >> v.flags >> v.chance >> v.a >> v.b >> v.c >> v.muted >> std::quoted(v.function);
				require_layer(eggs && row && e.after.present && (e.before.present || d.shape == 275));
				if (kind == "egg-npc") {
					auto profile = std::make_shared<Person>();
					People::read_person(row, *profile);
					require_layer(bool(row), "Invalid NPC spawn");
					v.profile = profile;
				}
				validate_egg(v);
				require_layer(v.type() != Egg_object::teleport || e.after.frame != 6, "Frame 6 is reserved for destinations");
				e.egg = std::make_shared<EggSpec>(v);
			} else if (kind == "npc") {
				require_layer(
						!Assets::foreign(d.shape) && std::any_of(std::begin(People::parts), std::end(People::parts), [&](auto v) {
							return v.shape == d.shape;
						}));
				if (e.after.present) {
					e.new_person = std::make_shared<Person>();
					auto& p      = *e.new_person;
					People::read_person(row, p);
					require_layer(
							row && People::validate(p).empty()
									&& p.face < Shape_manager::get_instance()->get_file(SF_FACES_VGA).get_num_shapes()
									&& e.after.tile.tz == 0 && art().get_shape(p.body, e.after.frame),
							"Invalid NPC");
				}
			} else if (kind == "animal" || kind == "enemy") {
				row >> d.behaviour;
				require_layer(
						row
						&& (kind == "enemy" ? enemy(d.shape) && buildable({d.shape, 0}) && d.behaviour == 3
											: animal(d.shape) && (d.behaviour == 1 || d.behaviour == 2))
						&& (!e.after.present || (e.after.tile.tz == 0 && art().get_shape(d.shape, e.after.frame))));
			} else {
				require_layer(kind == "prop" && !beast(d.shape));
				for (auto p : {e.before, e.after}) {
					if (p.present) {
						Item i{d.shape, p.frame};
						require_layer(usable(i) || buildable(i), "Protected shape or invalid frame");
					}
				}
			}
		}
		require_layer(bool(row));
		row >> std::ws;
		require_layer(row.eof());
	}
	require_layer(stack.info.image.empty() || stack.info.image.size() == 11520, "Incomplete world preview");
	require_layer(ended && !in.bad() && stack.active >= 0, "Incomplete world file");
	return stack;
}

LayerStack read_stack(const fs::path& path) {
	LayerStack stack;
	if (path.empty()) {
		return stack;
	}
	require_layer(fs::is_regular_file(path) && fs::file_size(path) < 64 * 1024 * 1024, "Missing or oversized world file");
	std::ifstream in(path);
	return parse_stack(in);
}

void ensure(Game_map* map, const Tile_coord& t) {
	map->ensure_chunk_read(t.tx / 16, t.ty / 16);
}

bool empty_container(Game_object* o) {
	return !o->as_container() || o->as_container()->get_objects().is_empty();
}

// A named spawn uses a private copy of a World Builder profile. Never
// recruit, move or change the source NPC, even if its layer is removed.
class PersonEgg final : public Egg_object {
	Person                 person;
	std::shared_ptr<Actor> actor;
	int                    map;

public:
	PersonEgg(const Edit& edit, int flags)
			: Egg_object(275, edit.after.frame, 0, 0, edit.after.tile.tz, flags, edit.egg->chance, edit.egg->a, 0, edit.egg->c),
			  person(*edit.egg->profile), map(edit.map) {
		auto& r = person.routine;
		auto  t = edit.after.tile;
		if (r.home.tx >= 0 && r.home.ty >= 0) {
			for (auto& slot : r.slots) {
				for (auto& point : slot.points) {
					point.tx = FIX_COORD(point.tx + t.tx - r.home.tx);
					point.ty = FIX_COORD(point.ty + t.ty - r.home.ty);
				}
			}
		}
		r.home = Tile_coord(t.tx, t.ty, 0);
	}

	int get_monster_shape() const override {
		return person.body;
	}

	int get_monster_count() const override {
		return 1;
	}

	std::optional<Tile_coord> location() const {
		if (actor && actor->get_chunk() && !actor->is_dead()) {
			return actor->get_tile();
		}
		return {};
	}

	void detach() {
		if (location()) {
			actor->remove_this();
		}
	}

	void place(Tile_coord t) {
		if (!actor || actor->is_dead()) {
			actor = People::create(person);
			actor->set_attribute("relit_spawn", 1);
		}
		actor->set_unused(false);
		actor->move(t.tx, t.ty, t.tz, map);
		People::schedule(actor.get());
		std::cout << "[eggs] Spawned " << person.name << " at " << t.tx << ", " << t.ty << std::endl;
	}

	void hatch_now(Game_object*, bool) override {
		if (location()) {
			return;
		}
		auto t = Map_chunk::find_spot(get_tile(), 5, person.body, 0, 1);
		if (t.tx >= 0) {
			place(t);
		}
	}
};

void resolve(Deltas& net) {
	std::set<Game_object*>              found;
	std::set<std::tuple<int, int, int>> chunks;
	for (auto& d : net) {
		auto& e   = d.edit;
		auto* map = game()->get_map(e.map);
		for (auto& t : e.tiles) {
			ensure(map, {t.x, t.y, 0});
			auto old = ground(t.x, t.y, map);
			require_layer(
					old.shape == t.before.shape && old.frame == t.before.frame,
					"Base floor changed at " + to_string(t.x) + ", " + to_string(t.y));
			chunks.emplace(e.map, t.x / 16, t.y / 16);
		}
		if (e.after.present) {
			ensure(map, e.after.tile);
		}
		if (e.egg) {
			// Instantiate off-map. Nothing fires until the entire layer resolves.
			const auto& v = *e.egg;
			e.base_egg.reset();
			// Undo and preview may already hold this exact detached trigger.
			if (!e.object) {
				int flags = v.flags;
				if (e.egg_state == EggState::Ready) {
					flags &= ~(1 << 9);
				}
				if (e.egg_state == EggState::Hatched) {
					flags |= 1 << 9;
				}
				if (v.profile) {
					e.object = std::make_shared<PersonEgg>(e, flags);
				} else {
					e.object = Egg_object::create_egg(
							false, 275, e.after.frame, 0, 0, e.after.tile.tz, flags, v.chance, v.a, v.b, v.c, v.function.c_str());
				}
			}
		}
		if (!e.before.present) {
			continue;
		}
		// History may refer to a previously detached instance. Resolve
		// every original against the restored base before applying it.
		if (!e.egg) {
			e.object.reset();
		}
		const auto& t = e.before.tile;
		ensure(map, t);
		Object_iterator it(map->get_chunk(t.tx / 16, t.ty / 16)->get_objects());
		while (auto* o = it.get_next()) {
			if (e.egg) {
				auto* egg = o->as_egg();
				if (!egg || o->get_tile() != t || o->get_shapenum() != d.shape || o->get_framenum() != e.before.frame
					|| found.count(o) || egg->get_type() < 1 || egg->get_type() > Egg_object::intermap
					|| egg_identity(*egg) != d.quality || ed.owners.count(o)) {
					continue;
				}
				found.insert(o);
				e.base_egg = shared_from_obj(o);
				break;
			}
			if (o->get_tile() != t || o->get_shapenum() != d.shape || found.count(o) || o->as_egg() || o->as_barge()
				|| o->as_terrain() || o->get_owner()) {
				continue;
			}
			if (auto* p = person(o)) {
				if (!e.new_person && e.after.present) {
					continue;
				}
				if (o->as_actor()->get_npc_num() != d.quality) {
					continue;
				}
				e.old_person = std::make_shared<Person>(*p);
			} else if (o->as_actor()) {
				if (!d.behaviour || !pet(o)) {
					continue;
				}
			} else if (
					d.behaviour || e.new_person || o->get_quality() != d.quality
					|| (!o->get_info().is_animated() && o->get_framenum() != e.before.frame)
					|| (!usable(item(o)) && !structural(o))) {
				continue;
			}
			if (!e.after.present && !empty_container(o)) {
				continue;
			}
			found.insert(o);
			e.object = shared_from_obj(o);
			break;
		}
		require_layer(
				bool(e.egg ? e.base_egg : e.object),
				"Original object missing or changed at " + to_string(t.tx) + ", " + to_string(t.ty));
	}
	require_layer(game()->get_map()->get_num_chunk_terrains() + chunks.size() <= 32768, "No free terrain slots");
}

// Full containers from an earlier play session are already in the game
// save. Leave the player's inventory in place instead of adding a second
// empty copy over it. Resolve original targets first so moves still work.
void preserve_inventory(Deltas& net) {
	std::set<Game_object*> claimed;
	for (auto& d : net) {
		if (d.edit.object) {
			claimed.insert(d.edit.object.get());
		}
	}
	net.erase(
			std::remove_if(
					net.begin(), net.end(),
					[&](const Delta& d) {
						auto& e = d.edit;
						if (e.egg || e.before.present || !e.after.present || e.new_person || d.behaviour
							|| ShapeID::get_info(d.shape).get_shape_class() != Shape_info::container) {
							return false;
						}
						auto            t = e.after.tile;
						Object_iterator it(game()->get_map(e.map)->get_chunk(t.tx / 16, t.ty / 16)->get_objects());
						while (auto* o = it.get_next()) {
							if (o->get_tile() == t && o->get_shapenum() == d.shape && !o->as_actor() && !empty_container(o)
								&& claimed.insert(o).second) {
								return true;
							}
						}
						return false;
					}),
			net.end());
}

// All existing targets are resolved before any replacement is installed.
// Reuse the original object for a move, including its quality and contents.
void install_delta(Delta& d, bool on) {
	auto& e = d.edit;
	if (e.egg) {
		if (e.egg->profile) {
			auto& spawn = static_cast<PersonEgg&>(*e.object);
			if (!on) {
				spawn.detach();
			} else if (e.spawned && !e.egg->muted) {
				ensure(game()->get_map(e.map), *e.spawned);
				spawn.place(*e.spawned);
			}
		}
		// Muted eggs stay detached from both the trigger cache and path searches.
		auto& remove = on ? e.base_egg : e.object;
		auto& add    = on ? e.object : e.base_egg;
		if (remove && remove->get_chunk()) {
			remove->remove_this();
		}
		if (add && !(on && (e.egg->muted || e.egg_state == EggState::Spent))) {
			auto t = (on ? e.after : e.before).tile;
			add->as_egg()->move(t.tx, t.ty, t.tz, e.map);
		}
		if (on) {
			pin_edit(e);
		}
		return;
	}
	if (!e.tiles.empty()) {
		require_layer(apply_floor(e, on), "Could not apply floor");
		return;
	}
	if (!e.object) {
		require_layer(on && e.after.present);
		if (e.new_person) {
			e.object = People::create(*e.new_person);
		} else {
			e.object = materialize({d.shape, e.after.frame}, game()->get_map(e.map));
			if (d.behaviour) {
				e.object->as_actor()->set_attribute("relit_animal", d.behaviour);
			} else {
				e.object->set_quality(d.quality);
			}
		}
	}
	apply(e, on);
	if (on) {
		pin_edit(e);
	}
}

void check_detach(const Deltas& net) {
	for (auto& d : net) {
		auto& e = d.edit;
		if (e.egg || !e.object || !e.after.present || (d.behaviour == 3 && e.object->as_actor()->is_dead())) {
			continue;
		}
		require_layer(
				e.object->get_chunk() && !e.object->get_owner() && e.object->get_map_num() == e.map,
				"Return moved items to the world before switching");
		require_layer(e.before.present || empty_container(e.object.get()), "Empty added containers before switching");
		if (auto* a = e.object->as_actor()) {
			require_layer(!a->is_dead() && !a->is_in_party(), "An added character changed during play");
		}
	}
}

constexpr int files_page = 6;

void list_files() {
	ed.world_files.clear();
	for (auto& file : fs::directory_iterator(layer_dir())) {
		auto ext = file.path().extension();
		if (!file.is_regular_file()
			|| (ed.browse_parts ? (ext != ".layer" && ext != ".terrain" && ext != ".look") : ext != ".world")) {
			continue;
		}
		std::ifstream in(file.path());
		string        id;
		if (std::getline(in, id) && compatible(id)) {
			ed.world_files.push_back(file.path());
		}
	}
	std::sort(ed.world_files.begin(), ed.world_files.end(), [](auto& a, auto& b) {
		return fs::last_write_time(a) > fs::last_write_time(b);
	});
	ed.world_page = 0;
}

#include "layerstack.inc"
#include "worldmanager.inc"

void visit_start(const WorldInfo& info) {
	if (!info.start) {
		return;
	}
	require_layer(game()->get_map()->get_num() == 0, "Return to the main map first");
	chart_jump(*info.start, false, true);
	auto* clock = game()->get_clock();
	clock->set_hour(info.hour);
	clock->set_minute(info.minute);
	clock->increment(0);
	if (info.weather >= 0) {
		Egg_object::set_weather(info.weather);
	}
	game()->set_all_dirty();
}

void startup_layer() {
	ed.active = string(SDL_getenv("RELIT_LAYER_PLAY") ? SDL_getenv("RELIT_LAYER_PLAY") : "0") != "1";
	std::cout << "[world] " << base_id() << "   /   campaign artwork only" << std::endl;
	bool loading_save = !pending_world.body.empty();
	start_world();
	if (!loading_save && !ed.active && ed.stack.info.start) {
		try {
			visit_start(ed.stack.info);
		} catch (const std::exception& e) {
			notice(e.what());
		}
	}
}

void world_action(int action) {
	if (action == TravelMap || (ed.manager.guide && ed.manager.guide->travel)) {
		manager_action(action);
		return;
	}
	if (!base_id()) {
		return;
	}
	if (action == WorldPanels) {
		toggle_world_panels();
		return;
	}
	if (action == DetailsClose) {
		ed.details = false;
		return;
	}
	if (action >= ManageStartup || (ed.manager.page != Page::Library && action != LayerName)) {
		manager_action(action);
		return;
	}
	if (action >= Layers || ed.managing || (action == WorldClose && editing_layers())) {
		stack_action(action);
		return;
	}
	if (action == Worlds) {
		open_worlds();
		return;
	}
	if (action == LayerName) {
		typing(true);
		return;
	}
	typing(false);
	if (action != ed.pending) {
		ed.pending = -1;
		ed.world_hint.clear();
	}
	switch (action) {
	case WorldClose:
		cancel();
		break;
	case WorldPrev:
		ed.world_page = std::max(0, ed.world_page - 1);
		break;
	case WorldNext:
		if ((ed.world_page + 1) * files_page < int(ed.world_files.size())) {
			++ed.world_page;
		}
		break;
	case LayerSave:
		save_layer(ed.save_name);
		break;
	}
}

void world_text(const string& text) {
	if (ed.managing) {
		for (unsigned char c : text) {
			if (c >= 32 && c < 127) {
				if (ed.replace_layer_name) {
					ed.layer_text.clear();
				}
				ed.replace_layer_name = false;
				if (ed.layer_text.size() < 32 && (c != ' ' || !ed.layer_text.empty())) {
					ed.layer_text += c;
				}
			}
		}
		return;
	}
	bool  creating = ed.manager.page == Page::NewWorld;
	auto& name     = creating ? ed.manager.new_name : ed.save_name;
	for (unsigned char c : text) {
		if (name.size() < 36 && (std::isalnum(c) || c == '-' || c == '_' || (c == ' ' && !name.empty()))) {
			name += c;
			if (creating) {
				ed.world_hint.clear();
			}
		}
	}
}

bool world_key(const SDL_KeyboardEvent& k) {
	if (k.key == SDLK_Q && (k.mod & SDL_KMOD_ALT)) {
		return false;
	}
	if (ed.manager.page == Page::NewWorld) {
		if (k.key == SDLK_ESCAPE && !k.repeat) {
			manager_action(ManageBack);
		} else if ((k.key == SDLK_RETURN || k.key == SDLK_KP_ENTER) && !k.repeat) {
			manager_action(ManageCreateWorld);
		} else if (k.key == SDLK_BACKSPACE && !ed.manager.new_name.empty()) {
			ed.manager.new_name.pop_back();
			ed.world_hint.clear();
		}
		return true;
	}
	if (ed.manager.guide) {
		if (k.key == SDLK_ESCAPE) {
			manager_action(ChangesBack);
		}
		if (k.key == SDLK_DOWN || k.key == SDLK_RIGHT) {
			manager_action(ChangesNext);
		}
		if (k.key == SDLK_UP || k.key == SDLK_LEFT) {
			manager_action(ChangesPrev);
		}
		if (!k.repeat && (k.key == SDLK_RETURN || k.key == SDLK_KP_ENTER)) {
			manager_action(ChangesJump);
		}
		return true;
	}
	if (ed.manager.page == Page::Restore) {
		return true;
	}
	if (ed.manager.page == Page::Preview) {
		if (k.key == SDLK_ESCAPE) {
			manager_action(ManageRevert);
		}
		return true;
	}
	if (ed.manager.page != Page::Library && !ed.typing) {
		if (k.key == SDLK_ESCAPE) {
			manager_action(ManageBack);
		}
		return true;
	}
	if (!ed.typing && !k.repeat && k.key == SDLK_V && !ed.managing) {
		try {
			ed.world_hint.clear();
			begin_preview(snapshot(), {}, true);
		} catch (const std::exception& e) {
			layer_notice(e.what());
		}
		return true;
	}
	if (ed.managing) {
		return stack_key(k);
	}
	if (!ed.typing && k.key == SDLK_K) {
		stack_action(Layers);
		return true;
	}
	if (k.key == SDLK_ESCAPE) {
		if (ed.typing) {
			typing(false);
		} else {
			cancel();
		}
		return true;
	}
	if (k.key == SDLK_RETURN || k.key == SDLK_KP_ENTER) {
		if (ed.typing && !k.repeat) {
			world_action(ed.manager.page == Page::Contents ? ManageExport : LayerSave);
		}
		return true;
	}
	if (k.key == SDLK_BACKSPACE && ed.typing && !ed.save_name.empty()) {
		ed.save_name.pop_back();
	}
	if (!ed.typing && !k.repeat) {
		if (k.key == SDLK_LEFT) {
			world_action(WorldPrev);
		}
		if (k.key == SDLK_RIGHT) {
			world_action(WorldNext);
		}
		if (k.key == SDLK_W) {
			cancel();
		}
	}
	return true;
}
