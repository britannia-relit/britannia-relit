// SPDX-License-Identifier: GPL-2.0-or-later
// Draw the cyclops between the game's facing and step frames. Ground
// coordinates are in native pixels. One unit of lift projects up and left.
#pragma once

#include "cyclops-swing.h"

namespace relit::gait {
	using rig::Point;

	constexpr float pi = 3.14159265f, stride = 24.f;
	constexpr int   samples = 96;    // One sample per quarter pixel of ground travel.

	inline Point forward(float direction) {
		const float a = direction * pi / 4;
		return {std::sin(a), -std::cos(a)};
	}

	inline Point side(Point f) {
		return {f.y, -f.x};
	}

	inline float ease(float x) {
		x = std::clamp(x, 0.f, 1.f);
		return x * x * (3 - 2 * x);
	}

	struct Foot {
		Point ground;
		float lift;
	};

	struct Pose {
		float hips, shoulders, head;
		float swing, load, lean;
		Foot  feet[2];
		float rest = 0, direction = 0, cycle = 0;
	};

	// In stance a foot travels backwards exactly one pixel per pixel of
	// travel. From toe-off to heel strike it clears the floor in an arc.
	inline Foot step(float direction, float phase, int index) {
		const Point f     = forward(direction);
		const float t     = std::fmod(phase + index * .5f, 1.f);
		const float air   = std::max(0.f, 2 * t - 1);
		const float lift  = std::sin(pi * air);
		const float along = stride * (.25f - t + ease(air));
		return {side(f) * (index ? 6.f : -6.f) + f * along, 4.7f * lift * lift};
	}

	inline Pose walk(float direction, float phase) {
		const float beat = std::cos(2 * pi * phase);
		const float load = std::cos(4 * pi * phase - .62f);
		return {
				direction - .12f * beat,
				direction + .18f * beat,
				direction,
				beat,
				load,
				-1.55f * std::sin(2 * pi * phase),
				{step(direction, phase, 0), step(direction, phase, 1)},
				0,
				direction,
				phase
        };
	}

	// One clock per visible actor. Driven by displacement in the world,
	// independent of camera movement, repaint count and combat scheduling.
	struct Motion {
		float                  direction, target, rest = 1;
		float                  phase = .25f, still = 1000, elapsed = 0, angle = 0, duration = 0;
		constexpr static float grace = 48;
		Pose                   pose{};
		Foot                   planted[2]{};

		explicit Motion(float facing) : direction(facing), target(facing) {
			stance();
		}

		void stance() {
			const auto r = side(forward(direction));
			pose         = {
                    direction, direction, direction, 0, 0, 0, {{r * -6, 0}, {r * 6, 0}},
                          1, direction, phase
            };
		}

		bool active() const {
			return duration > 0 || still < 220;
		}

		// Only share steady strides. A corner correction, takeoff or stop
		// carries actor-specific motion and has to be drawn live.
		int cache_index() const {
			if (duration > 0 || still >= grace || rest > 0 || direction != std::round(direction)) {
				return -1;
			}
			for (int i : {0, 1}) {
				const Foot expected = step(direction, phase, i);
				const auto error    = pose.feet[i].ground - expected.ground;
				if (std::abs(error.x) + std::abs(error.y) + std::abs(pose.feet[i].lift - expected.lift) > .02f) {
					return -1;
				}
			}
			const int facing = (int(direction) % 8 + 8) % 8;
			return facing * samples + int(std::round(phase * samples)) % samples;
		}

		// During a pivot the outside foot steps round first. The other
		// remains exactly where it landed until the weight has shifted.
		void advance(Point delta, float goal, float ms, bool step_in_place = true) {
			const float dist   = std::hypot(delta.x, delta.y);
			const bool  moving = dist > .001f;
			if (std::abs(std::remainder(goal - target, 8.f)) > .001f || (!moving && still == 0 && duration > 0)) {
				target   = goal;
				angle    = std::remainder(goal - direction, 8.f);
				duration = 70 + 90 * std::abs(angle);
				elapsed  = 0;
				for (int i : {0, 1}) {
					planted[i] = pose.feet[i];
				}
			}
			const bool pivot = duration > 0;
			// A tile can finish a frame or two before the next step arrives.
			// Hold its exact pose during that interval instead of dipping
			// towards standing and springing back at every tile boundary.
			if (!moving && !pivot && still < grace) {
				const float held = std::min(ms, grace - still);
				still += held;
				ms -= held;
				if (ms == 0) {
					return;
				}
			}
			float lead = 0, transfer = 0;
			if (pivot) {
				elapsed += ms;
				const float u = std::min(1.f, elapsed / duration);
				// Spread the change of view across more of a pivot.
				const float turn = step_in_place ? ease(u) : .65f * u + .35f * ease(u);
				direction        = target - angle * (1 - turn);
				lead             = angle * (ease(u * 1.65f) - turn);
				transfer         = std::sin((std::abs(angle) > 2.5f ? 3 : 2) * pi * u) * (angle < 0 ? -1 : 1);
			}
			if (moving) {
				still            = 0;
				const float prev = phase;
				phase            = std::fmod(phase + dist / stride, 1.f);
				Pose next        = walk(direction, phase);
				// Carry the planted foot around a corner in world space.
				// Release the correction progressively on the upswing.
				for (int i : {0, 1}) {
					const float a = std::fmod(prev + .5f * i, 1.f), b = std::fmod(phase + .5f * i, 1.f);
					next.feet[i].lift = std::min(next.feet[i].lift, pose.feet[i].lift + ms * .05f);
					if (b < a || dist >= stride * .5f) {
						continue;
					}
					const Point error      = pose.feet[i].ground - step(direction, prev, i).ground;
					const float release    = std::max(0.f, 2 * b - 1);
					const Point correction = b < .5f ? pose.feet[i].ground - delta - next.feet[i].ground
													 : error * ((1 - release) / std::min(1.f, 2 - 2 * a));
					const float length     = std::hypot(correction.x, correction.y);
					next.feet[i].ground    = next.feet[i].ground + correction * (length > 4 ? 4 / length : 1);
				}
				pose = next;
			} else if (pivot) {
				stance();
				const float u = std::min(1.f, elapsed / duration);
				// Split a reversal into three weight transfers so the feet
				// never have to exchange places through each other.
				const bool reverse = std::abs(angle) > 2.5f;
				for (int i : {0, 1}) {
					const bool  first    = i == int(angle > 0);
					const float progress = u * (reverse ? 3 : 2);
					const float t        = std::clamp(progress - (first ? 0 : 1), 0.f, 1.f);
					const float last     = first && reverse ? std::max(0.f, progress - 2) : 0;
					const float turn     = first && reverse ? .5f * (ease(t) + ease(last)) : ease(t);
					const float arc      = std::max(0.f, std::sin(pi * (t + last)));
					const float scale    = i ? 6.f : -6.f;
					const Point start    = side(forward(target - angle)) * scale;
					const Point ground   = side(forward(target - angle * (1 - turn))) * scale;
					pose.feet[i]
							= {ground + (planted[i].ground - start) * (1 - ease(t)), planted[i].lift * (1 - ease(t)) + 4 * arc};
				}
				pose.lean  = transfer * 1.4f;
				pose.load  = .6f * std::cos(4 * pi * u);
				pose.swing = -.35f * transfer;
				still      = 100;
			} else if (still < 220) {
				const float weight = std::min(1.f, ms / (220 - still));
				const Pose  last   = pose;
				stance();
				for (int i : {0, 1}) {
					pose.feet[i].ground = last.feet[i].ground * (1 - weight) + pose.feet[i].ground * weight;
					pose.feet[i].lift   = last.feet[i].lift * std::max(0.f, 1 - ms / 80);
				}
				still += ms;
				pose.hips += std::remainder(last.hips - direction, 8.f) * (1 - weight);
				pose.shoulders += std::remainder(last.shoulders - direction, 8.f) * (1 - weight);
				pose.swing = last.swing * (1 - weight);
				pose.lean  = last.lean * (1 - weight);
				pose.load  = last.load * (1 - weight) + weight * .8f * std::sin(pi * std::min(1.f, still / 220));
			}
			// Meet the original standing or guard pose at either end.
			// Only the cyclops has a planted-foot pivot rig. A stationary
			// turn on the other shapes rotates the stance, without briefly
			// entering a passing stride as the direction changes.
			const bool resting = !moving && (!step_in_place || !pivot || elapsed >= duration * .75f);
			rest               = std::clamp(rest + (resting ? ms / (220 - grace) : -ms / 95), 0.f, 1.f);
			pose.rest          = ease(rest);
			if (!step_in_place) {
				// A short acceleration and braking ramp with a constant rate
				// across the middle of the change in silhouette.
				const float u        = std::min(rest, 1 - rest);
				const float distance = (u < .2f ? 2.5f * u * u : u - .1f) / .8f;
				pose.rest            = rest < .5f ? distance : 1 - distance;
			}
			pose.direction = direction;
			pose.head      = direction + lead;
			pose.shoulders += lead * .52f;
			if (elapsed >= duration) {
				duration = 0;
			}
		}
	};

	// Standing, left and right step, ready. The samples are taken from the
	// installed game. The control points only describe correspondences.
	using Keys = std::array<Pixels, 4>;

	enum Pin {
		Crown,
		Eye,
		Chin,
		Back,
		Chest,
		Shoulder,
		Outside,
		Elbow,
		Wrist,
		Hand,
		FarShoulder,
		FarElbow,
		FarHand,
		Belt,
		Hip,
		KneeL,
		AnkleL,
		ToeL,
		KneeR,
		AnkleR,
		ToeR,
		Count
	};

	using Landmarks = std::array<Point, Count>;
	constexpr Landmarks front_keys[]
			= {{{{23, 28}, {23, 38}, {25, 44}, {39, 31}, {39, 43}, {49, 38}, {54, 43}, {56, 47}, {54, 53}, {54, 57}, {16, 39},
				 {24, 48}, {25, 56}, {40, 52}, {49, 53}, {42, 57}, {49, 62}, {50, 66}, {57, 56}, {62, 61}, {62, 66}}},
			   {{{23, 24}, {23, 34}, {25, 40}, {39, 27}, {39, 39}, {49, 33}, {53, 38}, {56, 41}, {54, 46}, {54, 49}, {16, 35},
				 {24, 44}, {25, 53}, {40, 48}, {49, 49}, {42, 54}, {48, 61}, {48, 66}, {56, 50}, {62, 53}, {62, 57}}},
			   {{{24, 22}, {24, 32}, {26, 38}, {40, 25}, {41, 37}, {52, 33}, {54, 39}, {56, 44}, {55, 51}, {55, 56}, {19, 32},
				 {28, 41}, {28, 48}, {42, 46}, {50, 47}, {45, 50}, {52, 54}, {53, 59}, {57, 54}, {62, 61}, {62, 66}}},
			   {{{24, 22}, {24, 32}, {26, 38}, {40, 25}, {41, 37}, {52, 33}, {54, 39}, {56, 44}, {55, 51}, {55, 56}, {19, 32},
				 {22, 40}, {22, 47}, {42, 46}, {50, 47}, {45, 50}, {52, 54}, {53, 59}, {57, 54}, {62, 61}, {62, 66}}}};
	constexpr Landmarks back_keys[]
			= {{{{25, 23}, {27, 28}, {30, 32}, {38, 34}, {38, 39}, {51, 38}, {54, 42}, {58, 46}, {61, 44}, {65, 41}, {22, 39},
				 {21, 44}, {24, 48}, {42, 52}, {50, 52}, {46, 57}, {49, 61}, {52, 66}, {58, 53}, {62, 60}, {65, 66}}},
			   {{{24, 19}, {26, 24}, {29, 28}, {37, 30}, {37, 35}, {49, 32}, {53, 36}, {58, 38}, {61, 36}, {64, 31}, {22, 34},
				 {21, 40}, {24, 45}, {42, 48}, {50, 48}, {45, 55}, {49, 61}, {52, 66}, {57, 47}, {62, 51}, {65, 55}}},
			   {{{27, 20}, {29, 25}, {32, 29}, {39, 31}, {39, 36}, {52, 36}, {54, 41}, {58, 44}, {62, 42}, {65, 39}, {24, 35},
				 {23, 40}, {26, 44}, {42, 49}, {50, 49}, {47, 53}, {50, 57}, {52, 61}, {58, 53}, {62, 60}, {65, 66}}},
			   {{{24, 19}, {26, 24}, {29, 28}, {37, 30}, {37, 35}, {49, 32}, {53, 36}, {58, 38}, {61, 36}, {64, 31}, {22, 34},
				 {21, 40}, {24, 45}, {42, 48}, {50, 48}, {45, 55}, {49, 61}, {52, 66}, {57, 47}, {62, 51}, {65, 55}}}};

	inline Point flip(Point p, bool mirrored) {
		return mirrored ? Point{p.y, p.x} : p;
	}

	// Inverse deformation field. Evaluate the pins on a coarse grid and
	// interpolate displacement, never a prefiltered copy of the painting.
	struct Warp {
		const Landmarks &a, &b;
		const Landmarks& target;

		struct Pair {
			Point first, second;

			Pair operator+(Pair p) const {
				return {first + p.first, second + p.second};
			}

			Pair operator*(float f) const {
				return {first * f, second * f};
			}
		};

		Pair at(Point p) const {
			Pair  sum{};
			float total = 0;
			for (int k = 0; k < Count; k++) {
				const Point v = target[k] - p;
				const float d = v.x * v.x + v.y * v.y + (k >= AnkleL ? 17 : 28);
				const float w = 1 / (d * d);
				sum.first     = sum.first + (a[k] - target[k]) * w;
				sum.second    = sum.second + (b[k] - target[k]) * w;
				total += w;
			}
			const auto field = sum * (1 / total);
			// Translate the face as a unit. Fade into the neck and shoulders.
			const Point h    = p - target[Eye];
			const float lock = 1 - ease((h.x * h.x + h.y * h.y - 30) / 85);
			const Pair  head = {a[Eye] - target[Eye], b[Eye] - target[Eye]};
			return field * (1 - lock) + head * lock;
		}
	};

	// Source contours are invariant for a loaded shape archive.
	struct Art {
		Keys                 keys;
		std::array<Field, 4> fields;

		void prepare() {
			for (int i = 0; i < 4; i++) {
				distance_field(keys[i], fields[i]);
			}
		}
	};

	inline float sample(Paint& paint, const Art& src, int key, Point p, float w) {
		if (w == 0) {
			return 0;
		}
		if (p.x < 0 || p.y < 0 || p.x >= size - 1 || p.y >= size - 1) {
			return -96 * w;
		}
		const int   x = int(p.x), y = int(p.y), n = x + size * y;
		const float u = p.x - x, v = p.y - y;
		const float weights[] = {w * (1 - u) * (1 - v), w * u * (1 - v), w * (1 - u) * v, w * u * v};
		const int   taps[]    = {n, n + 1, n + size, n + size + 1};
		float       dist      = 0;
		for (int j = 0; j < 4; j++) {
			const int index = taps[j];
			dist += weights[j] * src.fields[key][index];
			paint.add(src.keys[key][index], weights[j]);
		}
		return dist;
	}

	inline Pixels warp(const Art& art, int first, int second, const Warp& map, float t) {
		Pixels pixels;
		pixels.fill(clear);
		constexpr int                                        grid = 3;
		std::array<Warp::Pair, (size + grid - 1) / grid + 1> top{}, bottom{};
		for (int y = 0; y < size; y += grid) {
			if (y) {
				top = bottom;
			}
			for (int x = 0; x < int(top.size()); x++) {
				if (!y) {
					top[x] = map.at({float(x * grid), 0});
				}
				bottom[x] = map.at({float(x * grid), float(y + grid)});
			}
			for (int j = 0; j < grid && y + j < size; j++) {
				const float v    = float(j) / grid;
				auto        left = top[0] * (1 - v) + bottom[0] * v;
				for (int x = 0; x < size; x += grid) {
					const auto right = top[x / grid + 1] * (1 - v) + bottom[x / grid + 1] * v;
					for (int i = 0; i < grid && x + i < size; i++) {
						const float u = float(i) / grid;
						const auto  d = left * (1 - u) + right * u;
						const Point p{float(x + i), float(y + j)};
						Paint       paint;
						const float da = sample(paint, art, first, p + d.first, 1 - t);
						const float db = sample(paint, art, second, p + d.second, t);
						// Move each edge according to its signed distance. With
						// a coverage threshold the entire trailing leg changed
						// sides on the same frame at mid-stride.
						if (da + db >= 0) {
							auto c = paint.finish();
							if (da + db < 1.55f && paint.outline > .16f * paint.weight && paint.weight > 0 && c >= 186) {
								c = 0;
							}
							pixels[(y + j) * size + x + i] = c;
						}
					}
					left = right;
				}
			}
		}
		return pixels;
	}

	struct View {
		const Art&       art;
		const Landmarks* pins;
		int              idle;
		float            t;
		bool             mirror;
		Landmarks        target;
	};

	inline View view(const Art& south, const Art& north, const Pose& pose, bool guard, int face) {
		const float direction = pose.direction;

		const bool front = face == 2 || face == 4;
		// Reflection swaps the supporting foot as well as the screen axes.
		const bool  mirror = face == 2 || face == 6;
		const auto& pins   = front ? front_keys : back_keys;
		const auto& art    = front ? south : north;
		const float sign   = mirror ? -1.f : 1.f;
		const float amount = (1 - sign * pose.swing) * .5f;

		const int   idle = guard ? 3 : 0;
		Landmarks   target{};
		const Point f = forward(direction), r = side(f);
		const Point base = forward(face);
		const Point gaze = flip(forward(face + std::clamp(std::remainder(pose.head - face, 8.f), -1.f, 1.f)) - base, mirror);
		const Point yaw  = flip(f - base, mirror);

		const float passage = pose.lean * pose.lean / (1.55f * 1.55f);
		const Point lead    = flip(forward(pose.shoulders) - forward(pose.hips + .30f * pose.swing), mirror);
		const float rebound = passage * (.54f - .10f * pose.load);
		const Point bob     = flip(r * pose.lean, mirror) * .51f - Point{1, 1} * (rebound);
		for (int k = 0; k < Count; k++) {
			const Point a = pins[1][k], b = pins[2][k];
			const Point walkPose = a + (b - a) * amount;
			target[k]            = walkPose + (pins[idle][k] - walkPose) * pose.rest;
			if (k <= Chin) {
				target[k] = target[k] + gaze * 1.7f + bob * .33f;
			} else if (k <= Chest) {
				target[k] = target[k] + yaw * 1.25f + bob + lead * .65f;
			} else if (k <= FarHand) {
				const float reach = (k == FarHand || k == Hand || k == Wrist) ? 4.f : 1.75f;
				target[k]         = target[k] + yaw * (reach * .38f) + bob * .85f + lead * 1.1f;
			} else if (k <= Hip) {
				target[k] = target[k] + bob * .37f;
			} else {
				const bool  right   = k >= KneeR;
				const int   foot    = int((right == front) != mirror);
				const Point nominal = side(base) * (foot ? 6.f : -6.f) + base * ((foot ? -1.f : 1.f) * pose.swing * stride * .25f);
				Point       offset  = flip(pose.feet[foot].ground - nominal, mirror);
				// The original art already includes the stride. Apply only
				// the residual movement, limited at crossed ankles.
				const float length = std::hypot(offset.x, offset.y);
				if (length > 2.65f) {
					offset = offset * (2.65f / length);
				}
				const bool knee = k == KneeL || k == KneeR;
				offset          = offset - Point{1, 1} * (pose.feet[foot].lift * (knee ? .85f : .26f));
				if (knee) {
					offset = offset + yaw;
				}
				target[k] = target[k] + offset * (knee ? .54f : .85f);
			}
		}
		return {art, pins, idle, amount, mirror, target};
	}

	// Corresponding screen-side features when a sprite is reflected.
	constexpr Pin across[Count] = {Crown, Eye,  Chin, Back, Chest, FarShoulder, FarElbow, FarElbow, FarHand, FarHand, Shoulder,
								   Elbow, Hand, Belt, Hip,  KneeR, AnkleR,      ToeR,     KneeL,    AnkleL,  ToeL};

	// Only the interpolated silhouette can split at an occlusion.
	// Drop isolated flecks without changing the source keys.
	inline void clean_edges(Pixels& out) {
		constexpr int neighbours[] = {-1, 1, -size, size, -size - 1, -size + 1, size - 1, size + 1};
		for (int k = size + 1; k < size * (size - 1) - 1; k++) {
			if (out[k] == clear || (out[k - 1] != clear && out[k + 1] != clear)) {
				continue;
			}
			int group[5] = {k}, count = 1;
			for (int i = 0; i < count && count < 5; i++) {
				for (int offset : neighbours) {
					const int p = group[i] + offset;
					if (p < 0 || p >= size * size || out[p] == clear) {
						continue;
					}
					if (p < k) {
						count = 5;
						break;
					}
					if (std::find(group, group + count, p) == group + count) {
						group[count++] = p;
						if (count == 5) {
							break;
						}
					}
				}
			}
			if (count < 5) {
				for (int i = 0; i < count; i++) {
					out[group[i]] = clear;
				}
			}
		}
	}

	inline Pixels draw(const Art& south, const Art& north, const Pose& pose, bool guard = false) {
		const int   sector    = int(std::floor(pose.direction * .5f));
		const int   face      = (sector % 4 + 4) % 4 * 2;
		const float angle     = pose.direction * .5f - sector;
		auto        a         = view(south, north, pose, guard, face);
		auto        b         = view(south, north, pose, guard, (face + 2) % 8);
		auto        draw_view = [&](const View& v, const View& next, float t) {
            Landmarks target = v.target;
            for (int k = 0; k < Count; k++) {
                const Point dest   = flip(next.target[across[k]], true);
                const auto  d      = dest - target[k];
                const float length = std::hypot(d.x, d.y);
                const float limit  = k >= KneeL ? 3.f : (k <= Chin ? 5.f : 11.f);
                target[k]          = target[k] + d * (t * (length > limit ? limit / length : 1));
            }
            auto out = warp(v.art, 1, 2, {v.pins[1], v.pins[2], target}, v.t);
            if (pose.rest > 0) {
                const auto& pins    = v.pins[v.idle];
                const auto  stopped = warp(v.art, v.idle, v.idle, {pins, pins, target}, 0);
                out                 = pose.rest == 1 ? stopped : contours(out, stopped, pose.rest);
            }
            if (v.mirror) {
                swing::reflect(out);
            }
            return out;
		};
		// Keep the native facing through the diagonal as Game_object::rotate
		// does. Bring the outlines together before exchanging the two views.
		const float t    = ease(2 * angle - 1);
		const auto  left = [&]() {
            return draw_view(a, b, ease(angle) * .64f);
		};
		const auto right = [&]() {
			return draw_view(b, a, ease(1 - angle) * .95f);
		};
		auto out = t == 0 ? left() : t == 1 ? right() : contours(left(), right(), t);
		if (angle != 0 || (a.t > 0 && a.t < 1) || (pose.rest > 0 && pose.rest < 1)) {
			clean_edges(out);
			seal_cracks(out);
		}
		return out;
	}
}    // namespace relit::gait
