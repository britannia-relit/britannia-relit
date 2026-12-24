/*
 *  gbuffer_test.cc - Lighting profiles for upright scenery.
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "gbuffer.h"

#undef NDEBUG
#include <cassert>

namespace {
	struct Pixel {
		uint32 surface, normal;
		int    nx() const { return int(normal & 255) - 128; }
		int    ny() const { return int((normal >> 8) & 255) - 128; }
		int    front() const { return surface & 255; }
		int    back() const { return (surface >> 8) & 255; }
	};

	Pixel sample(const Gbuf_stamp& stamp, int x, int y) {
		Pixel p;
		stamp.stamp(&p.surface, &p.normal, x, y, 1);
		return p;
	}
}

int main() {
	auto tree      = Gbuf_stamp::object_box(0, 0, 0, 2, 2, 7, 0);
	tree.profile   = Gbuf_stamp::Crown;
	tree.material  = Gbuf::Forest | Gbuf::Laden;
	tree.glow_kind = 12;
	tree.bevel     = 60;
	auto box       = tree;
	box.profile    = Gbuf_stamp::Standard;
	// Follow the centre line from the foot to the top. On each side
	// the normals turn by equal amounts, without the box's diagonal.
	for (int h = 1; h < 60; ++h) {
		const Pixel centre = sample(tree, -h, -h);
		const Pixel left   = sample(tree, -h - 1, -h + 1);
		const Pixel right  = sample(tree, -h + 1, -h - 1);
		assert(centre.nx() == centre.ny());
		assert(left.nx() == right.ny() && left.ny() == right.nx());
		assert(right.nx() > left.nx() && right.nx() - left.nx() < 24);
		assert(right.surface == sample(box, -h + 1, -h - 1).surface);
		assert(right.normal >> 24 == 12);
	}
	assert(sample(tree, -55, -55).nx() < sample(tree, -8, -8).nx());

	auto board         = Gbuf_stamp::object_box(0, 0, 3, 1, 1, 1, Gbuf::Bare);
	board.profile      = Gbuf_stamp::Board_south;
	board.board_height = 4;
	auto other         = board;
	other.profile      = Gbuf_stamp::Board_east;
	// The board overhangs its tile on both sides.
	for (int i = -14; i <= 5; ++i) {
		const Pixel p = sample(board, i, -2);
		const Pixel q = sample(other, -2, i);
		assert(p.front() == 14 && p.back() == 13 && p.surface == sample(board, 0, -2).surface);
		assert(p.nx() == 0 && p.ny() == 127 && q.nx() == 127 && q.ny() == 0);
	}
	assert(sample(board, 2, -4).ny() < sample(board, 2, -3).ny());

	auto post    = Gbuf_stamp::object_box(0, 0, 0, 1, 1, 5, 0);
	post.profile = Gbuf_stamp::Post;
	const Pixel shaft = sample(post, -11, -10);
	assert(shaft.nx() == shaft.ny() && shaft.front() > shaft.back());
	assert(sample(post, -12, -10).ny() > shaft.ny());
	assert(sample(post, -10, -10).nx() > shaft.nx());
	post.raise(8);
	const Pixel raised = sample(post, -11, -10);
	assert(raised.normal == shaft.normal && raised.front() == shaft.front() + 8 && raised.back() == shaft.back() + 8);
}
