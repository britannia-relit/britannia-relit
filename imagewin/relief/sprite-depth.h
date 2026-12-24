#pragma once
#include "gbuffer.h"

namespace relit {
	// Exult projects a vertical unit one pixel up and one left. The mean
	// distance from the sprite's foot measures rise along that diagonal.
	// Only touch spans of the sprite being drawn, before any overlap or sway.
	inline void sprite_depth(const Gbuf_stamp& s, uint32* surface, int x, int y, int count) {
		if (s.mode != Gbuf_stamp::Box) {
			return;
		}
		const bool tree   = s.profile == Gbuf_stamp::Crown;
		const bool figure = (s.flags & Gbuf::Actor) && (s.material & 15) == Gbuf::Person;
		// A tall one-tile prop may extend above its footprint too. Exclude
		// walls with joined edges, doors, floors and custom surface profiles.
		const bool upright = (s.material & 15) == Gbuf::Solid && s.profile == Gbuf_stamp::Standard && s.xb - s.xa == 8
							 && s.yb - s.ya == 8 && s.zb - s.za >= 12 && !(s.flags & (Gbuf::Door | Gbuf::Ground | Gbuf::Floating))
							 && !s.joined_east && !s.joined_south && !s.snap_top && !s.ramp;
		if (!tree && !figure && !upright) {
			return;
		}
		const int   dy   = s.yb - 1 - s.za - y;
		const float span = std::max(4.f, s.bevel);
		const float inv  = 1.f / span;
		for (int i = 0; i < count; ++i) {
			const int   dx        = s.xb - 1 - s.za - (x + i);
			const float rise      = .5f * (dx + dy);
			const int   old_front = surface[i] & 255;
			const int   old_back  = (surface[i] >> 8) & 255;
			int         front;
			if (tree) {
				// A rounded crown around the trunk. The extra depth is strongest
				// in the middle and fades toward both the sides and the tip.
				const float t     = std::clamp(rise * inv, 0.f, 1.f);
				const float side  = (dy - dx) * inv;
				const float along = 2.f * t - 1.f;
				const float dome  = std::max(0.f, 1.f - along * along - side * side);
				const float z     = .84f * rise + .20f * span * dome * dome;
				front             = std::clamp(s.za + int(std::lround(z)), s.za, 255);
			} else {
				// A held sprite shares its actor's stamp. Keep the hand at
				// body depth, then follow the artwork past the box's top.
				// The centre of a one-tile footprint is 3.5 pixels behind
				// its front corner. A held item can sit off the diagonal.
				// Avoid extending a horizontal edge along just one axis.
				const float up = figure && (s.material & Gbuf::Held) ? rise - 3.5f : std::min(rise - 3.5f, float(std::min(dx, dy)));
				front          = std::min(255, s.za + int(std::lround(up)));
				if (front <= old_front) {
					continue;
				}
			}
			// Keep the original thickness and material. Terrain offsets are
			// already in s.za and must be applied only once.
			const int back = std::clamp(old_back + front - old_front, s.za, front);
			surface[i]     = (surface[i] & 0xffff0000u) | uint32(front) | (uint32(back) << 8);
		}
	}
}    // namespace relit
