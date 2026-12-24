/*
 *  respawn.cc - Remembered defeats: see respawn.h.
 *
 *  Copyright (C) 2026 Britannia Relit. Distributed under the GNU GPL, version 2
 *  or later, like Exult.
 */

#ifdef HAVE_CONFIG_H
#	include <config.h>
#endif

#include "respawn.h"

#include "Configuration.h"
#include "actors.h"
#include "chunks.h"
#include "databuf.h"
#include "game.h"
#include "gameclk.h"
#include "gamemap.h"
#include "gamewin.h"
#include "items.h"
#include "monsters.h"
#include "objiter.h"
#include "shapeinf.h"
#include "utils.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <vector>

namespace {
	std::map<Respawn::Key, Respawn::Record> registry;
	Respawn::Settings                       config_settings;

	// The table from data/respawn.txt, for the game being played.
	Exult_Game        loaded_game = NONE;
	std::vector<bool> permanent;    // By shape.

	std::string lower(std::string s) {
		for (char& c : s) {
			c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		}
		return s;
	}

	// The words in an item name, lower case.
	std::vector<std::string> words_of(const char* name) {
		std::vector<std::string> words;
		std::string              word;
		for (const char* p = name;; p++) {
			if (*p && std::isalpha(static_cast<unsigned char>(*p))) {
				word += static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
			} else {
				if (!word.empty()) {
					words.push_back(word);
					word.clear();
				}
				if (!*p) {
					break;
				}
			}
		}
		return words;
	}

	// Drop a comment: '#' at the start of the line or followed by a space.
	std::string strip_comment(const std::string& line) {
		for (size_t i = 0; i < line.size(); i++) {
			if (line[i] == '#'
				&& (line.find_first_not_of(" \t") == i || i + 1 == line.size()
					|| std::isspace(static_cast<unsigned char>(line[i + 1])))) {
				return line.substr(0, i);
			}
		}
		return line;
	}

	Game_window* window() {
		return Game_window::get_instance();
	}

	uint32 now_hours() {
		return static_cast<uint32>(window()->get_clock()->get_total_hours());
	}

	// Read data/respawn.txt once per game: which shapes are slain for good,
	// and how long peaceful creatures stay away at most.
	void load_table() {
		if (loaded_game == Game::get_game_type()) {
			return;
		}
		loaded_game                = Game::get_game_type();
		Shapes_vga_file& shapes    = Shape_manager::get_instance()->get_shapes();
		const int        num       = shapes.get_num_shapes();
		permanent.assign(num, false);
		const std::string path = get_data_file_path("respawn.txt");
		std::ifstream     in(path);
		if (!in) {
			std::cerr << "Respawn: can't read '" << path << "'; no monster is slain for good" << std::endl;
			return;
		}
		const std::string section = loaded_game == SERPENT_ISLE ? "[si]" : "[bg]";
		bool              ours    = false;
		std::string       line;
		for (int lineno = 1; std::getline(in, line); lineno++) {
			std::istringstream ls(strip_comment(line));
			std::string        cmd;
			if (!(ls >> cmd)) {
				continue;
			}
			if (cmd.front() == '[') {
				ours = lower(cmd) == section;
				continue;
			}
			if (!ours) {
				continue;
			}
			if (cmd == "permanent") {
				std::string token;
				while (ls >> token) {
					token = lower(token);
					if (std::isdigit(static_cast<unsigned char>(token.front()))) {
						const int shape = std::atoi(token.c_str());
						if (shape >= 0 && shape < num) {
							permanent[shape] = true;
						}
						continue;
					}
					// A word of the name, for NPC shapes only.
					for (int n = 0; n < num; n++) {
						if (!ShapeID::get_info(n).is_npc()) {
							continue;
						}
						const char* name = get_item_name(n);
						if (!name) {
							continue;
						}
						const auto words = words_of(name);
						if (std::find(words.begin(), words.end(), token) != words.end()) {
							permanent[n] = true;
						}
					}
				}
			} else if (cmd == "peaceful_days") {
				int days = 7;
				if (ls >> days) {
					config_settings.peaceful_days = std::clamp(days, 1, 365);
				}
			} else {
				std::cerr << "Respawn: " << path << ":" << lineno << ": unknown '" << cmd << "'" << std::endl;
			}
		}
	}

	// Remove the kept corpses of this egg's monsters (the lair refills).
	void clear_bodies(const Respawn::Key& key) {
		Game_window* gw  = window();
		Game_map*    map = gw->get_map();
		if (!map || map->get_num() != key.map) {
			return;
		}
		const Shape_info& info = ShapeID::get_info(key.shape);
		if (!info.has_body_info()) {
			return;
		}
		const int                       bshape = info.get_body_shape();
		const int                       bframe = info.get_body_frame();
		constexpr int                   radius = 24;
		std::vector<Game_object_shared>  bodies;
		const Tile_coord                 at(key.tx, key.ty, key.tz);
		for (int cy = std::max(0, (key.ty - radius) / c_tiles_per_chunk);
			 cy <= std::min(c_num_chunks - 1, (key.ty + radius) / c_tiles_per_chunk); cy++) {
			for (int cx = std::max(0, (key.tx - radius) / c_tiles_per_chunk);
				 cx <= std::min(c_num_chunks - 1, (key.tx + radius) / c_tiles_per_chunk); cx++) {
				map->ensure_chunk_read(cx, cy);
				Object_iterator next(map->get_chunk(cx, cy)->get_objects());
				Game_object*    obj;
				while ((obj = next.get_next()) != nullptr) {
					Dead_body* body = obj->as_body();
					if (body && body->get_live_npc_num() < 0 && obj->get_shapenum() == bshape
						&& (obj->get_framenum() & ~32) == bframe && obj->get_tile().distance(at) <= radius) {
						bodies.push_back(obj->shared_from_this());
					}
				}
			}
		}
		for (auto& body : bodies) {
			gw->add_dirty(body.get());
			body->delete_contents();    // remove_this() alone would tip the loot out on the ground.
			body->remove_this();
		}
	}
}    // namespace

namespace Respawn {
	Settings& settings() {
		return config_settings;
	}

	bool enabled() {
		return config_settings.cooldown_days != 0;
	}

	void load_config(Configuration* config) {
		std::string value;
		config->value("config/gameplay/monster_respawn", value, "7");
		value = lower(value);
		if (value == "original" || value == "0") {
			config_settings.cooldown_days = 0;
		} else if (value == "never") {
			config_settings.cooldown_days = -1;
		} else {
			config_settings.cooldown_days = std::clamp(std::atoi(value.c_str()), 1, 365);
		}
		config->set("config/gameplay/monster_respawn", name_for_days(config_settings.cooldown_days), false);
	}

	void save_config(Configuration* config) {
		config->set("config/gameplay/monster_respawn", name_for_days(config_settings.cooldown_days), false);
	}

	int days_for_choice(int choice) {
		static const int days[] = {0, 1, 3, 7, -1};
		return days[std::clamp(choice, 0, 4)];
	}

	int choice_for_days(int days) {
		if (days == 0) {
			return 0;
		}
		if (days < 0) {
			return 4;
		}
		if (days <= 1) {
			return 1;
		}
		if (days <= 4) {
			return 2;
		}
		return 3;
	}

	std::string name_for_days(int days) {
		return days == 0 ? "original" : days < 0 ? "never" : std::to_string(days);
	}

	bool is_permanent(int shape) {
		load_table();
		return shape >= 0 && shape < int(permanent.size()) && permanent[shape];
	}

	std::optional<Key> key_of(const Actor* monster) {
		if (!monster) {
			return std::nullopt;
		}
		const int x = monster->get_attribute("egg_x");
		const int y = monster->get_attribute("egg_y");
		if (x <= 0 || y <= 0) {
			return std::nullopt;
		}
		Key key;
		key.tx    = (x - 1) % 3072;
		key.tz    = (x - 1) / 3072;
		key.ty    = (y - 1) % 3072;
		key.map   = (y - 1) / 3072;
		key.shape = monster->get_shape_real();
		return key;
	}

	const Record* find(const Key& key) {
		auto it = registry.find(key);
		return it == registry.end() ? nullptr : &it->second;
	}

	int present(const Key& key, Tile_coord* first) {
		int count = 0;
		for (Monster_actor* m = Monster_actor::get_first_in_world(); m; m = m->get_next_in_world()) {
			if (m->is_dead()) {
				continue;
			}
			const auto k = key_of(m);
			if (k && !(*k < key) && !(key < *k)) {
				if (first && !count) {
					*first = m->get_tile();
				}
				++count;
			}
		}
		return count;
	}

	bool survivors_pending(const Key& key) {
		if (!enabled()) {
			return false;
		}
		const Record* r = find(key);
		return r && r->spawned > 0 && r->killed < r->spawned && present(key) < r->spawned - r->killed;
	}

	Verdict decide(const Key& key, int& count) {
		auto it = registry.find(key);
		if (!enabled()) {
			if (it != registry.end() && it->second.spawned > 0) {
				clear_bodies(key);    // Bones from when defeats were remembered.
			}
			registry[key] = Record{};
			return Verdict::fresh;
		}
		if (it == registry.end() || it->second.spawned == 0) {
			registry[key] = Record{};
			return Verdict::fresh;
		}
		Record& r = it->second;
		if (r.killed < r.spawned) {    // The batch lives on: the missing come back.
			count = int(r.spawned) - int(r.killed) - present(key);
			return count > 0 ? Verdict::survivors : Verdict::dormant;
		}
		// All slain. How long does the lair stay empty?
		int days = config_settings.cooldown_days;
		if (is_permanent(key.shape)) {
			days = -1;
		} else if (days < 0 && !(r.flags & hostile)) {
			days = config_settings.peaceful_days;
		}
		if (days < 0) {
			return Verdict::dormant;
		}
		const uint32 now = now_hours();
		if (r.defeated_hours > now) {
			r.defeated_hours = now;    // The clock went back.
		}
		if (now < r.defeated_hours + 24u * uint32(days)) {
			return Verdict::dormant;
		}
		clear_bodies(key);
		registry[key] = Record{};
		return Verdict::fresh;
	}

	void tag(Actor* monster, const Key& key, bool counts) {
		if (!monster) {
			return;
		}
		monster->set_attribute("egg_x", 1 + key.tx + 3072 * key.tz);
		monster->set_attribute("egg_y", 1 + key.ty + 3072 * key.map);
		Record& r = registry[key];
		if (counts && r.spawned < 255) {
			++r.spawned;
		}
		if (monster->get_alignment() >= Actor::evil) {
			r.flags |= hostile;
		}
	}

	void note_death(Actor* monster) {
		const auto key = key_of(monster);
		if (!key) {
			return;
		}
		auto it = registry.find(*key);
		if (it == registry.end()) {
			return;
		}
		Record& r = it->second;
		if (r.killed < 255) {
			++r.killed;
		}
		if (monster->get_effective_alignment() >= Actor::evil) {
			r.flags |= hostile;
		}
		if (r.killed >= r.spawned) {
			r.defeated_hours = now_hours();
		}
	}

	bool keep_body(const Actor* monster) {
		return enabled() && key_of(monster).has_value();
	}

	std::string describe(const Key& key) {
		const Record* r = find(key);
		if (!r || r->spawned == 0) {
			return "fresh";
		}
		if (r->killed < r->spawned) {
			return "survivors: " + std::to_string(r->killed) + " of " + std::to_string(r->spawned) + " slain, "
				   + std::to_string(present(key)) + " about";
		}
		if (!enabled()) {
			return "slain " + std::to_string(r->spawned) + " (original rules)";
		}
		int days = config_settings.cooldown_days;
		if (is_permanent(key.shape)) {
			return "gone for good";
		}
		if (days < 0 && !(r->flags & hostile)) {
			days = config_settings.peaceful_days;
		}
		if (days < 0) {
			return "gone for good (never)";
		}
		const uint32 now  = now_hours();
		const uint32 back = r->defeated_hours + 24u * uint32(days);
		return back > now ? "dormant, returns in " + std::to_string(back - now) + " h" : "dormant, due back";
	}

	void reset() {
		registry.clear();
	}

	void write(ODataSource& out) {
		std::vector<std::pair<Key, Record>> kept;
		for (const auto& [key, r] : registry) {
			if (r.spawned > 0) {
				kept.emplace_back(key, r);
			}
		}
		out.write1(1);    // Version.
		out.write2(static_cast<uint16>(std::min<size_t>(kept.size(), 0xffff)));
		for (const auto& [key, r] : kept) {
			out.write2(static_cast<uint16>(key.tx));
			out.write2(static_cast<uint16>(key.ty));
			out.write1(static_cast<uint8>(key.tz));
			out.write1(static_cast<uint8>(key.map));
			out.write2(static_cast<uint16>(key.shape));
			out.write1(r.spawned);
			out.write1(r.killed);
			out.write1(r.flags);
			out.write4(r.defeated_hours);
		}
	}

	void read(IDataSource& in) {
		registry.clear();
		const int version = in.read1();
		if (!in.good() || version != 1) {
			return;    // An older save.
		}
		const int count = in.read2();
		for (int i = 0; i < count; i++) {
			Key    key;
			Record r;
			key.tx           = in.read2();
			key.ty           = in.read2();
			key.tz           = in.read1();
			key.map          = in.read1();
			key.shape        = in.read2();
			r.spawned        = static_cast<uint8>(in.read1());
			r.killed         = static_cast<uint8>(in.read1());
			r.flags          = static_cast<uint8>(in.read1());
			r.defeated_hours = in.read4();
			if (!in.good()) {
				registry.clear();
				return;
			}
			registry[key] = r;
		}
	}

	void report(std::ostream& out) {
		load_table();
		int permanent_count = 0;
		for (const bool p : permanent) {
			permanent_count += p ? 1 : 0;
		}
		out << "[respawn] setting " << name_for_days(config_settings.cooldown_days) << " peaceful_days "
			<< config_settings.peaceful_days << " permanent_shapes " << permanent_count << " records " << registry.size()
			<< " hours " << now_hours() << '\n';
		for (const auto& [key, r] : registry) {
			const char* name = get_item_name(key.shape);
			out << "[respawn] egg " << key.tx << " " << key.ty << " " << key.tz << " map " << key.map << " shape " << key.shape << " '"
				<< (name ? name : "") << "' spawned " << int(r.spawned) << " killed " << int(r.killed) << " present " << present(key)
				<< (r.flags & hostile ? " hostile" : " peaceful") << " defeated_h " << r.defeated_hours << " -> " << describe(key)
				<< '\n';
		}
		out << std::flush;
	}
}    // namespace Respawn
