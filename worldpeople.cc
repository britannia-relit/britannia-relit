// Custom characters for Relit world projects. GPL-2.0-or-later.
#ifdef HAVE_CONFIG_H
#	include <config.h>
#endif
#include "worldpeople.h"
#include "worldeditor.h"

#include "actions.h"
#include "actors.h"
#include "chunks.h"
#include "conversation.h"
#include "exult.h"
#include "gameclk.h"
#include "gamemap.h"
#include "gamewin.h"
#include "ibuf8.h"
#include "paths.h"
#include "schedule.h"
#include "shapeid.h"
#include "shapevga.h"
#include "useval.h"
#include "utils.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace World_people {
	using std::string;

	namespace {
		std::map<int, Person>                                      profiles;
		std::map<std::array<int, 4>, std::unique_ptr<Shape_frame>> sprites;
		bool                                                       loaded = false, broken = false;
		constexpr auto                                             file = "relit-people.txt";

		string lower(string s) {
			for (auto& c : s) {
				c = std::tolower(static_cast<unsigned char>(c));
			}
			return s;
		}
	}    // namespace

	Person preset(int role) {
		Person p;
		p.role = role;
		switch (role) {
		case 0:
			p.name     = "Edric";
			p.greeting = "Come in, friend. There is still a little stew in the pot.";
			p.job      = "I keep the inn. My guests pay in coin, news, or a very good song.";
			p.topics   = {
					{{"stew", "Onions, barley and a pinch of sage. The pot has not been empty in seven years."},
					 {"news", "A sailor paid me with a coin bearing two moons. No one here will take it."},
					 {"song", "My wife knew a hundred songs. I know the first verse of every one."}}
            };
			break;
		case 1:
			p.name     = "Bran";
			p.head     = 462;
			p.body     = 462;
			p.face     = 4;
			p.greeting = "Stand clear of the sparks, friend. What dost thou need?";
			p.job      = "I shoe the horses and mend the watchmen's mail. Most days the horses are better company.";
			p.topics   = {
					{{"mail", "A single bad ring can cost a life. I test each link myself."},
					 {"horses", "Speak softly, and let the beast see the hammer before it hears it."},
					 {"forge", "My father built this hearth with stones from the old road."}}
            };
			break;
		case 2:
			p.name     = "Elin";
			p.head     = 452;
			p.body     = 454;
			p.face     = 49;
			p.dye      = 3;
			p.greeting = "Art thou hurt? Come closer to the light.";
			p.job      = "I tend the sick and gather herbs before the morning dew is gone.";
			p.topics   = {
					{{"herbs", "Look for the little blue flowers that grow in the shade of apple trees."},
					 {"garden", "The children planted it. That is why the beans grow among the roses."},
					 {"rumours", "A stranger came here last night. He cast no shadow in the candlelight."}}
            };
			break;
		case 3:
			p.name     = "Nell";
			p.head     = 454;
			p.body     = 452;
			p.face     = 33;
			p.greeting = "Mind the gate! I have only just counted them all.";
			p.job      = "I watch the flock and spin the fleece when the nights grow long.";
			p.topics   = {
					{{"flock", "The little black ewe leads them all. Even my dog follows her."},
					 {"wool", "I dye the yarn with onion skins. It comes out the colour of honey."},
					 {"wolves", "The howling stopped three nights ago. I liked it better when I knew where they were."}}
            };
			break;
		case 4:
			p.name     = "Alden";
			p.head     = 451;
			p.body     = 457;
			p.face     = 57;
			p.greeting = "A moment, please. This ink takes an age to dry.";
			p.job      = "I copy maps and letters. A steady hand earns a modest living.";
			p.topics   = {
					{{"maps", "Two charts of the same coast, yet one shows an island where the other shows open sea."},
					 {"ink", "Oak galls, iron and patience. Mostly patience."},
					 {"letters", "I read them aloud to those who cannot. Their secrets stay with me."}}
            };
			break;
		case 5:
			p.name     = "Tarin";
			p.head     = 464;
			p.body     = 464;
			p.face     = 2;
			p.greeting = "Hail, traveller. Hast thou business here?";
			p.job      = "I keep the peace and see that the lamps are lit at dusk.";
			p.topics   = {
					{{"lamps", "The last lamp on my round always goes out as soon as I turn my back."},
					 {"watch", "Two bells for fire, three for thieves. Four means the bell rope has broken again."},
					 {"thieves", "Someone stole the lock from the gaol. Just the lock!"}}
            };
			break;
		}
		return p;
	}

	string suggest(const Person& p, const string& subject) {
		const auto key = lower(subject);
		for (int role = 0; role < int(std::size(roles)); ++role) {
			auto other = preset((p.role + role) % std::size(roles));
			for (auto& t : other.topics) {
				if (!key.empty() && key == t.subject) {
					return t.reply;
				}
			}
		}
		static const std::map<string, string> lines = {
				{     "britain",            "Follow the sound of the bells and thou wilt find the heart of Britain."},
				{    "moonglow",             "Sail east for Moonglow. Even the fishermen there know a little magic."},
				{       "magic",          "I saw a candle light itself once. I have yet to see one pay for the wax."},
				{      "castle",                     "The castle kitchens smell of fresh bread well before sunrise."},
				{        "food",   "At dawn, follow the smell of warm bread. Later in the day, try the fish market."},
				{         "ale",    "The best ale comes from a little cask the innkeeper keeps beneath the counter."},
				{        "work",                            "Ask the miller. The last lad he hired went off to sea."},
				{        "gold",  "A purse grows lighter at the market. Mine seems to know the way there by itself."},
				{     "stables",   "Leave the gate as thou didst find it. The bay mare knows how to lift the latch."},
				{        "ship", "Wait for the tide to turn. Even the boldest captain fears the rocks at low water."},
				{        "king",  "They say the king walks among us in a plain cloak. I wonder if I would know him."},
				{      "virtue",                         "The easiest promise to keep is one made before witnesses."},
				{    "moongate",  "A blue light shines among the stones some nights. Even the crickets fall silent."},
				{"lord british",                        "I have seen the king only once. He knew my father by name."},
				{      "avatar",               "So many tales are told of the Avatar. I wonder which ones are true."},
				{   "britannia",              "I have crossed Britannia twice. No two towns bake their bread alike."},
				{        "town",                            "Try the market at midday. Half the town will be there."},
				{     "animals",  "Keep an apple in thy pocket and thou wilt never lack for company in the pasture."},
				{      "rumors",              "Ask at the inn when the last ship comes in. Sailors hear everything."}
        };
		if (auto it = lines.find(key); it != lines.end()) {
			return it->second;
		}
		static const char* leads[]
				= {"A guest spoke of ",
				   "A carter told me about ",
				   "One of my patients mentioned ",
				   "I heard the drovers speak of ",
				   "I once copied a letter about ",
				   "Last night the watch spoke of "};
		return string(leads[p.role]) + subject + ". What hast thou heard?";
	}

#include "worldroutine.inc"

	string validate(const Person& p) {
		const auto& home = p.routine.home;
		if (home != Tile_coord(-1, -1, 0) && !valid_point(home)) {
			return "Invalid home location";
		}
		for (int i = 0; i < (p.routine.daily ? 4 : 1); ++i) {
			auto error = check_activity(p.routine.slots[i]);
			if (!error.empty()) {
				return p.routine.daily ? string(shifts[i]) + "  /  " + error : error;
			}
		}
		auto valid = [](int s) {
			return std::any_of(std::begin(parts), std::end(parts), [s](Part v) {
				return v.shape == s;
			});
		};
		if (!valid(p.body) || !valid(p.head) || p.role < 0 || p.role >= int(std::size(roles)) || p.dye < 0
			|| p.dye >= int(std::size(dyes)) || p.face <= 0 || p.face >= 4096) {
			return "Choose a valid appearance and role";
		}
		if (p.name.empty() || p.name.size() > 15) {
			return "Give this character a name";
		}
		if (p.greeting.empty() || p.job.empty() || p.greeting.size() > 150 || p.job.size() > 150) {
			return "Fill in the greeting and job";
		}
		std::vector<string> keys = {"name", "job", "bye"};
		for (auto& t : p.topics) {
			if (t.subject.empty() && t.reply.empty()) {
				continue;
			}
			if (t.subject.empty() || t.reply.empty() || t.subject.size() > 16 || t.reply.size() > 150) {
				return "Each topic needs a subject and reply";
			}
			auto key = lower(t.subject);
			if (std::find(keys.begin(), keys.end(), key) != keys.end()) {
				return "Use unique topics. Name, job and bye are built in";
			}
			keys.push_back(key);
		}
		return {};
	}

	void reset() {
		profiles.clear();
		sprites.clear();
		loaded = broken = false;
	}

	static void load() {
		if (loaded) {
			return;
		}
		loaded             = true;
		auto          path = std::filesystem::path(get_system_path("<PATCH>")) / file;
		std::ifstream in(path);
		if (!in && !std::filesystem::exists(path)) {
			return;
		}
		string line;
		broken = !std::getline(in, line) || line != "Relit NPCs 1";
		while (!broken && std::getline(in, line)) {
			std::istringstream row(line);
			int                id = -1;
			Person             p;
			row >> id;
			read_person(row, p);
			broken = !row || id <= 0 || !validate(p).empty() || !profiles.emplace(id, std::move(p)).second;
		}
		if (in.bad()) {
			broken = true;
		}
		if (broken) {
			std::cerr << "[editor] Invalid character file " << path << std::endl;
		}
	}

	void save(const std::filesystem::path& patch) {
		if (!loaded) {
			return;
		}
		if (broken) {
			throw std::runtime_error("Cannot overwrite damaged character data");
		}
		std::ofstream out;
		out.exceptions(std::ios::failbit | std::ios::badbit);
		out.open(patch / file);
		out << "Relit NPCs 1\n";
		for (auto& [id, p] : profiles) {
			auto* a = Game_window::get_instance()->get_npc(id);
			if (!a || a->is_unused() || !a->get_attribute("relit_person")) {
				continue;
			}
			out << id << ' ';
			write_person(out, p);
			out << '\n';
		}
		out.close();
	}

	const Person* get(Actor* a) {
		if (!a || a->get_npc_num() <= 0 || !a->get_attribute("relit_person")) {
			return nullptr;
		}
		load();
		auto it = profiles.find(a->get_npc_num());
		return it == profiles.end() ? nullptr : &it->second;
	}

	void assign(Actor* a, const Person& p) {
		load();
		profiles[a->get_npc_num()] = p;
		a->set_npc_name(p.name.c_str());
		a->set_shape(p.body);
		a->set_attribute("relit_person", 1);
	}

	std::shared_ptr<Actor> create(const Person& p) {
		auto* g = Game_window::get_instance();
		int   n = g->get_num_npcs();
		if (World_editor::layered()) {
			// The engine reserves slots 356-359. Reuse only slots created for
			// these layers and no longer referenced by the world or undo stack.
			for (int i = 1; i < n; ++i) {
				auto* prior = g->get_npc(i);
				if (prior && prior->is_unused() && prior->get_attribute("relit_layer")
					&& prior->weak_from_this().use_count() == 1) {
					n = i;
					break;
				}
			}
			while (n >= 356 && n <= 359) {
				auto reserve = std::make_shared<Npc_actor>("Reserved", 0, n, -1);
				reserve->set_invalid();
				reserve->set_unused(true);
				g->add_npc(reserve.get(), n);
				g->set_body(n, nullptr);
				++n;
			}
		}
		auto a = std::make_shared<Npc_actor>(p.name, p.body, n, -1);
		a->set_invalid();
		a->set_quality(0);    // The actor constructor leaves the saved object quality unset.
		if (World_editor::layered()) {
			a->set_attribute("relit_layer", 1);
		}
		a->set_type_flag(Actor::tf_walk);
		a->set_alignment(Actor::good);
		a->set_flag(Obj_flags::met);
		a->set_property(Actor::strength, 16);
		a->set_property(Actor::health, 16);
		a->set_property(Actor::dexterity, 14);
		a->set_property(Actor::intelligence, 14);
		g->add_npc(a.get(), n);
		g->set_body(n, nullptr);
		assign(a.get(), p);
		return a;
	}

	// The selected figures share the same diagonal standing and walking poses.
	// Preserve the body's dimensions and origin so picking and collision agree.
	Shape_frame* sprite(const Person& p, int frame) {
		auto& art = Shape_manager::get_instance()->get_shapes();
		auto* b   = art.get_shape(p.body, frame);
		if (!b || (frame & 15) > 2 || (p.head == p.body && !p.dye)) {
			return b;
		}
		auto& cached = sprites[{p.body, p.head, p.dye, frame}];
		if (cached) {
			return cached.get();
		}
		auto* h = art.get_shape(p.head, frame);
		if (!h || b->is_empty() || h->is_empty()) {
			return b;
		}
		int           w = b->get_width(), height = b->get_height();
		Image_buffer8 body(w, height), head(h->get_width(), h->get_height());
		body.fill8(255);
		head.fill8(255);
		b->paint(&body, b->get_xleft(), b->get_yabove());
		h->paint(&head, h->get_xleft(), h->get_yabove());
		std::vector<unsigned char> data(w * height);
		constexpr int              ramps[][2] = {
				{16,  30},
                {32,  46},
                {59,  71},
                {73,  87},
                {88, 101}
        };
		for (int y = 0; y < height; y++) {
			for (int x = 0; x < w; x++) {
				int k = body.get_pixel8(x, y);
				if (x < 10 && y < 10 && x + y <= 16 && x < h->get_width() && y < h->get_height()) {
					int q = head.get_pixel8(x, y);
					if (q != 255 || x + y < 10) {
						k = q;
					}
				} else if (p.dye) {
					for (auto& range : ramps) {
						if (k >= range[0] && k <= range[1]) {
							auto& target = ramps[p.dye - 1];
							k            = target[0] + (k - range[0]) * (target[1] - target[0]) / (range[1] - range[0]);
							break;
						}
					}
				}
				data[y * w + x] = k;
			}
		}
		cached = std::make_unique<Shape_frame>(data.data(), w, height, b->get_xleft(), b->get_yabove(), true);
		return cached.get();
	}

	bool paint(Actor* a, int x, int y) {
		auto* p = get(a);
		if (!p || a->get_shapenum() != p->body) {
			return false;
		}
		auto* f = sprite(*p, a->get_framenum());
		if (!f) {
			return false;
		}
		Shape_manager::get_instance()->paint_shape(x, y, f, true);
		return true;
	}

	bool talk(Actor* a, int event) {
		if (a->get_npc_num() <= 0 || !a->get_attribute("relit_person")) {
			return false;
		}
		auto* p = get(a);
		if (event != 1 || !p) {
			return true;
		}
		Conversation conv;
		conv.show_face(p->face, 0, -1, -1, a);
		std::vector<Topic> menu = {
				{"name", "My name is " + p->name + "."},
                { "job",                        p->job}
        };
		for (auto& t : p->topics) {
			if (!t.subject.empty()) {
				menu.push_back(t);
			}
		}
		menu.push_back({"bye", {}});
		for (auto& t : menu) {
			Usecode_value v(t.subject);
			conv.add_answer(v);
		}
		auto*         g   = Game_window::get_instance();
		const string* msg = &p->greeting;
		while (true) {
			conv.show_npc_message(msg->c_str());
			conv.show_avatar_choices();
			if (SDL_getenv("EXULT_DEV_SCRIPT")) {
				std::cout << "[npc] " << a->get_npc_num() << " portrait " << p->face << " choices " << menu.size() << std::endl;
			}
			int choice = -1;
			do {
				int  x = 0, y = 0;
				char chr = 0;
				g->paint();
				if (!Get_click(x, y, Mouse::hand, &chr, false, &conv, true)) {
					choice = int(menu.size()) - 1;
					break;
				}
				choice = chr ? chr - '1' : conv.conversation_choice(x, y);
			} while (choice < 0 || choice >= int(menu.size()));
			conv.clear_avatar_choices();
			if (choice == int(menu.size()) - 1) {
				break;
			}
			msg = &menu[choice].reply;
			if (SDL_getenv("EXULT_DEV_SCRIPT")) {
				std::cout << "[npc] selected " << choice + 1 << std::endl;
			}
		}
		conv.init_faces();
		g->set_all_dirty();
		return true;
	}
}    // namespace World_people
