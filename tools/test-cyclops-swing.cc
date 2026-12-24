// SPDX-License-Identifier: GPL-2.0-or-later
// Run with c++ -std=c++17 tools/test-cyclops-swing.cc -o /tmp/test-swing && /tmp/test-swing
#undef NDEBUG
#include <cassert>

#include "../creature-motion.h"
#include "../cyclops-swing.h"

using namespace relit::swing;

// Synthetic markers keep this independent of the installed games.
static void check_cycle(bool front) {
	Sources       keys;
	constexpr int foot = 65 * size + 57;
	for (int i = 0; i < 4; ++i) {
		keys[i].fill(clear);
		keys[i][foot]           = 100;
		keys[i][24 * size + 32] = 110 + i;
	}
	constexpr int source[] = {0, 2, 3, 3, 0};
	for (int segment = 0; segment < 4; ++segment) {
		for (int mode : {1, 2}) {
			assert(render(keys, front, segment, 0, mode) == keys[source[segment]]);
			assert(render(keys, front, segment, steps, mode) == keys[source[segment + 1]]);
			assert(render(keys, front, 0, steps / 2, mode) == keys[1]);
		}
		int differences = 0;
		for (int step = 0; step < steps; ++step) {
			assert(render(keys, front, segment, step, 0) == keys[source[segment]]);
			const Pixels subtle    = render(keys, front, segment, step, 1);
			const Pixels cinematic = render(keys, front, segment, step, 2);
			differences += subtle != cinematic;
			for (const Pixels* pose : {&subtle, &cinematic}) {
				assert((*pose)[foot] == 100);
				for (int n = 0; n < size; ++n) {
					assert((*pose)[n] == clear && (*pose)[size * (size - 1) + n] == clear);
					assert((*pose)[n * size] == clear && (*pose)[n * size + size - 1] == clear);
				}
				Pixels mirror = *pose;
				reflect(mirror);
				assert(mirror[57 * size + 65] == 100);
				reflect(mirror);
				assert(mirror == *pose);
			}
		}
		if (segment == 2) {
			assert(!differences);    // No smear while the palms are pressed together.
			assert(render(keys, front, segment, steps / 4, 1) != keys[3]);
		} else if (segment == 1 || segment == 3) {
			assert(differences > 0);
		}
	}
}

// Paint one stripe across the left forearm in the contact frame.
// Its colour must affect the rotating arm but not the opposite one.
static void check_paint() {
	Sources keys;
	for (auto& key : keys) {
		key.fill(clear);
	}
	const Pose   pose     = sample(true, 1, .7f);
	const Pixels plain    = arm(keys, true, pose, 0);
	const Pixels opposite = arm(keys, true, pose, 1);
	for (int y = 47; y <= 51; ++y) {
		for (int x = 23; x <= 31; ++x) {
			keys[3][y * size + x] = 178;
		}
	}
	const Pixels lit = arm(keys, true, pose, 0);
	assert(arm(keys, true, pose, 1) == opposite);
	int changed = 0;
	for (int i = 0; i < size * size; ++i) {
		assert((plain[i] == clear) == (lit[i] == clear));
		if (plain[i] != lit[i]) {
			assert(skin(lit[i]) && lit[i] < plain[i]);
			++changed;
		}
	}
	assert(changed >= 10);
}

// The rig may bend the knees and move the head independently, but must
// preserve the foot contacts and the spacing of pixels inside the eye.
static void check_body(bool front) {
	const Body  action = effort(front, 1, .75f, 1);
	const auto  rig    = skeleton(front, action);
	const Point a = rig.weighted_offset({19, 33}), b = rig.weighted_offset({51, 33});
	assert(std::abs(a.y - b.y) > 1.f);
	assert(std::abs(rig.offset({55, 51}).x) > .5f);
	const Point eye  = rig.offset(rig.pin);
	const Point brow = rig.offset(rig.pin + Point{2, -2});
	assert(eye.x == brow.x && eye.y == brow.y);
	for (int local = 0; local < 4; ++local) {
		const int bottom = local == 0 ? 60 : 56;
		Pixels    source;
		source.fill(clear);
		source[25 * size + 25] = 179;
		source[32 * size + 48] = 181;
		for (int j = bottom * size; j < size * size; ++j) {
			source[j] = j % 200;
		}
		assert(rest(source, front, local, 0) == source);
		assert(rest(source, front, local, breaths / 2) != source);
		for (int i = 0; i < rest_steps; ++i) {
			auto pose = rest(source, front, local, i);
			assert(std::equal(source.begin() + bottom * size, source.end(), pose.begin() + bottom * size));
		}
		assert(rest_index(local, 0, false) == -1);
		assert(rest_index(local, 0, true) == cycle_steps + local * rest_steps + breaths);
		assert(rest_index(local, 150, true) == -1);
		assert(rest_index(local, 300 + 140 * breaths, false) == -1);
		if (local == 0 || local == 3) {
			assert(rest_index(local, 440, false) == cycle_steps + local * rest_steps + 1);
		} else {
			assert(rest_index(local, 440, false) == -1);
		}
	}
}

// A moving elbow may leave an enclosed gap. Keep real openings between
// the limbs, including narrow gaps connected to the outside of the sprite.
static void check_edges() {
	namespace gait = relit::gait;
	Pixels frame;
	frame.fill(clear);
	constexpr int mid = 40 * size + 40;
	for (int y = -8; y <= 8; ++y) {
		for (int x = -8; x <= 8; ++x) {
			frame[mid + y * size + x] = 184;
		}
	}
	for (int x = -8; x < -2; ++x) {
		frame[mid + x] = clear;
	}
	for (int x = 0; x < 5; ++x) {
		frame[mid + 4 * size + x] = clear;
	}
	const Pixels open = frame;
	for (int hole : {0, 1, size, size + 1}) {
		frame[mid + hole] = clear;
	}
	gait::seal_cracks(frame);
	assert(frame == open);
	frame[mid]     = clear;
	frame[mid - 1] = 0;
	gait::seal_cracks(frame);
	assert(frame[mid] == 0);

	// Partial movement of a highlight must reach the intermediate
	// palette shade. The pinned foot must not move or change colour.
	Pixels src;
	src.fill(clear);
	src[mid]             = 180;
	src[mid - 1]         = 188;
	src[mid + 22 * size] = 113;
	const auto shifted   = deform(src, skeleton(true, {0, .5f, 0, 0, 0, 0}));
	assert(shifted[mid] > 180 && shifted[mid] < 188);
	assert(shifted[mid + 22 * size] == 113);
	assert(gait::contours(frame, src, 0) == frame);
	assert(gait::contours(frame, src, 1) == src);
}

// Deliberately misalign two silhouettes and paint their belts with
// opposite ends of the cloth ramp. Neither should switch all at once.
static void check_passing_pose() {
	namespace gait = relit::gait;
	gait::Art art{};
	for (auto& key : art.keys) {
		key.fill(clear);
	}
	for (int i : {1, 2}) {
		for (int y = 20; y <= 60; y++) {
			for (int x = 20; x <= 40 + i * 8; x++) {
				art.keys[i][y * size + x] = i == 1 ? 109 : 116;
			}
		}
	}
	art.prepare();
	const auto& pins = gait::front_keys[1];
	int         edge = 48, shade = 109;
	for (int i = 0; i <= gait::samples; i++) {
		const auto frame = gait::warp(art, 1, 2, {pins, pins, pins}, float(i) / gait::samples);
		const auto row   = frame.begin() + 40 * size;
		const int  next  = int(std::find(row + 25, row + size, clear) - row) - 1;
		assert(next >= edge && next <= edge + 1);
		assert(std::abs(shade - row[30]) <= 1);
		edge  = next;
		shade = row[30];
	}
	assert(edge == 56 && shade == 116);
	// Fractional motion over a flat colour must not pulse its brightness.
	for (int c : {0, 15, 109, 115, 178, 190, 191}) {
		gait::Paint paint;
		for (int i = 0; i < 8; i++) {
			paint.add(c, .125f);
		}
		assert(paint.finish() == c);
	}
}

static void check_travel() {
	namespace gait      = relit::gait;
	const auto distance = [](relit::rig::Point a, relit::rig::Point b) {
		return std::hypot(a.x - b.x, a.y - b.y);
	};
	// Distinct paint on four source poses and their two views. A blank
	// sprite must stay blank, with no synthetic skin or lighting added.
	gait::Art front{}, rear{};
	auto&     art  = front.keys;
	auto&     back = rear.keys;
	for (auto& key : art) {
		key.fill(clear);
	}
	front.prepare();
	assert(gait::draw(front, front, gait::walk(2, .25f)) == art[0]);
	back = art;
	for (int frame = 0; frame < 4; ++frame) {
		for (int y = 19; y < 67; y++) {
			for (int x = 17; x < 63; x++) {
				const int j    = y * size + x;
				art[frame][j]  = 178 + (x * 3 + y * 5 + frame) % 14;
				back[frame][j] = 178 + (x * 5 + y * 3 + frame) % 14;
			}
		}
	}
	front.prepare();
	rear.prepare();
	for (int direction = 0; direction < 8; direction++) {
		const auto   forward = gait::forward(direction);
		gait::Motion walk(direction);

		for (int i = 0; i < 48; i++) {
			const auto pose    = gait::walk(direction, i / 48.f);
			const int  support = i < 24 ? 0 : 1;
			const auto foot    = pose.feet[support];
			const auto planted = gait::step(direction, support * .5f, support);
			assert(distance(foot.ground + forward * (i % 24 * .5f), planted.ground) < .001f);
			assert(foot.lift < .001f);
			auto frame = gait::draw(front, rear, pose);
			if (direction % 2 == 0 && i % 24 == 0) {
				const bool  mirror = direction == 2 || direction == 6;
				const auto& keys   = direction == 2 || direction == 4 ? art : back;
				auto        source = keys[(i == 0) != mirror ? 1 : 2];
				if (mirror) {
					reflect(source);
				}
				assert(frame == source);
			}
			assert(std::any_of(frame.begin(), frame.end(), [](auto c) {
				return skin(c);
			}));
			for (int n = 0; n < size; n++) {
				assert(frame[n] == clear && frame[size * (size - 1) + n] == clear);
				assert(frame[n * size] == clear && frame[n * size + size - 1] == clear);
			}

			walk.advance(forward * .5f, direction, 10.f);
			assert(walk.active());
		}
		assert(std::abs(walk.phase - .25f) < .001f);
		const int sample = walk.cache_index();
		assert(sample == direction * gait::samples + gait::samples / 4);
		const auto at_boundary = walk.pose;
		walk.advance({}, direction, 32);
		assert(walk.cache_index() == sample);
		assert(walk.pose.rest == at_boundary.rest && walk.pose.swing == at_boundary.swing);
		walk.advance({}, direction, 68.f);
		assert(walk.cache_index() == -1);
		assert(walk.active());
		walk.advance({}, direction, 120.f);
		assert(!walk.active());
		// Different rendering rates and a change of pace must cover
		// the same distance at the same point in the stride.
		gait::Motion slow(direction), fast(direction);
		for (int j = 0; j < 20; ++j) {
			slow.advance(forward * .5f, direction, 25);
			if (j % 2) {
				fast.advance(forward, direction, 15);
			}
		}
		assert(std::abs(slow.phase - fast.phase) < .001f);
		assert(distance(slow.pose.feet[1].ground, fast.pose.feet[1].ground) < .001f);
		const auto locked = slow.pose.feet[1].ground;
		const auto corner = gait::forward(direction + 1);
		slow.advance(corner, direction + 1, 15);
		assert(distance(slow.pose.feet[1].ground + corner, locked) < .001f);
		for (int angle : {-4, -2, -1, 1, 2, 4}) {
			gait::Motion pivot(direction);
			const float  target = (direction + angle + 8) % 8;
			for (int tick = 0; tick < 45; tick++) {
				const auto prior = pivot.pose;
				pivot.advance({}, target, 10);
				const auto& pose = pivot.pose;
				if (!tick) {
					assert(pivot.cache_index() == -1);
					assert(std::abs(pose.head - pose.hips) > std::abs(pose.shoulders - pose.hips));
					assert(std::abs(pose.shoulders - pose.hips) > 0);
				}
				assert(distance(pose.feet[0].ground, pose.feet[1].ground) > 7);
				// Samples wholly within a transfer retain one support foot.
				if (pose.feet[0].lift * prior.feet[0].lift > .01f) {
					assert(distance(pose.feet[1].ground, prior.feet[1].ground) < .001f);
				}
				if (pose.feet[1].lift * prior.feet[1].lift > .01f) {
					assert(distance(pose.feet[0].ground, prior.feet[0].ground) < .001f);
				}
			}
			assert(std::abs(pivot.direction - target) < .001f);
			pivot.advance({}, target, 190);
			assert(!pivot.active());
			assert(pivot.cache_index() == -1);
		}
	}
}

static void check_creature_motion() {
	using namespace relit::creature;
	// A turn without world displacement keeps the painted stance.
	for (int angle : {1, 2, -2, 4}) {
		relit::gait::Motion pivot(0);
		for (int i = 0; i < 60; ++i) {
			pivot.advance({}, float(angle), 11, false);
			assert(pivot.pose.rest == 1.f);
			assert(pivot.cache_index() == -1);
		}
		assert(!pivot.active());
		pivot.advance({.25f, 0}, float(angle), 16, false);
		assert(pivot.active() && pivot.pose.rest < 1);
		for (int i = 0; i < 30; ++i) {
			pivot.advance({}, float(angle), 10, false);
		}
		assert(!pivot.active() && pivot.pose.rest == 1.f);
	}
	// Scanning across the margin must never reverse the sampling
	// direction and draw a second copy of a tail or a hoof.
	for (const float angle : {-.8f, -.15f, 0.f, .15f, .8f}) {
		Turn turn;
		turn.centre = {42, 48};
		turn.cs     = std::cos(angle);
		turn.sn     = std::sin(angle);
		for (int k = 1; k < size - 1; ++k) {
			auto sample = [&](float x, float y) {
				return turn.rotate(turn.inverse({x, y}));
			};
			assert(sample(k, 40).x > sample(k - 1, 40).x);
			assert(sample(40, k).y > sample(40, k - 1).y);
		}
	}
	// A bent tail should pass through the centre as a single stroke.
	Pixels a, b;
	a.fill(clear);
	b.fill(clear);
	for (int row = 0; row < 14; ++row) {
		const int offset    = (37 - row) * size + 50;
		a[offset - row / 2] = 10;
		b[offset + row / 2] = 10;
	}
	const Tail left(Key(a), 492, 11), right(Key(b), 492, 12);
	for (int row = 4; row < 14; ++row) {
		Point d{}, arc{};
		left.guide(right, .5f, {50, float(37 - row)}, d, arc);
		assert(std::abs(d.x - 2 * (row / 2)) < .001f && d.y == 0);
	}
	// The separate tail must travel to the same arc from both source
	// poses as the rat settles into its standing pose.
	const Tail standing(Key(a), 492, 10);
	assert(standing.root && left.root && right.root);
	Turn settle;
	settle.first = &left;
	settle.last  = &right;
	settle.rest  = &standing;
	settle.phase = 1;
	for (int k = 0; k <= 16; ++k) {
		const float t = k / 16.f;
		const Point point{55 - 10 * t, 27};
		settle.amount = t;
		assert(std::abs(settle.align(point).x - 55) < .001f);
		settle.amount = t - 1;
		assert(std::abs(settle.align(point).x - 45) < .001f);
	}

	// A rigid piece that translates as a unit should keep its shape,
	// including positions between the pins.
	Turn aligned;
	aligned.influence = 1;
	for (const Point p : {
				 Point{30, 45},
                 Point{48, 36},
                 Point{52, 48}
    }) {
		aligned.pins[aligned.count++] = {
				p, {5, -3}
        };
	}
	for (int y = 30; y < 60; ++y) {
		const Point delta = aligned.move({40, float(y)}, {});
		assert(std::abs(delta.x - 5) < .001f && std::abs(delta.y + 3) < .001f);
	}
	for (int shape : {502, 500, 727, 504, 460, 511, 865}) {
		const auto* rig = pivot_for(shape);
		assert(rig);
		for (int i = 0; i < Pivot::capacity; ++i) {
			assert(bool(rig->north[i].x) == bool(rig->south[i].x));
			for (auto p : {rig->north[i], rig->south[i]}) {
				assert(p.x >= 0 && p.x < size && p.y >= 0 && p.y < size);
			}
		}
	}

	// One planted foot must not consume the pixels of a shrinking tail.
	// Keep the two outlines attached to the same solid central patch.
	std::array<uint8_t, 768> rgb{};
	Art                      spider(profile(865, false), rgb.data());
	a.fill(clear);
	b.fill(clear);
	for (int y = 32; y < 48; ++y) {
		for (int x = 32; x < 48; ++x) {
			a[y * size + x] = b[y * size + x] = 10;
		}
	}
	for (int i = 0; i < 8; ++i) {
		a[(32 + i) * size + 31] = 10;
		b[48 * size + 40 + i]   = 10;
	}
	for (int i = 0; i <= 8; ++i) {
		const auto pose = spider.join(a, b, i / 8.f, {40, 40});
		int        tail = 0, foot = 0;
		for (int j = 0; j < 8; ++j) {
			tail += pose[(32 + j) * size + 31] != clear;
			foot += pose[48 * size + 40 + j] != clear;
		}
		assert(tail == 8 - i && foot == i);
	}

	// The long reach is reserved for a substantial part of a dragon.
	// Bridge at the root of the claw and discard an isolated stray pixel.
	a.fill(clear);
	for (int x = 20; x < 36; ++x) {
		a[40 * size + x] = 10;
	}
	for (int y = 30; y <= 37; ++y) {
		a[y * size + 42] = 10;
	}
	a[30 * size + 25] = 10;
	b                 = a;
	reconnect(b);
	assert(b[37 * size + 42] == clear);
	reconnect(a, true);
	assert(a[30 * size + 42] == 10 && a[30 * size + 25] == clear);
	assert(a[37 * size + 41] == 10 && a[30 * size + 41] == clear);

	// Mirrored quarter turns keep a rigid centre on round bodies and
	// rotate dragon heads independently of the ribs and tail.
	for (int shape : {865, 511, 504, 460}) {
		Art art(profile(shape, shape == 460), rgb.data());
		for (int face : {2, 6}) {
			Art::View from{}, to{};
			from.mirror = true;
			from.idle = to.idle = face == 2 ? 10 : 0;
			art.bind_pivot(from, to, face, .5f, 1.f);
			const Turn& turn = from.turn;
			assert(turn.count == to.turn.count && turn.count > 0);
			assert(turn.count <= int(std::size(turn.pins)));
			if (shape == 511 || shape == 865) {
				assert(turn.rigid_core && turn.count == 14);
				const auto& pin   = turn.pins[0];
				const auto  delta = turn.move(pin.target + Point{2, 1}, {});
				assert(std::abs(delta.x - pin.shift.x) < .001f);
				assert(std::abs(delta.y - pin.shift.y) < .001f);
			} else {
				assert(turn.nod == to.turn.nod && turn.nod > 0);
				assert(turn.expansion > 0 && turn.expansion < 1);
				assert(turn.muzzle.x == to.turn.muzzle.y && turn.muzzle.y == to.turn.muzzle.x);
			}
		}
	}

	// A joint cut must retain all original ink on at least one layer.
	for (int shape : {460, 502, 504, 514, 523, 727, 302, 449, 754}) {
		for (int key = 0; key < 20; ++key) {
			auto j = joint(shape, key);
			if (!j.right) {
				continue;
			}
			assert(j.left >= 0 && j.top >= 0 && j.right < size && j.bottom < size);
			Pixels p;
			p.fill(10);
			const Layer layer(p, j, shape == 754 ? forepaw(key) : Joint{});
			for (int i = 0; i < size * size; ++i) {
				assert(layer.body.pix[i] == 10 || layer.part.pix[i] == 10 || (layer.paw && layer.paw->pix[i] == 10));
			}
		}
	}
}

static void check_hind_walk() {
	using namespace relit;
	using namespace relit::creature;
	const float stride = profile(502, false).stride;
	assert(stride == profile(502, true).stride);
	// The rear hoof leads the forehoof on the same side by a quarter
	// cycle. Check contact velocity, including across the loop boundary.
	constexpr int n = gait::samples;
	for (int i = 0; i < n; ++i) {
		const float t = float(i) / n;
		int         contacts = 0;
		for (int j = 0; j < 4; ++j) {
			const auto at = [&](float phase) { return Hind::step(phase, stride, j % 2, j >= 2); };
			const auto a = at(t), b = at(float((i + 1) % n) / n);
			if (a.lift == 0) {
				++contacts;
				if (b.lift == 0) {
					assert(std::abs(a.ground.x - b.ground.x - stride / n) < .001f);
				}
			}
			// Limit both the rush through mid-swing and the kick at
			// takeoff and landing, including the wrap to the next step.
			const auto c = at(float((i + 2) % n) / n);
			assert(std::abs(a.ground.x - b.ground.x) < .63f);
			assert(std::abs(a.lift - b.lift) < .17f);
			assert(std::abs(a.ground.x - 2 * b.ground.x + c.ground.x) < .08f);
			if (i == j * n / 4) {
				assert(a.lift == 0 && a.ground.x > 0);
				const float peak = at(t + .76f).lift;
				assert(peak > 2.f && peak < 2.5f);
				assert(at(t + .54f).lift > 0 && at(t + .5f).lift == 0);
			}
		}
		assert(contacts >= 2 && contacts <= 3);
	}

	// The rig is sampled sparsely. A bend must not pop loose between
	// samples, even at toe-off or as the last frame wraps to the first.
	for (bool front : {false, true}) {
		auto length = [](rig::Point p) {
			return std::hypot(p.x, p.y);
		};
		for (int i = 0; i < n; ++i) {
			const float t        = float(i) / n;
			const auto  a        = Hind::sample_leg(t, front, false);
			const auto  b        = Hind::sample_leg(float((i + 1) % n) / n, front, false);
			const auto  opposite = Hind::sample_leg(t + .5f, front, true);
			for (auto joint : {&Hind::Leg::socket, &Hind::Leg::elbow, &Hind::Leg::knee, &Hind::Leg::heel}) {
				assert(length(a.*joint - opposite.*joint) < .001f);
				assert(length(a.*joint - b.*joint) < .6f);
			}
			const auto       foot = Hind::step(t, stride, front, false);
			const rig::Point toe{(front ? 13.1f : -7.9f) + foot.ground.x, foot.lift};
			assert(std::abs(length(a.elbow - a.socket) - (front ? 5.28f : 7.87f)) < .05f);
			assert(std::abs(length(a.knee - a.elbow) - (front ? 7.f : 8.06f)) < .15f);
			assert(std::abs(length(toe + a.heel - a.knee) - (front ? 4.85f : 5.44f)) < .2f);
		}
	}

	// The distance clock and projected stride must cancel even for
	// travel along the short axis of the orthographic view.
	for (int d = 0; d < 8; ++d) {
		const auto f = gait::forward(d);
		const float factor = Hind::stride_scale(f);
		assert(std::abs(factor - (d % 2 ? .82f : 1.f)) < .001f);
		const auto start = Hind::step(0, stride * factor, false, false);
		const auto next = Hind::step(1 / (stride * factor), stride * factor, false, false);
		assert(std::abs(start.ground.x - next.ground.x - 1) < .001f);
	}

	// Synthetic standing legs with blank bounding keys. Opposite travel
	// through mid-stride must produce different poses even at equal swing.
	std::array<uint8_t, 768> rgb{};
	rgb[11 * 3] = 192;
	rgb[12 * 3 + 1] = 192;
	Art                      art(profile(502, false), rgb.data());
	Pixels                   still, blank;
	blank.fill(clear);
	still = blank;
	for (int x = 33; x <= 62; ++x) {
		for (int y = 35; y <= 64; ++y) {
			if (y < 51 || (x >= 36 && x <= 40) || x >= 56) {
				still[x * size + y] = 10;
			}
		}
	}
	for (int k : {0, 10}) {
		// Different small markings on each of the two painted coats.
		auto key = still;
		for (int x = 52; x <= 66; ++x) {
			for (int y = 26; y <= 39; ++y) {
				if (x <= 57 || (y >= 29 && y <= 33)) {
					key[(k ? x : 96 - x) * size + y] = 10;
				}
			}
		}
		for (int x = 46; x <= 50; ++x) {
			for (int y = 37; y <= 41; ++y) {
				key[x * size + y] = k ? 12 : 11;
			}
		}
		art.add(k, key);
		art.add(k + 1, blank);
		art.add(k + 2, blank);
	}
	for (int d = 0; d < 8; ++d) {
		// The same projection must survive the transition to idle.
		auto rest = art.idle(d, 0, 0);
		if (d == 2 || d == 6) {
			reflect(rest);
		}
		assert(rest == art.walk(gait::Motion(d).pose));
		if (d % 2 == 0) {
			auto original = art.keys[art.key(d, 0)]->pix;
			if (d == 2 || d == 6) {
				reflect(original);
			}
			assert(rest == original);
		}
		const auto first = art.walk(gait::walk(d, .25f));
		const auto last  = art.walk(gait::walk(d, .75f));
		assert(first != last);
		assert(std::count_if(first.begin(), first.end(), [](auto ink) { return ink != clear; }) > 300);
		assert(art.walk(gait::walk(d, 0)) == art.walk(gait::walk(d, 1)));
		// A turn can approach the same heading from either side of
		// the wrap. Both views must agree, even during braking.
		for (float rest : {0.f, .75f, 1.f}) {
			for (float offset : {-.25f, 0.f, .25f}) {
				auto a = gait::walk(d + offset, .25f);
				auto b = gait::walk(d + offset - 8, .25f);
				a.rest = b.rest = rest;
				assert(art.walk(a) == art.walk(b));
			}
		}
	}

	auto check_connected = [](const Pixels& pixels) {
		// The neck, torso and all four legs form one silhouette.
		// Check edge connectivity, even at the thinnest part of a shin.
		Pixels seen{};
		std::array<int, size * size> stack;
		int count = 0, pending = 0;
		auto visit = [&](int k) {
			if (pixels[k] != clear && !seen[k]) {
				stack[pending++] = k;
				seen[k] = 1;
			}
		};
		visit(44 * size + 48);
		assert(pending == 1);
		while (pending) {
			const int k = stack[--pending];
			++count;
			assert(k > size && k < size * (size - 1) && k % size != 0 && k % size != size - 1);
			for (int offset : {-size, -1, 1, size}) {
				visit(k + offset);
			}
		}
		assert(count == std::count_if(pixels.begin(), pixels.end(), [](auto v) { return v != clear; }));
	};

	// Cross the painted stance at both ends of a stride. A thin leg
	// must stay connected by an edge even while turning into a stop.
	for (int d = 0; d < 8; ++d) {
		for (int turn : {-1, 0, 1}) {
			gait::Motion walk(d);
			for (int i = 0; i < 36; ++i) {
				const int goal = i < 12 ? d : (d + turn + 8) % 8;
				walk.advance(gait::forward(goal) * (i < 16 ? .6f : 0.f), goal, 1000.f / 60, false);
				check_connected(art.walk(walk.pose));
			}
		}
	}

	// The engine transposes the painted profiles on the north/south
	// axis. Check in profile space so feet and markings must turn too.
	for (int d = 0; d < 8; ++d) {
		const bool diagonal = d % 2;
		const bool end_on = d == 0 || d == 4;
		for (int i = 0; i < n; ++i) {
			auto pixels = art.walk(gait::walk(d, float(i) / n));
			if (end_on) {
				reflect(pixels);
			}
			if (!diagonal) {
				assert(pixels[39 * size + 48] == (d == 2 || d == 4 ? 12 : 11));
			}
			int left = size, right = 0, top = size, bottom = 0;
			for (int k = 0; k < size * size; ++k) {
				if (pixels[k] != clear) {
					left = std::min(left, k % size);
					right = std::max(right, k % size);
					top = std::min(top, k / size);
					bottom = std::max(bottom, k / size);
				}
			}
			const int width = right - left + 1;
			assert(top > 0 && bottom < size - 1 && left > 0 && right < size - 1);
			assert(bottom - top >= 34 && bottom >= 59);
			assert(width >= (diagonal ? 24 : 30) && width <= 48);
			// A planted hoof must reach the ground under each end.
			for (int x : {24, 48}) {
				int ground = 0;
				for (int y = 50; y <= bottom; ++y) {
					const auto first = pixels.begin() + y * size + x;
					if (std::any_of(first, first + 24, [](auto v) { return v != clear; })) {
						ground = y;
					}
				}
				assert(ground >= 54 && ground <= 76);
			}
			check_connected(pixels);
			// Foreshortening must preserve the depth of the rib cage.
			for (int x : {45, 48, 51}) {
				int depth = 0;
				for (int y = 33; y <= 53; ++y) {
					depth += pixels[y * size + x] != clear;
				}
				assert(depth >= 11);
			}
		}
	}
	// Probe both sides of each handoff, including a stationary pivot.
	for (int d = 0; d < 8; ++d) {
		for (float rest : {0.f, .75f, 1.f}) {
			auto a = gait::walk(d - .001f, .375f);
			auto b = gait::walk(d + .001f, .375f);
			a.rest = b.rest = rest;
			const auto before = art.walk(a), after = art.walk(b);
			int changed = 0;
			for (int i = 0; i < size * size; ++i) {
				changed += (before[i] == clear) != (after[i] == clear);
			}
			assert(changed < 20);
		}
	}

	// Deceleration and a stationary turn retain the last gait phase.
	gait::Motion motion(6);
	motion.advance({-3, 0}, 6, 100, false);
	const float phase = motion.phase;
	assert(motion.pose.cycle == phase && phase != .25f);
	for (int i = 0; i < 10; ++i) {
		motion.advance({}, i < 5 ? 6 : 4, 16, false);
		assert(motion.pose.cycle == phase);
	}
}

static void check_creatures() {
	check_hind_walk();
	check_creature_motion();
	using namespace relit::creature;
	assert(profile(504, false) && !profile(504, true));    // Dragon vs ice raft.
	assert(profile(861, false) && !profile(861, true));    // Troll vs elemental.
	assert(profile(460, true) && !profile(460, false));
	assert(profile(302, true) && !profile(302, false));
	assert(!profile(501, false) && !profile(501, true));    // Dedicated rig.
	assert(!profile(721, false) && !profile(721, true));
	for (bool si : {false, true}) {
		int n = 0;
		for (int i = 0; i < 1024; ++i) {
			const auto p = profile(i, si);
			if (p) {
				++n;
				assert(p.stride > 0 && p.lift > 0);
				assert(p.shape == i);
				const auto& model = guides(i);
				assert(model.face_radius > 0 && model.clearance >= 0);
				for (const auto* facing : {model.north, model.south}) {
					for (int slot = 0; slot < (i == 970 ? 3 : 7); ++slot) {
						const auto& row = facing[slot];
						assert(row.joint[0].x > 0 && row.joint[1].x > 0);
						for (auto point : row.joint) {
							assert(point.x >= 0 && point.x < size && point.y >= 0 && point.y < size);
						}
					}
				}
			}
		}
		assert(n == (si ? 26 : 20));
	}
	std::array<uint8_t, 768> palette{};
	std::fill_n(palette.data() + 10 * 3, 3, 200);
	auto art = std::make_unique<Art>(profile(537, false), palette.data());
	for (int i = 0; i < 20; ++i) {
		if (i % 10 == 3) {
			continue;
		}
		Pixels p;
		p.fill(clear);
		for (int y = 42; y <= 61; ++y) {
			for (int x = 44; x <= 55; ++x) {
				p[y * size + x + (i % 3) * 3] = x == 44 || x == 55 ? 0 : 10;
			}
		}
		art->add(i, p);
	}
	assert(art->key(4, 3) == 10 && art->key(6, 3) == 0);
	for (int d = 0; d < 8; ++d) {
		for (int i = 0; i < 32; ++i) {
			auto pixels = art->walk(relit::gait::walk(d, i / 32.f));
			assert(std::count(pixels.begin(), pixels.end(), 10) > 80);
			for (int k = 0; k < size * size; ++k) {
				if (pixels[k] != clear) {
					assert(pixels[k] == 10 || pixels[k] == 0);
					assert(k % size > 0 && k % size < size - 1 && k / size > 0 && k / size < size - 1);
				}
			}
			if (!(d % 2) && i % 16 == 0) {
				const bool mirror = d == 2 || d == 6;
				if (mirror) {
					reflect(pixels);
				}
				assert(pixels == art->keys[art->key(d, 1 + ((i == 16) != mirror))]->pix);
			}
		}
	}
	// Mid-turn pixels on opposite sides tie. Keep the area of one
	// silhouette even if both source outlines are only a pixel thick.
	Pixels left, right;
	left.fill(clear);
	right.fill(clear);
	for (int y = 40; y < 60; ++y) {
		for (int x = 44; x < 54; ++x) {
			left[size * y + x] = right[size * y + x + 1] = 10;
		}
	}
	for (int i = 1; i < 16; ++i) {
		auto overlap = art->join(left, right, i / 16.f);
		assert(std::count(overlap.begin(), overlap.end(), 10) == 200);
	}
	// The two views of a turn must meet at the painted cardinal,
	// including the wrap at north. Retracing a turn is deterministic.
	for (int angle = 0; angle < 8; angle += 2) {
		relit::gait::Motion pivot(angle);
		pivot.stance();
		auto still  = art->walk(pivot.pose);
		auto native = art->keys[art->key(angle, 0)]->pix;
		if (angle == 2 || angle == 6) {
			reflect(native);
		}
		assert(still == native);
		pivot.pose.direction = angle + .67f;
		const auto partial   = art->walk(pivot.pose);
		assert(std::count(partial.begin(), partial.end(), 10) > 80);
		pivot.pose.direction = angle + 2;
		art->walk(pivot.pose);
		pivot.pose.direction = angle + .67f;
		assert(art->walk(pivot.pose) == partial);
	}
	assert(art->attack(0, 0, 8, 0, 2) == art->keys[0]->pix);
	assert(art->attack(4, 8, 9, 16, 2) == art->keys[19]->pix);
	assert(art->idle(4, 0, 0) == art->keys[10]->pix);
	assert(attack_index({16, 24, 25}, 1, 16, 200, 100) == attack_base + 8 * steps + 8);
	assert(attack_index({3, 5, 6}, 2, 5, 200, 100) == attack_base + 56 * steps + 8);
	assert(attack_index({51}, 0, 57, 200, 100) == attack_base + 93 * steps + 8);
	assert(attack_index({0, 8, 9}, 3, 9, 200, 50) == -1);
	assert(attack_index({3, 5, 9}, 1, 3, 200, 50) == -1);
	assert(attack_index({3, 5, 6}, 1, 3, 200, -1) == -1);
	assert(attack_index({3, 22}, 1, 3, 200, 100) == -1);
	Pixels line;
	line.fill(clear);
	for (int x = 30; x < 55; ++x) {
		line[35 * size + x] = 0;
	}
	line[35 * size + 47] = clear;
	line[13 * size + 13] = 10;
	reconnect(line);
	assert(line[35 * size + 47] == 0 && line[13 * size + 13] == clear);
}

int main() {
	check_edges();
	check_creatures();
	check_passing_pose();
	check_travel();
	check_body(true);
	check_body(false);
	check_paint();
	// All four attack lists from Actor::get_attack_frames and the
	// separately scheduled return. Time remaining freezes on pause.
	for (int direction : {0, 16, 32, 48}) {
		for (std::vector<signed char> frames : {
					 std::vector<signed char>{3, 6},
                      {3, 4, 6},
                      {3, 5, 6},
                      {3, 4, 5, 6}
        }) {
			for (auto& f : frames) {
				f += direction;
			}
			int previous = -1;
			for (size_t i = 1; i < frames.size(); ++i) {
				for (int delay = 201; delay >= 0; --delay) {
					const int pose = pose_index(frames, i, frames[i - 1], 200, delay);
					assert(pose >= 0 && pose < 2 * steps && (pose == previous || pose == previous + 1));
					previous = pose;
				}
			}
			assert(previous == 2 * steps - 1);
			assert(pose_index(frames, frames.size(), frames.back(), 200, 200) == 2 * steps);
			assert(pose_index(frames, frames.size(), frames.back(), 200, 150) == 2 * steps + steps / 4);
			assert(pose_index(frames, frames.size(), frames.back(), 200, 0) == 3 * steps - 1);
			assert(pose_index({frames.front()}, 0, frames.back(), 200, 0) == cycle_steps - 1);
			assert(pose_index({frames.front()}, 0, frames.back(), 200, 100) == 3 * steps + steps / 2);
		}
	}
	assert(pose_index({3, 5, 4, 6}, 1, 3, 200, 50) == -1);
	assert(pose_index({3, 22}, 1, 3, 200, 50) == -1);
	assert(pose_index({3, 6}, 1, 3, 200, -1) == -1);
	assert(pose_index({3, 6}, 1, 3, 0, 0) == -1);
	check_cycle(true);
	check_cycle(false);
}
