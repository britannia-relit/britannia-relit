/*
 *  rooflighting_test.cc - Geometry and surface masking for HD roofs.
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "gbuffer.h"
#include "rooflighting.h"

#undef NDEBUG
#include <cassert>
#include <cmath>
#include <vector>

int main() {
	// Three pieces across and four down. Allow a four-pixel paint margin
	// and exercise padded source rows independently of the upload stride.
	constexpr int width = 104, height = 136, pitch = width + 8;
	Roof_lighting roof;
	for (int y = 0; y < 128; y += 32) {
		for (int x = 0; x < 96; x += 32) {
			roof.pieces.push_back({x, y, 24});
		}
	}
	std::vector<uint32> src(pitch * height, Gbuf::pack(24, 24, 0, Gbuf::Roof));
	std::vector<uint8>  pixels(pitch * height), palette(768, 96);
	std::vector<uint8>  out(width * height * 4), normal(out.size(), 128);
	auto depth = [&](int x, int y) { return out[4 * (y * width + x)]; };
	auto draw = [&](int ox, int oy) {
		for (int y = 0; y < height; ++y) {
			for (int x = 0; x < width; ++x) {
				const uint32 p = src[y * pitch + x];
				out[4 * (y * width + x)]     = p & 255;
				out[4 * (y * width + x) + 1] = (p >> 8) & 255;
				out[4 * (y * width + x) + 3] = p >> 24;
			}
		}
		roof.apply(out.data(), normal.data(), width, height, ox, oy, src.data(), pitch, pixels.data(), palette.data());
	};
	draw(4, 4);
	// A diving bat still clears the ridge. Cruise normally on either
	// side and climb continuously through the approach.
	const float flight = roof.flight_height(60, 92, 30);
	assert(flight - 4 > depth(36, 68) + 6);
	assert(roof.flight_height(60, 92, 80) == 80);
	float last = roof.flight_height(-150, 92, 30);
	assert(last == 30);
	for (int x = -149; x <= 240; ++x) {
		const float z = roof.flight_height(x, 92, 30);
		assert(std::abs(z - last) < .59f);
		last = z;
	}
	assert(last == 30);
	// The ridge crosses a tile seam and the slopes face opposite ways.
	assert(depth(36, 68) == 39 && depth(35, 68) == 39);
	assert(depth(36, 68) > depth(68, 68));
	assert(normal[4 * (68 * width + 20)] < 128 && normal[4 * (68 * width + 76)] > 128);
	for (int d = 1; d <= 3; ++d) {
		const int edge = 24 - (d + 1) / 2;
		assert(depth(4 - d, 64) == edge && depth(99 + d, 64) == edge);
		assert(depth(48, 4 - d) == edge && depth(48, 131 + d) == edge);
		assert(depth(4 - d, 4 - d) == edge && depth(99 + d, 131 + d) == edge);
		assert(out[4 * (64 * width + 99 + d) + 1] < edge);
	}
	// A repeated frame has fresh upload planes. Replay both height and
	// normal data even if the cached geometry and the art did not change.
	const auto prev = out, prev_normals = normal;
	std::fill(normal.begin(), normal.end(), 128);
	draw(4, 4);
	assert(out == prev && normal == prev_normals);

	// Change only the material of one piece. The cached normal must
	// change with it, even with identical pixels and camera geometry.
	using Cover = Roof_lighting::Cover;
	const int probe = 4 * (20 * width + 15);
	pixels[20 * pitch + 16] = 9;
	palette[27] = palette[28] = palette[29] = 30;
	uint8 clay = 0;
	for (auto cover : {Cover::Clay, Cover::Slate, Cover::Wood, Cover::Thatch}) {
		roof.pieces.front().cover = cover;
		draw(4, 4);
		assert(out[probe + 3] == (Gbuf::Roof | Gbuf::Mapped));
		assert(out[probe + 4 * 32 + 3] == Gbuf::Roof);
		assert(depth(1, 20) == 22 && depth(36, 68) == 39);
		if (cover == Cover::Clay) {
			clay = normal[probe];
		} else {
			assert(normal[probe] != clay);
		}
		const auto mapped = out, slopes = normal;
		std::fill(normal.begin(), normal.end(), 128);
		draw(4, 4);
		assert(out == mapped && normal == slopes);
	}
	pixels[20 * pitch + 16] = 0;
	roof.pieces.front().cover = Cover::Plain;
	draw(4, 4);
	assert(out == prev && normal == prev_normals);

	// A colour change in the halo just beyond the outer rim changes
	// the rim normal. Test a new index and then an animated palette entry.
	const int rim = 4 * (64 * width + 1);
	pixels[64 * pitch] = 7;
	palette[21] = palette[22] = palette[23] = 255;
	draw(4, 4);
	assert(normal[rim] != prev_normals[rim]);
	palette[21] = palette[22] = palette[23] = 96;
	draw(4, 4);
	assert(normal == prev_normals);

	// Translating a whole storey preserves the shape. Moving just one
	// piece at the same elevation must invalidate the adjacent slopes.
	for (auto& piece : roof.pieces) {
		piece.x -= 7;
		piece.y += 3;
	}
	roof.world_x = 7;
	roof.world_y = -3;
	draw(11, 1);
	assert(roof.flight_height(60, 92, 30) == flight);
	assert(out == prev && normal == prev_normals);
	roof.pieces[4].x += 128;
	draw(11, 1);
	assert(depth(36, 68) < 39);
	roof.pieces[4].x -= 128;
	for (auto& piece : roof.pieces) {
		piece.x += 7;
		piece.y -= 3;
	}
	draw(-7, -3);
	for (int x = 0; x < 89; ++x) {
		assert(depth(x, 53) == prev[4 * (60 * width + x + 11)]);
	}

	// Other storeys, trees and ground must not acquire the roof's height.
	src[64 * pitch + 40]  = Gbuf::pack(24, 20, 0, Gbuf::Organic);
	src[64 * pitch + 41]  = Gbuf::pack(44, 40, 0, Gbuf::Roof);
	src[64 * pitch + 101] = Gbuf::ground_pixel;
	draw(4, 4);
	assert(depth(40, 64) == 24 && depth(41, 64) == 44 && depth(101, 64) == 0);

	// Only the opaque bird pixel over the correct roof should move.
	const uint8 sprite[] = {1, 255, 1};
	roof.birds.push_back({32, 64, 24, 0, 31, 60, 3, 1, sprite});
	src[64 * pitch + 35] = src[64 * pitch + 36] = Gbuf::pack(28, 24, Gbuf::Actor, Gbuf::Person);
	src[64 * pitch + 37] = Gbuf::pack(24, 22, 0, Gbuf::Organic);
	auto check = [&](int flight, int dz) {
		roof.birds.front().flight = flight;
		draw(4, 4);
		assert(depth(35, 64) == 28 + dz && out[4 * (64 * width + 35) + 1] == 24 + dz);
		assert(depth(36, 64) == 28 && depth(37, 64) == 24);
	};
	check(0, 16);
	check(24, 8);
	check(48, 0);
	check(0, 16);
	roof.birds.front().base = 44;
	check(0, 0);
	roof.clear();
	draw(4, 4);
	assert(roof.flight_height(60, 92, 30) == 30);
	assert(depth(36, 68) == 24 && depth(35, 64) == 28);
}
