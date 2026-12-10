/*
 *  introvideo.cc - A video played before a game's own intro.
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

#include "introvideo.h"

#include "Audio.h"
#include "Configuration.h"
#include "files/utils.h"
#include "gamewin.h"
#include "imagewin/imagewin.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>

#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"

namespace {
	// The first of <PATCH>/<file> and <DATA>/<file> that exists, or "".
	std::string find_media(const std::string& file) {
		for (const char* dir : {"<PATCH>", "<DATA>"}) {
			const std::string path = std::string(dir) + '/' + file;
			if (is_system_path_defined(dir) && U7exists(path)) {
				return path;
			}
		}
		return {};
	}

	// Start the soundtrack; -1 if there is none or no sound.
	sint32 start_soundtrack(const std::string& file) {
		Audio* audio = Audio::get_ptr();
		if (file.empty() || audio == nullptr || !audio->is_audio_enabled()) {
			return -1;
		}
		auto in = U7open_in(file.c_str());
		if (!in) {
			return -1;
		}
		in->seekg(0, std::ios::end);
		const auto len = static_cast<std::size_t>(in->tellg());
		in->seekg(0, std::ios::beg);
		if (len == 0) {
			return -1;
		}
		auto buf = std::make_unique<uint8[]>(len);
		in->read(reinterpret_cast<char*>(buf.get()), static_cast<std::streamsize>(len));
		if (!*in) {
			return -1;
		}
		const int volume = (255 * audio->get_speech_volume()) / 100;
		return audio->play(std::move(buf), static_cast<uint32>(len), false, volume);
	}

	enum class Input {
		none,
		skip_intro
	};

	// What the player asked for since the last call.
	Input poll_input() {
		SDL_Event event;
		Input     res = Input::none;
		while (SDL_PollEvent(&event)) {
			switch (event.type) {
			case SDL_EVENT_KEY_DOWN:
				// Only Escape: a stray click or key mustn't cut the video short.
				if (event.key.key == SDLK_ESCAPE) {
					res = Input::skip_intro;
				}
				break;
			case SDL_EVENT_QUIT:
				// Leave it for the game to see.
				SDL_PushEvent(&event);
				return Input::skip_intro;
			default:
				break;
			}
		}
		return res;
	}

	// Draw a frame letterboxed into the whole window.
	void present(SDL_Renderer* renderer, SDL_Texture* tex, int vw, int vh) {
		int ow = 0;
		int oh = 0;
		SDL_GetCurrentRenderOutputSize(renderer, &ow, &oh);
		SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
		SDL_RenderClear(renderer);
		if (ow > 0 && oh > 0 && vw > 0 && vh > 0) {
			const float scale = std::min(float(ow) / float(vw), float(oh) / float(vh));
			const float dw    = float(vw) * scale;
			const float dh    = float(vh) * scale;
			const SDL_FRect dst{(float(ow) - dw) * 0.5f, (float(oh) - dh) * 0.5f, dw, dh};
			SDL_RenderTexture(renderer, tex, nullptr, &dst);
		}
		SDL_RenderPresent(renderer);
	}
}    // namespace

bool play_intro_video(const std::string& name) {
	std::string enabled;
	// Off for now: shown only with intro_video set to yes.
	config->value("config/gameplay/intro_video", enabled, "no");
	if (enabled != "yes") {
		return true;
	}
	const std::string video_file = find_media(name + ".mpg");
	if (video_file.empty()) {
		return true;
	}
	Game_window*  gwin     = Game_window::get_instance();
	Image_window* win      = gwin->get_win();
	SDL_Renderer* renderer = win ? win->get_screen_renderer() : nullptr;
	if (renderer == nullptr) {
		return true;
	}
	const std::string video_path = get_system_path(video_file);
	plm_t*            plm        = plm_create_with_filename(video_path.c_str());
	if (plm == nullptr || !plm_probe(plm, 5000 * 1024)) {
		std::cerr << "Intro video: can't read " << video_path << std::endl;
		if (plm != nullptr) {
			plm_destroy(plm);
		}
		return true;
	}
	plm_set_audio_enabled(plm, 0);
	plm_set_loop(plm, 0);
	const int vw = plm_get_width(plm);
	const int vh = plm_get_height(plm);

	SDL_PropertiesID props = SDL_CreateProperties();
	SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_IYUV);
	SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STREAMING);
	SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, vw);
	SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, vh);
	SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_COLORSPACE_NUMBER, SDL_COLORSPACE_BT601_LIMITED);
	SDL_Texture* tex = SDL_CreateTextureWithProperties(renderer, props);
	SDL_DestroyProperties(props);
	if (tex == nullptr) {
		std::cerr << "Intro video: no texture: " << SDL_GetError() << std::endl;
		plm_destroy(plm);
		return true;
	}
	// The video is pixel art drawn at a whole multiple of its pixels.
	if (!SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_PIXELART)) {
		SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
	}

	// Draw to the whole window, not the game's letterboxed area.
	SDL_Texture* old_target = SDL_GetRenderTarget(renderer);
	SDL_SetRenderTarget(renderer, nullptr);
	int                             lw = 0;
	int                             lh = 0;
	SDL_RendererLogicalPresentation lmode;
	SDL_GetRenderLogicalPresentation(renderer, &lw, &lh, &lmode);
	SDL_SetRenderLogicalPresentation(renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);

	// Clear what's left of anything before.
	poll_input();

	const sint32 sound = start_soundtrack(find_media(name + ".ogg"));
	// With vsync on, shown at every refresh, each frame from the refresh it's
	// due at: frames timed by a clock alone came due on either side of a
	// refresh by chance, held for one refresh or three by turns (judder).
	int vsync = 0;
	SDL_GetRenderVSync(renderer, &vsync);
	double period = 1.0 / 60.0;
	if (const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(SDL_GetRenderWindow(renderer)));
		mode != nullptr && mode->refresh_rate > 0.0f) {
		period = 1.0 / double(mode->refresh_rate);
	}
	const auto show = [&](const plm_frame_t* f) {
		SDL_UpdateYUVTexture(
				tex, nullptr, f->y.data, int(f->y.width), f->cb.data, int(f->cb.width), f->cr.data,
				int(f->cr.width));
	};
	Uint64       start = SDL_GetTicksNS();
	Input        input = Input::none;
	plm_frame_t* next  = plm_decode_video(plm);
	if (vsync != 0 && next != nullptr) {
		// The first frame, and the clock from the refresh it's shown at, so
		// the frames' times fall between refreshes, never on one.
		show(next);
		present(renderer, tex, vw, vh);
		start = SDL_GetTicksNS() - Uint64(next->time * 1e9);
		next  = plm_decode_video(plm);
	}
	while (next != nullptr) {
		input = poll_input();
		if (input != Input::none) {
			break;
		}
		// (With vsync, just after a refresh: the frame for the next one.)
		const double now = double(SDL_GetTicksNS() - start) / 1e9 + (vsync != 0 ? 0.5 * period : 0.0);
		// Catch up, dropping frames we are too late for.
		plm_frame_t* due = nullptr;
		while (next != nullptr && next->time <= now) {
			due  = next;
			next = plm_decode_video(plm);
		}
		if (due != nullptr) {
			show(due);
		}
		if (vsync != 0) {
			present(renderer, tex, vw, vh);    // (Waits for the refresh.)
		} else {
			if (due != nullptr) {
				present(renderer, tex, vw, vh);
			}
			if (next != nullptr) {
				const double wait = next->time - double(SDL_GetTicksNS() - start) / 1e9;
				if (wait > 0.002) {
					SDL_DelayNS(Uint64((wait - 0.001) * 1e9));
				}
			}
		}
	}

	Audio* audio = Audio::get_ptr();
	if (sound >= 0 && audio != nullptr) {
		// Let the music ring out past the last frame, briefly.
		const Uint64 end = SDL_GetTicks() + 2000;
		while (input == Input::none && audio->is_playing(sound) && SDL_GetTicks() < end) {
			input = poll_input();
			SDL_Delay(10);
		}
		audio->stop_sample(sound);
	}
	SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
	SDL_RenderClear(renderer);
	SDL_RenderPresent(renderer);
	SDL_SetRenderLogicalPresentation(renderer, lw, lh, lmode);
	SDL_SetRenderTarget(renderer, old_target);
	SDL_DestroyTexture(tex);
	plm_destroy(plm);
	gwin->clear_screen(true);
	return input != Input::skip_intro;
}
