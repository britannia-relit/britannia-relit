#pragma once
#include "gbuffer.h"
#include <algorithm>
#include <cmath>

namespace relit {
	// Temporary normal-plane tag for non-emissive floors. The
	// upload pass strips it before the shader interprets the finish byte.
	constexpr uint8 plank_tag = 191;
	constexpr uint8 carpet_tag = 190;
	constexpr uint8 cobble_tag = 189;

	inline bool carpet_tile(int shape, bool si) {
		return shape == 27 || shape == 47 || (shape == 0 && !si);
	}

	inline bool carpet_ink(uint32 normal) {
		return (normal >> 16) == (unsigned(carpet_tag) << 8);
	}

	inline bool plank_tile(int shape, bool si) {
		return shape == 17 || (si && (shape == 36 || shape == 74));
	}

	inline bool plank_object(int shape, int frame, bool si) {
		// Floor sheets mix boards with marble, stone, ice and empty
		// frames. The high frame bit mirrors the same boards.
		const int f = frame & 31;
		switch (shape) {
		case 193:
			return f <= 8;
		case 367:
			return f <= 16;
		case 368:
			return si ? (f <= 6 || f == 29) : f <= 7;
		case 369:
			return f <= 4;
		case 370:
			return f <= 3 || (si && (f == 12 || f == 20));
		case 388:
			return si && f == 8;
		case 513:
			return si && f == 5;
		case 402: case 436:    // Ferry and covered wagon floors.
			return !si;
		case 652:              // Cart bed, without the unused marker frames.
			return !si && f < 8;
		case 150:              // Lowered gangplanks. Shape 781 stands upright.
		case 680: case 700:    // Decks.
			return true;
		case 870:              // Lowered drawbridge.
			return f == 0 || (si && f == 2);
		default:
			return false;
		}
	}

	inline bool plank_top(uint32 g) {
		const unsigned flags = (g >> 16) & 255;
		return flags == Gbuf::Ground || flags == Gbuf::Face_top || flags == Gbuf::Floating;
	}

	inline bool plank_ink(uint32 normal) {
		return (normal >> 16) == (unsigned(plank_tag) << 8);
	}

	inline bool cobble_ink(uint32 normal) {
		return (normal >> 16) == (unsigned(cobble_tag) << 8);
	}

	// Black Gate flat tiles. Carry the profile through clipping and terrain
	// draping in the kind byte of non-emissive ground normals. Strip it in
	// the upload copy before lighting. The actual surface and Z are untouched.
	enum class Paver : uint8 {
		None = 0,
		Slab = 192,
		JointY,
		JointX,
		JointXY,
		JointDown,
		JointUp,
		Block,
		RimDown,
		RimUp,
		CutNE,
		CutSE,
		CutNW,
		CutSW
	};

	inline uint32 paving_tag(int shape, int frame) {
		using P = Paver;
		P k     = P::None;
		if (shape == 1 && frame >= 0 && frame <= 10) {
			const P slabs[] = {P::Slab,    P::Slab,      P::JointY,  P::JointY,  P::JointX,   P::JointX,
							   P::JointXY, P::JointDown, P::JointUp, P::JointUp, P::JointDown};
			k               = slabs[frame];
		} else if (shape == 24) {
			switch (frame) {
			case 2:
			case 3:
			case 29:
			case 30:
			case 31:
				k = P::Block;
				break;
			case 8:
			case 11:
				k = P::RimDown;
				break;
			case 9:
			case 10:
				k = P::RimUp;
				break;
			case 18:
				k = P::CutNE;
				break;
			case 19:
				k = P::CutSE;
				break;
			case 20:
				k = P::CutNW;
				break;
			case 21:
				k = P::CutSW;
				break;
			}
		}
		return uint32(k) << 24;
	}

	// Both games use shape 24 for cobbles. Keep Black Gate's sculpted
	// curb profiles separate from the road surface between them.
	inline uint32 floor_tag(int shape, int frame, bool bg, bool si) {
		if (plank_tile(shape, si)) {
			return uint32(plank_tag) << 24;
		}
		if (carpet_tile(shape, si)) {
			return uint32(carpet_tag) << 24;
		}
		const uint32 profile = bg ? paving_tag(shape, frame) : 0;
		return !profile && shape == 24 && (bg || si) ? uint32(cobble_tag) << 24 : profile;
	}

	inline Paver paving_profile(uint32 g, uint32 normal) {
		const auto tag = Paver(normal >> 24);
		return tag >= Paver::Slab && tag <= Paver::CutSW && !(normal & 0xff0000u) && (g & 0xffffff00u) == Gbuf::ground_pixel
					   ? tag
					   : Paver::None;
	}

	// Blades and bits of earth are painted into the broken and diagonal
	// curbs. Only the neutral stones get the curb profile.
	inline bool curb_grass(Paver k, int index) {
		return k >= Paver::Block && k <= Paver::RimUp && index >= 167 && index <= 175;
	}

	// The original slabs span multiple tiles. Only the drawn joints receive
	// grooves. Curb blocks have a dark joint at the left and bottom edges.
	inline float paving_height(Paver k, int x, int y, int index, float road) {
		using P       = Paver;
		const int   u = x & 7, v = y & 7;
		const float grit = std::clamp((road - 1.35f) * .38f, -.35f, .35f);
		if (k == P::Block) {
			if (index < 120 || index > 135) {
				return road;    // Chips exposing earth.
			}
			const int       edge      = std::min({u, 8 - u, v + 1, 7 - v});
			constexpr float profile[] = {2.1f, 3.2f, 4.2f, 4.75f, 5.f};
			return profile[edge] + grit;
		}
		if (k >= P::CutNE) {
			// The curb turns diagonally. Preserve the road half of the tile.
			const int side = k == P::CutNE ? u - v : k == P::CutSE ? u + v - 7 : k == P::CutNW ? 7 - u - v : v - u;
			if (side <= -2) {
				return road;
			}
			return (side == -1 ? 1.85f : side == 0 ? 2.8f : side == 1 ? 4.1f : side == 2 ? 4.9f : 4.35f) + grit;
		}
		if ((k == P::RimDown || k == P::RimUp) && (index < 120 || index > 135)) {
			return road;
		}
		int seam = 8;
		if (k == P::JointX || k == P::JointXY) {
			seam = 7 - u;
		}
		if (k == P::JointY || k == P::JointXY) {
			seam = std::min(seam, 7 - v);
		}
		if (k == P::JointDown || k == P::RimDown) {
			seam = std::abs(u - v);
		}
		if (k == P::JointUp || k == P::RimUp) {
			seam = std::abs(u + v - 7);
		}
		if (k == P::RimDown || k == P::RimUp) {
			constexpr float diagonal[] = {2.25f, 3.1f, 4.1f, 4.7f, 5.f};
			return diagonal[std::min(4, seam)] + grit;
		}
		return (seam == 0 ? 2.5f : seam == 1 ? 3.45f : 4.f) + grit;
	}
}    // namespace relit
