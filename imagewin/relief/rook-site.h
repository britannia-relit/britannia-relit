// Included with the wildlife helpers in gamerend.cc.
enum class RookHabitat {
	Fence,
	Crop,
	Mountain,
	Village,
	Meadow
};

struct RookSite {
	int                tx, ty;
	uint32             seed;
	RookHabitat        kind;
	const Game_object* rail;
};

std::vector<RookSite> rook_sites;

void rook_site(const Game_object* obj, Hd_object_table& table) {
	const int  shape = obj->get_shapenum();
	const bool fence = GAME_BG && (shape == 378 || shape == 420 || shape == 421 || shape == 422 || shape == 538);
	const bool crop  = GAME_BG && shape == 423;
	if (!fence && !crop && (shape == 694 || !table.is_joined(shape))) {
		return;
	}
	auto         t    = obj->get_tile();
	const uint32 seed = Hash_tile(t.tx, t.ty, 0xa9d1u);
	if (seed % (fence ? 16 : crop ? 64 : 12)) {
		return;
	}
	rook_sites.push_back(
			{t.tx, t.ty, seed,
			 fence  ? RookHabitat::Fence
			 : crop ? RookHabitat::Crop
					: RookHabitat::Mountain,
			 fence ? obj : nullptr});
}

// Fit only when a bird first settles. Use the same height field and
// sprite origin as the rendered tree, then undo the oblique projection.
bool fit_rook(const Game_object* obj, bool fence, Perch& p) {
	auto* win = Game_window::get_instance();
	// Candidate sites come from the previous lighting pass. A map change
	// or a removed fence may have invalidated the object before this tick.
	auto* chunk = win->get_map()->get_chunk_safely(p.tx / c_tiles_per_chunk, p.ty / c_tiles_per_chunk);
	if (!chunk) {
		return false;
	}
	Object_iterator next(chunk->get_objects());
	const Game_object* current;
	do {
		current = next.get_next();
		if (!current) {
			return false;
		}
	} while (current != obj);
	const auto tile = current->get_tile();
	if (tile.tx != p.tx || tile.ty != p.ty) {
		return false;
	}
	Shape_frame* art = obj->get_shape();
	if (!art || !art->is_rle()) {
		return false;
	}
	int x, y;
	win->get_shape_location(obj, x, y);
	const auto           box = Object_stamp(obj, x, y);
	const auto*          map = box.profile == Gbuf_stamp::Crown ? &relit::cached_pose(art, box, relit::tree_profile(box))
																: relit::ground_map(obj, box);
	relit::CreatureDepth mask;
	if (!map) {
		mask = relit::creature_map(art, 8, 8, 8);
		map  = &mask;
	}
	const auto foot = relit::rook_foot(map->w, map->h, fence, Hash_tile(p.tx, p.ty, 0x3401u) & 1, [&](int u, int v) {
		return map->normals[v * map->w + u] != 0;
	});
	if (foot.x < 0) {
		return false;
	}
	const int z = map == &mask ? box.zb : box.za + map->height[foot.y * map->w + foot.x];
	p.x         = float(win->get_view_px() + x - art->get_xleft() + foot.x + z);
	p.y         = float(win->get_view_py() + y - art->get_yabove() + foot.y + z);
	p.z         = float(z);
	if (std::getenv("VR_TRACE_ROOK")) {
		SDL_Log("rook %s %d,%d shape %d foot %d,%d of %dx%d z %d", fence ? "rail" : "tree", p.tx, p.ty, obj->get_shapenum(), foot.x,
				foot.y, map->w, map->h, z);
	}
	return true;
}
