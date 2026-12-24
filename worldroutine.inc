// Generated NPC movement, shared by workshop exports and world files.
int period(int hour) {
	return hour < hours[0] || hour >= hours[3] ? 3 : hour >= hours[2] ? 2 : hour >= hours[1] ? 1 : 0;
}

static bool valid_point(Tile_coord t) {
	return t.tx >= 0 && t.ty >= 0 && t.tx < c_num_tiles && t.ty < c_num_tiles && !t.tz;
}

string check_activity(const Activity& a) {
	if (a.mode < Nearby || a.mode > Worker || a.radius < 3 || a.radius > 5 || a.points.size() > max_stops
		|| !std::all_of(a.points.begin(), a.points.end(), valid_point)) {
		return "Invalid movement settings";
	}
	if (a.mode <= Local && a.points.size() > 1) {
		return "Choose one location";
	}
	if (a.mode == Garden) {
		if (a.points.size() != 2 || a.points[0].tx == a.points[1].tx || a.points[0].ty == a.points[1].ty) {
			return "Mark two opposite corners of the garden";
		}
		if (a.points[0].distance(a.points[1]) > 63) {
			return "Gardens can be up to 64 tiles across";
		}
	}
	if (a.mode == Patrol && a.points.size() < 2) {
		return "Mark at least two patrol stops";
	}
	if (a.mode == Worker && a.points.empty()) {
		return "Mark a workstation";
	}
	return {};
}

// Retain the old movement flag and read old saves with no routine suffix.
void write_person(std::ostream& out, const Person& p) {
	const auto& r = p.routine;
	out << p.body << ' ' << p.head << ' ' << p.dye << ' ' << p.face << ' ' << p.role << ' ' << r.moving() << ' '
		<< std::quoted(p.name) << ' ' << std::quoted(p.greeting) << ' ' << std::quoted(p.job);
	for (auto& t : p.topics) {
		out << ' ' << std::quoted(t.subject) << ' ' << std::quoted(t.reply);
	}
	out << " routine1 " << r.home.tx << ' ' << r.home.ty << ' ' << r.daily;
	for (int i = 0; i < (r.daily ? 4 : 1); ++i) {
		auto& a = r.slots[i];
		out << ' ' << a.mode << ' ' << a.radius << ' ' << a.points.size();
		for (auto t : a.points) {
			out << ' ' << t.tx << ' ' << t.ty;
		}
	}
}

void read_person(std::istream& row, Person& p) {
	bool moving = true;
	row >> p.body >> p.head >> p.dye >> p.face >> p.role >> moving >> std::quoted(p.name) >> std::quoted(p.greeting)
			>> std::quoted(p.job);
	for (auto& t : p.topics) {
		row >> std::quoted(t.subject) >> std::quoted(t.reply);
	}
	auto& r         = p.routine;
	r.slots[0].mode = moving ? Nearby : Stationary;
	row >> std::ws;
	if (!row || row.eof()) {
		return;
	}
	string tag;
	row >> tag >> r.home.tx >> r.home.ty >> r.daily;
	if (tag != "routine1") {
		row.setstate(std::ios::failbit);
		return;
	}
	for (int i = 0; i < (r.daily ? 4 : 1); ++i) {
		auto& a = r.slots[i];
		int   n = 0;
		if (!(row >> a.mode >> a.radius >> n) || n < 0 || n > max_stops) {
			row.setstate(std::ios::failbit);
			return;
		}
		a.points.resize(n);
		for (auto& t : a.points) {
			row >> t.tx >> t.ty;
		}
	}
	row >> std::ws;
	if (!row.eof()) {
		row.setstate(std::ios::failbit);
	}
}

bool roofed(Tile_coord t) {
	auto* map = Game_window::get_instance()->get_map();
	if (!valid_point(t) || !map->is_chunk_read(t.tx / 16, t.ty / 16)) {
		return false;
	}
	auto* c = map->get_chunk(t.tx / 16, t.ty / 16);
	c->setup_cache();
	return c->is_roof(t.tx % 16, t.ty % 16, 0) != 255;
}

namespace {
	Tile_coord anchor(const Activity& a, Tile_coord home) {
		if (a.points.empty()) {
			return home;
		}
		if (a.mode == Garden) {
			return {(a.points[0].tx + a.points[1].tx) / 2, (a.points[0].ty + a.points[1].ty) / 2, 0};
		}
		return a.points.front();
	}

	bool inside(const Activity& a, Tile_coord center, Tile_coord t) {
		if (!valid_point(t)) {
			return false;
		}
		if (a.mode == Garden) {
			auto x = a.points[0], y = a.points[1];
			return t.tx >= std::min(x.tx, y.tx) && t.tx <= std::max(x.tx, y.tx) && t.ty >= std::min(x.ty, y.ty)
				   && t.ty <= std::max(x.ty, y.ty);
		}
		if (a.mode == Indoor) {
			return roofed(t) && !Game_object::find_door(t);
		}
		return center.distance(t) <= (a.mode == Local ? a.radius : 12);
	}

	// Reject paths that leave the allowed area even briefly, including
	// shortcuts through a doorway to reach another roofed destination.
	class Bounded_path final : public Actor_pathfinder_client {
		const Activity& area;
		Tile_coord      center;

	public:
		Bounded_path(Actor* who, const Activity& a, Tile_coord t) : Actor_pathfinder_client(who, 0), area(a), center(t) {}

		int get_step_cost(const Tile_coord& from, Tile_coord& to) const override {
			if (!inside(area, center, to)) {
				return -1;
			}
			int cost = Actor_pathfinder_client::get_step_cost(from, to);
			if (cost < 0 || to.tz != 0) {
				return -1;
			}
			if (area.mode == Indoor && from.tx != to.tx && from.ty != to.ty
				&& (!inside(area, center, {from.tx, to.ty, 0}) || !inside(area, center, {to.tx, from.ty, 0}))) {
				return -1;
			}
			return cost;
		}
	};

	class Routine_schedule final : public Schedule {
		int        shift = -1, stop = 0, failures = 0, venue = 0;
		bool       entered = false, working = false;
		Tile_coord previous{-1, -1, 0};

		void rest(int ms) {
			npc->change_frame(npc->get_dir_framenum(Actor::standing));
			npc->start(gwin->get_std_delay(), ms);
		}

		bool travel(Tile_coord dest, int distance = 0) {
			if (!valid_point(dest) || npc->get_tile().distance(dest) > 128) {
				return false;
			}
			return npc->walk_path_to_tile(dest, 2 * gwin->get_std_delay(), 100 + SDL_rand(300), distance);
		}

		void route(const Activity& a) {
			const bool work = a.mode == Worker, visit = a.mode == Citizen;
			const int  count = int(a.points.size());
			const auto goal  = a.points[stop];
			if (working) {
				working = false;
				rest(2200 + SDL_rand(2600));
				return;
			}
			if (npc->get_tile().distance(goal) <= (work ? 1 : 0)) {
				failures = 0;
				previous = goal;
				stop     = visit && count > 1 ? (stop + 1 + SDL_rand(count - 1)) % count : (stop + 1) % count;
				if (work) {
					working = true;
					npc->change_frame(npc->get_dir_framenum(npc->get_direction(goal), Actor::reach1_frame));
					npc->start(gwin->get_std_delay(), 650);
				} else {
					rest(visit ? 3500 + SDL_rand(4500) : 500 + SDL_rand(900));
				}
			} else if (!travel(goal, work ? 1 : 0)) {
				if (++failures >= 3) {
					stop     = (stop + 1) % count;
					failures = 0;
				}
				rest(1200);
			}
		}

		// Britannia has no shop directory. Look for actual counters, dining
		// tables, street lamps and cobblestones in the loaded neighbourhood.
		void citizen(Tile_coord home) {
			static const int landmarks[][5] = {
					{889,  -1,  -1,  -1,   -1},
                    {518,  -1,  -1,  -1,   -1},
                    {633, 971, 890, 847, 1000}
            };
			Game_object_vector found;
			int                kind = venue++ % 3;
			for (int shape : landmarks[kind]) {
				if (shape >= 0) {
					Game_object::find_nearby(found, home, shape, 24, 0);
				}
			}
			for (int tries = 0; tries < 4 && !found.empty(); ++tries) {
				auto* o = found[SDL_rand(int(found.size()))];
				auto  t = o->get_tile();
				if (t.tz > 3 || t == previous || npc->get_tile().distance(t) < 3) {
					continue;
				}
				t.tz = 0;
				if (travel(t, 2)) {
					previous = t;
					return;
				}
			}
			for (int tries = 0; tries < 48; ++tries) {
				Tile_coord t(home.tx + SDL_rand(37) - 18, home.ty + SDL_rand(37) - 18, 0);
				if (!valid_point(t) || !gmap->is_chunk_read(t.tx / 16, t.ty / 16) || npc->get_tile().distance(t) < 3) {
					continue;
				}
				if (tries < 44 && gmap->get_chunk(t.tx / 16, t.ty / 16)->get_flat(t.tx % 16, t.ty % 16).get_shapenum() != 24) {
					continue;
				}
				if (travel(t)) {
					return;
				}
			}
			rest(1600);
		}

		void wander(const Activity& a, Tile_coord center) {
			auto here = npc->get_tile();
			if (a.mode == Indoor && !roofed(center)) {
				rest(2000);
				return;
			}
			if (!entered || !inside(a, center, here)) {
				// Travel to another place at a shift change before enforcing its bounds.
				if (!inside(a, center, here) || (a.mode == Indoor && here.distance(center) > 1)) {
					if (!travel(center, failures > 1 ? 1 : 0)) {
						++failures;
						rest(1500);
					}
					return;
				}
				entered = true;
			}
			int          radius = a.mode == Local ? a.radius : a.mode == Indoor ? 7 : 12;
			Bounded_path cost(npc, a, center);
			int          attempts = 0;
			for (int n = 0; n < 36 && attempts < 5; n++) {
				auto t = a.mode == Indoor ? here : center;
				if (a.mode == Garden) {
					auto l = a.points[0], r = a.points[1];
					t.tx = std::min(l.tx, r.tx) + SDL_rand(1 + std::abs(l.tx - r.tx));
					t.ty = std::min(l.ty, r.ty) + SDL_rand(1 + std::abs(l.ty - r.ty));
				} else {
					t.tx += SDL_rand(2 * radius + 1) - radius;
					t.ty += SDL_rand(2 * radius + 1) - radius;
				}
				if (t == here || !inside(a, center, t) || npc->is_blocked(t) || t.tz) {
					continue;
				}
				++attempts;
				if (auto* path = Path_walking_actor_action::create_path(here, t, cost)) {
					npc->set_action(path);
					npc->start(2 * gwin->get_std_delay(), 300 + SDL_rand(1800));
					return;
				}
			}
			rest(1100);
		}

	public:
		explicit Routine_schedule(Actor* a) : Schedule(a) {}

		void now_what() override {
			auto* p = get(npc);
			if (!p || npc->is_unused() || !npc->get_chunk() || npc->get_map() != gmap) {
				return;
			}
			const auto& r       = p->routine;
			int         current = r.daily ? period(gclock->get_hour()) : 0;
			if (current != shift) {
				shift   = current;
				entered = working = false;
				stop = failures = venue = 0;
				previous                = {-1, -1, 0};
			}
			const auto& a      = r.slots[shift];
			auto        center = anchor(a, valid_point(r.home) ? r.home : npc->get_tile());
			if (a.mode == Stationary) {
				if (npc->get_tile() == center || !travel(center)) {
					rest(1800);
				}
			} else if (a.mode == Citizen && a.points.empty()) {
				citizen(center);
			} else if (a.mode >= Patrol) {
				route(a);
			} else {
				wander(a, center);
			}
		}
	};
}    // namespace

std::unique_ptr<Schedule> routine_for(Actor* a) {
	auto* p = get(a);
	if (p && p->routine.custom()) {
		return std::make_unique<Routine_schedule>(a);
	}
	return {};
}

bool follows_routine(const Schedule* s) {
	return dynamic_cast<const Routine_schedule*>(s) != nullptr;
}

void schedule(Actor* a) {
	auto& r = profiles.at(a->get_npc_num()).routine;
	if (!valid_point(r.home)) {
		r.home = a->get_tile();
	}
	int                  type = r.moving() || r.custom() ? Schedule::loiter : Schedule::wait;
	Actor::Schedule_list list;
	for (int i = 0; i < (r.daily ? 4 : 1); ++i) {
		auto t = anchor(r.slots[i], r.home);
		list.emplace_back(r.daily ? hours[i] / 3 : 0, type, t);
	}
	a->set_schedules(std::move(list));
	a->set_schedule_type(type);
}
