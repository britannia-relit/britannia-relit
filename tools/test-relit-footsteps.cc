// SPDX-License-Identifier: GPL-2.0-or-later
// Run with c++ -std=c++17 tools/test-relit-footsteps.cc -o /tmp/test-steps && /tmp/test-steps
#undef NDEBUG
#include "../relit_footsteps.h"

#include <cassert>
#include <cstdlib>

using Relit_sounds::Footstep_clock;

static void check_pace(int tile_ms, int percent, int expected, int standard_ms = 200) {
	Footstep_clock clock;
	int            last = -1, tile = 0, contacts = 0;
	// Irregular frames and multiple movements in a single frame.
	for (int now = 0; now < 30000; now += 9 + (now * 11 % 14)) {
		while (tile <= now) {
			clock.moved(now, tile_ms, standard_ms);
			tile += tile_ms * percent / 100;
		}
		if (clock.due(now, 1, true)) {
			assert(!clock.due(now, 1, true));
			assert(last < 0 || std::abs(now - last - expected) < 25);
			assert(clock.volume(false) <= 25 && clock.volume(true) <= 11);
			last = now;
			++contacts;
		}
	}
	assert(std::abs(contacts * expected - 30000) <= expected);
}

int main() {
	// With smooth walking the middle speed follows alternate foot plants,
	// even when there is no standing frame between the left and right poses.
	for (int tile : {150, 200}) {
		Footstep_clock walk;
		int contacts = 0;
		for (int t = 0; t < 2400; t += 10) {
			if (t % tile == 0) {
				walk.moved(t, 200, 200, true);
			}
			const int foot = 1 + (t / 200) % 2;
			const bool tap = walk.due(t, foot, true);
			assert(tap == (t % 400 == 0));
			contacts += tap;
		}
		assert(contacts == 6);
		assert(!walk.due(2400, 1, false));
	}
	Relit_sounds::Step_variations steps(19241);
	int last[6] = {-4, -4, -4, -4, -4, -4};
	for (int i = 0; i < 600; ++i) {
		const int take = steps.next();
		assert(take >= 0 && take < 6);
		assert(i - last[take] >= 4);
		last[take] = i;
	}
	for (int seen : last) {
		assert(seen >= 0);
	}
	for (int percent : {75, 100}) {
		// 400 ms at medium, just ten percent shorter even at a sprint.
		check_pace(50, percent, 360);
		check_pace(100, percent, 360);
		check_pace(150, percent, 360);
		check_pace(200, percent, 400);
		check_pace(250, percent, 400);
		check_pace(100, percent, 300, 100);
		check_pace(50, percent, 270, 100);
	}
	Footstep_clock clock;
	// Slow sideways walking: tiles arrive every 300 ms, but the drawn
	// foot can change between tile events. No tap on a held pose.
	clock.moved(40, 400, 200);
	assert(clock.due(40, 1, true));
	assert(!clock.due(41, 1, true));
	clock.moved(340, 400, 200);
	assert(!clock.due(340, 1, true));
	assert(clock.due(433, 2, true));
	clock.moved(640, 400, 200);
	assert(!clock.due(640, 2, true));
	assert(!clock.due(841, 2, true));
	assert(clock.due(870, 1, true));
	assert(!clock.due(880, 2, true));   // A turn, too close to the last contact.
	assert(!clock.due(905, 1, true));
	clock.moved(940, 400, 200);
	assert(!clock.due(940, 0, true));   // Standing is silent.
	assert(!clock.due(1200, 2, false)); // Stopped with no new movement.
	assert(!clock.due(1290, 2, true));
	clock.moved(2100, 400, 200);
	assert(clock.due(2100, 2, false));  // Single tile, path already ended.
	assert(!clock.due(2500, 1, false));
	clock.moved(3000, 400, 200);
	assert(!clock.due(3500, 2, true));  // No stale contact after a stall.

	// Change speed in both directions without double hits or queued taps.
	clock.moved(4000, 200, 200);
	assert(clock.due(4000, 1, true));
	clock.moved(4200, 200, 200);
	clock.moved(4320, 100, 200);
	assert(!clock.due(4320, 2, true));
	assert(clock.due(4360, 2, true));
	assert(!clock.due(4800, 1, true));
	clock.moved(5000, 100, 200);
	assert(clock.due(5000, 1, true));
	clock.moved(5100, 400, 200);
	assert(!clock.due(5100, 2, true));
	assert(!clock.due(5310, 2, true));
	clock.moved(5500, 400, 200);
	assert(clock.due(5500, 1, true));
}
