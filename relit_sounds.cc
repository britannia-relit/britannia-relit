/*
 *  relit_sounds.cc - Britannia Relit's own sounds.
 *
 *  Copyright (C) 2026  Britannia Relit
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
 */

#ifdef HAVE_CONFIG_H
#	include <config.h>
#endif

#include "relit_sounds.h"
#include "relit_footsteps.h"

#include "Audio.h"
#include "Configuration.h"
#include "actors.h"
#include "barge.h"
#include "chunks.h"
#include "climate.h"
#include "combat_opts.h"
#include "effects.h"
#include "find_nearby.h"
#include "game.h"
#include "gameclk.h"
#include "gamemap.h"
#include "gamewin.h"
#include "hdlights.h"
#include "imagewin/gbuffer.h"
#include "lightrender.h"
#include "relief/paving.h"
#include "schedule.h"
#include "shapeinf.h"
#include "utils.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <iterator>
#include <map>
#include <random>
#include <unordered_map>
#include <vector>

namespace {
	struct Sound {
		std::vector<std::vector<char>> takes;
		int                            last = -1;      // The take played last.
		sint32                         loop = -1;      // Playing round and round.
	};

	std::map<std::string, Sound>& sounds() {
		static std::map<std::string, Sound> all;
		return all;
	}

	// A yes/no setting; 'def' when it isn't in the config.
	bool setting(const char* key, bool def = true) {
		std::string s;
		config->value(key, s, def ? "yes" : "no");
		return def ? s != "no" : s == "yes";
	}

	bool enabled() {
		static int on = -1;
		if (on < 0) {
			on = setting("config/audio/effects/relit_sounds") ? 1 : 0;
		}
		Audio* audio = Audio::get_ptr();
		return on == 1 && audio && audio->are_effects_enabled();
	}

	// Its takes, loaded the first time it's asked for.
	Sound& get(const std::string& name) {
		auto it = sounds().find(name);
		if (it != sounds().end()) {
			return it->second;
		}
		Sound& s = sounds()[name];
		const bool trace = setting("config/audio/effects/trace_relit_sfx", false);
		for (int n = 0; n < 16; n++) {
			// The macOS app keeps its own copies in the bundle, not in <DATA>.
			std::string path = get_data_file_path("relit_sounds/" + name + "_" + std::to_string(n) + ".ogg");
			if (n == 0 && (name == "rain" || name == "rain_indoor")) {
				path = get_data_file_path("relit_sounds/ambient/" + name + ".ogg");
			}
			if (n == 0 && name == "snow_air" && !U7exists(path)) {
				path = get_data_file_path("relit_sounds/ambient/snow.ogg");
			}
			if (n == 0 && name == "cave_air" && !U7exists(path)) {
				path = get_data_file_path("relit_sounds/ambient/dungeon.ogg");
			}
			if (!U7exists(path)) {
				break;
			}
			auto in = U7open_in(path.c_str());
			if (!in) {
				Audio::get_ptr()->missing_sfx(path);
				break;
			}
			std::vector<char> data((std::istreambuf_iterator<char>(*in)), std::istreambuf_iterator<char>());
			if (!data.empty()) {
				s.takes.push_back(std::move(data));
				if (trace) {
					std::cout << "[Relit SFX] loaded " << path << std::endl;
				}
			} else {
				Audio::get_ptr()->missing_sfx(path);
				break;
			}
		}
		return s;
	}

	int pick(Sound& s) {
		static std::minstd_rand rng(1234567);
		const int               n = int(s.takes.size());
		int                     k = int(rng() % unsigned(n));
		if (n > 1 && k == s.last) {
			k = (k + 1 + int(rng() % unsigned(n - 1))) % n;
		}
		s.last = k;
		return k;
	}
}    // namespace

bool Relit_sounds::have(const std::string& name) {
	return !get(name).takes.empty();
}

static int play_take(const std::string& name, int volume) {
	if (!enabled() || volume <= 0) {
		return -1;
	}
	const int sample = Audio::action_sfx(name, -1);
	if (sample >= 0) {
		return Audio::get_ptr()->play_sound_effect(sample, volume);
	}
	Sound& s = get(name);
	if (s.takes.empty()) {
		Audio::get_ptr()->missing_sfx(name);
		return -1;
	}
	const std::vector<char>& d = s.takes[size_t(pick(s))];
	return Audio::get_ptr()->copy_and_play_sfx(reinterpret_cast<const uint8*>(d.data()), uint32(d.size()), false, volume);
}

bool Relit_sounds::play(const std::string& name, int volume) {
	return play_take(name, volume) >= 0;
}

void Relit_sounds::loop(const std::string& name, int volume) {
	Audio* audio = Audio::get_ptr();
	Sound& s     = get(name);
	const int sample = Audio::action_sfx(name, -1);
	if (enabled() && volume > 0 && sample < 0 && s.takes.empty()) {
		audio->missing_sfx(name);
	}
	if (!enabled() || volume <= 0 || (sample < 0 && s.takes.empty())) {
		stop_loop(name);
		return;
	}
	if (s.loop != -1 && audio->is_playing(s.loop)) {
		audio->set_loop_volume(s.loop, volume);
		return;
	}
	if (sample >= 0) {
		s.loop = audio->play_sound_effect(sample, volume, 0, -1);
		return;
	}
	const std::vector<char>& d = s.takes[size_t(pick(s))];
	s.loop = audio->copy_and_play_loop(reinterpret_cast<const uint8*>(d.data()), uint32(d.size()), volume);
}

void Relit_sounds::stop_loop(const std::string& name) {
	auto it = sounds().find(name);
	if (it == sounds().end() || it->second.loop == -1) {
		return;
	}
	if (Audio* audio = Audio::get_ptr()) {
		audio->stop_sample(it->second.loop);
	}
	it->second.loop = -1;
}

bool Relit_sounds::supported_game() {
	return (GAME_BG || (GAME_SI && !GAME_SIB)) && Game::get_modtitle().empty();
}

bool Relit_sounds::is_wolf(int shape) {
	return (shape == 537 || (GAME_SI && shape == 447)) && supported_game();
}

static bool loop_playing(const char* name) {
	Audio* audio = Audio::get_ptr();
	const auto it = sounds().find(name);
	return it != sounds().end() && audio && audio->is_playing(it->second.loop);
}

namespace {
	struct Region {
		const char* day;
		const char* night;
		int level;
	};

	constexpr Region regions[] = {
			{"monitor_day", "monitor_night", 21}, {"fawn_day", "fawn_night", 20},
			{"moonshade_day", "moonshade_night", 21}, {"gorlab_day", "gorlab_night", 32},
			{"ophidian_day", "ophidian_night", 28}};

	// Town guard districts and the swamp and temple bounds in SI getLocationID.
	const Region* island_region(const Tile_coord& t) {
		auto in = [&](int x, int y, int end_x, int end_y) {
			return t.tx >= x && t.tx <= end_x && t.ty >= y && t.ty <= end_y;
		};
		if (in(670, 2430, 1134, 2799)) {
			return &regions[0];
		}
		if (in(895, 1604, 1172, 1959)) {
			return &regions[1];
		}
		if (in(0x834, 0x6bb, 0x9be, 0x84e)) {
			return &regions[2];
		}
		if (in(0x540, 0x580, 0x5f0, 0x670) || in(0x5f0, 0x55a, 0x6ea, 0x640)) {
			return &regions[3];
		}
		// Logic, Tolerance, Discipline, Emotion, Enthusiasm and Ethicality.
		if (in(0xa8f, 0x04f, 0xae0, 0x0a0) || in(0x5c0, 0x1dc, 0x6f8, 0x236)
			|| in(0x550, 0x1d0, 0x590, 0x210) || in(0x6e0, 0x250, 0x72f, 0x2af)
			|| in(0xb00, 0x050, 0xb8f, 0x07f) || in(0x580, 0x390, 0x5bf, 0x3ef)
			|| in(0x8c0, 0x120, 0x93f, 0x14f) || in(0x8b0, 0x310, 0x8ff, 0x35f)
			|| in(0x9a0, 0x300, 0xaff, 0x38f)) {
			return &regions[4];
		}
		return nullptr;
	}

	bool region_playing() {
		for (const auto& region : regions) {
			if (loop_playing(region.day) || loop_playing(region.night)) {
				return true;
			}
		}
		return false;
	}
}

bool Relit_sounds::outdoor_ambience_playing() {
	return loop_playing("britannia_day") || loop_playing("britannia_night")
		   || loop_playing("rain") || loop_playing("rain_indoor")
		   || loop_playing("forest_night") || loop_playing("snow_air") || skara_brae_playing()
		   || (GAME_SI && region_playing());
}

bool Relit_sounds::skara_brae_playing() {
	return loop_playing("skara_day") || loop_playing("skara_night");
}

bool Relit_sounds::exploration_ambience_playing() {
	return outdoor_ambience_playing() || loop_playing("cave_air") || loop_playing("dune_wind");
}

// The display's dungeon flag can lag a teleport between equal-height
// roofs. Read the actual mountain cover above the listener instead.
static bool under_cave_roof(const Actor* actor) {
	Map_chunk* chunk = actor ? actor->get_chunk() : nullptr;
	return chunk && chunk->has_dungeon() && chunk->is_dungeon(actor->get_tx(), actor->get_ty()) > actor->get_lift();
}

static void update_cave(Game_window* gwin, uint32 now) {
	constexpr int           air_volume = 78;
	static const bool       reverb     = setting("config/audio/effects/cave_reverb");
	static const bool       ambience   = setting("config/audio/effects/cave_ambience");
	static float            level      = 0.f;
	static uint32           last       = 0;
	static uint32           since_drop = 0;
	static uint32           delay      = 0;
	static std::minstd_rand rng(17313);
	static const bool rooms = setting("config/audio/effects/room_reverb");
	const bool active = enabled() && gwin->get_main_actor() && Relit_sounds::supported_game();
	const bool inside = active && under_cave_roof(gwin->get_main_actor());
	if (auto* mixer = Pentagram::AudioMixer::get_instance()) {
		using Space = Pentagram::AudioMixer::Space;
		const bool room = active && !inside && rooms && gwin->is_main_actor_inside();
		mixer->setSpace(inside && reverb ? Space::cave : room ? Space::room : Space::open);
	}
	const uint32 elapsed = std::min<uint32>(now - last, 100);
	last                 = now;
	if (!inside || !ambience) {
		delay = 0;
		if (level > 0) {
			level = std::max(0.f, level - elapsed / 850.f);
			Relit_sounds::loop("cave_air", int(air_volume * level));
		}
		return;
	}
	level = std::min(1.f, level + elapsed / 700.f);
	Relit_sounds::loop("cave_air", int(air_volume * level));
	if (!delay) {
		since_drop = now;
		delay      = 1100 + rng() % 1500;
	} else if (now - since_drop >= delay) {
		Relit_sounds::play("cave_drop", 53 + int(rng() % 14));
		since_drop = now;
		delay      = 4900 + rng() % 7200;
	}
}

namespace {
	// Use a Studio pick when present, otherwise rotate the local recordings.
	template <typename Source>
	int animal_call(const std::string& name, const Source& source, int volume) {
		Audio*    audio  = Audio::get_ptr();
		const int sample = Audio::action_sfx(name, -1);
		if (sample >= 0) {
			return audio->play_sound_effect(sample, source, volume);
		}
		Sound& sound = get(name);
		if (sound.takes.empty()) {
			audio->missing_sfx(name);
			return -1;
		}
		const auto& clip = sound.takes[size_t(pick(sound))];
		using Pentagram::SoundGroup;
		const auto group = name == "dragon_jet" ? SoundGroup::breath : SoundGroup::presence;
		const int channel = audio->copy_and_play_sfx(
				reinterpret_cast<const uint8*>(clip.data()), uint32(clip.size()), false, volume, group);
		return channel < 0 ? -1 : audio->update_sound_effect(channel, source);
	}

	// Either the rat or the Avatar can close the gap. A whole group
	// shares the same cooldown, and standing still never triggers a call.
	void rat_passing(const Actor* moving, Actor* avatar) {
		static std::minstd_rand rng(8173);
		static uint32 last = 0, cooldown = 0;
		const uint32 now = SDL_GetTicks();
		if (now - last < cooldown || !avatar || avatar->is_dead()) {
			return;
		}
		constexpr int range = 3;
		const Actor* rat = nullptr;
		if (moving == avatar) {
			Actor_vector nearby;
			avatar->find_nearby_actors(nearby, 523, range);
			for (Actor* other : nearby) {
				if (other->can_act() && !other->is_in_party() && avatar->distance(other) <= range
					&& (!rat || avatar->distance(other) < avatar->distance(rat))) {
					rat = other;
				}
			}
		} else if (!moving->is_dead() && !moving->is_in_party() && avatar->distance(moving) <= range) {
			rat = moving;
		}
		if (rat && animal_call("rat_squeak", rat, 54) >= 0) {
			last     = now;
			cooldown = 10000 + rng() % 8000;
		}
	}

	// Only the Avatar's movement can start a spat. Walking alongside
	// the same cat, or crossing a group, should not retrigger it.
	void cat_passing(Actor* avatar) {
		static Game_object_weak previous;
		static uint32 last = 0;
		const uint32 now = SDL_GetTicks();
		Actor_vector nearby;
		avatar->find_nearby_actors(nearby, 495, 1);
		Actor* cat = nullptr;
		for (Actor* other : nearby) {
			if (other->can_act() && !other->is_in_party() && !other->get_target()
				&& other->get_schedule_type() != Schedule::combat && avatar->distance(other) <= 1) {
				cat = other;
				break;
			}
		}
		if (!cat) {
			previous.reset();
			return;
		}
		if (previous.lock().get() == cat) {
			return;
		}
		previous = weak_from_obj(cat);
		if ((!last || now - last >= 8000) && animal_call("cat_scuffle", cat, 86) >= 0) {
			last = now;
		}
	}

	// One call for the whole pack. Keep only a weak reference so a wolf
	// can leave the map or die while its howl is playing.
	struct Wolf_calls {
		Game_object_weak pending, caller;
		bool             arrival = false;
		int              channel  = -1;
		uint32           checked  = 0;
		uint32           since    = 0;
		uint32           cooldown = 0;
		std::minstd_rand rng{98731};

		void stop() {
			if (channel >= 0 && Audio::get_ptr()) {
				Audio::get_ptr()->stop_sound_effect(channel);
			}
			channel = -1;
			caller.reset();
		}

		void quiet(uint32 now) {
			pending.reset();
			stop();
			since    = now;
			cooldown = 12000;
		}

		// A cached-in egg triggers up to 32 tiles away and scatters its
		// wolves another five. Let the howl carry past the mixer's 24-tile
		// limit while preserving its direction and distance falloff.
		static Tile_coord arrival_position(const Actor* avatar, const Actor* wolf) {
			const auto at = avatar->get_tile();
			const auto to = wolf->get_center_tile();
			const double scale = 28.0 / (28.0 + std::sqrt(at.square_distance_2d(to)));
			Tile_coord pos(at.tx + std::lround(Tile_coord::delta(at.tx, to.tx) * scale),
						   at.ty + std::lround(Tile_coord::delta(at.ty, to.ty) * scale), to.tz);
			pos.fixme();
			return pos;
		}

		void howl(Actor* wolf, const Tile_coord& pos, uint32 now, bool on_spawn) {
			channel = animal_call("wolf_howl", pos, 100);
			if (channel >= 0) {
				caller   = weak_from_obj(wolf);
				arrival  = on_spawn;
				since    = now;
				cooldown = 26000 + rng() % 23000;
			}
			checked = now;
		}

		void update(Game_window* gw, uint32 now) {
			// Consume the whole batch once, after placement and camera movement.
			const auto spawned = pending.lock();
			pending.reset();
			Audio* audio  = Audio::get_ptr();
			Actor* avatar = gw->get_main_actor();
			if (!avatar || !Relit_sounds::supported_game() || !enabled() || gw->in_combat() || avatar->is_dead()) {
				if (channel >= 0) {
					quiet(now);
				}
				return;
			}
			if (channel >= 0 && !audio->is_playing(channel)) {
				channel = -1;
				caller.reset();
			}
			if (spawned && channel < 0 && now - since >= cooldown) {
				Actor* wolf = spawned->as_actor();
				if (wolf && wolf->can_act() && !wolf->is_in_party() && wolf->get_map() == avatar->get_map()
					&& avatar->distance(wolf) <= 37) {
					howl(wolf, arrival_position(avatar, wolf), now, true);
					return;
				}
			}
			if (channel < 0 && (now - checked < 500 || now - since < cooldown)) {
				return;
			}
			// While the sound is playing, watch the caller on every frame.
			const auto source = caller.lock();
			if (channel >= 0) {
				Actor* wolf = source ? source->as_actor() : nullptr;
				if (!wolf || !wolf->can_act() || !Relit_sounds::is_wolf(wolf->get_shapenum()) || wolf->get_map() != avatar->get_map()
					|| avatar->distance(wolf) > (arrival ? 40 : 20)
					|| (!arrival && (wolf->get_target() || wolf->get_schedule_type() == Schedule::combat))) {
					quiet(now);
					return;
				}
				if (now - checked < 100) {
					return;
				}
				// Hostile wolves can spawn with a combat schedule. Allow
				// the warning during approach until wolf_attack() fires.
				if (arrival) {
					checked = now;
					channel = audio->update_sound_effect(channel, arrival_position(avatar, wolf));
					return;
				}
			}
			checked = now;
			Actor_vector wolves;
			avatar->find_nearby_actors(wolves, 537, 20);
			if (GAME_SI) {
				avatar->find_nearby_actors(wolves, 447, 20);    // Timberwolves.
			}
			Actor* nearest = nullptr;
			for (Actor* wolf : wolves) {
				if (!wolf->can_act() || wolf->is_in_party() || avatar->distance(wolf) > 20) {
					continue;
				}
				if (wolf->get_target() || wolf->get_schedule_type() == Schedule::combat) {
					quiet(now);
					return;
				}
				if (!nearest || avatar->distance(wolf) < avatar->distance(nearest)) {
					nearest = wolf;
				}
			}
			if (channel >= 0) {
				channel = audio->update_sound_effect(channel, source.get());
				return;
			}
			if (nearest) {
				howl(nearest, nearest->get_center_tile(), now, false);
			}
		}
	};

	Wolf_calls wolf_calls;

	// SI tracks 45-48 use the same recordings as BG tracks 56-59.
	// Keep one performance at a time and let a double-click take priority.
	struct Performance {
		Game_object_weak source;
		int              channel = -1;
		bool             automatic = false;
		uint32           seen = 0;

		void stop() {
			if (channel >= 0 && Audio::get_ptr()) {
				Audio::get_ptr()->stop_sound_effect(channel);
			}
			channel = -1;
			source.reset();
		}

		void update(Game_window* gw, uint32 now) {
			if (channel < 0) {
				return;
			}
			const auto obj = source.lock();
			const auto* owner = obj ? obj->get_outermost() : nullptr;
			if (!owner || owner->is_pos_invalid() || owner->get_map() != gw->get_map() || !enabled() || !Relit_sounds::supported_game()
				|| (automatic && now - seen > 750)) {
				stop();
				return;
			}
			channel = Audio::get_ptr()->update_sound_effect(channel, owner);
		}

		bool play(Game_object* obj, int requested) {
			if (!obj || !Relit_sounds::supported_game() || !enabled()) {
				return false;
			}
			int track;
			switch (obj->get_shapenum()) {
			case 689: track = 57; break;    // Harpsichord
			case 690: track = 56; break;    // Xylophone
			case 691:    // Lyre in BG, goblin in SI.
				if (!GAME_BG) {
					return false;
				}
				track = 58;
				break;
			case 745: track = 58; break;    // Harp
			case 692: track = 59; break;    // Lute
			default: return false;
			}
			const int song = Audio::game_music(track);
			const bool npc = requested == 0;
			const auto* owner = obj->get_outermost();
			auto* gw = Game_window::get_instance();
			if ((!npc && requested != song) || owner->is_pos_invalid() || !gw->get_main_actor()
				|| owner->get_map() != gw->get_map() || (npc && gw->get_main_actor()->distance(owner) > 16)) {
				return false;
			}
			const std::string name = std::to_string(track) + "bg.ogg";
			std::string path = "<MUSIC>/" + name;
			if (U7exists("<PATCH>/music/0" + std::to_string(song) + ".ogg")) {
				path = "<PATCH>/music/0" + std::to_string(song) + ".ogg";
			} else if (U7exists("<PATCH>/music/" + name)) {
				path = "<PATCH>/music/" + name;
			}
			if (!U7exists(path)) {
				return false;
			}
			auto in = U7open_in(path.c_str());
			if (!in) {
				return false;
			}
			const std::vector<char> data((std::istreambuf_iterator<char>(*in)), std::istreambuf_iterator<char>());
			if (data.empty()) {
				return false;
			}
			// Match the four quiet stock recordings. Custom tracks retain their own level.
			constexpr int levels[] = {1050, 530, 500, 800};
			int volume = path == "<MUSIC>/" + name ? levels[track - 56] : 240;
			if (npc) {
				volume = volume * 3 / 5;
			}
			stop();
			auto* audio = Audio::get_ptr();
			channel = audio->copy_and_play_sfx(reinterpret_cast<const uint8*>(data.data()), uint32(data.size()), false, volume);
			if (channel < 0) {
				return false;
			}
			source = weak_from_obj(obj);
			automatic = npc;
			seen = SDL_GetTicks();
			update(gw, seen);
			return true;
		}
	};

	Performance performance;

	// Each species owns its caller, channel and timer. Stagger the first
	// calls when the Avatar arrives in a mixed pasture.
	struct Animal_calls {
		int              min_range, range;
		int              shape;
		const char*      sound;
		int              volume;
		uint32           first_delay;
		std::minstd_rand rng;
		Game_object_weak caller;
		int              channel = -1;
		uint32           checked = 0, last = 0, pause = 0, arrived = 0;

		Animal_calls(int id, const char* name, int level, uint32 delay, int from = 0, int to = 14)
				: min_range(from), range(to), shape(id), sound(name), volume(level), first_delay(delay), rng(46193 + id) {}

		// In SI, 504 is an ice raft and the two horse shapes are
		// a crystal and a wand. Hounds share the dogs' call timer.
		int primary() const {
			if (GAME_SI && shape == 727) {
				return -1;
			}
			return GAME_SI && shape == 504 ? 978 : shape;
		}

		int secondary() const {
			if (GAME_SI && shape == 496) {
				return 874;
			}
			return GAME_BG && shape == 727 ? 476 : -1;
		}

		bool can_call(Actor* animal, Actor* avatar) const {
			return animal && (animal->get_shapenum() == primary() || animal->get_shapenum() == secondary())
				   && !animal->is_pos_invalid() && animal->get_map() == avatar->get_map()
				   && animal->can_act() && !animal->is_in_party() && avatar->distance(animal) <= range
				   && (shape == 504 || (!animal->get_target() && animal->get_schedule_type() != Schedule::combat));
		}

		void update(Game_window* gw, uint32 now) {
			if (channel < 0 && (now - checked < 500 || now - last < pause)) {
				return;
			}
			Actor* avatar = gw->get_main_actor();
			Audio* audio = Audio::get_ptr();
			// A dragon can already be hunting the party when it comes within earshot.
			const bool quiet = !avatar || avatar->is_dead() || !Relit_sounds::supported_game() || primary() < 0 || !enabled()
							   || (shape != 504 && (gw->in_combat() || Relit_sounds::wildlife_quiet()));
			if (channel >= 0) {
				const auto source = caller.lock();
				if (quiet || !source || !can_call(source->as_actor(), avatar)) {
					if (audio) {
						audio->stop_sound_effect(channel);
					}
					channel = -1;
				} else {
					channel = audio->update_sound_effect(channel, source.get());
				}
				return;
			}
			checked = now;
			if (quiet) {
				arrived = 0;
				return;
			}
			Actor_vector nearby;
			// A dragon's invisibility spell hides it, but it can still be heard.
			const auto mask = shape == 504 ? FindMask::LiveNPC | FindMask::Invisible : FindMask::LiveNPC;
			avatar->find_nearby_actors(nearby, primary(), range, static_cast<int>(mask));
			if (secondary() >= 0) {
				avatar->find_nearby_actors(nearby, secondary(), range);
			}
			Actor* nearest = nullptr;
			for (Actor* animal : nearby) {
				if (can_call(animal, avatar) && avatar->distance(animal) >= min_range
					&& (!nearest || avatar->distance(animal) < avatar->distance(nearest))) {
					nearest = animal;
				}
			}
			if (!nearest) {
				arrived = 0;
				return;
			}
			if (!arrived) {
				arrived = now;
			}
			if (now - arrived < first_delay) {
				return;
			}
			if (shape == 504) {
				// Share the original scripted roar and its overlap check with
				// usecode. Let the positional mixer handle distance and walls.
				const int roar = Audio::action_sfx(sound, GAME_SI ? -1 : Audio::action_sfx("script", shape, 33));
				if (roar < 0) {
					return;
				}
				if (audio->is_sfx_playing(roar)) {
					last = now;
					pause = 12000;
					return;
				}
				channel = audio->play_sound_effect(roar, nearest, volume);
			} else {
				const int level = volume * std::min(12, range + 2 - avatar->distance(nearest)) / 12;
				channel = animal_call(sound, nearest, level);
			}
			if (channel >= 0) {
				caller = weak_from_obj(nearest);
				last = now;
				if (shape == 504
					&& (nearest->get_schedule_type() == Schedule::combat || nearest->get_target() || gw->in_combat())) {
					pause = 11000 + rng() % 7000;
				} else {
					pause = shape == 496 ? 26000 + rng() % 20000 : 16000 + rng() % 13000;
				}
			}
		}
	};

	Animal_calls sheep(970, "sheep_bleat", 77, 0);
	Animal_calls cows(500, "cow_moo", 90, 2000);
	Animal_calls horses(727, "horse_whinny", 78, 4500);
	Animal_calls dogs(496, "dog_bark", 78, 1200, 6, 20);
	Animal_calls dragons(504, "use-dragon", 255, 0, 0, 18);
	Uint64 cricket_resume = 0;

	// Habitat checks run twice a second. Smooth the loop on every frame.
	struct Ambient_loop {
		int target = 0;
		float volume = 0;
		uint32 last_frame = 0;

		void update(const char* name, uint32 now, bool wildlife = false) {
			const float elapsed = float(std::min<uint32>(now - last_frame, 100));
			last_frame = now;
			if (target == 0 && volume == 0) {
				return;
			}
			const bool hush = wildlife && Relit_sounds::wildlife_quiet();
			const float level = hush ? .16f * target : float(target);
			volume += std::clamp(level - volume, -elapsed / (hush ? 6.f : 20.f), elapsed / 35.f);
			Relit_sounds::loop(name, int(volume));
		}
	};

	struct Forest_sounds : Ambient_loop {
		uint32 since = 0, interval = 0;
		uint32 last_song = 0, song_interval = 0;
		int    song = -1;
		bool   near_trees = false, dense = false;
		std::minstd_rand rng{86399};
	};

	Forest_sounds woods;

	// The island narrows at Horance's tower and at the southern tip.
	// Follow the coast in chunk bands so the mainland across the channel
	// keeps its own ambience.
	bool on_skara_brae(const Tile_coord& t) {
		const int x = t.tx / c_tiles_per_chunk;
		const int y = t.ty / c_tiles_per_chunk;
		return (y >= 82 && y <= 90 && x >= 8 && x <= 18)
			   || (y >= 91 && y <= 94 && x >= 9 && x <= 21)
			   || (y >= 95 && y <= 104 && x >= 10 && x <= 27)
			   || (y >= 105 && y <= 108 && x >= 13 && x <= 21);
	}

	// Share the seasonal sunrise and sunset across all daylight loops.
	float daylight_mix(Game_window* gw) {
		const auto* clock = gw->get_clock();
		float length = 16.f, peak = 0.f;
		if (Climate::active()) {
			Climate::sun_for(clock->get_total_minutes(), length, peak);
		}
		const float hour = clock->get_hour() + clock->get_minute() / 60.f;
		// Keep the full half-hour crossfade on the daylight side of dusk and dawn.
		return std::clamp(length - 2.f * std::abs(hour - 13.f), 0.f, 1.f);
	}

	// Streets and floors mark a settlement even when the Avatar is on grass
	// in a square. Sample a world-aligned grid so successive steps see the
	// same paving until it passes the edge of the neighbourhood.
	float town_ambience_gain(Game_map* map, const Tile_coord& at) {
		constexpr int stride = 3, radius = 24;
		const int cx = (at.tx + 1) / stride * stride;
		const int cy = (at.ty + 1) / stride * stride;
		Hd_object_table& table = Hd_object_table::get();
		int paved = 0;
		for (int dy = -radius; dy <= radius; dy += stride) {
			for (int dx = -radius; dx <= radius; dx += stride) {
				const int x = (cx + dx + c_num_tiles) % c_num_tiles;
				const int y = (cy + dy + c_num_tiles) % c_num_tiles;
				Map_chunk* chunk = map->get_chunk_unsafe(x / c_tiles_per_chunk, y / c_tiles_per_chunk);
				if (chunk) {
					const ShapeID flat = chunk->get_flat(x % c_tiles_per_chunk, y % c_tiles_per_chunk);
					if (!flat.is_invalid() && table.is_paved(flat.get_shapenum())) {
						++paved;
					}
				}
			}
		}
		// Ignore isolated paving. At about 20% coverage leave another
		// 6 dB for music and local sounds, with a gradual change at the edge.
		return 1.f - .5f * std::clamp((paved - 10) / 48.f, 0.f, 1.f);
	}

	// Raise the forest by about 3.5 dB. Taper the extra gain to zero
	// as the town mix goes from full level to half level.
	float forest_gain(float town_gain) {
		return 1.f + (town_gain - .5f);
	}

	float britannia_ambience_gain(Game_window* gw) {
		// Forest_sounds in the renderer distinguishes tree crowns from roofs.
		if ((gw->is_main_actor_inside() && !woods.dense) || gw->is_in_dungeon()) {
			return 0;
		}
		const auto* avatar = gw->get_main_actor();
		auto* chunk = avatar->get_chunk();
		if (!chunk) {
			return 0;
		}
		const ShapeID flat = chunk->get_flat(avatar->get_tx(), avatar->get_ty());
		if (flat.is_invalid()) {
			return 0;
		}
		// The original water flag also covers marsh pools. Keep the same
		// outdoor loop across wet and dry swamp tiles, as frogs call over it.
		if (flat.get_info().is_water()
			&& Hd_object_table::get().material(flat.get_shapenum(), flat.get_framenum()) != Gbuf::Swamp) {
			return 0;
		}
		const auto& light = Light_frame::get();
		const float weather = std::max({light.rain, light.snow, light.snow_cover});
		const float town = town_ambience_gain(gw->get_map(), avatar->get_tile());
		return std::clamp(1.f - weather, 0.f, 1.f) * town * (woods.dense ? forest_gain(town) : 1.f);
	}

	int dune_wind_level(Game_window* gw) {
		const Actor* avatar = gw->get_main_actor();
		Game_map* map = gw->get_map();
		if (!avatar || !map || !Relit_sounds::supported_game() || !enabled() || gw->is_main_actor_inside() || gw->is_in_dungeon()
			|| gw->get_moving_barge() || under_cave_roof(avatar)) {
			return 0;
		}
		// Use the terrain's dune flags even with HD lighting off. Reject
		// beaches and grade the wind by the expanse of sand around us.
		const Tile_coord at = avatar->get_tile();
		Hd_object_table& table = Hd_object_table::get();
		int dunes = 0, water = 0;
		for (int dy = -8; dy <= 8; dy += 2) {
			for (int dx = -8; dx <= 8; dx += 2) {
				const int x = (at.tx + dx + c_num_tiles) % c_num_tiles;
				const int y = (at.ty + dy + c_num_tiles) % c_num_tiles;
				Map_chunk* chunk = map->get_chunk(x / c_tiles_per_chunk, y / c_tiles_per_chunk);
				if (!chunk) {
					continue;
				}
				const ShapeID flat = chunk->get_flat(x % c_tiles_per_chunk, y % c_tiles_per_chunk);
				if (flat.is_invalid()) {
					continue;
				}
				if (flat.get_info().is_water() || table.material(flat.get_shapenum(), flat.get_framenum()) == Gbuf::Water) {
					++water;
				} else if (table.is_dunes(flat.get_shapenum())) {
					++dunes;
				}
			}
		}
		if (water >= 10 || dunes <= 36) {
			return 0;
		}
		const float gale = Climate::active() ? Climate::get().now().gale : 0.f;
		return int((54.f + 16.f * gale) * std::min(1.f, (dunes - 36) / 32.f));
	}

	// Permanent snow in the north is part of the map, independent of
	// weather. Keep summer birds and insect beds out of the frozen fields.
	bool snow_field(const Actor* avatar) {
		if (!GAME_SI || !avatar || !avatar->get_chunk()) {
			return false;
		}
		const auto flat = avatar->get_chunk()->get_flat(avatar->get_tx(), avatar->get_ty());
		return !flat.is_invalid() && Hd_object_table::get().is_snow(flat.get_shapenum())
			   && !flat.get_info().is_water();
	}

	void update_outdoor_ambience(Game_window* gw, uint32 now) {
		static Ambient_loop wind, snow, rain, indoor_rain, country_day, country_night, island_day, island_night;
		static Ambient_loop regional[std::size(regions)][2];
		static uint32 checked = 0;
		if (now - checked >= 500) {
			checked = now;
			wind.target = dune_wind_level(gw);
			for (auto& pair : regional) {
				pair[0].target = pair[1].target = 0;
			}
			rain.target = indoor_rain.target = snow.target = 0;
			const Actor* avatar = gw->get_main_actor();
			const auto weather = gw->get_effects()->get_weather();
			const auto& light = Light_frame::get();
			const bool raining = weather == 2 || light.rain > .05f;
			const bool snowing = weather == 1 || light.snow > .05f;
			if (avatar && Relit_sounds::supported_game() && enabled() && !under_cave_roof(avatar) && !gw->is_in_dungeon()) {
				const bool inside = gw->is_main_actor_inside();
				if (raining) {
					(inside ? indoor_rain : rain).target = int((inside ? 38 : 60) * std::max(.45f, light.rain));
				} else if (snowing && !inside) {
					snow.target = 32;
				}
			}
			country_day.target = country_night.target = island_day.target = island_night.target = 0;
			if (avatar && gw->get_map() && gw->get_map()->get_num() == 0 && Relit_sounds::supported_game()
				&& enabled() && !gw->get_moving_barge()) {
				const float sunlight = daylight_mix(gw);
				const auto* region = GAME_SI ? island_region(avatar->get_tile()) : nullptr;
				const bool cave = under_cave_roof(avatar);
				if (region && (!cave || region == &regions[4])) {
					wind.target = 0;
					// Under a temple roof, leave room for the cave air and its echo.
					const float level = region->level * (cave ? .4f : gw->is_main_actor_inside() ? .25f : 1.f);
					auto& pair = regional[region - regions];
					pair[0].target = int(level * std::sqrt(sunlight));
					pair[1].target = int(level * std::sqrt(1.f - sunlight));
				} else if (cave) {
					wind.target = 0;
				} else if (snow_field(avatar) || snowing) {
					wind.target = 0;
					snow.target = gw->is_main_actor_inside() ? 0 : 32;
				} else if (GAME_BG && on_skara_brae(avatar->get_tile())) {
					const float level = (gw->is_main_actor_inside() ? 32.f : 64.f)
										* town_ambience_gain(gw->get_map(), avatar->get_tile());
					island_day.target = int(level * std::sqrt(sunlight));
					island_night.target = int(level * std::sqrt(1.f - sunlight));
				} else if (!wind.target) {
					const float gain = britannia_ambience_gain(gw);
					country_day.target = int(36.f * std::sqrt(sunlight) * gain);
					// Dense woods have their own night insects and owl calls.
					if (!woods.target) {
						country_night.target = int(32.f * std::sqrt(1.f - sunlight) * gain);
					}
				}
			}
		}
		for (size_t i = 0; i < std::size(regions); ++i) {
			regional[i][0].update(regions[i].day, now, true);
			regional[i][1].update(regions[i].night, now, true);
		}
		wind.update("dune_wind", now);
		snow.update("snow_air", now);
		rain.update("rain", now);
		indoor_rain.update("rain_indoor", now);
		country_day.update("britannia_day", now, true);
		country_night.update("britannia_night", now, true);
		island_day.update("skara_day", now);
		island_night.update("skara_night", now);
	}
}    // namespace

namespace {
	struct Battle_sounds {
		Tile_coord source{0, 0, 0};
		Uint64 quiet_until = 0, next_hit = 0, next_beat = 0;
		Uint64 next_tread = 0, next_breath = 0, next_bones = 0, next_wing = 0;
		int    heartbeat = -1;
	};
	Battle_sounds battle;

	// Each family shares a minimum interval. An entire crowd crossing
	// a tile together should sound like movement, not a row of attacks.
	void creature_step(const Actor* act, Game_window* gw) {
		const int  shape  = act->get_shapenum();
		const bool si     = Game::get_game_type() == SERPENT_ISLE;
		const bool giant  = shape == 501 || shape == (si ? 372 : 533);
		const bool dragon = si ? (shape == 877 || shape == 460 || shape == 798 || shape == 978) : (shape == 504 || shape == 505);
		if ((!giant && !dragon && shape != 528) || act->is_in_party()
			|| act->is_dead() || act->is_knocked_out()
			|| (!act->get_target() && act->get_schedule_type() != Schedule::combat)
			|| !gw->get_main_actor() || act->get_map() != gw->get_map() || act->distance(gw->get_main_actor()) > 12
			|| !enabled()) {
			return;
		}
		const auto now = SDL_GetTicks();
		auto play = [&](const char* route, int volume, Uint64& next, int gap) {
			if (now < next) {
				return;
			}
			next = now + gap;
			const int sample = Audio::combat_sfx(route);
			if (sample >= 0) {
				Audio::get_ptr()->play_sound_effect(sample, act, volume);
			}
		};
		if (giant) {
			if (!act->get_info().quake_on_walk()) {
				play("presence/tread", 126, battle.next_tread, 380);
			}
			play("presence/breath", 115, battle.next_breath, 3700);
		} else if (dragon) {
			play("presence/wing", 125, battle.next_wing, 880);
		} else {
			play("presence/bones", 93, battle.next_bones, 510);
		}
	}

	void update_heartbeat(Game_window* gw, Uint64 now) {
		static const bool on = setting("config/audio/effects/player_condition");
		const Actor* avatar = gw->get_main_actor();
		const int hp = avatar ? avatar->get_property(Actor::health) : 0;
		const int max_hp = avatar ? avatar->get_property(Actor::strength) : 0;
		if (!on || hp <= 0 || hp * 4 > max_hp || !gw->in_combat() || Combat::is_paused()
			|| avatar->is_dead() || avatar->is_knocked_out() || gw->main_actor_dont_move() || !enabled()) {
			if (battle.heartbeat >= 0 && Audio::get_ptr()) {
				Audio::get_ptr()->stop_sample(battle.heartbeat);
				battle.heartbeat = -1;
			}
			battle.next_beat = 0;
			return;
		}
		if (now >= battle.next_beat) {
			const int level = 100 - 400 * hp / max_hp;
			battle.next_beat = now + 990 - 4 * level;
			const int sample = Audio::action_sfx("heartbeat", -1);
			if (sample >= 0) {
				battle.heartbeat = Audio::get_ptr()->play_sound_effect(sample, 76 + level / 2);
			}
		}
	}
}    // namespace

void Relit_sounds::reset_combat() {
	if (battle.heartbeat >= 0 && Audio::get_ptr()) {
		Audio::get_ptr()->stop_sample(battle.heartbeat);
	}
	battle = {};
}

void Relit_sounds::heavy_hit(const Actor* target, bool bone) {
	const auto now = SDL_GetTicks();
	if (!enabled() || now < battle.next_hit || target->is_pos_invalid()) {
		return;
	}
	const int sample = Audio::combat_sfx(bone ? "weight/bone" : "weight/body");
	if (sample >= 0 && Audio::get_ptr()->play_sound_effect(sample, target, 153) >= 0) {
		battle.next_hit = now + 110;
	}
}

bool Relit_sounds::wildlife_quiet(Tile_coord* source) {
	if (SDL_GetTicks() >= battle.quiet_until) {
		return false;
	}
	if (source) {
		*source = battle.source;
	}
	return true;
}

void Relit_sounds::disturbance(const Tile_coord& source) {
	static const bool reactive = setting("config/audio/effects/reactive_wildlife");
	auto* gw = Game_window::get_instance();
	auto* avatar = gw->get_main_actor();
	if (!reactive || !supported_game() || !avatar || gw->is_main_actor_inside() || under_cave_roof(avatar)
		|| avatar->get_tile().distance(source) > 15) {
		return;
	}
	battle.source = source;
	battle.quiet_until = SDL_GetTicks() + 4200;
	if (woods.song >= 0 && Audio::get_ptr()) {
		Audio::get_ptr()->stop_sound_effect(woods.song);
		woods.song = -1;
	}
}

bool Relit_sounds::nighttime() {
	return daylight_mix(Game_window::get_instance()) <= 0.f;
}

void Relit_sounds::tree_sounds(const Tile_coord* perch, bool dense, bool fair) {
	const uint32 now = SDL_GetTicks();
	const bool night = supported_game() && nighttime();
	if (perch && (snow_field(Game_window::get_instance()->get_main_actor()) || (GAME_SI && region_playing()))) {
		perch = nullptr;
		dense = false;
	}
	// A time jump can leave several seconds of daytime song still playing.
	if (woods.song >= 0 && (night || !dense || !fair)) {
		if (Audio* audio = Audio::get_ptr()) {
			audio->stop_sound_effect(woods.song);
		}
		woods.song = -1;
	}
	woods.target = 0;
	woods.dense  = false;
	if (!perch || !enabled()) {
		woods.near_trees = false;
		return;
	}
	woods.dense = dense;
	auto gain = [] {
		auto* gw = Game_window::get_instance();
		return forest_gain(town_ambience_gain(gw->get_map(), gw->get_main_actor()->get_tile()));
	};
	fair = fair && !wildlife_quiet();
	if (!night) {
		woods.near_trees = false;
		if (dense && fair && now - woods.last_song >= woods.song_interval) {
			woods.song = play_take("bird_forest", int(37.f * gain()));
			woods.last_song = now;
			woods.song_interval = 10000 + woods.rng() % 12000;
		}
		return;
	}
	// A lone tree can host an owl without replacing the countryside loop.
	woods.target = dense ? int((fair ? 47.f : 23.f) * gain()) : 0;
	if (!woods.near_trees && now - woods.since >= woods.interval) {
		woods.since = now;
		woods.interval = 30000 + woods.rng() % 30000;
	}
	woods.near_trees = true;
	if (fair && now - woods.since >= woods.interval) {
		animal_call("owl_call", *perch, dense ? 40 : 27);
		woods.since = now;
		woods.interval = 65000 + woods.rng() % 55000;
	}
}

bool Relit_sounds::play_instrument(Game_object* obj, int track) {
	return performance.play(obj, track);
}

bool Relit_sounds::musician_playing(Game_object* obj, bool start) {
	if (performance.channel >= 0) {
		if (performance.source.lock().get() != obj) {
			return false;
		}
		performance.seen = SDL_GetTicks();
		return true;
	}
	return start && performance.play(obj, 0) && performance.channel >= 0;
}

void Relit_sounds::wolf_spawned(Actor* wolf) {
	if (Relit_sounds::supported_game() && enabled()) {
		wolf_calls.pending = weak_from_obj(wolf);
	}
}

void Relit_sounds::wolf_attack() {
	wolf_calls.quiet(SDL_GetTicks());
}

bool Relit_sounds::snake_strike(const Actor* snake) {
	return supported_game() && enabled() && animal_call("snake_strike", snake, 196) >= 0;
}

bool Relit_sounds::has_dragon_jet(const Actor* dragon) {
	return enabled() && Hd_object_table::get().dragon_kind(dragon->get_shapenum()) == 1
		   && Game_window::get_instance()->is_hd_lighting_on() && !Light_frame::get().classic()
		   && (Audio::action_sfx("dragon_jet", -1) >= 0 || have("dragon_jet"));
}

void Relit_sounds::dragon_jet(const Actor* dragon) {
	if (enabled()) {
		animal_call("dragon_jet", dragon, 212);
	}
}

void Relit_sounds::wolf_down(const Actor* wolf) {
	if (!Relit_sounds::supported_game() || !enabled() || wolf->is_pos_invalid()) {
		return;
	}
	const Actor* avatar = Game_window::get_instance()->get_main_actor();
	if (avatar && avatar->get_map() == wolf->get_map() && avatar->distance(wolf) <= 20) {
		wolf_calls.quiet(SDL_GetTicks());
		// The body can replace the actor before the sound finishes.
		animal_call("dog_pain", wolf->get_center_tile(), 182);
	}
}

bool Relit_sounds::frog_ribbit(const Tile_coord& source, int distance) {
	if (wildlife_quiet() || !Relit_sounds::supported_game() || !enabled() || animal_call("frog_ribbit", source, 96 - 7 * distance) < 0) {
		return false;
	}
	cricket_resume = SDL_GetTicks() + 2000;
	return true;
}

bool Relit_sounds::frog_recently_called() {
	return SDL_GetTicks() < cricket_resume;
}

static std::string step_surface(const Actor* act, const char*& action) {
	Game_window*     gwin = Game_window::get_instance();
	const Tile_coord t    = act->get_tile();
	// The same floor shape can show floorboards or stone, depending on
	// its frame. Use the renderer's plank test for elevated floors too.
	if (t.tz > 0) {
		action = "walk-on-wood";
		if (Relit_sounds::supported_game()) {
			auto* support = Game_object::find_blocking(Tile_coord(t.tx, t.ty, t.tz - 1));
			if (support) {
				const int shape = support->get_shapenum();
				const int frame = support->get_framenum();
				if (shape == 212 || shape == 213 || shape == 870 || (GAME_BG && (shape == 214 || shape == 215))) {
					action = "walk-on-bridge";
				} else if (!relit::plank_object(shape, frame, GAME_SI)) {
					const auto material = Hd_object_table::get().material(shape, frame);
					if (material == Gbuf::Polished || material == Gbuf::Stone) {
						action = "walk-on-stone";
						return "step_stone";
					}
				}
			}
		}
		return "step_wood";
	}
	Map_chunk* chunk = gwin->get_map()->get_chunk(t.tx / c_tiles_per_chunk, t.ty / c_tiles_per_chunk);
	if (!chunk) {
		return "";
	}
	const ShapeID flat = chunk->get_flat(t.tx % c_tiles_per_chunk, t.ty % c_tiles_per_chunk);
	if (flat.is_invalid()) {
		action = gwin->is_in_dungeon() ? "walk-in-cave" : "walk-on-dirt";
		return gwin->is_in_dungeon() ? "step_cave" : "step_dirt";
	}
	Hd_object_table&     table  = Hd_object_table::get();
	const Gbuf::Material m      = table.material(flat.get_shapenum(), flat.get_framenum());
	const bool           inside = gwin->is_main_actor_inside();
	// The terrain's paved flag also includes planks and indoor floors.
	// Resolve them before the generic street paving fallback.
	if (Relit_sounds::supported_game()) {
		if (relit::plank_tile(flat.get_shapenum(), GAME_SI)) {
			action = "walk-on-wood";
			return "step_wood";
		}
		const int shape = flat.get_shapenum();
		if (GAME_SI && (shape == 5 || shape == 49 || shape == 50)) {
			action = "walk-in-cave";
			return "step_cave";
		}
		if (GAME_SI && ((shape >= 42 && shape <= 46) || shape == 68 || shape == 69)) {
			action = "walk-on-snow";
			return "step_snow";
		}
		if (m == Gbuf::Polished || shape == 18 || shape == 21) {
			action = "walk-on-stone";
			return "step_stone";
		}
	}
	// Ground that is always snow or ice.
	if (!gwin->is_in_dungeon() && (m == Gbuf::Snow || table.is_snow(flat.get_shapenum())) && !flat.get_info().is_water()) {
		action = "walk-on-snow";
		return "step_snow";
	}
	// Snow lying on open ground.
	if (!inside && !gwin->is_in_dungeon() && (m == Gbuf::Grass || m == Gbuf::Sand || m == Gbuf::Track || m == Gbuf::Forest)) {
		const auto& light = Light_frame::get();
		const bool snowy = light.ground_held ? light.snow_cover > 0.3f
				: Climate::active() && Climate::ground_at(t.tx, t.ty, double(gwin->get_clock()->get_total_minutes())).snow > 0.35f;
		if (snowy) {
			action = "walk-on-snow";
			return "step_snow";
		}
	}
	switch (m) {
	case Gbuf::Grass:
	case Gbuf::Forest:
	case Gbuf::Organic:
		action = m == Gbuf::Forest ? "walk-in-forest" : "walk-on-grass";
		return "step_grass";
	case Gbuf::Sand:
		if (GAME_SI && Relit_sounds::supported_game() && flat.get_shapenum() == 149) {
			action = "walk-in-swamp";
			return "step_mud";
		}
		if ((GAME_BG && Relit_sounds::supported_game()) || table.is_dunes(flat.get_shapenum())) {
			action = "walk-on-dunes";
			return "step_sand";
		}
		action = "walk-on-dirt";
		return "step_dirt";
	case Gbuf::Track:
		action = "walk-on-dirt";
		return "step_dirt";
	case Gbuf::Swamp:
	case Gbuf::Water:
		action = m == Gbuf::Swamp ? "walk-in-swamp" : "wade-in-water";
		return "step_mud";
	case Gbuf::Cave:
		action = "walk-in-cave";
		return "step_cave";
	case Gbuf::Stone:
	case Gbuf::Polished:
		action = table.is_paved(flat.get_shapenum()) ? "walk-on-paving" : "walk-on-stone";
		return "step_stone";
	default:
		break;
	}
	if (flat.get_info().is_water()) {
		action = "wade-in-water";
		return "step_mud";
	}
	if (gwin->is_in_dungeon()) {
		action = "walk-in-cave";
		return "step_cave";
	}
	// Streets are stone; floors indoors, wood.
	if (table.is_paved(flat.get_shapenum())) {
		action = "walk-on-paving";
		return "step_stone";
	}
	action = inside ? "walk-on-wood" : "walk-on-dirt";
	return inside ? "step_wood" : "step_dirt";
}

std::string Relit_sounds::footstep_name(const Actor* act) {
	const char* action = "";
	return step_surface(act, action);
}

namespace {
	Relit_sounds::Footstep_clock footsteps;

	void play_footstep(const Actor* act, bool synced) {
		const char*       action = "";
		const std::string name   = step_surface(act, action);
		if (name.empty()) {
			return;
		}
		const bool soft   = name == "step_snow" || name == "step_sand";
		const int  volume = synced ? footsteps.volume(soft) : (act == Game_window::get_instance()->get_main_actor() ? 110 : 60);
		int sample = Audio::action_sfx(action, -1);
		if (synced && sample >= 0 && (name == "step_stone" || name == "step_wood")) {
			static Relit_sounds::Step_variations stone(19241), paving(7523), wood(3187);
			const std::string                    key(action);
			auto& steps = name == "step_wood" ? wood : (key == "walk-on-paving" ? paving : stone);
			const int take = steps.next();
			if (take) {
				// Packs made before the variations still play the approved pick.
				sample = Audio::action_sfx(key + "/" + std::to_string(take), sample);
			}
		}
		if (sample >= 0) {
			Audio::get_ptr()->play_sound_effect(sample, volume);
		} else if (!synced || !Relit_sounds::have("bg_" + name) || !Relit_sounds::play("bg_" + name, volume)) {
			Relit_sounds::play(name, volume);
		}
	}
}    // namespace

void Relit_sounds::footstep(const Actor* act) {
	static const bool standard_steps = setting("config/audio/effects/footsteps", false);
	static const bool allow_steps    = setting("config/audio/effects/footsteps", true);
	Game_window*      gwin           = Game_window::get_instance();
	if (act && !act->is_in_party() && !gwin->get_moving_barge()) {
		creature_step(act, gwin);
	}
	if (act && (act == gwin->get_main_actor() || act->get_shapenum() == 523)
		&& Relit_sounds::supported_game() && enabled() && !gwin->get_moving_barge()) {
		rat_passing(act, gwin->get_main_actor());
		if (act == gwin->get_main_actor() && !act->is_dead() && !gwin->in_combat()) {
			cat_passing(gwin->get_main_actor());
		}
	}
	if (!allow_steps || !act || !act->is_in_party() || act->is_dead() || gwin->get_moving_barge() || !enabled()) {
		return;
	}
	if (Relit_sounds::supported_game()) {
		// Followers catch up in bursts. Let the Avatar set the only audible beat.
		if (act == gwin->get_main_actor()) {
			const auto now  = SDL_GetTicks();
			const int  pace = act->get_frame_time();
			footsteps.moved(now, pace > 0 ? pace : gwin->get_std_delay(), gwin->get_std_delay(), gwin->is_smooth_walk());
		}
		return;
	}
	static std::unordered_map<const Actor*, int> paces;
	if (standard_steps && ++paces[act] % 2 == 0) {
		play_footstep(act, false);
	}
}

void Relit_sounds::update_footsteps() {
	Game_window* gw     = Game_window::get_instance();
	Actor*       avatar = gw->get_main_actor();
	if (!avatar) {
		return;
	}
	const auto now  = SDL_GetTicks();
	const int  pose = avatar->get_framenum() & 15;
	const int  foot = pose == Actor::step_left_frame || pose == Actor::step_right_frame ? pose : 0;
	if (footsteps.due(now, foot, avatar->is_moving() || avatar->is_walk_offset(now))
		&& !avatar->is_dead() && !gw->get_moving_barge() && Relit_sounds::supported_game() && enabled()) {
		play_footstep(avatar, true);
	}
}

void Relit_sounds::update() {
	static std::string playing;      // The loop on now, "" none.
	static uint32      last_seen = 0;
	const uint32       now       = SDL_GetTicks();
	Game_window*       gwin      = Game_window::get_instance();
	update_heartbeat(gwin, SDL_GetTicks());
	update_cave(gwin, now);
	update_outdoor_ambience(gwin, now);
	woods.update("forest_night", now, true);
	performance.update(gwin, now);
	wolf_calls.update(gwin, now);
	sheep.update(gwin, now);
	cows.update(gwin, now);
	horses.update(gwin, now);
	dogs.update(gwin, now);
	dragons.update(gwin, now);
	const Barge_object* b = gwin->get_moving_barge();
	std::string         want;
	if (b && b->is_moving() && enabled()) {
		if (b->get_lift() > 0) {
			want = "carpet";
		} else if (b->is_boat()) {
			want = "ship";
		}
	}
	if (!want.empty()) {
		last_seen = now;
		if (want != playing) {
			if (!playing.empty()) {
				stop_loop(playing);
			}
			playing = want;
		}
		loop(playing, want == "carpet" ? 150 : 170);
	} else if (!playing.empty() && now - last_seen > 700) {
		// (A beat's grace: between steps it isn't moving for a frame or two.)
		stop_loop(playing);
		playing.clear();
	}
}
