// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef EXULT_CAVE_REVERB_H
#define EXULT_CAVE_REVERB_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace Pentagram {
	// Four uneven reflections feed a diffuse tail. Only the mixer thread
	// touches the delay lines. All storage is allocated before playback.
	class CaveReverb {
		struct Reflection {
			std::vector<float> line;
			std::size_t        pos      = 0;
			float              filtered = 0;

			void clear() {
				std::fill(line.begin(), line.end(), 0.f);
				filtered = 0;
				pos      = 0;
			}

			float read(float alpha) {
				filtered += alpha * (line[pos] - filtered);
				if (std::abs(filtered) < 0.00001f) {
					filtered = 0;
				}
				return filtered;
			}

			void write(float sample) {
				line[pos] = sample;
				if (++pos == line.size()) {
					pos = 0;
				}
			}
		};

		// Four close walls and one more distant, distinct echo.
		std::array<Reflection, 5> walls;
		std::array<Reflection, 2> room;
		float                     gain = 0, room_gain = 0;
		const float               attack, release, damping;

		static std::int16_t limit(float sample) {
			return static_cast<std::int16_t>(std::clamp(sample, -32768.f, 32767.f));
		}

	public:
		explicit CaveReverb(unsigned rate)
				: attack(1.f / (.10f * rate)), release(1.f / (.65f * rate)),
				  damping(1.f - std::exp(-2.f * 3.141593f * 4500.f / rate)) {
			// Small interiors have short, asymmetric reflections and no far echo.
			room[0].line.resize(std::max(1, int(rate * .013f)));
			room[1].line.resize(std::max(1, int(rate * .023f)));
			constexpr float delays[] = {.0437f, .0613f, .0831f, .1117f, .163f};
			for (std::size_t i = 0; i < walls.size(); ++i) {
				walls[i].line.resize(std::max(1, int(rate * delays[i])));
			}
		}

		bool active() const {
			return gain > 0 || room_gain > 0;
		}

		void clear() {
			gain = room_gain = 0;
			for (auto& wall : walls) {
				wall.clear();
			}
			for (auto& wall : room) {
				wall.clear();
			}
		}

		// Add the world channels to the dry music. The input may be mono
		// or interleaved stereo. Keep the direct sound clear for speech.
		void mix(std::int16_t* output, const std::int16_t* world, std::size_t frames, int channels, bool inside,
				 bool indoors = false) {
			const bool had_cave = gain > 0;
			const bool had_room = room_gain > 0;
			for (std::size_t i = 0; i < frames; ++i, output += channels, world += channels) {
				const float l = world[0], r = world[channels - 1];
				float left = 0, right = 0;
				if (indoors || room_gain > 0) {
					room_gain = indoors ? std::min(1.f, room_gain + attack) : std::max(0.f, room_gain - 4 * release);
					const float a = room[0].read(damping), b = room[1].read(damping);
					const float in = indoors ? .5f * (l + r) : 0.f;
					room[0].write(in + .24f * b);
					room[1].write(in + .22f * a);
					left  = room_gain * (.17f * a + .055f * b);
					right = room_gain * (.065f * a + .15f * b);
				}
				if (inside || gain > 0) {
					gain          = inside ? std::min(1.f, gain + attack) : std::max(0.f, gain - release);
					const float a = walls[0].read(damping), b = walls[1].read(damping);
					const float c = walls[2].read(damping), d = walls[3].read(damping);
					const float echo = walls[4].read(damping);
					// Normalized Hadamard feedback with 0.70 amplitude retention.
					// Stop feeding the room at the exit while its echoes fade.
					const float in = inside ? (l + r) * .5f : 0.f;
					walls[0].write(in + .35f * (a + b + c + d));
					walls[1].write(in + .35f * (a - b + c - d));
					walls[2].write(in + .35f * (a + b - c - d));
					walls[3].write(in + .35f * (a - b - c + d));
					walls[4].write(in + .36f * echo);
					left  += gain * (.21f * a + .055f * b + .15f * c - .10f * d + .27f * echo);
					right += gain * (.055f * a + .20f * b - .095f * c + .16f * d + .30f * echo);
				}
				const float dry = 1.f - .08f * gain - .035f * room_gain;
				if (channels == 2) {
					output[0] = limit(output[0] + dry * l + left);
					output[1] = limit(output[1] + dry * r + right);
				} else {
					output[0] = limit(output[0] + dry * l + .5f * (left + right));
				}
			}
			if (had_cave && gain == 0) {
				for (auto& wall : walls) {
					wall.clear();
				}
			}
			if (had_room && room_gain == 0) {
				for (auto& wall : room) {
					wall.clear();
				}
			}
		}
	};
}    // namespace Pentagram

#endif
