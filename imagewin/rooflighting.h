/*
 *  rooflighting.h - Pitched roofs for the HD lighting pass.
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef INCL_ROOFLIGHTING
#define INCL_ROOFLIGHTING

#include "common_types.h"

#include <vector>

// The roof art is already projected. Keep its silhouette and change only
// the heights and normals that the lighting pass receives.
struct Roof_lighting {
	static constexpr int piece_size = 32;    // Four tiles, in game pixels.
	static constexpr int flight_fade = 48;   // Height above the perch.

	enum class Cover : uint8 { Plain, Clay, Slate, Wood, Thatch };

	struct Piece {
		int x, y, top;    // Screen-relative upper left and the flat top's Z.
		Cover cover = Cover::Plain;
	};
	struct Bird {
		int feet_x, feet_y, base, flight;    // Landing site, flat Z and height above it.
		int x, y, w, h;                      // Where the sprite is now.
		const uint8* pixels;                 // Cached creature frame, 255 is transparent.
	};
	std::vector<Piece> pieces;
	std::vector<Bird>  birds;
	// Wildlife updates before the next paint. Keep the last visible roof
	// heights in projected world coordinates so scrolling cannot move them.
	struct Ridge {
		int x, y;
		float z;
	};
	mutable std::vector<Ridge> ridges;
	int world_x = 0, world_y = 0;

	float flight_height(float x, float y, float cruising) const;

	void clear() {
		pieces.clear();
		birds.clear();
		ridges.clear();
	}

	// Source rows use the game's pitch. The two output planes are packed
	// copies in the GPU transfer buffer, with an origin in the paint margin.
	void apply(
			uint8* surface, uint8* normals, int width, int height, int origin_x, int origin_y,
			const uint32* source, int pitch, const uint8* pixels, const uint8* palette) const;
};

#endif
