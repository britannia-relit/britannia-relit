// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "tiles.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

class Actor;

namespace actor_space {
	// Two units per straight step, three per diagonal.
	inline int travel_cost(const Tile_coord& from, const Tile_coord& to) {
		const int dx = std::abs(Tile_coord::delta(from.tx, to.tx));
		const int dy = std::abs(Tile_coord::delta(from.ty, to.ty));
		return 2 * std::max(dx, dy) + std::min(dx, dy);
	}

	// Clamp the south-east anchors to the nearest point of each footprint.
	// Where two spans overlap, the separation along that axis is zero.
	inline void closest_edges(short& a, short& b, int width_a, int width_b) {
		const int delta = Tile_coord::delta(a, b);
		if (delta < 0) {
			a = FIX_COORD(a - std::min(-delta, width_a - 1));
		} else if (delta > 0) {
			b = FIX_COORD(b - std::min(delta, width_b - 1));
		}
	}

	// U7 anchors a footprint at its south-east tile. Keep a body's size
	// independent of its weapon, shadow and the current animation silhouette.
	struct Body {
		Tile_coord tile;
		int        w, h, height;

		bool same_level(const Body& b) const {
			return tile.tz < b.tile.tz + b.height && b.tile.tz < tile.tz + height;
		}

		bool in_firing_lane(const Tile_coord& shot) const {
			const Body missile{shot, 1, 1, 1};
			return same_level(missile) && gap(missile) < 0;
		}

		// Number of free tiles between the closest edges. Negative is overlap.
		int gap(const Body& b) const {
			const int x = Tile_coord::delta(tile.tx, b.tile.tx);
			const int y = Tile_coord::delta(tile.ty, b.tile.ty);
			return std::max({x - b.w, -x - w, y - b.h, -y - h});
		}

		// The swing sprites have four facings. A large attacker needs
		// the target in front of its body, not beside its far corner.
		bool melee_contact(const Body& target, bool cyclops = false) const {
			if (!same_level(target) || gap(target) != 0) {
				return false;
			}
			if (w == 1 && h == 1) {
				return true;
			}
			const int x = Tile_coord::delta(tile.tx, target.tile.tx);
			const int y = Tile_coord::delta(tile.ty, target.tile.ty);
			// The cyclops brings both hands together at the left of its
			// north/south sprite. East/west use the reflected frame.
			if (cyclops && w == 3 && h == 3 && target.w == 1 && target.h == 1) {
				return (x == -2 && (y == -3 || y == 1)) || (y == 0 && (x == -3 || x == 1));
			}
			// Either central lane works for even-sized bodies.
			auto aligned = [](int offset, int width, int other) {
				return offset >= -(width / 2) && offset < other - (width - 1) / 2;
			};
			return aligned(x, w, target.w) || aligned(y, h, target.h);
		}

		// Adjacent south-east anchors around the target, including seams.
		// Apply the same body and facing constraints as a live attack.
		template <typename Available>
		bool has_contact_spot(const Body& target, bool cyclops, Available available) const {
			Body next = *this;
			for (int dy = -target.h; dy <= h; ++dy) {
				for (int dx = -target.w; dx <= w; ++dx) {
					if (dx != -target.w && dx != w && dy != -target.h && dy != h) {
						continue;
					}
					next.tile = target.tile + Tile_coord(dx, dy, 0);
					next.tile.fixme();
					if (next.melee_contact(target, cyclops) && available(next.tile)) {
						return true;
					}
				}
			}
			return false;
		}

		bool steps_on(const Tile_coord& from, const Body& b) const {
			return tile.tz > from.tz && tile.tz == b.tile.tz + b.height && gap(b) < 0;
		}

		// Give overlapping spawns a way out, including large bodies that
		// cannot clear the overlap in a single tile.
		bool leaves(const Tile_coord& from, const Body& b) const {
			const Body old{from, w, h, height};
			const int  before = old.gap(b);
			return before < 0 && old.same_level(b) && gap(b) > before;
		}
	};

	// Facing and approach use the same eight directions as tactical combat.
	inline int angle_bonus(int facing, int toward) {
		const int turn = (toward - facing + 8) % 8;
		return turn >= 3 && turn <= 5 ? 2 : turn == 2 || turn == 6 ? 1 : 0;
	}

	struct Offset {
		int x = 0, y = 0;
	};

	// A light hit leans away from its source. A miss slips sideways.
	// Keep the animation within a quarter tile, even across a map seam.
	inline Offset reaction(const Tile_coord& source, const Tile_coord& victim, bool dodge, unsigned age) {
		const int dx = Tile_coord::delta(source.tx, victim.tx);
		const int dy = Tile_coord::delta(source.ty, victim.ty);
		const int span = std::max(std::abs(dx), std::abs(dy));
		if (!span || age >= 180) {
			return {};
		}
		const int amount = age < 35 || age >= 100 ? 1 : 2;
		const int x = dx * amount / span, y = dy * amount / span;
		return dodge ? Offset{-y, x} : Offset{x, y};
	}

	// Each moving rectangle sweeps out a convex polygon. Test the axes of
	// the boxes and the normals of the two paths. This reserves just the
	// ground crossed, even if the two actors have different walking speeds.
	// Offsets are measured in pixels from the end of each step.
	inline bool crosses(const Body& a, Offset start, const Body& b, Offset other = {}) {
		const int dx       = Tile_coord::delta(a.tile.tx, b.tile.tx) * c_tilesize;
		const int dy       = Tile_coord::delta(a.tile.ty, b.tile.ty) * c_tilesize;
		auto      separate = [&](int nx, int ny) {
			const int d  = nx * dx + ny * dy;
			const int u  = nx * start.x + ny * start.y;
			const int v  = nx * other.x + ny * other.y;
			const int lo = (std::min(-nx * a.w, nx * b.w) + std::min(-ny * a.h, ny * b.h)) * c_tilesize;
			const int hi = (std::max(-nx * a.w, nx * b.w) + std::max(-ny * a.h, ny * b.h)) * c_tilesize;
			return d + std::min(0, v) - std::max(0, u) >= hi || d + std::max(0, v) - std::min(0, u) <= lo;
		};
		return !separate(1, 0) && !separate(0, 1) && !(start.x && start.y && separate(-start.y, start.x))
			   && !(other.x && other.y && separate(-other.y, other.x));
	}

	inline Offset from_tile(const Tile_coord& from, const Tile_coord& to) {
		return {Tile_coord::delta(to.tx, from.tx) * c_tilesize, Tile_coord::delta(to.ty, from.ty) * c_tilesize};
	}

	// A path search takes a snapshot instead of scanning chunks for every
	// neighbour considered by A*. Actual steps always check the live actors.
	class Nearby {
		struct Neighbour {
			Body       body;
			Tile_coord destination;
			bool       party;
			bool       contact;
		};

		std::vector<Neighbour>  others;
		Body                    mover;
		std::vector<Tile_coord> shots;

		void note_shot(Actor* ally);

	public:
		explicit Nearby(Actor* actor);    // Party only, including idle companions.
		Nearby(Actor* actor, const Tile_coord& centre, int radius, const Actor* contact = nullptr);
		// Free tiles to the nearest companion or their planned stop, capped at two.
		int  party_gap(const Tile_coord& tile) const;
		bool reserved(const Tile_coord& tile) const;
		bool front_full(Actor* attacker, Actor* target) const;
		int cost(const Tile_coord& from, const Tile_coord& to, bool combat, bool finish = false) const;
	};

	bool melee_contact(Actor* attacker, const Tile_coord& origin, Actor* target);
	bool drawn_close(Actor* attacker, Actor* target);
	void displace(Actor* actor, const Tile_coord& to, int duration);
	bool blocked(Actor* actor, const Tile_coord& to, int frame = -1, bool teleport = false);
}    // namespace actor_space
