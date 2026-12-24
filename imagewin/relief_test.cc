/*
 *  Shared surface tests for the desktop and stereo renderers.
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "relief/creature-depth.h"
#include "relief/effect-depth.h"
#include "relief/mountain-depth.h"
#include "relief/rook-depth.h"
#include "relief/soil.h"

#undef NDEBUG
#include <cassert>

int main() {
	using namespace relit;
	// Magic uses the sprite file's numbering. Do not bend maps, scene
	// transitions or ordinary missiles into spell volumes.
	assert(effect_form(17, false, true) == EffectForm::Bolt);
	assert(effect_form(17, false, false) == EffectForm::Missile);
	assert(effect_form(40, false, true) == EffectForm::Flat);
	assert(effect_form(22, false, true) == EffectForm::Flat);
	assert(effect_form(58, true, true) == EffectForm::Flat);
	for (int i = 40; i <= 43; ++i) {
		assert(effect_form(i, true, true) == EffectForm::Bolt);
	}
	{
		const auto bolt = [](int x, int y) { return effect_rise(EffectForm::Bolt, x, y, 320, 193, 319, 192); };
		assert(bolt(319, 192) == 3 && bolt(240, 150) > 30 && bolt(0, 0) > bolt(240, 150));
		assert(effect_rise(EffectForm::Ring, 2, 20, 41, 41, 20, 20) > effect_rise(EffectForm::Ring, 38, 20, 41, 41, 20, 20));
		assert(effect_rise(EffectForm::Orb, 9, 9, 19, 19, 9, 9) > effect_rise(EffectForm::Orb, 18, 9, 19, 19, 9, 9));
		assert(effect_rise(EffectForm::Stars, 3, 5, 6, 8, 3, 5) == effect_rise(EffectForm::Stars, 7, 9, 14, 14, 7, 9));

		// Scroll a spell over an existing effect, with one clipped column,
		// a transparent hole, and a pixel missing from the painted layer.
		uint8 layer[] = {7, 0, 11, 249, 8, 6, 12, 255, 255, 0, 13, 0, 9, 0, 14, 0};
		const uint8 mask[] = {8, 9, 0, 10, 11, 12};
		stamp_effect(layer, 2, 2, 3, 4, {-4, -4, 3, 2, 16, mask});
		assert(layer[1] == 25 && layer[5] == 6 && layer[9] == 0 && layer[13] == 28);
		assert(layer[0] == 7 && layer[2] == 11 && layer[3] == 249 && layer[6] == 12 && layer[7] == 255);
		stamp_effect(layer, 2, 2, 0, 0, {1, 1, 3, 2, 254, mask});
		assert(layer[13] == 255);
		// A translucent field must respect a foreground actor, a spell
		// crossing it, and the original terrain data below both.
		uint8 field[] = {255, 0, 7, 248, 255, 0, 8, 255, 21, 28, 8, 0};
		const uint32 normals[] = {4u << 24, 0, 4u << 24};
		stamp_effect(field, 3, 1, 0, 0, {0, 0, 3, 1, 12, mask, 4}, normals, 3);
		assert(field[1] == 20 && field[2] == 7 && field[3] == 248);
		assert(field[5] == 0 && field[9] == 28);
		assert(effect_rise(EffectForm::Gate, 14, 19, 40, 20, 39, 19) == 1);
		assert(effect_rise(EffectForm::Gate, 14, 4, 40, 20, 39, 19) > 14);
	}
	// The stock and padded Cyclops poses must receive light at the same
	// height. The shoulder clears the collision box, the toe stays down.
	{
		constexpr int stride = 80, pad = 12;
		uint8         body[stride * stride];
		std::fill_n(body, stride * stride, 255);
		for (int y = 20; y <= 64; ++y) {
			for (int x = y - 6; x <= y + 3; ++x) {
				body[y * stride + x] = 180;
			}
		}
		CreatureDepth padded, cropped;
		padded.build(body, stride, stride, stride, 68, 68, 24, 24, 20, Relief::Cyclops);
		cropped.build(body + pad * (stride + 1), stride, 56, 56, 56, 56, 24, 24, 20, Relief::Cyclops);
		assert(padded.height[32 * stride + 32] > 28);
		assert(padded.height[62 * stride + 62] == 0);
		assert(padded.peak <= 44 && padded.opaque == 450);
		for (int y = 0; y < cropped.h; ++y) {
			for (int x = 0; x < cropped.w; ++x) {
				const int i = y * cropped.w + x, j = (y + pad) * stride + x + pad;
				assert(cropped.height[i] == padded.height[j]);
				assert(cropped.normals[i] == padded.normals[j]);
			}
		}
	}
	// A clipped span still uses the original sprite coordinates. Keep the
	// actor flags and emissive channels, including after a change of lift.
	uint8         pixels[32 * 32] = {};
	CreatureDepth crown;
	crown.build(pixels, 32, 32, 32, 31, 31, 16, 16, 8, Relief::Crown);
	assert(crown.peak > 8);
	CreaturePose pose{&crown, 4, 8};
	auto         box  = Gbuf_stamp::object_box(0, 0, 3, 2, 2, 2, 0);
	uint32       g[2] = {0x06100000, 0x06100000}, n[2] = {0x12340000, 0x12340000};
	assert(pose.stamp(box, g, n, 14, 18, 2));
	for (int k = 0; k < 2; k++) {
		const int at = 10 * 32 + 10 + k;
		assert((g[k] & 255) == unsigned(box.za + crown.height[at]));
		assert((g[k] >> 16) == 0x0610);
		assert(n[k] == (0x12340000u | crown.normals[at]));
	}
	assert(!pose.stamp(box, g, n, 3, 18, 2));
	for (bool right : {false, true}) {
		auto foot = rook_foot(32, 32, false, right, [](int x, int y) {
			return x >= 2 && x <= 29 && y >= 5;
		});
		assert(foot.y == 5 && (right ? foot.x > 16 : foot.x < 16));
	}

	// A raised iron strip running diagonally down a door. Turning the
	// same door through 90 degrees swaps the two normal components.
	{
		constexpr int size = 22, stride = 24;
		uint8 palette[768] = {68, 52, 44, 125, 125, 125};
		uint8 south[size * stride] = {}, east[size * stride] = {};
		for (int y = 0; y < size; ++y) {
			for (int x = 0; x < size; ++x) {
				const uint8 ink = x == y + 2 ? 1 : (x == y + 5 ? 255 : 0);
				south[y * stride + x] = east[x * stride + y] = ink;
			}
		}
		CreatureDepth a, b;
		a.build(south, stride, size, size, 27, 15, 32, 8, 20, Relief::Door, 255, 0, palette);
		b.build(east, stride, size, size, 15, 27, 8, 32, 20, Relief::Door, 255, 0, palette);
		assert(a.normals_only && a.opaque == b.opaque && a.peak == b.peak);
		const int row = 8 * size;
		assert((a.normals[row + 9] & 255) < 128 && (a.normals[row + 11] & 255) > 128);
		assert(!a.normals[row + 13] && a.height[row + 9] == 8);
		for (int x = 6; x <= 14; ++x) {
			const auto lhs = a.normals[row + x], rhs = b.normals[x * size + 8];
			assert((lhs & 255) == (rhs >> 8) && (lhs >> 8) == (rhs & 255));
		}
		CreaturePose door{&a, 100, 30};
		const auto stamp = Gbuf_stamp::object_box(127, 45, 3, 4, 1, 5, Gbuf::Door);
		uint32 face = Gbuf::pack(20, 13, Gbuf::Door | Gbuf::Face_south, Gbuf::Solid);
		const auto before = face;
		uint32 nrm = 0x0d088080;
		assert(door.stamp(stamp, &face, &nrm, 109, 38, 1));
		assert(face == before && nrm == (0x0d080000u | a.normals[row + 9]));
		assert(!door.stamp(stamp, &face, &nrm, 99, 38, 1));
	}

	// A uniform wall must have no seam at a frame boundary. Only the
	// opaque part of the window gets a normal and the mapped finish.
	{
		uint8 palette[768] = {70, 65, 60, 160, 150, 140};
		uint8 art[32 * 24] = {};
		const int row = 10 * 32;
		art[row + 7] = 1;
		art[row + 12] = 251;
		CreatureDepth map;
		for (auto kind : {Relief::Wall, Relief::Fortress, Relief::Pillar, Relief::Fence, Relief::Crate, Relief::BridgeRail,
						  Relief::Shutter, Relief::Window}) {
			map.build(art, 32, 32, 24, 31, 23, 32, 8, 20, kind, 250, 0, palette);
			assert(map.normals_only && map.opaque == 32 * 24 - 1);
			if (kind == Relief::Wall || kind == Relief::Fortress || kind == Relief::BridgeRail) {
				assert(map.normals[row] == map.normals[row + 4]);
			}
			assert((map.normals[row + 6] & 255) < 128 && (map.normals[row + 8] & 255) > 128);
			assert(map.normals[row + 12] == 0);
		}
		const auto stamp = Gbuf_stamp::object_box(31, 23, 3, 4, 1, 5, 0);
		const auto face = Gbuf::pack(20, 13, Gbuf::Face_south, Gbuf::Solid);
		uint32 faces[] = {face, face}, glass[] = {0x0d088080, 0x0d088080};
		CreaturePose window{&map, 0, 0};
		assert(window.stamp(stamp, faces, glass, 11, 10, 2));
		assert(faces[0] == (face | (uint32(Gbuf::Mapped) << 24)) && faces[1] == face);
		assert(glass[0] == (0x0d080000u | map.normals[row + 11]) && glass[1] == 0x0d088080);

		// The curved barrel swaps axes across the front. Its open and
		// closed rims tilt in opposite directions.
		const auto a = barrel_normal(16, 10, 21, 21, 8, false, 0, 0);
		const auto b = barrel_normal(10, 16, 21, 21, 8, false, 0, 0);
		assert((a & 255) == (b >> 8) && (a >> 8) == (b & 255) && a != b);
		assert((barrel_normal(11, 6, 21, 21, 8, false, 0, 0) & 255) > 128);
		assert((barrel_normal(11, 6, 21, 21, 8, true, 0, 0) & 255) < 128);
	}

	// A mattress in either direction has two distinct pillows. The quilt
	// is drawn one lift above the mattress and must stay thin.
	{
		uint8 art[45 * 31] = {};
		CreatureDepth bed, other, quilt;
		bed.build(art, 45, 45, 31, 44, 30, 40, 24, 4, Relief::Bed);
		other.build(art, 31, 31, 45, 30, 44, 24, 40, 4, Relief::Bed, 255, 32);
		quilt.build(art, 45, 45, 31, 40, 26, 40, 24, 4, Relief::Quilt, 255, 3);
		assert(bed.height[5 * 45 + 4] > bed.height[12 * 45 + 4]);
		assert(bed.height[18 * 45 + 4] > bed.height[12 * 45 + 4]);
		assert(quilt.peak <= 3 && bed.peak > quilt.peak);
		for (int y = 0; y < 31; ++y) {
			for (int x = 0; x < 45; ++x) {
				assert(bed.height[y * 45 + x] == other.height[x * 31 + y]);
			}
		}
	}

	// A figure with a gap between the wings, and a slab with an object
	// resting at its original lift. Preserve the underlying pixels in gaps.
	{
		uint8 art[32 * 32] = {};
		art[6 * 32 + 16] = 255;
		CreatureDepth figure;
		figure.build(art, 32, 32, 32, 31, 31, 16, 16, 16, Relief::Statue);
		assert(figure.height[6 * 32 + 12] > figure.height[24 * 32 + 24]);
		assert(figure.height[31 * 32 + 14] == 0 && !figure.normals[6 * 32 + 16]);
		CreaturePose statue{&figure, 0, 0};
		const auto stamp = Gbuf_stamp::object_box(31, 31, 3, 2, 2, 4, 0);
		uint32 faces[] = {0, 0x12345678}, shading[] = {0x13000000, 0x12345678};
		assert(statue.stamp(stamp, faces, shading, 15, 6, 2));
		assert((faces[0] & 255) == unsigned(stamp.za + figure.height[6 * 32 + 15]));
		assert((faces[0] >> 24) == Gbuf::Mapped && (shading[0] >> 16) == 0x1300);
		assert(faces[1] == 0x12345678 && shading[1] == 0x12345678);
		CreatureDepth slab, marker;
		slab.build(art, 32, 32, 16, 31, 15, 24, 8, 8, Relief::Altar);
		assert(slab.height[4 * 32 + 8] == 8 && slab.height[15 * 32 + 8] == 0);
		marker.build(art, 32, 24, 15, 22, 14, 16, 8, 8, Relief::Tombstone, 255, 1);
		assert(marker.height[2 * 24 + 6] > marker.height[11 * 24 + 6] && !marker.height[14 * 24 + 6]);
	}

	// The torso projects beyond the wings at equal projected height.
	// Reflected art has the same profile and the base stays grounded.
	{
		CreatureDepth carved, mirror, serpent, fragments;
		carved.build(pixels, 32, 32, 32, 31, 31, 16, 16, 16, Relief::Statue);
		mirror.build(pixels, 32, 32, 32, 31, 31, 16, 16, 16, Relief::Statue, 255, 32);
		assert(carved.height[14 * 32 + 14] > carved.height[27 * 32 + 1]);
		for (int x = 0; x < 32; ++x) {
			assert(!carved.height[31 * 32 + x]);
			for (int y = 0; y < 32; ++y) {
				assert(carved.height[y * 32 + x] == mirror.height[x * 32 + y]);
			}
		}
		serpent.build(pixels, 32, 32, 32, 31, 31, 24, 24, 28, Relief::Serpent);
		fragments.build(pixels, 32, 32, 32, 31, 31, 24, 24, 28, Relief::Shattered, 255, 7);
		assert(serpent.peak > 20 && fragments.peak <= 7);
	}
	// The surface of the water stays at two lifts as the highlights
	// animate. Only the rim rises above it. Test the separate SI arc too.
	{
		uint8 pool[32 * 32] = {};
		CreatureDepth rim, arc, rings;
		for (int ink : {76, 86, 224, 231}) {
			pool[12 * 32 + 12] = ink;
			rim.build(pool, 32, 32, 32, 31, 31, 32, 32, 8, Relief::Basin);
			assert(rim.height[12 * 32 + 12] == 8);
			assert(rim.height[25 * 32 + 25] > 8 && !rim.height.back());
			assert(rim.sculpted);
		}
		arc.build(pool, 32, 32, 16, 31, 15, 40, 16, 8, Relief::Spout);
		rings.build(pool, 32, 32, 16, 31, 15, 40, 16, 8, Relief::Spout, 255, 12);
		assert(arc.height[8 * 32 + 21] > arc.height[8 * 32 + 30]);
		assert(rings.peak == 1);
	}

	// Fabric folds run down the diagonal of each projected curtain.
	// A gap between panels must leave the visible background untouched.
	{
		constexpr int w = 54, h = 23;
		uint8 south[w * h] = {}, east[w * h] = {};
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				if (x < y || x >= y + 32 || (y >= 10 && std::abs(x - y - 16) < 3)) {
					south[y * w + x] = east[x * h + y] = 255;
				}
			}
		}
		for (auto kind : {Relief::Curtain, Relief::Tapestry, Relief::Banner}) {
			CreatureDepth a, b;
			a.build(south, w, w, h, 52, 24, 32, 8, 20, kind);
			b.build(east, h, h, w, 24, 52, 8, 32, 20, kind, 255, 32);
			assert(a.peak >= 20 && a.peak <= 24 && a.opaque == b.opaque);
			assert(a.height[2 * w + 10] > a.height[14 * w + 22]);
			assert(!a.normals[14 * w + 30]);
			assert(a.normals[14 * w + 20] != a.normals[14 * w + 24]);
			for (int y = 0; y < h; ++y) {
				for (int x = 0; x < w; ++x) {
					assert(a.height[y * w + x] == b.height[x * h + y]);
					const auto n1 = a.normals[y * w + x], n2 = b.normals[x * h + y];
					assert((n1 >> 8) == (n2 & 255) && (n1 & 255) == (n2 >> 8));
				}
			}
		}
	}

	// The ladder and worktable shape numbers are reused in Serpent Isle.
	assert(furniture_profile(705, 0, false) == Relief::Ladder);
	assert(furniture_profile(705, 0, true) == Relief::Book);
	assert(furniture_profile(714, 0, true) == Relief::None);
	assert(furniture_profile(1001, 0, true) == Relief::None);
	assert(furniture_profile(292, 18, false) == Relief::None);
	assert(furniture_profile(873, 35, false) == Relief::Seat);
	assert(furniture_profile(240, 0, false) == Relief::None);
	assert(furniture_profile(240, 0, true) == Relief::Stairwell);
	assert(furniture_profile(840, 0, false) == Relief::None);
	{
		// Five separate treads. A rounded lip must not reduce the middle
		// of the walking surface or carry the top down the whole riser.
		for (int z = 4; z <= 20; z += 4) {
			CreatureDepth step;
			step.build(pixels, 32, 32, z + 8, 31, z + 7, 24, 8, z, Relief::Step);
			assert(step.peak == z && step.height[4 * 32 + 8] == z);
			assert(step.height[(z + 7) * 32 + 8] == 0);
			assert(step.normals[4 * 32 + 8] != step.normals[7 * 32 + 8]);
		}
		CreatureDepth lid, turned, rope, book, rug;
		lid.build(pixels, 32, 22, 15, 21, 17, 16, 16, 4, Relief::Chest);
		turned.build(pixels, 32, 15, 22, 17, 21, 16, 16, 4, Relief::Chest, 255, 1);
		for (int y = 0; y < 15; ++y) {
			for (int x = 0; x < 22; ++x) {
				assert(lid.height[y * 22 + x] == turned.height[x * 15 + y]);
			}
		}
		assert(lid.height[4 * 22 + 7] > lid.height[1 * 22 + 7]);
		assert(lid.height[4 * 22 + 2] > lid.height[4 * 22 + 5]);
		assert(lid.height[9 * 22 + 8] > lid.height[9 * 22 + 5]);
		rope.build(pixels, 32, 22, 15, 22, 14, 16, 8, 4, Relief::Ladder);
		assert(rope.height[4 * 22 + 8] > rope.height[5 * 22 + 8]);
		book.build(pixels, 32, 21, 11, 20, 10, 16, 8, 4, Relief::Book);
		assert(book.height[5 * 21 + 5] > book.height[5 * 21 + 10]);
		rug.build(pixels, 32, 32, 32, 31, 31, 32, 32, 0, Relief::Rug);
		assert(rug.peak <= 2 && rug.height[0] < rug.height[4 * 32 + 4]);
		for (Relief r : {Relief::Table, Relief::Desk, Relief::Shelf, Relief::Seat}) {
			CreatureDepth furniture;
			uint8 art[24 * 24] = {};
			art[22 * 24 + 11] = 255;
			furniture.build(art, 24, 24, 24, 23, 23, 16, 16, 8, r);
			assert(furniture.sculpted && !furniture.normals[22 * 24 + 11]);
			assert(furniture.height[3 * 24 + 8] > furniture.height[21 * 24 + 8]);
			assert(furniture.normals[8] != furniture.normals[3 * 24 + 8]);
		}
	}

	// Props share shape numbers with unrelated objects in the other game.
	assert(furniture_profile(754, 1, false) == Relief::Vessel);
	assert(furniture_profile(754, 1, true) == Relief::None);
	assert(furniture_profile(388, 1, false) == Relief::Utensil);
	assert(furniture_profile(388, 1, true) == Relief::None);
	assert(furniture_profile(506, 1, true) == Relief::Harp);
	assert(furniture_profile(691, 1, true) == Relief::None);
	assert(furniture_profile(307, 1, false) == Relief::Fixture);
	assert(furniture_profile(404, 1, false) == Relief::None);
	{
		auto support_box = Gbuf_stamp::object_box(23, 9, 2, 1, 1, 2, 0);
		uint32 surface[2] = {}, normal[2] = {};
		for (Relief r : {Relief::Harp, Relief::Picture, Relief::Book}) {
			CreatureDepth a, b;
			a.build(pixels, 32, 24, 10, 23, 9, 16, 8, 8, r);
			b.build(pixels, 32, 10, 24, 9, 23, 8, 16, 8, r, 255, 32);
			for (int y = 0; y < 10; ++y) {
				for (int x = 0; x < 24; ++x) {
					assert(a.height[y * 24 + x] == b.height[x * 10 + y]);
				}
			}
			if (r == Relief::Book) {
				assert(a.peak <= 2 && !a.mounted);
				continue;
			}
			CreaturePose prop{&a, 0, 0};
			const uint32 wall = Gbuf::pack(15, 9, Gbuf::Face_south, Gbuf::Solid);
			assert(prop.stamp(support_box, surface, normal, 9, 4, 1, &wall));
			assert((surface[0] & 255) == 16 || (surface[0] & 255) == 17);
			if (r == Relief::Harp) {
				assert(prop.stamp(support_box, surface, normal, 9, 9, 1, &Gbuf::ground_pixel));
				assert((surface[0] & 255) == 8);
			}
		}
		uint8 art[12 * 12] = {}, palette[768] = {};
		art[0] = 255;
		art[13] = 1;
		palette[3] = 255;
		CreatureDepth bottle, lamp, plate;
		bottle.build(art, 12, 12, 12, 11, 11, 8, 8, 4, Relief::Vessel);
		assert(!bottle.normals[0] && bottle.peak > 6 && !bottle.height.back());
		assert(bottle.normals[25] != bottle.normals[14]);
		plate.build(art, 12, 12, 12, 11, 11, 8, 8, 4, Relief::Dish);
		assert(plate.height[17] > plate.height[65]);
		lamp.build(art, 12, 12, 12, 11, 11, 8, 8, 4, Relief::Fixture, 255, 0, palette);
		assert(lamp.light_x == -9.5f && lamp.light_y == -9.5f && lamp.light_z == lamp.height[13]);
		CreaturePose source{&lamp, 0, 0};
		support_box.glow = 36;
		assert(source.stamp(support_box, surface, normal, 1, 1, 2));
		assert((normal[0] >> 16) == 36 && !(normal[1] >> 16));
	}

	// Loose containers share the same maps on the floor and on a table.
	assert(furniture_profile(801, 1, true) == Relief::Backpack);
	assert(furniture_profile(802, 33, false) == Relief::Bag);
	assert(furniture_profile(803, 0, false) == Relief::Basket);
	assert(furniture_profile(810, 6, false) == Relief::WateringCan);
	assert(furniture_profile(810, 8, true) == Relief::Bucket);
	assert(furniture_profile(810, 9, true) == Relief::None);
	assert(furniture_profile(434, 1, true) == Relief::None);
	assert(furniture_profile(656, 0, false) == Relief::WinePress);
	assert(furniture_profile(656, 1, false) == Relief::WineTub);
	assert(furniture_profile(656, 2, true) == Relief::None);
	assert(furniture_profile(740, 0, false) == Relief::None);
	assert(furniture_profile(740, 13, true) == Relief::WinePress);
	for (int shape : {810, 995}) {
		const int w = shape == 810 ? 12 : 25;
		const int centre = shape == 810 ? 4 : 9;
		const int rim = centre * w + 1, middle = centre * w + centre;
		CreatureDepth empty, full;
		const auto kind = furniture_profile(shape, 0, false);
		empty.build(pixels, 32, w, w, w - 1, w - 1, 8, 8, 4, kind);
		full.build(pixels, 32, w, w, w - 1, w - 1, 8, 8, 4, kind, 255, 1);
		assert(empty.height[middle] < full.height[middle]);
		assert(full.height[middle] < full.height[rim] && full.height[rim] == empty.height[rim]);
		assert(empty.sculpted && !empty.normals_only && !empty.height.back());
		if (kind == Relief::Cauldron) {
			assert(!empty.height[24 * w + 11]);    // Far foot.
		}
		CreaturePose item{&empty, 0, 0};
		for (int lift : {0, 2}) {
			auto support = Gbuf_stamp::object_box(w - 1, w - 1, lift, 1, 1, 1, 0);
			uint32 surface = 0, normal = 0;
			assert(item.stamp(support, &surface, &normal, centre, centre, 1));
			assert(int(surface & 255) == 4 * lift + empty.height[middle]);
			assert(item.stamp(support, &surface, &normal, w - 1, w - 1, 1));
			assert(int(surface & 255) == 4 * lift);
		}
	}
	{
		uint8 art[57 * 57] = {};
		for (int shape : {258, 434}) {
			const int w = shape == 258 ? 45 : 57, h = shape == 258 ? 57 : 37;
			CreatureDepth a, b;
			const auto kind = furniture_profile(shape, 0, false);
			a.build(art, 57, w, h, w - 1, h - 1, 16, 16, 16, kind);
			b.build(art, 57, h, w, h - 1, w - 1, 16, 16, 16, kind, 255, 32);
			assert(a.peak > 16 && !a.height.back());
			if (kind == Relief::Cask) {
				assert(a.height[21 * w + 56] > 0);    // Tap extends past the base.
			}
			for (int y = 0; y < h; ++y) {
				for (int x = 0; x < w; ++x) {
					assert(a.height[y * w + x] == b.height[x * h + y]);
				}
			}
		}
		// The SI press grows a row and a column at the far side as
		// the mechanism turns. Its base and hopper stay registered.
		CreatureDepth still, turning;
		still.build(art, 57, 41, 41, 40, 40, 24, 24, 8, Relief::WinePress);
		turning.build(art, 57, 42, 42, 41, 41, 24, 24, 8, Relief::WinePress, 255, 2);
		for (int y = 0; y < 41; ++y) {
			for (int x = 0; x < 41; ++x) {
				assert(still.height[y * 41 + x] == turning.height[(y + 1) * 42 + x + 1]);
			}
		}
	}

	// Farm goods are specific to BG. The instruments and textile
	// equipment are shared, with two extra poses in SI.
	assert(furniture_profile(677, 0, false) == Relief::WheatSack);
	assert(furniture_profile(677, 0, true) == Relief::None);
	assert(furniture_profile(1023, 5, false) == Relief::Hay);
	assert(furniture_profile(1023, 0, true) == Relief::None);
	assert(furniture_profile(690, 0, true) == Relief::Xylophone);
	assert(furniture_profile(690, 1, false) == Relief::None);
	assert(furniture_profile(690, 34, true) == Relief::InstrumentStand);
	assert(furniture_profile(261, 15, true) == Relief::Loom);
	assert(furniture_profile(261, 16, false) == Relief::None);
	assert(furniture_profile(651, 3, true) == Relief::SpinningWheel);
	assert(furniture_profile(689, 1, false) == Relief::Harpsichord);
	assert(furniture_profile(949, 2, true) == Relief::WinchDrum);
	assert(furniture_profile(950, 32, false) == Relief::WinchDrum);
	{
		for (Relief r : {Relief::Hay, Relief::WheatSack}) {
			CreatureDepth mound;
			mound.build(pixels, 32, 32, 28, 31, 27, 16, 16, 8, r);
			assert(mound.sculpted && !mound.height.back());
			assert(mound.height[13 * 32 + 14] > mound.height[13 * 32 + 1]);
		}
		uint8 art[44 * 44] = {};
		const int thread = 12 * 44 + 12;
		art[thread] = 38;
		art[thread + 1] = 255;
		CreatureDepth loom, shuttle;
		loom.build(art, 44, 39, 44, 38, 43, 24, 32, 12, Relief::Loom);
		art[thread] = 11;
		shuttle.build(art, 44, 39, 44, 38, 43, 24, 32, 12, Relief::Loom, 255, 3);
		assert(!loom.normals[12 * 39 + 13]);
		assert(loom.height[12 * 39 + 12] < shuttle.height[12 * 39 + 12]);
		assert(loom.height[12 * 39 + 4] == shuttle.height[12 * 39 + 4]);
		assert(!loom.height[43 * 39 + 15] && !loom.height[43 * 39 + 37]);
		art[thread + 1] = 0;
		const struct { int shape, w, h; } instruments[] = {
				{651, 36, 22}, {689, 30, 31}, {690, 28, 16}, {949, 33, 25}, {950, 25, 33}};
		for (auto [shape, w, h] : instruments) {
			CreatureDepth a, b;
			a.build(art, 44, w, h, w - 1, h - 1, 16, 16, 8, furniture_profile(shape, 0, false));
			b.build(art, 44, h, w, h - 1, w - 1, 16, 16, 8, furniture_profile(shape, 32, false), 255, 32);
			for (int y = 0; y < h; ++y) {
				for (int x = 0; x < w; ++x) {
					assert(a.height[y * w + x] == b.height[x * h + y]);
				}
			}
		}
	}

	// Shared IDs and SI's empty trailing frames must not select props
	// from a different game or an adjacent animation.
	assert(prop_profile(789, 0, false) == Relief::SwordStone);
	assert(prop_profile(789, 0, true) == Relief::Assimilator);
	assert(prop_profile(685, 0, true) == Relief::None);
	assert(prop_profile(655, 0, false) == Relief::None);
	assert(prop_profile(577, 7, true) == Relief::None);
	assert(prop_profile(555, 19, true) == Relief::None);
	assert(prop_profile(655, 30, true) == Relief::None);
	assert(prop_profile(1005, 6, true) == Relief::None);
	assert(prop_profile(410, 35, false) == Relief::MiningMachine);
	assert(prop_profile(410, 0, true) == Relief::None);
	{
		uint8 art[68 * 68] = {};
		const struct { int shape, frame, w, h; bool si; } props[] = {
				{410, 2, 64, 62, false}, {711, 7, 40, 48, false}, {1013, 4, 29, 27, false},
				{610, 3, 39, 38, true}, {789, 5, 49, 65, true}, {934, 0, 65, 63, true}};
		for (auto [shape, f, w, h, si] : props) {
			CreatureDepth a, b;
			const auto r = prop_profile(shape, f, si);
			a.build(art, 68, w, h, w - 1, h - 1, 16, 16, 8, r, 255, f);
			b.build(art, 68, h, w, h - 1, w - 1, 16, 16, 8, r, 255, f | 32);
			assert(a.sculpted && a.peak > 8 && !a.height.back());
			for (int y = 0; y < h; ++y) {
				for (int x = 0; x < w; ++x) {
					assert(a.height[y * w + x] == b.height[x * h + y]);
				}
			}
			if (r == Relief::Millstone) {
				assert(a.height[16 * w + 16] > a.height[16 * w + 25]);
				assert(a.height[16 * w + 25] > a.height[42 * w + 25]);
			}
			if (r == Relief::Assimilator) {
				assert(a.height[17 * w + 17] < a.height[13 * w + 25]);
			}
		}
		CreatureDepth sun, cage, legs, torso;
		sun.build(art, 68, 29, 29, 23, 22, 8, 8, 4, Relief::Planet);
		assert(sun.height[14 * 29 + 14] > sun.height[14 * 29 + 1]);
		art[6 * 68 + 7] = 255;
		cage.build(art, 68, 25, 29, 24, 28, 8, 8, 8, Relief::BirdCage);
		assert(!cage.normals[6 * 25 + 7] && cage.normals[6 * 25 + 8]);
		legs.build(art, 68, 33, 41, 36, 40, 16, 16, 16, Relief::Oracle);
		torso.build(art, 68, 48, 39, 40, 43, 16, 16, 16, Relief::Oracle, 255, 1);
		// At screen offset (-28,-30) both sprites cover the same
		// point. Their heights must agree after adding the upper lift.
		const int lower = legs.height[10 * 33 + 8], upper = torso.height[29 * 48 + 28] + 16;
		assert(std::abs(lower - upper) <= 1 && lower > 16 && !torso.height.back());
	}

	// Weapon IDs overlap with other items and even actors in SI.
	assert(weapon_profile(707, 0, false) == Relief::Sword);
	assert(weapon_profile(707, 0, true) == Relief::None);
	assert(weapon_profile(806, 32, true) == Relief::Sword);
	assert(weapon_profile(591, 0, false) == Relief::Dagger);
	assert(weapon_profile(591, 31, true) == Relief::ArrowBundle);
	assert(weapon_profile(548, 1, true) == Relief::Wand);
	assert(weapon_profile(548, 1, false) == Relief::None);
	assert(weapon_profile(615, 1, false) == Relief::Dagger);
	assert(weapon_profile(615, 1, true) == Relief::None);
	assert(weapon_profile(668, 15, false) == Relief::Sword);
	assert(weapon_profile(668, 15, true) == Relief::None);
	assert(weapon_profile(647, 0, true) == Relief::None);
	assert(weapon_profile(885, 0, true) == Relief::None);
	assert(weapon_profile(958, 0, false) == Relief::None);
	assert(weapon_profile(559, 0, true) == Relief::None);
	for (int f = 1; f < 24; ++f) {
		for (int shape : {592, 593, 594, 605, 722, 723}) {
			assert(weapon_profile(shape, f, false) == Relief::None);
			assert(weapon_profile(shape, f | 32, true) == Relief::None);
		}
	}
	{
		// A narrow blade and broad guard. Preserve the silhouette,
		// the reflected pose, tabletop lift and magic glow.
		uint8 art[27 * 9], turned[27 * 9], palette[768] = {};
		for (int y = 0; y < 27; ++y) {
			for (int x = 0; x < 9; ++x) {
				const int radius = y >= 18 && y <= 20 ? 4 : 1;
				const int offset = std::abs(x - 4);
				art[y * 9 + x] = turned[x * 27 + y] = offset > radius ? 255 : offset == radius ? 0 : 240;
			}
		}
		CreatureDepth sword, reflected;
		sword.build(art, 9, 9, 27, 8, 26, 8, 8, 4, Relief::Sword, 255, 0, palette);
		palette[240 * 3] = 255;
		reflected.build(turned, 27, 27, 9, 26, 8, 8, 8, 4, Relief::Sword, 255, 32, palette);
		assert(sword.sculpted && sword.peak <= 4 && !sword.normals[0]);
		assert(sword.height[19 * 9 + 4] > sword.height[8 * 9 + 4]);
		assert(sword.height[8 * 9 + 4] > sword.height[8 * 9 + 3]);
		for (int y = 0; y < 27; ++y) {
			for (int x = 0; x < 9; ++x) {
				assert(sword.height[y * 9 + x] == reflected.height[x * 27 + y]);
			}
		}
		CreaturePose blade{&sword, 0, 0};
		uint32 surface[2] = {}, normal[2] = {0, 0x00550000};
		const auto table = Gbuf_stamp::object_box(8, 26, 2, 1, 1, 1, 0);
		assert(blade.stamp(table, surface, normal, 3, 8, 2));
		assert((surface[0] & 255) == 8 && int(surface[1] & 255) == 8 + sword.height[8 * 9 + 4]);
		assert((normal[1] >> 16) == 0x55);
		CreatureDepth one, bundle;
		one.build(pixels, 32, 18, 24, 17, 23, 8, 8, 4, Relief::ArrowBundle, 255, 24);
		bundle.build(pixels, 32, 18, 24, 17, 23, 8, 8, 4, Relief::ArrowBundle, 255, 31);
		assert(bundle.peak > one.peak);
	}

	// Equipment on the ground, including the two tilted shield poses.
	assert(armour_profile(585, 0, false) == Relief::Boots);
	assert(armour_profile(585, 2, true) == Relief::Shield);
	assert(armour_profile(586, 1, false) == Relief::None);
	assert(armour_profile(638, 0, false) == Relief::Helm);
	assert(armour_profile(638, 0, true) == Relief::Cuirass);
	assert(armour_profile(383, 2, true) == Relief::None);
	assert(armour_profile(578, 35, true) == Relief::None);
	assert(armour_profile(1013, 0, false) == Relief::None);
	{
		CreatureDepth shield, spike, tilted, reflected;
		shield.build(pixels, 32, 15, 15, 14, 14, 8, 8, 4, Relief::Shield);
		spike.build(pixels, 32, 15, 15, 14, 14, 8, 8, 4, Relief::SpikedShield);
		assert(shield.sculpted && shield.height.front() == 0 && spike.peak > shield.peak);
		assert(shield.height[7 * 15 + 7] > shield.height[7 * 15 + 2]);
		tilted.build(pixels, 32, 15, 21, 14, 20, 8, 8, 4, Relief::Shield, 255, 1);
		reflected.build(pixels, 32, 21, 15, 20, 14, 8, 8, 4, Relief::Shield, 255, 33);
		assert(tilted.height[3 * 15 + 7] > tilted.height[17 * 15 + 7]);
		for (int y = 0; y < 21; ++y) {
			for (int x = 0; x < 15; ++x) {
				assert(tilted.height[y * 15 + x] == reflected.height[x * 21 + y]);
			}
		}
	}
	// The joint has a narrow bone and a much deeper roast. Keep its
	// contact point and the two tapered vegetables under reflection.
	assert(furniture_profile(377, 46, true) == Relief::Food);
	assert(furniture_profile(658, 2, false) == Relief::Dough);
	assert(furniture_profile(658, 0, true) == Relief::None);
	assert(furniture_profile(404, 1, true) == Relief::Meal);
	assert(furniture_profile(404, 5, true) == Relief::None);
	{
		CreatureDepth joint, roots, reflected, fruit;
		joint.build(pixels, 32, 20, 11, 19, 10, 8, 8, 4, Relief::Food, 255, 14);
		assert(joint.peak >= 7 && joint.height.back() == 0);
		assert(joint.height[4 * 20 + 14] > joint.height[4 * 20 + 3] + 3);
		roots.build(pixels, 32, 17, 20, 16, 19, 8, 8, 4, Relief::Food, 255, 18);
		reflected.build(pixels, 32, 20, 17, 19, 16, 8, 8, 4, Relief::Food, 255, 50);
		const auto* row = roots.height.data() + 13 * 17;
		assert(row[6] > row[8] && row[9] > row[8] && row[9] > row[11] && row[13] > row[11]);
		for (int y = 0; y < 20; ++y) {
			for (int x = 0; x < 17; ++x) {
				assert(roots.height[y * 17 + x] == reflected.height[x * 20 + y]);
			}
		}
		fruit.build(pixels, 32, 15, 13, 14, 12, 8, 8, 4, Relief::Food, 255, 28);
		assert(fruit.peak >= 8 && fruit.normals[5 * 15 + 3] != fruit.normals[5 * 15 + 10]);
		uint32 surface = 0, normal = 0;
		CreaturePose serving{&joint, 0, 0};
		assert(serving.stamp(box, &surface, &normal, 19, 10, 1));
		assert(int(surface & 255) == box.za);
	}
	assert(fire_profile(561, 0, false) == Relief::None);
	assert(fire_profile(561, 15, true) == Relief::Flame);
	assert(fire_profile(782, 8, false) == Relief::None);
	assert(fire_profile(782, 0, true) == Relief::None);
	assert(fire_profile(992, 0, false) == Relief::None);
	assert(fire_profile(159, 17, true) == Relief::None);
	assert(remains_profile(245, 2, true) == Relief::Skeleton);
	assert(remains_profile(245, 2, false) == Relief::None);
	assert(remains_profile(201, 21, true) == Relief::None);
	assert(remains_profile(202, 3, true) == Relief::Ash);
	assert(remains_profile(202, 4, true) == Relief::Rubble);
	assert(prop_profile(431, 3, true) == Relief::None);
	assert(prop_profile(710, 0, true) == Relief::None);
	assert(prop_profile(734, 13, false) == Relief::None);
	assert(prop_profile(692, 2, false) == Relief::None);
	assert(prop_profile(692, 2, true) == Relief::Lute);
	assert(prop_profile(614, 0, false) == Relief::None);
	assert(prop_profile(614, 0, true) == Relief::MusicPlayer);
	assert(prop_profile(1007, 3, true) == Relief::Fortress);
	assert(prop_profile(1010, 6, true) == Relief::FurnaceGrate);
	assert(prop_profile(1019, 12, true) == Relief::FeedBelt);
	assert(prop_profile(1019, 13, true) == Relief::None);
	{
		CreatureDepth flame, fuel, belt, shards, rubble;
		flame.build(pixels, 32, 16, 20, 15, 19, 8, 8, 4, Relief::Campfire, 255, 4);
		fuel.build(pixels, 32, 16, 20, 15, 19, 8, 8, 4, Relief::Campfire);
		assert(flame.height.back() == 0 && flame.peak > fuel.peak + 5);
		uint32 surface = 0, glow = 0x7f550000;
		CreaturePose fire{&flame, 0, 0};
		assert(fire.stamp(box, &surface, &glow, 6, 6, 1));
		assert((glow >> 16) == 0x7f55 && int(surface & 255) == box.za + flame.height[6 * 16 + 6]);
		uint8 stones[47 * 47] = {};
		CreatureDepth cold, burning, chained;
		cold.build(stones, 47, 47, 47, 41, 41, 32, 32, 8, Relief::Firepit);
		burning.build(stones, 47, 47, 47, 41, 41, 32, 32, 8, Relief::Firepit, 255, 2);
		chained.build(stones, 47, 47, 47, 41, 41, 32, 32, 8, Relief::Firepit, 255, 4);
		assert(chained.height == cold.height);
		uint8 palette[768] = {};
		palette[3] = 245;
		palette[4] = 190;
		stones[7 * 47 + 7] = 1;
		CreatureDepth flare, unlit;
		unlit.build(stones, 47, 47, 47, 41, 41, 32, 32, 8, Relief::Firepit, 255, 0, palette);
		flare.build(stones, 47, 47, 47, 41, 41, 32, 32, 8, Relief::Firepit, 255, 3, palette);
		assert(flare.height[7 * 47 + 7] > 20);
		assert(flare.height[7 * 47 + 8] == unlit.height[7 * 47 + 8]);
		assert(burning.height[19 * 47 + 19] > cold.height[19 * 47 + 19]);
		for (int y = 0; y < 47; ++y) {
			for (int x = 0; x < 47; ++x) {
				if ((x - 18) * (x - 18) + (y - 18) * (y - 18) >= 64) {
					assert(burning.height[y * 47 + x] == cold.height[y * 47 + x]);
				}
			}
		}
		CreatureDepth chunk;
		chunk.build(pixels, 32, 16, 11, 15, 10, 8, 8, 4, Relief::Debris);
		assert(!chunk.height.back() && chunk.peak > 1);
		belt.build(pixels, 32, 32, 13, 31, 12, 8, 8, 4, Relief::Conveyor);
		assert(belt.height[4 * 32 + 5] == belt.height[4 * 32 + 18] && belt.height.back() == 0);
		shards.build(pixels, 32, 18, 12, 17, 11, 8, 8, 4, Relief::Shard);
		rubble.build(pixels, 32, 18, 12, 17, 11, 8, 8, 4, Relief::Rubble);
		assert(shards.peak < rubble.peak && !shards.height.back());
	}

	// Lord British's castle. The parrot shares a shape with paper, and
	// Serpent Isle reuses both gun IDs for creatures.
	assert(furniture_profile(675, 10, false) == Relief::ParrotStand);
	assert(furniture_profile(675, 42, true) == Relief::ParrotStand);
	assert(furniture_profile(675, 6, false) == Relief::Paper);
	assert(furniture_profile(311, 0, false) == Relief::StandingTrophy);
	assert(furniture_profile(311, 2, false) == Relief::TrophySouth);
	assert(furniture_profile(311, 34, true) == Relief::TrophyEast);
	assert(furniture_profile(409, 3, false) == Relief::TrophyEast);
	assert(furniture_profile(702, 2, true) == Relief::None);
	assert(furniture_profile(703, 0, true) == Relief::None);
	{
		CreatureDepth bird, orb, head, side;
		bird.build(pixels, 32, 24, 23, 23, 22, 8, 8, 8, Relief::ParrotStand);
		assert(bird.peak >= 16 && bird.height.back() == 0 && bird.thin);
		orb.build(pixels, 32, 32, 32, 31, 31, 16, 16, 8, Relief::StandingTrophy);
		auto stand = Gbuf_stamp::object_box(31, 31, 1, 2, 2, 2, 0);
		CreaturePose prop{&orb, 0, 0};
		uint32 surface = 0, normal = 0;
		assert(prop.stamp(stand, &surface, &normal, 31, 31, 1, &Gbuf::ground_pixel));
		assert((surface & 65535) == 0);
		const auto table = Gbuf::pack(4, 0, Gbuf::Face_top, Gbuf::Solid);
		assert(prop.stamp(stand, &surface, &normal, 31, 31, 1, &table));
		assert((surface & 255) == 4);
		head.build(pixels, 32, 21, 26, 20, 25, 16, 16, 8, Relief::TrophySouth);
		side.build(pixels, 32, 26, 21, 25, 20, 16, 16, 8, Relief::TrophyEast);
		for (int y = 0; y < 26; ++y) {
			for (int x = 0; x < 21; ++x) {
				assert(head.height[y * 21 + x] == side.height[x * 26 + y]);
			}
		}
		assert(head.height[12 * 21 + 10] > head.height[12 * 21]);
	}
	{
		uint8 art[46 * 46] = {};
		for (int f = 0; f < 4; ++f) {
			const int w = f & 1 ? 46 : 37, h = f & 1 ? 37 : 42;
			CreatureDepth gun, turned;
			const auto r = furniture_profile(702, f, false);
			gun.build(art, 46, w, h, w - 1, h - 1, 32, 32, 8, r, 255, f);
			turned.build(art, 46, h, w, h - 1, w - 1, 32, 32, 8, r, 255, f | 32);
			for (int y = 0; y < h; ++y) {
				for (int x = 0; x < w; ++x) {
					assert(gun.height[y * w + x] == turned.height[x * h + y]);
				}
			}
			const int axle = f & 1 ? (f == 1 ? 25 : 20) : (f == 2 ? 24 : 17);
			auto at = [&](int cross) { return f & 1 ? cross * w + axle : axle * w + cross; };
			assert(gun.height[at(12)] > 8 && gun.normals[at(10)] != gun.normals[at(14)]);
			assert(gun.height[at(22)] > gun.height[at(29)] && !gun.height[at(35)]);
		}
		CreatureDepth ball;
		ball.build(art, 46, 6, 6, 5, 5, 8, 8, 4, furniture_profile(703, 0, false));
		assert(ball.height[14] > ball.height[0] && ball.height.back() == 0);
	}

	// A barge rotates its individual frames. Depth must turn with
	// the artwork, including the offset of the hot spot.
	for (int shape : {301, 436, 437, 652, 660, 665, 757, 773, 774, 796, 975, 976, 977, 978, 979}) {
		assert(vehicle_profile(shape, 0, true) == Relief::None);
		assert(vehicle_profile(shape, 0, false) != Relief::None);
	}
	assert(vehicle_profile(248, 0, true) == Relief::Prow && vehicle_profile(248, 0, false) == Relief::None);
	assert(vehicle_profile(504, 0, true) == Relief::IceRaft && vehicle_profile(504, 0, false) == Relief::None);
	assert(vehicle_profile(796, 16, false) == Relief::None && vehicle_profile(652, 8, false) == Relief::None);
	assert(vehicle_profile(961, 0, false) == Relief::None);
	assert(plank_object(436, 0, false) && !plank_object(436, 0, true));
	assert(plank_object(150, 2, true) && !plank_object(781, 0, false));
	{
		uint8 art[64 * 64] = {};
		for (int shape : {199, 251, 405, 665, 775, 791, 781, 1017, 437, 773, 774, 796, 976, 979}) {
			CreatureDepth a, b;
			const auto r = vehicle_profile(shape, 1, false);
			a.build(art, 64, 19, 37, 22, 35, 8, 24, 12, r, 255, 1);
			b.build(art, 64, 37, 19, 35, 22, 24, 8, 12, vehicle_profile(shape, 33, false), 255, 33);
			assert(a.sculpted && a.peak > 0);
			for (int y = 0; y < 37; ++y) {
				for (int x = 0; x < 19; ++x) {
					assert(a.height[y * 19 + x] == b.height[x * 37 + y]);
				}
			}
		}
		CreatureDepth mast, port, starboard, folded;
		mast.build(art, 64, 60, 60, 62, 58, 16, 8, 28, Relief::Mast);
		assert(mast.peak > 55 && !mast.height.back() && mast.thin);
		port.build(art, 64, 36, 18, 63, 41, 16, 8, 28, Relief::Sail, 255, 1);
		starboard.build(art, 64, 55, 40, 46, 42, 16, 8, 28, Relief::Sail, 255, 2);
		folded.build(art, 64, 36, 18, 63, 41, 16, 8, 28, Relief::Sail, 255, 5);
		// In the ship at Britain the halves overlap by three columns.
		for (int y = 0; y < 18; ++y) {
			for (int x = 0; x < 3; ++x) {
				assert(port.height[y * 36 + 33 + x] == starboard.height[(y + 1) * 55 + x]);
			}
		}
		assert(port.height[14 * 36 + 30] > folded.height[14 * 36 + 30]);
		CreatureDepth wheel, roof, end, bed;
		wheel.build(art, 64, 19, 37, 19, 35, 8, 24, 12, Relief::CartWheel);
		assert(!wheel.height[18 * 19 + 18] && wheel.height[18 * 19 + 9] > wheel.height[6 * 19 + 9]);
		wheel.build(art, 64, 45, 22, 50, 23, 40, 8, 16, Relief::WagonWheel);
		assert(!wheel.height[21 * 45 + 22] && wheel.height[22] > 16);
		roof.build(art, 64, 62, 64, 61, 58, 48, 56, 4, Relief::WagonRoof);
		end.build(art, 64, 52, 64, 48, 58, 48, 56, 4, Relief::WagonRoof, 255, 1);
		for (int y = 0; y < 64; ++y) {
			assert(roof.height[y * 62 + 61] == end.height[y * 52]);
		}
		assert(roof.height[18 * 62] > 12 && roof.height[0] <= 2 && roof.height.back() <= 2);
		bed.build(art, 64, 26, 35, 26, 35, 24, 32, 4, Relief::CartBed);
		assert(bed.height.front() == 4 && bed.height.back() == 4);
	}

	// Cave masks share shape numbers with rock. Preserve them even when
	// walls touch. Only exposed faces should turn down at a join.
	{
		constexpr int w = 32, pitch = 35, top = 20;
		uint8 art[w * pitch] = {}, palette[768] = {};
		std::fill_n(palette + 3, 3, 80);
		std::fill_n(palette + 6, 3, 170);
		for (int y = 0; y < w; ++y) {
			std::fill_n(art + y * pitch, w, 1);
		}
		art[0] = 0;
		CreatureDepth wall;
		wall.build(art, pitch, w, w, 31, 31, 8, 8, top, Relief::CaveRock, 255, 0, palette);
		assert(!wall.opaque);
		for (int y = 14; y < 19; ++y) {
			std::fill_n(art + y * pitch + 19, 5, 2);
		}
		wall.build(art, pitch, w, w, 31, 31, 8, 8, top, Relief::CaveRock, 255, 0, palette);
		assert(wall.opaque == w * w && wall.height[16 * w + 21] > 11);
		assert(wall.height[16 * w + 31] == 1 && wall.height[4 * w + 4] == top);
		assert(wall.normals[16 * w + 19] != wall.normals[16 * w + 23]);
		for (int joins : {1, 2, 3}) {
			wall.build(art, pitch, w, w, 31, 31, 8, 8, top, Relief::CaveRock, 255, 0, palette, joins);
			assert(wall.height[4 * w + 31] == (joins & 1 ? top : 1));
			assert(wall.height[31 * w + 4] == (joins & 2 ? top : 1));
		}
		assert(wall.height[31 * w + 31] == 1 && wall.height[31 * w + 23] == 9);
		auto s = Gbuf_stamp::object_box(31, 31, 2, 1, 1, 5, 0);
		s.joined_east = s.joined_south = true;
		uint32 face = Gbuf::pack(18, 12, Gbuf::Face_south, Gbuf::Cave), normal = 0x08100000;
		CreaturePose pose{&wall, 0, 0};
		assert(pose.stamp(s, &face, &normal, 23, 31, 1));
		assert(face == Gbuf::pack(17, 12, Gbuf::Face_east, Gbuf::Cave));
		assert((normal >> 16) == 0x0810);
	}

	// Separate caps, separate roots. The second mushroom sits further
	// up the screen but both touch their own support at zero lift.
	{
		constexpr int w = 24;
		uint8 art[w * w];
		std::fill_n(art, w * w, 255);
		for (int y = 0; y < 9; ++y) {
			std::fill_n(art + y * w, 9, 80);
			std::fill_n(art + (y + 13) * w + 13, 9, 80);
		}
		CreatureDepth caps;
		caps.build(art, w, w, w, 23, 23, 16, 16, 4, Relief::Mushroom);
		assert(caps.height[8 * w + 8] == 0 && caps.height[21 * w + 21] == 0);
		assert(caps.height[4 * w + 4] == caps.height[17 * w + 17] && caps.height[4 * w + 4] > 2);
		assert(caps.normals[4 * w + 1] != caps.normals[4 * w + 7] && !caps.normals[10 * w + 10]);
		art[15 * w + 15] = 143;
		for (auto kind : {Relief::Crop, Relief::Cactus, Relief::LeafyPlant, Relief::StandingStone}) {
			caps.build(art, w, w, w, 23, 23, 8, 8, 8, kind);
			assert(caps.peak > 3 && !caps.height[21 * w + 21]);
			if (kind == Relief::Crop) {
				assert(!caps.height[15 * w + 15]);
			}
		}
		assert(natural_profile(321, 11 | 32, true) == Relief::Fallen);
		assert(natural_profile(321, 10, true) == Relief::Reeds);
		assert(natural_profile(160, 0, true) == Relief::None);
		assert(natural_profile(685, 0, false) == Relief::None);
		assert(natural_profile(1021, 0, false) == Relief::None);
		assert(natural_profile(922, 12, true) == Relief::Sapling);
		assert(natural_profile(894, 1, false) == Relief::Marble);
	}

	// One field across joined tiles, with padded source rows. The foot
	// meets raised soil and the far edge stays high when clipped.
	{
		constexpr int w = 180, h = 64, stride = w + 9;
		const auto    bank = Gbuf::pack(4, 4, Gbuf::Ground, Gbuf::Grass);
		const auto    cliff = Gbuf::pack(28, 4, Gbuf::Bare, Gbuf::Stone);
		const auto    snow = Gbuf::pack(28, 4, Gbuf::Bare, Gbuf::Snow);
		const auto    cave = Gbuf::pack(24, 4, Gbuf::Face_top, Gbuf::Cave);
		std::vector<uint32> field(stride * h, bank);
		std::vector<uint8>  art(stride * h), palette(768, 128);
		for (int y = 0; y < h; ++y) {
			auto* row = field.data() + y * stride;
			std::fill(row + 12, row + 90, cliff);
			std::fill(row + 90, row + stride, snow);
		}
		auto render_range = [&](MountainDepth& mountains, int offset, int width, int soil) {
			std::vector<uint8> out(width * h * 4);
			for (int i = 0; i < width * h; ++i) {
				out[4 * i] = 17;
				if (i % width + offset < 12) {
					out[4 * i + 2] = soil;
				}
			}
			mountains.apply(out.data(), field.data() + offset, art.data() + offset, palette.data(), stride, width, h);
			return out;
		};
		MountainDepth mountains;
		const auto initial = render_range(mountains, 0, w, 6);
		assert(initial == render_range(mountains, 0, w, 6));
		auto z = [&](int x) { return int(initial[4 * x + 2]); };
		assert(z(12) == 6 && z(60) == 36 && z(w - 1) == 80);
		assert(initial[4 * 11 + 3] == 0);
		for (int x = 12; x < w; ++x) {
			assert(initial[4 * x] == 17 && initial[4 * x + 3] == 255);
			assert(std::abs(z(x) - z(x - 1)) <= 5);
		}
		assert(render_range(mountains, 0, w, 0)[4 * 12 + 2] == 4);
		// A thin ceiling seam should follow the ridge. Doors, cavern
		// mouths and characters must keep their independent depth.
		const int i = 30 * stride + 150;
		field[i] = field[i + stride] = cave;
		field[i + 3] = Gbuf::pack(28, 4, Gbuf::Bare | Gbuf::Door, Gbuf::Stone);
		field[i + 4] = Gbuf::pack(28, 4, Gbuf::Bare | Gbuf::Actor, Gbuf::Snow);
		for (int y = 0; y < 5; ++y) {
			std::fill_n(field.data() + i + y * stride + 6, 5, cave);
		}
		const auto joined = render_range(mountains, 0, w, 6);
		const int  at = 4 * (30 * w + 150);
		assert(joined[at + 2] == 80 && joined[at + 4 * w + 2] == 80);
		for (int x : {3, 4, 8}) {
			assert(joined[at + 4 * x + 3] == 0);
		}
		for (int offset : {5, 9, 3, 0}) {
			MountainDepth fresh;
			assert(render_range(mountains, offset, w - 3, 6) == render_range(fresh, offset, w - 3, 6));
		}
		assert(joined == render_range(mountains, 0, w, 6));
	}

	// Desktop has no effects plane. Shared surfaces match stereo even
	// across patch seams and with padded rows.
	constexpr int       width = 84, height = 24, pitch = 88;
	std::vector<uint32> scene(pitch * height, Gbuf::pack(0, 0, Gbuf::Ground, Gbuf::Grass));
	std::vector<uint32> normal(pitch * height, Gbuf::up_normal);
	std::vector<uint8>  index(pitch * height, 124), pal(768, 128);
	std::vector<uint8>  mono(width * height * 4, 128), stereo = mono, fx(mono.size());
	auto                render = [&] {
		std::fill(fx.begin(), fx.end(), 0);
		for (int i = 0; i < width * height; ++i) {
			fx[i * 4] = 17;
		}
		assert(soil_relief(
				nullptr, mono.data(), scene.data(), normal.data(), index.data(), pal.data(), pitch, width, height, 9, 7, true));
		assert(soil_relief(
				fx.data(), stereo.data(), scene.data(), normal.data(), index.data(), pal.data(), pitch, width, height, 9, 7, true));
		assert(mono == stereo);
		assert(std::any_of(mono.begin(), mono.end(), [](uint8 x) {
			return x != 128;
		}));
	};
	render();
	scene[pitch * 9 + 55] = Gbuf::pack(12, 0, Gbuf::Actor, Gbuf::Person);
	std::fill(mono.begin(), mono.end(), 128);
	stereo = mono;
	render();
	assert(mono[4 * (width * 9 + 55)] == 128 && mono[4 * (width * 9 + 55) + 1] == 128);
	assert(fx[4 * (width * 9 + 55) + 2] == 0);

	// A curb crossing a terrain cache boundary. Verify both sides of
	// the joint, the bevel above it, and the original effect index.
	constexpr int curb = 55;    // world x = 64
	for (int y = 0; y < height; ++y) {
		for (int x = curb; x < width; ++x) {
			scene[y * pitch + x] = Gbuf::ground_pixel;
			normal[y * pitch + x] = Gbuf::up_normal | (x < curb + 8 ? paving_tag(24, 2) : 0u);
		}
	}
	for (int frame = 0; frame < 2; ++frame) {
		render();
		const int edge = 4 * (width * 12 + curb);
		assert(fx[edge - 8 + 3] == TurfNear);
		assert(fx[edge - 4 + 3] == TurfFoot);
		assert(fx[edge + 3] == StoneFoot);
		assert(fx[edge + 2] >= 2 && fx[edge + 2] <= 3);
		assert(fx[edge + 4 * 4 + 2] > fx[edge + 2]);
		assert(fx[edge + 4 * 10 + 2] > 0);
		for (int i = 0; i < width * height; ++i) {
			assert(fx[4 * i] == 17 && fx[4 * i + 1] == 0);
		}
	}

	// A sloping cobble road. Compare VR with the original untagged road
	// and switch outputs on a warm cache without losing the underlying tilt.
	const auto road = floor_tag(24, 0, true, false);
	assert(cobble_ink(road) && cobble_ink(floor_tag(24, 1, false, true)));
	assert(!cobble_ink(floor_tag(24, 2, true, false)));
	assert(!cobble_ink(floor_tag(1, 0, true, false)));
	constexpr uint32 slope = 148u | (115u << 8);
	std::fill(scene.begin(), scene.end(), Gbuf::ground_pixel);
	std::fill(normal.begin(), normal.end(), slope);
	render();
	const auto original = stereo, depth = fx;
	std::fill(normal.begin(), normal.end(), slope | road);
	for (int frame = 0; frame < 2; ++frame) {
		assert(soil_relief(
				nullptr, mono.data(), scene.data(), normal.data(), index.data(), pal.data(), pitch, width, height, 9, 7, true));
		assert(mono != original);
		for (int i = 0; i < width * height * 4; i += 4) {
			assert(mono[i] == 148 + (int(original[i]) - 148) / 2);
			assert(mono[i + 1] == 115 + (int(original[i + 1]) - 115) / 2);
			fx[i + 2] = fx[i + 3] = 0;
		}
		assert(soil_relief(
				fx.data(), stereo.data(), scene.data(), normal.data(), index.data(), pal.data(), pitch, width, height, 9, 7, true));
		assert(stereo == original && fx == depth);
	}

	// A pale flagstone joint and a dark tile joint both slope inwards.
	// Cross the same cache seam, then change just the palette.
	std::fill(normal.begin(), normal.end(), Gbuf::up_normal);
	for (int y = 0; y < height; ++y) {
		index[y * pitch + curb] = 125;
	}
	const int joint = 4 * (width * 12 + curb);
	for (int lift : {0, 12}) {
		const int flags = lift ? Gbuf::Face_top : Gbuf::Ground;
		std::fill(scene.begin(), scene.end(), Gbuf::pack(lift, 0, flags, Gbuf::Polished | Gbuf::Mapped));
		std::fill_n(pal.data() + 3 * 125, 3, 204);
		render();
		assert(fx[joint + 2] == lift && fx[joint + 10] == lift + 2);
		assert(mono[joint - 4] > 128 && mono[joint + 4] < 128);
		std::fill_n(pal.data() + 3 * 125, 3, 52);
		render();
		assert(fx[joint + 2] == lift + 2);
		// Untagged raised floors keep their own normals.
		std::fill(scene.begin(), scene.end(), Gbuf::pack(lift, 0, flags, Gbuf::Polished));
		scene[0] = Gbuf::pack(0, 0, Gbuf::Ground, Gbuf::Grass);
		std::fill(mono.begin(), mono.end(), 128);
		stereo = mono;
		if (!lift) {
			render();
			assert(fx[joint + 2] == 0 && fx[joint + 10] == 1);
			assert(mono[joint - 4] > 128 && mono[joint + 4] < 128);
		} else {
			assert(soil_relief(
					nullptr, mono.data(), scene.data(), normal.data(), index.data(), pal.data(), pitch, width, height, 9, 7, true));
			assert(mono[joint - 4] == 128 && mono[joint + 4] == 128);
		}
	}

	// Check both games' mixed floor sheets and the mirrored frame bit.
	assert(plank_tile(17, false) && plank_tile(74, true) && !plank_tile(36, false));
	assert(plank_object(368, 39, false) && !plank_object(368, 7, true));
	assert(!plank_object(193, 10, true) && !plank_object(369, 6, false));
	assert(plank_object(700, 4, false) && plank_object(870, 0, false));
	assert(!plank_object(870, 1, false));

	// The dark seam crosses the cache boundary. Water beside a dock
	// must neither erase that detail nor acquire the deck's elevation.
	const uint32 boards = Gbuf::up_normal | (uint32(plank_tag) << 24);
	assert(plank_ink(boards) && !plank_ink(boards | (1u << 16)));
	std::fill(normal.begin(), normal.end(), boards);
	for (const int flags : {Gbuf::Ground, Gbuf::Face_top, Gbuf::Floating}) {
		const int z = flags == Gbuf::Ground ? 0 : 12;
		const int mat = flags == Gbuf::Face_top ? Gbuf::Polished : Gbuf::Solid;
		std::fill(scene.begin(), scene.end(), Gbuf::pack(z, 0, flags, mat));
		std::fill_n(scene.begin() + 13 * pitch, width, Gbuf::pack(0, 0, Gbuf::Ground, Gbuf::Water));
		std::fill_n(normal.begin() + 13 * pitch, width, Gbuf::up_normal);
		std::fill(mono.begin(), mono.end(), 128);
		stereo = mono;
		render();
		assert(fx[joint + 2] == z && fx[joint + 10] == z + 1);
		assert(mono[joint - 4] > 128 && mono[joint + 4] < 128);
		assert(fx[joint + width * 4 + 2] == 0);
		assert(mono[joint + width * 4 - 4] == 128);
	}

	// Carpet weave repeats across both flat-tile and cache boundaries.
	assert(carpet_tile(0, false) && !carpet_tile(0, true) && carpet_tile(47, true));
	std::fill(normal.begin(), normal.end(), Gbuf::up_normal | (uint32(carpet_tag) << 24));
	std::fill(scene.begin(), scene.end(), Gbuf::ground_pixel);
	std::fill(index.begin(), index.end(), 10);
	std::fill_n(pal.begin() + 30, 3, 32);
	std::fill_n(pal.begin() + 33, 3, 210);
	index[12 * pitch + 30] = 11;
	std::fill(mono.begin(), mono.end(), 128);
	stereo = mono;
	render();
	assert(fx[4 * (12 * width + 30) + 2] == 2);
	assert(fx[4 * (12 * width + 31) + 2] == 1);
	assert(mono[joint] == mono[joint - 8 * 4]);
}
