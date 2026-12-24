/*
 *  townsfolk.cc - Extra townspeople from data/townsfolk.txt.
 *
 *  Copyright (C) 2026 Britannia Relit. Distributed under the GNU GPL, version 2
 *  or later, like Exult.
 */

#ifdef HAVE_CONFIG_H
#	include <config.h>
#endif

#include "townsfolk.h"

#include "Configuration.h"
#include "actors.h"
#include "game.h"
#include "gameclk.h"
#include "gamewin.h"
#include "schedule.h"
#include "shapeid.h"
#include "shapeinf.h"
#include "shapevga.h"
#include "utils.h"

#include <cctype>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {
struct Part_of_day {
	int hour;    // 0, 3, ... 21
	int type;    // Schedule::Schedule_types
	int tx, ty, tz;
};

struct Person {
	std::string              name;
	int                      shape = -1;
	int                      like  = -1;    // NPC whose abilities and flags are copied.
	std::vector<Part_of_day> day;
	int                      line = 0;
};

// Schedule names as written in the file (Schedule::Schedule_types).
const char* const schedule_names[] = {
		"combat", "horiz_pace", "vert_pace", "talk", "dance", "eat", "farm", "tend_shop", "miner", "hound", "stand",
		"loiter", "wander", "blacksmith", "sleep", "wait", "sit", "graze", "bake", "sew", "shy", "lab", "thief",
		"waiter", "special", "kid_games", "eat_at_inn", "duel", "preach", "patrol", "desk_work", "follow_avatar"};

int schedule_of(const std::string& word) {
	for (size_t i = 0; i < sizeof(schedule_names) / sizeof(schedule_names[0]); i++) {
		if (word == schedule_names[i]) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

std::string strip_comment(const std::string& line) {
	const size_t hash = line.find('#');
	return hash == std::string::npos ? line : line.substr(0, hash);
}

// The people listed for the game being played.
std::vector<Person> read_list() {
	std::vector<Person> people;
	const std::string   path = get_data_file_path("townsfolk.txt");
	std::ifstream       in(path);
	if (!in) {
		return people;
	}
	const std::string section = GAME_SI ? "[si]" : "[bg]";
	bool              ours    = false;
	std::string       line;
	for (int lineno = 1; std::getline(in, line); lineno++) {
		std::istringstream ls(strip_comment(line));
		std::string        word;
		if (!(ls >> word)) {
			continue;
		}
		if (word.front() == '[') {
			ours = word == section;
			continue;
		}
		if (!ours) {
			continue;
		}
		if (word == "person") {
			// person <shape> <like-npc#> <name...>
			Person p;
			p.line = lineno;
			ls >> p.shape >> p.like;
			std::getline(ls >> std::ws, p.name);
			while (!p.name.empty() && std::isspace(static_cast<unsigned char>(p.name.back()))) {
				p.name.pop_back();
			}
			if (!ls.fail() || !p.name.empty()) {
				people.push_back(p);
			} else {
				std::cerr << "Townsfolk: " << path << ":" << lineno << ": expected 'person <shape> <like> <name>'"
						  << std::endl;
			}
			continue;
		}
		// <hour> <schedule> <x> <y> [z]: a part of the last person's day.
		if (people.empty() || !std::isdigit(static_cast<unsigned char>(word.front()))) {
			std::cerr << "Townsfolk: " << path << ":" << lineno << ": can't read '" << line << "'" << std::endl;
			continue;
		}
		Part_of_day part{std::atoi(word.c_str()), -1, 0, 0, 0};
		std::string sched;
		ls >> sched >> part.tx >> part.ty;
		if (!(ls >> part.tz)) {
			part.tz = 0;
		}
		part.type = schedule_of(sched);
		if (part.type < 0 || part.hour < 0 || part.hour > 23 || part.hour % 3 != 0) {
			std::cerr << "Townsfolk: " << path << ":" << lineno << ": need <hour 0,3..21> <schedule> <x> <y> [z]"
					  << std::endl;
			continue;
		}
		people.back().day.push_back(part);
	}
	return people;
}

Actor* find_by_name(const std::string& name) {
	Game_window* gwin = Game_window::get_instance();
	for (int i = 1; i < gwin->get_num_npcs(); i++) {
		Actor* npc = gwin->get_npc(i);
		if (npc && !npc->is_unused() && npc->get_npc_name() == name) {
			return npc;
		}
	}
	return nullptr;
}

void add(const Person& p) {
	Game_window* gwin   = Game_window::get_instance();
	const int    shapes = Shape_manager::get_instance()->get_shapes().get_num_shapes();
	if (p.shape < 0 || p.shape >= shapes) {
		std::cerr << "Townsfolk: no figure (shape " << p.shape << ") for " << p.name << "; left out" << std::endl;
		return;
	}
	if (p.day.empty()) {
		std::cerr << "Townsfolk: " << p.name << " has no day; left out" << std::endl;
		return;
	}
	Actor* like = gwin->get_npc(p.like);
	if (!like || p.like == 0) {
		std::cerr << "Townsfolk: " << p.name << ": no NPC " << p.like << " to take after; left out" << std::endl;
		return;
	}
	const int num = gwin->get_num_npcs();
	auto      npc = std::make_shared<Npc_actor>(p.name, p.shape, num, -1);
	for (int prop = 0; prop < 12; prop++) {
		npc->set_property(prop, like->get_property(prop));
	}
	npc->set_type_flags(static_cast<unsigned short>(like->get_type_flags()));
	npc->set_alignment(static_cast<short>(like->get_alignment()));
	npc->set_attack_mode(like->get_attack_mode());

	Actor::Schedule_list list(p.day.size());
	for (size_t i = 0; i < p.day.size(); i++) {
		const Part_of_day& d = p.day[i];
		list[i].set(d.tx, d.ty, d.tz, static_cast<unsigned char>(d.type), static_cast<unsigned char>(d.hour / 3));
	}
	npc->set_schedules(std::move(list));

	// Start where this part of the day is spent.
	const int        hour3 = gwin->get_clock()->get_hour() / 3;
	Schedule_change* now   = npc->find_schedule_at_time(hour3);
	const Tile_coord at    = now ? now->get_pos() : Tile_coord(p.day[0].tx, p.day[0].ty, p.day[0].tz);
	npc->move(at.tx, at.ty, at.tz);
	gwin->add_npc(npc.get(), num);
	npc->update_schedule(hour3, 0);
	std::cout << "Townsfolk: " << p.name << " (NPC " << num << ", shape " << p.shape << ") joins the town at " << at.tx
			  << " " << at.ty << std::endl;
}
}    // namespace

void Townsfolk::ensure() {
	// Off unless asked for: once added, a person stays in that save for good.
	std::string yn;
	config->value("config/gameplay/townsfolk", yn, "no");
	if (yn != "yes") {
		return;
	}
	for (const Person& p : read_list()) {
		if (!find_by_name(p.name)) {
			add(p);
		}
	}
}

void Townsfolk::report(std::ostream& out) {
	const std::vector<Person> people = read_list();
	out << "[dev]   " << people.size() << " listed in townsfolk.txt" << std::endl;
	for (const Person& p : people) {
		Actor* npc = find_by_name(p.name);
		if (!npc) {
			out << "[dev]   " << p.name << ": not in the game" << std::endl;
			continue;
		}
		const Tile_coord t = npc->get_tile();
		out << "[dev]   " << p.name << ": NPC " << npc->get_npc_num() << " shape " << npc->get_shapenum() << " at " << t.tx
			<< " " << t.ty << " " << t.tz << " schedule " << npc->get_schedule_type() << std::endl;
	}
}
