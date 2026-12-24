// Custom characters for Relit world projects. GPL-2.0-or-later.
#ifndef WORLDPEOPLE_H
#define WORLDPEOPLE_H
#include "tiles.h"

#include <array>
#include <filesystem>
#include <iosfwd>
#include <memory>
#include <string>
#include <vector>

class Actor;
class Schedule;
class Shape_frame;

namespace World_people {
	struct Topic {
		std::string subject, reply;
	};

	enum Movement {
		Nearby,
		Stationary,
		Indoor,
		Local,
		Garden,
		Patrol,
		Citizen,
		Worker
	};

	constexpr inline const char* movements[]
			= {"Wander nearby", "Stationary", "Indoor", "Local", "Garden", "Patrol", "Citizen", "Worker"};
	constexpr inline const char* shifts[]  = {"Morning", "Afternoon", "Evening", "Night"};
	constexpr inline int         hours[]   = {6, 12, 18, 21};
	constexpr inline int         max_stops = 12;

	struct Activity {
		int                     mode = Nearby, radius = 4;
		std::vector<Tile_coord> points;
	};

	struct Routine {
		Tile_coord              home{-1, -1, 0};
		bool                    daily = false;
		std::array<Activity, 4> slots{};

		bool moving() const {
			return daily || slots[0].mode != Stationary;
		}

		bool custom() const {
			return daily || slots[0].mode > Stationary || !slots[0].points.empty();
		}
	};

	struct Person {
		int                  body = 455, head = 455, dye = 0, face = 27, role = 0;
		Routine              routine;
		std::string          name, greeting, job;
		std::array<Topic, 4> topics;
	};

	struct Part {
		int         shape;
		const char *hair, *outfit;
	};

	constexpr inline Part parts[] = {
			{455,      "Brown",    "Merchant"},
            {451,     "Silver", "Court tunic"},
            {452,   "Chestnut",       "Apron"},
            {454,     "Copper",        "Gown"},
			{457,      "Black",     "Doublet"},
            {459,      "Raven",  "Long dress"},
            {458,    "Bandana",      "Sailor"},
            {462,     "Auburn",     "Leather"},
			{463, "Dark braid",        "Mail"},
            {464,       "Helm",       "Plate"},
            {319,       "Fair",    "Farmhand"},
            {265,      "Sandy",   "Traveller"}
    };
	constexpr inline const char* dyes[]  = {"Original", "Crimson", "Ochre", "Forest", "Royal blue", "Violet"};
	constexpr inline const char* roles[] = {"Innkeeper", "Smith", "Healer", "Shepherd", "Scribe", "Guard"};
	int                          period(int hour);
	std::string                  check_activity(const Activity&);
	bool                         roofed(Tile_coord);
	std::unique_ptr<Schedule>    routine_for(Actor*);
	bool                         follows_routine(const Schedule*);
	void                         read_person(std::istream&, Person&);
	void                         write_person(std::ostream&, const Person&);
	Person                       preset(int role);
	std::string                  suggest(const Person&, const std::string&);
	std::string                  validate(const Person&);
	const Person*                get(Actor*);
	void                         assign(Actor*, const Person&);
	std::shared_ptr<Actor>       create(const Person&);
	void                         schedule(Actor*);
	Shape_frame*                 sprite(const Person&, int frame);
	bool                         paint(Actor*, int x, int y);
	bool                         talk(Actor*, int event);
	void                         reset();
	void                         save(const std::filesystem::path& patch);
}    // namespace World_people
#endif
