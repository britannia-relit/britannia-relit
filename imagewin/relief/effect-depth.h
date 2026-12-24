// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common_types.h"
#include <algorithm>
#include <cmath>

namespace relit {
	// In the same order as the effect layer. The glow cache owns the
	// sprite masks, so repeated frames only need an origin and a lift.
	struct EffectStamp {
		int x, y, width, height, base;
		const uint8* rise;    // Zero for transparent pixels.
		uint8 field = 0;      // World glow kind, or zero for sprites on the effect layer.
	};

	enum class EffectForm { Flat, Bolt, Ring, Stars, Burst, Plume, Orb, Missile, Gate, Energy, Vapour, Sleep };

	// Only sprites.vga uses the effect numbers. Moving world objects
	// can have the same indices and must keep their actual flight lift.
	inline EffectForm effect_form(int shape, bool si, bool sprite) {
		if (!sprite) {
			return EffectForm::Missile;
		}
		if (si) {
			switch (shape) {
			case 40: case 41: case 42: case 43: return EffectForm::Bolt;
			case 26: case 39: case 47: case 55: return EffectForm::Ring;
			case 33: case 51: case 54: return EffectForm::Stars;
			case 32: case 56: return EffectForm::Burst;
			case 6: case 27: case 30: case 31: return EffectForm::Plume;
			case 34: case 50: return EffectForm::Orb;
			default: break;
			}
		}
		switch (shape) {
		case 17: return EffectForm::Bolt;
		case 7: case 15: case 18: return EffectForm::Ring;
		case 12: case 13: case 16: case 21: case 24: return EffectForm::Stars;
		case 19: case 23: return EffectForm::Burst;
		case 1: case 3: case 4: case 5: case 9: return EffectForm::Plume;
		case 0: case 8: case 14: return EffectForm::Orb;
		default: return EffectForm::Flat;    // Maps, transitions, shadows and splatters.
		}
	}

	// Relative to the point where the game painted the sprite. A lightning
	// frame extends hundreds of pixels up and left from the strike. A small
	// ring or glint can change its bounds on every frame of the animation.
	inline uint8 effect_rise(EffectForm form, int x, int y, int w, int h, int left, int above) {
		const float dx = float(x - left), dy = float(y - above);
		const float u = (2.f * x + 1.f) / w - 1.f, v = (2.f * y + 1.f) / h - 1.f;
		const float radius = std::clamp(.5f * std::min(w, h), 2.f, 28.f);
		const float shell = std::sqrt(std::max(0.f, 1.f - u * u - v * v));
		float z;
		switch (form) {
		case EffectForm::Bolt: {
			const float climb = std::max(0.f, -.5f * (dx + dy));
			z = 3.f + 85.f * climb / (climb + 65.f);
			break;
		}
		case EffectForm::Ring:
			// Tilt the hoop about its hot spot, including separated arcs.
			z = 18.f + std::clamp(-.26f * (dx + dy), -15.f, 24.f);
			break;
		case EffectForm::Stars:
			z = 18.f - .39f * (dx + dy) + 2.5f * shell;
			break;
		case EffectForm::Burst:
			z = 7.f + radius * (.86f * shell + .26f - .22f * (u + v));
			break;
		case EffectForm::Plume:
			z = 2.f + .37f * (w - x + h - y) + .56f * radius * shell;
			break;
		case EffectForm::Orb:
			z = 5.f + radius * (.44f + .86f * shell - .2f * (u + v));
			break;
		case EffectForm::Gate: {
			// Follow the vertical axis of either facing. The rim stands
			// proud of the centre while the foot meets the ground.
			const float up = w >= h ? h - 1 - y : w - 1 - x;
			const float rim = 1.f - std::abs(shell - .38f);
			z = 1.f + up * .94f + std::min(up, 5.f) * rim;
			break;
		}
		case EffectForm::Energy:
		case EffectForm::Vapour:
		case EffectForm::Sleep: {
			const float up = .5f * (w - 1 - x + h - 1 - y);
			const float bulge = form == EffectForm::Energy ? 3.f : 7.f;
			z = 1.f + .83f * up + bulge * shell;
			if (form == EffectForm::Sleep) {
				z += 2.f * std::sin(.67f * dx - .41f * dy);
			}
			break;
		}
		case EffectForm::Missile:
			z = 1.f + std::min(5.f, radius) * shell;
			break;
		default: return 0;
		}
		return uint8(std::clamp(int(std::lround(z)), 1, 92));
	}

	// R is the painted index. G carries absolute effect height for the
	// air pass. B and A still belong to terrain, including under a spell.
	inline void stamp_effect(
			uint8* dst, int width, int height, int ox, int oy, const EffectStamp& stamp,
			const uint32* normals = nullptr, int pitch = 0) {
		const int sx = stamp.x + ox, sy = stamp.y + oy;
		const int x0 = std::max(0, -sx), x1 = std::min(stamp.width, width - sx);
		const int y0 = std::max(0, -sy), y1 = std::min(stamp.height, height - sy);
		for (int y = y0; y < y1; ++y) {
			for (int x = x0; x < x1; ++x) {
				const int rise = stamp.rise[y * stamp.width + x];
				if (rise) {
					uint8* pixel = dst + 4 * ((y + sy) * width + x + sx);
					// A field can show through glass, be hidden by an
					// actor, or have a moving sprite painted over it.
					const bool visible = stamp.field
							? pixel[0] == 255 && normals && (normals[(y + sy) * pitch + x + sx] >> 24) == stamp.field
							: pixel[0] != 255;
					if (visible) {
						pixel[1] = uint8(std::clamp(stamp.base + rise, 1, 255));
					}
				}
			}
		}
	}
}    // namespace relit
