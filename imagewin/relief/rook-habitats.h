// Both games supply their existing flock state and placement callbacks.
template <class Add, class Flat, class Divide, class Rain>
static void rook_habitats(
		Uint64 now, int tx0, int ty0, int tw, int th, int G, std::vector<std::pair<float, float>>& rook_trees,
		const std::vector<Flock>& flocks, Add add, Flat flat_at, Divide floor_div, Rain rain_at) {
	// The extra sites are world-anchored. A roof marks a village,
	// never the actual perch. Search only when first choosing a spot.
	auto settle = [&](const RookSite& site) {
		const auto [tx, ty, h, kind, rail] = site;
		if (tx < 0 || ty < 0 || tx >= c_num_tiles || ty >= c_num_tiles) {
			return;
		}
		if (tx < tx0 || ty < ty0 || tx >= tx0 + tw || ty >= ty0 + th || flocks.size() >= 14) {
			return;
		}
		const uint64_t key = (uint64_t(5) << 48) | (uint64_t(1) << 45) | (uint64_t(kind) << 40) | (uint64_t(tx) << 20) | ty;
		const auto     it  = flock_states.find(key);
		Perch          p{0, 0, 0, tx, ty};
		if (it != flock_states.end() && it->second.roosts && now - it->second.seen <= 10000) {
			const auto& st = it->second;
			p.x            = st.roost_x;
			p.y            = st.roost_y;
			p.z            = st.roost_z;
		} else {
			// Retry a blocked site occasionally, not every rendered frame.
			static std::unordered_map<uint64_t, Uint64> retry;
			if (retry.size() > 512) {
				retry.clear();
			}
			auto& next = retry[key];
			if (now < next) {
				return;
			}
			next = now + 3000;
			if (kind == RookHabitat::Meadow) {
				int nearby = 0;
				for (const auto& tree : roosts) {
					const int dx = tree.tx - tx, dy = tree.ty - ty;
					if (dx * dx + dy * dy <= 64 && (++nearby >= 3 || tree.palm)) {
						return;
					}
				}
			}
			if (rail) {
				if (!fit_rook(rail, true, p)) {
					return;
				}
			} else {
				bool found = false;
				for (int i = 0; i < 24 && !found; ++i) {
					const uint32 r      = Hash32(h + i);
					const int    radius = 2 + i / 3, span = 2 * radius + 1;
					const int    x = tx + int(r % span) - radius, y = ty + int((r >> 16) % span) - radius;
					if (x < 0 || y < 0 || x >= c_num_tiles || y >= c_num_tiles) {
						continue;
					}
					const auto m      = flat_at(x, y);
					const bool street = kind == RookHabitat::Village && m == Gbuf::Solid;
					if ((!street && m != Gbuf::Grass && m != Gbuf::Track) || !Open_ground(x, y)) {
						continue;
					}
					p.x   = float(x * c_tilesize + 4);
					p.y   = float(y * c_tilesize + 4);
					p.z   = Terrain::get().raised() ? std::round(Terrain::get().at_px(p.x, p.y)) : 0.f;
					found = true;
				}
				if (!found) {
					return;
				}
			}
			if (rain_at(p.x, p.y) >= .6f) {
				return;
			}
			for (auto [x, y] : rook_trees) {
				if ((p.x - x) * (p.x - x) + (p.y - y) * (p.y - y) < 96.f * 96.f) {
					return;
				}
			}
			if (std::getenv("VR_TRACE_ROOK")) {
				SDL_Log("rook habitat %d tile %d %d z %d", int(kind), int(p.x) / 8, int(p.y) / 8, int(p.z));
			}
		}
		rook_trees.emplace_back(p.x, p.y);
		add(key, 5, p.x, p.y, p.z, 0.f, 1, h, &p);
	};
	for (const auto& site : rook_sites) {
		settle(site);
	}
	for (const auto& p : perches) {
		const uint32 h = Hash_tile(p.tx, p.ty, 0xb41au);
		if (h % 6 == 0) {
			settle({p.tx, p.ty, h, RookHabitat::Village, nullptr});
		}
	}
	// Uncultivated open fields, well clear of woods.
	for (int gy = floor_div(ty0, G); gy <= floor_div(ty0 + th, G); ++gy) {
		for (int gx = floor_div(tx0, G); gx <= floor_div(tx0 + tw, G); ++gx) {
			const uint32 h = Hash_tile(gx, gy, 0x231bu);
			if (h % 6) {
				continue;
			}
			const int x = gx * G + int((h >> 8) % G), y = gy * G + int((h >> 16) % G);
			if (flat_at(x, y) == Gbuf::Grass) {
				settle({x, y, h, RookHabitat::Meadow, nullptr});
			}
		}
	}
}
