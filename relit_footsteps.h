// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef RELIT_FOOTSTEPS_H
#define RELIT_FOOTSTEPS_H

#include <algorithm>
#include <array>
#include <cstdint>
#include <random>

namespace Relit_sounds {
	// Each packed surface with variations has the approved contact plus five variations.
	// Draw from the front half and move the played take behind the other
	// two recent contacts. This avoids both repeats and a fixed six-step cycle.
	class Step_variations {
		std::array<int, 6> order = {0, 1, 2, 3, 4, 5};
		std::minstd_rand   rng;

	public:
		explicit Step_variations(unsigned seed) : rng(seed) {}

		int next() {
			auto selected = order.begin() + rng() % 3;
			std::rotate(selected, selected + 1, order.end());
			return order.back();
		}
	};

	// Walking follows visible foot plants. Running uses a steady beat so
	// bursts of tile changes don't stack sounds.
	class Footstep_clock {
		std::uint64_t last_tile    = 0;
		std::uint64_t last_contact = 0;
		std::uint64_t next         = 0;
		int           interval     = 0;
		int           valid_ms     = 0;
		int           last_foot    = 0;
		int           pose_gap     = 0;
		bool          pending      = false;
		bool          fresh        = false;
		bool          left         = false;

	public:
		void moved(std::uint64_t now, int tile_ms, int standard_ms, bool smooth_walk = false) {
			const bool walking_slowly = tile_ms * 2 >= 3 * standard_ms;
			const int  medium         = std::clamp(standard_ms + 200, 300, 540);
			const int  beat           = tile_ms < standard_ms ? medium * 9 / 10 : medium;
			// At medium speed accent alternate plants (~400 ms by default).
			// Allow for frame jitter without sounding a swinging foot.
			const int gap = walking_slowly ? beat / 2 : smooth_walk && tile_ms >= standard_ms ? 3 * beat / 4 : 0;
			if (!interval || now - last_tile > 650) {
				next      = 0;
				last_foot = 0;
				left      = false;
			} else if (pose_gap != gap || interval != beat) {
				// Don't start a second beat when changing speed mid-stride.
				next      = next ? last_contact + beat : 0;
				last_foot = 0;
			}
			interval  = beat;
			pose_gap  = gap;
			valid_ms  = std::clamp(tile_ms + 30, 125, 650);
			last_tile = now;
			pending   = true;
			fresh     = true;
		}

		// Called after smooth walking has chosen this frame's pose. A path
		// can finish on the same frame as its final movement.
		bool due(std::uint64_t now, int foot, bool moving) {
			if (!pending) {
				return false;
			}
			if ((!fresh && !moving) || now - last_tile > static_cast<unsigned>(valid_ms)) {
				pending   = false;
				last_foot = 0;
				return false;
			}
			fresh = false;
			if (pose_gap) {
				if (foot == last_foot) {
					return false;
				}
				last_foot = foot;
				// A turn or speed change can briefly expose the opposite pose.
				if (!foot || (next && now - last_contact < static_cast<unsigned>(pose_gap))) {
					return false;
				}
				next = now + interval;
			} else {
				if (now < next) {
					return false;
				}
				pending = false;
				// Preserve the beat across frame jitter, never replay a backlog.
				next = (next && now - next <= 32 ? next : now) + interval;
			}
			last_contact = now;
			left         = !left;
			return true;
		}

		int volume(bool soft) const {
			// Light alternating accents, with less gain as contacts get closer.
			const int level = std::clamp(21 + (interval - 300) / 32, 21, 25) - (left ? 0 : 2);
			return soft ? (level * 44 + 50) / 100 : level;
		}
	};
}    // namespace Relit_sounds

#endif
