// Soft height strokes. During a drag only the renderer sees the preview.
// Commit the net change to the active layer and undo stack on release.
constexpr int height_limit = 32767;

Terrain::Heights& active_heights() {
	return ed.stack.layers[ed.stack.active].heights;
}

int height_at(const Terrain::Heights& heights, const TileKey& key) {
	auto it = heights.find(key);
	return it == heights.end() ? 0 : it->second;
}

void accumulate_heights(Terrain::Heights& dst, const Terrain::Heights& src, int sign = 1) {
	for (const auto& [key, q] : src) {
		int& total = dst[key];
		total += sign * q;
		if (total == 0) {
			dst.erase(key);
		}
	}
}

// Sample the displayed centre of the first tile, rounded to the nearest
// quarter unit. Use one fixed elevation for the entire sweep.
int flatten_target(const Tile_coord& p, bool reuse) {
	if (reuse && ed.sculpt.plateau_q >= 0) {
		return ed.sculpt.plateau_q;
	}
	auto& land = Terrain::get();
	return (land.corner_q(p.tx, p.ty) + land.corner_q(p.tx + 1, p.ty) + land.corner_q(p.tx, p.ty + 1)
			+ land.corner_q(p.tx + 1, p.ty + 1) + 2)
		   / 4;
}

void finish_terrain(bool commit) {
	auto& b = ed.sculpt;
	if (b.sizing && !commit) {
		b.radius = b.start_radius;
	}
	if (b.texture && b.drawing) {
		finish_texture(commit);
	} else if (commit && b.drawing && b.stroke.empty()) {
		notice(b.leveling()      ? "Already at the target height or protected water"
			   : !b.direction    ? "No height edits here on this layer"
			   : b.direction < 0 ? "Already at the minimum height"
								 : "Water or maximum height reached");
	}
	b.sizing = b.drawing = b.connected = false;
	if (b.stroke.empty()) {
		return;
	}
	if (commit) {
		Edit change{};
		change.map = ed.map;
		change.heights.swap(b.stroke);
		accumulate_heights(active_heights(), change.heights);
		remember(std::move(change));
		ed.dirty = true;
	} else {
		Terrain::get().adjust(b.stroke, -1);
		game()->set_all_dirty();
		b.stroke.clear();
	}
}

void drag_terrain() {
	auto& b = ed.sculpt;
	if (b.sizing) {
		b.radius = std::clamp(b.start_radius + (ed.px - b.start_x) / 10, 1, 32);
		return;
	}
	if (!b.drawing) {
		return;
	}
	auto& land = Terrain::get();
	if (ed.over_ui || (!b.texture && !land.active()) || game()->get_map()->get_num() != ed.map) {
		b.connected = false;
		return;
	}
	// Sweep a disc between input samples. Apply only the strongest weight
	// at each corner per stroke, independent of event rate and dwell time.
	int dx = Tile_coord::delta(ed.pos.tx, b.anchor.tx);
	int dy = Tile_coord::delta(ed.pos.ty, b.anchor.ty);
	if (b.connected && !dx && !dy) {
		return;
	}
	if (!b.connected || std::abs(dx) > 256 || std::abs(dy) > 256) {
		dx = dy = 0;
	}
	b.anchor    = ed.pos;
	b.connected = true;
	if (b.texture) {
		drag_texture(dx, dy);
		return;
	}
	const int len2 = dx * dx + dy * dy, r = b.radius;
	// A level brush has a flat centre and an adjustable transition to the
	// surrounding slopes. Even a one-tile brush levels all four corners.
	const double     falloff = r - std::sqrt(0.5);
	const double     feather = b.leveling() ? std::min(falloff, r * b.edge / 100.0) : falloff;
	Terrain::Heights diff;
	for (int y = std::min(0, dy) - r + 1; y <= std::max(0, dy) + r; ++y) {
		for (int x = std::min(0, dx) - r + 1; x <= std::max(0, dx) + r; ++x) {
			const double u = x - 0.5, v = y - 0.5;
			const double t = len2 ? std::clamp((u * dx + v * dy) / len2, 0.0, 1.0) : 0;
			const double d = std::hypot(u - t * dx, v - t * dy);
			if (d >= r) {
				continue;
			}
			// Give all four corners of the centre tile full strength.
			const double  f      = feather > 0 ? std::min(1.0, (r - d) / feather) : 1.0;
			const double  weight = f * f * (3 - 2 * f);
			const int     tx = FIX_COORD(ed.pos.tx + x), ty = FIX_COORD(ed.pos.ty + y);
			const TileKey key{ed.map, tx, ty};
			const int     base     = height_at(active_heights(), key);
			const int     previous = height_at(b.stroke, key);
			int           peak     = -base;
			int           original = 0;
			if (b.mode != HeightRestore) {
				const auto current = land.editable_height_q(tx, ty);
				if (!current) {
					continue;
				}
				// Subtract the live preview so repeated mouse events never
				// resample the slope or build up the feathered rim.
				original = *current - previous;
				if (b.leveling()) {
					peak = (b.mode == HeightZero ? 0 : b.plateau_q) - original;
				} else {
					peak = b.direction * b.strength;
				}
			}
			int target = int(std::lround(peak * weight));
			if (b.mode != HeightRestore) {
				target = std::clamp(target, -std::max(0, original), std::max(0, 255 - original));
			}
			if (std::abs(target) <= std::abs(previous)) {
				continue;
			}
			const int q = std::clamp(base + target, -height_limit, height_limit) - base - previous;
			if (q) {
				diff.emplace(key, q);
			}
		}
	}
	if (!diff.empty()) {
		accumulate_heights(b.stroke, diff);
		land.adjust(diff);
		game()->set_all_dirty();
	}
}

void begin_terrain(bool reverse) {
	auto& b = ed.sculpt;
	if (b.sizing || b.drawing || !can_edit()) {
		return;
	}
	if (b.texture) {
		if (game()->get_main_actor()->get_lift() != 0) {
			notice("Stand at ground level to paint terrain");
			return;
		}
		b.direction = b.eraser != reverse ? 0 : 1 + b.choice;
		if (b.direction && !texture_item(b.direction, ed.pos.tx, ed.pos.ty)) {
			notice("This texture is unavailable in this campaign");
			return;
		}
		b.drawing = true;
		drag_terrain();
		return;
	}
	if (!Terrain::get().active()) {
		notice("Terrain needs outdoor lighting and Hills enabled");
		return;
	}
	if (b.mode == HeightFlatten) {
		b.plateau_q = flatten_target(ed.pos, reverse);
	}
	b.direction = (b.mode == HeightUp) - (b.mode == HeightDown);
	if (reverse) {
		b.direction = -b.direction;
	}
	b.drawing = true;
	drag_terrain();
}

void terrain_action(int a) {
	auto& b = ed.sculpt;
	if (a == HeightTool || a == TextureTool) {
		const bool enable = !b.active || b.texture != (a == TextureTool);
		cancel();
		b.texture = a == TextureTool;
		b.active  = enable;
		aim();
	} else if (a >= TextureChoice) {
		b.choice = a - TextureChoice;
		b.eraser = false;
	} else if (a == TextureErase) {
		b.eraser = !b.eraser;
	} else if (a == RadiusLess || a == RadiusMore) {
		b.radius = std::clamp(b.radius + (a == RadiusMore ? 1 : -1), 1, 32);
	} else if (a == PowerLess || a == PowerMore) {
		if (b.texture) {
			b.softness = std::clamp(b.softness + (a == PowerMore ? 5 : -5), 0, 100);
		} else if (b.leveling()) {
			b.edge = std::clamp(b.edge + (a == PowerMore ? 5 : -5), 0, 100);
		} else if (b.mode != HeightRestore) {
			b.strength = std::clamp(b.strength + (a == PowerMore ? 1 : -1), 1, 32);
		}
	} else {
		b.mode = a;
	}
}

// World v3 and newer share height records with the workshop sidecar.
void write_heights(std::ostream& out, const Terrain::Heights& heights) {
	for (const auto& [key, q] : heights) {
		const auto [map, x, y] = key;
		out << "height " << map << ' ' << x << ' ' << y << ' ' << q << '\n';
	}
}

bool read_height(std::istream& in, int map, Terrain::Heights& heights) {
	int x, y, q;
	return (in >> x >> y >> q) && x >= 0 && x < c_num_tiles && y >= 0 && y < c_num_tiles && q && q >= -height_limit
		   && q <= height_limit && heights.emplace(TileKey{map, x, y}, q).second;
}

void load_workshop_terrain(const fs::path& path) {
	try {
		if (!fs::exists(path)) {
			return;
		}
		if (!fs::is_regular_file(path) || fs::file_size(path) >= 64 * 1024 * 1024) {
			throw std::runtime_error("Invalid workshop terrain file");
		}
		std::ifstream    in(path);
		Terrain::Heights heights;
		Textures         textures;
		string           line;
		while (std::getline(in, line)) {
			std::istringstream row(line);
			string             kind;
			int                map;
			if (heights.size() + textures.size() >= 1000000 || !(row >> kind >> map) || map < 0 || map > 3
				|| !(kind == "height" ? read_height(row, map, heights) : kind == "texture" && read_texture(row, map, textures))
				|| !(row >> std::ws).eof()) {
				throw std::runtime_error("Invalid workshop terrain");
			}
		}
		if (!in.eof() || in.bad()) {
			throw std::runtime_error("Cannot read workshop terrain");
		}
		Terrain::get().adjust(heights);
		if (!base_id() && project()) {
			active_heights()  = std::move(heights);
			active_textures() = std::move(textures);
		} else {
			ed.base_textures = std::move(textures);
		}
		reset_paint_cache();
	} catch (const std::exception& e) {
		ed.terrain_broken = true;
		notice(e.what());
	}
}

void save_workshop_terrain(const fs::path& patch) {
	if (ed.terrain_broken || active_heights().size() + active_textures().size() > 1000000) {
		throw std::runtime_error("Cannot save damaged or oversized terrain data");
	}
	const auto path = patch / "relit-heights.txt";
	fs::remove(path);
	if (!active_heights().empty() || !active_textures().empty()) {
		std::ofstream out;
		out.exceptions(std::ios::failbit | std::ios::badbit);
		out.open(path);
		write_heights(out, active_heights());
		write_textures(out, active_textures());
		if (out.tellp() >= 64 * 1024 * 1024) {
			throw std::runtime_error("Workshop terrain exceeds 64 MB");
		}
		out.close();
	}
}
