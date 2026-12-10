/*
 *  voiceover.h - Play recorded voice clips for conversation text.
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

#ifndef VOICEOVER_H
#define VOICEOVER_H

#include "common_types.h"

#include <mutex>
#include <string>
#include <vector>

class Game_object;

/*
 *  A voice pack is a directory of Ogg clips, one per page of conversation
 *  text.  A page is identified by where its SAY instruction sits in the
 *  usecode (function id, offset of the opcode in the function's code) and
 *  its number among the '~'-separated pages of that SAY:
 *
 *      FFFF_OOOO_S.ogg              the page's only wording
 *      FFFF_OOOO_S_HHHHHHHH.ogg     one wording of a page whose text varies
 *                                   (milord/milady, he/she): HHHHHHHH is
 *                                   the FNV-1a hash of the shown text
 *      ...@NNN.ogg                  as spoken by face NNN, for pages in
 *                                   functions several characters share
 *
 *  The player's name is hashed as "Avatar", which is what the clips say.
 *
 *  While a conversation is on screen, an ambience loops quietly under the
 *  voices: ambient/<name>.ogg in the pack, else the game's own loop in
 *  <DATA>/relit_sounds/ambient/ (it plays without voices too), chosen by
 *  where the Avatar is:
 *  dungeon, storm, rain, snow (outdoors), storm_indoor, rain_indoor,
 *  indoor, day or night.  A missing one falls back to a plainer one.  It
 *  fades in, and fades out after the conversation; the (Ogg) music is
 *  turned down meanwhile.
 *
 *  Barks (text that floats over a character) are found by their text:
 *
 *      bark_HHHHHHHH@NNN.ogg        said by NPC NNN
 *      bark_HHHHHHHH@m0.ogg         a generic voice: m0, m1 (men), f0, f1
 *                                   (women), picked by the speaker's sex
 */
class Voice_over {
public:
	static Voice_over& get();

	// A conversation page is about to be shown, under face 'face'.
	void page(int func, int offset, int seg, int face, const std::string& text);
	// 'text' is about to float over 'obj' (before translation).
	void bark(Game_object* obj, const char* text);
	// The first face of a conversation is up / the last one has gone.
	void conversation_started();
	void conversation_ended();
	// Stop the clip we started, if it is still playing.
	void stop();
	bool is_playing() const;
	// Read the settings again before the next clip (the setup changed them).
	void reload_config() {
		configured = false;
	}

	static uint32 text_hash(const std::string& text, const std::string& avatar_name);
	// The ambience fade's timer callback (SDL timer thread).
	static unsigned fade_tick(void* self, unsigned timer, unsigned interval);

private:
	Voice_over() = default;
	void        read_config();
	bool        configured = false;
	bool        enabled    = true;
	bool        log        = false;
	std::string root;    // Directory holding the clips, with trailing '/'.
	sint32      clip_id    = -1;
	sint32      ambient_id = -1;
	bool        ambience   = true;
	int         ambience_volume = 40;    // Percent of the effects volume.
	int         music_duck      = 15;    // Music volume in conversations, percent.
	const char* ambience_name() const;

	enum class Place {
		open,
		shore,
		swamp,
		desert,
		forest,
		mountain
	};
	Place surroundings() const;
	// The ambience fade, stepped by a timer (another thread).
	std::mutex ambient_mutex;
	float      ambient_gain   = 0;    // 0-1 now,
	float      ambient_target = 0;    //   and where it's going.
	unsigned   ambient_timer  = 0;
	void       start_fade();
	struct Bark {
		Game_object* obj;
		sint32       id;
	};
	Bark barks[2] = {{nullptr, -1}, {nullptr, -1}};
	bool find_clip(const std::string& base, const std::string* voices, size_t n, std::string& found) const;
	bool load(const std::string& path, std::vector<char>& data) const;
};

#endif
