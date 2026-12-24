// SPDX-License-Identifier: GPL-2.0-or-later
// c++ -std=c++17 tools/test-cave-reverb.cc -o /tmp/cave-test && /tmp/cave-test
#undef NDEBUG
#include "../audio/CaveReverb.h"

#include <cassert>
#include <iostream>

static void check(unsigned rate, int channels) {
	using Sample = std::int16_t;
	Pentagram::CaveReverb room(rate);
	const std::size_t n = rate * channels;
	std::vector<Sample> music(n, 137), world(n), output(music);
	room.mix(output.data(), world.data(), rate, channels, true);
	assert(output == music && room.active());
	world[0] = 22000;
	room.mix(output.data(), world.data(), rate, channels, true);
	assert(output[0] > 20000);
	std::size_t onset = 1;
	while (onset < n && output[onset] == music[onset]) ++onset;
	const double ms = 1000. * (onset / channels) / rate;
	assert(ms > 43. && ms < 44.);
	if (channels == 2) {
		assert(output[onset] != output[onset + 1]);
	}
	double early = 0, late = 0;
	for (std::size_t i = onset; i < n; ++i) {
		const double delta = output[i] - music[i];
		if (i < n / 4) early += delta * delta;
		if (i >= n / 2) late += delta * delta;
	}
	assert(early > 0 && late > 0 && late < .05 * early);
	// A separate return from the far wall should be audible after the
	// early reflections, even for a sound panned hard to one side.
	for (int ch = 0; ch < channels; ++ch) {
		double echo = 0;
		for (std::size_t frame = rate * 162 / 1000; frame < rate * 165 / 1000; ++frame) {
			echo += output[frame * channels + ch] - 137;
		}
		assert(echo * channels > .24 * world[0] && echo * channels < .33 * world[0]);
	}
	world[0] = 0;
	output = music;
	room.mix(output.data(), world.data(), rate, channels, false);
	assert(!room.active());
	output = music;
	room.mix(output.data(), world.data(), rate, channels, true);
	assert(output == music);
	room.clear();
	assert(!room.active());
	// A small room keeps the dry impulse on frame zero and places the
	// two walls much closer. There must be no residual cave echo.
	output = music;
	room.mix(output.data(), world.data(), rate, channels, false, true);
	assert(output == music && room.active());
	world[0] = 22000;
	room.mix(output.data(), world.data(), rate, channels, false, true);
	assert(output[0] > 21000);
	onset = 1;
	while (onset < n && output[onset] == music[onset]) ++onset;
	const double wall_ms = 1000. * (onset / channels) / rate;
	assert(wall_ms > 12.9 && wall_ms < 13.1);
	assert(output[int(.023f * rate) * channels + channels - 1] > 137);
	if (channels == 2) {
		assert(output[onset] > output[onset + 1]);
	}
	assert(std::equal(output.begin() + n / 4, output.end(), music.begin() + n / 4));
	// Walk straight from a room into a cave, then back outside.
	world[0] = 0;
	output = music;
	room.mix(output.data(), world.data(), rate, channels, true);
	assert(output == music && room.active());
	room.mix(output.data(), world.data(), rate, channels, false);
	assert(!room.active() && output == music);
	std::cout << rate << " Hz, " << channels << " channels, first reflection " << ms << " ms\n";
}

int main() {
	for (unsigned rate : {22050u, 44100u, 48000u, 96000u}) {
		check(rate, 1);
		check(rate, 2);
	}
}
