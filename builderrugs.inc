// Menu launches have no launcher-generated patch. Build equivalent extra
// flat frames in memory from the player's own game for this session only.
bool native_session = false;

void native_rugs() {
	auto& shapes = art();
	if (shapes.get_num_shapes() <= 63 || shapes.get_num_frames(47) != 26 || shapes.get_num_frames(27) != 30) {
		return;
	}
	for (int shape : {47, 27}) {
		for (int frame = 0; frame < shapes.get_num_frames(shape); ++frame) {
			auto* f = shapes.get_shape(shape, frame);
			if (!f || f->is_rle() || !f->get_data()) {
				return;
			}
		}
	}
	auto append = [&](int shape, unsigned char* data) {
		auto* dst = shapes.extract_shape(shape);
		dst->add_frame(std::make_unique<Shape_frame>(data, 8, 8, 8, 8, false), dst->get_num_frames());
	};
	constexpr const char* caps[][8] = {
			{"..*...*.", ".*o.+.o.", ".o+.o.+.", ".+o=+o=+", ".o=oo=oo", ".+oba=ba", ".=o=o+o+", ".oo+a=b="},
			{"..*...*.", "+.o.+.o.", "o.+.o.+.", "=+o=+o=+", "oo=oo=oo", "ababbaba", "o+o+o+o+", "babababa"},
			{"..*...*.", "+.o.+.o.", "o.+.o.+.", "=+o=+o=.", "oo=oo=o.", "ababoo+.", "o+o+=o=.", "=ba=oo+."}
    };
	const string            chars    = ".+o=*ab";
	constexpr unsigned char colors[] = {0, 6, 8, 10, 136, 84, 85};
	for (int i = 0; i < 6; ++i) {
		unsigned char pixels[64];
		for (int j = 0; j < 64; ++j) {
			pixels[j] = colors[chars.find(caps[i % 3][i < 3 ? j / 8 : 7 - j / 8][j % 8])];
		}
		append(47, pixels);
	}
	SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "RELIT_TASSELS", "1", true);
	for (int i = 52; i <= 63; ++i) {
		if (shapes.get_num_frames(i) != 16) {
			return;
		}
	}
	constexpr int dye[] = {22, 166, 89, 118, 179, 125};
	for (int slot = 52; slot <= 63; ++slot) {
		const bool  diamonds = slot >= 58;
		const auto& source   = rugs[diamonds ? 1 : 0];
		const int   ramp     = dye[(slot - 52) % 6];
		for (int i = 0; i < 9; ++i) {
			unsigned char pixels[64];
			auto*         data = shapes.get_shape(source.shape, source.frames[i])->get_data();
			for (int j = 0; j < 64; ++j) {
				int pixel = data[j], index = pixel - (diamonds ? 81 : 83);
				if (index >= 0 && index < (diamonds ? 3 : 4)) {
					pixel = ramp + index + (diamonds ? 0 : 2);
				}
				int ring = std::abs(2 * (j % 8) - 7) + std::abs(2 * (j / 8) - 7);
				if (diamonds && i == 4 && (ring == 2 || ring == 8)) {
					pixel = ramp + (ring == 8 ? 3 : 4);
				}
				pixels[j] = static_cast<unsigned char>(pixel);
			}
			append(slot, pixels);
		}
	}
	SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "RELIT_RUG_DYES", "1", true);
	std::cout << "[world] Prepared 18 carpet designs" << std::endl;
}
