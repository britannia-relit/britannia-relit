// The long tail extends behind the feet. Mirror the foot anchor as
// well as the pixels so turning round never moves the bird off its perch.
static const Creature_pixels* sitting_rook(bool right) {
	static const auto poses = [] {
		constexpr const char* rows[] = {
				"............###..", "...........#d#e##", "..........#ddd#..", ".........#ddd##..",
				".......##dddd##..", "......#dddddd##..", "....##ddd#ddd#...", "..##ddd######....",
				"###..###.##......", ".........#.......", "..........#......", ".........####....",
		};
		std::array<Creature_pixels, 2> pair{};
		for (int side = 0; side < 2; ++side) {
			auto& p  = pair[side];
			p.w      = 17;
			p.h      = 12;
			p.xleft  = side ? 10 : 6;
			p.yabove = 11;
			for (const auto row : rows) {
				for (int x = 0; x < p.w; ++x) {
					const char a = row[side ? x : p.w - 1 - x];
					p.pix.push_back(a == '.' ? 255 : a == '#' ? 0 : a == 'd' ? 131 : 129);
				}
			}
		}
		return pair;
	}();
	return &poses[right];
}
