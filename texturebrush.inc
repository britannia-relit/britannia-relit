// Freehand colour and material masks over natural ground. The saved nibble
// identifies one of the campaign recipes, never a palette index.
struct GroundRecipe {
	const char* name;
	int         shape;
	uint8       material;
};

constexpr int          texture_count = 6;
constexpr GroundRecipe recipes[]     = {
		{"Grass", 146, Gbuf::Grass},
        { "Dirt",  23,  Gbuf::Sand},
        {  "Mud", 149,  Gbuf::Sand},
        { "Sand",  10,  Gbuf::Sand},
		{"Verge",  23, Gbuf::Grass},
        {"Track",  25, Gbuf::Track},
};
static_assert(std::size(recipes) == texture_count && std::size(recipes) < 16);

uint32 texture_noise(int x, int y) {
	uint32 n = uint32(x) * 0x9E3779B1u ^ uint32(y) * 0x85EBCA77u;
	n ^= n >> 16;
	n *= 0x7feb352du;
	n ^= n >> 15;
	return n;
}

Item texture_item(int code, int x, int y) {
	int        shape = recipes[code - 1].shape;
	const auto n     = texture_noise(x, y);
	int        frame = int(n % 32);
	if (shape == 23) {
		constexpr int dirt[]  = {0, 4, 5, 8, 9, 16, 17};
		constexpr int verge[] = {1, 2, 3, 6};
		frame                 = code == 5 ? verge[n % 4] : dirt[n % 7];
	} else if (shape == 10) {
		frame = int(n % 16);
	} else if (shape == 25) {
		frame = 2 + int(n % 24);
	}
	if ((!Assets::foreign(shape) && shape >= art().get_num_shapes()) || frame >= art().get_num_frames(shape)) {
		return {};
	}
	const Item tile{shape, frame};
	auto*      sprite = tile.sprite();
	return sprite && !sprite->is_rle() && sprite->get_data() ? tile : Item{};
}

bool paintable_ground(Item tile) {
	if (!tile || tile.info().is_water() || tile.info().is_solid() || tile.info().has_contact_effect() || tile.height()) {
		return false;
	}
	if (Assets::foreign(tile.shape)) {
		return matches(lower(Assets::bank.at(tile.shape).name), {"grass", "dirt", "mud", "sand", "snow", "ice"});
	}
	const auto m = Hd_object_table::get().material(tile.shape, tile.frame);
	return m == Gbuf::Grass || m == Gbuf::Sand || m == Gbuf::Track || m == Gbuf::Snow;
}

Textures& active_textures() {
	return ed.stack.layers[ed.stack.active].textures;
}

int chunk_id(int map, int cx, int cy) {
	return (map * c_num_chunks + cy) * c_num_chunks + cx;
}

void invalidate_paint(const TileKey& key) {
	const auto [map, x, y] = key;
	ed.painted.erase(chunk_id(map, x / 16, y / 16));
	ed.has_paint = true;
}

void reset_paint_cache() {
	ed.painted.clear();
	ed.has_paint
			= !ed.base_textures.empty() || std::any_of(ed.stack.layers.begin(), ed.stack.layers.end(), [](const WorldLayer& layer) {
				  return layer.visible && !(ed.stack.hidden & bit(Paint)) && !layer.textures.empty();
			  });
	game()->set_all_dirty();
}

// Merge and rendering both use the topmost non-transparent pixel.
void overpaint(Texels& below, const Texels& above) {
	for (size_t i = 0; i < above.size(); ++i) {
		if (above[i]) {
			below[i] = above[i];
		}
	}
}

// A bounded cache of decoded colour and lighting pixels. No writes to the
// shared terrain tiles, so paint cannot create dunes or level an existing hill.
const GroundPaint* resolve_paint(int map, int cx, int cy) {
	static uint64 revision = 0;
	const int     id       = chunk_id(map, cx, cy);
	auto          found    = ed.painted.find(id);
	if (found != ed.painted.end()) {
		return found->second.get();
	}
	if (ed.painted.size() >= 256) {
		ed.painted.clear();
	}
	auto&                 result = ed.painted[id];
	const int             left = cx * 16, top = cy * 16;
	std::map<int, Texels> visible;
	auto                  collect = [&](const Textures& tiles) {
		if (tiles.empty()) {
			return;
		}
		for (int x = left; x < left + 16; ++x) {
			for (auto it = tiles.lower_bound({map, x, top}); it != tiles.end(); ++it) {
				const auto [m, tx, ty] = it->first;
				if (m != map || tx != x || ty >= top + 16) {
					break;
				}
				overpaint(visible[(ty - top) * 16 + x - left], it->second);
			}
		}
	};
	collect(ed.base_textures);
	for (const auto& layer : ed.stack.layers) {
		if (layer.visible && !(ed.stack.hidden & bit(Paint))) {
			collect(layer.textures);
		}
	}
	for (const auto& [index, texels] : visible) {
		const int tx = index % 16, ty = index / 16;
		if (!paintable_ground(ground(left + tx, top + ty))) {
			continue;
		}
		if (!result) {
			result           = std::make_unique<GroundPaint>();
			result->revision = ++revision;
		}
		std::array<const uint8*, 16> pixels{};
		for (size_t i = 0; i < 64; ++i) {
			const auto code = texels[i];
			if (!code) {
				continue;
			}
			if (!pixels[code]) {
				const auto tile = texture_item(code, left + tx, top + ty);
				if (!tile) {
					continue;
				}
				pixels[code] = tile.sprite()->get_data();
			}
			result->pixels[(ty * 8 + i / 8) * c_chunksize + tx * 8 + i % 8] = {pixels[code][i], recipes[code - 1].material};
		}
	}
	return result.get();
}

void swap_textures(Textures& changes) {
	auto& layer = active_textures();
	for (auto& [key, texels] : changes) {
		auto& tile = layer[key];
		std::swap(tile, texels);
		if (tile == Texels{}) {
			layer.erase(key);
		}
		invalidate_paint(key);
	}
	game()->set_all_dirty();
}

void finish_texture(bool commit) {
	auto& b = ed.sculpt;
	if (b.originals.empty()) {
		if (commit) {
			notice(b.direction ? "Already painted or protected ground" : "No texture here on this layer");
		}
	} else if (!commit) {
		swap_textures(b.originals);
		b.originals.clear();
	} else {
		Edit change{};
		change.map = ed.map;
		change.textures.swap(b.originals);
		notice(string(b.direction ? recipes[b.direction - 1].name : "Texture erased") + "   /   "
			   + to_string(change.textures.size()) + (change.textures.size() == 1 ? " tile" : " tiles"));
		remember(std::move(change));
		ed.dirty = true;
	}
}

// Sweep in source-pixel space. A fixed world-space threshold makes the
// feathered rim repeatable regardless of event rate, direction or chunk seams.
void drag_texture(int dx, int dy) {
	auto&        b       = ed.sculpt;
	auto&        layer   = active_textures();
	const int    r       = b.radius;
	const double feather = b.softness * 0.01 * r;
	const int    length2 = dx * dx + dy * dy;
	bool         changed = false;
	for (int j = std::min(dy, 0) - r; j <= std::max(dy, 0) + r; ++j) {
		for (int i = std::min(dx, 0) - r; i <= std::max(dx, 0) + r; ++i) {
			const int     x = FIX_COORD(ed.pos.tx + i), y = FIX_COORD(ed.pos.ty + j);
			const TileKey key{ed.map, x, y};
			const auto    cover = ed.covers.find(key);
			if (cover != ed.covers.end() && cover->second > ed.stack.active) {
				continue;
			}
			auto it = layer.find(key);
			if ((!b.direction && it == layer.end()) || !paintable_ground(ground(x, y))) {
				continue;
			}
			const Texels old  = it == layer.end() ? Texels{} : it->second;
			auto         next = old;
			for (int k = 0; k < 64; ++k) {
				if (old[k] == b.direction) {
					continue;
				}
				const double u = i + (k % 8 - 3.5) / 8, v = j + (k / 8 - 3.5) / 8;
				const double t = length2 ? std::clamp((u * dx + v * dy) / length2, 0.0, 1.0) : 0;
				const double a = u - t * dx, c = v - t * dy;
				if (a * a + c * c >= r * r) {
					continue;
				}
				if (feather > 0) {
					const double f = (r - std::sqrt(a * a + c * c)) / feather;
					if (f < 1 && f * f * (3 - 2 * f) <= (texture_noise(x * 8 + k % 8, y * 8 + k / 8) & 65535) / 65536.0) {
						continue;
					}
				}
				next[k] = uint8(b.direction);
			}
			if (next != old) {
				b.originals.try_emplace(key, old);
				if (next == Texels{}) {
					layer.erase(key);
				} else {
					layer[key] = next;
				}
				invalidate_paint(key);
				changed = true;
			}
		}
	}
	if (changed) {
		game()->set_all_dirty();
	}
}

void write_textures(std::ostream& out, const Textures& tiles) {
	for (const auto& [key, texels] : tiles) {
		const auto [m, x, y] = key;
		out << "texture " << m << ' ' << x << ' ' << y << ' ';
		for (auto code : texels) {
			out << "0123456789abcdef"[code];
		}
		out << '\n';
	}
}

bool read_texture(std::istream& in, int map, Textures& tiles) {
	int    x, y;
	string mask;
	if (!(in >> x >> y >> mask) || x < 0 || y < 0 || x >= c_num_tiles || y >= c_num_tiles || mask.size() != 64) {
		return false;
	}
	Texels               texels{};
	std::array<bool, 16> checked{};
	for (size_t i = 0; i < 64; ++i) {
		const auto code = std::string_view("0123456789abcdef").find(mask[i]);
		if (code > texture_count) {
			return false;
		}
		if (code && !checked[code]) {
			if (!texture_item(int(code), x, y)) {
				return false;
			}
			checked[code] = true;
		}
		texels[i] = uint8(code);
	}
	return texels != Texels{} && tiles.emplace(TileKey{map, x, y}, texels).second;
}
