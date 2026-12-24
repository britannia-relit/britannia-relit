// In-game world editor for isolated Relit projects. GPL-2.0-or-later.
#ifdef HAVE_CONFIG_H
#	include <config.h>
#endif
#include "worldeditor.h"

#include "Gump_manager.h"
#include "actors.h"
#include "chunks.h"
#include "chunkter.h"
#include "citerate.h"
#include "contain.h"
#include "databuf.h"
#include "egg.h"
#include "exult.h"
#include "fnames.h"
#include "game.h"
#include "gameclk.h"
#include "gamemap.h"
#include "gamewin.h"
#include "hdlights.h"
#include "hdtext.h"
#include "ibuf8.h"
#include "iregobjs.h"
#include "items.h"
#include "lightrender.h"
#include "monsters.h"
#include "objiter.h"
#include "palette.h"
#include "relithelp.h"
#include "respawn.h"
#include "schedule.h"
#include "shapeinf.h"
#include "tactical.h"
#include "terrain.h"
#include "tqueue.h"
#include "utils.h"
#include "worldassets.h"
#include "worldpeople.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace World_editor {
	namespace {
		namespace fs = std::filesystem;
		// A project can switch between editing and playtesting. A normal
		// campaign keeps its own saves and only shows the playback panel.
		bool        authoring = false;
		std::string player_root;
		using std::string;
		using std::to_string;
		using Object = Game_object_shared;

		Game_window* game() {
			return Game_window::get_instance();
		}

		auto& art() {
			return Shape_manager::get_instance()->get_shapes();
		}

		const char* project() {
			if (!authoring) {
				return player_root.empty() ? nullptr : player_root.c_str();
			}
			const char* path = SDL_getenv("RELIT_WORLD_PROJECT");
			return path && *path ? path : nullptr;
		}

		namespace Assets = World_assets;

		const char* base_id() {
			if (!authoring) {
				return project() ? "black-gate" : nullptr;
			}
			return SDL_getenv("RELIT_LAYER_BASE");
		}

		string host() {
			return base_id() && string(base_id()) == "black-gate" ? "Black Gate" : "Remake";
		}

		struct Item {
			int shape = -1, frame = 0;

			explicit operator bool() const {
				return shape >= 0;
			}

			Shape_info& info() const {
				return ShapeID::get_info(shape);
			}

			int w() const {
				return info().get_3d_xtiles(frame);
			}

			int h() const {
				return info().get_3d_ytiles(frame);
			}

			int height() const {
				return info().get_3d_height();
			}

			Shape_frame* sprite() const {
				return art().get_shape(shape, frame);
			}
		};

		Item item(Game_object* o) {
			return {o->get_shapenum(), o->get_framenum()};
		}

		string label(int s) {
			const char* name = s >= 0 && s < get_num_item_names() ? get_item_name(s) : nullptr;
			string      n    = Assets::foreign(s) ? Assets::bank.at(s).name : name ? name : "";
			// Exult plural forms use prefix/singular/suffix/plural.
			auto slash = n.find('/');
			if (slash != string::npos) {
				auto end = n.find('/', slash + 1);
				if (end != string::npos) {
					n = n.substr(slash + 1, end - slash - 1);
				}
			}
			while (!n.empty() && std::isspace(static_cast<unsigned char>(n.back()))) {
				n.pop_back();
			}
			if (n.empty()) {
				return "Shape " + to_string(s);
			}
			n[0] = char(std::toupper(static_cast<unsigned char>(n[0])));
			return n;
		}

		string lower(string n) {
			for (char& ch : n) {
				ch = char(std::tolower(static_cast<unsigned char>(ch)));
			}
			return n;
		}

		bool furniture(int s) {
			if (Assets::foreign(s)) {
				return Assets::id(s) >= 150;
			}
			if (s < 150 || s >= art().get_num_shapes() || s == 607) {
				return false;
			}
			const auto& i = ShapeID::get_info(s);
			if (i.is_npc() || i.is_door() || i.is_body_shape() || i.is_barge_part() || i.has_contact_effect() || i.is_mirror()) {
				return false;
			}
			switch (i.get_shape_class()) {
			case Shape_info::quality:
			case Shape_info::quantity:
			case Shape_info::has_hp:
			case Shape_info::quality_flags:
			case Shape_info::container:
				return true;
			case Shape_info::unusable:
			case Shape_info::building:
				return s == 483 || s == 190 || s == 758 || s == 750 || s == 733 || s == 850 || s == 1129 || s == 673 || s == 188
					   || s == 185 || s == 306 || s == 310 || s == 325 || s == 326 || s == 327 || s == 328 || s == 332 || s == 453
					   || s == 631 || s == 670 || s == 674 || s == 683 || s == 783 || s == 932;
			default:
				return false;
			}
		}

		bool usable(Item i) {
			if (!i || !furniture(i.shape) || i.frame < 0 || i.frame >= 64) {
				return false;
			}
			auto* frame = i.sprite();
			return frame && frame->is_rle() && !frame->is_empty() && frame->get_width() > 0 && frame->get_height() > 0;
		}

		struct Entry {
			Item   id;
			string title, search;
			int    category;
		};

		const char* const groups[] = {"All", "Furniture", "Lighting", "Storage", "Food", "Garden", "Tools", "Decor"};

		bool matches(const string& s, std::initializer_list<const char*> words) {
			for (auto* w : words) {
				if (s.find(w) != string::npos) {
					return true;
				}
			}
			return false;
		}

		int group(Item i, const string& name) {
			if (i.info().is_light_source()
				|| matches(name, {"lamp", "torch", "sconce", "light", "candle", "fireplace", "brazier"})) {
				return 2;
			}
			if (matches(name, {"chair", "stool", "table", "bench", "bed", "desk", "throne", "cupboard", "shelf", "shelves",
							   "dresser", "counter", "seat"})) {
				return 1;
			}
			if (i.info().get_shape_class() == Shape_info::container
				|| matches(name, {"sack", "crate", "basket", "barrel", "chest", "keg", "box"})) {
				return 3;
			}
			if (matches(name, {"food", "milk", "bread", "wine", "beer", "ale ", "meat", "cheese", "fish", "apple", "fruit", "flour",
							   "dough", "cake", "grain"})) {
				return 4;
			}
			if (matches(name, {"tree", "grass", "bush", "hay", "plant", "flower", "fence", "hedge", "trough", "shrub", "rock",
							   "stone", "fern", "mushroom", "woodpile", "log"})) {
				return 5;
			}
			if (matches(name, {"tool", "anvil", "hammer", "rake", "shovel", "tongs", "saw", "rope", "bucket", "axe", "fork",
							   "sword", "hoe", "shears", "wheel", "knife", "bow", "shield"})) {
				return 6;
			}
			return 7;
		}

		struct Pos {
			bool       present = false;
			Tile_coord tile;
			int        frame = 0;
		};

		struct FloorTile {
			int  x, y;
			Item before, after;
		};

		// Shape families in the installed U6 mod. Do not expose arbitrary NPCs,
		// locked doors, path eggs or scripted devices as construction pieces.
		enum Category {
			Houses,
			Walls,
			Windows,
			Doors,
			Roofs,
			Yard,
			Animals,
			Enemies
		};

		constexpr const char* sections[] = {"Houses", "Walls", "Windows", "Doors", "Roofs", "Yard", "Animals", "Enemies"};
		constexpr int         animals[]  = {727, 500, 970, 498, 495, 496, 811, 502, 510, 477, 716, 537};

		// Generic Black Gate monsters only. Exclude named characters, map-specific
		// bosses, aquatic actors and creatures which need special scripts.
		constexpr int enemies[] = {337, 528, 354, 533, 514, 501, 513, 511, 505, 504, 865, 706,
								   530, 493, 661, 491, 492, 494, 499, 523, 524, 532, 753, 1015};

		bool enemy(int shape) {
			return std::find(std::begin(enemies), std::end(enemies), shape) != std::end(enemies);
		}

		bool animal(int shape) {
			return std::find(std::begin(animals), std::end(animals), shape) != std::end(animals);
		}

		bool beast(int shape) {
			return animal(shape) || enemy(shape);
		}

		bool pet(Game_object* o) {
			auto* a = o ? o->as_actor() : nullptr;
			return a && beast(o->get_shapenum()) && a->get_npc_num() < 0 && !a->is_in_party() && !a->is_dead()
				   && a->get_attribute("relit_animal") > 0;
		}

		int category(int s) {
			switch (s) {
			case 253:
			case 348:
			case 355:
			case 349:
			case 308:
			case 365:
			case 366:
			case 344:
			case 362:
			case 345:
			case 371:
			case 273:
			case 357:
			case 425:
			case 497:
			case 346:
			case 359:
			case 358:
			case 374:
				return Walls;
			case 438:
			case 732:
			case 290:
			case 291:
			case 322:
			case 372:
			case 508:
			case 512:
				return Windows;
			case 270:
			case 376:
				return Doors;
			case 956:
			case 170:
			case 171:
			case 172:
			case 173:
			case 174:
			case 175:
			case 176:
			case 891:
			case 962:
			case 963:
			case 164:
			case 165:
			case 166:
			case 167:
			case 156:
			case 908:
				return Roofs;
			case 378:
			case 420:
			case 421:
			case 422:
			case 538:
			case 687:
			case 713:
			case 913:
			case 920:
			case 442:
			case 439:
			case 982:
			case 210:
			case 276:
			case 277:
				return Yard;
			default:
				return animal(s) ? Animals : enemy(s) ? Enemies : -1;
			}
		}

		bool shutter(int s) {
			return s == 290 || s == 291 || s == 322 || s == 372;
		}

		bool buildable(Item id) {
			const auto type = category(id.shape);
			if (type < 0 || id.shape >= art().get_num_shapes() || id.frame < 0 || id.frame >= 64) {
				return false;
			}
			if (type == Doors && id.frame != 0 && id.frame != 8) {
				return false;
			}
			if (type == Enemies && (Assets::foreign(id.shape) || !id.info().is_npc() || !id.info().has_monster_info())) {
				return false;
			}
			if ((type == Animals || type == Enemies) && ((id.frame & 15) || art().get_num_frames(id.shape) < 16)) {
				return false;
			}
			auto* f = id.sprite();
			return f && f->is_rle() && !f->is_empty() && f->get_width() > 0 && f->get_height() > 0;
		}

		bool baked_piece(Item id) {
			const int type = category(id.shape);
			return base_id() && (type == Walls || type == Windows || type == Roofs || type == Yard) && buildable(id)
				   && !id.info().is_animated();
		}

		bool structural(Game_object* o) {
			if (o && o->as_terrain()) {
				return baked_piece(item(o));
			}
			if (!o || o->as_actor() || o->as_egg() || o->as_terrain() || o->get_owner() || !buildable(item(o))) {
				return false;
			}
			const int s = o->get_shapenum();
			return dynamic_cast<Ifix_game_object*>(o) || ((category(s) == Doors || shutter(s)) && o->get_quality() == 0);
		}

		int perpendicular(int s) {
			constexpr int pairs[][2] = {
					{253, 348},
                    {355, 349},
                    {308, 366},
                    {344, 362},
                    {345, 371},
                    {346, 359},
                    {358, 374},
					{438, 732},
                    {290, 291},
                    {372, 322},
                    {508, 512},
                    {270, 376},
                    {421, 422},
                    {378, 538}
            };
			for (auto& pair : pairs) {
				if (s == pair[0]) {
					return pair[1];
				}
				if (s == pair[1]) {
					return pair[0];
				}
			}
			return -1;
		}

		// Relative to a southeast anchor, just like individual game objects.
		struct Part {
			Item       id;
			Tile_coord at;
		};

		struct Installed {
			Object obj;
			Pos    pos;
		};

		enum Pattern {
			Planks,
			Stone,
			Marble,
			Lapis,
			Slate,
			Pearl,
			Carpet,
			Inlay,
			Dirt,
			Straw,
			Sample,
			Fitted,
			Exact
		};

		constexpr const char* surfaces[]
				= {"Planks", "Stone", "Marble", "Lapis", "Slate", "Paving", "Carpet", "Gold", "Dirt", "Straw", "Sample"};

		enum class Interior {
			Empty,
			Woodcutter,
			Watch,
			Store,
			Cottage,
			Bakery,
			Smithy,
			Weaver,
			Merchant,
			Library,
			Tavern,
			Lodge,
			Manor
		};

		struct HousePlan {
			const char* name;
			int         width, depth;
			bool        stone;
			Pattern     floor;
			Interior    room = Interior::Empty;
		};

		constexpr HousePlan homes[] = {
				{"Timber cottage", 12, 12, false, Planks},
				{"Stone cottage", 16, 12, true, Stone},
				{"Timber hall", 16, 16, false, Planks},
				{"Stone hall", 16, 16, true, Stone},
				{"Woodcutter's home", 12, 12, false, Planks, Interior::Woodcutter},
				{"Watch house", 16, 12, true, Slate, Interior::Watch},
				{"Storehouse", 12, 12, false, Planks, Interior::Store},
				{"Farmhouse", 12, 12, false, Planks, Interior::Cottage},
				{"Bakehouse", 16, 12, true, Stone, Interior::Bakery},
				{"Smithy", 16, 12, true, Slate, Interior::Smithy},
				{"Weaver's shop", 16, 16, false, Planks, Interior::Weaver},
				{"Trading post", 16, 12, true, Planks, Interior::Merchant},
				{"Library", 16, 16, true, Marble, Interior::Library},
				{"Tavern", 16, 16, false, Planks, Interior::Tavern},
				{"Bunkhouse", 16, 16, false, Planks, Interior::Lodge},
				{"Manor house", 16, 16, true, Marble, Interior::Manor}
        };

		static_assert(
				[] {
					for (const auto& plan : homes) {
						if ((plan.width != 12 && plan.width != 16) || (plan.depth != 12 && plan.depth != 16)
							|| (plan.width == 12 && (plan.stone || plan.depth != 12))
							|| (plan.width == 16 && plan.depth == 12 && !plan.stone)) {
							return false;
						}
					}
					return true;
				}(),
				"Use a Black Gate roof layout no larger than the 16 x 16 manor");

		string dimensions(const HousePlan& plan) {
			return to_string(plan.width) + " × " + to_string(plan.depth);
		}

		std::vector<Part> house(int home, bool covered, bool furnished) {
			std::vector<Part> parts;
			const auto&       plan = homes[home];
			const int         w = plan.width, h = plan.depth, east = w - 1, south = h - 1;
			const bool        stone = plan.stone;
			auto              add   = [&](int s, int f, int x, int y, int z = 0) {
				parts.push_back({
						{s, f},
                        Tile_coord(x - east, y - south, z)
                });
			};
			auto post = [&](int x, int y) {
				add(stone ? 425 : 497, stone ? 4 : 9, x, y);
			};
			// Black Gate timber cottages (834,1556) and halls (416,256)
			// frame openings with posts. Keep four tiles clear for the door.
			auto wall = [&](bool vertical, int fixed, int length) {
				auto section = [&](int shape, int frame, int end) {
					add(shape, frame, vertical ? fixed : end, vertical ? end : fixed);
				};
				const int side = (length - 6) / 2;
				for (int edge : {side, length - 2}) {
					const bool first = edge == side;
					if (stone && side == 3) {
						section(366, 0, edge);
						continue;
					}
					const int beam = first ? edge - 1 : edge;
					if (stone) {
						section(vertical ? 348 : 253, 0, beam);
					} else if (side == 3) {
						section(vertical ? 371 : 345, 0, beam);
					} else {
						section(vertical ? 349 : 355, vertical && fixed ? (first ? 2 : 3) : 1, beam);
					}
					section(stone ? 425 : 497, stone ? 4 : 9, first ? edge : edge - side + 1);
				}
			};
			for (int y : {0, south}) {
				post(0, y);
				post(east, y);
				wall(false, y, w);
			}
			const int mid = w / 2 + 1;
			add(270, stone ? 0 : 8, mid, south);
			add(stone ? 346 : 358, 0, mid, 0);
			add(438, stone ? 0 : 1, mid, 0, 2);
			for (int x : {0, east}) {
				wall(true, x, h);
				add(stone ? 359 : 374, 0, x, h / 2 + 1);
				add(x ? 291 : 732, 0, x, h / 2 + 1, 2);
			}
			constexpr int inset = 2;
			add(435, 0, inset, 0, 2);
			add(435, 0, east - inset, 0, 2);
			if (h >= 16) {
				add(435, 1, 0, south - 3, 2);
			}
			if (plan.room == Interior::Manor) {
				add(435, 1, east, south - 2, 2);
			}
			// Furniture uses the same southeast anchors as the construction tools.
			// Keep the approach to the south door and the centre aisle clear.
			if (furnished) {
				auto chair = [&](int x, int y, int facing) {
					add(873, 16 + facing, x, y);
				};
				auto dining = [&](int x, int y) {
					add(633, plan.room == Interior::Tavern ? 1 : 0, x, y);
					chair(x - 1, y - 3, 2);
					chair(x - 1, y + 1, 0);
				};
				auto bed = [&](int x, int y) {
					add(696, plan.room == Interior::Manor ? 11 : 0, x, y);
					add(406, 0, x, y + 1);
				};
				switch (plan.room) {
				case Interior::Empty:
					break;
				case Interior::Woodcutter:
					bed(5, 3);
					add(664, 0, 10, 3);
					add(1018, 0, 4, 8);
					chair(3, 9, 0);
					add(800, 0, 10, 7);
					add(819, 0, 10, 9);
					break;
				case Interior::Watch:
					for (int x : {3, 6}) {
						add(1011, 0, x, 5);
					}
					add(800, 0, 2, 9);
					add(800, 0, 5, 9);
					add(919, 3, 14, 1);
					add(407, 0, 14, 6);
					chair(12, 7, 0);
					add(819, 0, 14, 9);
					break;
				case Interior::Store:
					for (int x : {2, 4, 8, 10}) {
						add(804, 0, x, 1);
						add(804, 0, x, 2);
					}
					for (int x : {1, 2, 9, 10}) {
						add(819, 0, x, 5);
					}
					add(800, 0, 3, 9);
					add(800, 0, 10, 9);
					break;
				case Interior::Cottage:
					bed(5, 3);
					add(664, 0, 10, 3);
					add(800, 0, 2, 9);
					dining(9, 8);
					break;
				case Interior::Bakery:
					add(872, 0, 4, 2);
					add(872, 0, 8, 2);
					add(890, 1, 6, 6);
					add(1018, 0, 14, 8);
					add(804, 0, 14, 1);
					add(804, 0, 14, 2);
					add(819, 0, 1, 8);
					add(819, 0, 1, 9);
					break;
				case Interior::Smithy:
					add(664, 0, 3, 3);
					add(991, 0, 6, 6);
					add(810, 0, 2, 6);
					add(890, 3, 14, 4);
					add(800, 0, 14, 9);
					add(819, 0, 1, 9);
					break;
				case Interior::Weaver:
					add(261, 0, 4, 5);
					add(651, 0, 13, 3);
					chair(12, 4, 0);
					add(890, 1, 14, 9);
					add(1018, 0, 5, 10);
					add(800, 0, 14, 13);
					add(819, 0, 1, 13);
					break;
				case Interior::Merchant:
					add(919, 3, 5, 1);
					add(919, 3, 14, 1);
					add(890, 1, 9, 6);
					chair(7, 3, 2);
					add(800, 0, 2, 4);
					add(804, 0, 14, 5);
					add(819, 0, 13, 9);
					break;
				case Interior::Library:
					for (int x : {5, 14}) {
						add(919, 3, x, 1);
					}
					for (int x : {1, 14}) {
						add(858, 3, x, 9);
					}
					for (int x : {5, 12}) {
						dining(x, 9);
					}
					add(407, 0, 10, 4);
					chair(8, 5, 0);
					break;
				case Interior::Tavern:
					add(258, 0, 3, 4);
					add(819, 0, 5, 1);
					add(819, 0, 6, 1);
					add(1018, 0, 5, 6);
					for (int x : {2, 4, 6}) {
						chair(x, 7, 0);
					}
					dining(13, 7);
					dining(13, 12);
					dining(5, 12);
					add(872, 0, 14, 2);
					break;
				case Interior::Lodge:
					for (int x : {5, 14}) {
						for (int y : {3, 8, 13}) {
							bed(x, y);
						}
					}
					break;
				case Interior::Manor:
					// Two bedrooms behind a reception room. Each has its own
					// four-tile door opening and a clear route to the front.
					add(348, 0, 7, 4);
					post(7, 5);
					add(344, 0, 2, 6);
					add(270, 0, 6, 6);
					add(308, 0, 9, 6);
					add(270, 0, 13, 6);
					post(14, 6);
					bed(5, 3);
					bed(14, 3);
					add(800, 0, 2, 12);
					add(407, 0, 5, 9);
					chair(3, 10, 0);
					dining(14, 12);
					break;
				}
			}
			// Roof grids measured in Black Gate at (834,1556), (1040,2276),
			// (416,256) and (2032,1216). Each tile covers four by four squares.
			if (covered) {
				constexpr Item cottage[] = {
						{956, 0},
                        {956, 2},
                        {956, 3},
                        {170, 3},
                        {170, 0},
                        {956, 4},
                        {170, 2},
                        {170, 1},
                        {170, 0}
                };
				constexpr Item stoneHouse[] = {
						{962, 0},
                        {962, 1},
                        {962, 2},
                        {962, 3},
                        {962, 9},
                        {167, 9},
						{962, 6},
                        {962, 4},
                        {962, 8},
                        {962, 7},
                        {962, 7},
                        {962, 6}
                };
				constexpr Item timberHall[] = {
						{956, 0},
                        {956, 1},
                        {956, 2},
                        {956, 3},
                        {170, 4},
                        {174, 6},
                        {956, 4},
                        {956, 4},
						{170, 3},
                        {170, 1},
                        {170, 0},
                        {956, 4},
                        {170, 2},
                        {170, 1},
                        {170, 1},
                        {170, 0}
                };
				constexpr Item stoneHall[] = {
						{962,  0},
                        {962,  1},
                        {962,  2},
                        {962,  3},
                        {962, 10},
                        {963,  4},
                        {962,  4},
                        {962,  4},
						{962,  9},
                        {962,  7},
                        {962,  6},
                        {962,  4},
                        {962,  8},
                        {962,  7},
                        {962,  7},
                        {962,  6}
                };
				const Item* roof = stone ? (h == 12 ? stoneHouse : stoneHall) : (h == 12 ? cottage : timberHall);
				const int cols = w / 4, rows = h / 4;
				for (int y = 0; y < rows; y++) {
					for (int x = 0; x < cols; x++) {
						auto tile = roof[y * cols + x];
						add(tile.shape, tile.frame, 4 * x + 3, 4 * y + 3, 5);
					}
				}
			}
			return parts;
		}

		namespace People = World_people;
		using People::Person;

		using TileKey  = std::tuple<int, int, int>;
		using Texels   = std::array<uint8, 64>;    // Palette of ground textures, zero shows the layer below.
		using Textures = std::map<TileKey, Texels>;

		enum class EggState : uint8 {
			Authored,
			Ready,
			Hatched,
			Spent
		};

		struct EggSpec {
			int    flags  = Egg_object::weather | (Egg_object::avatar_footpad << 4) | (1 << 15);
			int    chance = 100, a = 3 + 10 * 256, b = 0, c = 0;
			bool   muted = false;
			string function;
			std::shared_ptr<const Person> profile{};

			Item spawn_item() const {
				return c ? Item{c, b & 255} : Item{b & 1023, b >> 10};
			}

			int type() const {
				return flags & 15;
			}
		};

		struct ChangeGuide;

		struct EggChoice {
			Item                          item;
			string                        title, detail, search;
			std::shared_ptr<const Person> profile{};
		};

		struct EggBrowser {
			int                    tab = 0, page = 0;
			string                 query;
			std::vector<EggChoice> choices;
			std::vector<size_t>    results;
		};

		struct EggDraft {
			EggSpec    spec;
			Tile_coord tile;
			int        focus = -1;
			string                       error, digits;
			std::optional<EggBrowser>    library;
			std::shared_ptr<ChangeGuide> destination;
		};

		struct Edit {
			Object                  object;
			int                     map;
			Pos                     before, after;
			std::vector<FloorTile>  tiles{};
			std::vector<Installed>  parts{};
			std::shared_ptr<Person> old_person{}, new_person{};
			int                     original_quality = 0;
			Terrain::Heights        heights{};
			Textures                textures{};    // Swapped with the live layer on undo/redo.
			std::shared_ptr<const EggSpec> egg{};
			Object                         base_egg{};
			EggState                       egg_state = EggState::Authored;
			std::optional<Tile_coord>      spawned{};
			bool                           house_plan = false;
		};

		// Source records are independent of the live game. Serials survive
		// stack operations so unaffected actors and scenery stay in place.
		uint64_t next_revision = 0;

		struct Delta {
			Edit     edit{};
			int      shape = -1, quality = 0, behaviour = 0;
			uint64_t revision = ++next_revision;
		};

		using Deltas = std::vector<Delta>;

		struct WorldLayer {
			string           name    = "World edits";
			bool             visible = true, locked = false;
			Deltas           data{};
			Terrain::Heights heights{};
			Textures         textures{};
		};

		enum WorldPart {
			Generation,
			Heights,
			Paint,
			FloorsPart,
			Structures,
			Furniture,
			LightsPart,
			AnimalsPart,
			PeoplePart,
			Vegetation,
			Look,
			WeatherPart,
			EggsPart,
			PartCount
		};

		constexpr int bit(int part) {
			return 1 << part;
		}

		constexpr int terrain_parts = bit(Generation) | bit(Heights) | bit(Paint);
		constexpr int look_parts    = bit(Look) | bit(WeatherPart);
		constexpr int data_parts    = (bit(Look) - bit(Heights)) | bit(EggsPart);
		constexpr int all_parts     = bit(PartCount) - 1;

		int setting_part(const string& key) {
			return key == "terrain" ? Generation : key == "look" ? Look : WeatherPart;
		}

		constexpr int part_groups[]
				= {terrain_parts, bit(FloorsPart) | bit(Structures) | bit(Furniture), bit(AnimalsPart) | bit(PeoplePart),
				   bit(LightsPart) | bit(Vegetation) | bit(EggsPart), look_parts};
		using WorldSettings = std::map<string, string>;

		struct WorldInfo {
			std::array<string, 4>     text{};
			std::optional<Tile_coord> start;
			int                       hour = 9, minute = 0, weather = -1;
			string                    image;

			bool present() const {
				return start || !image.empty() || std::any_of(text.begin(), text.end(), [](auto& t) {
						   return !t.empty();
					   });
			}
		};
		struct LayerStack {
			WorldSettings           settings{};
			int                     hidden = 0, locked = 0;
			std::vector<WorldLayer> layers{WorldLayer{}};
			int                     active = 0;
			WorldInfo               info{};
		};

		enum class Page {
			Library,
			NewWorld,
			Review,
			ChangeMap,
			Startup,
			Contents,
			Preview,
			Restore
		};

		using PartCounts = std::array<size_t, PartCount>;

		struct WorldSummary {
			std::array<string, 6> rows{};
			WorldSettings         settings;
			int                   layers = 0, visible = 0;
		};

		struct Manager {
			std::shared_ptr<ChangeGuide>  guide;
			Page                          return_page = Page::Library;
			bool                          original = false, whole = false, from_details = false;
			WorldSummary                  result;
			Page                          page = Page::Library;
			string                        new_name;
			fs::path                      source;
			LayerStack                    contents;
			LayerStack                    before;
			LayerStack                    prior;
			std::vector<Edit>             journal, past, future;
			bool                          replace = false, compare = false;
			int                           prior_mask = 0, mask = 0, available = 0, modified = 0, inherited = 0;
			PartCounts                    counts{}, visible{};
		};

		struct Button {
			int x, y, w, h, action;

			bool hit(int a, int b) const {
				return a >= x && b >= y && a < x + w && b < y + h;
			}
		};

		enum Action {
			None,
			Library,
			Pick,
			Erase,
			Undo,
			Redo,
			Save,
			Hide,
			Rotate,
			Prev,
			Next,
			Lower,
			Raise,
			Auto,
			Grid,
			CycleSnap,
			Copy,
			Confirm,
			Cancel,
			Search,
			Clear,
			PageBack,
			PageNext,
			Remove,
			Help,
			Floors,
			SampleTool,
			FloorBook,
			FloorBack,
			FloorNext,
			ShowEggs,
			EggClose,
			EggPrev,
			EggNext,
			EggCreate,
			PauseWorld,
			FloorTab,
			Surface  = 50,
			Group    = 100,
			Choose   = 200,
			RugStyle = 400,
			Piece    = 500,
			Build    = 600,
			Beast,
			StructuralPick,
			RoofToggle,
			RoamToggle,
			EnemyTool,
			FurnishToggle,
			FindSite,
			SelectArea,
			OpenPrefabs,
			SavePrefab,
			CopyGroup,
			MoveGroup,
			PasteGroup,
			TurnGroup,
			DeleteGroup,
			StampGroup,
			NamePrefab,
			PrefabKind,
			PrefabPrev,
			PrefabNext,
			CloseGroup,
			PrefabFirst = 660,
			PrefabLast  = 665,
			BuildTab    = 630,
			BuildChoice = 640,
			PeopleTool  = 1000,
			RolePrev,
			RoleNext,
			HeadPrev,
			HeadNext,
			BodyPrev,
			BodyNext,
			DyePrev,
			DyeNext,
			FacePrev,
			FaceNext,
			Gallery,
			GalleryBack,
			GalleryNext,
			Shuffle,
			Wander,
			TurnPreview,
			WalkPreview,
			ApplyPerson,
			LeavePerson,
			RoutineOpen,
			RoutineBack,
			RoutineAccept,
			RoutineAll,
			RoutineDay,
			Smaller,
			Larger,
			RoutineMap,
			ClearStops,
			UndoStop,
			AddStop,
			PeriodButton = 1065,
			ModeButton   = 1070,
			Suggest      = 1040,
			Field        = 1050,
			Portrait     = 1100,
			Worlds       = 1200,
			LayerName,
			LayerSave,
			RestoreBase,
			WorldPrev,
			WorldNext,
			WorldClose,
			ProjectTools,
			ImportFile,
			ExportFile,
			OpenFolder,
			RecoverWorld,
			StartHere,
			UseStart,
			ClearStart,
			NextWeather,
			CaptureShot,
			RunChecks,
			ProjectBack,
			InfoSave,
			IssuePrev,
			IssueNext,
			ExitSave,
			ExitCancel,
			ExitDiscard,
			IssueFirst = 1230,
			InfoFirst  = 1240,
			Layers    = 1300,
			LayerNew,
			LayerRename,
			LayerCopy,
			LayerUp,
			LayerDown,
			LayerMerge,
			LayerDelete,
			LayerExport,
			LayerUndo,
			LayerRedo,
			LayerPrev,
			LayerNext,
			LayerUse,
			LayerSplit,
			LayerCancel,
			LayerImport,
			LayerCompact,
			LayerTransfer,
			LayerSolo,
			WorldPanels,
			DetailsClose,
			SelectLayer = 1350,
			SeeLayer    = 1360,
			LockLayer   = 1370,
			CreateMenu  = 1400,
			EditMenu,
			OnlineHelp,
			HeightTool,
			HeightUp,
			HeightDown,
			HeightRestore,
			HeightFlatten,
			HeightZero,
			RadiusLess,
			RadiusMore,
			PowerLess,
			PowerMore,
			TextureTool,
			TextureErase,
			TextureChoice,
			ManageStartup = 1500,
			ManageCurrent,
			ManageBack,
			ManageDefault,
			ManageWorlds,
			ManageParts,
			ManageOptions,
			ManageOriginal,
			ManageEditMode = 1510,
			ManagePlayMode = ManageEditMode + 3,
			ManageAll      = ManagePlayMode + 3,
			ManageNone,
			ManagePreview,
			ManageApply,
			ManageRevert,
			ManageReset,
			ManageExport,
			ManageReplace,
			ManageImport,
			ManageSaved,
			ManageLive,
			ManageUnpin,
			ManageNewWorld,
			ManageCreateWorld,
			DetailsExpand,
			DetailsCompact,
			ManageFile    = 1550,
			ManagePart    = 1560,
			ManageGroup   = 1580,
			ManageVisible = 1590,
			ManageLock    = 1600,
			TravelMap     = 1640,
			TravelPick,
			ShowChanges   = 1650,
			ChangesBack,
			ChangesWorld,
			ChangesLocal,
			ChangesPick,
			ChangesTravel,
			ChangesNext,
			ChangesPrev,
			ChangesJump,
			ChangesReturn,
			ChangesDone,
			ChangesBase,
			ChangesSaved,
			ChangesAll,
			ChangesItems,
			ChangesGround,
			ChangesRow = 1680,
			MapLayer   = 1690,
			MapPart    = 1700,
			MapGroup   = 1720,
			EggEdit    = 1730,
			EggMute,
			EggRemove,
			EggApply,
			EggCancel,
			EggNight,
			EggOnce,
			EggReset,
			EggHatched,
			EggBrowse,
			EggType    = 1740,
			EggField   = 1752,
			EggItems   = 1785,
			EggAnimals,
			EggEnemies,
			EggPeople,
			EggSearch,
			EggClear,
			EggPagePrev,
			EggPageNext,
			EggBack,
			EggZoom,
			EggWalk,
			EggChoiceFirst = 1900,
			DragBar        = 1800,
			RollBar    = 1850
		};

		struct EggMarker {
			Game_object_weak object;
			int x, y;
			bool hit() const;
		};

		struct TerrainBrush {
			bool             active = false, drawing = false, sizing = false, connected = false;
			int              radius = 6, strength = 12, mode = HeightUp, direction = 1;
			int              plateau_q = -1, edge = 25;
			int              start_x = 0, start_radius = 0;
			Tile_coord       anchor;
			Terrain::Heights stroke;
			bool             texture = false, eraser = false;
			int              choice = 1, softness = 55;
			Textures         originals;

			bool leveling() const {
				return !texture && (mode == HeightFlatten || mode == HeightZero);
			}
		};

		enum Pane {
			NoPane,
			ToolsPane,
			OptionsPane,
			ItemsPane,
			FloorsPane,
			BuildPane,
			HelpPane,
			CharacterPane,
			EggPane,
			EggLibraryPane,
			WorldPane,
			NewWorldPane,
			LayersPane,
			SidebarPane,
			DetailsPane,
			MapPane,
			TravelPane,
			VisitPane,
			RoutePane,
			PaneCount
		};

		struct PanelLayout {
			struct Frame {
				int  x = 0, y = 0, w = 0, h = 0;
				bool moved = false;
			};

			std::array<Frame, PaneCount> frames{};
			bool                         sidebar_folded = false, details_folded = false;
			Pane                         folded = NoPane, drag = NoPane;
			int                          start_x = 0, start_y = 0, grab_x = 0, grab_y = 0;
			bool                         moved = false, toggle = false;
		};

		struct Assembly {
			Deltas parts;
			int    x0 = c_num_tiles, y0 = c_num_tiles, x1 = -1, y1 = -1;
			string name, category;

			int width() const {
				return x1 - x0 + 1;
			}

			int depth() const {
				return y1 - y0 + 1;
			}

			void include(int x, int y) {
				x0 = std::min(x0, x);
				y0 = std::min(y0, y);
				x1 = std::max(x1, x);
				y1 = std::max(y1, y);
			}
		};
		enum class SelectionMode {
			Off,
			Box,
			Selected,
			Paste,
			Move,
			Name,
			Library
		};

		struct Selection {
			SelectionMode         mode     = SelectionMode::Off;
			bool                  dragging = false;
			Tile_coord            start;
			int                   mx = 0, my = 0, px = 0, py = 0, layer = -1;
			bool                  append = false;
			Assembly              picked, clipboard;
			int                   turns = 0, page = 0, category = 0;
			string                title;
			std::vector<fs::path> files;
			std::vector<Assembly> cards;
		};
		struct Editor {
			Selection                                   group;
			bool                                        tools = false, closing = false, checking = false;
			WorldInfo                                   properties;
			int                                         info_field = -1, issue_page = 0;
			std::vector<std::pair<Tile_coord, string>>  issues;
			Uint64                                      next_recovery = 0;
			string                                      last_recovery;
			PanelLayout                                 panels;
			TerrainBrush                                sculpt;
			Textures                                    base_textures;
			std::map<int, std::unique_ptr<GroundPaint>> painted;
			bool                                        has_paint      = false;
			bool                                        terrain_loaded = false, terrain_broken = false;
			bool                          show_eggs = true;
			bool                                        paused    = false;
			std::vector<EggMarker>        eggs;
			std::vector<Game_object_weak> inspecting;
			size_t egg_index = 0;
			bool                                        placing_egg = false;
			std::optional<EggDraft>                     egg_draft;
			std::vector<Game_object_weak>               muted_eggs;
			std::map<Game_object*, size_t>              egg_rows;

			bool egg_dialog() const {
				return egg_draft.has_value() || !inspecting.empty();
			}
			bool                        routines = false, marking = false, had_daily = false;
			People::Routine             plan;
			People::Activity            marked;
			int                         shift = 0;
			Tile_coord                  mark;
			bool                                        worlds = false, started = false;
			int                         world_page = 0, pending = -1;
			string                      active_world, save_name, world_hint;
			std::vector<fs::path>       world_files;
			std::vector<Edit>           changes;
			LayerStack                  stack;
			Manager                                     manager;
			WorldSummary                                overview;
			PartCounts                                  detail_counts{};
			bool                                        recount_details = true;
			bool                                        browse_parts = false;
			WorldSettings                               saved_settings;
			bool                                        settings_dirty = false;
			fs::path                                    source_path;
			std::vector<LayerStack>     undo_layers, redo_layers;
			int                                         snap           = 1;
			bool                                        painting_items = false;
			std::vector<Tile_coord>                     trail;
			Tile_coord                                  previous_stamp{0, 0, 0};
			std::optional<LayerStack>                   redo_end;
			bool                                        compact_layers = false, sidebar = false, details = false;
			bool                        managing = false, replace_layer_name = false, importing = false;
			int                         layer_page = 0, naming = 0, menu = 0;
			string                      layer_text;
			std::map<Game_object*, int> owners;
			std::map<TileKey, int>      covers;
			std::vector<size_t>         counts;
			std::vector<bool>                           before_solo;

			bool                                        walk_preview = false;
			int                                         preview_dir  = 16;
			bool                                        designer = false, placing = false, gallery = false, replace = false;
			int                                         field = -1, face_page = 0;
			size_t                                      caret = 0;
			Person                                      draft;
			std::vector<int>                            faces;
			std::map<int, std::shared_ptr<SDL_Surface>> portraits;
			string                                      warning;
			bool active = authoring, library = false, typing = false, grid = false, erase = false, automatic = true, help = false;
			bool pinned = false, fine = false, over_ui = false, dirty = false;
			int  layer = -1, width = 0, height = 0, map = -1;
			int  mx = 0, my = 0, px = 0, py = 0, hover = None, category = 0, page = 0, rows = 4;
			int  lift   = 0;
			bool floors = false, painting = false, sampling = false;
			int  pattern = 0;
			Item sample, exact;
			bool floor_book = false;
			bool                builder = false, masonry = false, roam = true, covered = true, window = false, furnished = true;
			int  build_tab = 0, home = -1;
			int  floor_tab = 0, floor_page = 0, rug = 0;
			std::vector<Item>   pieces;
			Tile_coord          corner;
			std::map<int, int>  private_terrain;
			Tile_coord          pos;
			Item                brush;
			Object              selected, transfer;
			Pos                 source;
			string              message, query;
			Uint64              until = 0;
			std::vector<Entry>  catalog;
			std::vector<int>    filtered;
			std::vector<Button> buttons;
			std::vector<Edit>   past, future;
		} ed;

		const Person* person(Game_object* o) {
			return o ? People::get(o->as_actor()) : nullptr;
		}

		bool npc_brush() {
			return ed.placing || person(ed.selected.get());
		}

		bool creature(Game_object* o) {
			return pet(o) || person(o);
		}

		bool editable(Game_object* o) {
			if (o && o->as_terrain()) {
				return o->get_chunk() && ed.masonry && baked_piece(item(o));
			}
			if (!o || !o->get_chunk() || o->as_egg() || o->as_terrain() || o->as_barge() || o->get_owner()) {
				return false;
			}
			if (o->as_actor()) {
				return creature(o) && !o->as_actor()->get_attribute("relit_spawn") && !o->as_actor()->is_dead()
					   && !o->as_actor()->is_in_party();
			}
			return usable(item(o)) || (ed.masonry && structural(o));
		}

		void notice(const string& msg) {
			ed.until   = SDL_GetTicks() + 3300;
			ed.message = msg;
			std::cout << "[editor] " << msg << std::endl;
		}

		// Own one level of the engine pause stack. Window focus, dialogs and
		// combat can pause independently. This is never part of a world file.
		void pause_world(bool on) {
			if (ed.paused == on) {
				return;
			}
			auto* queue = game()->get_tqueue();
			if (on) {
				queue->pause(Game::get_ticks());
			} else {
				queue->resume(Game::get_ticks());
			}
			ed.paused = on;
		}

		void toggle_pause() {
			pause_world(!ed.paused);
			notice(ed.paused ? "World paused   /   Editing stays active" : "World resumed");
		}

		void typing(bool on) {
			if (ed.typing == on) {
				return;
			}
			ed.typing = on;
			auto* win = game()->get_win()->get_screen_window();
			if (on) {
				SDL_StartTextInput(win);
			} else {
				SDL_StopTextInput(win);
			}
		}

		void finish_terrain(bool commit);

		void cancel() {
			ed.painting_items = false;
			ed.trail.clear();
			ed.tools = ed.checking = false;
			ed.info_field          = -1;
			ed.group.mode          = SelectionMode::Off;
			ed.group.picked        = {};
			ed.group.dragging      = false;
			ed.group.cards.clear();
			ed.group.files.clear();
			ed.panels.drag = ed.panels.folded = NoPane;
			finish_terrain(false);
			ed.sculpt.active = false;
			ed.placing_egg   = false;
			ed.egg_draft.reset();
			ed.inspecting.clear();
			ed.eggs.clear();
			ed.managing = ed.importing = ed.browse_parts = false;
			ed.menu = ed.naming = 0;
			ed.worlds           = false;
			ed.manager          = Manager{};
			ed.pending          = -1;
			ed.routines = ed.marking = false;
			ed.designer = ed.placing = ed.gallery = false;
			ed.field                              = -1;
			typing(false);
			ed.library = ed.erase = ed.help = ed.pinned = ed.fine = false;
			ed.brush                                              = {};
			ed.home                                               = -1;
			ed.builder = ed.masonry = ed.window = false;
			ed.floor_book = ed.floors = ed.painting = ed.sampling = false;
			ed.selected.reset();
			ed.transfer.reset();
			ed.automatic = true;
			ed.until     = 0;
		}

		void filter() {
			ed.filtered.clear();
			ed.page       = 0;
			string search = lower(ed.query);
			// Give the first page a mix of common U6 furnishings. The rest of the
			// catalogue shows one of each shape before listing additional frames.
			constexpr Item favorites[] = {
					{ 971,  1},
                    { 873,  0},
                    { 338,  3},
                    { 999,  0},
                    { 890,  1},
                    { 633,  1},
                    { 819,  0},
                    { 804,  0},
                    { 435,  0},
                    { 526,  4},
					{ 642,  6},
                    { 675, 14},
                    { 677,  0},
                    {1023,  3},
                    { 741,  3},
                    {1134,  0},
                    { 803,  0},
                    { 377, 18},
                    { 998,  0},
                    { 991,  1}
            };
			std::vector<bool> seen(std::max(c_max_shapes, art().get_num_shapes()));
			std::vector<int>  variants;
			if (search.empty() && !ed.category) {
				for (auto fav : favorites) {
					auto it = std::find_if(ed.catalog.begin(), ed.catalog.end(), [fav](const Entry& e) {
						return e.id.shape == fav.shape && e.id.frame == fav.frame;
					});
					if (it != ed.catalog.end()) {
						ed.filtered.push_back(int(it - ed.catalog.begin()));
						seen[fav.shape] = true;
					}
				}
			}
			const auto first = ed.filtered.size();
			for (size_t j = 0; j < ed.catalog.size(); ++j) {
				auto& e = ed.catalog[j];
				if ((ed.category && ed.category != e.category) || e.search.find(search) == string::npos) {
					continue;
				}
				if (search.empty() && seen[e.id.shape]) {
					if (std::find(ed.filtered.begin(), ed.filtered.begin() + first, int(j)) == ed.filtered.begin() + first) {
						variants.push_back(int(j));
					}
					continue;
				}
				ed.filtered.push_back(int(j));
				seen[e.id.shape] = true;
			}
			ed.filtered.insert(ed.filtered.end(), variants.begin(), variants.end());
		}

		void prepare_catalog() {
			if (ed.catalog.empty()) {
				for (int s = 150; s < art().get_num_shapes(); ++s) {
					if (Assets::foreign(s)) {
						continue;
					}
					if (!furniture(s)) {
						continue;
					}
					int    count = std::min(32, art().get_num_frames(s));
					string name = label(s), search = lower(name);
					int    cat = group({s, 0}, search);
					for (int f = 0; f < count; ++f) {
						Item i{s, f};
						if (!usable(i)) {
							continue;
						}
						string terms = search + " " + to_string(Assets::id(s)) + ":" + to_string(f);
						if (s == 338) {
							terms += " candle lamp candelabra light";
						}
						if (s == 435) {
							terms += " torch light";
						}
						if (s == 971 || s == 890) {
							terms += " desk workbench";
						}
						if (s == 377) {
							terms += " fruit bread carrot apple";
						}
						if (s == 675) {
							terms += " paper parchment quill ink";
						}
						if (s == 415) {
							terms += " debris dirt";
						}
						ed.catalog.push_back({i, name, terms, cat});
					}
				}
				std::stable_sort(ed.catalog.begin(), ed.catalog.end(), [](const Entry& a, const Entry& b) {
					return a.title < b.title;
				});
				filter();
				std::cout << "[editor] Library " << ed.catalog.size() << " frames" << std::endl;
			}
		}

		void open_library() {
			cancel();
			ed.library = true;
			prepare_catalog();
		}

		int per_page() {
			return 4 * ed.rows;
		}

		int last_page() {
			return std::max(0, int(ed.filtered.size()) - 1) / per_page();
		}

		void cycle(int dir) {
			if (npc_brush()) {
				return;
			}
			if (ed.home >= 0) {
				constexpr int count = std::size(homes);
				ed.home             = (ed.home + count + dir) % count;
				return;
			}
			if (beast(ed.brush.shape)) {
				return;
			}

			if (!ed.brush) {
				return;
			}
			Item      next  = ed.brush;
			const int count = std::min(32, art().get_num_frames(next.shape));
			if (!count) {
				return;
			}
			for (int j = 0; j < count; ++j) {
				next.frame = (next.frame & 32) | (((next.frame & 31) + dir + count) % count);
				if (usable(next) || buildable(next)) {
					ed.brush = next;
					return;
				}
			}
		}

		void rotate() {
			if (!ed.brush) {
				return;
			}
			Item next = ed.brush;
			if (npc_brush()) {
				ed.brush.frame = ((ed.brush.frame & 48) + 16) % 64;
				return;
			}
			if (ed.home >= 0) {
				ed.covered = !ed.covered;
				return;
			}
			if (beast(next.shape)) {
				next.frame = ((next.frame & 48) + 16) % 64;
			} else if (!ed.selected && perpendicular(next.shape) >= 0) {
				next.shape = perpendicular(next.shape);
			} else if (next.shape == 873) {
				next.frame = (next.frame & ~3) | ((next.frame + 1) & 3);
			} else {
				next.frame = next.info().get_rotated_frame(next.frame, 1);
			}
			if (usable(next) || buildable(next)) {
				ed.brush = next;
			} else {
				notice("No other orientation for this item");
			}
		}

		void select(Game_object* obj) {
			if (!editable(obj)) {
				notice(obj ? "Protected world object" : "Click an item or open the library");
				return;
			}
			cancel();
			ed.masonry   = structural(obj);
			ed.selected  = shared_from_obj(obj);
			ed.brush     = item(obj);
			ed.pos       = obj->get_tile();
			ed.source    = {true, ed.pos, ed.brush.frame};
			ed.pinned    = true;
			ed.lift      = ed.pos.tz;
			ed.automatic = false;
		}

		bool live(const Object& obj, const Pos& p) {
			if (obj && creature(obj.get())) {
				return obj->get_chunk() && obj->get_map() == game()->get_map();
			}
			return obj && obj->get_chunk() && obj->get_map() == game()->get_map() && obj->get_tile() == p.tile
				   && (obj->get_framenum() == p.frame || obj->get_info().is_animated());
		}

		void aim() {
			if (ed.pinned || ed.over_ui) {
				return;
			}
			auto* g = game();
			int   z = (ed.floors || ed.sculpt.active) ? 0 : ed.automatic ? g->get_main_actor()->get_lift() : ed.lift;
			if (ed.automatic && ed.brush) {
				auto* under = g->find_object(ed.mx, ed.my);
				if (under && under != ed.selected.get() && !under->as_actor() && !under->as_egg() && !under->get_info().is_door()
					&& under->get_info().is_solid() && under->get_lift() + under->get_info().get_3d_height() <= z + 4) {
					z = under->get_lift() + under->get_info().get_3d_height();
				}
			}
			int x, y;
			g->ground_tile_at(ed.mx, ed.my, x, y, z * 4);
			if (ed.snap > 1
				&& ((ed.brush && !ed.selected) || ed.group.mode == SelectionMode::Paste || ed.group.mode == SelectionMode::Move)) {
				x = x / ed.snap * ed.snap + ed.snap - 1;
				y = y / ed.snap * ed.snap + ed.snap - 1;
			}
			ed.pos = Tile_coord(x, y, z);
		}

		// Test the actual rotated footprint. Exult anchors an object at its southeast tile.
		// Neighbouring anchors can overhang the footprint by up to seven tiles.
		enum class Space {
			free,
			occupied,
			protected_tile,
			outside
		};

		struct Blocker {
			string                    reason;
			std::optional<Tile_coord> tile;

			string describe() const {
				if (!tile) {
					return reason.empty() ? "Move the site into view" : reason;
				}
				return reason + " at " + to_string(tile->tx) + ", " + to_string(tile->ty);
			}
		};

		Space space(
				Item i, Tile_coord t, Game_object* ignore, int width = 0, int depth = 0, int height = 0, int margin = 0,
				Blocker* blocker = nullptr, const std::set<Game_object*>* exclude = nullptr) {
			if (!width) {
				width = i.w();
			}
			if (!depth) {
				depth = i.h();
			}
			if (!height) {
				height = i.height();
			}
			auto* g = game();
			int   x, y;
			g->get_shape_location(t, x, y);
			if (x < -margin || y < -margin || x >= g->get_width() + margin || y >= g->get_height() + margin || t.tz < 0
				|| t.tz > 255) {
				return Space::outside;
			}
			auto* map    = g->get_map();
			Space result = Space::free;
			for (int cy = (t.ty - depth + 1 + c_num_tiles) / 16; cy <= (t.ty + 7 + c_num_tiles) / 16; ++cy) {
				for (int cx = (t.tx - width + 1 + c_num_tiles) / 16; cx <= (t.tx + 7 + c_num_tiles) / 16; ++cx) {
					int u = cx % c_num_chunks, v = cy % c_num_chunks;
					if (!map->is_chunk_read(u, v)) {
						if (u == t.tx / 16 && v == t.ty / 16) {
							return Space::outside;
						}
						continue;
					}
					Object_iterator iter(map->get_chunk(u, v)->get_objects());
					while (auto* o = iter.get_next()) {
						if (o == ignore || (exclude && exclude->count(o))) {
							continue;
						}
						Tile_coord p     = o->get_tile();
						Item       other = item(o);
						int        dx    = FIX_COORD(p.tx - t.tx + width - 1);
						int        dy    = FIX_COORD(p.ty - t.ty + depth - 1);
						if (dx >= width + other.w() - 1 || dy >= depth + other.h() - 1) {
							continue;
						}
						if (p.tz >= t.tz + std::max(1, height) || p.tz + std::max(1, other.height()) <= t.tz) {
							continue;
						}
						if (o->as_actor() || o->as_egg() || o->get_info().is_door()) {
							if (blocker) {
								blocker->tile   = p;
								blocker->reason = o == g->get_main_actor()  ? "Avatar"
												  : o->as_egg()             ? "Trigger egg"
												  : o->get_info().is_door() ? "Door"
																			: label(other.shape);
							}
							return Space::protected_tile;
						}
						if (other.height() && (o->get_info().is_solid() || !o->as_terrain())) {
							if (i.shape == 435 && lower(label(other.shape)) == "wall") {
								continue;
							}
							if (blocker && result == Space::free) {
								*blocker = {label(other.shape), p};
							}
							result = Space::occupied;
						}
					}
				}
			}
			return result;
		}

		// Frames follow the U6 study's world-aligned floor patterns, so
		// adjoining strokes and chunk boundaries never restart a pattern.
		Item floor_tile(int pattern, int x, int y) {
			const int      quadrant = 2 * (x % 2) + y % 2;
			const unsigned seed     = unsigned(x) * 2654435761u ^ unsigned(y) * 2246822519u;
			const unsigned noise    = seed ^ (seed >> 16);
			switch (pattern) {
			case Planks:
				return {17, ((x / 4 + y / 4) % 2) * 16 + y % 4 * 4 + x % 4};
			case Stone:
				return {21, 4 * (x % 8) + y % 4};
			case Marble:
				return {18, quadrant};
			case Lapis:
				return {18, 8 + quadrant};
			case Slate:
				return {24, (x + y) % 2};
			case Pearl:
				return {1, 0};
			case Carpet:
				return {27, 14};
			case Inlay:
				return {27, 12};
			case Dirt: {
				// Use the town grade and avoid grassy edge tiles.
				constexpr int dirt[] = {0, 4, 5, 8, 9, 16, 17, 0, 4, 5, 8, 9, 16, 17, 25, 26};
				return {111, dirt[noise % 16]};
			}
			case Exact:
				return ed.exact;
			case Straw: {
				constexpr int straw[] = {11, 12, 13, 15, 29, 30, 31};
				return {23, straw[noise % 7]};
			}
			default:
				return ed.sample;
			}
		}

		// Only replace passable ground. A terrain slot may instead contain a
		// wall, tree, water tile or other gameplay object.
		bool safe_floor(Item tile) {
			if (!tile || (!Assets::foreign(tile.shape) && tile.shape >= art().get_num_shapes())) {
				return false;
			}
			// Only the extra carpet frames are valid. Keep cave terrain protected.
			const bool dyed_rug
					= tile.shape >= 52 && tile.shape <= 63 && tile.frame >= 16 && tile.frame <= 24 && SDL_getenv("RELIT_RUG_DYES");
			if (!dyed_rug) {
				switch (tile.shape) {
				case 0:
				case 1:
				case 4:
				case 5:
				case 17:
				case 18:
				case 21:
				case 23:
				case 24:
				case 25:
				case 27:
				case 28:
				case 46:    // Rocky grass
				case 47:
				case 110:
				case 111:
				case 149:
					break;
				default:
					if (Assets::foreign(tile.shape) ? Assets::id(tile.shape) >= 150 : (tile.shape < 118 || tile.shape > 148)) {
						return false;
					}
				}
			}
			auto*       f    = tile.sprite();
			const auto& info = tile.info();
			return f && !f->is_rle() && f->get_data() && !info.is_solid() && !info.is_water() && !info.has_contact_effect()
				   && tile.height() == 0 && std::any_of(f->get_data(), f->get_data() + 64, [](unsigned char v) {
						  return v != 0;
					  });
		}

		Item ground(int x, int y, Game_map* override_map = nullptr) {
			auto* map = override_map ? override_map : game()->get_map();
			if (x < 0 || y < 0 || x >= c_num_tiles || y >= c_num_tiles || !map->is_chunk_read(x / 16, y / 16)) {
				return {};
			}
			const auto flat = map->get_chunk(x / 16, y / 16)->get_flat(x % 16, y % 16);
			if (flat.is_invalid()) {
				return {};
			}
			return {flat.get_shapenum(), flat.get_framenum()};
		}

		void sample_floor() {
			auto tile = ground(ed.pos.tx, ed.pos.ty);
			if (!safe_floor(tile)) {
				notice("Choose a walkable ground tile");
				return;
			}
			if (Assets::foreign(tile.shape)) {
				notice("Choose a campaign tile");
				return;
			}
			ed.sample   = tile;
			ed.pattern  = Sample;
			ed.sampling = false;
			notice("Sampled " + label(tile.shape) + "   #" + to_string(tile.shape) + " / " + to_string(tile.frame));
		}

		struct FloorRect {
			int x0, y0, x1, y1;

			bool valid() const {
				return x1 - x0 < 64 && y1 - y0 < 64 && x0 >= 0 && y0 >= 0 && x1 < c_num_tiles && y1 < c_num_tiles;
			}
		};

		FloorRect floor_rect() {
			const auto& a = ed.painting ? ed.corner : ed.pos;
			return {std::min(a.tx, ed.pos.tx), std::min(a.ty, ed.pos.ty), std::max(a.tx, ed.pos.tx), std::max(a.ty, ed.pos.ty)};
		}

		// Each row is a fitted tile family in NW, N, NE / W, fill, E / SW, S, SE order.
		struct Rug {
			const char* name;
			int         shape, frames[9];
		};

		constexpr Rug dyed(const char* name, int slot) {
			return {
					name, slot, {16, 17, 18, 19, 20, 21, 22, 23, 24}
            };
		}

		constexpr Rug rugs[] = {
				{"Gold fringe", 47,    {26, 27, 28, 3, 0, 1, 29, 30, 31}},
				{ "Royal blue", 27,         {0, 1, 2, 3, 14, 4, 5, 6, 7}},
				{     "Russet", 27, {19, 20, 21, 22, 29, 23, 24, 25, 26}},
				{ "Blue braid", 47,          {7, 4, 6, 3, 0, 1, 8, 2, 5}},
				{      "Linen", 47, {13, 14, 15, 16, 21, 17, 18, 19, 20}},
				{ "Woven wool",  0,          {0, 1, 2, 3, 8, 4, 5, 6, 7}},
				dyed("Crimson fringe", 52),
				dyed("Sage fringe", 53),
				dyed("Plum fringe", 54),
				dyed("Pearl fringe", 55),
				dyed("Terracotta fringe", 56),
				dyed("Charcoal fringe", 57),
				dyed("Ruby diamond", 58),
				dyed("Moss diamond", 59),
				dyed("Orchid diamond", 60),
				dyed("Silver diamond", 61),
				dyed("Copper diamond", 62),
				dyed("Onyx diamond", 63)
        };

		Item rug_tile(int style, const FloorRect& a, int x, int y) {
			const auto& rug = rugs[style];
			const int   u   = a.x0 == a.x1 ? 1 : x == a.x0 ? 0 : x == a.x1 ? 2 : 1;
			const int   v   = a.y0 == a.y1 ? 1 : y == a.y0 ? 0 : y == a.y1 ? 2 : 1;
			return {rug.shape, rug.frames[v * 3 + u]};
		}

		Item house_floor(const HousePlan& plan, int dx, int dy, int x, int y) {
			if (ed.furnished) {
				int u = plan.width - 1 - dx, v = plan.depth - 1 - dy;
				// An inset runner between the side rooms or reading tables.
				if (plan.room == Interior::Manor || plan.room == Interior::Library || plan.room == Interior::Lodge) {
					int       mid = plan.width / 2;
					FloorRect runner{mid - 2, plan.room == Interior::Manor ? 7 : 6, mid + 1, plan.depth - 3};
					if (u >= runner.x0 && u <= runner.x1 && v >= runner.y0 && v <= runner.y1) {
						return rug_tile(plan.room == Interior::Manor ? 1 : 2, runner, u, v);
					}
				}
			}
			return floor_tile(plan.floor, x, y);
		}

		Item paint_target(const FloorRect& a, int x, int y) {
			return ed.pattern == Fitted ? rug_tile(ed.rug, a, x, y) : floor_tile(ed.pattern, x, y);
		}

		string floor_name() {
			if (ed.pattern == Fitted) {
				return rugs[ed.rug].name;
			}
			if (ed.pattern == Exact) {
				return "#" + Assets::number(ed.exact.shape) + " / " + to_string(ed.exact.frame);
			}
			return surfaces[ed.pattern];
		}

		constexpr int         tiles_per_page = 32;
		constexpr const char* tabs[]         = {"Carpets", "Trim & tiles", "Wood", "Stone", "Ground", "Rug items"};
		static_assert(FloorTab + std::size(tabs) <= Surface, "Floor tab actions must fit before surface actions");

		int floor_last_page() {
			if (ed.builder && ed.build_tab == Houses) {
				return (std::size(homes) - 1) / 4;
			}
			if (!ed.builder && ed.floor_tab == 0) {
				return SDL_getenv("RELIT_RUG_DYES") ? (std::size(rugs) - 1) / 6 : 0;
			}
			return std::max(0, int(ed.pieces.size()) - 1) / (ed.builder ? 15 : tiles_per_page);
		}

		void show_floor_tab(int tab) {
			ed.floor_tab  = tab;
			ed.floor_page = 0;
			ed.pieces.clear();
			auto add = [&](std::initializer_list<int> shapes) {
				for (int s : shapes) {
					if (s >= art().get_num_shapes()) {
						continue;
					}
					for (int f = 0; f < std::min(32, art().get_num_frames(s)); ++f) {
						const Item id{s, f};
						if (tab == 5 ? usable(id) : safe_floor(id)) {
							ed.pieces.push_back(id);
						}
					}
				}
			};
			switch (tab) {
			case 1:
				add({47, 27, 0});
				if (SDL_getenv("RELIT_RUG_DYES")) {
					add({52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63});
				}
				break;
			case 2:
				add({17});
				break;
			case 3:
				add({18, 21, 24, 1, 5});
				break;
			case 4:
				add({23, 111, 110, 28, 25, 149, 4, 146, 147, 148, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145});
				break;
			case 5:
				add({483, 188, 190, 758, 750, 733, 850, 1129});
				break;
			default:
				break;
			}
		}

		void open_floors() {
			cancel();
			ed.floors = ed.floor_book = true;
			ed.pos.tz                 = 0;
			show_floor_tab(ed.floor_tab);
			std::cout << "[editor] Floor library" << std::endl;
		}

		bool apply_floor(const Edit& change, bool forward) {
			auto*                         map = game()->get_map(change.map);
			std::map<int, Chunk_terrain*> targets;
			std::set<int>                 rebuild;
			int                           needed = 0;
			for (auto& tile : change.tiles) {
				const auto current  = ground(tile.x, tile.y, map);
				const auto expected = forward ? tile.before : tile.after;
				if (current.shape != expected.shape || current.frame != expected.frame) {
					notice("Return to the edited area or check the changed floor");
					return false;
				}
				const int cx = tile.x / 16, cy = tile.y / 16, key = cy * c_num_chunks + cx;
				if (baked_piece(tile.before)) {
					rebuild.insert(key);
				}
				if (!targets.emplace(key, nullptr).second) {
					continue;
				}
				auto it = ed.private_terrain.find(key + change.map * c_num_chunks * c_num_chunks);
				if (it == ed.private_terrain.end() || it->second != map->get_terrain_num(cx, cy)) {
					++needed;
				} else {
					targets[key] = map->get_terrain(it->second);
				}
			}
			if (map->get_num_chunk_terrains() + needed > 32768) {
				notice("No free terrain slots");
				return false;
			}
			for (auto& [key, terrain] : targets) {
				if (terrain) {
					continue;
				}
				const int index = map->duplicate_chunk_terrain(key % c_num_chunks, key / c_num_chunks);
				ed.private_terrain[key + change.map * c_num_chunks * c_num_chunks] = index;
				terrain                                                            = map->get_terrain(index);
			}
			for (auto& tile : change.tiles) {
				const auto id = forward ? tile.after : tile.before;
				targets.at(tile.y / 16 * c_num_chunks + tile.x / 16)
						->set_flat(tile.x % 16, tile.y % 16, ShapeID(id.shape, id.frame));
			}
			for (auto& target : targets) {
				target.second->commit_edits();
				if (rebuild.count(target.first)) {
					map->get_chunk(target.first % c_num_chunks, target.first / c_num_chunks)->set_terrain(target.second);
				}
			}
			map->set_map_modified();
			Game_map::set_chunk_terrains_modified();
			ed.painted.clear();
			Terrain::get().invalidate();
			game()->set_all_dirty();
			ed.dirty = true;
			return true;
		}

		bool empty_container(Game_object* o);
		void remember(Edit change);
		bool can_edit(Game_object* target = nullptr, const Edit* stroke = nullptr);

		bool kit() {
			return ed.home >= 0 || ed.window;
		}

		std::vector<Part> layout() {
			if (ed.home >= 0) {
				return house(ed.home, ed.covered, ed.furnished);
			}
			return {
					{{ed.brush.shape == 438 ? 346 : 359, 0}, Tile_coord(0, 0, 0)},
                    {                              ed.brush, Tile_coord(0, 0, 2)}
            };
		}

		Tile_coord location(const Part& p) {
			return Tile_coord(ed.pos.tx + p.at.tx, ed.pos.ty + p.at.ty, ed.pos.tz + p.at.tz);
		}

		bool dry(int x, int y, int w, int h) {
			for (int ty = y - h + 1; ty <= y; ++ty) {
				for (int tx = x - w + 1; tx <= x; ++tx) {
					const Item tile = ground(tx, ty);
					if (!tile || tile.info().is_water() || tile.info().is_solid() || tile.info().has_contact_effect()
						|| tile.shape == 12) {
						return false;
					}
				}
			}
			return true;
		}

		Space house_site(Tile_coord pos, Blocker* blocker = nullptr) {
			const auto& plan = homes[ed.home];
			if (pos.tz != 0 || game()->get_main_actor()->get_lift() != 0) {
				if (blocker) {
					blocker->reason = "Stand at ground level";
				}
				return Space::outside;
			}
			const int west = pos.tx - plan.width + 1, north = pos.ty - plan.depth + 1;
			if (west < 0 || north < 0 || pos.tx >= c_num_tiles || pos.ty >= c_num_tiles) {
				return Space::outside;
			}
			int left, top;
			game()->get_shape_location(Tile_coord(west, north, 0), left, top);
			// Allow the rear wall slightly above the view, but still check every tile.
			if (left < 0 || top < -6 * c_tilesize) {
				return Space::outside;
			}
			auto state = space(ed.brush, pos, nullptr, plan.width, plan.depth, 6, c_tilesize, blocker);
			if (state != Space::free) {
				return state;
			}
			for (int y = north; y <= pos.ty; ++y) {
				for (int x = west; x <= pos.tx; ++x) {
					const auto tile = ground(x, y);
					if (!safe_floor(tile)) {
						if (blocker) {
							*blocker = {tile ? label(tile.shape) : "Unloaded ground", Tile_coord(x, y, 0)};
						}
						return Space::outside;
					}
				}
			}
			return Space::free;
		}

		Space placement(Blocker* blocker = nullptr) {
			if (ed.home >= 0) {
				auto state = house_site(ed.pos, blocker);
				if (state != Space::free) {
					return state;
				}
				for (auto& part : layout()) {
					if (!buildable(part.id) && !usable(part.id)) {
						if (blocker) {
							blocker->reason = "Missing piece #" + to_string(part.id.shape);
						}
						return Space::outside;
					}
				}
				return Space::free;
			}
			if (ed.window) {
				if (ed.pos.tz > 250) {
					return Space::outside;
				}
				return space(ed.brush, ed.pos, nullptr, ed.brush.w(), ed.brush.h(), 5);
			}
			const Item id = ed.brush;
			if ((npc_brush() || beast(id.shape)) && (ed.pos.tz != 0 || !dry(ed.pos.tx, ed.pos.ty, id.w(), id.h()))) {
				return Space::outside;
			}
			return space(id, ed.pos, ed.selected.get());
		}

		// Search only on request. The preview moves, the world does not.
		void find_site() {
			if (ed.home < 0) {
				return;
			}
			if (game()->get_main_actor()->get_lift() != 0) {
				notice("Stand at ground level");
				return;
			}
			const auto origin   = ed.pos;
			const int  limit    = std::max(game()->get_width(), game()->get_height()) / c_tilesize;
			auto       try_site = [&](int dx, int dy) {
				Tile_coord candidate(origin.tx + dx, origin.ty + dy, 0);
				if (house_site(candidate) != Space::free) {
					return false;
				}
				ed.pos    = candidate;
				ed.pinned = true;
				game()->get_shape_location(candidate, ed.mx, ed.my);
				ed.mx -= 3;
				ed.my -= 3;
				notice("Clear site at " + to_string(candidate.tx) + ", " + to_string(candidate.ty) + "   /   Enter to build");
				return true;
			};
			if (try_site(0, 0)) {
				return;
			}
			for (int r = 1; r <= limit; ++r) {
				for (int i = 0; i < 2 * r; ++i) {
					const int offset = i % 2 ? -(i + 1) / 2 : i / 2;
					if (try_site(r, offset) || try_site(-offset, r) || try_site(-r, -offset) || try_site(offset, -r)) {
						return;
					}
				}
			}
			notice("No clear site in view   /   Move closer to open land");
		}

		Object materialize(Item id, Game_map* where = nullptr) {
			auto* map = where ? where : game()->get_map();
			if (beast(id.shape)) {
				auto o = Monster_actor::create(
						id.shape, Tile_coord(-1, -1, 0), Schedule::wait, enemy(id.shape) ? Actor::evil : Actor::good, false, false);
				o->as_actor()->set_attribute("relit_animal", enemy(id.shape) ? 3 : ed.roam ? 1 : 2);
				return o;
			}
			Object o;
			if (Assets::foreign(id.shape) || (category(id.shape) >= 0 && category(id.shape) != Doors && !shutter(id.shape))) {
				o = map->create_ifix_object(id.shape, id.frame);
			} else {
				o = map->create_ireg_object(id.shape, id.frame);
			}
			o->set_invalid();
			return o;
		}

		bool assemble(const Edit& change, bool install) {
			if (change.map != ed.map) {
				return false;
			}
			for (const auto& part : change.parts) {
				if (install) {
					if (part.obj->get_chunk()
						|| space({part.obj->get_shapenum(), part.pos.frame}, part.pos.tile, nullptr, 0, 0, 0,
								 change.house_plan ? 9 * c_tilesize : 0)
								   != Space::free) {
						return false;
					}
				} else if (!live(part.obj, part.pos)) {
					return false;
				}
			}
			if (!change.tiles.empty() && !apply_floor(change, install)) {
				return false;
			}
			for (auto& part : change.parts) {
				if (install) {
					part.obj->set_frame(part.pos.frame);
					part.obj->move(part.pos.tile, ed.map);
				} else {
					Object hold;
					part.obj->remove_this(&hold);
				}
			}
			Terrain::get().invalidate();
			game()->set_all_dirty();
			ed.dirty = true;
			return true;
		}

		void place_kit() {
			Edit change{};
			change.map = ed.map;
			if (ed.home >= 0) {
				change.house_plan = true;
				const auto& plan  = homes[ed.home];
				for (int y = ed.pos.ty - plan.depth + 1; y <= ed.pos.ty; ++y) {
					for (int x = ed.pos.tx - plan.width + 1; x <= ed.pos.tx; ++x) {
						auto old  = ground(x, y);
						auto tile = house_floor(plan, ed.pos.tx - x, ed.pos.ty - y, x, y);
						if (old.shape != tile.shape || old.frame != tile.frame) {
							change.tiles.push_back({x, y, old, tile});
						}
					}
				}
			}
			for (auto& p : layout()) {
				change.parts.push_back({
						materialize(p.id), {true, location(p), p.id.frame}
                });
			}
			if (!can_edit(nullptr, &change)) {
				return;
			}
			if (!assemble(change, true)) {
				notice("Choose a clear site closer to the centre of the view");
				return;
			}
			std::cout << "[editor] Built " << change.parts.size() << " parts at " << ed.pos.tx << "," << ed.pos.ty << std::endl;
			remember(std::move(change));
			notice(ed.home >= 0 ? "House built   /   Ctrl+Z to undo" : "Window and sill placed");
		}

		void paint_floor() {
			const auto area = floor_rect();
			ed.painting     = false;
			if (ed.sampling) {
				sample_floor();
				return;
			}
			if (!area.valid() || game()->get_main_actor()->get_lift() != 0) {
				notice("Choose ground level and at most 64 x 64 tiles");
				return;
			}
			if (ed.pattern == Fitted && (area.x0 == area.x1 || area.y0 == area.y1)) {
				notice("Drag a carpet at least 2 x 2 tiles");
				return;
			}
			Edit change{};
			change.map = ed.map;
			for (int y = area.y0; y <= area.y1; ++y) {
				for (int x = area.x0; x <= area.x1; ++x) {
					const auto old = ground(x, y), tile = paint_target(area, x, y);
					if (!safe_floor(old) || !safe_floor(tile)) {
						notice("Protected terrain in selection   /   Nothing painted");
						return;
					}
					if (old.shape != tile.shape || old.frame != tile.frame) {
						change.tiles.push_back({x, y, old, tile});
					}
				}
			}
			if (change.tiles.empty()) {
				notice("Already matches");
				return;
			}
			if (!can_edit(nullptr, &change)) {
				return;
			}
			if (!apply_floor(change, true)) {
				return;
			}
			notice(floor_name() + "   /   " + to_string(change.tiles.size())
				   + (change.tiles.size() == 1 ? " tile painted" : " tiles painted"));
			remember(std::move(change));
		}

		void apply(const Edit& change, bool forward) {
			const Pos& to  = forward ? change.after : change.before;
			auto&      obj = change.object;
			// Unlink before changing frame so the old collision and light caches
			// are removed with the original footprint, including across chunk seams.
			if (obj->get_chunk() && creature(obj.get())) {
				// A non-null keep argument would leave this monster in the save list.
				obj->remove_this();
			} else if (obj->get_chunk()) {
				Object keep;
				obj->remove_this(&keep);
			}
			if (to.present) {
				const auto& profile = forward ? change.new_person : change.old_person;
				if (profile) {
					People::assign(obj->as_actor(), *profile);
				}
				if (person(obj.get())) {
					obj->as_actor()->set_unused(false);
				}
				obj->set_frame(to.frame);
				obj->move(to.tile, change.map);
				if (person(obj.get())) {
					People::schedule(obj->as_actor());
				} else if (pet(obj.get())) {
					auto* a = obj->as_actor();
					a->set_schedule_loc(to.tile);
					const int s = obj->get_shapenum();
					a->set_schedule_type(
							enemy(s)                                         ? Schedule::combat
							: a->get_attribute("relit_animal") == 2          ? Schedule::wait
							: (s == 500 || s == 970 || s == 727 || s == 502) ? Schedule::graze
																			 : Schedule::loiter);
				}
			}
			if (category(obj->get_shapenum()) >= 0 && !pet(obj.get())) {
				Terrain::get().invalidate();
			}
			game()->set_all_dirty();
			ed.dirty        = true;
			const auto& pos = to.present ? to : (change.before.present ? change.before : change.after);
			std::cout << "[editor] " << (to.present ? "Set " : "Remove ") << obj->get_shapenum() << ":" << pos.frame << " at "
					  << pos.tile.tx << "," << pos.tile.ty << "," << pos.tile.tz << std::endl;
		}

		void record(Edit change) {
			if (change.before.present && change.after.present && !change.new_person && change.before.tile != change.after.tile) {
				if (auto* p = person(change.object.get())) {
					change.old_person               = std::make_shared<Person>(*p);
					change.new_person               = std::make_shared<Person>(*p);
					change.new_person->routine.home = change.after.tile;
				}
			}
			change.original_quality = change.object->get_quality();
			apply(change, true);
			remember(std::move(change));
		}

		void pin_edit(const Edit& change) {
			auto* map = game()->get_map(change.map);
			auto  pin = [&](const Pos& p) {
				if (p.present) {
					map->set_ifix_modified(p.tile.tx / 16, p.tile.ty / 16);
				}
			};
			pin(change.before);
			pin(change.after);
			for (auto& part : change.parts) {
				pin(part.pos);
			}
		}

		void update_detail_counts(const Edit& change, int sign);

		void remember(Edit change) {
			if (base_id()) {
				update_detail_counts(change, 1);
				if (change.heights.empty() && change.textures.empty()) {
					pin_edit(change);
					ed.changes.push_back(change);
				}
				ed.redo_layers.clear();
				ed.redo_end.reset();
			}
			ed.future.clear();
			ed.past.push_back(std::move(change));
			if (ed.past.size() > 128) {
				ed.past.erase(ed.past.begin());
			}
		}

#include "texturebrush.inc"
#include "heightbrush.inc"

		LayerStack snapshot(size_t omit);

		void history(bool redo) {
			if (!ed.floors && !ed.sculpt.active && !ed.worlds) {
				cancel();
			}
			ed.painting = ed.sampling = false;
			auto& from                = redo ? ed.future : ed.past;
			if (from.empty()) {
				notice(redo ? "Nothing to redo" : "Nothing to undo");
				return;
			}
			if (!redo && base_id() && ed.future.empty() && !ed.undo_layers.empty()) {
				ed.redo_end = snapshot(0);
			}
			auto& c = from.back();
			if (!c.textures.empty()) {
				swap_textures(c.textures);
				ed.dirty = true;
			} else if (!c.heights.empty()) {
				accumulate_heights(active_heights(), c.heights, redo ? 1 : -1);
				Terrain::get().adjust(c.heights, redo ? 1 : -1);
				game()->set_all_dirty();
				ed.dirty = true;
			} else if (!c.parts.empty()) {
				if (!redo && std::any_of(c.parts.begin(), c.parts.end(), [](const Installed& part) {
						return part.obj && !empty_container(part.obj.get());
					})) {
					notice("Empty the building's containers before undoing");
					return;
				}
				if (!assemble(c, redo)) {
					notice("Check the building site or return to it");
					return;
				}
			} else if (!c.tiles.empty()) {
				if (!apply_floor(c, redo)) {
					return;
				}
			} else {
				const Pos& here = redo ? c.before : c.after;
				const Pos& dest = redo ? c.after : c.before;
				if (c.map != ed.map || (here.present ? !live(c.object, here) : c.object->get_chunk() != nullptr)) {
					notice("Item changed or left the loaded area");
					return;
				}
				if (!dest.present && !empty_container(c.object.get())) {
					notice("Empty this container before removing it");
					return;
				}
				if (dest.present) {
					auto state = space({c.object->get_shapenum(), dest.frame}, dest.tile, c.object.get());
					if (state == Space::outside || state == Space::protected_tile
						|| (state == Space::occupied && creature(c.object.get()))) {
						notice("Return to the location and clear the tile");
						return;
					}
				}
				apply(c, redo);
			}
			if (base_id() && c.heights.empty() && c.textures.empty()) {
				if (redo) {
					ed.changes.push_back(c);
				} else {
					ed.changes.pop_back();
				}
			}
			update_detail_counts(c, redo ? 1 : -1);
			(redo ? ed.past : ed.future).push_back(std::move(from.back()));
			from.pop_back();
			notice(redo ? "Redone" : "Undone");
		}

		// Original walls can be the tile itself. Record the tile rather than its
		// short-lived terrain object, which is rebuilt when the chunk changes.
		bool replace_baked(Game_object* o, bool move) {
			const auto t      = o->get_tile();
			const auto source = ground(t.tx, t.ty);
			if (source.shape != o->get_shapenum() || source.frame != o->get_framenum() || !baked_piece(source)) {
				notice("The original tile changed");
				return false;
			}
			Item floor;
			for (auto offset : {Tile_coord(0, 1, 0), Tile_coord(1, 0, 0), Tile_coord(0, -1, 0), Tile_coord(-1, 0, 0)}) {
				auto adjacent = ground(t.tx + offset.tx, t.ty + offset.ty);
				if (safe_floor(adjacent)) {
					floor = adjacent;
					break;
				}
			}
			if (!floor) {
				notice("No adjacent floor to fill this tile");
				return false;
			}
			Edit change{};
			change.map = ed.map;
			change.tiles.push_back({t.tx, t.ty, source, floor});
			if (move) {
				change.parts.push_back({
						materialize(ed.brush), {true, ed.pos, ed.brush.frame}
                });
			}
			if (!can_edit(nullptr, &change)) {
				return false;
			}
			if (!assemble(change, true)) {
				notice("Choose a clear destination");
				return false;
			}
			remember(std::move(change));
			return true;
		}

		void remove_item(Game_object* o) {
			if (!can_edit(o)) {
				return;
			}
			if (!editable(o)) {
				notice("Select a furnishing to remove");
				return;
			}
			if (o->as_container() && !o->as_container()->get_objects().is_empty()) {
				notice("Empty this container before removing it");
				return;
			}
			bool   masonry = ed.masonry;
			bool   repeat  = ed.erase;
			string name    = person(o) ? person(o)->name : label(o->get_shapenum());
			if (o->as_terrain()) {
				if (!replace_baked(o, false)) {
					return;
				}
			} else {
				record({
						shared_from_obj(o), ed.map, {true, o->get_tile(), o->get_framenum()},
                          {}
                });
			}
			cancel();
			ed.masonry = masonry;
			ed.erase   = repeat;
			notice(name + " removed   /   Ctrl+Z to undo");
		}

		void commit(bool force) {
			if (!can_edit(ed.selected.get())) {
				return;
			}
			if (!ed.brush) {
				return;
			}
			if (ed.selected && !live(ed.selected, ed.source)) {
				cancel();
				notice("Selection changed");
				return;
			}
			Blocker blocker;
			auto    state = placement(ed.home >= 0 ? &blocker : nullptr);
			if (ed.home >= 0 && state != Space::free) {
				notice(blocker.describe() + "   /   S finds a clear site");
				return;
			}
			if (state == Space::outside) {
				notice("Choose a visible, suitable tile");
				return;
			}
			if (state == Space::protected_tile) {
				notice("Blocked by an actor, door or trigger");
				return;
			}
			if (state == Space::occupied && (kit() || npc_brush() || beast(ed.brush.shape))) {
				notice("Choose a clear site");
				return;
			}
			if (state == Space::occupied && !force) {
				notice("Occupied   /   Ctrl+Enter to overlap");
				return;
			}
			if (kit()) {
				place_kit();
				return;
			}
			if (ed.placing) {
				ed.draft.routine.home = ed.pos;
				auto actor            = People::create(ed.draft);
				record({
						actor, ed.map, {},
                          {true, ed.pos, ed.brush.frame}
                });
				cancel();
				notice(ed.draft.name + " placed   /   Pick and press N to edit");
				return;
			}
			if (ed.selected && ed.selected->as_terrain()) {
				if (replace_baked(ed.selected.get(), true)) {
					cancel();
					ed.masonry = true;
					notice("Building part moved");
				}
				return;
			}
			Object o      = ed.selected;
			bool   moving = bool(o);
			if (!o) {
				o = materialize(ed.brush);
				if (ed.brush.info().has_quantity()) {
					o->set_quality(1);
				}
				if (ed.brush.shape == 338) {
					o->set_quality(8);
				}
			}
			record({
					o, ed.map, moving ? ed.source : Pos{},
                          {true, ed.pos, ed.brush.frame}
            });
			string name = person(o.get()) ? person(o.get())->name : label(ed.brush.shape);
			if (moving) {
				bool structural_mode = ed.masonry;
				cancel();
				ed.masonry = structural_mode;
			}
			notice(name + (moving ? " moved" : " placed"));
		}

		// A project is a private working copy. Publish only complete, immutable
		// versions. The next editor and play launch both start from the last one.
		void save_world() {
			if (ed.painting) {
				notice("Finish the floor selection before saving");
				return;
			}
			try {
				const fs::path root   = fs::canonical(project());
				const auto     work   = root / "work";
				auto           inside = [&](const char* alias, const char* dir) {
					auto path = fs::canonical(get_system_path(alias)).lexically_relative(work / dir);
					return !path.empty() && *path.begin() != "..";
				};
				if (!inside("<PATCH>", "mods") || !inside("<GAMEDAT>", "save")) {
					notice("Save refused outside the editor project");
					return;
				}
				if (ed.selected && (ed.brush.frame != ed.source.frame || ed.pos != ed.source.tile)) {
					notice("Apply the move with Enter, or cancel with Esc");
					return;
				}
				const auto now = std::time(nullptr);
				char       date[40];
				std::strftime(date, sizeof date, "%Y-%m-%d_%H-%M-%S", std::localtime(&now));
				fs::create_directories(root / "exports");
				string name = date;
				for (int n = 2; fs::exists(root / "exports" / name); ++n) {
					name = string(date) + "_" + to_string(n);
				}
				const auto tmp = root / ("saving-" + name);
				if (!fs::create_directory(tmp)) {
					throw std::runtime_error("Staging folder exists");
				}
				game()->write_map();
				if (fs::file_size(get_system_path(PATCH_INITGAME)) < 1024) {
					throw std::runtime_error("Incomplete initgame");
				}
				fs::copy(work, tmp, fs::copy_options::recursive | fs::copy_options::copy_symlinks);
				const auto patch = tmp / fs::canonical(get_system_path("<PATCH>")).lexically_relative(work);
				People::save(patch);
				save_workshop_terrain(patch);
				const auto published = root / "exports" / name;
				// Avoid leaving a published configuration pointing at the next
				// editor session. The play launcher redirects it to a private copy.
				const auto    cfg = tmp / "exult.cfg";
				std::ifstream in;
				in.exceptions(std::ios::failbit | std::ios::badbit);
				in.open(cfg);
				std::ostringstream contents;
				contents << in.rdbuf();
				in.close();
				auto         text    = contents.str();
				const string oldpath = work.string() + "/", newpath = published.string() + "/";
				for (auto pos = text.find(oldpath); pos != string::npos; pos = text.find(oldpath, pos + newpath.size())) {
					text.replace(pos, oldpath.size(), newpath);
				}
				std::ofstream out;
				out.exceptions(std::ios::failbit | std::ios::badbit);
				out.open(cfg);
				out << text;
				out.close();
				fs::rename(tmp, published);
				out.open(root / "CURRENT.new");
				out << name << '\n';
				out.close();
				fs::rename(root / "CURRENT.new", root / "CURRENT");
				ed.dirty = false;
				notice("World saved   /   " + name);
			} catch (const std::exception& e) {
				std::cerr << "[editor] " << e.what() << std::endl;
				notice("Save failed. Previous export retained.");
			}
		}

		int button(int x, int y) {
			for (auto i = ed.buttons.rbegin(); i != ed.buttons.rend(); ++i) {
				if (i->hit(x, y)) {
					return i->action;
				}
			}
			return -1;
		}

		void brush_for(Item id) {
			cancel();
			ed.brush = id;
			auto t   = game()->get_main_actor()->get_tile();
			ed.pos   = Tile_coord(FIX_COORD(t.tx + 4), t.ty, t.tz);
			game()->get_shape_location(ed.pos, ed.mx, ed.my);
			ed.mx -= 3;
			ed.my -= 3;
			ed.pinned = true;
		}

		void choose(int index) {
			int n = ed.page * per_page() + index;
			if (n < 0 || n >= int(ed.filtered.size())) {
				return;
			}
			brush_for(ed.catalog[ed.filtered[n]].id);
		}

		void lift(int delta) {
			if (ed.home >= 0 || npc_brush() || beast(ed.brush.shape)) {
				return;
			}
			ed.automatic = false;
			ed.lift      = std::clamp(ed.pos.tz + delta, 0, 255);
			ed.pos.tz    = ed.lift;
			ed.pinned    = true;
		}

		constexpr int build_page_size = 15;
		static_assert(CloseGroup < BuildTab && BuildTab + std::size(sections) <= BuildChoice);
		static_assert(BuildChoice + build_page_size <= PrefabFirst);

		void show_build_tab(int tab) {
			ed.build_tab  = tab;
			ed.floor_page = 0;
			ed.pieces.clear();
			auto add = [](Item i) {
				if (buildable(i)) {
					ed.pieces.push_back(i);
				}
			};
			if (tab == Enemies) {
				for (int s : enemies) {
					add({s, 0});
				}
			} else if (tab == Animals) {
				for (int s : animals) {
					add({s, 0});
				}
			} else if (tab != Houses) {
				// Show one of each component first, then its colour and material variants.
				for (int f = 0; f < 32; ++f) {
					for (int s = 150; s < art().get_num_shapes(); ++s) {
						if (category(s) != tab || f >= art().get_num_frames(s)) {
							continue;
						}
						if ((s == 425 && f > 4) || (s == 497 && f != 9) || (s == 438 && f > 5) || (s == 732 && f > 5)) {
							continue;
						}
						add({s, f});
					}
				}
			}
		}

		void open_build(int tab) {
			cancel();
			ed.builder = ed.floor_book = true;
			show_build_tab(tab);
			std::cout << "[editor] " << sections[tab] << " library" << std::endl;
		}

		void build_choice(int index) {
			if (ed.build_tab == Houses) {
				index += ed.floor_page * 4;
				if (index < 0 || index >= int(std::size(homes))) {
					return;
				}
				brush_for({253, 0});
				ed.home = index;
				ed.lift = 0;
			} else {
				int n = ed.floor_page * build_page_size + index;
				if (n < 0 || n >= int(ed.pieces.size())) {
					return;
				}
				const Item part = ed.pieces[n];
				brush_for(part);
				ed.window = (part.shape == 438 || part.shape == 732);
				ed.lift   = category(part.shape) == Roofs ? 5 : shutter(part.shape) ? 2 : 0;
			}
			ed.pos.tz    = ed.lift;
			ed.automatic = false;
			ed.masonry   = ed.build_tab != Animals && ed.build_tab != Enemies;
		}

		constexpr int face_count = 28, fields = 11;

		int part_index(int shape) {
			for (int i = 0; i < int(std::size(People::parts)); i++) {
				if (People::parts[i].shape == shape) {
					return i;
				}
			}
			return 0;
		}

		string& input(int n) {
			auto& p = ed.draft;
			if (n == 0) {
				return p.name;
			}
			if (n == 1) {
				return p.greeting;
			}
			if (n == 2) {
				return p.job;
			}
			auto& t = p.topics[(n - 3) / 2];
			return n % 2 ? t.subject : t.reply;
		}

		void focus(int n) {
			ed.field   = n;
			ed.replace = n >= 0;
			ed.caret   = n >= 0 ? input(n).size() : 0;
			typing(n >= 0);
		}

		void insert_text(const string& s) {
			if (ed.field < 0) {
				return;
			}
			auto&  v     = input(ed.field);
			size_t limit = !ed.field ? 15 : ed.field >= 3 && ed.field % 2 ? 16 : 150;
			for (unsigned char c : s) {
				if (c >= 32 && c < 127) {
					if (ed.replace) {
						v.clear();
						ed.caret   = 0;
						ed.replace = false;
					}
					if (v.size() < limit) {
						v.insert(ed.caret++, 1, char(c));
						ed.warning.clear();
					} else {
						ed.warning = "This field holds " + to_string(limit) + " characters";
					}
				}
			}
		}

		People::Activity& current_activity() {
			return ed.plan.slots[ed.shift];
		}

		void routine_action(int a) {
			ed.warning.clear();
			auto& act = current_activity();
			if (a >= ModeButton && a < ModeButton + 8) {
				int mode = a - ModeButton;
				if (mode != act.mode) {
					if (mode > People::Local || act.mode > People::Local) {
						act.points.clear();
					}
					act.mode = mode;
				}
			} else if (a >= PeriodButton && a < PeriodButton + 4) {
				ed.shift = a - PeriodButton;
			} else {
				switch (a) {
				case RoutineBack:
					if (ed.marking) {
						ed.marking = false;
					} else {
						ed.routines = false;
					}
					break;
				case RoutineAccept:
					if (ed.marking) {
						ed.warning = People::check_activity(ed.marked);
						if (ed.warning.empty()) {
							act        = ed.marked;
							ed.marking = false;
						}
					} else {
						for (int i = 0; i < (ed.plan.daily ? 4 : 1); ++i) {
							ed.warning = People::check_activity(ed.plan.slots[i]);
							if (!ed.warning.empty()) {
								ed.shift = i;
								return;
							}
						}
						ed.draft.routine = ed.plan;
						ed.routines      = false;
					}
					break;
				case RoutineAll:
					ed.plan.daily = false;
					ed.shift      = 0;
					break;
				case RoutineDay:
					if (!ed.plan.daily && !ed.had_daily) {
						for (int i = 1; i < 4; i++) {
							ed.plan.slots[i] = ed.plan.slots[0];
						}
						ed.had_daily = true;
					}
					ed.plan.daily = true;
					break;
				case Smaller:
					act.radius = std::max(3, act.radius - 1);
					break;
				case Larger:
					act.radius = std::min(5, act.radius + 1);
					break;
				case RoutineMap:
					ed.marked  = act;
					ed.marking = true;
					ed.mark    = game()->get_main_actor()->get_tile();
					ed.mark.tz = 0;
					break;
				case ClearStops:
					(ed.marking ? ed.marked : act).points.clear();
					break;
				case UndoStop:
					if (!ed.marked.points.empty()) {
						ed.marked.points.pop_back();
					}
					break;
				case AddStop: {
					auto& pts  = ed.marked.points;
					auto  t    = ed.mark;
					int   mode = ed.marked.mode;
					if (!ground(t.tx, t.ty)) {
						ed.warning = "Choose a loaded tile";
						break;
					}
					if (mode == People::Indoor && !People::roofed(t)) {
						ed.warning = "Choose a tile under a roof";
						break;
					}
					if (mode <= People::Local || (mode == People::Garden && pts.size() == 2)) {
						pts.clear();
					}
					if (pts.size() >= People::max_stops) {
						ed.warning = "Maximum of 12 stops";
						break;
					}
					if (!pts.empty() && pts.back() == t) {
						ed.warning = "Choose another tile";
						break;
					}
					if (mode == People::Garden && !pts.empty()
						&& (pts[0].distance(t) > 63 || pts[0].tx == t.tx || pts[0].ty == t.ty)) {
						ed.warning = "Choose the opposite corner within 64 tiles";
						break;
					}
					pts.push_back(t);
					break;
				}
				}
			}
		}

		void routine_key(const SDL_KeyboardEvent& k) {
			if (k.key == SDLK_ESCAPE) {
				routine_action(RoutineBack);
			} else if (k.key == SDLK_RETURN && !k.repeat) {
				routine_action(RoutineAccept);
			} else if (ed.marking) {
				switch (k.key) {
				case SDLK_BACKSPACE:
					routine_action(UndoStop);
					break;
				case SDLK_SPACE:
					if (!k.repeat) {
						routine_action(AddStop);
					}
					break;
				case SDLK_LEFT:
					ed.mark.tx = FIX_COORD(ed.mark.tx - 1);
					break;
				case SDLK_RIGHT:
					ed.mark.tx = FIX_COORD(ed.mark.tx + 1);
					break;
				case SDLK_UP:
					ed.mark.ty = FIX_COORD(ed.mark.ty - 1);
					break;
				case SDLK_DOWN:
					ed.mark.ty = FIX_COORD(ed.mark.ty + 1);
					break;
				}
			}
		}

		void person_action(int a) {
			if (ed.routines) {
				routine_action(a);
				return;
			}
			auto& p = ed.draft;
			if (a == PeopleTool) {
				if (auto* saved = person(ed.selected.get())) {
					p = *saved;
				} else if (!ed.placing) {
					cancel();
					p = People::preset(0);
				}
				focus(-1);
				ed.designer     = true;
				ed.walk_preview = false;
				ed.preview_dir  = npc_brush() ? ed.brush.frame & 48 : 16;
				ed.gallery      = false;
				ed.warning.clear();
				if (ed.faces.empty() && host() == "Black Gate") {
					auto& file = Shape_manager::get_instance()->get_file(SF_FACES_VGA);
					for (int i = 1; i < file.get_num_shapes(); ++i) {
						auto* f = file.get_shape(i, 0);
						if (f && !f->is_empty() && f->get_width() <= 72 && f->get_height() <= 80) {
							ed.faces.push_back(i);
						}
					}
				}
				if (ed.faces.empty()) {
					const fs::path  dir = fs::path(get_system_path("<PATCH>")) / "portraits";
					std::error_code ec;
					for (auto& entry : fs::directory_iterator(dir, ec)) {
						string file = entry.path().filename().string();
						int    id   = SDL_atoi(file.c_str());
						if (id > 0 && id < 4096 && file == to_string(id) + "-0.png") {
							ed.faces.push_back(id);
						}
					}
					std::sort(ed.faces.begin(), ed.faces.end());
				}
				std::cout << "[editor] NPC generator   /   " << ed.faces.size() << " portraits" << std::endl;
				return;
			}
			if (a >= Field && a < Field + fields) {
				focus(a - Field);
				return;
			}
			focus(-1);
			ed.warning.clear();
			int nf = ed.faces.size(), np = std::size(People::parts), nr = std::size(People::roles), nd = std::size(People::dyes);
			int face = std::find(ed.faces.begin(), ed.faces.end(), p.face) - ed.faces.begin();
			if (a >= Portrait) {
				int i = ed.face_page * face_count + a - Portrait;
				if (i < nf) {
					p.face = ed.faces[i];
				}
				ed.gallery = false;
				return;
			}
			if (a >= Suggest && a < Suggest + 4) {
				auto& t = p.topics[a - Suggest];
				if (t.subject.empty()) {
					ed.warning = "Type a subject first";
					focus(3 + 2 * (a - Suggest));
				} else {
					t.reply = People::suggest(p, t.subject);
				}
				return;
			}
			switch (a) {
			case RolePrev:
			case RoleNext: {
				auto old  = People::preset(p.role);
				auto next = People::preset((p.role + nr + (a == RoleNext ? 1 : -1)) % nr);
				if (!ed.selected) {
					if (p.name == old.name) {
						p.name = next.name;
					}
					if (p.head == old.head) {
						p.head = next.head;
					}
					if (p.body == old.body) {
						p.body = next.body;
					}
					if (p.dye == old.dye) {
						p.dye = next.dye;
					}
					if (p.face == old.face) {
						p.face = next.face;
					}
				}
				if (p.greeting == old.greeting) {
					p.greeting = next.greeting;
				}
				if (p.job == old.job) {
					p.job = next.job;
				}
				for (size_t i = 0; i < p.topics.size(); ++i) {
					if (p.topics[i].subject == old.topics[i].subject && p.topics[i].reply == old.topics[i].reply) {
						p.topics[i] = next.topics[i];
					}
				}
				p.role = next.role;
				break;
			}
			case HeadPrev:
			case HeadNext:
				p.head = People::parts[(part_index(p.head) + np + (a == HeadNext ? 1 : -1)) % np].shape;
				break;
			case BodyPrev:
			case BodyNext:
				p.body = People::parts[(part_index(p.body) + np + (a == BodyNext ? 1 : -1)) % np].shape;
				break;
			case DyePrev:
			case DyeNext:
				p.dye = (p.dye + nd + (a == DyeNext ? 1 : -1)) % nd;
				break;
			case FacePrev:
			case FaceNext:
				if (nf) {
					p.face = ed.faces[(face + nf + (a == FaceNext ? 1 : -1)) % nf];
				}
				break;
			case Gallery:
				ed.gallery   = !ed.gallery;
				ed.face_page = face < nf ? face / face_count : 0;
				break;
			case GalleryBack:
				ed.face_page = std::max(0, ed.face_page - 1);
				break;
			case GalleryNext:
				ed.face_page = std::min(ed.face_page + 1, std::max(0, (nf - 1) / face_count));
				break;
			case TurnPreview:
				ed.preview_dir = (ed.preview_dir + 16) % 64;
				break;
			case WalkPreview:
				ed.walk_preview = !ed.walk_preview;
				break;
			case Wander:
				if (!p.routine.custom()) {
					p.routine.slots[0].mode = p.routine.moving() ? People::Stationary : People::Nearby;
					break;
				}
				[[fallthrough]];
			case RoutineOpen:
				ed.gallery   = false;
				ed.plan      = p.routine;
				ed.had_daily = ed.plan.daily;
				ed.routines  = true;
				ed.shift     = ed.plan.daily ? People::period(game()->get_clock()->get_hour()) : 0;
				break;
			case Shuffle: {
				constexpr static const char* names[] = {"Gareth", "Linnet", "Hugh", "Brynn", "Mara", "Orin",  "Tessa", "Rowan",
														"Finlay", "Hester", "Will", "Della", "Owen", "Sable", "Hazel", "Ivor"};
				p.name                               = names[SDL_rand(std::size(names))];
				p.head                               = People::parts[SDL_rand(np)].shape;
				p.body                               = People::parts[SDL_rand(np)].shape;
				p.dye                                = SDL_rand(nd);
				if (nf) {
					p.face = ed.faces[SDL_rand(nf)];
				}
				break;
			}
			case ApplyPerson: {
				if (!can_edit(ed.selected.get())) {
					ed.warning = ed.message;
					return;
				}
				for (int i = 0; i < fields; i++) {
					auto& v = input(i);
					v.erase(0, v.find_first_not_of(' '));
					v.erase(v.find_last_not_of(' ') + 1);
				}
				for (auto& t : p.topics) {
					if (!t.subject.empty() && t.reply.empty()) {
						t.reply = People::suggest(p, t.subject);
					}
				}
				ed.warning = People::validate(p);
				if (!ed.warning.empty()) {
					return;
				}
				if (auto* before = person(ed.selected.get())) {
					Pos was{true, ed.selected->get_tile(), ed.selected->get_framenum()};
					if (!live(ed.selected, was)) {
						cancel();
						return;
					}
					Edit edit{
							ed.selected, ed.map, was, {true, was.tile, ed.preview_dir}
                    };
					edit.old_person = std::make_shared<Person>(*before);
					edit.new_person = std::make_shared<Person>(p);
					record(std::move(edit));
					cancel();
					notice(p.name + " updated");
				} else {
					int frame = ed.preview_dir;
					brush_for({p.body, frame});
					ed.placing = true;
					ed.lift = ed.pos.tz = 0;
					ed.automatic        = false;
					notice("Choose a clear tile for " + p.name + "    /    R turns");
				}
				break;
			}
			case LeavePerson:
				cancel();
				break;
			}
		}

		void person_key(const SDL_KeyboardEvent& k) {
			if (ed.routines) {
				routine_key(k);
				return;
			}
			const bool ctrl = k.mod & SDL_KMOD_CTRL;
			if (k.key == SDLK_ESCAPE) {
				if (ed.gallery) {
					person_action(Gallery);
				} else if (ed.field >= 0) {
					focus(-1);
				} else {
					cancel();
				}
				return;
			}
			if (ed.gallery) {
				if (k.key == SDLK_LEFT || k.key == SDLK_RIGHT) {
					person_action(k.key == SDLK_LEFT ? GalleryBack : GalleryNext);
				}
				return;
			}
			if (k.key == SDLK_TAB) {
				focus(ed.field < 0 ? 0 : (ed.field + fields + ((k.mod & SDL_KMOD_SHIFT) ? -1 : 1)) % fields);
				return;
			}
			if (k.key == SDLK_RETURN || k.key == SDLK_KP_ENTER) {
				if (!k.repeat) {
					if (ed.field >= 0 && !ctrl) {
						focus(-1);
					} else {
						person_action(ApplyPerson);
					}
				}
				return;
			}
			if (ed.field < 0) {
				return;
			}
			auto& v = input(ed.field);
			if (ctrl && k.key == SDLK_A) {
				focus(ed.field);
				return;
			}
			if (ctrl && k.key == SDLK_V) {
				auto* s = SDL_GetClipboardText();
				if (s) {
					insert_text(s);
				}
				SDL_free(s);
				return;
			}
			if (ctrl && k.key == SDLK_C) {
				SDL_SetClipboardText(v.c_str());
				return;
			}
			switch (k.key) {
			case SDLK_DELETE:
			case SDLK_BACKSPACE:
				if (ed.replace) {
					v.clear();
					ed.caret = 0;
				} else if (k.key == SDLK_BACKSPACE) {
					if (ed.caret) {
						v.erase(--ed.caret, 1);
					}
				} else {
					v.erase(ed.caret, 1);
				}
				break;
			case SDLK_LEFT:
				if (ed.replace) {
					ed.caret = 0;
				} else if (ed.caret) {
					--ed.caret;
				}
				break;
			case SDLK_RIGHT:
				ed.caret = std::min(v.size(), ed.caret + 1);
				break;
			case SDLK_HOME:
				ed.caret = 0;
				break;
			case SDLK_END:
				ed.caret = v.size();
				break;
			default:
				return;
			}
			ed.replace = false;
		}

#include "worldlayers.inc"

// Uses ChangeGuide from the world manager.
#include "editorwindows.inc"
#include "prefabs.inc"

		void sample_item() {
			auto* o = game()->find_object(ed.mx, ed.my);
			if (!o || (o->as_terrain() && !baked_piece(item(o)))) {
				auto p = ed.pos;
				open_floors();
				ed.floor_book = false;
				ed.pos        = p;
				ed.pos.tz     = 0;
				sample_floor();
				return;
			}
			auto id = item(o);
			if (beast(id.shape)) {
				id.frame &= 48;
			}
			if (o->as_egg() || o->as_barge() || (o->as_actor() && !beast(id.shape)) || Assets::foreign(id.shape)
				|| !(usable(id) || buildable(id))) {
				notice("Choose a library item, creature or floor");
				return;
			}
			auto p = o->get_tile();
			brush_for(id);
			ed.masonry   = buildable(id) && !beast(id.shape);
			ed.automatic = category(id.shape) < 0;
			ed.pos       = p;
			ed.lift      = p.tz;
			notice("Sampled " + label(id.shape) + "   /   Choose a new position");
		}

		bool repeatable() {
			return ed.brush && !ed.selected && !kit() && !npc_brush() && !beast(ed.brush.shape);
		}

		void extend_stroke() {
			if (!ed.painting_items || ed.over_ui) {
				return;
			}
			const auto start = ed.previous_stamp, end = ed.pos;
			ed.previous_stamp = end;
			const int dx = end.tx - start.tx, dy = end.ty - start.ty;
			const int steps = std::max(std::abs(dx), std::abs(dy)) / ed.snap;
			if (steps > 128) {
				return;
			}
			const auto id = ed.brush;
			for (int i = steps ? 1 : 0; i <= steps && ed.trail.size() < 512; ++i) {
				auto p = end;
				if (i < steps) {
					p.tx = start.tx + ed.snap * std::lround(double(dx) * i / (steps * ed.snap));
					p.ty = start.ty + ed.snap * std::lround(double(dy) * i / (steps * ed.snap));
				}
				if (std::any_of(ed.trail.begin(), ed.trail.end(), [&](Tile_coord q) {
						return std::abs(q.tx - p.tx) < id.w() && std::abs(q.ty - p.ty) < id.h();
					})) {
					continue;
				}
				if (space(id, p, nullptr) == Space::free) {
					ed.trail.push_back(p);
				}
			}
		}

		void end_stroke() {
			ed.painting_items = false;
			Edit change{};
			change.map = ed.map;
			for (auto p : ed.trail) {
				auto obj = materialize(ed.brush);
				if (ed.brush.info().has_quantity()) {
					obj->set_quality(1);
				}
				if (ed.brush.shape == 338) {
					obj->set_quality(8);
				}
				change.parts.push_back({
						obj, {true, p, ed.brush.frame}
                });
			}
			ed.trail.clear();
			if (change.parts.empty()) {
				notice("No clear tiles");
				return;
			}
			if (!can_edit(nullptr, &change)) {
				return;
			}
			if (!assemble(change, true)) {
				notice("Site changed. Try again");
				return;
			}
			notice("Painted " + to_string(change.parts.size()) + " items   /   Ctrl+Z to undo");
			remember(std::move(change));
		}

#include "builderrugs.inc"
#include "projecttools.inc"

		void action(int a) {
			if (a == CreateMenu || a == EditMenu) {
				int previous = ed.menu;
				if (ed.typing) {
					typing(false);
				}
				ed.menu = previous == a ? 0 : a;
				return;
			}
			ed.menu = 0;
			if ((a >= SelectArea && a <= CloseGroup) || (a >= PrefabFirst && a <= PrefabLast)) {
				group_action(a);
				return;
			}
			if (a == EggCreate) {
				cancel();
				if (!base_id()) {
					notice("Egg editing requires a layered world");
					return;
				}
				ed.placing_egg = ed.show_eggs = true;
				notice("Click a tile to place a trigger egg");
				return;
			}
			if (a >= HeightTool && a < TextureChoice + texture_count) {
				terrain_action(a);
				return;
			}
			if (a >= Worlds) {
				world_action(a);
				return;
			}
			if (a >= PeopleTool) {
				person_action(a);
				return;
			}
			if (a >= BuildChoice) {
				build_choice(a - BuildChoice);
				return;
			}
			if (a >= BuildTab) {
				show_build_tab(a - BuildTab);
				return;
			}
			if (a >= Build) {
				switch (a) {
				case Build:
					open_build(Houses);
					break;
				case EnemyTool:
					open_build(Enemies);
					break;
				case Beast:
					open_build(Animals);
					break;
				case StructuralPick:
					cancel();
					ed.masonry = true;
					notice("Pick a structural piece   /   Esc to finish");
					break;
				case FindSite:
					find_site();
					break;
				case RoofToggle:
					ed.covered = !ed.covered;
					break;
				case FurnishToggle:
					ed.furnished = !ed.furnished;
					break;
				case RoamToggle:
					ed.roam = !ed.roam;
					break;
				}
				return;
			}
			if (a >= Piece) {
				int n = ed.floor_page * tiles_per_page + a - Piece;
				if (n >= int(ed.pieces.size())) {
					return;
				}
				const Item target = ed.pieces[n];
				ed.floor_book     = false;
				if (ed.floor_tab == 5) {
					brush_for(target);
					ed.automatic = false;
					ed.lift      = 0;
					ed.pos.tz    = 0;
				} else {
					ed.pattern = Exact;
					ed.exact   = target;
				}
				return;
			}
			if (a >= RugStyle) {
				ed.rug        = a - RugStyle;
				ed.pattern    = Fitted;
				ed.floor_book = false;
				notice(string(rugs[ed.rug].name) + "   /   Drag a rectangle");
				return;
			}
			if (a >= Choose) {
				choose(a - Choose);
				return;
			}
			if (a >= Group) {
				ed.category = a - Group;
				typing(false);
				filter();
				return;
			}
			if (a >= Surface) {
				ed.pattern  = a - Surface;
				ed.sampling = ed.painting = false;
				return;
			}
			if (a >= FloorTab) {
				show_floor_tab(a - FloorTab);
				return;
			}
			switch (a) {
			case FloorBook:
				if (ed.floor_book) {
					ed.floor_book = false;
				} else {
					open_floors();
				}
				break;
			case FloorBack:
				ed.floor_page = std::max(0, ed.floor_page - 1);
				break;
			case FloorNext:
				ed.floor_page = std::min(floor_last_page(), ed.floor_page + 1);
				break;
			case Floors: {
				const bool enable = !ed.floors;
				cancel();
				ed.floors = enable;
				ed.pos.tz = 0;
				break;
			}
			case SampleTool:
				ed.sampling = !ed.sampling;
				ed.painting = false;
				break;
			case Library:
				if (ed.library) {
					cancel();
				} else {
					open_library();
				}
				break;
			case Cancel:
			case Pick:
				cancel();
				break;
			case Erase: {
				bool m = ed.masonry;
				cancel();
				ed.masonry = m;
				ed.erase   = true;
			} break;
			case Undo:
			case Redo: {
				bool redo = a == Redo;
				if (base_id() && (redo ? ed.future : ed.past).empty() && !(redo ? ed.redo_layers : ed.undo_layers).empty()) {
					stack_action(redo ? LayerRedo : LayerUndo);
				} else {
					history(redo);
				}
				break;
			}
			case Save:
				typing(false);
				if (base_id()) {
					save_layer("");
				} else {
					save_world();
				}
				break;
			case PauseWorld:
				toggle_pause();
				break;
			case Hide:
				if (!leave_solo()) {
					break;
				}
				pause_world(false);
				cancel();
				ed.active = !ed.active;
				break;
			case Help:
				if (ed.help) {
					ed.help = false;
				} else {
					typing(false);
					ed.help = true;
				}
				break;
			case Rotate:
				rotate();
				break;
			case Prev:
				cycle(-1);
				break;
			case Next:
				cycle(1);
				break;
			case Lower:
				lift(-1);
				break;
			case Raise:
				lift(1);
				break;
			case Auto:
				ed.automatic = !ed.automatic;
				ed.lift      = ed.pos.tz;
				break;
			case CycleSnap:
				ed.snap = ed.snap == 8 ? 1 : ed.snap * 2;
				notice("Snap   /   " + to_string(ed.snap) + " tile grid");
				aim();
				break;
			case Grid:
				ed.grid = !ed.grid;
				break;
			case ShowEggs:
				ed.show_eggs = !ed.show_eggs;
				ed.eggs.clear();
				break;
			case Confirm:
				commit(false);
				break;
			case Remove:
				remove_item(ed.selected.get());
				break;
			case Copy:
				if (auto* p = person(ed.selected.get())) {
					ed.draft   = *p;
					ed.placing = true;
				}
				if (ed.selected) {
					ed.selected.reset();
					ed.automatic = !ed.placing && category(ed.brush.shape) < 0;
					notice("Copy   /   Choose a new position");
				}
				break;
			case Search:
				typing(true);
				break;
			case Clear:
				ed.query.clear();
				filter();
				typing(true);
				break;
			case PageBack:
				ed.page = std::max(0, ed.page - 1);
				break;
			case PageNext:
				ed.page = std::min(last_page(), ed.page + 1);
				break;
			default:
				break;
			}
		}

		void nudge(int dx, int dy, bool fine) {
			ed.fine = fine;
			if (fine) {
				// Move the picking cursor by exactly one game pixel, independent of OS
				// acceleration and window scaling. The save format stores whole tiles.
				ed.mx      = std::clamp(ed.mx + dx, 0, game()->get_width() - 1);
				ed.my      = std::clamp(ed.my + dy, 0, game()->get_height() - 1);
				ed.over_ui = ed.pinned = false;
				aim();
			} else {
				ed.pos.tx = FIX_COORD(ed.pos.tx + dx);
				ed.pos.ty = FIX_COORD(ed.pos.ty + dy);
				int x, y;
				game()->get_shape_location(ed.pos, x, y);
				ed.mx = x - 3;
				ed.my = y - 3;
			}
			ed.pinned = true;
		}

		void drop_layer();

		bool click_egg(bool twice);

		void       egg_action(int id);
		void       egg_key(SDL_Keycode code);
		void       egg_filter();
		void       egg_wheel(int direction);
		Tile_coord egg_tile(const Object& object);

		void inspect_action(int id) {
			if (ed.egg_draft || (id >= EggEdit && id < DragBar)) {
				egg_action(id);
				return;
			}
			if (id == EggClose) {
				ed.inspecting.clear();
			} else if (id == EggPrev || id == EggNext) {
				const size_t n = ed.inspecting.size();
				ed.egg_index = (ed.egg_index + (id == EggPrev ? n - 1 : 1)) % n;
			}
		}

		bool key(const SDL_KeyboardEvent& k) {
			const auto code = k.key;
			const bool ctrl = k.mod & SDL_KMOD_CTRL, shift = k.mod & SDL_KMOD_SHIFT;
			if ((ed.tools || ed.closing) && !(k.mod & SDL_KMOD_ALT)) {
				project_key(k);
				return true;
			}
			if (ed.active && base_id() && group_key(k)) {
				return true;
			}
			if (ed.active && code == SDLK_PAUSE) {
				if (!k.repeat) {
					toggle_pause();
				}
				return true;
			}
			if ((ed.active || ed.worlds) && ctrl && code == SDLK_SPACE) {
				if (!k.repeat && !ed.sculpt.drawing && !ed.sculpt.sizing && !ed.painting) {
					if (shift) {
						ed.panels = {};
					} else {
						fold_panel(ed.panels.folded ? ed.panels.folded : front_panel());
					}
				}
				return true;
			}
			if (ed.panels.drag) {
				if (code == SDLK_Q && (k.mod & SDL_KMOD_ALT)) {
					return false;
				}
				if (code == SDLK_ESCAPE) {
					ed.panels.drag = NoPane;
				}
				return true;
			}
			if (folded_dialog()) {
				if (code == SDLK_ESCAPE && !k.repeat) {
					fold_panel(ed.panels.folded);
				}
				return !(code == SDLK_Q && (k.mod & SDL_KMOD_ALT));
			}
			if ((ed.sculpt.drawing || ed.sculpt.sizing) && code != SDLK_LSHIFT && code != SDLK_RSHIFT
				&& code != SDLK_LCTRL && code != SDLK_RCTRL) {
				finish_terrain(code != SDLK_ESCAPE);
				if (code == SDLK_ESCAPE) {
					return true;
				}
			}
			if (code == SDLK_ESCAPE && solo_active() && !ed.manager.guide && !ed.naming && !ed.menu && !ed.typing
				&& (editing_layers() || ed.managing)) {
				if (!k.repeat) {
					leave_solo();
				}
				return true;
			}
			if (ed.worlds && ed.manager.page != Page::Library) {
				return world_key(k);
			}
			if (code == SDLK_F8 && !shift) {
				// The test window has its own modal event loop. Hide the editor before it opens.
				drop_layer();
				typing(false);
				ed.painting = false;
				return false;
			}
			if (code == SDLK_F8 && shift) {
				if (!k.repeat) {
					action(Hide);
				}
				return true;
			}
			if (ed.egg_dialog()) {
				if (ed.egg_draft) {
					egg_key(code);
				} else if (code == SDLK_ESCAPE || code == SDLK_RETURN) {
					inspect_action(EggClose);
				} else if (code == SDLK_LEFT || code == SDLK_RIGHT) {
					inspect_action(code == SDLK_LEFT ? EggPrev : EggNext);
				}
				return !(k.mod & SDL_KMOD_ALT);
			}
			if (ed.menu) {
				ed.menu = 0;
				if (code == SDLK_ESCAPE) {
					return true;
				}
			}
			if (ed.worlds) {
				return world_key(k);
			}
			if (base_id() && !ed.typing && !ed.designer && code == SDLK_K && (ed.active || ctrl)) {
				if (!k.repeat) {
					world_action(Layers);
				}
				return true;
			}
			if (base_id() && !ed.typing && !ed.designer && ((code == SDLK_W && ed.active && !ctrl) || (code == SDLK_L && ctrl))) {
				if (!k.repeat) {
					world_action(Worlds);
				}
				return true;
			}
			if (!ed.active) {
				return false;
			}
			if (ed.designer) {
				if (code == SDLK_Q && (k.mod & SDL_KMOD_ALT)) {
					return false;
				}
				person_key(k);
				return true;
			}
			if (ctrl && code == SDLK_S) {
				if (!k.repeat) {
					action(Save);
				}
				return true;
			}
			if (ctrl && code == SDLK_F) {
				if (!ed.library) {
					open_library();
				}
				ed.category = 0;
				action(Clear);
				return true;
			}
			if (ed.typing) {
				if (code == SDLK_ESCAPE) {
					typing(false);
				}
				if (code == SDLK_BACKSPACE && !ed.query.empty()) {
					ed.query.pop_back();
					filter();
				}
				if (code == SDLK_RETURN || code == SDLK_KP_ENTER) {
					typing(false);
					choose(0);
				}
				return true;
			}
			if (code == SDLK_ESCAPE) {
				if (ed.help) {
					ed.help = false;
				} else if (ed.floor_book) {
					ed.floor_book = false;
				} else if (ed.painting || ed.sampling) {
					ed.painting = ed.sampling = false;
				} else {
					cancel();
				}
				return true;
			}
			if ((code == SDLK_H || code == SDLK_P) && !ctrl && !(k.mod & SDL_KMOD_ALT)) {
				if (!k.repeat) {
					action(code == SDLK_H ? HeightTool : TextureTool);
				}
				return true;
			}
			if (code == SDLK_N && !ctrl) {
				if (!k.repeat) {
					action(PeopleTool);
				}
				return true;
			}
			if ((code == SDLK_D || code == SDLK_A) && !ctrl && !(k.mod & SDL_KMOD_ALT)) {
				if (!k.repeat) {
					action(code == SDLK_A ? (shift ? EnemyTool : Beast) : Build);
				}
				return true;
			}
			if (code == SDLK_L && !ctrl && !(k.mod & SDL_KMOD_ALT)) {
				if (!k.repeat) {
					action(FloorBook);
				}
				return true;
			}
			if (code == SDLK_F && !ctrl) {
				if (!k.repeat) {
					action(Floors);
				}
				return true;
			}
			if (code == SDLK_B && !ctrl) {
				if (!k.repeat) {
					action(Library);
				}
				return true;
			}
			if (ed.help) {
				ed.help = false;
				return true;
			}
			if (ed.floor_book) {
				if (code == SDLK_LEFT || code == SDLK_PAGEUP) {
					action(FloorBack);
				}
				if (code == SDLK_RIGHT || code == SDLK_PAGEDOWN) {
					action(FloorNext);
				}
				if (code == SDLK_TAB) {
					if (ed.builder) {
						constexpr int count = std::size(sections);
						show_build_tab((ed.build_tab + (shift ? count - 1 : 1)) % count);
					} else {
						show_floor_tab((ed.floor_tab + (shift ? 5 : 1)) % 6);
					}
				}
				return true;
			}
			if (ed.library) {
				if (code == SDLK_SLASH) {
					typing(true);
				}
				if (code == SDLK_LEFT || code == SDLK_PAGEUP) {
					action(PageBack);
				}
				if (code == SDLK_RIGHT || code == SDLK_PAGEDOWN) {
					action(PageNext);
				}
				if (code == SDLK_RETURN) {
					choose(0);
				}
				return true;
			}
			if (editing_layers() && !ed.painting && !ctrl) {
				if (code == SDLK_TAB || code == SDLK_F2
					|| (code == SDLK_SPACE && !ed.floors && !ed.brush && !ed.sculpt.active && !ed.erase)) {
					return stack_key(k);
				}
			}
			if (ctrl && code == SDLK_Z) {
				action(shift ? Redo : Undo);
				return true;
			}
			if (ctrl && code == SDLK_Y) {
				action(Redo);
				return true;
			}
			if (ed.sculpt.active) {
				if (!ctrl && !(k.mod & SDL_KMOD_ALT) && code >= SDLK_1 && code <= (ed.sculpt.texture ? SDLK_6 : SDLK_5)) {
					terrain_action((ed.sculpt.texture ? TextureChoice : HeightUp) + int(code - SDLK_1));
					return true;
				}
				switch (code) {
				case SDLK_LEFTBRACKET:
				case SDLK_RIGHTBRACKET:
					terrain_action(code == SDLK_LEFTBRACKET ? RadiusLess : RadiusMore);
					return true;
				case SDLK_RETURN:
				case SDLK_KP_ENTER:
					if (!k.repeat && !ed.over_ui) {
						begin_terrain(shift);
						finish_terrain(true);
					}
					return true;
				case SDLK_DELETE:
					return true;
				case SDLK_C:
					if (ctrl) {
						return true;
					}
					break;
				}
			}
			if (ctrl && code == SDLK_C) {
				action(Copy);
				return true;
			}
			if (ctrl && code != SDLK_RETURN) {
				return false;
			}
			if (code == SDLK_LEFT || code == SDLK_RIGHT || code == SDLK_UP || code == SDLK_DOWN) {
				nudge((code == SDLK_RIGHT) - (code == SDLK_LEFT), (code == SDLK_DOWN) - (code == SDLK_UP), shift);
				return true;
			}
			if (code == SDLK_S && ed.home >= 0 && !ctrl && !(k.mod & SDL_KMOD_ALT)) {
				if (!k.repeat) {
					find_site();
				}
				return true;
			}
			if (code == SDLK_J && !ctrl && !(k.mod & SDL_KMOD_ALT) && base_id()) {
				if (!k.repeat) {
					action(EggCreate);
				}
				return true;
			}
			if (code == SDLK_T && !ctrl && !(k.mod & SDL_KMOD_ALT)) {
				if (!k.repeat) {
					action(ShowEggs);
				}
				return true;
			}
			if (ed.floors) {
				if (k.repeat) {
					return true;
				}
				switch (code) {
				case SDLK_RETURN:
				case SDLK_KP_ENTER:
					paint_floor();
					break;
				case SDLK_SPACE:
					ed.corner   = ed.pos;
					ed.painting = !ed.painting;
					break;
				case SDLK_I:
					ed.painting = false;
					sample_floor();
					break;
				case SDLK_G:
					action(Grid);
					break;
				case SDLK_F1:
					action(Help);
					break;
				case SDLK_LEFTBRACKET:
				case SDLK_RIGHTBRACKET:
					action(Surface + (ed.pattern + (code == SDLK_LEFTBRACKET ? Sample - 1 : 1)) % Sample);
					break;
				case SDLK_DELETE:
				case SDLK_E:
				case SDLK_R:
				case SDLK_PAGEUP:
				case SDLK_PAGEDOWN:
					break;
				default:
					return false;
				}
				return true;
			}
			switch (code) {
			case SDLK_DELETE:
				if (!k.repeat) {
					remove_item(ed.selected ? ed.selected.get() : game()->find_object(ed.mx, ed.my));
				}
				break;
			case SDLK_RETURN:
			case SDLK_KP_ENTER:
				if (!k.repeat) {
					if (ed.brush) {
						commit(ctrl);
					} else if (ed.erase) {
						remove_item(game()->find_object(ed.mx, ed.my));
					} else {
						select(game()->find_object(ed.mx, ed.my));
					}
				}
				break;
			case SDLK_R:
				if (!k.repeat) {
					rotate();
				}
				break;
			case SDLK_LEFTBRACKET:
				cycle(-1);
				break;
			case SDLK_RIGHTBRACKET:
				cycle(1);
				break;
			case SDLK_PAGEUP:
				lift(1);
				break;
			case SDLK_PAGEDOWN:
				lift(-1);
				break;
			case SDLK_I:
				if (!k.repeat && !ed.sculpt.active) {
					sample_item();
				}
				break;
			case SDLK_G:
				if (!k.repeat) {
					action(shift ? CycleSnap : Grid);
				}
				break;
			case SDLK_E:
				if (!k.repeat) {
					action(ed.erase ? Pick : Erase);
				}
				break;
			case SDLK_F1:
				if (!k.repeat) {
					action(Help);
				}
				break;
			default:
				return false;
			}
			return true;
		}

		bool ready() {
			auto* g = game();
			return g && g->get_main_actor() && g->get_map() && !g->get_gump_man()->gump_mode() && !g->main_actor_dont_move()
				   && !Tactical::paused();
		}

		bool player_input(const SDL_Event& e);

		void pointer(float wx, float wy, bool click) {
			auto* win = game()->get_win();
			float a, b;
			SDL_RenderCoordinatesFromWindow(SDL_GetRenderer(win->get_screen_window()), wx, wy, &a, &b);
			ed.px      = int(a * ed.width / win->get_display_width());
			ed.py      = int(b * ed.height / win->get_display_height());
			if (ed.panels.drag) {
				move_panel();
				ed.over_ui = true;
				return;
			}
			ed.hover   = button(ed.px, ed.py);
			ed.over_ui = ed.hover >= 0;
			if (ed.hover >= DragBar) {
				return;
			}
			ed.fine = false;
			if (ed.marking && !ed.over_ui) {
				int mx, my, x, y;
				win->screen_to_game(a, b, game()->get_fastmouse(), mx, my);
				game()->ground_tile_at(mx, my, x, y, 0);
				ed.mark = Tile_coord(x, y, 0);
				return;
			}
			if (ed.egg_dialog() || ed.worlds || ed.designer || ed.over_ui || ed.floor_book || ed.library || ed.help) {
				return;
			}
			if (ed.selected && ed.pinned && !click && !(SDL_GetModState() & SDL_KMOD_SHIFT)) {
				return;
			}
			win->screen_to_game(a, b, game()->get_fastmouse(), ed.mx, ed.my);
			ed.pinned = false;
			aim();
		}
	}    // namespace

	bool confirm_quit() {
		if (!authoring) {
			return true;
		}
		if (!project() || !base_id() || !ed.started || !modified_world()) {
			return true;
		}
		const SDL_MessageBoxButtonData buttons[] = {
				{                                      0, 1, "Save and quit"},
                {                                      0, 2,       "Discard"},
                {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0,        "Cancel"}
        };
		const SDL_MessageBoxData dialog{
				SDL_MESSAGEBOX_WARNING,
				SDL_GetKeyboardFocus(),
				"World Builder",
				"Save changes to the open world before quitting?",
				3,
				buttons,
				nullptr};
		int answer = 0;
		if (!SDL_ShowMessageBox(&dialog, &answer)) {
			return false;
		}
		if (answer == 1) {
			save_layer("");
		}
		if (answer == 2 && base_id()) {
			clear_pending_snapshot();
		}
		return answer == 2 || (answer == 1 && !modified_world());
	}

	bool layered() {
		return base_id() != nullptr;
	}

	bool prepare_campaign(bool black_gate) {
		player_root.clear();
		session_world.clear();
		original_settings.clear();
		native_session   = false;
		const auto* path = SDL_getenv("RELIT_WORLD_PROJECT");
		ed.active = authoring = path && *path;
		if (!black_gate || authoring) {
			return false;
		}
		try {
			const auto* home = SDL_getenv("RELIT_BUILDER_HOME");
			const auto  root
					= fs::absolute(home && *home ? fs::path(home) : fs::path(get_system_path("<SAVEGAME>")) / "WorldBuilder");
			player_root    = root.string();
			native_session = true;
			std::cout << "[world] Player library " << root / "worlds" << std::endl;
			return true;
		} catch (const std::exception& e) {
			std::cerr << "[world] Cannot open library: " << e.what() << std::endl;
			return false;
		}
	}

	bool start_project() {
		if (player_root.empty() || authoring) {
			return false;
		}
		const auto original_game  = get_system_path("<GAMEDAT>");
		const auto original_saves = get_system_path("<SAVEGAME>");
		try {
			const fs::path root(player_root);
			const auto     slots = root / "saves" / "black-gate";
			const auto     state = root / "editor" / "gamedat";
			for (const auto& dir : {root / "worlds", slots, state}) {
				fs::create_directories(dir);
				if (fs::equivalent(dir, original_game) || fs::equivalent(dir, original_saves)) {
					throw std::runtime_error("Choose a separate World Builder directory.");
				}
			}
			add_system_path("<GAMEDAT>", state.string());
			add_system_path("<SAVEGAME>", slots.string());
			Game::set_avname("Avatar");
			if (!game()->init_gamedat(true)) {
				throw std::runtime_error("Could not start the Black Gate project.");
			}
			auto* env = SDL_GetEnvironment();
			SDL_SetEnvironmentVariable(env, "RELIT_LAYER_BASE", "black-gate", true);
			SDL_SetEnvironmentVariable(env, "RELIT_WORLD_PROJECT", root.string().c_str(), true);
			SDL_SetEnvironmentVariable(env, "RELIT_OPEN_WORLDS", "1", true);
			ed.active = authoring = true;
			std::cout << "[world] Opened World Builder in " << root << std::endl;
			return true;
		} catch (const std::exception& e) {
			add_system_path("<GAMEDAT>", original_game);
			add_system_path("<SAVEGAME>", original_saves);
			SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "World Builder", e.what(), SDL_GetKeyboardFocus());
			return false;
		}
	}

	bool paused() {
		return ed.paused;
	}

	bool handle(const SDL_Event& e) {
		if (!project()) {
			return false;
		}
		if (!authoring) {
			return player_input(e);
		}
		if (ed.manager.compare && (e.type == SDL_EVENT_WINDOW_FOCUS_LOST || (e.type == SDL_EVENT_KEY_UP && e.key.key == SDLK_V))) {
			manager_action(ManageRevert);
			return true;
		}
		if (!ready() || e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
			ed.painting_items = false;
			ed.trail.clear();
			ed.panels.drag = NoPane;
			ed.group.dragging = false;
			finish_terrain(false);
			ed.painting = false;
			return false;
		}
		if (ed.started && base_id()
			&& (e.type == SDL_EVENT_QUIT || (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_Q && (e.key.mod & SDL_KMOD_ALT)))
			&& (modified_world() || new_properties())) {
			ed.closing = true;
			return true;
		}
		if (ed.painting_items) {
			if (e.type == SDL_EVENT_MOUSE_MOTION) {
				pointer(e.motion.x, e.motion.y, false);
				extend_stroke();
			} else if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) {
				pointer(e.button.x, e.button.y, true);
				extend_stroke();
				end_stroke();
			} else if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE) {
				ed.painting_items = false;
				ed.trail.clear();
			}
			return e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_MOUSE_WHEEL || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN
				   || e.type == SDL_EVENT_MOUSE_BUTTON_UP;
		}
		if (e.type == SDL_EVENT_KEY_DOWN) {
			return key(e.key);
		}
		if (ed.tools || ed.closing) {
			if (e.type == SDL_EVENT_TEXT_INPUT && !ed.closing && ed.info_field >= 0) {
				auto& field = ed.properties.text[ed.info_field];
				for (unsigned char ch : string(e.text.text)) {
					if (ch >= 32 && ch < 127 && field.size() < (ed.info_field == 3 ? 128 : 40)) {
						field += char(ch);
					}
				}
			}
			if (e.type == SDL_EVENT_MOUSE_MOTION) {
				pointer(e.motion.x, e.motion.y, false);
			}
			if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) {
				pointer(e.button.x, e.button.y, true);
				project_action(ed.hover);
			}
			return e.type == SDL_EVENT_TEXT_INPUT || e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN
				   || e.type == SDL_EVENT_MOUSE_BUTTON_UP || e.type == SDL_EVENT_MOUSE_WHEEL;
		}
		if (!ed.active && !ed.worlds) {
			return false;
		}
		if ((folded_dialog() || ed.panels.drag) && (e.type == SDL_EVENT_TEXT_INPUT || e.type == SDL_EVENT_MOUSE_WHEEL)) {
			return true;
		}
		if (e.type == SDL_EVENT_TEXT_INPUT && ed.group.mode == SelectionMode::Name) {
			for (unsigned char ch : string(e.text.text)) {
				if (ch >= 32 && ch < 127 && ed.group.title.size() < 36) {
					ed.group.title += char(ch);
				}
			}
			return true;
		}
		if (e.type == SDL_EVENT_TEXT_INPUT && ed.worlds) {
			if (ed.typing) {
				world_text(e.text.text);
			}
			return true;
		}
		if (e.type == SDL_EVENT_TEXT_INPUT && ed.egg_draft && ed.egg_draft->library) {
			auto& query = ed.egg_draft->library->query;
			if (ed.typing) {
				for (unsigned char c : string(e.text.text)) {
					if (c >= 32 && c < 127 && query.size() < 32) {
						query += char(c);
					}
				}
				egg_filter();
			}
			return true;
		}
		if (e.type == SDL_EVENT_TEXT_INPUT && ed.typing) {
			if (ed.designer) {
				insert_text(e.text.text);
				return true;
			}
			for (unsigned char c : string(e.text.text)) {
				if (c >= 32 && c < 127 && ed.query.size() < 40) {
					ed.query += char(c);
				}
			}
			filter();
			return true;
		}
		if (e.type == SDL_EVENT_MOUSE_WHEEL) {
			if (ed.group.mode == SelectionMode::Library || ed.group.mode == SelectionMode::Name) {
				if (ed.group.mode == SelectionMode::Library && e.wheel.y) {
					group_action(e.wheel.y > 0 ? PrefabPrev : PrefabNext);
				}
				return true;
			}
			if (ed.egg_dialog()) {
				if (ed.egg_draft && e.wheel.y) {
					egg_wheel(e.wheel.y > 0 ? 1 : -1);
				}
				return true;
			}
			if (ed.worlds) {
				if (ed.manager.guide) {
					if (!ed.manager.guide->visiting && e.wheel.y) {
						manager_action(e.wheel.y > 0 ? ChangesPrev : ChangesNext);
					}
					return true;
				}
				world_action(ed.managing ? (e.wheel.y > 0 ? LayerPrev : LayerNext) : (e.wheel.y > 0 ? WorldPrev : WorldNext));
				return true;
			}
			int d = (e.wheel.y > 0) - (e.wheel.y < 0);
			if (over_sidebar()) {
				if (d && over_sidebar(SidebarPane) && !ed.panels.sidebar_folded) {
					stack_action(d > 0 ? LayerPrev : LayerNext);
				}
				return true;
			}
			if (ed.designer) {
				if (ed.gallery && d) {
					person_action(d > 0 ? GalleryBack : GalleryNext);
				}
				return true;
			}
			if (ed.floor_book) {
				if (d) {
					action(d > 0 ? FloorBack : FloorNext);
				}
				return true;
			}
			if (ed.sculpt.active) {
				if (d && !ed.sculpt.drawing && !ed.sculpt.sizing) {
					terrain_action(d > 0 ? PowerMore : PowerLess);
				}
				return true;
			}
			if (d && ed.floors) {
				action(Surface + (ed.pattern + Sample - d) % Sample);
				return true;
			}
			if (d && ed.library) {
				action(d > 0 ? PageBack : PageNext);
			} else if (d && ed.brush) {
				lift(d);
			}
			return ed.library || bool(ed.brush);
		}
		if (e.type == SDL_EVENT_MOUSE_MOTION) {
			pointer(e.motion.x, e.motion.y, false);
			drag_terrain();
			// Let the engine update its cursor and handle right-button walking.
			return false;
		}
		if (e.type != SDL_EVENT_MOUSE_BUTTON_DOWN && e.type != SDL_EVENT_MOUSE_BUTTON_UP) {
			return false;
		}
		if (ed.panels.drag) {
			if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) {
				pointer(e.button.x, e.button.y, true);
				auto& layout = ed.panels;
				if (!layout.moved && layout.toggle) {
					fold_panel(layout.drag);
				}
				layout.drag = NoPane;
			}
			return true;
		}
		if (!ed.worlds && ed.sculpt.active && e.button.button == SDL_BUTTON_MIDDLE) {
			auto& b = ed.sculpt;
			pointer(e.button.x, e.button.y, true);
			if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
				if (!ed.over_ui && !ed.help && !ed.menu && !b.drawing) {
					b.sizing = true;
					b.anchor = ed.pos;
					b.start_x = ed.px;
					b.start_radius = b.radius;
				}
			} else if (b.sizing) {
				drag_terrain();
				finish_terrain(true);
			}
			return true;
		}
		if (ed.sculpt.sizing) {
			return true;
		}
		if (e.button.button != SDL_BUTTON_LEFT) {
			return (ed.paused && e.button.button == SDL_BUTTON_RIGHT) || ed.egg_dialog() || (ed.designer && !ed.marking)
				   || ed.worlds || (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && over_sidebar());
		}
		if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) {
			if (ed.group.dragging) {
				pointer(e.button.x, e.button.y, true);
				ed.group.dragging = false;
				if (!ed.over_ui) {
					select_area();
				}
			} else if (ed.sculpt.drawing) {
				finish_terrain(true);
			} else if (ed.floors && ed.painting) {
				pointer(e.button.x, e.button.y, true);
				if (ed.over_ui || ed.help) {
					ed.painting = false;
				} else {
					paint_floor();
				}
			}
			return true;
		}
		pointer(e.button.x, e.button.y, true);
		if ((ed.hover > DragBar && ed.hover < DragBar + PaneCount) || (ed.hover > RollBar && ed.hover < RollBar + PaneCount)) {
			grab_panel(e.button.clicks >= 2);
			return true;
		}
		if (folded_dialog()) {
			return true;
		}
		if (ed.hover == OnlineHelp) {
			Relit_help::open(
					ed.egg_dialog() ? "eggs"
					: ed.managing   ? "layers"
					: ed.worlds     ? "worlds"
					: ed.routines   ? "schedules"
					: ed.designer   ? "characters"
									: "builder");
			return true;
		}
		if (ed.egg_dialog()) {
			inspect_action(ed.hover);
			return true;
		}
		if (over_sidebar()) {
			// A keyboard-started floor rectangle belongs to its original layer.
			ed.painting = false;
		}
		if (map_shortcut(ed.hover, e.button.clicks == 2)) {
			return true;
		}
		if (ed.active && ed.hover == PauseWorld) {
			action(PauseWorld);
			return true;
		}
		if (ed.hover == ProjectTools) {
			project_action(ProjectTools);
			return true;
		}
		if (ed.worlds) {
			// Choosing a tool in the expanded manager returns to live editing.
			if (ed.managing && ed.active && !ed.naming && ed.manager.page == Page::Library
				&& ((ed.hover > None && ed.hover < Worlds) || (ed.hover >= CreateMenu && ed.hover < ManageStartup))) {
				layer_view(true);
				action(ed.hover);
			} else {
				world_action(ed.hover);
			}
			return true;
		}
		if (ed.designer) {
			person_action(ed.marking && !ed.over_ui ? AddStop : ed.hover);
			return true;
		}
		if (ed.menu && !ed.over_ui) {
			ed.menu = 0;
			return true;
		}
		bool extend = SDL_GetModState() & (SDL_KMOD_SHIFT | SDL_KMOD_CTRL);
		if (extend && ed.group.mode == SelectionMode::Off && !ed.over_ui && base_id() && !ed.library && !ed.help && !ed.floors
			&& !ed.floor_book && !ed.sculpt.active && !ed.erase && !ed.placing_egg && (!ed.brush || ed.selected)) {
			auto first = ed.selected;
			group_action(SelectArea);
			aim();
			if (first) {
				ed.group.start = ed.pos;
				select_area(first.get());
			}
		}
		if (ed.over_ui) {
			action(ed.hover);
		} else if (ed.group.mode != SelectionMode::Off) {
			if (ed.group.mode == SelectionMode::Paste || ed.group.mode == SelectionMode::Move) {
				group_action(StampGroup);
			} else if (ed.group.mode == SelectionMode::Box || ed.group.mode == SelectionMode::Selected) {
				ed.group.mx       = ed.mx;
				ed.group.my       = ed.my;
				ed.group.px       = ed.px;
				ed.group.py       = ed.py;
				ed.group.append   = extend;
				ed.group.dragging = true;
				ed.group.start    = ed.pos;
			}
		} else if (ed.floor_book) {
			ed.floor_book = false;
		} else if (ed.library || ed.help) {
			cancel();
		} else if (ed.sculpt.active) {
			begin_terrain(SDL_GetModState() & SDL_KMOD_SHIFT);
		} else if (ed.floors) {
			if (ed.sampling || (SDL_GetModState() & SDL_KMOD_ALT)) {
				sample_floor();
			} else {
				ed.corner   = ed.pos;
				ed.painting = true;
			}
		} else if (ed.brush) {
			if ((SDL_GetModState() & SDL_KMOD_SHIFT) && repeatable()) {
				ed.painting_items = true;
				ed.previous_stamp = ed.pos;
				extend_stroke();
			} else {
				commit(SDL_GetModState() & SDL_KMOD_CTRL);
			}
		} else if (ed.placing_egg) {
			ed.placing_egg              = false;
			ed.egg_draft.emplace().tile = ed.pos;
		} else if (!ed.erase && click_egg(e.button.clicks >= 2)) {
			return true;
		} else {
			auto* obj = game()->find_object(ed.mx, ed.my);
			if (ed.erase) {
				remove_item(obj);
			} else {
				select(obj);
			}
		}
		return true;
	}

	namespace {
		using Hd_text::Canvas;
		constexpr uint32 ink = 0xff121c1d, panel = 0xfa142223, border = 0xff516157, gold = 0xffe6c084, ivory = 0xfff8ecd4,
						 muted = 0xffb3c5bb, teal = 0xff83dbbf, red = 0xffff9076;

		void box(Canvas& c, int x, int y, int w, int h, uint32 fill = panel, uint32 edge = border) {
			c.rect(x, y, w, h, edge, 5);
			c.rect(x + 1, y + 1, w - 2, h - 2, fill, 4);
		}

		void text(
				Canvas& c, int x, int y, const string& name, int size = 14, uint32 col = ivory,
				Hd_text::Face face = Hd_text::body) {
			c.text(name, x, y, size, col, face);
		}

		void button_box(Canvas& c, int x, int y, int w, int h, int id, const string& name, bool on = false) {
			const bool hot = ed.hover == id;
			box(c, x, y, w, h, on ? gold : hot ? 0xff344844 : 0xff20312f, hot || on ? gold : 0xff41534b);
			int tw = Hd_text::width(name, 14, Hd_text::bold);
			text(c, x + (w - tw) / 2, y + (h - 16) / 2, name, 14, on ? ink : hot ? gold : ivory, Hd_text::bold);
			ed.buttons.push_back({x, y, w, h, id});
		}

		void line_box(Canvas& c, int x, int y, int w, int h, uint32 col, int n = 1) {
			c.rect(x, y, w, n, col);
			c.rect(x, y + h - n, w, n, col);
			c.rect(x, y, n, h, col);
			c.rect(x + w - n, y, n, h, col);
		}

		// Register before drawing the controls. Specific buttons and text fields
		// then take precedence over the draggable strip behind them.
		void pane_grip(Canvas& c, Pane pane, int x, int y, bool folded) {
			bool   hot   = ed.hover == RollBar + pane || ed.hover == DragBar + pane || ed.panels.drag == pane;
			uint32 color = hot ? gold : teal;
			c.rect(x, y, 24, 30, hot ? 0xff35514b : 0xff223937, 5);
			for (int i = -5; i <= 5; ++i) {
				c.rect(x + 11 + i, y + 5 + (folded ? 5 - std::abs(i) : std::abs(i)), 2, 2, color);
			}
			for (int i : {6, 11, 16}) {
				for (int j : {17, 22}) {
					c.rect(x + i, y + j, 2, 2, hot ? gold : muted);
				}
			}
		}

		void pane_header(Canvas& c, Pane pane, int height = 48) {
			const auto& f = ed.panels.frames[pane];
			ed.buttons.push_back({f.x, f.y, f.w, height, DragBar + pane});
			ed.buttons.push_back({f.x, f.y, 36, height, RollBar + pane});
			pane_grip(c, pane, f.x + 7, f.y + (height - 30) / 2, false);
		}

		void folded_tab(Canvas& c, Pane pane) {
			const char* names[PaneCount]
					= {"",
					   "World Builder",
					   "Tool options",
					   "Items",
					   "Floor library",
					   "Build & populate",
					   "Editor help",
					   "NPC generator",
					   "Egg inspector",
					   "Egg library",
					   "World Manager",
					   "New world",
					   "Layers",
					   "Layers",
					   "Details",
					   "Map",
					   "Map",
					   "World preview",
					   "NPC route"};
			auto& f     = ed.panels.frames[pane];
			f.x         = std::clamp(f.x, 0, ed.width - tab_width);
			f.y         = std::clamp(f.y, 0, ed.height - tab_height);
			string name = names[pane];
			if (pane == ToolsPane || pane == OptionsPane) {
				if (ed.sculpt.active) {
					name = ed.sculpt.texture ? "Paint terrain" : "Terrain height";
				} else if (ed.floors) {
					name = "Paint floors";
				} else if (ed.erase) {
					name = "Erase";
				} else if (ed.brush) {
					name = ed.selected ? "Move item" : "Place item";
				}
			}
			box(c, f.x, f.y, tab_width, tab_height, 0xfa142323, ed.hover == RollBar + pane ? gold : border);
			pane_grip(c, pane, f.x + 7, f.y + 4, true);
			text(c, f.x + 41, f.y + 9, name, 15, gold, Hd_text::bold);
			ed.buttons.push_back({f.x, f.y, tab_width, tab_height, RollBar + pane});
		}

		std::pair<int, int> screen(int x, int y) {
			int   a, b;
			auto* w = game()->get_win();
			w->game_to_screen(x, y, false, a, b);
			return {a * ed.width / w->get_display_width(), b * ed.height / w->get_display_height()};
		}

		// The library and ghost use the active mod's real indexed sprite frames.
		void stamp(
				Canvas& c, Item id, int x, int y, int w, int h, bool ghost = false, Shape_frame* actual = nullptr,
				double maxscale = 3.0) {
			auto* f = actual ? actual : id.sprite();
			if (!f || f->is_empty()) {
				return;
			}
			int fw = f->get_width(), fh = f->get_height();
			if (fw <= 0 || fh <= 0 || fw > 512 || fh > 512) {
				return;
			}
			Image_buffer8 buffer(fw, fh);
			buffer.fill8(255);
			f->paint(&buffer, f->get_xleft(), f->get_yabove());
			if (!ghost) {
				const double scale = std::min({double(w) / fw, double(h) / fh, maxscale});
				int          dw = std::max(1, int(fw * scale)), dh = std::max(1, int(fh * scale));
				x += (w - dw) / 2;
				y += (h - dh) / 2;
				w = dw;
				h = dh;
			}
			const auto* pal = game()->get_pal();
			const int   mul = pal->get_max_val() == 63 ? 4 : 1;
			for (int j = 0; j < h; ++j) {
				for (int i = 0; i < w; ++i) {
					unsigned k = buffer.get_pixel8(i * fw / w, j * fh / h);
					if (k == 255) {
						continue;
					}
					uint32 rgb = (pal->get_red(k) * mul << 16) | (pal->get_green(k) * mul << 8) | pal->get_blue(k) * mul;
					c.pixel(x + i, y + j, (ghost ? 0xaf000000u : 0xff000000u) | rgb);
				}
			}
		}

		void face_stamp(Canvas& c, int face, int x, int y, int w, int h) {
			if (host() == "Black Gate") {
				auto& file = Shape_manager::get_instance()->get_file(SF_FACES_VGA);
				if (face > 0 && face < file.get_num_shapes()) {
					if (auto* f = file.get_shape(face, 0)) {
						stamp(c, {}, x, y, w, h, false, f, 4.);
					}
				}
				return;
			}
			auto& surface = ed.portraits[face];
			if (!surface) {
				auto  file = get_system_path("<PATCH>/portraits/" + to_string(face) + "-0.png");
				auto* src  = SDL_LoadPNG(file.c_str());
				if (!src) {
					return;
				}
				surface.reset(SDL_ConvertSurface(src, SDL_PIXELFORMAT_ARGB8888), SDL_DestroySurface);
				SDL_DestroySurface(src);
			}
			auto* f = surface.get();
			if (!f) {
				return;
			}
			double scale = std::min(double(w) / f->w, double(h) / f->h);
			int    dw = int(f->w * scale), dh = int(f->h * scale);
			x += (w - dw) / 2;
			y += (h - dh) / 2;
			for (int j = 0; j < dh; j++) {
				auto* row = static_cast<const uint32*>(f->pixels) + (j * f->h / dh) * (f->pitch / sizeof(uint32));
				for (int i = 0; i < dw; i++) {
					c.pixel(x + i, y + j, row[i * f->w / dw]);
				}
			}
		}

		void entry(Canvas& c, int x, int y, int w, int h, int id, const string& hint) {
			const bool active = ed.field == id;
			box(c, x, y, w, h, active && ed.replace ? 0xff34534d : ink, active ? gold : ed.hover == Field + id ? teal : border);
			ed.buttons.push_back({x, y, w, h, Field + id});
			string v = input(id);
			if (active && !ed.replace) {
				v.insert(ed.caret, "|");
			}
			if (v.empty()) {
				text(c, x + 9, y + (h - 16) / 2, hint, 14, muted);
				return;
			}
			int                 rows = h >= 45 ? 2 : 1;
			std::vector<string> lines;
			int                 caret_line = 0;
			while (!v.empty()) {
				size_t end = v.size();
				if (Hd_text::width(v, 14) > w - 18) {
					size_t lo = 1, hi = end;
					while (lo < hi) {
						size_t mid = (lo + hi + 1) / 2;
						if (Hd_text::width(v.substr(0, mid), 14) <= w - 18) {
							lo = mid;
						} else {
							hi = mid - 1;
						}
					}
					end        = lo;
					auto space = v.rfind(' ', end - 1);
					if (space != string::npos && space > end / 2 && rows > 1) {
						end = space + 1;
					}
				}
				if (v.find('|') < end) {
					caret_line = lines.size();
				}
				lines.push_back(v.substr(0, end));
				v.erase(0, end);
			}
			int start = active && !ed.replace ? std::max(0, caret_line - rows + 1) : 0;
			int n     = std::min(rows, int(lines.size()) - start);
			for (int i = 0; i < n; ++i) {
				auto label = lines[start + i];
				if (start + i + 1 < int(lines.size()) && i == n - 1) {
					label = Hd_text::fit(label + "...", 14, w - 18);
				}
				text(c, x + 9, y + (h - n * 17) / 2 + i * 17, label, 14, ivory);
			}
		}

#include "routinepanel.inc"

		void designer(Canvas& c) {
			if (ed.routines) {
				routine_panel(c);
				return;
			}
			auto [x, y] = pane_position(CharacterPane, (ed.width - 960) / 2, (ed.height - 548) / 2, 960, 548);
			const int r = x + 353;
			auto&     p = ed.draft;
			c.rect(0, 0, ed.width, ed.height, 0x91040e10);
			box(c, x, y, 960, 548, 0xff142323, border);
			pane_header(c, CharacterPane, 54);
			text(c, x + 39, y + 14, ed.selected ? "Edit character" : "NPC generator", 21, gold, Hd_text::title);
			button_box(c, x + 210, y + 13, 114, 30, Shuffle, "Roll character");
			c.rect(x + 338, y + 15, 1, 470, border);
			auto selector = [&](int dy, const string& name, int action, const string& value) {
				text(c, x + 22, y + dy + 7, name, 14, muted, Hd_text::bold);
				button_box(c, x + 113, y + dy, 30, 30, action, "<");
				int width = Hd_text::width(value, 15, Hd_text::bold);
				text(c, x + 218 - width / 2, y + dy + 6, value, 15, ivory, Hd_text::bold);
				button_box(c, x + 294, y + dy, 30, 30, action + 1, ">");
			};
			box(c, x + 20, y + 54, 304, 152, ink, border);
			face_stamp(c, p.face, x + 25, y + 60, 124, 140);
			ed.buttons.push_back({x + 22, y + 55, 134, 148, Gallery});
			c.rect(x + 160, y + 65, 1, 130, border);
			constexpr int steps[] = {0, 1, 0, 2};
			int           frame   = ed.preview_dir + (ed.walk_preview ? steps[(SDL_GetTicks() / 185) % 4] : 0);
			stamp(c, {p.body, frame}, x + 168, y + 57, 149, 113, false, People::sprite(p, frame), ed.walk_preview ? 3.4 : 4.2);
			button_box(c, x + 171, y + 173, 68, 26, TurnPreview, "Turn");
			button_box(c, x + 246, y + 173, 68, 26, WalkPreview, ed.walk_preview ? "Stop" : "Preview", ed.walk_preview);
			selector(215, "Portrait", FacePrev, "#" + to_string(p.face));
			button_box(c, x + 21, y + 253, 303, 30, Gallery, ed.gallery ? "Back to dialogue" : "Browse portraits", ed.gallery);
			selector(297, "Head", HeadPrev, People::parts[part_index(p.head)].hair);
			selector(335, "Outfit", BodyPrev, People::parts[part_index(p.body)].outfit);
			selector(373, "Dye", DyePrev, People::dyes[p.dye]);
			selector(411, "Role", RolePrev, People::roles[p.role]);
			button_box(c, x + 21, y + 451, 115, 31, RoutineOpen, "Routine...");
			button_box(
					c, x + 142, y + 451, 182, 31, Wander,
					p.routine.daily                                 ? "Daily schedule"
					: p.routine.slots[0].mode == People::Stationary ? "Stay here"
																	: People::movements[p.routine.slots[0].mode],
					p.routine.moving());
			if (ed.gallery) {
				text(c, r + 4, y + 16, "Portrait library", 22, gold, Hd_text::title);
				int pages = std::max(1, (int(ed.faces.size()) + face_count - 1) / face_count);
				button_box(c, r + 396, y + 14, 38, 30, GalleryBack, "<");
				text(c, r + 454, y + 21, to_string(ed.face_page + 1) + "  /  " + to_string(pages), 14, ivory, Hd_text::bold);
				button_box(c, r + 528, y + 14, 57, 30, GalleryNext, ">");
				for (int i = 0; i < face_count; i++) {
					int id = ed.face_page * face_count + i;
					if (id >= int(ed.faces.size())) {
						break;
					}
					int f = ed.faces[id], a = r + 84 * (i % 7), b = y + 55 + 108 * (i / 7);
					box(c, a, b, 80, 103, ink, p.face == f ? gold : ed.hover == Portrait + i ? teal : border);
					face_stamp(c, f, a + 4, b + 4, 72, 81);
					text(c, a + 26, b + 85, "#" + to_string(f), 12, muted);
					ed.buttons.push_back({a, b, 80, 103, Portrait + i});
				}
			} else {
				text(c, r, y + 19, "Name", 15, gold, Hd_text::bold);
				entry(c, r + 66, y + 12, 207, 33, 0, "Name");
				text(c, r + 304, y + 20, "Built-in topics     name   /   job   /   bye", 14, muted);
				text(c, r, y + 57, "Greeting", 14, teal, Hd_text::bold);
				entry(c, r, y + 79, 585, 49, 1, "First words");
				text(c, r, y + 137, "Job", 14, teal, Hd_text::bold);
				entry(c, r, y + 159, 585, 49, 2, "What do you do?");
				text(c, r, y + 224, "Subject", 14, teal, Hd_text::bold);
				text(c, r + 145, y + 224, "Reply", 14, teal, Hd_text::bold);
				text(c, r + 262, y + 224, "Suggest replaces the reply for that subject", 13, muted);
				for (int i = 0; i < 4; i++) {
					int b = y + 249 + i * 60;
					entry(c, r, b, 136, 51, 3 + 2 * i, "Add subject");
					entry(c, r + 144, b, 357, 51, 4 + 2 * i, "Leave blank for a suggested reply");
					button_box(c, r + 509, b + 8, 76, 34, Suggest + i, "Suggest");
				}
			}
			c.rect(x + 20, y + 495, 920, 1, border);
			string hint = ed.gallery      ? "Select a portrait   /   Wheel to browse"
						  : ed.field >= 0 ? "Type to replace    /    Arrows edit    /    Tab moves to next field"
										  : "Choose a role for sample dialogue. Click any field to rewrite it.";
			text(c, x + 22, y + 514, Hd_text::fit(ed.warning.empty() ? hint : ed.warning, 14, 551), 14, ed.warning.empty() ? muted : red);
			button_box(c, x + 582, y + 504, 110, 34, OnlineHelp, "Online help");
			button_box(c, x + 702, y + 504, 90, 34, LeavePerson, "Cancel");
			button_box(
					c, x + 802, y + 504, 136, 34, ed.gallery ? Gallery : ApplyPerson,
					ed.gallery    ? "Done"
					: ed.selected ? "Apply changes"
								  : "Place NPC",
					true);
		}

		void library(Canvas& c) {
			const int w = 396;
			ed.rows = std::clamp((ed.height - 286) / 84, 3, 7);
			ed.page = std::min(ed.page, last_page());
			int h   = 202 + 84 * ed.rows;
			auto [x, y] = pane_position(ItemsPane, 14, 70, w, h);
			box(c, x, y, w, h);
			ed.buttons.push_back({x, y, w, h, None});
			pane_header(c, ItemsPane, 44);
			text(c, x + 39, y + 10, base_id() ? host() + " items" : "Item library", 21, gold, Hd_text::title);
			text(c, x + 260, y + 17, to_string(ed.filtered.size()) + " frames", 13, muted);
			button_box(c, x + w - 40, y + 8, 30, 27, Cancel, "X");
			box(c, x + 12, y + 46, w - 24, 34, ink, ed.typing ? gold : border);
			ed.buttons.push_back({x + 12, y + 46, w - 24, 34, Search});
			string term = ed.query + (ed.typing ? "|" : "");
			text(c, x + 23, y + 54, term.empty() ? "Search items or shape number    /" : Hd_text::fit(term, 15, w - 76), 15,
				 term.empty() ? muted : ivory);
			if (!ed.query.empty()) {
				button_box(c, x + w - 44, y + 49, 28, 28, Clear, "X");
			}
			for (int i = 0; i < 8; ++i) {
				button_box(c, x + 12 + i % 4 * 94, y + 88 + i / 4 * 31, 90, 27, Group + i, groups[i], ed.category == i);
			}
			if (ed.filtered.empty()) {
				text(c, x + 18, y + 178, "No matches. Try All or clear the search.", 15, muted);
			}
			for (int j = 0; j < per_page(); ++j) {
				int n = ed.page * per_page() + j;
				if (n >= int(ed.filtered.size())) {
					break;
				}
				auto& e = ed.catalog[ed.filtered[n]];
				int   a = x + 12 + j % 4 * 94, b = y + 155 + j / 4 * 84;
				bool  hot = ed.hover == Choose + j;
				box(c, a, b, 90, 80, hot ? 0xff394638 : 0xff1d2d2c, hot ? gold : 0xff354741);
				stamp(c, e.id, a + 5, b + 4, 80, 41);
				text(c, a + 6, b + 46, Hd_text::fit(e.title, 13, 78, Hd_text::bold), 13, hot ? gold : ivory, Hd_text::bold);
				text(c, a + 6, b + 62, Assets::number(e.id.shape) + " / " + to_string(e.id.frame), 12, muted);
				ed.buttons.push_back({a, b, 90, 80, Choose + j});
			}
			button_box(c, x + 12, y + h - 38, 78, 28, PageBack, "< Prev");
			button_box(c, x + w - 90, y + h - 38, 78, 28, PageNext, "Next >");
			const string num = to_string(ed.page + 1) + "  /  " + to_string(last_page() + 1);
			text(c, x + (w - Hd_text::width(num, 14)) / 2, y + h - 33, num, 14, muted);
		}

		void guide(Canvas& c) {
			auto [x, y] = pane_position(HelpPane, ed.width / 2 - 282, ed.height / 2 - 273, 564, 546);
			box(c, x, y, 564, 546);
			ed.buttons.push_back({x, y, 564, 546, None});
			pane_header(c, HelpPane, 54);
			text(c, x + 41, y + 13, "World editor", 24, gold, Hd_text::title);
			button_box(c, x + 370, y + 12, 130, 28, OnlineHelp, "Online help");
			button_box(c, x + 510, y + 12, 38, 28, Help, "X");
			const char* rows[][2] = {
					{        "Right mouse   /   Pause",                                    "Walk   /   Pause or resume the world"},
					{                        "H  /  P",                                 "Terrain height or texture / Middle drag"},
					{                    "F    /    I",                                  "Paint floors or sample an item or tile"},
					{               "B    /    Ctrl+F",                                   "Browse items or search by name and ID"},
					{                     "Left click",                                     "Pick an item, then click to move it"},
					{                         "Arrows",                               "Nudge one tile. Enter applies the preview"},
					{                 "Shift + arrows",                                            "Aim one game pixel at a time"},
					{"D   /   A   /   Shift+A   /   N",                                     "Buildings, animals, enemies or NPCs"},
					{                      "K   /   W", base_id() ? "Layers or world files" : "Layers via the layers.sh launcher"},
					{       "Wheel    /    PgUp, PgDn",                                                "Change lift by one level"},
					{                "R    /    [   ]",                                           "Rotate or switch sprite frame"},
					{          "Ctrl+C    /    Delete",                                         "Copy the selection or remove it"},
					{                    "G    /    E",                                               "Toggle grid or erase mode"},
					{         "Shift+drag  /  Shift+G",                                      "Paint items or change snap spacing"},
					{          "Ctrl+Z    /    Ctrl+Y",                                                    "Undo or redo an edit"},
					{                         "Ctrl+S",                                       "Save a new playable world version"},
					{           "Esc    /    Shift+F8",                                        "Cancel preview or switch to play"}
            };
			int top = y + 55;
			const int step = base_id() ? 22 : 24;
			text(c, x + 20, top, "Ctrl+Space", 14, teal, Hd_text::bold);
			text(c, x + 211, top, "Roll up or restore   /   Add Shift to reset", 14, ivory);
			top += step;
			if (base_id()) {
				text(c, x + 20, top, "M · Group select", 14, teal, Hd_text::bold);
				text(c, x + 211, top, "Click to toggle items. Drag a box. Shift-drag adds.", 14, ivory);
				top += step;
				text(c, x + 20, top, "U", 14, teal, Hd_text::bold);
				text(c, x + 211, top, "Open the prefab library", 14, ivory);
				top += step;
			}
			for (const auto& row : rows) {
				text(c, x + 20, top, row[0], 14, teal, Hd_text::bold);
				text(c, x + 211, top, row[1], 14, ivory);
				top += step;
			}
			text(c, x + 20, top, base_id() ? "J    /    T    /    Double-click" : "T    /    Double-click", 14, teal,
				 Hd_text::bold);
			text(c, x + 211, top,
				 base_id() ? "Create egg / Toggle eggs / Inspect or edit" : "Show or hide eggs / Inspect a trigger", 14, ivory);
		}

		void swatch(Canvas& c, Item id, int x, int y, int w, int h, bool ghost) {
			auto* f = id.sprite();
			if (!f || f->is_rle() || !f->get_data()) {
				return;
			}
			const auto* pal = game()->get_pal();
			const int   mul = pal->get_max_val() == 63 ? 4 : 1;
			for (int j = 0; j < h; ++j) {
				for (int i = 0; i < w; ++i) {
					const auto   k     = f->get_data()[(j * 8 / h) * 8 + i * 8 / w];
					const uint32 color = (pal->get_red(k) * mul << 16) | (pal->get_green(k) * mul << 8) | pal->get_blue(k) * mul;
					c.pixel(x + i, y + j, (ghost ? 0x99000000u : 0xff000000u) | color);
				}
			}
		}

		string tile_caption(Item id) {
			static const char* const parts[] = {"Upper left", "Top edge",   "Upper right", "Left edge",  "Centre",
												"Right edge", "Lower left", "Bottom edge", "Lower right"};
			if (ed.floor_tab == 1) {
				for (const auto& rug : rugs) {
					if (id.shape != rug.shape) {
						continue;
					}
					for (int i = 0; i < 9; ++i) {
						if (id.frame == rug.frames[i]) {
							return string(rug.name) + "    /    " + parts[i];
						}
					}
				}
			}
			return label(id.shape);
		}

		void floor_library(Canvas& c) {
			const int w = 704, h = std::min(550, ed.height - 78);
			auto [x, y] = pane_position(FloorsPane, (ed.width - w) / 2, 63 + (ed.height - 63 - h) / 2, w, h);
			box(c, x, y, w, h);
			ed.buttons.push_back({x, y, w, h, None});
			pane_header(c, FloorsPane);
			text(c, x + 40, y + 12, base_id() ? host() + " floors" : "Floor library", 24, gold, Hd_text::title);
			button_box(c, x + w - 46, y + 11, 30, 27, FloorBook, "X");
			for (int i = 0; i < int(std::size(tabs)); ++i) {
				button_box(c, x + 17 + i * 112, y + 52, 107, 30, FloorTab + i, tabs[i], ed.floor_tab == i);
			}
			const int top = y + 122;
			if (ed.floor_tab == 0) {
				constexpr const char* collections[] = {"Classic weaves", "Dyed fringe", "Diamond weave"};
				text(c, x + 18, y + 92,
					 string(collections[ed.floor_page]) + "    /    Drag a rectangle. Edges and corners fit automatically.", 14,
					 muted);
				int row = (h - 176) / 2;
				for (int slot = 0; slot < 6; ++slot) {
					int j = ed.floor_page * 6 + slot;
					if (j == 0 && (!SDL_getenv("RELIT_TASSELS") || art().get_num_frames(47) < 32)) {
						continue;
					}
					int  a = x + 17 + (j % 3) * 224, b = top + (slot / 3) * row;
					bool hot = ed.hover == RugStyle + j || (ed.pattern == Fitted && ed.rug == j);
					box(c, a, b, 218, row - 7, hot ? 0xff304e45 : 0xff1d2d2c, hot ? gold : 0xff41534b);
					int size = std::min(24, (row - 55) / 5);
					for (int v = 0; v < 5; ++v) {
						for (int u = 0; u < 7; ++u) {
							swatch(c, rug_tile(j, {0, 0, 6, 4}, u, v), a + (218 - 7 * size) / 2 + u * size,
								   b + (row - 40 - 5 * size) / 2 + v * size, size, size, false);
						}
					}
					string title = rugs[j].name;
					text(c, a + (218 - Hd_text::width(title, 15, Hd_text::bold)) / 2, b + row - 37, title, 15, hot ? gold : ivory,
						 Hd_text::bold);
					ed.buttons.push_back({a, b, 218, row - 7, RugStyle + j});
				}
				text(c, x + 18, y + h - 37, "Individual borders and corners are in Trim & tiles.", 14, teal);
				if (floor_last_page()) {
					button_box(c, x + w - 256, y + h - 45, 78, 30, FloorBack, "< Prev");
					text(c, x + w - 162, y + h - 38, to_string(ed.floor_page + 1) + " / " + to_string(floor_last_page() + 1), 14,
						 ivory);
					button_box(c, x + w - 99, y + h - 45, 78, 30, FloorNext, "Next >");
				}
				return;
			}
			const bool   loose = ed.floor_tab == 5;
			const string hint  = loose ? "Rugs and sections are separate objects. Pick, move or remove them like furniture."
									   : "Choose an exact tile to repeat. The numbers below each swatch are shape and frame.";
			text(c, x + 18, y + 92, hint, 14, muted);
			const int row     = (h - 179) / 4;
			string    details = to_string(ed.pieces.size()) + (loose ? " pieces" : " tiles");
			for (int i = 0; i < tiles_per_page; ++i) {
				int n = ed.floor_page * tiles_per_page + i;
				if (n >= int(ed.pieces.size())) {
					break;
				}
				Item       id = ed.pieces[n];
				int        a = x + 17 + (i % 8) * 84, b = top + (i / 8) * row;
				const bool hot = ed.hover == Piece + i;
				if (hot) {
					details = tile_caption(id);
				}
				box(c, a, b, 78, row - 6, hot ? 0xff304e45 : 0xff1d2d2c, hot ? gold : 0xff41534b);
				const int size = std::min(row - 36, 56);
				if (loose) {
					stamp(c, id, a + 5, b + 5, 68, size);
				} else {
					swatch(c, id, a + (78 - size) / 2, b + 5, size, size, false);
				}
				const auto title = to_string(Assets::id(id.shape)) + " / " + to_string(id.frame);
				text(c, a + (78 - Hd_text::width(title, 13)) / 2, b + row - 26, title, 13, hot ? gold : ivory);
				ed.buttons.push_back({a, b, 78, row - 6, Piece + i});
			}
			text(c, x + 18, y + h - 36, details, 14, teal);
			button_box(c, x + w - 256, y + h - 43, 78, 29, FloorBack, "< Prev");
			text(c, x + w - 162, y + h - 36, to_string(ed.floor_page + 1) + " / " + to_string(floor_last_page() + 1), 14, ivory);
			button_box(c, x + w - 99, y + h - 43, 78, 29, FloorNext, "Next >");
		}

		void floor_preview(Canvas& c) {
			if (ed.over_ui && !ed.pinned) {
				return;
			}
			const auto area = floor_rect();
			if (!area.valid()) {
				return;
			}
			for (int y = area.y0; y <= area.y1; ++y) {
				for (int x = area.x0; x <= area.x1; ++x) {
					int gx, gy;
					game()->get_shape_location(Tile_coord(x, y, 0), gx, gy);
					auto [a, b]       = screen(gx - 7, gy - 7);
					auto [u, v]       = screen(gx + 1, gy + 1);
					const auto target = paint_target(area, x, y);
					const bool ok     = safe_floor(ground(x, y)) && game()->get_main_actor()->get_lift() == 0;
					if (!ed.sampling && ok) {
						swatch(c, target, a, b, u - a, v - b, true);
					}
					const auto color = ok ? (ed.sampling ? gold : teal) : red;
					if (!ok || y == area.y0) {
						c.rect(a, b, u - a, 2, color);
					}
					if (!ok || y == area.y1) {
						c.rect(a, v - 2, u - a, 2, color);
					}
					if (!ok || x == area.x0) {
						c.rect(a, b, 2, v - b, color);
					}
					if (!ok || x == area.x1) {
						c.rect(u - 2, b, 2, v - b, color);
					}
				}
			}
		}

		void floor_panel(Canvas& c) {
			const int y = ed.panels.frames[OptionsPane].y, w = ed.width - 28;
			box(c, 14, y, w, 124);
			ed.buttons.push_back({14, y, w, 124, None});
			const auto   area = floor_rect();
			const string size = to_string(area.x1 - area.x0 + 1) + " x " + to_string(area.y1 - area.y0 + 1);
			pane_header(c, OptionsPane, 37);
			text(c, 52, y + 11, ed.sampling ? "SAMPLE" : "FLOOR", 12, teal, Hd_text::bold);
			text(c, 118, y + 10, Hd_text::fit(floor_name(), 15, 166, Hd_text::bold), 15, ivory, Hd_text::bold);
			text(c, 296, y + 11, "X " + to_string(ed.pos.tx) + "    Y " + to_string(ed.pos.ty) + "      " + size, 14, gold);
			string hint = ed.sampling            ? "Click a floor to copy its exact tile"
						  : ed.pattern == Fitted ? "Drag a carpet   /   Minimum 2 x 2"
												 : "Click or drag a rectangle    /    I samples";
			if (game()->get_main_actor()->get_lift() != 0) {
				hint = "Stand at ground level to edit the floor";
			} else if (!area.valid()) {
				hint = "Choose an area up to 64 x 64 tiles";
			}
			if (ed.width >= 950) {
				text(c, 506, y + 11, Hd_text::fit(hint, 14, ed.width - 715), 14, muted);
			}
			button_box(c, ed.width - 194, y + 5, 168, 28, FloorBook, "Floor library    L", true);
			const int step = (w - 20) / 11;
			for (int i = 0; i <= Sample; ++i) {
				const int x      = 25 + i * step;
				const int act    = (i == Sample && (!ed.sample || ed.pattern == Sample)) ? SampleTool : Surface + i;
				bool      active = ed.sampling ? i == Sample : i == ed.pattern;
				box(c, x, y + 37, step - 4, 77,
					active            ? 0xff304e45
					: ed.hover == act ? 0xff394638
									  : 0xff1d2d2c,
					active ? gold : 0xff41534b);
				const int center = x + (step - 4) / 2;
				if (i != Sample || ed.sample) {
					for (int v = 0; v < 2; ++v) {
						for (int u = 0; u < 3; ++u) {
							swatch(c, floor_tile(i, u, v), center - 30 + 20 * u, y + 44 + v * 20, 20, 20, false);
						}
					}
				} else {
					text(c, center - 5, y + 50, "+", 22, teal);
				}
				string name = surfaces[i];
				text(c, center - Hd_text::width(name, 14, Hd_text::bold) / 2, y + 89, name, 14, active ? gold : ivory,
					 Hd_text::bold);
				ed.buttons.push_back({x, y + 37, step - 4, 77, act});
			}
		}

		void house_card(Canvas& c, int x, int y, int size, int home) {
			const auto& plan = homes[home];
			const int   w = plan.width, h = plan.depth;
			const int   scale  = std::max(1, size / (std::max(w, h) + 3));
			int         origin = x - w * scale / 2, top = y - h * scale / 2 + scale;
			for (int v = 0; v < h; ++v) {
				for (int u = 0; u < w; ++u) {
					swatch(c, house_floor(plan, w - 1 - u, h - 1 - v, u, v), origin + u * scale, top + v * scale, scale, scale,
						   false);
				}
			}
			auto parts = house(home, ed.covered, ed.furnished);
			// Put the near walls in front of the fittings in miniature, too.
			std::stable_sort(parts.begin(), parts.end(), [](const auto& a, const auto& b) {
				auto depth = [](const Part& p) {
					if (p.at.tz == 5) {
						return 2;
					}
					return (p.at.tx == 0 || p.at.ty == 0) ? 1 : 0;
				};
				return depth(a) < depth(b);
			});
			for (auto& p : parts) {
				auto* f = p.id.sprite();
				if (!f) {
					continue;
				}
				int ax = origin + (w + p.at.tx) * scale - p.at.tz * scale / 2;
				int ay = top + (h + p.at.ty) * scale - p.at.tz * scale / 2;
				int fw = std::max(1, f->get_width() * scale / 8), fh = std::max(1, f->get_height() * scale / 8);
				stamp(c, p.id, ax - (f->get_xleft() + 1) * scale / 8, ay - (f->get_yabove() + 1) * scale / 8, fw, fh);
			}
		}

		void builder_panel(Canvas& c) {
			const int w = 756, h = std::min(552, ed.height - 78);
			auto [x, y] = pane_position(BuildPane, (ed.width - w) / 2, 63 + (ed.height - 63 - h) / 2, w, h);
			box(c, x, y, w, h);
			ed.buttons.push_back({x, y, w, h, None});
			pane_header(c, BuildPane);
			text(c, x + 40, y + 12, "Build & populate", 24, gold, Hd_text::title);
			button_box(c, x + w - 46, y + 11, 30, 27, Cancel, "X");
			for (int i = 0; i < int(std::size(sections)); ++i) {
				button_box(c, x + 17 + i * 91, y + 52, 86, 30, BuildTab + i, sections[i], ed.build_tab == i);
			}
			constexpr const char* hints[]
					= {"Choose a plan, then click clear ground. Each build takes one undo.",
					   "Use R to turn a wall. Short sections and posts let you close gaps.",
					   "Standard windows include a sill. Mount separate shutters at lift 2.",
					   "Place an unlocked door in a four-tile gap. Use R to change its direction.",
					   "Roof sections start at lift 5. Use the wheel to adjust their height.",
					   "Fences, posts, pillars, chimneys and other outdoor details.",
					   "Place a live animal on dry ground. Only animals added with the editor can be moved or removed.",
					   "Hostile on placement. Pause to arrange an encounter safely."};
			if (ed.build_tab == Houses) {
				constexpr const char* groups[] = {"Classic plans", "Village homes", "Village trades", "Town buildings"};
				text(c, x + 18, y + 92, groups[ed.floor_page], 15, teal, Hd_text::bold);
				text(c, x + 177, y + 92,
					 ed.floor_page ? "Toggle the roof to see inside. One undo removes the whole build." : hints[Houses], 14, muted);
			} else {
				text(c, x + 18, y + 92,
					 string(hints[ed.build_tab]) + (base_id() && ed.build_tab == Enemies ? " Use J for trigger eggs." : ""), 14,
					 muted);
			}
			int top = y + 122;
			if (ed.build_tab == Houses) {
				const int row = (h - 180) / 2;
				for (int j = 0; j < 4; ++j) {
					int        a = x + 17 + j % 2 * 364, b = top + j / 2 * row;
					const bool hot = ed.hover == BuildChoice + j;
					box(c, a, b, 357, row - 7, hot ? 0xff304e45 : 0xff1d2d2c, hot ? gold : 0xff41534b);
					int         index = ed.floor_page * 4 + j;
					const auto& plan  = homes[index];
					house_card(c, a + 92, b + row / 2 - 4, row - 32, index);
					int t = b + row / 2 - 43;
					text(c, a + 176, t, Hd_text::fit(plan.name, 17, 175, Hd_text::bold), 17, ivory, Hd_text::bold);
					text(c, a + 176, t + 28, dimensions(plan) + " tiles", 15, teal);
					text(c, a + 176, t + 54, string(plan.stone ? "Stone" : "Timber") + "   /   " + surfaces[plan.floor], 14, muted);
					ed.buttons.push_back({a, b, 357, row - 7, BuildChoice + j});
				}
			} else {
				int row = (h - 180) / 3;
				for (int j = 0; j < build_page_size; ++j) {
					const int n = ed.floor_page * build_page_size + j;
					if (n >= int(ed.pieces.size())) {
						break;
					}
					const auto id = ed.pieces[n];
					int        a = x + 17 + j % 5 * 145, b = top + j / 5 * row;
					bool       hot = ed.hover == BuildChoice + j;
					box(c, a, b, 139, row - 6, hot ? 0xff304e45 : 0xff1d2d2c, hot ? gold : 0xff41534b);
					stamp(c, id, a + 6, b + 4, 127, row - 56);
					const string name = (id.shape == 438 || id.shape == 732) ? "Window + sill" : label(id.shape);
					text(c, a + 9, b + row - 47, Hd_text::fit(name, 14, 123, Hd_text::bold), 14, hot ? gold : ivory, Hd_text::bold);
					text(c, a + 9, b + row - 26,
						 to_string(id.shape) + " / " + to_string(id.frame) + "     " + to_string(id.w()) + " x "
								 + to_string(id.h()),
						 13, muted);
					ed.buttons.push_back({a, b, 139, row - 6, BuildChoice + j});
				}
			}
			if (ed.build_tab == Enemies) {
				button_box(c, x + 17, y + h - 45, 154, 30, PauseWorld, ed.paused ? "Resume world" : "Pause world", ed.paused);
				text(c, x + 185, y + h - 39, "Evil alignment    /    Combat", 14, muted);
			} else if (ed.build_tab == Animals) {
				button_box(
						c, x + 17, y + h - 45, 184, 30, RoamToggle, ed.roam ? "Behaviour   /   Roam" : "Behaviour   /   Stay",
						ed.roam);
			} else {
				button_box(c, x + 17, y + h - 45, 175, 30, StructuralPick, "Edit building parts");
				if (ed.build_tab == Houses) {
					button_box(c, x + 204, y + h - 45, 145, 30, RoofToggle, ed.covered ? "Include roof" : "Open top", ed.covered);
					if (ed.floor_page) {
						button_box(
								c, x + 356, y + h - 45, 125, 30, FurnishToggle, ed.furnished ? "Furnished" : "Unfurnished",
								ed.furnished);
					}
				}
			}
			if (floor_last_page() > 0) {
				button_box(c, x + w - 256, y + h - 45, 78, 30, FloorBack, "< Prev");
				text(c, x + w - 162, y + h - 38, to_string(ed.floor_page + 1) + " / " + to_string(floor_last_page() + 1), 14,
					 ivory);
				button_box(c, x + w - 99, y + h - 45, 78, 30, FloorNext, "Next >");
			}
		}

		void kit_preview(Canvas& c) {
			const int w = ed.home >= 0 ? homes[ed.home].width : ed.brush.w();
			const int h = ed.home >= 0 ? homes[ed.home].depth : ed.brush.h();
			int       x, y;
			game()->get_shape_location(ed.pos, x, y);
			auto [a, b] = screen(x + 1 - w * 8, y + 1 - h * 8);
			auto [u, v] = screen(x + 1, y + 1);
			Blocker blocker;
			uint32  col = placement(&blocker) == Space::free ? teal : red;
			c.rect(a, b, u - a, v - b, (col & 0xffffff) | 0x44000000u);
			for (const auto& part : layout()) {
				auto* f = part.id.sprite();
				if (!f) {
					continue;
				}
				// The finished floor levels the site. Project the whole kit from
				// its anchor so slopes do not pull the roof sections apart.
				const int lift = 4 * part.at.tz;
				const int left = x + part.at.tx * c_tilesize - lift - f->get_xleft();
				const int top  = y + part.at.ty * c_tilesize - lift - f->get_yabove();
				auto [sx, sy] = screen(left, top);
				auto [ex, ey] = screen(left + f->get_width(), top + f->get_height());
				stamp(c, part.id, sx, sy, ex - sx, ey - sy, true);
			}
			line_box(c, a, b, u - a, v - b, col, 2);
			if (ed.home >= 0) {
				c.rect((a + u) / 2 - 18, v - 3, 36, 6, gold);
				if (blocker.tile) {
					game()->get_shape_location(*blocker.tile, x, y);
					auto [l, t]      = screen(x - 7, y - 7);
					auto [r, bottom] = screen(x + 1, y + 1);
					c.rect(l, t, r - l, bottom - t, 0xccac1919);
					line_box(c, l, t, r - l, bottom - t, ivory, 2);
					text(c, (l + r) / 2 - 3, (t + bottom) / 2 - 9, "!", 16, ivory, Hd_text::bold);
				}
			}
		}

#include "heightpanel.inc"

		void preview(Canvas& c) {
			if (ed.floor_book || ed.library || ed.help) {
				return;
			}
			if (ed.grid) {
				for (int y = 0; y < game()->get_height() + 8; y += 8) {
					for (int x = 0; x < game()->get_width() + 8; x += 8) {
						int gx, gy;
						game()->get_shape_location(
								Tile_coord(game()->screen_tile_x(x), game()->screen_tile_y(y), ed.pos.tz), gx, gy);
						auto [a, b] = screen(gx - 7, gy - 7);
						auto [u, v] = screen(gx + 1, gy + 1);
						line_box(c, a, b, u - a, v - b, 0x52ecdaa5);
					}
				}
			}
			if (ed.sculpt.active) {
				height_preview(c);
				return;
			}
			if (ed.floors) {
				floor_preview(c);
				return;
			}
			if (kit()) {
				kit_preview(c);
				return;
			}
			if (ed.over_ui && !ed.pinned && !ed.brush) {
				return;
			}
			auto* obj = ed.selected ? ed.selected.get() : game()->find_object(ed.mx, ed.my);
			if (editable(obj)) {
				auto r      = game()->get_shape_rect(obj);
				auto [a, b] = screen(r.x, r.y);
				auto [u, v] = screen(r.x + r.w, r.y + r.h);
				line_box(c, a - 1, b - 1, u - a + 2, v - b + 2, ed.erase ? red : gold, 2);
			}
			if (!ed.brush) {
				return;
			}
			int x, y;
			game()->get_shape_location(ed.pos, x, y);
			const Item i = ed.brush;
			for (auto p : ed.trail) {
				int gx, gy;
				game()->get_shape_location(p, gx, gy);
				auto* f = i.sprite();
				gx -= f->get_xleft();
				gy -= f->get_yabove();
				auto [l, t]      = screen(gx, gy);
				auto [r, bottom] = screen(gx + f->get_width(), gy + f->get_height());
				stamp(c, i, l, t, r - l, bottom - t, true, f);
			}
			auto [a, b]  = screen(x + 1 - i.w() * 8, y + 1 - i.h() * 8);
			auto [u, v]  = screen(x + 1, y + 1);
			auto   state = placement();
			uint32 col   = state == Space::free ? teal : red;
			c.rect(a, b, u - a, v - b, (col & 0xffffff) | 0x44000000u);
			if (!ed.selected || ed.source.tile != ed.pos || ed.source.frame != i.frame) {
				auto* f = npc_brush() ? People::sprite(ed.placing ? ed.draft : *person(ed.selected.get()), i.frame) : i.sprite();
				if (!f) {
					return;
				}
				int left = x - f->get_xleft(), top = y - f->get_yabove();
				auto [sx, sy]     = screen(left, top);
				auto [endx, endy] = screen(left + f->get_width(), top + f->get_height());
				stamp(c, i, sx, sy, endx - sx, endy - sy, true, f);
			}
			line_box(c, a, b, u - a, v - b, col, 2);
			c.rect(u - 5, v - 5, 8, 8, col);
		}

#include "layerpanel.inc"
#include "prefabpanel.inc"
#include "projectpanel.inc"
#include "worldpanel.inc"

// Egg destination selection uses the travel panel.
#include "worldeggs.inc"

#include "worldplayer.inc"

		void editor_notice(Canvas& c) {
			int w = ed.width;
			if (SDL_GetTicks() < ed.until) {
				const int width = Hd_text::width(ed.message, 15, Hd_text::bold) + 30;
				int       x     = ed.sidebar ? (w - width) / 2 : w - width - 20;
				box(c, x, 70, width, 37, ink, teal);
				text(c, x + 15, 79, ed.message, 15, teal, Hd_text::bold);
			}
		}

		void draw(Canvas& c) {
			ed.buttons.clear();
			ed.eggs.clear();
			if (!authoring) {
				if (ed.worlds) {
					player_panel(c);
				} else {
					editor_notice(c);
				}
				return;
			}
			if (ed.tools || ed.closing) {
				project_panel(c);
				editor_notice(c);
				return;
			}
			if (!ed.active && !ed.worlds) {
				if (SDL_GetTicks() < ed.until) {
					string msg   = Hd_text::fit(ed.message, 15, ed.width - 110, Hd_text::bold);
					int    width = Hd_text::width(msg, 15, Hd_text::bold) + 34;
					box(c, (ed.width - width) / 2, 70, width, 37, ink, teal);
					text(c, (ed.width - width) / 2 + 17, 79, msg, 15, teal, Hd_text::bold);
				}
				return;
			}
			auto  front  = front_panel();
			auto& layout = ed.panels;
			if (layout.folded && layout.folded != front && !(front == ToolsPane && layout.folded == OptionsPane)) {
				layout.folded = NoPane;
			}
			if (folded_dialog()) {
				folded_tab(c, layout.folded);
				return;
			}
			bool layer_dialog = ed.worlds && ed.managing && ed.manager.page == Page::Library;
			if (ed.worlds && (!layer_dialog || !ed.active)) {
				if (layer_dialog) {
					layer_panel(c);
				} else {
					world_panel(c);
				}
				return;
			}
			if (ed.designer) {
				designer(c);
				return;
			}
			if (ed.egg_dialog()) {
				egg_panel(c);
				return;
			}
			if (ed.group.mode == SelectionMode::Library || ed.group.mode == SelectionMode::Name) {
				prefab_panel(c);
				editor_notice(c);
				return;
			}
			if (!layer_dialog) {
				preview(c);
				if (ed.group.mode != SelectionMode::Off) {
					group_preview(c);
				}
			}
			Object hovered_egg;
			if (!layer_dialog && ed.show_eggs && !ed.sculpt.active && !ed.brush && !ed.erase && !ed.floors && !ed.library
				&& !ed.floor_book && !ed.help) {
				hovered_egg = draw_eggs(c);
			}
			const int w = ed.width, h = ed.height;
			if (layout.folded == ToolsPane) {
				folded_tab(c, ToolsPane);
				editor_notice(c);
				return;
			}
			toolbar(c);
			int options_height = ed.group.mode != SelectionMode::Off ? 82
								 : ed.sculpt.active                  ? (ed.sculpt.texture ? 124 : 86)
								 : ed.floors                         ? 124
								 : ed.brush                          ? 82
																	 : 48;
			if (layout.folded != OptionsPane) {
				pane_position(OptionsPane, 14, h - options_height - 10, w - 28, options_height);
			}
			if (layout.folded == OptionsPane) {
				folded_tab(c, OptionsPane);
			} else if (ed.group.mode != SelectionMode::Off) {
				group_toolbar(c);
			} else if (ed.floor_book) {
				if (ed.builder) {
					builder_panel(c);
				} else {
					floor_library(c);
				}
			} else if (ed.library) {
				library(c);
			} else if (ed.sculpt.active) {
				height_panel(c);
			} else if (ed.floors) {
				floor_panel(c);
			} else {
				int y = layout.frames[OptionsPane].y;
				box(c, 14, y, w - 28, options_height);
				ed.buttons.push_back({14, y, w - 28, options_height, None});
				pane_header(c, OptionsPane, 42);
				auto*  o    = ed.selected ? ed.selected.get() : game()->find_object(ed.mx, ed.my);
				Item   id   = ed.brush ? ed.brush : editable(o) ? item(o) : Item{};
				string mode = kit() ? "BUILD" : ed.selected ? "MOVE" : ed.brush ? "PLACE" : ed.erase ? "ERASE" : "PICK";
				text(c, 52, y + 14, mode, 13, ed.erase ? red : teal, Hd_text::bold);
				string info = id ? label(id.shape) + "   #" + Assets::number(id.shape) + " / " + to_string(id.frame) + "    "
											  + to_string(id.w()) + " x " + to_string(id.h())
								 : "";
				if (ed.home >= 0) {
					info = string(homes[ed.home].name) + "    " + dimensions(homes[ed.home]);
				} else if (ed.window) {
					info = "Window with sill";
				} else if (ed.masonry && !id) {
					info = "Building parts";
				}
				if (ed.placing) {
					info = ed.draft.name + "    /    NPC";
				} else if (auto* p = person(o); p && (!ed.brush || ed.selected)) {
					info = p->name + "    /    " + People::roles[p->role];
				}
				Tile_coord t = (!ed.brush && id) ? o->get_tile() : ed.pos;
				if (hovered_egg) {
					t    = egg_tile(hovered_egg);
					info = string(egg_classes[hovered_egg->as_egg()->get_type()].name) + " egg";
				}
				text(c, 114, y + 13, Hd_text::fit(info, 15, 255), 15, ivory);
				text(c, 378, y + 14,
					 "Map " + to_string(ed.map) + "     X " + to_string(t.tx) + "    Y " + to_string(t.ty) + "    Lift "
							 + to_string(t.tz),
					 14, gold);
				string hint = repeatable() ? "Shift+drag paints   /   I samples   /   Shift+G snaps"
							  : ed.brush   ? "Arrows nudge    Enter applies    Esc cancels"
							  : ed.paused  ? "World paused    Resume to walk"
										   : "Click to pick    Right mouse walks    F1 help";
				if (ed.home >= 0) {
					hint = "Gold mark shows the entrance";
				}
				if (ed.masonry && !ed.brush) {
					hint = "Pick a building part    Esc ends";
				}
				Blocker blocker;
				if (ed.brush && placement(ed.home >= 0 ? &blocker : nullptr) != Space::free) {
					hint = ed.home >= 0 ? Hd_text::fit(blocker.describe(), 14, 310) : "Blocked    /    Adjust position or lift";
				}
				if (ed.erase) {
					hint = "Click to remove    Ctrl+Z undoes    Esc ends";
				}
				if (base_id() && o && (!ed.brush || ed.selected) && !ed.erase) {
					auto owner = ed.owners.find(o);
					if (owner != ed.owners.end()) {
						hint = Hd_text::fit(ed.stack.layers[owner->second].name, 14, 150) + "    /    K to change layer";
					} else if (ed.selected && !ed.changes.empty()) {
						hint = "Enter applies    K opens Layers";
					}
				}
				if (base_id() && !ed.brush && !ed.erase && !ed.placing_egg) {
					const int left = std::max(620, w - 494);
					if (ed.hover == SelectArea) {
						hint = "Click items or drag a box";
					} else if (hovered_egg) {
						hint = "Double-click to inspect egg";
					} else if (!ed.paused && !ed.masonry && !ed.owners.count(o)) {
						hint = "Right mouse walks    F1 help";
					}
					text(c, left, y + 14, Hd_text::fit(hint, 14, w - 190 - left), 14, muted);
					button_box(c, w - 178, y + 8, 152, 32, SelectArea, "Group select   M");
				} else {
					text(c, w - 332, y + 14,
						 ed.placing_egg ? "Click to place egg    Esc cancels"
						 : hovered_egg  ? "Double-click to inspect    T hides eggs"
										: hint,
						 14, muted);
				}
				if (ed.brush) {
					int  bx = 26;
					auto b  = [&](int width, int id, const string& s, bool on = false) {
						button_box(c, bx, y + 41, width, 30, id, s, on);
						bx += width + 6;
					};
					if (ed.home >= 0) {
						b(128, RoofToggle, ed.covered ? "Roof on    R" : "Roof off    R", ed.covered);
						b(95, Prev, "[ Previous");
						b(86, Next, "Next ]");
						if (homes[ed.home].room != Interior::Empty) {
							b(132, FurnishToggle, ed.furnished ? "Furnished" : "Unfurnished", ed.furnished);
						}
						if (bx + 115 < w - 229) {
							b(115, FindSite, "Find site   S");
						} else {
							b(66, FindSite, "Site S");
						}
					} else if (npc_brush()) {
						b(92, Rotate, "Face    R");
						b(120, PeopleTool, "Edit NPC   N");
					} else if (beast(ed.brush.shape)) {
						b(92, Rotate, "Face    R");
						if (enemy(ed.brush.shape)) {
							b(158, PauseWorld, ed.paused ? "Resume world" : "Pause world", ed.paused);
						} else if (!ed.selected) {
							b(128, RoamToggle, ed.roam ? "Roam" : "Stay", ed.roam);
						}
					} else {
						b(91, Rotate, "Rotate   R");
						b(65, Prev, "[ Prev");
						b(65, Next, "Next ]");
						b(61, Lower, "Lift -");
						b(61, Raise, "Lift +");
						if (category(ed.brush.shape) < 0) {
							b(99, Auto, "Auto lift", ed.automatic);
						}
					}
					if (ed.selected) {
						b(65, Copy, "Copy");
						b(78, Remove, "Remove");
					}
					if (!ed.selected && bx + 93 < w - 229) {
						b(90, CycleSnap, "Snap " + to_string(ed.snap));
					}
					button_box(c, w - 229, y + 41, 94, 30, Cancel, "Cancel");
					button_box(c, w - 128, y + 41, 102, 30, Confirm, ed.selected ? "Apply" : "Place", true);
				}
			}
			if (layer_dialog) {
				layer_panel(c);
				return;
			}
			if (editing_details()) {
				details_sidebar(c);
			}
			if (editing_layers()) {
				layer_sidebar(c);
			}
			if (ed.help) {
				guide(c);
			}
			if (ed.menu) {
				tool_menu(c);
				return;
			}
			editor_notice(c);
		}

		void drop_layer() {
			if (ed.layer >= 0 && game()) {
				game()->destroy_layer(ed.layer);
				ed.layer = -1;
				game()->set_painted();
			}
		}
	}    // namespace

	const GroundPaint* ground_paint(int map, int cx, int cy) {
		return ed.has_paint ? resolve_paint(map, cx, cy) : nullptr;
	}

	// IREG and actor records are part of a normal save. Store the campaign's
	// original placements there so restoring a game can apply a world exactly
	// once. Terrain and IFIX are never written by an ordinary save.
	void write_base(const std::function<void()>& write) {
		if (!base_id() || (!authoring && ed.active_world.empty())) {
			write();
			return;
		}
		auto                net   = live_changes();
		const bool         dirty = ed.dirty;
		std::vector<Delta*> restore;
		auto               resume = [&]() {
			for (auto it = restore.rbegin(); it != restore.rend(); ++it) {
				if ((*it)->edit.egg) {
					install_delta(**it, true);
				} else {
					apply((*it)->edit, true);
				}
			}
			ed.dirty = dirty;
		};
		try {
			for (auto& d : net) {
				auto& e = d.edit;
				if (e.egg) {
					// Only the original trigger belongs in the game save.
					install_delta(d, false);
					restore.push_back(&d);
					continue;
				}
				if (!e.object || !dynamic_cast<Ireg_game_object*>(e.object.get())) {
					continue;
				}
				if (e.after.present) {
					// Inventory in a new container belongs to the game save.
					// Keep the entire container so its contents cannot be lost.
					if (!e.object->get_chunk() || e.object->get_owner()
						|| (!e.before.present && !empty_container(e.object.get()))) {
						continue;
					}
					e.after.tile  = e.object->get_tile();
					e.after.frame = e.object->get_framenum();
				}
				apply(e, false);
				restore.push_back(&d);
			}
			write();
		} catch (...) {
			resume();
			throw;
		}
		resume();
	}

	void request_manager() {
		request_open = true;
	}

	// Optional, length-delimited extension after the ordinary GWINDAT records.
	constexpr uint32 world_tag = 0x31574c52;    // RLW1

	void write_world(ODataSource& out) {
		if (!base_id() || !ed.started || (!authoring && ed.active_world.empty() && startup_file(startup.play).empty())) {
			return;
		}
		SavedWorld saved;
		if (ed.manager.page == Page::Restore) {
			saved = pending_world;
		} else {
			try {
				std::ostringstream buffer;
				const bool         preview = ed.manager.page == Page::Preview;
				auto               stack   = preview ? ed.manager.before : saved_snapshot();
				encode_stack(buffer, stack);
				saved = {ed.active_world, buffer.str(), authoring && modified_world()};
				// Keep play progress out of the authored file and its comparison.
				for (const auto& layer : stack.layers) {
					for (const auto& d : layer.data) {
						if (d.edit.egg) {
							saved.egg_states.push_back(static_cast<char>(d.edit.egg_state));
							if (d.edit.egg->profile) {
								// 12 bits per horizontal coordinate, eight for lift.
								uint32 pos = 0xffffffffu;
								if (d.edit.spawned) {
									auto t = *d.edit.spawned;
									pos    = uint32(t.tx) | (uint32(t.ty) << 12) | (uint32(t.tz) << 24);
								}
								for (int shift = 0; shift < 32; shift += 8) {
									saved.egg_states.push_back(static_cast<char>(pos >> shift));
								}
							}
						}
					}
				}
			} catch (const std::exception& e) {
				notice(string("Game saved without world snapshot: ") + e.what());
				return;
			}
		}
		out.write4(world_tag);
		out.write1(saved.modified);
		out.write4(saved.name.size());
		out.write4(saved.body.size());
		out.write(saved.name.data(), saved.name.size());
		out.write(saved.body.data(), saved.body.size());
		if (!saved.egg_states.empty()) {
			out.write4(saved.egg_states.size());
			out.write(saved.egg_states.data(), saved.egg_states.size());
		}
		std::cout << "[world] Embedded " << saved.body.size() << " bytes" << std::endl;
	}

	void read_world(IDataSource& in) {
		pending_world = {};
		if (!base_id() || !in.good() || in.getAvail() < 13 || in.read4() != world_tag) {
			return;
		}
		bool   dirty = in.read1() != 0;
		size_t name = in.read4(), size = in.read4();
		if (name > 255 || !size || size >= 64 * 1024 * 1024 || in.getAvail() < name + size) {
			std::cout << "[world] Invalid snapshot length" << std::endl;
			return;
		}
		in.read(pending_world.name, name);
		in.read(pending_world.body, size);
		pending_world.modified = dirty;
		if (in.getAvail() >= 4) {
			size_t count = in.read4();
			if (count && count <= 500000 && in.getAvail() >= count) {
				in.read(pending_world.egg_states, count);
			}
		}
	}

	void reset() {
		pending_world = {};
		People::reset();
		Terrain::get().clear_offsets();
		ed.terrain_loaded = ed.terrain_broken = false;
		ed.base_textures.clear();
		ed.painted.clear();
		ed.has_paint = false;
		if (!project()) {
			return;
		}
		pause_world(false);
		typing(false);
		drop_layer();
		ed = Editor{};
	}

	bool paint() {
		if (!ed.terrain_loaded) {
			const auto* path = SDL_getenv("RELIT_HEIGHT_PATCH");
			if (!path && !project()) {
				ed.terrain_loaded = true;
			} else if (ready()) {
				ed.terrain_loaded = true;
				// Loading a game can prime relief before the restored map's
				// buildings are in place. Rebuild once with the complete view.
				Terrain::get().invalidate();
				game()->set_all_dirty();
				if (path) {
					load_workshop_terrain(path);
				}
			}
		}
		if (!project()) {
			return false;
		}
		if (ready() && base_id() && !ed.started) {
			ed.started = true;
			if (native_session) {
				native_rugs();
			}
			if (!authoring) {
				player_start();
			} else {
				startup_layer();
				offer_recovery();
				static bool first_launch = true;
				if (!ed.worlds && first_launch && SDL_getenv("RELIT_OPEN_CHANGES")) {
					world_action(Worlds);
					manager_action(ShowChanges);
				} else if (!ed.worlds && first_launch && SDL_getenv("RELIT_OPEN_LAYERS") && ed.active) {
					const string view = SDL_getenv("RELIT_OPEN_LAYERS");
					ed.compact_layers = view == "compact";
					world_action(view == "both" ? WorldPanels : Layers);
				} else if (!ed.worlds && first_launch && SDL_getenv("RELIT_OPEN_WORLDS")) {
					world_action(Worlds);
				}
				first_launch = false;
			}
		}
		if (ed.started && ready() && !ed.worlds && request_open) {
			request_open = false;
			if (authoring) {
				world_action(Worlds);
			} else
				player_library();
		}
		if (authoring && ed.started && ed.manager.page != Page::Preview && ed.manager.page != Page::Restore) {
			static Uint64 next_check = 0;
			if (SDL_GetTicks() >= next_check) {
				next_check        = SDL_GetTicks() + 500;
				auto settings     = authored_settings();
				ed.settings_dirty = settings != ed.saved_settings;
				count_effects(settings);
				if ((ed.stack.hidden | ed.stack.locked) & (bit(Generation) | look_parts)) {
					for (auto& [k, v] : settings) {
						if (ed.stack.hidden & bit(setting_part(k))) {
							v = original_settings.at(k);
						}
					}
					if (settings != capture_settings()) {
						install_settings(settings);
						notice("Show and unlock the group in Details & export to change its settings");
					}
				}
			}
		}
		if (ed.started && base_id()) {
			if (authoring) {
				project_tick();
			} else if (ed.worlds) {
				try {
					finish_transfer();
				} catch (const std::exception& e) {
					ed.world_hint = e.what();
				}
			}
		}
		if ((!ed.active && !ed.worlds && !ed.closing && !(base_id() && SDL_GetTicks() < ed.until)) || !ready()) {
			drop_layer();
			return false;
		}
		auto* g   = game();
		auto* win = g->get_win();
		if (ed.map != g->get_map()->get_num()) {
			if (!ed.worlds && !(base_id() && ed.map < 0)) {
				cancel();
			}
			if (authoring) {
				if (ed.map < 0 && SDL_getenv("RELIT_TEXTURE_BRUSH")) {
					ed.sculpt.active = ed.sculpt.texture = true;
				} else if (ed.map < 0 && SDL_getenv("RELIT_TERRAIN_BRUSH")) {
					ed.sculpt.active = true;
				} else if (ed.map < 0 && SDL_getenv("RELIT_NPC_LIBRARY")) {
					person_action(PeopleTool);
				} else if (ed.map < 0 && SDL_getenv("RELIT_BUILD_LIBRARY")) {
					open_build(Houses);
				} else if (ed.map < 0 && SDL_getenv("RELIT_FLOOR_LIBRARY")) {
					open_floors();
				} else if (ed.map < 0 && SDL_getenv("RELIT_EDIT_FLOORS")) {
					ed.floors = true;
				}
			}
			ed.sculpt.plateau_q = -1;
			ed.map              = g->get_map()->get_num();
			if (!base_id()) {
				ed.private_terrain.clear();
			}
			ed.past.clear();
			ed.future.clear();
		}
		if (ed.selected && !live(ed.selected, ed.source)) {
			cancel();
		}
		const int dw = win->get_display_width(), dh = win->get_display_height();
		const int w = std::max(1024, dw), h = std::max(560, dh);
		if (ed.width != w || ed.height != h) {
			drop_layer();
		}
		if (ed.layer < 0) {
			ed.width  = w;
			ed.height = h;
			ed.layer  = g->create_layer(authoring ? "World editor" : "Worlds", w, h, 255, 1, 1 << 19);
			if (ed.layer < 0) {
				return false;
			}
			g->layer_set_ui_kind(ed.layer, Image_window::UiLayerTextEffects);
			g->layer_set_dest(ed.layer, 0, 0, dw, dh);
		}
		auto* pixels = win->layer_argb_buffer(ed.layer);
		if (!pixels) {
			return false;
		}
		aim();
		Canvas c(pixels, w, h);
		c.clear();
		draw(c);
		if (!ed.panels.drag && !ed.fine) {
			ed.hover   = button(ed.px, ed.py);
			ed.over_ui = ed.hover >= 0;
		}
		// Avoid covering small items with the walking arrow. Keep the
		// directional pointer while walking and the normal cursor for menus.
		const bool precision = ed.active && !ed.egg_dialog() && !ed.worlds && !ed.designer && !ed.floor_book && !ed.library
							   && !ed.help && !ed.over_ui && !(SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_RMASK);
		if (precision) {
			auto [a, b] = screen(ed.mx, ed.my);
			if (!ed.fine && (ed.brush || !ed.pinned)) {
				a = ed.px;
				b = ed.py;
			}
			c.rect(a - 9, b - 1, 19, 3, ink);
			c.rect(a - 1, b - 9, 3, 19, ink);
			c.rect(a - 8, b, 17, 1, ed.erase ? red : ivory);
			c.rect(a, b - 8, 1, 17, ed.erase ? red : ivory);
		}
		g->layer_set_dirty(ed.layer);
		g->set_painted();
		return precision || (ed.hover == TravelPick && !ed.panels.drag);
	}
}    // namespace World_editor
