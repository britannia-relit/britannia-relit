// SPDX-License-Identifier: GPL-2.0-or-later
// Pose interpolation for stock creatures. Coordinates are relative to the
// same hot spot as the original RLE. No sprite or palette data lives here.
#pragma once
#include <memory>

#include "creature-landmarks.h"
#include "cyclops-walk.h"

namespace relit::creature {
	using rig::Point;
	using swing::clear;
	using swing::origin;
	using swing::Pixels;
	using swing::size;

	enum class Body {
		None,
		Upright,
		Runner,
		Hoof,
		Crawler,
		Floating,
		Dragon
	};

	struct Profile {
		Body  body;
		float stride, lift, sway;
		int   shape = 0;

		explicit operator bool() const {
			return body != Body::None;
		}
	};

	// Distance per full gait in world pixels, then lift and lateral travel.
	// Shape numbers overlap scenery and unrelated NPCs between games.
	inline Profile settings(int shape, bool si) {
		using B = Body;
		switch (shape) {
		case 492:
			return {B::Crawler, 21, .24f, 1.35f};
		case 495:
			return {B::Runner, 13, .44f, .56f};
		case 496:
			return {B::Runner, 15, .58f, .52f};
		case 500:
			return {B::Hoof, 25, .66f, 1.05f};
		case 502:
			return {B::Hoof, 28, 1.24f, .72f};
		case 510:
			return {B::Runner, 15, .68f, .65f};
		case 511:
			return {B::Floating, 21, 1.22f, .87f};
		case 514:
			return {B::Upright, 18, .84f, .72f};
		case 523:
			return {B::Runner, 12, .37f, .55f};
		case 528:
			return {B::Upright, 17, .64f, .5f};
		case 533:
			return {B::Upright, 21, .94f, .84f};
		case 537:
			return {B::Runner, 18, .88f, .76f};
		case 706:
			return {B::Crawler, 17, .42f, .93f};
		case 865:
			return {B::Crawler, 14, .32f, .64f};
		case 970:
			return {B::Hoof, 15, .64f, .66f};
		}
		if (si) {
			switch (shape) {
			case 298:
				return {B::Upright, 11, .42f, .82f};
			case 302:
			case 449:
				return {B::Runner, 22, .86f, .91f};
			case 329:
				return {B::Runner, 16, .55f, .71f};
			case 460:
				return {B::Dragon, 29, 1.06f, .93f};
			case 478:
			case 494:
			case 691:
			case 725:
			case 744:
				return {B::Upright, 16, .76f, .58f};
			case 754:
				return {B::Runner, 20, .96f, .72f};
			}
		} else {
			switch (shape) {
			case 504:
				return {B::Dragon, 30, 1.1f, 1.05f};
			case 513:
				return {B::Upright, 12, .54f, .51f};
			case 519:
				return {B::Upright, 16, .46f, .64f};
			case 727:
				return {B::Hoof, 28, 1.18f, .89f};
			case 861:
				return {B::Upright, 21, .94f, .84f};
			}
		}
		return {};
	}

	inline Profile profile(int shape, bool si) {
		auto p  = settings(shape, si);
		p.shape = shape;
		return p;
	}

	// Work in the game's day palette, independent of tint, time and lighting.
	// The nearest-colour table is filled lazily and only contains the animal's
	// own pigments. Uniform marks (eyes, teeth, outlines) bypass quantization.
	struct Colour {
		float r = 0, g = 0, b = 0;

		Colour operator+(Colour c) const {
			return {r + c.r, g + c.g, b + c.b};
		}

		Colour operator-(Colour c) const {
			return {r - c.r, g - c.g, b - c.b};
		}

		Colour operator*(float f) const {
			return {r * f, g * f, b * f};
		}
	};

	struct Palette {
		std::array<Colour, 256>    rgb{};
		std::vector<uint8_t>       inks;
		std::array<uint8_t, 32768> lookup;

		// Preserve dark markings in pale fur. Use the same pigment weights
		// for both views, while keeping coverage purely geometric.
		float density = 0;

		explicit Palette(const uint8_t* src) {
			lookup.fill(clear);
			for (int i = 0; i < 256; ++i) {
				rgb[i] = {float(src[i * 3]), float(src[i * 3 + 1]), float(src[i * 3 + 2])};
			}
		}

		void add(const Pixels& p) {
			bool used[256] = {};
			for (auto c : p) {
				used[c] = true;
			}
			for (int i = 0; i < 224; ++i) {
				if (used[i] && std::find(inks.begin(), inks.end(), i) == inks.end()) {
					inks.push_back(i);
				}
			}
		}

		uint8_t closest(Colour c) {
			auto channel = [](float v) {
				return std::clamp(int(v), 0, 255) >> 3;
			};
			const int r = channel(c.r), g = channel(c.g), b = channel(c.b);
			auto&     idx = lookup[(r << 10) | (g << 5) | b];
			if (idx == clear) {
				const Colour centre{8.f * r + 4, 8.f * g + 4, 8.f * b + 4};
				float        best = 1.e9f;
				for (auto i : inks) {
					const auto d     = centre - rgb[i];
					float      score = d.r * d.r * 2 + d.g * d.g * 3 + d.b * d.b;
					if (score < best) {
						best = score;
						idx  = i;
					}
				}
			}
			return idx;
		}
	};

	struct Key {
		Pixels      pix;
		gait::Field field;
		int         area = 0;
		Point       centre{};
		int         left = size, top = size, right = 0, bottom = 0;

		Key(const Pixels& src) : pix(src) {
			gait::distance_field(pix, field);
			int n = 0;
			for (int i = 0; i < size * size; ++i) {
				if (pix[i] != clear) {
					const int x = i % size, y = i / size;
					left   = std::min(left, x);
					right  = std::max(right, x);
					top    = std::min(top, y);
					bottom = std::max(bottom, y);
					centre = centre + Point{float(x), float(y)};
					++n;
				}
			}
			area   = n;
			centre = centre * (1.f / std::max(1, n));
		}
	};

	// Opposite bends of a tail may have no overlap at all. Track the
	// middle of each cross-section in the original keys, then interpolate
	// the bend along the length of the tail instead of fading out the tip.
	struct Tail {
		struct Row {
			float centre = 0, width = 0;
		};

		std::array<Row, size> rows{};
		int                   root = 0, tip = 0, sign = 1;

		Tail(const Key& key, int shape, int index) {
			const bool south   = index >= 10;
			const int  frame   = index % 10;
			const bool walking = frame == 1 || frame == 2;
			sign               = south ? -1 : 1;
			switch (shape) {
			case 492:
				root = south ? 37 : 56;
				break;
			case 460:
				if (!walking && !south) {
					return;
				}
				root = south ? 26 : 60;
				break;
			case 523:
				if (!walking && frame != 0) {
					return;
				}
				root = south ? 55 : 67;
				break;
			case 496:
				if (!walking) {
					return;
				}
				root = south ? 52 : 70;
				break;
			case 510:
				if (!walking) {
					return;
				}
				root = south ? 55 : 67;
				break;
			case 754:
				if (!walking || !south) {
					return;
				}
				root = 44;
				break;
			default:
				return;
			}
			tip = root;
			for (int y = root; unsigned(y) < size; y += sign) {
				int l = size, r = -1;
				for (int x = 0; x < size; x++) {
					if (key.pix[y * size + x] == clear) {
						continue;
					}
					// The rear claw crosses the tail's rows in these keys.
					if (shape == 460 && !south && frame == 2 && x >= 53) {
						continue;
					}
					if (shape == 460 && south && y >= 23 && (x < 39 || x > 51)) {
						continue;
					}
					if (shape == 492 && !south && y <= 60 && (frame == 2 || frame == 8) && x < 49) {
						continue;
					}
					if (shape == 492 && south && y >= 33 && (x < 43 || x >= 60)) {
						continue;
					}
					l = std::min(l, x);
					r = std::max(r, x);
				}
				if (l > r) {
					break;
				}
				rows[y] = {.5f * (r + l), float(1 + r - l)};
				tip     = y;
			}
			if (std::abs(tip - root) < 4) {
				root = 0;
			}
		}

		Row section(float y) const {
			y           = std::clamp(y, float(std::min(root, tip)), float(std::max(root, tip)));
			int       i = int(y);
			const Row a = rows[i], b = rows[std::min(i + 1, size - 1)];
			return {a.centre + (b.centre - a.centre) * (y - i), a.width + (b.width - a.width) * (y - i)};
		}

		void guide(const Tail& other, float t, Point p, Point& d, Point& arc) const {
			const float length = float(other.tip - tip);
			const float along  = (p.y - root) * sign;
			if (along <= 0) {
				return;
			}
			const float f = std::min(1.f, along / std::max(1.f, sign * (tip + t * length - root)));
			const Row   a = section(p.y - t * f * length), b = other.section(p.y + (1 - t) * f * length);
			const float axis   = a.centre + (b.centre - a.centre) * t;
			const float extent = .5f * std::max(a.width, b.width);
			const float band   = std::max(std::abs(axis - a.centre), std::abs(axis - b.centre)) + extent;
			const float w      = gait::ease(along / 4) * gait::ease((band + 4 - std::abs(p.x - axis)) / 3);
			d                  = d + (Point{b.centre - a.centre, f * length} - d) * w;
			arc                = arc * (1 - w);
		}
	};

	// The head can pass in front of the chest when an animal rears.
	// Track it on a separate layer so its texture never dissolves into
	// the torso. Coordinates describe a joint, its angle and the cut in
	// the painted key. The parts overlap a little at the joint.
	struct Joint {
		Point pivot{};
		float degrees = 0;
		int   left = 0, top = 0, right = 0, bottom = 0;
	};

	inline Joint joint(int shape, int key) {
		switch (shape) {
		case 504:
			if (key == 0) {
				return Joint{{25, 28}, 0, 6, 14, 27, 48};
			}
			if (key == 10) {
				return Joint{{28, 49}, 0, 7, 26, 28, 61};
			}
			break;
		case 514:    // Headless, raised arm
			switch (key) {
			case 0:
				return Joint{{39, 48}, 92, 34, 44, 42, 57};
			case 1:
				return Joint{{44, 45}, 315, 39, 33, 54, 44};
			case 2:
				return Joint{{42, 47}, 91, 38, 43, 47, 58};
			case 10:
				return Joint{{42, 46}, 94, 37, 43, 45, 58};
			case 11:
				return Joint{{43, 46}, 96, 37, 42, 46, 61};
			case 12:
				return Joint{{39, 44}, 163, 30, 40, 41, 53};
			}
			break;
		case 460:    // Skull at rest, outer hind leg while walking
			switch (key) {
			case 0:
				return Joint{{30, 27}, 0, 17, 5, 36, 28};
			case 10:
				return Joint{{27, 56}, 0, 10, 49, 28, 75};
			case 1:
				return Joint{{54, 47}, -53, 52, 29, 69, 55};
			case 2:
				return Joint{{54, 54}, 48, 52, 48, 70, 72};
			case 11:
				return Joint{{61, 43}, 70, 60, 35, 69, 60};
			case 12:
				return Joint{{56, 31}, 27, 53, 26, 69, 42};
			}
			break;
		case 502:    // Deer, neck and ears
			switch (key) {
			case 10:
				return Joint{{42, 53}, -22, 22, 47, 42, 68};
			case 17:
				return Joint{{42, 52}, -39, 22, 47, 42, 69};
			case 18:
				return Joint{{51, 59}, -89, 42, 58, 58, 77};
			case 19:
				return Joint{{36, 47}, 42, 17, 28, 37, 48};
			}
			break;
		case 727:    // Horse, mane and muzzle
			switch (key) {
			case 13:
				return Joint{{43, 50}, -41, 24, 40, 44, 70};
			case 17:
				return Joint{{36, 46}, 32, 13, 20, 37, 47};
			case 18:
				return Joint{{35, 40}, 36, 11, 17, 36, 41};
			case 19:
				return Joint{{36, 46}, 34, 13, 19, 37, 47};
			}
			break;
		case 754:    // Leopard, tail behind the haunches
			switch (key) {
			case 3:
				return Joint{{55, 67}, 135, 46, 67, 57, 74};
			case 7:
				return Joint{{56, 65}, 73, 53, 65, 61, 74};
			case 8:
				return Joint{{54, 62}, 117, 47, 62, 56, 72};
			case 9:
				return Joint{{54, 65}, 78, 51, 65, 61, 74};
			}
			break;
		case 302:
		case 449:    // Bears, raised forepaw from behind and muzzle from the front
			switch (key) {
			case 5:
				return Joint{{53, 41}, -107, 48, 29, 61, 41};
			case 6:
				return Joint{{52, 39}, -24, 51, 32, 65, 39};
			case 13:
				return Joint{{35, 54}, -10, 27, 48, 42, 60};
			case 14:
				return Joint{{39, 44}, 4, 31, 37, 46, 51};
			case 15:
				return Joint{{40, 49}, 0, 32, 41, 46, 56};
			case 16:
				return Joint{{42, 48}, 0, 33, 40, 48, 55};
			}
			break;
		case 523:    // Rat, tail wraps over the back
			switch (key) {
			case 3:
				return Joint{{56, 69}, 167, 49, 67, 57, 72};
			case 7:
				return Joint{{60, 64}, 16, 59, 64, 69, 69};
			case 8:
				return Joint{{61, 65}, 12, 60, 63, 69, 69};
			case 9:
				return Joint{{60, 62}, 95, 57, 62, 62, 69};
			case 13:
				return Joint{{58, 55}, 0, 49, 49, 59, 57};
			case 17:
				return Joint{{60, 60}, 172, 59, 52, 71, 61};
			case 18:
				return Joint{{60, 60}, 180, 59, 54, 71, 61};
			case 19:
				return Joint{{60, 60}, 73, 56, 51, 63, 60};
			}
			break;
		}
		return {};
	}

	// The northward leopard swipe and the tail curl independently.
	inline Joint forepaw(int key) {
		switch (key) {
		case 3:
			return Joint{{62, 52}, 22, 62, 51, 70, 56};
		case 7:
			return Joint{{58, 49}, -33, 57, 43, 64, 50};
		case 8:
			return Joint{{56, 40}, -63, 56, 31, 61, 41};
		case 9:
			return Joint{{58, 48}, -29, 57, 45, 62, 49};
		}
		return {};
	}

	struct Layer {
		Joint                joint;
		Key                  body, part;
		std::unique_ptr<Key> paw;

		static Pixels cut(const Pixels& source, const Joint& j, bool foreground) {
			Pixels p = source;
			for (int i = 0; i < size * size; ++i) {
				const int   x = i % size, y = i / size;
				const int   inset = std::min({x - j.left, j.right - x, y - j.top, j.bottom - y});
				const Point d     = Point{float(x), float(y)} - j.pivot;
				if (foreground ? inset < 0 : (inset >= 0 && d.x * d.x + d.y * d.y > 9.f)) {
					p[i] = clear;
				}
			}
			return p;
		}

		Layer(const Pixels& source, Joint j, Joint wrist = {}) : joint(j), body(cut(source, j, false)), part(cut(source, j, true)) {
			if (wrist.right) {
				paw  = std::make_unique<Key>(cut(source, wrist, true));
				body = Key(cut(body.pix, wrist, false));
			}
		}
	};

	struct Rotation {
		Point pivot;
		float c, s;

		Rotation(Joint j, float angle) : pivot(j.pivot), c(std::cos(angle)), s(std::sin(angle)) {}

		Point sample(Point p) const {
			return pivot + Point{p.x * c - p.y * s, p.x * s + p.y * c};
		}
	};

	// The horse's forefeet travel farther than the patch search during
	// a rear. Match each knee and hoof along its own leg, preserving
	// the space between them even as the legs change their inclination.
	struct Forelegs {
		struct Leg {
			Point shoulder, knee, hoof;

			Point at(float u) const {
				return u < .5f ? shoulder + (knee - shoulder) * (2 * u) : knee + (hoof - knee) * (2 * u - 1);
			}
		};

		Leg near_leg, far_leg;

		static Forelegs pose(int key) {
			switch (key) {
			case 13:
				return {
						{{49, 53}, {54, 59}, {58, 65}},
                        {{54, 53}, {62, 58}, {66, 65}}
                };
			case 17:
				return {
						{{36, 53}, {36, 62}, {41, 67}},
                        {{44, 53}, {45, 61}, {51, 65}}
                };
			case 18:
				return {
						{{32, 48}, {26, 56}, {32, 65}},
                        {{42, 48}, {41, 57}, {45, 67}}
                };
			default:
				return {
						{{33, 53}, {30, 62}, {32, 75}},
                        {{40, 53}, {37, 62}, {41, 75}}
                };
			}
		}

		void guide(const Forelegs& b, float t, Point p, Point& d) const {
			const float top = near_leg.shoulder.y + (b.near_leg.shoulder.y - near_leg.shoulder.y) * t;
			if (p.y < top - 4) {
				return;
			}
			const float bottom = near_leg.hoof.y + (b.near_leg.hoof.y - near_leg.hoof.y) * t;
			const float u      = std::clamp((p.y - top) / (bottom - top), 0.f, 1.f);
			const Point left = near_leg.at(u), right = far_leg.at(u);
			const Point dl = b.near_leg.at(u) - left, dr = b.far_leg.at(u) - right;
			const float x = left.x + dl.x * t, span = right.x + dr.x * t - x;
			const float side = gait::ease(((p.x - x) / std::max(1.f, span) - .25f) * 2);
			const float w    = gait::ease((p.y - top + 4) / 6);
			d                = d + ((dl + (dr - dl) * side) - d) * w;
		}
	};

	// Match small patches on a lattice half way between two keys. A symmetric
	// displacement lets the same field serve both directions of the stride.
	// Match the contour as well as pigment so a dark foot cannot track shadow
	// or empty space. The regularizer keeps neighbouring patches together.
	struct Flow {
		constexpr static int           step = 4, side = size / step + 1;
		std::array<Point, side * side> field{};

		Flow(const Key& a, const Key& b, const Palette& pal) {
			Point     shift = b.centre - a.centre;
			const int dx = std::clamp(int(std::round(shift.x)), -9, 9), dy = std::clamp(int(std::round(shift.y)), -9, 9);
			for (int j = 0; j < side; ++j) {
				for (int i = 0; i < side; ++i) {
					int   x = i * step, y = j * step;
					auto& v = field[j * side + i];
					v       = {float(dx), float(dy)};
					if (x < std::min(a.left, b.left) - 4 || y < std::min(a.top, b.top) - 4 || x > std::max(a.right, b.right) + 4
						|| y > std::max(a.bottom, b.bottom) + 4) {
						continue;
					}
					auto cost = [&](int u, int w) {
						float loss = 1.6f * ((u - dx) * (u - dx) + (w - dy) * (w - dy)) + .38f * (u * u + w * w);
						for (int py = -3; py <= 3; py += 2) {
							for (int px = -3; px <= 3; px += 2) {
								int ax = x + px - u / 2, ay = y + py - w / 2, bx = ax + u, by = ay + w;
								if (unsigned(ax) >= size || unsigned(ay) >= size || unsigned(bx) >= size || unsigned(by) >= size) {
									continue;
								}
								int l = ay * size + ax, r = by * size + bx;
								int ca = a.pix[l], cb = b.pix[r];
								int d = std::min(12, std::abs(a.field[l] - b.field[r]));
								loss += .19f * d * d;
								if (ca == cb) {
									continue;
								}
								if (ca == clear || cb == clear) {
									loss += 66;
								} else {
									auto diff = pal.rgb[ca] - pal.rgb[cb];
									loss += std::min(45.f, .14f * (std::abs(diff.r) + std::abs(diff.g) + std::abs(diff.b)));
								}
							}
						}
						return loss;
					};
					float best = cost(0, 0);
					int   ux = 0, uy = 0;
					auto  probe = [&](int u, int w) {
						const float score = cost(u, w);
						if (score < best) {
							best = score;
							ux   = u;
							uy   = w;
						}
					};
					for (int w = dy - 6; w <= dy + 6; w += 3) {
						for (int u = dx - 6; u <= dx + 6; u += 3) {
							probe(u, w);
						}
					}
					int tx = ux, ty = uy;
					for (int w = ty - 1; w <= ty + 1; ++w) {
						for (int u = tx - 1; u <= tx + 1; ++u) {
							probe(u, w);
						}
					}
					v = {float(ux), float(uy)};
				}
			}
			for (int pass = 0; pass < 2; ++pass) {
				const auto prev = field;
				for (int j = 1; j < side - 1; ++j) {
					for (int i = 1; i < side - 1; ++i) {
						int k    = j * side + i;
						field[k] = prev[k] * .5f + (prev[k - 1] + prev[k + 1] + prev[k - side] + prev[k + side]) * .125f;
					}
				}
			}
		}

		Point at(Point p) const {
			const float x = std::clamp(p.x, 0.f, float(size - 1)) / step, y = std::clamp(p.y, 0.f, float(size - 1)) / step;
			const int   k = int(x) + side * int(y);
			const float u = x - int(x), v = y - int(y);
			return (field[k] * (1 - u) + field[k + 1] * u) * (1 - v) + (field[k + side] * (1 - u) + field[k + side + 1] * u) * v;
		}
	};

	struct Paint {
		float   weight = 0, peak = 0, second = 0, pigment = 0;
		Colour  c;
		uint8_t ink = clear;

		float sample(const Key& key, const Palette& pal, Point p, float amount) {
			if (p.x < 0 || p.y < 0 || p.x >= size - 1 || p.y >= size - 1) {
				return -12;
			}
			const int  k        = int(p.x) + size * int(p.y);
			const auto fraction = [](float v) {
				return .54f * v + .46f * gait::ease(v);
			};
			const float x = fraction(p.x - int(p.x)), y = fraction(p.y - int(p.y));
			const int   idx[]     = {k, k + 1, k + size, k + size + 1};
			const float weights[] = {(1 - x) * (1 - y), x * (1 - y), (1 - x) * y, x * y};
			float       dist      = 0;
			for (int j = 0; j < 4; ++j) {
				const int  i   = idx[j];
				const auto col = key.pix[i];
				dist += weights[j] * key.field[i];
				if (col == clear) {
					continue;
				}
				const float w = weights[j] * amount;
				if (w > peak) {
					second = peak;
					peak   = w;
					ink    = col;
				} else {
					second = std::max(second, w);
				}
				weight += w;
				const Colour colour  = pal.rgb[col];
				const float  density = w * (1.f - pal.density * (colour.r + 2 * colour.g + colour.b));
				c                    = c + colour * density;
				pigment += density;
			}
			return std::clamp(dist, -3.2f, 4.4f);
		}

		uint8_t finish(Palette& pal) const {
			if (weight < .08f || ink == clear) {
				return clear;
			}
			if (ink >= 224 || peak > .86f * weight || pal.inks.empty()) {
				return ink;
			}
			const auto mean = c * (1 / pigment);
			// Do not switch a whole patch to the opposite source when
			// both samples have almost the same coverage.
			const auto  fine = mean + (pal.rgb[ink] - mean) * (.63f * gait::ease((peak - second) * 4.5f / weight));
			const float luma = (fine.r + 2 * fine.g + fine.b) * .25f;
			const float gain = std::clamp(.0016f * (luma - 100.f), -.16f, .12f) * (1 - peak / weight);
			return pal.closest(fine * (1 + gain));
		}
	};

	// Keep interior texels fixed. Rank only the narrow boundary band
	// and keep enough of it to match the interpolated silhouette area.
	// This avoids a pulse when many edge pixels cross zero together.
	struct Outline {
		struct Edge {
			uint16_t index;
			uint8_t  score, ink;
		};

		std::array<Edge, size * size> edges;
		std::array<int, 256>          histogram{};
		int                           count = 0;

		void add(int k, int score, uint8_t ink) {
			++histogram[score];
			edges[count++] = {uint16_t(k), uint8_t(score), ink};
		}

		void paint(Pixels& out, int goal) const {
			int threshold = 255;
			while (threshold > 0 && goal >= histogram[threshold]) {
				goal -= histogram[threshold--];
			}
			// Resolve ties evenly in scan order.
			int running = histogram[threshold] / 2;
			for (int i = 0; i < count; ++i) {
				const Edge& e = edges[i];
				if (e.score < threshold) {
					continue;
				}
				if (e.score == threshold) {
					running += goal;
					if (running < histogram[threshold]) {
						continue;
					}
					running -= histogram[threshold];
				}
				out[e.index] = e.ink;
			}
		}
	};

	// A one-pixel ankle or tail can break when its centre lands between
	// texels. Join short gaps to the closest outline. Discard isolated
	// mixed pixels, never touch a native contact or attack key.
	inline void reconnect(Pixels& out, bool dragon_turn = false) {
		enum : uint8_t { Queued = 1, Attached, Start };
		constexpr int                    neighbours[] = {-1, 1, -size, size, -size - 1, -size + 1, size - 1, size + 1};
		std::array<uint8_t, size * size> seen{};
		std::array<int, size * size>     q;
		int                              n = 0, main = 0, length = 0;
		for (int k = 0; k < size * size; ++k) {
			if (out[k] == clear || seen[k]) {
				continue;
			}
			const int start = n;
			q[n++]          = k;
			seen[k]         = Queued;
			for (int i = start; i < n; ++i) {
				for (int delta : neighbours) {
					const int p = q[i] + delta;
					if (unsigned(p) < size * size && !seen[p] && out[p] != clear) {
						seen[p] = Queued;
						q[n++]  = p;
					}
				}
			}
			// Components already occupy contiguous runs in the flood queue.
			seen[k] = Start;
			if (n - start > length) {
				main   = start;
				length = n - start;
			}
		}
		if (n == length) {
			return;
		}
		for (int i = main; i < main + length; ++i) {
			seen[q[i]] = Attached;
		}
		for (int first = 0, last; first < n; first = last) {
			last = first + 1;
			while (last < n && seen[q[last]] != Start && last != main) {
				++last;
			}
			if (first == main) {
				continue;
			}
			// On a dragon turn, search the full component for the shortest
			// bridge. The first pixel in scan order can be a claw tip.
			// One bone can span a larger gap on the two large dragons.
			// A lone speck still has to meet the ordinary four-pixel limit.
			const int radius  = dragon_turn && last - first >= 6 ? 12 : 4;
			int       nearest = -1, dist = radius * radius + 1, source = -1;
			for (int i = first; i < last; ++i) {
				if (nearest >= 0 && (!dragon_turn || dist <= 4)) {
					break;
				}
				const int p = q[i];
				for (int y = std::max(1, p / size - radius); y <= std::min(size - 2, p / size + radius); ++y) {
					for (int x = std::max(1, p % size - radius); x <= std::min(size - 2, p % size + radius); ++x) {
						const int d = (x - p % size) * (x - p % size) + (y - p / size) * (y - p / size);
						if (d < dist && seen[y * size + x] == Attached) {
							nearest = y * size + x;
							source  = p;
							dist    = d;
						}
					}
				}
			}
			if (nearest < 0) {
				for (int i = first; i < last; ++i) {
					out[q[i]] = clear;
				}
				continue;
			}
			const int p  = source;
			const int dx = nearest % size - p % size, dy = nearest / size - p / size;
			const int steps = std::max(std::abs(dx), std::abs(dy));
			for (int i = first; i < last; ++i) {
				seen[q[i]] = Attached;
			}
			for (int j = 1; j < steps; ++j) {
				int k = p + int(std::round(float(dx * j) / steps)) + size * int(std::round(float(dy * j) / steps));
				if (out[k] == clear) {
					out[k] = out[p];
				}
			}
		}
	}

	// Keep landmarks attached to the same part of the animal as a limb
	// passes the trunk. Evaluate both inverse offsets in destination space.
	// Patch tracking still handles the unmarked areas between joints.
	struct Warp {
		struct Pin {
			Point target, delta, arc;
			float radius_squared;
		};

		Pin pins[7];
		int count = 0;

		Warp(const Landmarks& a, const Landmarks& b, float t, const Guides& model, float step, bool upright, bool walking) {
			for (int i = 0; i < 7; ++i) {
				const Point start = a.joint[i], end = b.joint[i];
				if (!start.x || !end.x) {
					continue;
				}
				Point arc{};
				if (walking && (i == 2 || i == 3 || (!upright && i == 4))) {
					// Only the passing foot clears the ground. Keep the
					// planted one low as the shoulders rise above it.
					const float swing  = std::max(0.f, i == 3 ? step : -step);
					float       height = model.clearance * swing * swing;
					arc                = {-height, -height};
				}
				// A fast-moving tip needs a wider neighbourhood. Otherwise
				// the old foot can reappear just outside its new position.
				const Point delta = end - start;
				if (!walking && !upright && i == 0) {
					// When rearing up, the muzzle arcs around the shoulders. A
					// straight chord across the body would shorten the neck.
					const Point neck = start - a.joint[1], reach = end - b.joint[1];
					const Point axis   = neck + (reach - neck) * t;
					auto        length = [](Point v) {
						return std::sqrt(v.x * v.x + v.y * v.y);
					};
					const float extent = length(axis);
					if (extent > 1.f) {
						const float span = length(neck) * (1 - t) + length(reach) * t;
						arc              = axis * (std::clamp(span - extent, 0.f, 5.f) / extent);
					}
				}
				if (!walking && upright && i >= 2) {
					// A striking wrist travels around the shoulder rather than
					// through the centre of the rib cage.
					const float sweep = 4 * t * (1 - t) * std::min(4.f, .16f * std::abs(delta.y));
					arc               = {sweep, -sweep};
				}
				const float r
						= (i == 0   ? model.face_radius + 1
						   : i == 1 ? model.face_radius
									: std::max(2.f, .62f * model.face_radius))
						  + (i == 0 || walking ? .28f : .03f) * std::min(16.f, std::sqrt(delta.x * delta.x + delta.y * delta.y));
				pins[count++] = {start + delta * t + arc, delta, arc, r * r};
			}
		}

		void guide(Point p, Point& d, Point& arc) const {
			float total = 1.f;
			for (int i = 0; i < count; ++i) {
				const Pin&  pin   = pins[i];
				const Point v     = p - pin.target;
				const float ratio = pin.radius_squared / (.62f * pin.radius_squared + v.x * v.x + v.y * v.y);
				const float w     = (i == 0 ? 5.f : 1.55f) * ratio * ratio;
				d                 = d + pin.delta * w;
				arc               = arc + pin.arc * w;
				total += w;
			}
			d   = d * (1 / total);
			arc = arc * (1 / total);
		}
	};

	// Horizontal rotation about the animal's centre, plus an alignment
	// correction at face and hips for the two differently painted views.
	struct Turn {
		Point       centre{}, head{}, trunk{}, face_shift{}, body_shift{};
		Point       settle{};
		Point       muzzle{}, eye{};
		float       nod = 0, expansion = 0;
		const Tail *first = nullptr, *last = nullptr, *rest = nullptr;
		float       phase = 0, amount = 0;

		struct Anchor {
			Point target, shift;
		};

		// Extra guides for the bends between the body and the tips.
		Anchor pins[Pivot::capacity + 6]{};
		int    count     = 0;
		float  influence = 0, radius_squared = 3;
		bool   rigid_core = false;

		Point move(Point p, Point offset) const {
			if (!count) {
				return offset;
			}
			// Best fitting local rotation from the intermediate skeleton
			// back to the painted key, with closer joints weighted higher.
			Point mean{}, shift{};
			float total = 0, dot = 0, cross = 0;
			for (int i = 0; i < count; ++i) {
				const Point v = pins[i].target - p, delta = pins[i].shift;
				const float length = v.x * v.x + v.y * v.y;
				const float d      = radius_squared + length;
				const float w      = 1 / (d * d);
				shift              = shift + delta * w;
				mean               = mean + v * w;
				dot += w * (length - v.x * delta.x - v.y * delta.y);
				cross += w * (v.y * delta.x - v.x * delta.y);
				total += w;
			}
			mean               = mean * (1 / total);
			shift              = shift * (1 / total);
			const Point source = mean - shift;
			dot -= total * (mean.x * source.x + mean.y * source.y);
			cross -= total * (mean.x * source.y - mean.y * source.x);
			const float norm = std::sqrt(dot * dot + cross * cross);
			if (norm > .000001f) {
				const Point turn{dot * mean.x - cross * mean.y, dot * mean.y + cross * mean.x};
				shift = shift + turn * (1 / norm) - mean;
			}
			// Translate the centre of a round eye or abdomen without letting
			// an individual stalk or knee pull its highlight out of shape.
			if (rigid_core) {
				const Point d = p - pins[0].target;
				const float w = gait::ease((d.x * d.x + d.y * d.y - 16) / 56.f);
				shift         = pins[0].shift + (shift - pins[0].shift) * w;
			}
			return offset + (shift - offset) * influence;
		}

		Point align(Point p) const {
			Point delta = settle;
			if (rest) {
				const float f = gait::ease((p.y - rest->root) * rest->sign / 3.f);
				if (f > 0) {
					const float a = first->section(p.y).centre;
					const float b = last->section(p.y).centre;
					delta         = delta + (Point{rest->section(p.y).centre - (a + (b - a) * phase), 0} - delta) * f;
				}
			}
			return p - delta * amount;
		}

		float cs = 1, sn = 0;
		bool  active = false;

		Point rotate(Point p) const {
			const Point v = p - centre;
			return centre + Point{cs * v.x - sn * v.y, cs * v.y + sn * v.x};
		}

		Point inverse(Point p) const {
			// A mirrored view foreshortens the torso as the two sides
			// overlap. Compensate before compressing the outer margin.
			p = p + (centre - p) * expansion;
			// A rotating hoof or tail can swing past the frame edge. Compress
			// that overhang monotonically. Fading the rotation at the border
			// can sample the same limb twice and stretch it into a line.
			const float bend   = .16f * std::min(1.f, 5 * std::abs(sn));
			auto        extend = [bend](float v) {
				constexpr float margin = size - 1 - origin;
				const float     excess = v - std::clamp(v, margin, float(origin));
				return v + bend * excess * std::abs(excess);
			};
			p             = {extend(p.x), extend(p.y)};
			const Point h = p - head, b = p - trunk;
			const float u = (b.x * b.x + b.y * b.y + 3) / (h.x * h.x + h.y * h.y + b.x * b.x + b.y * b.y + 6);
			const Point v = p - centre - move(p, body_shift + (face_shift - body_shift) * gait::ease(u));
			return centre + Point{cs * v.x + sn * v.y, cs * v.y - sn * v.x};
		}
	};

	// Shape 502. The game draws north and south as transposed profiles.
	// Keep their original fur and markings over the articulated walk.
	struct Hind {
		// Both cardinal axes show a full profile. Shorten diagonal steps.
		// Use the same factor for the hooves and the distance clock.
		static float stride_scale(Point direction) {
			const float diagonal = direction.x * direction.y;
			return 1.f - .72f * diagonal * diagonal;
		}

		// During contact cancel world travel exactly. Ease the hoof forward
		// only after toe-off, with zero relative ground velocity at landing.
		static gait::Foot step(float cycle, float stride, bool front, bool left) {
			const float     t      = std::fmod(cycle + (left ? .5f : 0.f) + (front ? .75f : 0.f), 1.f);
			constexpr float stance = .52f;
			const float     air    = std::max(0.f, (t - stance) / (1 - stance));
			const float     arc    = std::sin(gait::pi * air);
			return {
					{stride * (.5f * stance - t + gait::ease(air)), 0},
                    arc * arc * (front ? 2.45f : 2.05f)
            };
		}

		// 3-D walk reference, measured in native pixels. X points down
		// the spine towards the nose, Y towards the animal's left.
		struct Joint {
			float x, y, z;

			Joint operator+(Joint q) const {
				return {x + q.x, y + q.y, z + q.z};
			}

			Joint operator-(Joint q) const {
				return {x - q.x, y - q.y, z - q.z};
			}

			Joint operator*(float t) const {
				return {x * t, y * t, z * t};
			}
		};

		// Side elevation sampled from the 24-frame Maya hind rig every
		// other frame, in sprite pixels (4 cm each). The last vector runs
		// from toe to fetlock, so rolling the heel cannot drag a planted toe.
		struct Leg {
			Point socket, elbow, knee, heel;
		};

		static Leg sample_leg(float cycle, bool front, bool left) {
			constexpr int        count          = 12;
			constexpr static Leg keys[2][count] = {
					{
					 // Hind leg
					 {{-9.41f, 20.22f}, {-4.04f, 14.47f}, {-6.27f, 6.73f}, {-2.40f, 2.40f}},
					 {{-9.47f, 20.21f}, {-4.39f, 14.19f}, {-8.13f, 7.05f}, {-2.40f, 2.40f}},
					 {{-9.52f, 19.92f}, {-4.83f, 13.60f}, {-9.90f, 7.34f}, {-2.40f, 2.40f}},
					 {{-9.60f, 19.67f}, {-5.55f, 12.91f}, {-11.59f, 7.58f}, {-2.40f, 2.40f}},
					 {{-9.72f, 19.70f}, {-6.69f, 12.44f}, {-13.24f, 7.74f}, {-2.40f, 2.40f}},
					 {{-9.85f, 19.98f}, {-7.80f, 12.38f}, {-14.64f, 8.11f}, {-2.05f, 2.70f}},
					 {{-9.90f, 20.20f}, {-8.69f, 12.42f}, {-15.75f, 8.52f}, {-1.34f, 3.12f}},
					 {{-9.83f, 20.10f}, {-8.82f, 12.30f}, {-16.18f, 9.03f}, {-0.81f, 3.29f}},
					 {{-9.66f, 19.77f}, {-7.14f, 12.31f}, {-14.85f, 9.94f}, {-0.58f, 3.29f}},
					 {{-9.46f, 19.51f}, {-5.08f, 12.97f}, {-12.44f, 9.67f}, {-0.86f, 3.18f}},
					 {{-9.36f, 19.59f}, {-3.61f, 14.22f}, {-9.16f, 8.38f}, {-1.63f, 2.90f}},
					 {{-9.37f, 19.93f}, {-3.57f, 14.61f}, {-6.42f, 7.07f}, {-2.27f, 2.50f}},
					 },
					{
					 // Foreleg
					 {{12.61f, 17.79f}, {8.88f, 14.04f}, {14.48f, 9.79f}, {-0.46f, 3.22f}},
					 {{13.24f, 17.85f}, {10.55f, 13.30f}, {16.57f, 9.65f}, {-1.41f, 2.97f}},
					 {{13.71f, 18.28f}, {12.47f, 13.15f}, {17.10f, 7.85f}, {-2.23f, 2.53f}},
					 {{13.81f, 18.65f}, {13.54f, 13.37f}, {16.34f, 6.91f}, {-2.40f, 2.40f}},
					 {{13.46f, 18.56f}, {11.78f, 13.54f}, {14.53f, 7.07f}, {-2.40f, 2.40f}},
					 {{12.74f, 18.12f}, {9.94f, 13.64f}, {12.66f, 7.15f}, {-2.40f, 2.40f}},
					 {{11.94f, 17.81f}, {8.47f, 13.83f}, {10.79f, 7.19f}, {-2.40f, 2.40f}},
					 {{11.35f, 17.90f}, {7.69f, 14.09f}, {9.00f, 7.19f}, {-2.40f, 2.40f}},
					 {{11.12f, 18.27f}, {7.40f, 14.51f}, {7.58f, 7.48f}, {-1.98f, 2.76f}},
					 {{11.20f, 18.56f}, {7.48f, 14.81f}, {6.58f, 7.83f}, {-1.10f, 3.21f}},
					 {{11.53f, 18.50f}, {7.43f, 15.16f}, {6.87f, 8.15f}, {-0.44f, 3.35f}},
					 {{12.01f, 18.13f}, {7.51f, 15.36f}, {10.46f, 8.97f}, {-0.14f, 3.31f}},
					 },
			};
			const auto& track  = keys[front];
			const float frame  = (cycle + (left ? .5f : 0.f)) * count;
			const int   i      = int(frame);
			const float t      = frame - i;
			auto        sample = [&](Point Leg::* joint) {
				const Point a = track[(i + count - 1) % count].*joint;
				const Point b = track[i % count].*joint;
				const Point c = track[(i + 1) % count].*joint;
				const Point d = track[(i + 2) % count].*joint;
				// Periodic cubic interpolation keeps velocity continuous at the seam.
				return b + ((c - a) + ((a * 2 - b * 5 + c * 4 - d) + ((b - c) * 3 + d - a) * t) * t) * (.5f * t);
			};
			return {sample(&Leg::socket), sample(&Leg::elbow), sample(&Leg::knee), sample(&Leg::heel)};
		}

		// At a handoff, two outlines can touch at just one corner. Join
		// them along an edge so scaling cannot open a gap in a thin leg.
		static void close_corners(Pixels& pixels) {
			for (int y = 1; y < size - 2; ++y) {
				for (int x = 1; x < size - 2; ++x) {
					auto* p = &pixels[y * size + x];
					if (p[0] != clear && p[1] == clear && p[size] == clear && p[size + 1] != clear) {
						p[size] = p[0];
					} else if (p[0] == clear && p[1] != clear && p[size] != clear && p[size + 1] == clear) {
						p[size + 1] = p[1];
					}
				}
			}
		}

		// Isolate the head, neck and torso without the original outstretched legs.
		static Pixels trunk(const Key& key, bool east) {
			Pixels out;
			out.fill(clear);
			for (int y = 0; y < size; ++y) {
				for (int x = 0; x < size; ++x) {
					if (east ? y <= 52 && (x < 60 || (x == 60 && y <= 49) || y <= 44) : y <= 51 && (x <= 63 || y < 44)) {
						out[y * size + x] = key.pix[x * size + y];
					}
				}
			}
			return out;
		}

		Key west, east;

		Hind(const Key& north, const Key& south) : west(trunk(north, false)), east(trunk(south, true)) {}

		struct Surface {
			float depth;
			Point uv;
			float shade;
			bool  leg = false, near_leg = false;
		};

		// One reusable depth buffer per species, independent of herd size.
		std::array<Surface, size * size> surface;

		template <class Blend>
		Pixels project(Palette& pal, const Key& coat, float stride, const gait::Pose& pose, Blend blend) {
			Pixels out;
			out.fill(clear);
			const float heading = pose.direction - 8 * std::floor(pose.direction / 8);
			const float cycle   = pose.cycle - std::floor(pose.cycle);
			const Point f       = gait::forward(heading);
			// In the native N/S views the height axis runs to the left.
			// Turn the projection about the ribs, leaving travel in world space.
			const float distance = std::abs(std::remainder(heading, 4.f));
			const float upright  = 1 - gait::ease(distance);
			const float roll     = upright * gait::pi * .5f;
			const float cr = std::cos(roll), sr = std::sin(roll);
			const float s = f.x * sr + f.y * cr, c = f.x * cr - f.y * sr;
			const Point centre{48 - 3 * upright, 45 + 3 * upright};
			// Exchange the two paintings only between the matching sides.
			// When the spine turns into the camera, let the depth buffer
			// supply the hidden surface until the other flank appears.
			const float paint_west = 1 - gait::ease(heading) + gait::ease(heading - 4);
			// Use full depth on the four diagonals. Only approach a painted
			// profile once both shoulders are nearly aligned in projection.
			const float profile = gait::ease((std::abs(c) - .72f) / .24f);
			bool        limb = true, near_leg = false;
			float       shoulder_glide = 0, hip_glide = 0;
			const float motion        = 1 - pose.rest;
			const float stride_factor = stride_scale(f);
			const float angle         = 2 * gait::pi * cycle;
			const float load          = .36f * std::cos(2 * angle - .35f) * motion;
			const float nod           = .38f * std::sin(2 * angle - .7f) * motion;
			for (auto& sample : surface) {
				sample.depth = -100;
				sample.leg   = false;
			}
			// Orthographic view at atan(1/2). At either end of the turn,
			// sample a patch across the coat instead of a single column.
			constexpr float sin_elevation = .4472136f, cos_elevation = 2 * sin_elevation;
			const float     end_on = gait::ease(1 - 1.6f * std::abs(c));
			const float     dir    = std::clamp(2 * c, -1.f, 1.f);
			// Rasterise tapered bones as overlapping spheres. Keep the
			// frontmost surface so both legs can cross at any heading.
			auto ball = [&](Joint p, float r, float tx, float ty, float tone = 1.f, float scale = .76f) {
				const float depth_axis = s * p.x - c * p.y;
				const float across     = c * p.x + s * p.y;
				const float down       = 17 + sin_elevation * depth_axis - cos_elevation * p.z;
				const float px         = centre.x + cr * across + sr * down;
				const float py         = centre.y - sr * across + cr * down;
				const float depth      = cos_elevation * depth_axis + sin_elevation * p.z;
				const int   l = std::max(0, int(px - r)), right = std::min(size - 1, int(px + r));
				const int   t = std::max(0, int(py - r)), bottom = std::min(size - 1, int(py + r));
				for (int y = t; y <= bottom; ++y) {
					const float v = y - py;
					for (int x = l; x <= right; ++x) {
						const float u = x - px;
						const float d = r * r - u * u - v * v;
						if (d < 0) {
							continue;
						}
						const float h = std::sqrt(d);
						auto&       a = surface[y * size + x];
						if (depth + h <= a.depth) {
							continue;
						}
						const float shade = tone * (.70f + (.34f * h - .14f * (v * cr + u * sr) - .04f * u) / r);
						a                 = {
								depth + h,
								{tx + scale * ((u * cr - v * sr) * dir - (1 - std::abs(dir)) * std::abs(u * cr - v * sr) * .6f),
									  ty + scale * (v * cr + u * sr)},
								shade,
								limb,
								near_leg
                        };
					}
				}
			};
			auto bone = [&](Joint a, Joint b, float r, float end, Point first, Point last, float tone = 1.f) {
				const Joint   delta = b - a;
				constexpr int n     = 12;
				for (int j = 0; j <= n; ++j) {
					const float t     = float(j) / n;
					const Point paint = first + (last - first) * t;
					ball(a + delta * t, r + (end - r) * t, paint.x, paint.y, tone, limb ? .6f : .41f);
				}
			};
			// Projected elbow, knee, fetlock and toe from the two fitted
			// standing poses. The far pair is raised in both paintings.
			// Move the skeleton to these landmarks before restoring the key.
			struct Stance {
				Point elbow, knee, ankle, toe;
			};
			// Indexed by coat, far/near side, then hind/foreleg.
			static constexpr Stance stance[2][2][2] = {
					{ // West, also north after transposition
					 {{{59.7f, 49.1f}, {67.2f, 46.3f}, {65.4f, 51.1f}, {65.5f, 53.8f}},
					  {{44.6f, 44.4f}, {49.3f, 49.9f}, {47.3f, 54.f}, {46.8f, 57.2f}}},
					 {{{58.f, 50.9f}, {65.1f, 55.1f}, {65.7f, 60.2f}, {64.3f, 63.1f}},
					  {{40.1f, 50.7f}, {43.5f, 56.8f}, {46.9f, 60.3f}, {46.7f, 64.2f}}}},
					{ // East and south
					 {{{41.1f, 43.7f}, {38.6f, 51.2f}, {42.f, 55.f}, {42.2f, 56.8f}},
					  {{54.7f, 49.5f}, {62.4f, 49.8f}, {65.8f, 52.2f}, {67.4f, 54.2f}}},
					 {{{40.f, 52.1f}, {37.f, 58.2f}, {40.4f, 61.6f}, {42.f, 63.5f}},
					  {{57.3f, 51.9f}, {60.5f, 57.1f}, {64.4f, 60.1f}, {67.f, 62.f}}}}
			};
			const float stance_weight = pose.rest * profile * gait::ease(1 - 2 * std::abs(std::remainder(heading, 2.f)));
			for (float side : {-1.f, 1.f}) {
				near_leg = side * c <= 0;
				for (bool front : {true, false}) {
					const auto  foot  = step(cycle, stride * stride_factor, front, side > 0);
					const float reach = foot.ground.x * motion;
					const float lift  = foot.lift * motion;
					const Leg   leg   = sample_leg(cycle, front, side > 0);

					// Register the rig to the centre of the game's painted ribcage.
					constexpr float offset = -1.5f;
					auto            joint_at = [&](Point p, Point rest, float width) {
						return Joint{offset + rest.x + (p.x - rest.x) * motion, side * width, rest.y + (p.y - rest.y) * motion};
					};
					const Point knee_rest = front ? Point{10.5f, 7.2f} : Point{-11.8f, 7.6f};
					const float toe_rest  = front ? 13.1f : -7.9f;
					const Point root   = front ? Point{12.4f, 18.2f} : Point{-9.6f, 19.9f};
					const Point hinge  = front ? Point{9.8f, 13.6f} : Point{-6.2f, 12.8f};
					const Joint socket = joint_at(leg.socket, root, 2.92f);
					Joint       joint  = joint_at(leg.elbow, hinge, 2.8f);
					Joint       bend   = joint_at(leg.knee, knee_rest, front ? 2.44f : 2.62f);
					// Shorten only the ground stride on diagonals. Keep the rig's
					// full joint sweep and carry part of the toe correction to
					// the knee so the hoof stays planted on the square tile grid.
					const float drop = (1 - sin_elevation) / cos_elevation * s * reach;
					bend.z -= drop * .30f;
					Joint       toe{offset + toe_rest + reach, side * (front ? 2.4f : 2.6f), lift - drop};
					const Point heel  = Point{-2.4f, 2.4f} + (leg.heel - Point{-2.4f, 2.4f}) * motion;
					Joint       ankle = toe + Joint{heel.x, 0, heel.y};
					if (stance_weight > 0) {
						const bool  east_side = paint_west < .5f;
						const auto& target    = stance[east_side][near_leg][front];
						auto align = [&](Joint& p, Point neutral, Point goal) {
							const float x = (east_side ? 1.f : -1.f) * (goal.x - 48);
							const float z = (62 - goal.y + (near_leg ? 1.f : -1.f) * sin_elevation * std::abs(p.y)) / cos_elevation;
							p.x += (x - neutral.x - offset) * stance_weight;
							p.z += (z - neutral.y) * stance_weight;
						};
						align(joint, hinge, target.elbow);
						align(bend, knee_rest, target.knee);
						align(ankle, {toe_rest - 2.4f, 2.4f}, target.ankle);
						align(toe, {toe_rest, 0}, target.toe);
					}
					const float tone  = 1.03f - .50f * std::max(0.f, side * c);
					const Point thigh = front ? Point{55, 46} : Point{36, 47};
					const Point lower = front ? Point{56, 51} : Point{37, 52};
					if (near_leg) {
						// The visible flank follows the joint, with the largest excursion
						// below the belly. Keep the hip anchored as the stifle swings.
						if (front) {
							shoulder_glide = .56f * (socket.x - offset - root.x) + .23f * (joint.x - offset - hinge.x);
						} else {
							hip_glide = .65f * (socket.x - offset - root.x) + .43f * (joint.x - offset - hinge.x);
						}
					}
					if (!front) {
						// Carry the mass of the haunch down to the back of the stifle.
						bone(socket, joint + Joint{-2.7f, 0, .2f}, 3.6f, 2.32f, thigh, lower, tone * .93f);
					}
					bone(socket, joint, front ? 2.9f : 3.8f, front ? 2.36f : 2.86f, thigh, lower, tone);
					// Keep each UV path inside one painted leg. Crossing the gap
					// between shins would pick up transparent or belly pixels.
					const Point knee = front ? Point{59, 55} : Point{38, 55};
					const Point shin = front ? Point{60, 58} : Point{37, 57};
					const Point hoof = front ? Point{63, 61} : Point{40, 61};
					// The calf narrows from the back of the stifle into the hock.
					const Joint calf = front ? joint : joint + Joint{-1.25f, 0, 0};
					bone(calf, bend, front ? 2.05f : 2.45f, 1.49f, lower, knee, tone);
					bone(bend, ankle, 1.49f, 1.30f, knee, shin, tone);
					bone(ankle, toe + Joint{-.75f, 0, .8f}, 1.36f, 1.48f, shin, hoof, tone * .79f);
					ball(toe + Joint{.1f, 0, .75f}, 1.38f, 41, 63, .5f, .2f);
				}
			}
			// Resolve once per covered pixel. The reference texture is the
			// standing key transposed into profile, loaded from the game.
			const auto outline = pal.closest({0, 0, 0});
			auto       resolve = [&](bool trace_outline) {
				for (int i = 0; i < size * size; ++i) {
					const auto& a = surface[i];
					if (a.depth == -100) {
						continue;
					}
					bool edge = i < size || i >= size * (size - 1) || i % size == 0 || i % size == size - 1;
					if (trace_outline && !edge) {
						for (int j : {-size, -1, 1, size}) {
							edge |= surface[i + j].depth == -100;
						}
					}
					if (edge) {
						out[i] = outline;
						continue;
					}
					Paint       sample;
					const Point uv = a.uv;
					if (end_on > 0 && !a.leg && uv.y > (s < 0 ? 29 : 35) && uv.y < 51 && uv.x > 31 && uv.x < 57) {
						const float x = (i % size - centre.x) * cr - (i / size - centre.y) * sr,
									y = (i % size - centre.x) * sr + (i / size - centre.y) * cr;
						const Point flank{45 + x * .69f, std::clamp(45 + (y + load) * .32f, 42.f, 49.f)};
						sample.sample(coat, pal, {flank.y, flank.x}, end_on);
					}
					sample.sample(coat, pal, {uv.y, uv.x}, std::max(0.f, 1 - sample.weight));
					auto ink = sample.finish(pal);
					if (ink == clear) {
						ink = coat.pix[uv.y > 52 ? 37 * size + 57 : 36 * size + 46];
					}
					// Coverage belongs to the rig. A missing texel at the
					// edge of a narrow shin must never punch a hole in it.
					if (a.leg && uv.y > 49 && uv.y < 59 && ink < 224) {
						const auto highlight = coat.pix[37 * size + 57];
						if (highlight < 224) {
							const float shade = a.shade * (1.07f - .23f * gait::ease((uv.y - 49) / 5));
							out[i] = pal.closest((pal.rgb[ink] * .75f + pal.rgb[highlight] * .25f) * shade);
							continue;
						}
					}
					out[i] = ink == clear ? outline : pal.closest(pal.rgb[ink] * a.shade);
				}
			};
			auto depth_view = [&] {
				// Project the whole animal together when the far flank comes
				// into view. The body and upper limb overlap inside the joint,
				// so the nearer surface wins without cutting along a belly line.
				limb = false;
				const float sway = .26f * std::cos(angle - 2.42f) * motion;
				const Joint rump{-10.4f, sway, 19.8f + load}, chest{8.78f, sway, 19.48f - load};
				const Joint poll{14.1f - .39f * std::sin(angle + .25f) * motion, .32f * std::cos(angle) * motion, 32.96f - nod};
				bone(rump, chest, 5.74f, 6.08f, {39, 48}, {52, 48});
				ball(rump, 6.84f, 34, 47, .91f, .73f);
				ball({-4, sway, 19.6f}, 6.19f, 41, 46, .91f, .6f);
				ball({2.1f, sway, 19.45f}, 6.72f, 46, 46, .94f, .52f);
				ball(chest, 6.58f, 54, 46, .95f, .67f);
				bone(chest + Joint{0, 0, 2.7f}, poll, 5.23f, 3.48f, {54, 42}, {55, 36});
				bone(chest + Joint{4.46f, 0, 1.7f}, poll + Joint{1.7f, 0, -4.55f}, 2.46f, 1.77f, {58, 45}, {58, 39}, 1.18f);
				const Joint brush{-19.72f, .48f * std::sin(angle - .8f) * motion, 21.04f + load};
				bone(rump + Joint{-3.8f, 0, 3.4f}, brush, 2.29f, 1.33f, {32, 46}, {28.5f, 46.7f}, 1.11f);
				ball(brush + Joint{.14f, 0, -.54f}, 1.46f, 27, 47, 1.19f, 0);
				ball(poll, 4.12f, 56, 31, 1.f, .45f);
				const Joint nose = poll + Joint{6.45f, 0, -1.14f - .7f * nod};
				bone(poll + Joint{1, 0, 0}, nose, 3.56f, 2.66f, {56, 29}, {63, 33.2f});
				ball(nose + Joint{1.08f, 0, .1f}, 1.76f, 64, 31, .22f, .1f);
				for (float side : {-1.f, 1.f}) {
					const Joint ear    = poll + Joint{-1.66f - 1.32f * side, side * 4.86f, 6.54f - side * .57f};
					const Joint base   = poll + Joint{-.76f, side * 1.55f, 1.86f};
					const Joint middle = base + (ear - base) * .58f;
					bone(base, middle, 1.55f, 2.08f, {56, 28}, {54, 26.4f});
					bone(middle, ear, 2.08f, 1.09f, {54, 26.4f}, {53, 26});
					ball(middle + Joint{.97f, side * .32f, .12f}, 1.55f, 55, 26, 1.08f, .18f);
					ball(poll + Joint{2.3f, side * 2.27f, -.34f}, 2.04f, 61, 31, .85f, .59f);
					ball(poll + Joint{2.51f, side * 3.22f, .1f}, 1.32f, 64, 31, .16f, .2f);
					ball(poll + Joint{2.96f, side * 4.02f, .47f}, .57f, 62, 31, 1.26f, 0);
				}

				resolve(true);
				reconnect(out);
			};
			if (profile == 0) {
				depth_view();
				return out;
			}
			resolve(false);
			// Inverse-map the painted torso once. The ribs follow the
			// shoulder and hip, while the head keeps its own pitch.
			Pixels      painted_view = out;
			const float squeeze      = 1 - std::abs(c);
			const float reach        = .39f * std::sin(angle + .25f) * motion;
			for (int i = 0; i < size * size; ++i) {
				const auto& a  = surface[i];
				const float dx = i % size - centre.x, dy = i / size - centre.y;
				const float x = (dx * cr - dy * sr) * (c < 0 ? -1 : 1);
				const float y = 45 + dx * sr + dy * cr;
				if (y >= 19 && y <= 60 && std::abs(x) < 26) {
					const float head     = gait::ease((45 - y) / 10);
					const float tilt     = s * .23f * head;
					const float u        = x * (1 + squeeze * (.45f + squeeze * .87f) * (1 - head * .39f)) + tilt * (y - 32);
					const float v        = y - (y - 45) * squeeze * .13f * (1 - head)
										   - s * (.36f * std::clamp(u, -12.f, 12.f) + head * .15f * (x - 13));
					const float shoulder = gait::ease(.5f + u / 22);
					const float sweep    = hip_glide * (1 - shoulder) + shoulder_glide * shoulder;
					const float shift    = sweep * gait::ease((v - 39) / 14) * gait::ease((19 - std::abs(u)) / 6) - head * reach;
					const float rise     = (load * (2 * shoulder - 1)) * (1 - head) + nod * head;
					Paint       painted;
					float       cover = 0;
					if (paint_west < 1) {
						cover += (1 - paint_west) * painted.sample(east, pal, {48 + u - shift, v - rise}, 1 - paint_west);
					}
					if (paint_west > 0) {
						cover += paint_west * painted.sample(west, pal, {48 - u + shift, v - rise}, paint_west);
					}
					const auto ink = painted.peak > .65f ? painted.ink : painted.finish(pal);
					// Use the shoulder/hip in coat space to hand the silhouette
					// to the moving leg. The far leg always passes behind the fur.
					const float root   = gait::ease((std::abs(u) - 3.f) / 4.f);
					const float radius = std::max(0.f, u - shift - 10.f);
					const float seam   = v - rise + root * 1.55f + .065f * radius * radius;
					// The far foreleg lifts nearly level with the brisket at rest.
					const float join_y = (a.near_leg ? 47.f : 48.5f) + .58f * std::max(0.f, std::abs(u) - 12)
										 - (!a.near_leg && u > 0 ? 4.5f * stance_weight : 0.f);
					const bool  leg    = a.leg && v > join_y;
					if (ink != clear && cover >= -.03f && seam < 52.6f) {
						const float mix = leg && a.near_leg ? gait::ease((seam - 47) / 5.f) : 0.f;
						if (mix > 0 && ink < 224 && out[i] < 224) {
							painted_view[i] = pal.closest(pal.rgb[ink] * (1 - mix) + pal.rgb[out[i]] * mix);
						} else {
							painted_view[i] = ink;
						}
					} else if (!leg) {
						painted_view[i] = clear;
					}
				}
			}
			// Close single-pixel gaps in the upper leg and trim unsupported
			// tips where a projected joint grazes the edge of the painting.
			for (int i = size; i < size * (size - 1); ++i) {
				const bool filled = painted_view[i] != clear;
				if (!filled && (painted_view[i - 1] == clear || painted_view[i + 1] == clear)) {
					continue;
				}
				const int neighbours = int(painted_view[i - 1] != clear) + int(painted_view[i + 1] != clear)
									 + int(painted_view[i - size] != clear) + int(painted_view[i + size] != clear);
				if (neighbours == 0) {
					painted_view[i] = clear;
				} else if ((!filled && neighbours == 4) || (filled && neighbours == 1 && surface[i].leg)) {
					const float y = (i % size - centre.x) * sr + (i / size - centre.y) * cr;
					if (y >= 0 && y <= 9) {
						painted_view[i] = filled ? clear : (surface[i].leg ? out[i] : painted_view[i - size]);
					}
				}
			}
			// Trace the contour only after the two upper legs have been
			// merged with the original fur. No seam along the belly.
			for (int i = size; i < size * (size - 1); ++i) {
				if (painted_view[i] != clear && (surface[i].leg || (i % size - centre.x) * sr + (i / size - centre.y) * cr >= 4)
					&& (painted_view[i - 1] == clear || painted_view[i + 1] == clear || painted_view[i - size] == clear
						|| painted_view[i + size] == clear)) {
					painted_view[i] = outline;
				}
			}
			reconnect(painted_view);
			if (profile == 1) {
				return painted_view;
			}
			depth_view();
			return blend(out, painted_view, profile);
		}
	};

	// Local indices 0..9 in each of the two painted directions. Left/right
	// are generated by reflecting about the original hot spot, as in Exult.
	struct Art {
		Profile                                profile;
		Palette                                pal;
		std::array<std::unique_ptr<Key>, 20>   keys;
		std::array<std::unique_ptr<Tail>, 20>  tails;
		std::array<std::unique_ptr<Layer>, 20> layers;
		std::array<std::unique_ptr<Flow>, 200> flows;

		std::unique_ptr<Hind>                   hind;
		Pivot                                  spine;

		Art(Profile p, const uint8_t* rgb) : profile(p), pal(rgb) {}

		// In the two lengthwise views of a runner, the rows from snout
		// to tail correspond even when a narrow tip curls to one side.
		void trace_spine(const Key& key, bool front) {
			auto* row = front ? spine.south : spine.north;
			for (int i = 0; i < 9; ++i) {
				const int y   = key.top + ((key.bottom - key.top) * (front ? 8 - i : i) + 4) / 8;
				int       sum = 0, n = 0;
				for (int x = key.left; x <= key.right; ++x) {
					if (key.pix[y * size + x] != clear) {
						sum += x;
						++n;
					}
				}
				row[i] = {n ? float(sum) / n : key.centre.x, float(y)};
			}
		}

		bool trace_profile() const {
			return profile.body == Body::Runner || profile.shape == 492;
		}

		void add(int i, const Pixels& pixels) {
			pal.add(pixels);
			if (i == 0 || i == 10) {
				float sum   = 0;
				int   count = 0;
				for (const auto ink : pixels) {
					if (ink == clear) {
						continue;
					}
					const Colour c = pal.rgb[ink];
					sum += (c.r + 2 * c.g + c.b) * .25f;
					++count;
				}
				pal.density = std::max(pal.density, .00081f * std::clamp((sum / std::max(count, 1) - 63.f) / 92.f, 0.f, 1.f));
			}
			keys[i] = std::make_unique<Key>(pixels);
			if (profile.shape == 502 && (i == 0 || i == 10) && keys[0] && keys[10]) {
				hind = std::make_unique<Hind>(*keys[0], *keys[10]);
			}
			if (trace_profile() && (i == 0 || i == 10)) {
				trace_spine(*keys[i], i == 10);
			}
			Tail tail(*keys[i], profile.shape, i);
			tails[i]      = tail.root ? std::make_unique<Tail>(tail) : nullptr;
			const Joint j = joint(profile.shape, i);
			layers[i]     = j.right ? std::make_unique<Layer>(pixels, j, profile.shape == 754 ? forepaw(i) : Joint{}) : nullptr;
		}

		int key(int face, int frame) const {
			const int base = face == 2 || face == 4 ? 10 : 0;
			return base + (keys[base + frame] ? frame : 0);
		}

		const Landmarks& marks(int index) const {
			const Guides& g     = guides(profile.shape);
			const int     frame = index % 10;
			// Only the second troll has a different two-handed swing.
			if (profile.shape == 861 && frame >= 7) {
				static const Landmarks alternate[2][3] = {
						{g.north[4], {{{39, 41}, {51, 55}, {63, 40}}}, {{{39, 41}, {51, 55}, {47, 34}}}},
						{g.south[4], {{{40, 45}, {53, 55}, {63, 41}}}, {{{40, 45}, {53, 55}, {44, 62}}}}
                };
				return alternate[index / 10][frame - 7];
			}
			constexpr int slots[] = {2, 0, 1, 3, 4, 5, 6, 4, 5, 6};
			const int     slot    = slots[frame];
			return (index < 10 ? g.north : g.south)[slot];
		}

		// Warp from both sources, then quantize once. The silhouette is a
		// signed distance interpolation, never a pair of ghosted sprites.
		Pixels tween(
				int first, int last, float t, Point bob = {}, float sway = 0, Turn turn = {}, float step = 0,
				bool passing = false) {
			const auto& a = *keys[first];
			const auto& b = *keys[last];
			if (!bob.x && !bob.y && !sway && !turn.active && turn.amount == 0 && (!passing || t <= 0)) {
				if (t <= 0 || first == last) {
					return a.pix;
				}
				if (t >= 1) {
					return b.pix;
				}
			}
			auto& flow = flows[first * 10 + last % 10];
			if (first == last) {
				t = 0;
			}
			const bool     separate   = first != last && layers[first] && layers[last];
			const bool     head_layer = turn.nod != 0 && first == last && layers[first];
			const Key&     body_a     = separate || head_layer ? layers[first]->body : a;
			const Key&     body_b     = separate ? layers[last]->body : b;
			const Joint    start = separate ? layers[first]->joint : Joint{}, end = separate ? layers[last]->joint : Joint{};
			const float    angle = (end.degrees - start.degrees) * (gait::pi / 180.f);
			const Rotation face(Joint{turn.eye}, turn.nod);
			const Rotation from(start, -angle * t), to(end, angle * (1 - t));
			const Point    pivot = start.pivot + (end.pivot - start.pivot) * t;
			const bool     paws  = separate && layers[first]->paw && layers[last]->paw;
			const Joint    wa = paws ? forepaw(first) : Joint{}, wb = paws ? forepaw(last) : Joint{};
			const float    paw_angle = (wb.degrees - wa.degrees) * (gait::pi / 180.f);
			const Rotation paw_a(wa, -paw_angle * t), paw_b(wb, paw_angle * (1 - t));
			const Point    wrist   = wa.pivot + (wb.pivot - wa.pivot) * t;
			const bool     rearing = separate && profile.shape == 727;
			const auto     legs_a = Forelegs::pose(first), legs_b = Forelegs::pose(last);
			if (first != last && !flow) {
				flow = std::make_unique<Flow>(body_a, body_b, pal);
			}
			Pixels out;
			out.fill(clear);
			const int   margin = turn.active ? 24 : separate ? 14 : 8;
			const int   left   = std::max(1, std::min(a.left, b.left) - margin),
						right  = std::min(size - 2, std::max(a.right, b.right) + margin);
			const int   top    = std::max(1, std::min(a.top, b.top) - margin),
						bottom = std::min(size - 2, std::max(a.bottom, b.bottom) + margin);
			const Point centre = a.centre + (b.centre - a.centre) * t;
			const float radius = std::max(
					3.f, float(std::max(a.bottom, b.bottom) - std::min(a.top, b.top) + std::max(a.right, b.right)
							   - std::min(a.left, b.left))
								 * .25f);
			const bool stride = first % 10 == 1 && last % 10 == 2;
			Landmarks  ma = marks(first), mb = marks(last);
			if (separate) {
				int pin = 0;
				if (profile.shape == 523 || profile.shape == 754) {
					pin = 2;
				} else if (profile.shape == 514 || profile.shape == 460) {
					pin = 4;
				} else if (first < 10 && (profile.shape == 302 || profile.shape == 449)) {
					pin = 3;
				}
				ma.joint[pin] = start.pivot;
				mb.joint[pin] = end.pivot;
			}
			const Warp warp(ma, mb, t, guides(profile.shape), step, profile.body == Body::Upright, stride || passing);
			const int  base = first / 10 * 10;
			Point      adjust{};
			if (passing) {
				adjust = ((marks(base + 1).joint[0] + marks(base + 2).joint[0]) * .5f - marks(base).joint[0]) * t;
			}
			Outline edge;
			int     solid = 0;
			for (int y = top; y <= bottom; ++y) {
				for (int x = left; x <= right; ++x) {
					Point p{float(x), float(y)};
					if (turn.active) {
						p = turn.inverse(p);
					}
					if (turn.amount != 0) {
						p = turn.align(p);
					}
					const float axis    = (centre.y - p.y) / radius;
					const float h       = ((centre.x - p.x) + (centre.y - p.y)) * .5f / radius;
					const float high    = gait::ease(.6f + h);
					const bool  upright = profile.body == Body::Upright;
					const float lift    = profile.body == Body::Floating ? 1.f : upright ? high : std::clamp(.65f + h, .1f, 1.f);
					p                   = p - bob * lift - adjust * high;
					if (upright) {
						p = p - Point{1, -1} * (sway * (high - .32f));
					} else {
						p.x -= sway * std::clamp(axis, -1.f, 1.f);
					}
					const Point layer_point = p;
					Point       d{};
					if (first != last) {
						d = flow->at(p);
						d = flow->at(p + d * (.5f - t));
						Point       arc{};
						const Point local = d;
						warp.guide(p, d, arc);
						if (rearing) {
							legs_a.guide(legs_b, t, p, d);
						}
						if (stride && profile.shape == 460 && first == 11) {
							// Ribs and skull share the same displacement in the front view.
							const float w = gait::ease((52 - p.x) / 8) * gait::ease((p.y - 24) / 7) * gait::ease((65 - p.y) / 13);
							d             = d + (Point{-7, -1} - d) * w;
						}

						if (tails[first] && tails[last]) {
							tails[first]->guide(*tails[last], t, p, d, arc);
						}
						if (!stride && !passing && profile.body == Body::Upright) {
							// The wrists may travel across a stationary face or tunic.
							// Leave matching stationary pixels anchored to the patch field.
							const int   k         = y * size + x;
							const float influence = a.pix[k] != clear && a.pix[k] == b.pix[k] ? .08f : .65f;
							d                     = local + (d - local) * influence;
							arc                   = arc * influence;
						}
						p = p - arc;
					}
					Paint paint;

					const float da   = paint.sample(body_a, pal, p - d * t, 1 - t);
					const float db   = first == last ? da : paint.sample(body_b, pal, p + d * (1 - t), t);
					float       dist = da + (db - da) * t;
					auto        over = [&](const Paint& layer, float cover) {
						if (cover > -.1f || cover > dist) {
							paint = layer;
						}
						dist = std::max(dist, cover);
					};
					if (head_layer) {
						Paint       layer;
						const float cover
								= layer.sample(layers[first]->part, pal, face.sample(Point{float(x), float(y)} - turn.muzzle), 1);
						over(layer, cover);
					}
					if (separate) {
						auto overlay = [&](const Key& part_a, const Key& part_b, const Rotation& rot_a, const Rotation& rot_b,
										   Point local) {
							Paint       layer;
							const float left_cover  = layer.sample(part_a, pal, rot_a.sample(local), 1 - t);
							const float right_cover = layer.sample(part_b, pal, rot_b.sample(local), t);
							over(layer, left_cover + (right_cover - left_cover) * t);
						};
						overlay(layers[first]->part, layers[last]->part, from, to, layer_point - pivot);
						if (paws) {
							overlay(*layers[first]->paw, *layers[last]->paw, paw_a, paw_b, layer_point - wrist);
						}
					}
					const int k = y * size + x;
					if (dist < -.95f) {
						continue;
					}
					const uint8_t ink = paint.finish(pal);
					if (ink == clear) {
						continue;
					}
					if (dist >= .95f) {
						out[k] = ink;
						++solid;
					} else {
						edge.add(k, int(64 + dist * 60), ink);
					}
				}
			}
			edge.paint(out, int(std::round(a.area + (b.area - a.area) * t)) - solid);
			reconnect(out, turn.influence > 0 && profile.body == Body::Dragon);
			return out;
		}

		Pixels idle(int face, int local, int phase) {
			const float f      = phase * (2 * gait::pi / swing::breaths);
			const float breath = .5f * (1 - std::cos(f));
			const float lift   = (profile.body == Body::Floating ? 1.55f : .27f + .38f * profile.lift) * breath;
			if (hind && local == 0 && (face & 1)) {
				return walk(gait::Motion(face).pose);
			}
			const int   k      = key(face, local);
			return tween(k, k, 0, {-lift, -lift}, profile.sway * .36f * std::sin(f));
		}

		Pixels attack(int face, int from, int to, int step, int mode) {
			const float t     = float(step) / swing::steps;
			const float arc   = 4 * t * (1 - t);
			const float reach = (mode == 2 ? .62f : .36f) * profile.lift * arc;
			const float sign  = face == 2 || face == 4 ? 1.f : -1.f;
			const float lunge = (to == 6 || to == 9) ? sign * reach : -sign * reach * .4f;
			return tween(key(face, from), key(face, to), (.72f * t + .28f * gait::ease(t)), {-.3f * reach, lunge - .3f * reach});
		}

		// During pivots two adjacent views can overlap briefly. Interpolate
		// their contours and snap once to the animal's palette.
		Pixels join(const Pixels& a, const Pixels& b, float t, Point centre = {}, bool dragon_turn = false) {
			if (t <= 0) {
				return a;
			}
			if (t >= 1) {
				return b;
			}
			gait::Field da, db;
			gait::distance_field(a, da);
			gait::distance_field(b, db);
			Pixels out;
			out.fill(clear);
			// Match the projected area as the two views exchange visibility.
			// A plain zero crossing can lose a whole tail or keep both sets
			// of feet when many boundary pixels tie at half a turn.
			// At a stop, changing the width of the tail should not remove
			// pixels from the feet. Rank the contour separately in each
			// quadrant of the stance. A turning pose can supply a centre
			// in screen coordinates after reflection.
			enum class Coverage {
				Both,
				Leaving,
				Arriving
			};
			auto region = [&](int x0, int y0, int x1, int y1, Coverage coverage) {
				Outline edge;
				int     only_a = 0, only_b = 0;
				for (int y = y0; y < y1; ++y) {
					for (int x = x0; x < x1; ++x) {
						const int i = y * size + x;
						if ((coverage == Coverage::Leaving && a[i] == clear) || (coverage == Coverage::Arriving && a[i] != clear)) {
							continue;
						}
						if (a[i] == b[i]) {
							out[i] = a[i];
							continue;
						}
						if (a[i] != clear && b[i] != clear) {
							out[i] = pal.closest(pal.rgb[a[i]] * (1 - t) + pal.rgb[b[i]] * t);
							continue;
						}
						only_a += a[i] != clear;
						only_b += b[i] != clear;
						auto contour = [&](const gait::Field& d) {
							if (i < size || i >= size * (size - 1) || i % size == 0 || i % size == size - 1) {
								return std::clamp(float(d[i]), -6.f, 6.f);
							}
							const float nearby = float(d[i - 1] + d[i + 1] + d[i - size] + d[i + size]) * .25f;
							return std::clamp(.65f * d[i] + .35f * nearby, -6.f, 6.f);
						};
						const float score = contour(da) * (1 - t) + contour(db) * t;
						edge.add(i, int(128 + 20 * score), a[i] == clear ? b[i] : a[i]);
					}
				}
				edge.paint(out, int(std::round(only_a * (1 - t) + only_b * t)));
			};
			if (centre.x > 0 && centre.y > 0) {
				const int cx = std::clamp(int(std::round(centre.x)), 0, size);
				const int cy = std::clamp(int(std::round(centre.y)), 0, size);
				for (int j = 0; j < 4; ++j) {
					const int x0 = j & 1 ? cx : 0, x1 = j & 1 ? size : cx;
					const int y0 = j & 2 ? cy : 0, y1 = j & 2 ? size : cy;
					// Runners already have a continuous spine. Keep the two
					// sides of a curling tail in the same contour selection.
					if (profile.body == Body::Runner) {
						region(x0, y0, x1, y1, Coverage::Both);
					} else {
						region(x0, y0, x1, y1, Coverage::Leaving);
						region(x0, y0, x1, y1, Coverage::Arriving);
					}
				}
			} else {
				region(0, 0, size, size, Coverage::Both);
			}
			reconnect(out, dragon_turn);
			return out;
		}

		// Projection changes the apparent angle between painted views.
		// Hooves and horns describe a longer arc around the front.
		float turn_angle(int face, float rest) const {
			auto blend = [rest](float walking, float pivot) {
				return walking + (pivot - walking) * rest;
			};
			switch (profile.body) {
			case Body::Upright:
				return .15f;
			case Body::Floating:
				return (face == 0 || face == 4 ? -1.f : 1.f) * blend(gait::pi * .5f, .83f);
			case Body::Dragon:
				return blend(.33f, face == 2 ? 1.65f : face == 6 ? (profile.shape == 460 ? 1.2f : 1.f) : 1.56f);
			case Body::Hoof: {
				constexpr float angles[] = {1.46f, 2.45f, .74f, .67f};
				return blend(1.15f, angles[face / 2]);
			}
			case Body::Runner:
				return blend(1.28f, profile.shape == 510 ? 1.2f : 1.53f);
			default:
				return gait::pi * .5f;
			}
		}

		struct View {
			bool  mirror;
			float sign, t, phase;
			int   a, b, idle;
			Turn  turn;
		};

		void bind_pivot(View& a, View& b, int face, float yaw, float rest) const {
			const auto* rig = trace_profile() ? &spine : pivot_for(profile.shape);
			if (!rig) {
				return;
			}
			const Point* first    = a.idle >= 10 ? rig->south : rig->north;
			const Point* last     = b.idle >= 10 ? rig->south : rig->north;
			const bool   skeleton = profile.shape == 460;
			const bool   dragon   = profile.shape == 504;
			const bool   mirrored = a.idle == b.idle;
			const bool   head     = mirrored && (skeleton || dragon);
			const bool   round    = profile.shape == 511 || profile.shape == 865;
			a.turn.rigid_core = b.turn.rigid_core = round;
			// Broader weighting shares motion across neighbouring joints.
			float radius_squared = 3;
			if (profile.shape == 511) {
				radius_squared = 8;
			} else if (profile.shape == 865) {
				radius_squared = 35;
			} else if (head) {
				radius_squared = skeleton ? 6.f : face == 2 ? 16.f : 3.f;
			}
			a.turn.radius_squared = b.turn.radius_squared = radius_squared;
			a.turn.influence = b.turn.influence = (skeleton && face == 2 ? .5f : 1.f) * rest;
			if (head) {
				// The skull and horns turn as one piece in front of the
				// rib cage. The pivot follows a shallow arc around the neck.
				const Point eye
						= skeleton ? (face == 2 ? Point{20, 63} : Point{30, 18}) : (face == 2 ? Point{19, 50} : Point{20, 24});
				const float offset = face == 2 ? (skeleton ? 13.f : 7.f) : (skeleton ? 0.f : 1.f);
				const Point centre = gait::flip(eye, true) * (1 - yaw) + eye * yaw + Point{1, 1} * (offset * 4 * yaw * (1 - yaw));
				const float expansion = skeleton ? .03f : face == 2 ? .15f : .09f;
				a.turn.expansion = b.turn.expansion = expansion * 4 * yaw * (1 - yaw) * rest;
				a.turn.eye = b.turn.eye = eye;
				a.turn.muzzle           = gait::flip(centre, true);
				b.turn.muzzle           = centre;
				a.turn.nod              = yaw * gait::pi * .5f;
				b.turn.nod              = (1 - yaw) * gait::pi * .5f;
			}
			auto bind = [&](Point p, Point q, float reach = 1.f, float extension = 0.f) {
				const Point start = gait::flip(a.turn.rotate(p), a.mirror);
				const Point end   = gait::flip(b.turn.rotate(q), b.mirror);
				Point       goal  = start + (end - start) * yaw;
				if (extension > 0) {
					// Let the tail straighten before its curl changes sides.
					const Point mid{extension, extension};
					goal = goal + (mid - (start + end) * .5f) * (4 * yaw * (1 - yaw));
				}
				for (View* v : {&a, &b}) {
					auto&       m      = v->turn;
					const Point source = v == &a ? start : end;
					const Point shift  = (goal - source) * reach;
					const Point target = reach == 1.f ? goal : source + shift;
					m.pins[m.count++]  = {gait::flip(target, v->mirror), gait::flip(shift, v->mirror)};
				}
			};
			if (skeleton && mirrored) {
				// Opposite hip sockets exchange sides under reflection.
				const Point left  = face == 2 ? Point{32, 37} : Point{28, 51};
				const Point right = face == 2 ? Point{53, 37} : Point{52, 55};
				bind(right, left);
				bind(left, right);
			}
			const int neck = head ? (dragon && face == 2 ? 3 : 2) : 0;
			for (int i = neck; i < Pivot::capacity && first[i].x; ++i) {
				int j = i;
				if (profile.shape == 511) {
					constexpr int fan[Pivot::capacity] = {0, 1, 5, 4, 3, 2, 9, 8, 7, 6, 10, 11};
					j                                  = fan[i];
				} else if (profile.shape == 865 && i >= 2 && i < 8) {
					// Reverse the leg order on each side on a quarter turn.
					j = a.idle == b.idle ? 9 - i : (i <= 4 ? 6 - i : 12 - i);
				}

				if (skeleton && mirrored && i == 9) {
					continue;    // Replaced by the two hip sockets above.
				}
				float extension = 0;
				if (dragon && mirrored && i >= 6 && i <= 10) {
					if (face == 2) {
						// Follow the outside of the loop, in reversed order.
						j = 16 - i;
					} else {
						constexpr float tail[] = {56, 61, 66, 71, 74};
						extension              = tail[i - 6];
					}
				}
				// A far hind leg stays behind the torso at the handoff.
				const float reach = dragon && mirrored && i == 11 ? .3f : 1.f;
				bind(first[i], last[j], reach, extension);
				if (profile.shape == 865 && i >= 2 && i < 8) {
					constexpr Point north[] = {{63, 50}, {63, 54}, {63, 59}, {46, 55}, {45, 54}, {47, 49}};
					constexpr Point south[] = {{63, 54}, {63, 58}, {63, 63}, {46, 62}, {44, 58}, {46, 54}};
					bind((a.idle == 10 ? south : north)[i - 2], (b.idle == 10 ? south : north)[j - 2]);
				}
				if (profile.shape == 511 && i >= 2 && i <= 5) {
					constexpr Point bases[] = {{54, 42}, {54, 49}, {41, 51}, {37, 45}};
					bind(bases[i - 2], bases[j - 2]);
				}
			}
		}

		Pixels walk(const gait::Pose& pose, bool guard = false) {
			if (hind && !guard) {
				// At a cardinal stop the engine resumes the exact RLE frame.
				// Ease the moving legs into that stance as the animal brakes.
				auto mix = [&](const Pixels& a, const Pixels& b, float weight) {
					return join(a, b, weight, {48, 46});
				};
				const int   axis   = int(std::round(pose.direction * .5f));
				const float settle = gait::ease((pose.rest - .74f) / .26f) * gait::ease(1 - 2 * std::abs(pose.direction - 2 * axis));
				auto        rest   = [&] {
					const int face   = (axis % 4 + 4) % 4 * 2;
					Pixels    pixels = keys[key(face, 0)]->pix;
					if (face == 2 || face == 6) {
						swing::reflect(pixels);
					}
					return pixels;
				};
				if (settle == 1) {
					return rest();
				}
				auto pixels = hind->project(pal, *keys[10], profile.stride, pose, mix);
				if (settle > 0) {
					pixels = mix(pixels, rest(), settle);
				}
				if (pose.rest > 0 || pose.direction != std::round(pose.direction)) {
					Hind::close_corners(pixels);
				}
				return pixels;
			}
			const int   sector = int(std::floor(pose.direction * .5f));
			const float yaw    = pose.direction * .5f - sector;
			const int   face   = (sector % 4 + 4) % 4 * 2;
			// Keep a single painted view on a walking diagonal. At rest
			// spread the handoff over the entire quarter turn.
			const float step_weight  = gait::ease(2 * yaw - 1);
			const float pivot_weight = .70f * yaw + .30f * gait::ease(yaw);
			const float weight       = step_weight + (pivot_weight - step_weight) * pose.rest;
			const bool  upright      = profile.body == Body::Upright;
			const float rotation     = turn_angle(face, pose.rest);

			auto prepare = [&](int angle, float bend) {
				const bool  mirror = angle == 2 || angle == 6;
				const float sign   = mirror ? -1.f : 1.f;
				const float beat   = std::clamp(pose.swing * sign, -1.f, 1.f);
				// A nearly linear sweep avoids rushing the paw through mid-stride.
				const float linear = std::acos(beat) / gait::pi;
				const float t      = .79f * linear + .21f * (.5f - .5f * beat);
				const int   a = key(angle, 1), b = key(angle, 2), idle = key(angle, guard ? 3 : 0);
				Turn        turn;
				if (yaw > 0) {
					turn.active = true;
					turn.cs     = std::cos(rotation * bend * sign);
					turn.sn     = std::sin(rotation * bend * sign);
					auto blend  = [&](Point first, Point last, Point still) {
						Point moving = first + (last - first) * t;
						return moving + (still - moving) * pose.rest;
					};
					turn.centre = blend(keys[a]->centre, keys[b]->centre, keys[idle]->centre);
					auto anchor = [&](int i) {
						Point p = blend(marks(a).joint[i], marks(b).joint[i], marks(idle).joint[i]);
						return gait::flip(turn.rotate(p), mirror);
					};
					turn.head  = anchor(0);
					turn.trunk = anchor(1);
				}
				return View{mirror, sign, t, linear, a, b, idle, turn};
			};
			View a = prepare(face, yaw), b = prepare((face + 2) % 8, yaw - 1);
			if (yaw > 0) {
				const Point head  = a.turn.head + (b.turn.head - a.turn.head) * yaw;
				const Point trunk = a.turn.trunk + (b.turn.trunk - a.turn.trunk) * yaw;
				for (View* v : {&a, &b}) {
					Turn&       m      = v->turn;
					const float follow = upright                          ? .48f
										 : profile.body == Body::Floating ? .95f
										 : profile.body == Body::Dragon   ? .36f
																		  : .84f;
					m.face_shift       = gait::flip(head - m.head, v->mirror) * follow;
					m.body_shift       = gait::flip(trunk - m.trunk, v->mirror) * follow;
					m.head             = gait::flip(head, v->mirror);
					m.trunk            = gait::flip(trunk, v->mirror);
				}
				if (pose.rest > 0 && !guard) {
					bind_pivot(a, b, face, yaw, pose.rest);
				}
			}
			auto view = [&](const View& v) {
				const float stride = std::abs(pose.lean) < .00001f ? 0 : pose.lean / 1.55f;
				const float step   = stride * gait::ease((1 - pose.rest) / .15f);
				const float lift   = step * step * profile.lift * (upright ? .38f : .74f);
				const float twist  = profile.sway * step * v.sign * (upright ? .54f : .70f);
				auto        draw   = [&](bool stopped) {
					Turn turn = v.turn;
					if (pose.rest > 0 && pose.rest < 1 && (profile.shape == 502 || profile.shape == 523)) {
						const Point centre = keys[v.a]->centre + (keys[v.b]->centre - keys[v.a]->centre) * v.t;
						// Register both poses before blending to avoid a sudden
						// change of position as the standing outline takes over.
						turn.settle = keys[v.idle]->centre - centre;
						turn.amount = pose.rest - (stopped ? 1.f : 0.f);
						if (profile.shape == 523 && tails[v.idle] && tails[v.a] && tails[v.b]) {
							turn.first = tails[v.a].get();
							turn.last  = tails[v.b].get();
							turn.rest  = tails[v.idle].get();
							turn.phase = v.t;
						}
					}
					if (!stopped && upright && marks(v.a / 10 * 10).joint[5].x != 0) {
						// At the passing position both legs are visible in the rest art.
						// Bring its head up to walking height while keeping the feet down.
						const int   mid      = v.a / 10 * 10;
						const float fraction = 1.f - std::abs(2 * v.phase - 1);
						const float pass     = .65f * fraction + .35f * gait::ease(fraction);
						return tween(v.t <= .5f ? v.a : v.b, mid, pass, {-lift, -lift}, twist, turn, step * v.sign, true);
					}
					return tween(
							stopped ? v.idle : v.a, stopped ? v.idle : v.b, stopped ? 0 : v.t, {-lift, -lift}, twist, turn,
							step * v.sign);
				};
				Pixels result = pose.rest >= 1 ? draw(true) : draw(false);
				if (pose.rest > 0 && pose.rest < 1) {
					// Keep the cow's broad, nearly stationary flank together.
					const Point centre = profile.shape == 500 ? Point{} : keys[v.idle]->centre;
					result             = join(result, draw(true), pose.rest, centre);
				}
				if (v.mirror) {
					swing::reflect(result);
				}
				return result;
			};
			if (weight == 0) {
				return view(a);
			}
			if (weight == 1) {
				return view(b);
			}
			auto  first = view(a);
			Point centre{};
			if (!guard && pose.rest > 0 && (profile.shape == 865 || (profile.body == Body::Dragon && a.idle == b.idle))) {
				centre = (gait::flip(keys[a.idle]->centre, a.mirror) + gait::flip(keys[b.idle]->centre, b.mirror)) * .5f;
				if (profile.shape == 460 && face == 6) {
					// Keep the split on the rib cage of the rear view.
					centre = keys[a.idle]->centre;
				}
			}
			return join(first, view(b), weight, centre, profile.body == Body::Dragon && !guard && pose.rest > 0);
		}
	};
}    // namespace relit::creature
