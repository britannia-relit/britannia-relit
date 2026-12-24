// Contextual links for Britannia Relit. GPL-2.0-or-later.
#ifndef RELITHELP_H
#define RELITHELP_H

#include <SDL3/SDL.h>
#include <string>

namespace Relit_help {
	// Only the topic travels to the browser. The project and the current
	// selection stay in the game.
	inline void open(const char* topic) {
		const std::string url = std::string("https://britannia-relit.pages.dev/help#") + topic;
		if (!SDL_OpenURL(url.c_str())) {
			const auto message = "Open this address in your browser and choose the matching topic.\n\n" + url;
			SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Britannia Relit help", message.c_str(), nullptr);
		}
	}
}
#endif
