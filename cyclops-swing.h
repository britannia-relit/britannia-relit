// SPDX-License-Identifier: GPL-2.0-or-later
// Render-time rig for shape 501. No art is stored here. Coordinates are in the
// unreflected sprite plane, with the original shape origin at (68,68).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "cyclops-pixels.h"
#include "sprite-rig.h"

namespace relit::swing {
	constexpr int steps       = 16;
	constexpr int cycle_steps = 4 * steps;
	constexpr int key_pose[]  = {0, steps / 2, steps, 2 * steps};
	using Sources             = std::array<Pixels, 4>;    // Guard, opening, spread, contact.

	// The weapon selects a subsequence of ready, raise, reach, strike
	// (frames 3 to 6). Follow the queued pair even if it skips a key.
	inline int pose_index(const std::vector<signed char>& frames, std::size_t next, int frame, int speed, long remaining) {
		if (speed <= 0 || remaining < 0 || frames.empty()) {
			return -1;
		}
		const int ready = (frame & 48) + 3;
		if (frames.front() != ready) {
			return -1;
		}
		const int elapsed = speed - int(std::min<long>(remaining, speed));
		auto      between = [=](int start, int end) {
            return start + int(std::min<int64_t>(end - start - 1, int64_t(elapsed) * (end - start) / speed));
		};
		// After contact, combat queues a delayed return to guard.
		if (!next && frames.size() == 1 && frame == ready + 3) {
			return between(3 * steps, cycle_steps);
		}
		if (!next || next > frames.size() || frames[next - 1] != frame || frames.back() != ready + 3) {
			return -1;
		}
		for (std::size_t i = 1; i < frames.size(); ++i) {
			if (frames[i] <= frames[i - 1]) {
				return -1;
			}
		}
		// Hold the palms together for the original strike tick.
		if (next == frames.size()) {
			return between(2 * steps, 3 * steps);
		}
		return between(key_pose[frame - ready], key_pose[frames[next] - ready]);
	}

	using rig::Point;
	using Skeleton = rig::Skeleton<7>;

	// The seven rows control the skull, neck, shoulder girdle, spine,
	// belt, knees and ankles. The ankles pin the planted feet to the floor.
	struct Body {
		float lift, lean, twist, bend, nod, cloth;
	};

	inline Skeleton skeleton(bool front, Body body, bool standing = false) {
		const auto [lift, lean, twist, bend, nod, cloth] = body;
		const float drop                                 = standing ? (front ? 6.f : 4.f) : 0.f;
		const Point pelvis{lean * .4f, bend * .8f};
		const Point chest{lean, lift};
		const Point head = chest + Point{-.5f * twist, nod};
		const Point near_knee{lean * .3f - 1.4f * bend, .5f * bend};
		const Point far_knee{lean * .25f + .85f * bend, .35f * bend};
		Skeleton    rig{
				   {{{(front ? 22.f : 16.f) + drop, 21, 41, head, chest + Point{.5f * twist, -.35f * twist}},
					 {(front ? 29.f : 25.f) + drop, 25, 48, head, chest + Point{twist, -.5f * twist}},
					 {33 + drop, 19, 51, chest + Point{-twist, .72f * twist}, chest + Point{twist, -.72f * twist}},
					 {40 + drop * .8f, 26, 50, chest + Point{-.6f * twist, .6f * nod}, chest * .65f + pelvis * .35f},
					 {46 + drop * .65f, 34, 52, pelvis + Point{cloth, .55f * cloth}, pelvis},
					 {51 + drop * .45f, front ? 44.f : 41.f, front ? 56.f : 55.f, front ? far_knee : near_knee,
                   front ? near_knee : far_knee},
					 {standing ? 60.f : 56.f, 48, 61, {0, 0}, {0, 0}}}}};
		rig.pin         = {front ? 24.f : 26.f, (front ? 32.f : 21.f) + drop};
		rig.translation = head;
		rig.radius      = front ? 6.6f : 5.2f;
		return rig;
	}

	// Negative load winds back over the rear leg, positive load drives
	// the hips forward. A delayed second pulse trails the belt and head.
	inline Body effort(bool front, int segment, float t, float lift) {
		const float s = std::sin(3.14159265f * t), wave = std::sin(6.2831853f * t);
		const float facing = front ? 1.f : -1.f;
		if (segment == 0) {
			return {lift - .8f * wave * wave, .9f * wave, .85f * wave, .5f * wave, .45f * wave, -.3f * wave};
		}
		if (segment == 1) {
			return {lift, 1.65f * wave, 1.75f * wave * facing, .6f * s - 1.05f * wave, -.85f * wave, .85f * s};
		}
		if (segment == 2) {
			const float punch = wave * (1 - t);
			return {2.35f * facing * punch, -2.1f * punch, -1.15f * facing * punch, 1.8f * punch, .95f * facing * s, -1.25f * s};
		}
		return {lift, .95f * s, -1.2f * wave * facing, -.85f * s, -.6f * wave, .85f * wave};
	}

	struct Pose {
		Point elbow[2], wrist[2];
		// Upper body offset relative to the hips, and palm rotation (0 open, 1 closed).
		float lift;
		float turn;
		Body  body{};
	};

	// Control points are joint locations in the original sprite plane. Let
	// the elbows lead into the attack, and the hands lag behind on recovery.
	inline Pose sample(bool front, int segment, float t) {
		// clang-format off
		static constexpr Pose south[] = {
			{{{21,39},{55,39}}, {{21,43},{54,43}}, 0, 0},
			{{{17,39},{59,38}}, {{17,45},{60,45}}, 0, 0},
			{{{15,38},{60,38}}, {{13,46},{63,46}}, 0, 0},
			{{{12,37},{63,37}}, {{10,45},{67,44}}, -1.15f, 0},
			{{{15,41},{61,41}}, {{14,50},{63,50}}, -.2f, .15f},
			{{{20,43},{54,43}}, {{22,54},{52,54}}, 1.3f, .75f},
			{{{24,44},{46,43}}, {{32,54},{39,54}}, 2, 1},
			{{{22,44},{49,44}}, {{29,54},{43,54}}, 2, 1},
			{{{19,42},{54,42}}, {{23,51},{50,51}}, 1, .65f},
			{{{18,40},{56,39}}, {{19,46},{55,46}}, -.4f, .15f},
			{{{21,39},{55,39}}, {{21,43},{54,43}}, 0, 0}
		};
		static constexpr Pose north[] = {
			{{{23,42},{55,38}}, {{24,38},{61,34}}, -1, 0},
			{{{18,41},{58,36}}, {{17,34},{64,32}}, 0, 0},
			{{{16,40},{59,36}}, {{13,33},{65,31}}, 0, 0},
			{{{14,38},{61,35}}, {{10,31},{67,30}}, 1.15f, 0},
			{{{12,31},{60,28}}, {{12,21},{64,20}}, 0, .15f},
			{{{16,26},{54,23}}, {{20,15},{51,14}}, -.75f, .75f},
			{{{20,23},{46,21}}, {{30,14},{39,13}}, -1, 1},
			{{{18,27},{51,24}}, {{24,16},{46,15}}, -1, 1},
			{{{15,34},{56,30}}, {{16,24},{55,21}}, 0, .65f},
			{{{17,40},{59,34}}, {{17,33},{62,29}}, .25f, .15f},
			{{{23,42},{55,38}}, {{24,38},{61,34}}, -1, 0}
		};
		// clang-format on
		const Pose* path  = (front ? south : north) + (segment == 0 ? 0 : segment == 1 ? 2 : 6);
		const int   count = segment == 0 ? 2 : 4;
		// Catmull-Rom interpolation keeps velocity continuous through each arc.
		const float u     = count * (segment == 1 ? t * (1.f + .4f * (1.f - t)) : t);
		const int   i     = std::min(int(u), count - 1);
		const auto& a     = path[std::max(0, i - 1)];
		const auto& b     = path[i];
		const auto& c     = path[i + 1];
		const auto& d     = path[std::min(count, i + 2)];
		auto        curve = [f = u - i](float p, float q, float r, float s) {
            return q + .5f * f * ((r - p) + f * (2 * p - 5 * q + 4 * r - s + f * (3 * (q - r) + s - p)));
		};
		auto track = [&](Point p, Point q, Point r, Point s) {
			return Point{curve(p.x, q.x, r.x, s.x), curve(p.y, q.y, r.y, s.y)};
		};
		Pose pose;
		for (int side : {0, 1}) {
			pose.elbow[side] = track(a.elbow[side], b.elbow[side], c.elbow[side], d.elbow[side]);
			pose.wrist[side] = track(a.wrist[side], b.wrist[side], c.wrist[side], d.wrist[side]);
		}
		pose.lift = curve(a.lift, b.lift, c.lift, d.lift);
		pose.turn = std::clamp(curve(a.turn, b.turn, c.turn, d.turn), 0.f, 1.f);
		pose.body = effort(front, segment, t, pose.lift);
		return pose;
	}

	// Map distance along and across a moving bone back into each of the
	// two painted arms. Only borrow skin, never a neighbouring outline,
	// clothing or background. Foreshortening changes length independently
	// of width, keeping the brushwork legible as the elbow comes forward.
	struct Bone {
		Point start;
		Point delta;
		float length;

		Bone(Point a, Point b) : start(a), delta{b.x - a.x, b.y - a.y}, length(std::max(.1f, std::hypot(delta.x, delta.y))) {}

		int texel(const Pixels& source, float t, float v) const {
			const int x = int(std::round(start.x + delta.x * t - delta.y * v / length));
			const int y = int(std::round(start.y + delta.y * t + delta.x * v / length));
			return source[y * size + x];
		}
	};

	inline void muscle(
			Pixels& dst, const Sources& src, const Bone& bone, const Bone& open, const Bone& closed, float radius, bool forearm,
			float turn, bool far_arm) {
		const auto a        = bone.start;
		const auto [dx, dy] = bone.delta;
		const float len     = bone.length;
		// A highlight moves across the arm as the surface turns towards
		// the upper left. Keep it in the game's indexed skin ramp so the
		// scene's lighting can still shade the completed sprite normally.
		const float across_light = (.65f * dy - .76f * dx) / len;
		const float axial_light  = (-.65f * dx - .76f * dy) / len;
		for (int y = int(a.y + std::min(0.f, dy)) - 5; y <= int(a.y + std::max(0.f, dy)) + 5; ++y) {
			for (int x = int(a.x + std::min(0.f, dx)) - 5; x <= int(a.x + std::max(0.f, dx)) + 5; ++x) {
				const float along  = ((x - a.x) * dx + (y - a.y) * dy) / len;
				const float t      = std::clamp(along / len, 0.f, 1.f);
				const float across = ((y - a.y) * dx - (x - a.x) * dy) / len;
				const float roll   = t - .42f;
				const float r      = radius * (forearm ? 1.f - .4f * t * t : 1.f - .85f * roll * roll);
				const float end    = along - len * t;
				if (across * across + end * end > r * r) {
					continue;
				}
				const float v     = across / r;
				const int   lo    = open.texel(src[2], t, across);
				const int   hi    = closed.texel(src[3], t, across);
				const float edge  = v * v + end * end / (r * r);
				const float base  = 180.5f + 6.f * edge + 10.f * roll * roll + (far_arm ? 1.f : 0.f);
				const float paint = (skin(lo) ? lo : base) * (1 - turn) + (skin(hi) ? hi : base) * turn;
				// Shade the curved surface using its radial normal and the
				// slope of the taper. In the end caps the normal faces out.
				const float nz      = std::sqrt(std::max(0.f, 1.f - edge));
				const float slope   = radius * (forearm ? .8f * t : 1.7f * roll) / len;
				const float axial   = end == 0 ? slope : end / r;
				const float normal  = (v * across_light + axial * axial_light) * .55f + .835f * nz;
				const float diffuse = normal / std::sqrt(1.f + axial * axial - edge + v * v);
				const float gleam   = std::max(0.f, (diffuse - .77f) * 4.35f - 6.f * roll * roll);
				const float tone    = .78f * paint + .22f * base + 1.55f * edge + 1.5f * (.65f - diffuse) - 1.75f * gleam;
				dst[y * size + x]   = std::clamp(int(std::round(tone)), 178, 191);
			}
		}
	}

	inline Pixels arm(const Sources& src, bool front, const Pose& pose, int which) {
		Pixels p;
		p.fill(clear);
		const Point anchor     = front ? (which ? Point{52, 34} : Point{19, 33}) : (which ? Point{49, 31} : Point{19, 34});
		const Point attachment = skeleton(front, pose.body).weighted_offset(anchor);
		const Point shoulder   = anchor + attachment;
		const Point elbow      = pose.elbow[which] + attachment * .72f + Point{0, .28f * pose.lift};
		const Point wrist      = pose.wrist[which] + attachment * .25f + Point{0, .75f * pose.lift};
		const Point upper_axis = elbow - shoulder, forearm_axis = wrist - elbow;
		const float dot     = upper_axis.x * forearm_axis.x + upper_axis.y * forearm_axis.y;
		const float lengths = std::hypot(upper_axis.x, upper_axis.y) * std::hypot(forearm_axis.x, forearm_axis.y);
		const float flex    = std::clamp(.5f - .5f * dot / std::max(1.f, lengths), 0.f, 1.f);
		const Pose  open = sample(front, 1, 0), closed = sample(front, 1, 1);
		const auto  upper = [&](const Pose& key) {
            return Bone({anchor.x, anchor.y + key.lift}, {key.elbow[which].x, key.elbow[which].y + key.lift});
		};
		const auto lower = [&](const Pose& key) {
			return Bone({key.elbow[which].x, key.elbow[which].y + key.lift}, {key.wrist[which].x, key.wrist[which].y + key.lift});
		};
		// The far forearm disappears behind the head in the north contact pose.
		const Bone hidden({47, 20}, {39, 12});
		muscle(p, src, {shoulder, elbow}, upper(open), upper(closed), 4.0f + .85f * flex, false, pose.turn, !which);
		muscle(p, src, {elbow, wrist}, lower(open), (!front && !which) ? hidden : lower(closed),
			   (front ? 3.6f : 3.2f) + .35f * flex, true, pose.turn, !which);

		// Use each hand's own fingers. Tilt the hand as the wrist turns,
		// changing to the edge of the palm near contact.
		const bool closing = pose.turn >= .5f;
		const int  ax      = closing ? (which ? 39 : (front ? 32 : 30)) : (which ? (front ? 63 : 65) : 13);
		const int  ay      = front ? (closing ? 56 : 46) : (closing ? (which ? 12 : 13) : (which ? 31 : 33));
		// A cupped palm retains the mass of the knuckles while the
		// fingertips rotate in. Sample across the hand about its wrist.
		const float bend = (which ? -1.f : 1.f) * .28f * (closing ? pose.turn - 1.f : pose.turn);
		const float cup  = 4.f * pose.turn * (1.f - pose.turn);
		for (int v = -1; v <= 8; ++v) {
			for (int u = -6; u <= 6; ++u) {
				const float width = 1.f + cup * (closing ? .33f : .06f) * std::max(0.f, 1.f - .055f * (v - 3) * (v - 3));
				const int   x = ax + int(std::round((u - bend * v) / width)), y = ay + (front ? v : -v);
				if (closing && (which ? x < 36 : x > 34)) {
					continue;
				}
				if (!closing && (which ? x < (front ? 60 : 62) : x > (front ? 18 : 15))) {
					continue;
				}
				if (!front && !closing && y < (which ? 25 : 27)) {
					continue;
				}
				const int c = src[closing ? 3 : 2][y * size + x];
				if (skin(c) || c == 14) {
					const int px = int(std::round(wrist.x)) + u;
					const int py = int(std::round(wrist.y)) + (front ? v : -v);
					// Preserve the bright knuckle ridge as the fingers curl.
					const float highlight = std::max(0.f, 1.f - .24f * (v - 2) * (v - 2) - .14f * (u + 1) * (u + 1));
					p[py * size + px]     = skin(c) ? std::max(178, c - int(std::round(1.7f * cup * highlight))) : c;
				}
			}
		}
		return p;
	}

	// Integrate three shutter samples only on moving arms. Keep the leading
	// edge solid, taper the swept silhouette and soften internal highlights.
	inline void expose(Pixels& dst, const Pixels& now, const Pixels& mid, const Pixels& past) {
		Pixels layer;
		layer.fill(clear);
		for (int i = 0; i < size * size; ++i) {
			const int a = now[i], b = mid[i], c = past[i];
			if (a == clear && b == clear) {
				continue;
			}
			if (a == clear) {
				if (skin(b) && skin(c)) {
					layer[i] = std::min(191, b + 3);
				}
			} else if (skin(a) && skin(b)) {
				layer[i] = (5 * a + 2 * b + (skin(c) ? c : a) + 4) / 8;
			} else {
				layer[i] = a;
			}
		}
		for (int i = size + 1; i < size * (size - 1) - 1; ++i) {
			if (layer[i] != clear) {
				dst[i] = layer[i];
			} else if (layer[i - 1] != clear || layer[i + 1] != clear || layer[i - size] != clear || layer[i + size] != clear) {
				dst[i] = 0;
			}
		}
	}

	// The engine reflects sprites about the diagonal through their origin.
	inline void reflect(Pixels& pixels) {
		for (int y = 0; y < size; ++y) {
			for (int x = 0; x < y; ++x) {
				std::swap(pixels[y * size + x], pixels[x * size + y]);
			}
		}
	}

	// Standing and combat-ready frames have different foot placements.
	// Use a quiet asymmetric breath and ease the shoulders down after a step.
	constexpr int breaths = 24, settle_steps = 6, rest_steps = breaths + settle_steps;
	constexpr int pose_count = cycle_steps + 4 * rest_steps;

	// An ordinary creature can use either hand's animation, including a
	// standing frame in place of a missing guard. Follow only the actor's
	// real queued attacks and the delayed one-frame recovery.
	constexpr int attack_base = pose_count;

	inline int attack_index(const std::vector<signed char>& frames, std::size_t next, int frame, int speed, long remaining) {
		if (speed <= 0 || remaining < 0 || frames.empty() || next > frames.size()) {
			return -1;
		}
		const int facing = frame & 48, from = frame & 15;
		const int guard = frames.front() - facing, strike = frames.back() - facing;
		if (guard != 0 && guard != 3) {
			return -1;
		}
		int to = guard;
		if (frames.size() == 1) {
			if (next || (from != 6 && from != 9)) {
				return -1;
			}
		} else {
			if (!next || next == frames.size() || frames[next - 1] != frame || (strike != 6 && strike != 9)) {
				return -1;
			}
			for (std::size_t i = 1; i < frames.size(); ++i) {
				if (frames[i] <= frames[i - 1] || frames[i] - facing < strike - 2) {
					return -1;
				}
			}
			to = frames[next] - facing;
		}
		const int elapsed = speed - int(std::min<long>(remaining, speed));
		return attack_base + (from * 10 + to) * steps + int(std::min<int64_t>(steps - 1, int64_t(elapsed) * steps / speed));
	}

	inline int rest_index(int local, uint32_t age, bool settling) {
		const int base = cycle_steps + local * rest_steps;
		if (settling && age < 150) {
			return base + breaths + int(age / 25);
		}
		if ((local != 0 && local != 3) || age < 300) {
			return -1;
		}
		const int phase = int((age - 300) / 140 % breaths);
		return phase ? base + phase : -1;
	}

	// Sample the original paint at fractional positions. Keep the outline
	// one pixel wide and copy stationary texels (especially feet) exactly.
	inline Pixels deform(const Pixels& source, const Skeleton& rig) {
		Pixels out;
		out.fill(clear);
		for (int y = 0; y < size; ++y) {
			for (int x = 0; x < size; ++x) {
				const Point p{float(x), float(y)};
				const Point q = p - rig.offset(p - rig.offset(p) * .5f);
				if (q.x < 0 || q.y < 0 || q.x > size - 1 || q.y > size - 1) {
					continue;
				}
				const int k = y * size + x;
				if (q.x == p.x && q.y == p.y) {
					out[k] = source[k];
					continue;
				}
				const int   i = std::min(int(q.x), size - 2), j = std::min(int(q.y), size - 2);
				const int   n = j * size + i;
				const float u = q.x - i, v = q.y - j;
				gait::Paint paint;
				paint.add(source[n], (1 - u) * (1 - v));
				paint.add(source[n + 1], u * (1 - v));
				paint.add(source[n + size], (1 - u) * v);
				paint.add(source[n + size + 1], u * v);
				if (paint.weight >= .5f) {
					out[k] = paint.finish();
				}
			}
		}
		return out;
	}

	inline Pixels rest(const Pixels& source, bool front, int local, int phase) {
		if (!phase) {
			return source;
		}
		constexpr float tau = 6.2831853f;
		Body            body{};
		if (phase < breaths) {
			const float f      = tau * phase / breaths;
			const float breath = (1 - std::cos(f + .32f * std::sin(f))) * .5f;
			const float lag    = (1 - std::cos(f - .55f)) * .5f;
			body = {-1.85f * breath, .6f * std::sin(f), .9f * breath, -.4f * lag, .8f * (breath - lag) + .32f * lag, .55f * lag};
		} else {
			const float t         = float(phase - breaths) / settle_steps;
			const float settle    = (1 - t) * (1 - t);
			const float direction = local == 0 ? -1.f : 1.f;
			body = {direction * 2.7f * settle, 1.2f * settle, -.65f * settle, direction * .95f * settle, .85f * settle, 0};
		}
		return deform(source, skeleton(front, body, local == 0));
	}

	// Carry the nearest drawing with the torso as the arms open or
	// close. Subtract its baked-in lift so it meets the exact key pose.
	inline void finish(Pixels& dst, const Pixels& key, bool front, Body body, float lift, int distance) {
		if (distance < 4) {
			body.lift -= lift;
			const auto  aligned = deform(key, skeleton(front, body));
			const float t       = distance * .25f;
			dst                 = gait::contours(aligned, dst, t);
		}
		gait::seal_cracks(dst);
	}

	inline Pixels render(const Sources& src, bool front, int segment, int step, int mode) {
		constexpr int endpoints[] = {0, 2, 3, 3, 0};
		if (!mode || step == 0) {
			return src[endpoints[segment]];
		}
		if (step == steps) {
			return src[endpoints[segment + 1]];
		}
		if (segment == 0 && step == steps / 2) {
			return src[1];
		}

		const float t = float(step) / steps;
		if (segment == 2) {
			// Compression and recoil happen inside the existing contact hold.
			return deform(src[3], skeleton(front, effort(front, segment, t, 0)));
		}
		const Pose pose = sample(front, segment, t);
		Pixels     out;
		out.fill(clear);
		auto limb = [&](int side) {
			// End the exposure at contact. Keep slow wind-up and recovery crisp.
			const float shutter = (mode == 2 ? .11f : .046f) * (segment == 1 ? 1.f : .65f);
			const Pose  last    = sample(front, segment, std::max(0.f, t - shutter));
			const float travel  = std::hypot(pose.wrist[side].x - last.wrist[side].x, pose.wrist[side].y - last.wrist[side].y);
			const float span    = std::min(t, shutter * std::min(1.f, (mode == 2 ? 4.f : 2.f) / std::max(.01f, travel)));
			if (travel < .6f) {
				const Pixels now = arm(src, front, pose, side);
				expose(out, now, now, now);
				return;
			}
			auto at = [&](float age) {
				return arm(src, front, sample(front, segment, t - age), side);
			};
			expose(out, arm(src, front, pose, side), at(span * .5f), at(span));
		};
		limb(0);
		if (!front) {
			limb(1);
		}
		// Build the body without the limbs so the planted legs and torso
		// can move independently of the wrists.
		Pixels core;
		core.fill(clear);
		for (int y = 14; y <= 69; ++y) {
			for (int x = 14; x <= 69; ++x) {
				const int k = y * size + x;
				if (front ? (y >= 41 && x >= 35 && (y >= 56 || x <= 59) && (y > 42 || x <= 55)) : (y >= 43 && x >= 33)) {
					if (src[2][k] != clear) {
						core[k] = src[2][k];
					}
				}
			}
		}
		for (int y = 14; y <= 46; ++y) {
			for (int x = 14; x <= 58; ++x) {
				const int k    = y * size + x;
				int       from = -1;
				if (front) {
					if (y <= 32 || (x >= 30 && x <= 55 && y <= 36)) {
						from = 0;
					}
					if (y >= 25 && y <= 44 && x >= 16 && x <= 53 && (x >= 20 || y <= 33) && (y < 38 || x >= 23)
						&& (y < 41 || x <= 49)) {
						from = 2;
					}
				} else {
					constexpr int left[]  = {19, 18, 16, 15, 14, 14, 14, 14, 14, 14, 15, 17, 19, 21, 24, 27, 32, 35};
					constexpr int right[] = {53, 54, 54, 54, 54, 53, 52, 51, 50, 50, 51, 52, 54, 54, 53, 51, 49, 47};
					if (y < 29 ? (x >= 19 && x <= 53) : (x >= left[y - 29] && x <= right[y - 29])) {
						from = 2;
					}
				}
				if (from >= 0 && src[from][k] != clear) {
					core[k] = src[from][k];
				}
			}
		}
		const auto rig  = skeleton(front, pose.body);
		const auto body = deform(core, rig);
		for (int i = 0; i < size * size; ++i) {
			if (body[i] != clear) {
				out[i] = body[i];
			}
		}
		if (front) {
			limb(1);
			// The near shoulder sits over the upper arm in the south view.
			const Point centre = Point{51, 32} + rig.weighted_offset({51, 32});
			for (int y = 25; y <= 40; ++y) {
				for (int x = 42; x <= 60; ++x) {
					const int i = y * size + x;
					if ((x - centre.x) * (x - centre.x) + (y - centre.y) * (y - centre.y) <= 28 && body[i] != clear) {
						out[i] = body[i];
					}
				}
			}
		}
		if (segment == 0 && std::abs(step - steps / 2) < steps / 4) {
			finish(out, src[1], front, pose.body, 0, std::abs(step - steps / 2));
		} else if (step < steps / 2) {
			finish(out, src[endpoints[segment]], front, pose.body, sample(front, segment, 0).lift, step);
		} else {
			finish(out, src[endpoints[segment + 1]], front, pose.body, sample(front, segment, 1).lift, steps - step);
		}
		return out;
	}
}    // namespace relit::swing
