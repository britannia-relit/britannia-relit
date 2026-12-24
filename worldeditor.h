// In-game world editor for isolated Relit projects. GPL-2.0-or-later.
#ifndef EXULT_WORLD_EDITOR_H
#define EXULT_WORLD_EDITOR_H

#include "common_types.h"
#include "exult_constants.h"
#include <array>
#include <functional>

class IDataSource;
class ODataSource;
union SDL_Event;

namespace World_editor {
	// Ground colour and lighting material, resolved once per touched chunk.
	// A zero material leaves the underlying tile intact.
	struct GroundPaint {
		struct Pixel {
			uint8 color, material;
		};
		std::array<Pixel, c_chunksize * c_chunksize> pixels{};
		uint64 revision = 0;
	};
	const GroundPaint* ground_paint(int map, int cx, int cy);
	bool handle(const SDL_Event& event);
	// Normal play and the menu-launched editor share a library and keep separate saves.
	bool               prepare_campaign(bool black_gate);
	bool               start_project();
	bool               layered();
	bool               confirm_quit();
	bool               paused();
	// Returns true when the precision cursor replaces the game pointer.
	bool paint();
	void reset();
	void request_manager();
	void read_world(IDataSource& in);
	void write_world(ODataSource& out);
	void write_base(const std::function<void()>& write);
}    // namespace World_editor
#endif
