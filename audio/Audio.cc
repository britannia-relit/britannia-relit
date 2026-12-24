/*
 *  Copyright (C) 2000-2022  The Exult Team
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
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 */

#include "pent_include.h"

#include "Audio.h"
#include "relit_sounds.h"

#include "AudioMixer.h"
#include "AudioSample.h"
#include "Configuration.h"
#include "Flex.h"
#include "actors.h"
#include "chunks.h"
#include "conv.h"
#include "databuf.h"
#include "exult.h"
#include "fnames.h"
#include "game.h"
#include "gamemap.h"
#include "gamewin.h"
#include "hdlights.h"
#include "ignore_unused_variable_warning.h"
#include "utils.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>

// #include <crtdbg.h>

using std::cerr;
using std::cout;
using std::endl;
using std::ifstream;
using std::ios;
using std::memcpy;
using std::string;

using namespace Pentagram;

#define MIXER_CHANNELS 32

struct Chunk {
	size_t length;
	uint8* data;

	Chunk(size_t l, uint8* d) : length(l), data(d) {}
};

Audio*     Audio::self        = nullptr;
const int* Audio::bg2si_sfxs  = nullptr;
const int* Audio::bg2si_songs = nullptr;

//----- Utilities ----------------------------------------------------

#ifdef DEBUG
inline char* formatTicks() {
	static char formattedTicks[32];
	uint64      ticks = SDL_GetTicks();
	snprintf(formattedTicks, 32, "[ %5u.%03u ] ", static_cast<uint32>(ticks / 1000), static_cast<uint32>(ticks % 1000));
	return formattedTicks;
}
#endif

//----- SFX ----------------------------------------------------------

// Tries to locate a sfx in the cache based on sfx num.
SFX_cache_manager::SFX_cached* SFX_cache_manager::find_sfx(int id) {
	auto found = cache.find(id);
	if (found == cache.end()) {
		return nullptr;
	}
	return &(found->second);
}

SFX_cache_manager::~SFX_cache_manager() {
	flush();
}

// For SFX played through 'play_wave_sfx'. Searched cache for
// the sfx first, then loads from the sfx file if needed.
AudioSample* SFX_cache_manager::request(Flex* sfx_file, int id, int base) {
	SFX_cached* loaded = find_sfx(id);
	if (!loaded) {
		SFX_cached& new_sfx = cache[id];
		new_sfx.first       = 0;
		new_sfx.second      = nullptr;
		loaded              = &new_sfx;
	}

	if (!loaded->second) {
		garbage_collect();

		size_t wavlen;    // Read .wav file.
		auto   wavbuf  = sfx_file->retrieve(id - base, wavlen);
		if (wavbuf && wavlen) {
			loaded->second = AudioSample::createAudioSample(std::move(wavbuf), wavlen);
		}
	}

	if (!loaded->second) {
		return nullptr;
	}

	// Increment counter
	++loaded->first;

	return loaded->second;
}

// Empties the cache.
void SFX_cache_manager::flush(AudioMixer* mixer) {
	for (auto it = cache.begin(); it != cache.end(); it = cache.begin()) {
		if (it->second.second) {
			if (it->second.second->getRefCount() != 1 && mixer) {
				mixer->stopSample(it->second.second);
			}
			it->second.second->Release();
		}
		it->second.second = nullptr;
		cache.erase(it);
	}
}

// Remove unused sounds from the cache.
void SFX_cache_manager::garbage_collect() {
	// Maximum 'stable' number of sounds we will cache (actual
	// count may be higher if all of the cached sounds are
	// being played).
	const int max_fixed = 6;

	std::multiset<int> sorted;

	for (auto& it : cache) {
		if (it.second.second && it.second.second->getRefCount() == 1) {
			sorted.insert(it.second.first);
		}
	}

	if (sorted.empty()) {
		return;
	}

	int threshold = INT_MAX;
	int count     = 0;

	for (auto it = sorted.rbegin(); it != sorted.rend(); ++it) {
		if (count < max_fixed) {
			threshold = *it;
			count++;
		} else if (*it == threshold) {
			count++;
		} else {
			break;
		}
	}

	if (count <= max_fixed) {
		return;
	}

	for (auto& it : cache) {
		if (it.second.second) {
			if (it.second.first < threshold) {
				it.second.second->Release();
				it.second.second = nullptr;
			} else if (it.second.first == threshold && count > max_fixed) {
				it.second.second->Release();
				it.second.second = nullptr;
				count--;
			}
		}
	}
}

//---- Audio ---------------------------------------------------------
void Audio::Init() {
	if (self && self->initialized) {
		// Already initialized, do nothing
		return;
	}
	// Crate the Audio singleton object
	if (!self) {
		self = new Audio();
	}

	int  sample_rate = 44100;
	bool stereo      = true;

	config->value("config/audio/sample_rate", sample_rate, sample_rate);
	config->value("config/audio/stereo", stereo, stereo);

	self->Init(sample_rate, stereo ? 2 : 1);
}

void Audio::Destroy() {
	self->Deinit();
}

Audio::Audio() {
	assert(self == nullptr);

	string s, newval;

	config->value("config/audio/enabled", s, "yes");
	audio_enabled = (s != "no");
	config->set("config/audio/enabled", audio_enabled ? "yes" : "no", false);

	config->value("config/audio/effects/sfx_volume", sfx_volume, sfx_volume);
	config->value("config/audio/speech/speech_volume", speech_volume, speech_volume);
	config->set("config/audio/effects/sfx_volume", sfx_volume, false);
	config->set("config/audio/speech/speech_volume", speech_volume, false);

	config->value("config/audio/speech/enabled", s, "yes");
	speech_enabled = (s != "no");
	config->value("config/audio/speech/with_subs", s, "no");
	speech_with_subs = (s != "no");
	config->value("config/audio/midi/enabled", s, "---");
	music_enabled = (s != "no");
	config->value("config/audio/effects/enabled", s, "---");
	effects_enabled = (s != "no");
	config->value("config/audio/midi/looping", s, "auto");

	newval = s;
	if (s == "no" || s == "never") {
		newval        = "never";
		music_looping = LoopingType::Never;
	} else if (s == "endless") {
		music_looping = LoopingType::Endless;
	} else if (s == "limited") {
		music_looping = LoopingType::Limited;
	} else {
		newval        = "auto";
		music_looping = LoopingType::Auto;
	}
	// Update config file with new value if needed
	if (newval != s) {
		config->set("config/audio/midi/looping", newval, false);
	}
	config->write_back();

	mixer.reset();
	sfxs = std::make_unique<SFX_cache_manager>();
}

void Audio::Init(int _samplerate, int _channels) {
	if (!audio_enabled) {
		return;
	}

	mixer = std::make_unique<AudioMixer>(_samplerate, _channels == 2, MIXER_CHANNELS);

	COUT("Audio initialisation OK");

	mixer->openMidiOutput();
	initialized = true;
}

void Audio::Deinit() {
	if (!initialized) {
		return;
	}

	CERR("Audio::Deinit:  about to stop_music()");
	stop_music();

	CERR("Audio::Deinit:  about to quit subsystem");
	mixer.reset();

	initialized = false;
}

bool Audio::can_sfx(const std::string& file, std::string* out) {
	if (file.empty()) {
		return false;
	}
	// Prefer installed Relit files over stale copies in the working or SFX directory.
	const bool bundled = file == SFX_RELIT_BG || file == SFX_RELIT_SI || file == "bgactions.flx" || file == "siactions.flx";
	string options[] = {"", "<SFX>", "<BUNDLE>", "<DATA>"};
	if (bundled) {
		std::reverse(std::begin(options), std::end(options));
	}
	for (auto& d : options) {
		string f;
		if (!d.empty()) {
			if (!is_system_path_defined(d)) {
				continue;
			}
			f = d;
			f += '/';
			f += file;
		} else {
			f = file;
		}
		if (U7exists(f.c_str())) {
			if (out) {
				*out = std::move(f);
			}
			return true;
		}
	}
	return false;
}

// Use the campaign-specific Relit table for numbered effects.
bool Audio::have_relit_sfx(Exult_Game game, std::string* out) {
	if (game != BLACK_GATE && game != SERPENT_ISLE) {
		return false;
	}
	return can_sfx(game == BLACK_GATE ? SFX_RELIT_BG : SFX_RELIT_SI, out);
}

bool Audio::have_roland_sfx(Exult_Game game, std::string* out) {
	if (game == BLACK_GATE) {
		return can_sfx(SFX_ROLAND_BG, out);
	} else if (game == SERPENT_ISLE) {
		return can_sfx(SFX_ROLAND_SI, out);
	}
	return false;
}

bool Audio::have_sblaster_sfx(Exult_Game game, std::string* out) {
	if (game == BLACK_GATE) {
		return can_sfx(SFX_BLASTER_BG, out);
	} else if (game == SERPENT_ISLE) {
		return can_sfx(SFX_BLASTER_SI, out);
	}
	return false;
}

bool Audio::have_midi_sfx(std::string* out) {
#ifdef ENABLE_MIDISFX
	return can_sfx(SFX_MIDIFILE, out);
#else
	ignore_unused_variable_warning(out);
	return false;
#endif
}

bool Audio::have_config_sfx(const std::string& game, std::string* out) {
	string       s;
	const string d = "config/disk/game/" + game + "/waves";
	config->value(d.c_str(), s, "---");
	return (s != "---") && can_sfx(s, out);
}

int Audio::action_sfx(const string& action, int fallback) {
	if (!self || self->action_ids.empty()) {
		return fallback;
	}
	const auto it = self->action_ids.find(action);
	if (it == self->action_ids.end()) {
		if (self->trace_sfx && fallback >= 0) {
			cout << "[Relit SFX] fallback " << action << " -> " << fallback << endl;
		}
		return fallback;
	}
	return it->second;
}

int Audio::action_sfx(const char* kind, int source, int fallback) {
	if (!self || self->action_ids.empty() || source < 0 || fallback < 0 || fallback >= action_base) {
		return fallback;
	}
	const string key = string(kind) + "/" + std::to_string(source) + "/" + std::to_string(fallback);
	return GAME_SI && std::strcmp(kind, "hit") == 0 ? combat_sfx(key, fallback) : action_sfx(key, fallback);
}

// Rotate by sample ID so simultaneous fighters sharing a sound get
// different takes, without consuming the gameplay random sequence.
int Audio::combat_sfx(const string& action, int fallback) {
	const int first = action_sfx(action, -1);
	if (first < 0) {
		return fallback;
	}
	int      takes[6] = {first};
	unsigned count    = 1;
	while (count < std::size(takes)) {
		const int take = action_sfx(action + "/" + std::to_string(count), -1);
		if (take < 0) {
			break;
		}
		takes[count++] = take;
	}
	return takes[self->next_take[first]++ % count];
}

void Audio::missing_sfx(const string& name) {
	if (relit_sfx && missing_sounds.insert(name).second) {
		cerr << "[Relit SFX] missing " << (GAME_SI ? "SI " : "BG ") << name << endl;
	}
}

// The combat archive has explicitly scoped si/ keys. Load these first,
// then fill remaining assignments from Sound Studio's native SI archive.
// Distinct ID ranges keep equal sample indices separate in the cache.
void Audio::load_actions(bool island) {
	const string name = island ? "siactions.flx" : "bgactions.flx";
	string path;
	if (!can_sfx(name, &path)) {
		missing_sfx(name);
		return;
	}
	try {
		auto   pack = std::make_unique<FlexFile>(path);
		size_t len  = 0;
		auto   data = pack->retrieve(0, len);
		if (!data || !len || len > 1024 * 1024 || pack->number_of_objects() > action_base) {
			missing_sfx(name + " index");
			return;
		}
		std::istringstream input(string(reinterpret_cast<const char*>(data.get()), len));
		string             key;
		if (!(input >> key) || key != (island ? "SI-ACTIONS-1" : "BG-ACTIONS-1")) {
			missing_sfx(name + " header");
			return;
		}
		string cinematic;
		config->value("config/audio/effects/cinematic_combat", cinematic, "yes");
		std::map<string, int>     ids;
		std::map<int, SoundGroup> groups;
		while (input >> key) {
			int index;
			if (!(input >> index) || index < 1 || unsigned(index) >= pack->number_of_objects()) {
				missing_sfx(name + " invalid index for " + key);
				return;
			}
			// The two games share recordings but have different weapon and
			// sound IDs. Unprefixed routes belong exclusively to Black Gate.
			if (!island && (key.compare(0, 3, "si/") == 0) != GAME_SI) {
				continue;
			}
			if (!island && GAME_SI) {
				key.erase(0, 3);
			}
			if (cinematic == "no" && (key.find("spell-") == 0 || key.find("weight/") == 0 || key.find("presence/") == 0
									 || key == "heartbeat")) {
				continue;
			}
			const int id = (island ? island_base : action_base) + index;
			if (key.empty() || !ids.emplace(key, id).second) {
				missing_sfx(name + " invalid route " + key);
				return;
			}
			if (key.find("melee-impact/") == 0 || key.find("missile-impact/") == 0 || key.find("armor-deflect") == 0
				|| key.find("hit/") == 0 || key.find("spell-impact/") == 0) {
				groups[id] = SoundGroup::impact;
			} else if (key.find("weight/") == 0) {
				groups[id] = SoundGroup::weight;
			} else if (key.find("breath/") == 0 || key.find("melee-call/") == 0) {
				groups[id] = SoundGroup::breath;
			} else if (key.find("weapon/") == 0 || key.find("monster/") == 0) {
				groups[id] = SoundGroup::swing;
			} else if (key.find("presence/") == 0 || key.find("walk-") == 0) {
				groups[id] = SoundGroup::presence;
			} else if (key.find("spell-launch/") == 0) {
				groups[id] = SoundGroup::spell;
			} else if (key == "heartbeat") {
				groups[id] = SoundGroup::condition;
			}
		}
		if (ids.empty() || !input.eof()) {
			missing_sfx(name + " routes");
			return;
		}
		action_groups.merge(groups);
		cout << (GAME_SI ? "Serpent Isle" : "Black Gate") << " action sounds: " << pack->number_of_objects() - 1 << " samples, "
			 << ids.size() << " routes from " << path << endl;
		action_ids.merge(ids);
		(island ? island_file : action_file) = std::move(pack);
	} catch (const exult_exception& error) {
		missing_sfx(name + " " + error.what());
	}
}

// Exercise the real decoder and mixer, including every variation. Stop each
// preview immediately so this developer command cannot exhaust the channels.
void Audio::audit_sfx() {
	if (!relit_sfx || !are_effects_enabled()) {
		cerr << "[Relit SFX] audit requires an active Relit campaign with effects enabled" << endl;
		return;
	}
	int tested = 0, failed = 0;
	auto check = [&](int id) {
		const int channel = play_sound_effect(id, 0);
		if (channel >= 0) {
			stop_sound_effect(channel);
		} else {
			++failed;
		}
		++tested;
	};
	for (int i = 0; i < (GAME_SI ? 136 : 117); ++i) {
		check(i);
	}
	for (const auto& entry : action_ids) {
		check(entry.second);
	}
	cout << "[Relit SFX] audit " << tested << " assignments, " << failed << " failed, "
		 << missing_sounds.size() << " missing" << endl;
}

void Audio::Init_sfx() {
	action_ids.clear();
	action_groups.clear();
	active_sfx_.clear();
	next_take.clear();
	action_file.reset();
	island_file.reset();
	missing_sounds.clear();
	trace_sfx = false;
	sfx_file.reset();
	relit_sfx = false;

	if (sfxs) {
		sfxs->flush(mixer.get());
		sfxs->garbage_collect();
	}

	const Exult_Game game = Game::get_game_type();
	if (game == SERPENT_ISLE) {
		bg2si_sfxs  = bgconv;
		bg2si_songs = bgconvsong;
	} else {
		bg2si_sfxs  = nullptr;
		bg2si_songs = nullptr;
	}
	// Collection of .wav's?
	string flex;
	if (Relit_sounds::supported_game()) {
		// Old installations may still name a Roland, MIDI or custom pack.
		// Ignore those preferences here without rewriting mod settings.
		relit_sfx = true;
		string trace;
		config->value("config/audio/effects/trace_relit_sfx", trace, "no");
		trace_sfx = trace == "yes";
		const string name = GAME_SI ? SFX_RELIT_SI : SFX_RELIT_BG;
		if (have_relit_sfx(game, &flex)) {
			try {
				sfx_file = std::make_unique<FlexFile>(flex);
				cout << "Opening digital SFX's file: " << flex << endl;
				if (sfx_file->number_of_objects() != (GAME_SI ? 136u : 117u)) {
					missing_sfx(name + " incomplete slot table");
				}
			} catch (const exult_exception& error) {
				missing_sfx(name + " " + error.what());
			}
		} else {
			missing_sfx(name);
		}
		load_actions(false);
		if (GAME_SI) {
			load_actions(true);
		}
		return;
	}
#ifdef ENABLE_MIDISFX
	string v;
	config->value("config/audio/effects/midi", v, "no");
	if (have_midi_sfx(&flex) && v != "no") {
		cout << "Opening midi SFX's file: \"" << flex << "\"" << endl;
		sfx_file = std::make_unique<FlexFile>(std::move(flex));
		return;
	} else if (!have_midi_sfx(&flex)) {
		config->set("config/audio/effects/midi", "no", true);
	}
#endif
	if (!have_config_sfx(Game::get_gametitle(), &flex)) {
		if (have_roland_sfx(game, &flex) || have_sblaster_sfx(game, &flex) || have_relit_sfx(game, &flex)) {
			const string d   = "config/disk/game/" + Game::get_gametitle() + "/waves";
			size_t       sep = flex.rfind('/');
			std::string  pflex;
			if (sep != string::npos) {
				sep++;
				pflex = flex.substr(sep);
			} else {
				pflex = flex;
			}
			config->set(d.c_str(), pflex, true);
		} else {
			cerr << "Digital SFX's file specified: " << flex << "... but file not found, and fallbacks are missing" << endl;
			return;
		}
	}
	cout << "Opening digital SFX's file: \"" << flex << "\"" << endl;
	sfx_file = std::make_unique<FlexFile>(std::move(flex));
}

Audio::~Audio() {
	Deinit();
}

sint32 Audio::copy_and_play_speech(const uint8* sound_data, uint32 len, bool wait, int volume) {
	if (!speech_enabled) {
		return -1;
	}
	auto new_sound_data = std::make_unique<uint8[]>(len);
	std::memcpy(new_sound_data.get(), sound_data, len);
	volume = (volume * speech_volume) / 100;

	return speech_id = play(std::move(new_sound_data), len, wait, volume);
}

sint32 Audio::copy_and_play_sfx(const uint8* sound_data, uint32 len, bool wait, int volume, SoundGroup group) {
	ignore_unused_variable_warning(wait);
	if (!audio_enabled || !effects_enabled || !len || !mixer) {
		return -1;
	}
	auto data = std::make_unique<uint8[]>(len);
	std::memcpy(data.get(), sound_data, len);
	AudioSample* sample = AudioSample::createAudioSample(std::move(data), len);
	if (!sample) {
		missing_sfx("loose effect decode");
		return -1;
	}
	// Copied effects used to inherit speech priority and bypass room acoustics.
	volume = volume * sfx_volume / 100;
	const int priority = group == SoundGroup::breath ? 16 : 0;
	const auto id = mixer->playSample(sample, 0, priority, false, AUDIO_DEF_PITCH, volume, volume, group);
	sample->Release();
	return id;
}

sint32 Audio::copy_and_play_voice(const uint8* sound_data, uint32 len, int lvol, int rvol) {
	if (!audio_enabled || !speech_enabled || !len) {
		return -1;
	}
	auto data = std::make_unique<uint8[]>(len);
	std::memcpy(data.get(), sound_data, len);
	AudioSample* audio_sample = AudioSample::createAudioSample(std::move(data), len);
	if (!audio_sample) {
		return -1;
	}
	const sint32 id = mixer->playSample(
			audio_sample, 0, 128, false, 65536, (lvol * speech_volume) / 100, (rvol * speech_volume) / 100);
	audio_sample->Release();
	return id;
}

sint32 Audio::copy_and_play_loop(const uint8* sound_data, uint32 len, int volume) {
	if (!audio_enabled || !effects_enabled || !len || !mixer) {
		return -1;
	}
	auto data = std::make_unique<uint8[]>(len);
	std::memcpy(data.get(), sound_data, len);
	AudioSample* audio_sample = AudioSample::createAudioSample(std::move(data), len);
	if (!audio_sample) {
		missing_sfx("loose loop decode");
		return -1;
	}
	volume          = (volume * sfx_volume) / 100;
	const sint32 id = mixer->playSample(audio_sample, -1, 64, false, 65536, volume, volume);
	audio_sample->Release();
	return id;
}

void Audio::set_loop_volume(sint32 id, int volume) {
	if (id != -1 && mixer) {
		volume = (volume * sfx_volume) / 100;
		mixer->setVolume(id, volume, volume);
	}
}

void Audio::stop_sample(sint32 id) {
	if (id != -1 && mixer) {
		mixer->stopSample(id);
	}
}

bool Audio::is_playing(sint32 id) const {
	return id != -1 && mixer && mixer->isPlaying(id);
}

sint32 Audio::play(std::unique_ptr<uint8[]> sound_data, uint32 len, bool wait, int volume) {
	ignore_unused_variable_warning(wait);
	if (!audio_enabled || !len) {
		return -1;
	}

	AudioSample* audio_sample = AudioSample::createAudioSample(std::move(sound_data), len);

	if (audio_sample) {
		sint32 id = mixer->playSample(audio_sample, 0, 128, false, 65536, volume, volume);
		audio_sample->Release();
		return id;
	}

	return -1;
}

void Audio::cancel_streams() {
	if (!audio_enabled) {
		return;
	}

	// Mix_HaltChannel(-1);
	mixer->reset();
}

void Audio::pause_audio() {
	if (!audio_enabled) {
		return;
	}

	mixer->setPausedAll(true);
}

void Audio::resume_audio() {
	if (!audio_enabled) {
		return;
	}

	mixer->setPausedAll(false);
}

sint32 Audio::playSpeechfile(const char* fname, const char* fpatch, bool wait, int volume) {
#ifdef DEBUG
	cout << formatTicks() << "Audio subsystem request: File play in " << fname << " patch " << fpatch << " volume " << volume
		 << endl;
#endif
	if (!audio_enabled) {
		return -1;
	}

	const U7multiobject sample(fname, fpatch, 0);

	size_t len;
	auto   buf = sample.retrieve(len);
	if (!buf || len == 0) {
		// Failed to find file in patch or static dirs.
		CERR("Audio::playfile: Error reading file '" << fname << "'");
		return -1;
	}
	volume           = (volume * speech_volume) / 100;
	return speech_id = play(std::move(buf), len, wait, volume);
}

bool Audio::playing() {
	return false;
}

bool Audio::start_music(int num, bool continuous, MyMidiPlayer::ForceType force, const std::string& flex) {
#ifdef DEBUG
	cout << formatTicks() << "Audio subsystem request: Music start " << num << " in flex " << flex << endl;
#endif
	// Saves and scripts can also request the original ambient SFX tracks.
	if (relit_sfx && flex == MAINMUS && (num == game_music(4) || num == game_music(5) || num == game_music(6)
										 || num == game_music(7) || num == game_music(52))) {
		return false;
	}
	if (audio_enabled && music_enabled && mixer && mixer->getMidiPlayer()) {
		return mixer->getMidiPlayer()->start_music(num, music_looping == LoopingType::Never ? false : continuous, force, flex);
	}
	return false;
}

void Audio::change_repeat(bool newrepeat) {
	mixer->getMidiPlayer()->set_repeat(newrepeat);
}

bool Audio::start_music(const std::string& fname, int num, bool continuous, MyMidiPlayer::ForceType force) {
#ifdef DEBUG
	cout << formatTicks() << "Audio subsystem request: Music start " << num << " in file " << fname << endl;
#endif
	if (audio_enabled && music_enabled && mixer && mixer->getMidiPlayer()) {
		return mixer->getMidiPlayer()->start_music(fname, num, music_looping == LoopingType::Never ? false : continuous, force);
	}
	return false;
}

void Audio::stop_music() {
#ifdef DEBUG
	cout << formatTicks() << "Audio subsystem request: Music stop" << endl;
#endif
	if (!audio_enabled) {
		return;
	}

	if (mixer && mixer->getMidiPlayer()) {
		mixer->getMidiPlayer()->stop_music(true);
	}
}

bool Audio::start_speech(int num, bool wait) {
	if (!audio_enabled || !speech_enabled) {
		return false;
	}

	const char* filename;
	const char* patchfile;

	if (Game::get_game_type() == SERPENT_ISLE) {
		filename  = SISPEECH;
		patchfile = PATCH_SISPEECH;
	} else {
		filename  = U7SPEECH;
		patchfile = PATCH_U7SPEECH;
	}

#ifdef DEBUG
	cout << formatTicks() << "Audio subsystem request: Speech start " << num << " in " << filename << " and " << patchfile << endl;
#endif
	const U7multiobject sample(filename, patchfile, num);

	size_t len;
	auto   buf = sample.retrieve(len);
	if (!buf || len == 0) {
		return false;
	}

	speech_id = play(std::move(buf), len, wait, (speech_volume * 255) / 100);
	return true;
}

void Audio::stop_speech() {
#ifdef DEBUG
	cout << formatTicks() << "Audio subsystem request: Speech stop" << endl;
#endif
	if (!audio_enabled || !speech_enabled) {
		return;
	}

	// doing a mixer reset is not appropriate here
	// as it will stop all playing sfx and music
	// mixer->reset();
	if (speech_id != -1) {
		mixer->stopSample(speech_id);
	}
	speech_id = -1;
}

bool Audio::is_speech_playing() {
	return speech_id != -1 && mixer->isPlaying(speech_id);
}

int Audio::wait_for_speech(std::function<int(Uint32 ms)> waitfunc) {
	if (speech_id == -1) {
		return -1;
	}

	if (!waitfunc) {
		waitfunc = [](int ms) {
			SDL_Delay(ms);
			return 0;
		};
	}

	while (mixer->isPlaying(speech_id)) {
		// 50 ms or 20times a second
		int canceled = waitfunc(50);
		if (canceled > 0) {
			mixer->stopSample(speech_id);
			speech_id = -1;
			return canceled;
		}
	}
	speech_id = -1;
	return 0;
}

/*
 *	This returns a 'unique' ID, but only for .wav SFX's (for now).
 */
int Audio::play_sound_effect(int num, int volume, int balance, int repeat, int distance) {
#ifdef DEBUG
	cout << formatTicks() << "Audio subsystem request: Sound Effect play " << num << " volume " << volume << " balance " << balance
		 << " distance " << distance << endl;
#endif
	if (!audio_enabled || !effects_enabled) {
		return -1;
	}

#ifdef ENABLE_MIDISFX
	if (!relit_sfx && mixer && mixer->getMidiPlayer()) {
		string v;
		config->value("config/audio/effects/midi", v, "no");
		if (v != "no") {
			mixer->getMidiPlayer()->start_sound_effect(num);
			return -1;
		}
	}
#endif
	// Where sort of sfx are we using????
	if (sfx_file || relit_sfx) {
		return play_wave_sfx(num, volume, balance, repeat, distance);
	}
	return -1;
}

/*
 *	Play a .wav format sound effect,
 *  return the channel number playing on or -1 if not playing, (0 is a valid
 *channel in SDL_Mixer!)
 */
int Audio::play_wave_sfx(
		int num,
		int volume,     // 0-256.
		int balance,    // balance, -256 (left) - +256 (right)
		int repeat,     // Keep playing.
		int distance) {
#ifdef DEBUG
	cout << formatTicks() << "Audio subsystem request: Wave play " << num << " volume " << volume << " balance " << balance
		 << " distance " << distance << endl;
#endif
	if (!effects_enabled || !mixer) {
		return -1;    // no .wav sfx available
	}

	if (num < 0 || (relit_sfx && GAME_SI && num == 255)) {
		return -1;    // Explicit no-sound markers.
	}
	if (relit_sfx && GAME_SI && num == 136) {
		num = 117;    // Historical clock alias, beyond the SI table.
	}
	const int base = num >= island_base ? island_base : num >= action_base ? action_base : 0;
	Flex* source = base == island_base ? island_file.get() : base ? action_file.get() : sfx_file.get();
	auto label = [&]() {
		const char* pack = base == island_base ? "siactions" : base ? "bgactions" : "base";
		return string(pack) + "/" + std::to_string(num - base);
	};
	if (!source || static_cast<unsigned>(num - base) >= source->number_of_objects()) {
		missing_sfx(label());
		return -1;
	}
	AudioSample* wave = sfxs->request(source, num, base);
	if (!wave) {
		missing_sfx(label() + " decode");
		return -1;
	}

	volume = (volume * sfx_volume) / 100;

	const auto group       = action_groups.find(num);
	const auto kind        = group == action_groups.end() ? SoundGroup::normal : group->second;
	// Let a strike displace a footstep before stealing another attack.
	const int priority = kind == SoundGroup::impact || kind == SoundGroup::spell ? 32
						 : kind == SoundGroup::breath || kind == SoundGroup::swing ? 16 : 0;
	const int instance_id = mixer->playSample(wave, repeat, priority, true, AUDIO_DEF_PITCH, volume, volume, kind);
	if (instance_id < 0) {
		if (trace_sfx) {
			cerr << "[Relit SFX] no channel " << label() << endl;
		}
		return -1;
	}

	CERR("Playing SFX: " << num << " with real volume " << std::hex << volume << std::dec);

	mixer->set2DPosition(instance_id, distance, balance);
	mixer->setPaused(instance_id, false);

	if (trace_sfx) {
		cout << "[Relit SFX] play " << label() << endl;
	}
	// Frequent cues such as the heartbeat may never be queried by
	// is_sfx_playing(). Prune their completed handles periodically too.
	auto& active = active_sfx_[num];
	if (active.size() >= 16) {
		is_sfx_playing(num);
	}
	active.push_back(instance_id);

	return instance_id;
}

/*
 *	This returns a 'unique' ID, but only for .wav SFX's (for now).
 */
int Audio::play_sound_effect(const File_spec& sfxfile, int num, int volume, int balance, int repeat, int distance) {
#ifdef DEBUG
	cout << formatTicks() << "Audio subsystem request: Sound Effect play " << num << " in " << sfxfile.name << " volume " << volume
		 << " balance " << balance << " distance " << distance << endl;
#endif
	if (!audio_enabled || !effects_enabled) {
		return -1;
	}
	// TODO: No support for MIDI SFX at this time here.
	return play_wave_sfx(sfxfile, num, volume, balance, repeat, distance);
}

/*
 *	Play a .wav format sound effect,
 *  return the channel number playing on or -1 if not playing, (0 is a valid
 *channel in SDL_Mixer!)
 */
int Audio::play_wave_sfx(
		const File_spec& sfxfile, int num,
		int volume,     // 0-256.
		int balance,    // balance, -256 (left) - +256 (right)
		int repeat,     // Keep playing.
		int distance) {
#ifdef DEBUG
	cout << formatTicks() << "Audio subsystem request: Sound Effect play " << num << " volume " << volume << " balance " << balance
		 << " distance " << distance << endl;
#endif
	if (!effects_enabled || !mixer || !U7exists(sfxfile.name)) {
		return -1;    // no .wav sfx available
	}
	IExultDataSource ds(sfxfile, num);
	if (!ds.good()) {
		cerr << "SFX " << num << " from {" << sfxfile.name << ", " << sfxfile.index << "} is out of range" << endl;
		return -1;
	}

	size_t wavlen;    // Read .wav file.
	auto   wavbuf = ds.steal_data(wavlen);
	auto*  wave   = AudioSample::createAudioSample(std::move(wavbuf), wavlen);

	volume                = (volume * sfx_volume) / 100;
	const int instance_id = mixer->playSample(wave, repeat, 0, true, AUDIO_DEF_PITCH, volume, volume);
	// Either AudioMixer::playSample called IncRef through
	// AudioChannel::playSample and the sample will be played, or the sample was
	// not queued for playback. In either case we need to Release the sample to
	// avoid a memory leak.
	wave->Release();
	if (instance_id < 0) {
		CERR("No channel was available to play sfx '" << num << "' from {" << sfxfile.name << ", " << sfxfile.index << "}");
		return -1;
	}

	CERR("Playing SFX: " << num << " from {" << sfxfile.name << ", " << sfxfile.index << "}");

	mixer->set2DPosition(instance_id, distance, balance);
	mixer->setPaused(instance_id, false);

	return instance_id;
}

/*
static int slow_sqrt(int i)
{
	for (int r = i/2; r != 0; r--)
	{
		if (r*r <= i) return r;
	}

	return 0;
}
*/

// Positional effects use the centre of an object, which can be several
// lifts above the floor (e.g. the museum cube on a table). Look for a roof
// above the storey, not four lifts above the sound itself.
static bool sound_indoors(Game_map* map, Tile_coord tile) {
	tile.fixme();
	Map_chunk* chunk = map->get_chunk_unsafe(tile.tx / c_tiles_per_chunk, tile.ty / c_tiles_per_chunk);
	if (!chunk) {
		return false;
	}
	const int x = tile.tx % c_tiles_per_chunk;
	const int y = tile.ty % c_tiles_per_chunk;
	if (chunk->has_dungeon() && chunk->is_dungeon(x, y) > tile.tz) {
		return true;
	}
	const int floor = tile.tz / 5 * 5;
	int       roof  = chunk->is_roof(x, y, floor);
	while (roof >= 0 && roof < 31) {
		tile.tz = roof;
		const auto* cover = Game_object::find_blocking(tile);
		// A wide actor can have its anchor just across a chunk boundary.
		// find_blocking only searches the chunk containing the sound.
		if (!cover && (x >= c_tiles_per_chunk - 2 || y >= c_tiles_per_chunk - 2)) {
			Actor_vector nearby;
			Game_object::find_nearby_actors(nearby, tile, c_any_shapenum, 2, 0x28);
			for (const auto* actor : nearby) {
				if (actor->blocks(tile)) {
					cover = actor;
					break;
				}
			}
		}
		if (!cover || !cover->as_actor()) {
			// The collision map counts solid evergreen crowns as roofs too.
			return !cover || Hd_object_table::get().material(cover->get_shapenum(), cover->get_framenum()) != Gbuf::Forest;
		}
		// A five-lift cyclops blocks its own sound at floor + 4. Look
		// above the creature in case there really is a roof over it.
		roof = chunk->get_lowest_blocked(cover->get_lift() + cover->get_info().get_3d_height(), x, y);
	}
	return false;
}

void Audio::get_2d_position_for_tile(const Tile_coord& tile, int& distance, int& balance) {
	distance = 0;
	balance  = 0;

	Game_window*     gwin = Game_window::get_instance();
	const TileRect   size = gwin->get_win_tile_rect();
	const Tile_coord apos(size.x + size.w / 2, size.y + size.h / 2, gwin->get_camera_actor()->get_lift());

	const int sqr_dist = apos.square_distance_screen_space(tile);
	if (sqr_dist > MAX_SOUND_FALLOFF * MAX_SOUND_FALLOFF) {
		distance = 257;
		return;
	}

	// distance = sqrt((double) sqr_dist) * 256 / MAX_SOUND_FALLOFF;
	// distance = slow_sqrt(sqr_dist) * 256 / MAX_SOUND_FALLOFF;
	distance = sqr_dist * 256 / (MAX_SOUND_FALLOFF * MAX_SOUND_FALLOFF);

	// The z-Level needs to be factored in as well, but with a lesser falloff.
	if (apos.tz > 0) {
		distance += apos.tz * SOUND_HEIGHT_FALLOFF;
		if (distance > 256) {
			distance = 256;
		}
	}

	// The mixer multiplies by (256 - distance) / 256. Leave a quarter
	// of that gain through an exterior wall, retaining stereo direction.
	// This runs on both start and position updates, including object loops.
	if (Game::get_game_type() == BLACK_GATE && Game::get_modtitle().empty() && gwin->get_map()) {
		const auto listener = gwin->get_camera_actor()->get_tile();
		if (sound_indoors(gwin->get_map(), listener) != sound_indoors(gwin->get_map(), tile)) {
			distance = 256 - (256 - distance + 2) / 4;
		}
	}

	balance = (Tile_coord::delta(apos.tx, tile.tx) * 2 - tile.tz - apos.tz) * 32 / 5;
}

int Audio::play_sound_effect(int num, const Game_object* obj, int volume, int repeat) {
	const Game_object* outer = obj->get_outermost();
	const Tile_coord   tile  = outer->get_center_tile();
	return play_sound_effect(num, tile, volume, repeat);
}

int Audio::play_sound_effect(int num, const Tile_coord& tile, int volume, int repeat) {
	int distance;
	int balance;
	get_2d_position_for_tile(tile, distance, balance);
	if (distance > 256) {
		distance = 256;
	}
	return play_sound_effect(num, volume, balance, repeat, distance);
}

int Audio::update_sound_effect(int chan, const Game_object* obj) {
	const Game_object* outer = obj->get_outermost();
	const Tile_coord   tile  = outer->get_center_tile();
	return update_sound_effect(chan, tile);
}

int Audio::update_sound_effect(int chan, const Tile_coord& tile) {
	if (!mixer) {
		return -1;
	}

	int distance;
	int balance;
	get_2d_position_for_tile(tile, distance, balance);
	if (distance > 256) {
		mixer->stopSample(chan);
		return -1;
	} else if (mixer->set2DPosition(chan, distance, balance)) {
		return chan;
	} else {
		return -1;
	}
}

void Audio::stop_sound_effect(int chan) {
#ifdef DEBUG
	cout << formatTicks() << "Audio subsystem request: Sound Effect stop " << chan << endl;
#endif
	if (!mixer) {
		return;
	}
	mixer->stopSample(chan);

	for (auto& kv : active_sfx_) {
		auto& vec = kv.second;
		vec.erase(std::remove(vec.begin(), vec.end(), chan), vec.end());
	}
}

/*
 *	Halt sound effects.
 */

void Audio::stop_sound_effects() {
#ifdef DEBUG
	cout << formatTicks() << "Audio subsystem request: Sound Effect stop all" << endl;
#endif
	if (sfxs) {
		sfxs->flush(mixer.get());
	}
	active_sfx_.clear();
#ifdef ENABLE_MIDISFX
	if (mixer && mixer->getMidiPlayer()) {
		mixer->getMidiPlayer()->stop_sound_effects();
	}
#endif
}

bool Audio::is_sfx_playing(int num) {    // add
	auto it = active_sfx_.find(num);
	if (it == active_sfx_.end() || !mixer) {
		return false;
	}
	auto& vec = it->second;
	// Prune finished instances
	vec.erase(
			std::remove_if(
					vec.begin(), vec.end(),
					[this](int id) {
						return !mixer->isPlaying(id);
					}),
			vec.end());
	return !vec.empty();
}

void Audio::set_audio_enabled(bool ena) {
	if (ena && audio_enabled && initialized) {
	} else if (!ena && audio_enabled && initialized) {
		stop_sound_effects();
		stop_music();
		audio_enabled = false;
	} else if (ena && !audio_enabled && initialized) {
		audio_enabled = true;
	} else if (!ena && !audio_enabled && initialized) {
	} else if (ena && !audio_enabled && !initialized) {
		audio_enabled = true;

		int  sample_rate = 44100;
		bool stereo      = true;

		config->value("config/audio/sample_rate", sample_rate, sample_rate);
		config->value("config/audio/stereo", stereo, stereo);

		Init(sample_rate, stereo ? 2 : 1);
	} else if (!ena && !audio_enabled && !initialized) {
	}
}

bool Audio::is_track_playing(int num) const {
	MyMidiPlayer* midi = get_midi();
	return midi && midi->is_track_playing(num);
}

bool Audio::is_voice_playing() const {
	return mixer && mixer->isPlayingVoice();
}

MyMidiPlayer* Audio::get_midi() const {
	return mixer ? mixer->getMidiPlayer() : nullptr;
}

void Audio::set_speech_volume(int newvol, bool saveconfig) {
	speech_volume = newvol;
	if (speech_id != -1 && mixer->isPlaying(speech_id)) {
		newvol = (newvol * 255) / 100;
		mixer->setVolume(speech_id, newvol, newvol);
	}
	if (saveconfig) {
		config->set("config/audio/speech/speech_volume", speech_volume, false);
	}
}

void Audio::set_sfx_volume(int newvol, bool saveconfig) {
	sfx_volume = newvol;
	if (saveconfig) {
		config->set("config/audio/effects/sfx_volume", sfx_volume, false);
	}
}
