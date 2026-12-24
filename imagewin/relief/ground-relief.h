#pragma once
#include "creature-frame.h"
#include "game.h"
#include "hdlights.h"
#include "shapeid.h"
#include "shapevga.h"
#include "giant-map.h"
#include <cstdio>
#include <cstdlib>

namespace relit {
	inline bool surface_decal(int shape) {
		// Dust has two ids, including scattered patches with unsupported
		// lifts. Wall soot also needs the surface behind it, pixel by pixel.
		return GAME_BG && (shape == 209 || shape == 224 || shape == 204 || shape == 207);
	}

	inline bool spectral_shape(int shape) {
		// Rowena and the other Skara Brae ghosts can be made entirely
		// of palette transforms. They need a body even without opaque ink.
		return GAME_BG && (shape == 299 || shape == 317 || shape == 337 || shape == 354 || shape == 519 || shape == 534);
	}

	// Resolve only known loose objects. Stone material is shared with cliffs,
	// paved ground and building parts whose seams must stay aligned.
	inline Relief profile_for(int shape, int frame, const Shape_info& info) {
		if (GAME_BG || GAME_SI) {
			if (auto profile = natural_profile(shape, frame, GAME_SI); profile != Relief::None) {
				return profile;
			}
			if (auto profile = vehicle_profile(shape, frame, GAME_SI); profile != Relief::None) {
				return profile;
			}
			if (auto profile = furniture_profile(shape, frame, GAME_SI); profile != Relief::None) {
				return profile;
			}
			if (auto profile = prop_profile(shape, frame, GAME_SI); profile != Relief::None) {
				return profile;
			}
			if (auto profile = weapon_profile(shape, frame, GAME_SI); profile != Relief::None) {
				return profile;
			}
			if (auto profile = armour_profile(shape, frame, GAME_SI); profile != Relief::None) {
				return profile;
			}
			if (auto profile = fire_profile(shape, frame, GAME_SI); profile != Relief::None) {
				return profile;
			}
			if (auto profile = remains_profile(shape, frame, GAME_SI); profile != Relief::None) {
				return profile;
			}
			if (shape == 657 || shape == 678) {
				return Relief::Curtain;
			}
			if (shape == 293 || shape == 849) {
				return Relief::Tapestry;
			}
			if (GAME_BG && shape == 286) {
				return Relief::Banner;
			}
			if (shape == 696 || shape == 1011) {
				// Same spread ranges as Sleep_schedule, including the last
				// unmade frame. The sheets have their own lift.
				const int f = frame & 31;
				const int first = GAME_BG ? 3 : 7;
				if (f >= first && f <= first + 13) {
					return Relief::Quilt;
				}
				return GAME_SI && f == 3 ? Relief::Futon : Relief::Bed;
			}
			if (shape == 898) {
				return Relief::Altar;
			}
			if (shape == 718 || (GAME_BG && shape == 577) || (GAME_SI && shape == 724)) {
				return Relief::Pedestal;
			}
			if (GAME_SI) {
				switch (shape) {
				case 305: case 743:
					return Relief::Serpent;
				case 881:
					return Relief::Shattered;
				case 153:
					return Relief::Spout;
				case 326:
					return Relief::StoneBasin;
				case 322: case 714:
					return Relief::Trough;
				case 412: case 688: case 998:
					return Relief::Statue;
				}
			}
			if (shape == 854) {
				return Relief::Statue;
			}
		}
		// These multipart trees do not have the forest material. The blue
		// tree has its rooted frame at lift 0 and a second piece at lift 8.
		if (GAME_SI && shape == 1023) {
			return Relief::Bough;
		}
		if (GAME_BG) {
			const int f = frame & 31;
			if (shape == 312 || shape == 363) {
				return Relief::Futon;
			}
			if (shape == 715) {
				return Relief::Tombstone;
			}
			if (shape == 486 || shape == 945 || (shape == 906 && f < 3)) {
				return Relief::Statue;
			}
			if (shape == 906 && f == 3) {
				return Relief::Plinth;
			}
			if (shape == 655 && f < 4) {
				return Relief::Topiary;
			}
			if (shape == 744 && f == 0) {
				return Relief::Telescope;
			}
			if (shape == 893 && f < 5) {
				return Relief::Basin;
			}
			// The third Knight's Bridge frame is the treasure on the board.
			if (shape == 194 && f < 2) {
				return Relief::BridgeFigure;
			}
			// The tall back and free arm are adjacent pieces. Other frames
			// in these sheets include ordinary furniture and beds.
			if (shape == 292 && (f == 18 || f == 22)) {
				return Relief::Throne;
			}
			if (shape == 897 && f <= 1) {
				return Relief::Arm;
			}
			if (shape == 470) {
				return Relief::Well;
			}
			if (shape == 740) {
				return Relief::Winch;
			}
			if (shape == 748) {
				return Relief::Souls;
			}
			if (shape == 418) {
				return f <= 2 ? Relief::Skull : Relief::Bone;
			}
			if (shape == 201 || shape == 202) {
				return (shape == 202 && (f & 1)) ? Relief::Ash : Relief::Debris;
			}
			if (shape == 342 || shape == 343 || (shape == 331 && f <= 10)) {
				return Relief::Boulder;
			}
			if (shape == 185 && f == 3) {
				return Relief::Fallen;
			}
			if (shape == 185 || shape == 325 || (shape == 310 && f >= 3)) {
				return Relief::BareTree;
			}
			if (shape == 619 && f < 4) {
				return Relief::Fern;
			}
			if (shape == 826) {
				return (frame & 31) == 1 ? Relief::Crown : Relief::Bough;
			}
		}
		if (info.is_body_shape() || shape == 400 || shape == 414 || shape == 507 || shape == 762 || shape == 778 || shape == 892
			|| (GAME_BG && shape == 867) || (GAME_SI && (shape == 402 || shape == 730))) {
			return Relief::Prone;
		}
		if (shape == 203 || shape == 331 || shape == 341 || shape == 342 || shape == 343
			|| (shape == 316 && !(GAME_SI && (frame & 31) >= 5 && (frame & 31) <= 8))) {
			return Relief::Stone;
		}
		return Relief::None;
	}

	// Material tags cover both games' wall sets, including the additional
	// Serpent Isle frames. Select the smaller timber families individually:
	// the same finish also appears on chairs, tables and bookshelves.
	inline Relief building_profile(int shape, int frame, const Gbuf_stamp& box) {
		if ((box.material & 15) == Gbuf::Cave && box.zb > box.za && !(box.flags & (Gbuf::Actor | Gbuf::Door | Gbuf::Ground))) {
			return Relief::CaveRock;
		}
		if (box.mode != Gbuf_stamp::Box || box.zb <= box.za || (box.material & 15) != Gbuf::Solid
			|| (box.flags & (Gbuf::Actor | Gbuf::Ground)) || box.ramp || box.snap_top) {
			return Relief::None;
		}
		if (box.flags & Gbuf::Door) {
			return Relief::Door;
		}
		if (!GAME_BG && !GAME_SI) {
			return Relief::None;
		}
		switch (shape) {
		case 212: case 213:
			return Relief::Fortress;
		case 214: case 215:
			return GAME_BG ? Relief::BridgeRail : Relief::None;
		case 515:
			return (frame & 31) < 4 ? Relief::BridgeRail : Relief::None;
		case 870:
			return (frame & 31) < 4 && (frame & 1) ? Relief::BridgeRail : Relief::None;
		case 438: case 732:
			return Relief::Window;
		case 508: case 512:
			return GAME_BG ? Relief::Window : Relief::None;
		case 290: case 291:
			return Relief::Shutter;
		case 322: case 372:
			return GAME_BG ? Relief::Shutter : Relief::None;
		case 378: case 420: case 421: case 422: case 538:
			return Relief::Fence;
		case 804:
			return Relief::Crate;
		case 704: case 819:
			return Relief::Barrel;
		case 544: case 687: case 913: case 920:
			return Relief::Pillar;
		case 746: case 785:
			return GAME_SI ? Relief::Pillar : Relief::None;
		case 216: case 217: case 255: case 347: case 356: case 967: case 1006:
			return Relief::Wall;
		case 829:
			return (frame & 31) >= 4 ? Relief::Marble : Relief::None;
		default:
			// Hd_object_table marks non-emitting solid faces in Object_stamp.
			if (box.glow_kind == Hd_object_table::Masonry) {
				return Relief::Fortress;
			}
			return box.glow_kind == Hd_object_table::Wall ? Relief::Wall : Relief::None;
		}
	}

	inline const CreatureDepth* ground_map(const Game_object* obj, const Gbuf_stamp& box) {
		const int shape = obj->get_shapenum(), frame = obj->get_framenum();
		auto      kind = profile_for(shape, frame, obj->get_info());
		if (kind == Relief::None) {
			kind = building_profile(shape, frame, box);
		}
		if (shape == 912 && GAME_BG && obj->get_map_num() == 0) {
			const auto t = obj->get_tile();
			if (tree_gold(frame, t.tx, t.ty, t.tz)) {
				kind = Relief::GoldScatter;
			}
		}
		if (kind == Relief::None || obj->as_actor()) {
			return nullptr;
		}
		Shape_frame* art = obj->get_shape();
		if (!art || !art->is_rle()) {
			return nullptr;
		}
		const int first = obj->is_translucent() && !obj->get_palette_transform()
								  ? 255 - int(Shape_manager::get_instance()->get_xforms_cnt())
								  : 255;

		struct Entry {
			const void*   data;
			Relief        kind;
			int           first, nominal;
			CreatureDepth map;
		};

		// The same rock can be exposed on either side, or embedded on both.
		const int joins = kind == Relief::CaveRock ? int(box.joined_east) + 2 * int(box.joined_south) : 0;
		static std::unordered_map<const Shape_frame*, Entry> variants[4];
		auto& cache = variants[joins];
		auto it = cache.find(art);
		const int nominal = box.zb - box.za;
		if (it == cache.end() || it->second.data != art->get_data() || it->second.kind != kind || it->second.first != first
			|| it->second.nominal != nominal) {
			if (cache.size() >= 512) {
				cache.clear();
			}
			const auto* palette = scenery_name(kind) ? Game_window::get_instance()->get_win()->get_albedo_palette() : nullptr;
			auto        m       = creature_map(art, box.xb - box.xa, box.yb - box.ya, nominal, kind, first, frame, palette, joins);
			if (kind == Relief::Crown && m.peak > nominal && nominal > 0) {
				// Keep the rooted frame below the separate upper branches.
				for (auto& h : m.height) {
					h = uint8((h * nominal + m.peak / 2) / m.peak);
				}
				m.peak = nominal;
			}
			if (std::getenv("VR_TRACE_RELIEF")) {
				std::fprintf(
						stderr, "VR relief %d:%d %dx%d visible %d peak %d nominal %d %s\n", shape, frame, m.w, m.h, m.opaque,
						m.peak, nominal, scenery_name(kind) ? scenery_name(kind) : "sprite");
			}
			it = cache.insert_or_assign(art, Entry{art->get_data(), kind, first, nominal, std::move(m)}).first;
		}
		return it->second.map.opaque ? &it->second.map : nullptr;
	}

	struct GroundScope {
		CreaturePose old       = ground_pose;
		Relief       old_actor = actor_profile;

		GroundScope(Game_object* obj, const Gbuf_stamp& box, int x, int y, bool enabled = true) {
			if (!enabled) {
				return;
			}
			ground_pose          = {};
			actor_profile        = actor_relief(obj->get_shapenum(), GAME_BG);
			const int shape      = obj->get_shapenum();
			ground_pose.spectral = spectral_shape(shape);
			if (ground_pose.spectral && obj->as_actor() && std::getenv("VR_TRACE_RELIEF")) {
				static int previous_shape = -1, previous_frame = -1;
				const int  frame = obj->get_framenum();
				if (shape != previous_shape || frame != previous_frame) {
					std::fprintf(stderr, "VR spectral %d:%d z %d..%d at %d,%d\n", shape, frame, box.za, box.zb, x, y);
				}
				previous_shape = shape;
				previous_frame = frame;
			}
			if (box.flags & Gbuf::Actor) {
				// Keep the same depth on original poses and in-between frames.
				if (shape == 501 && Game_window::get_instance()->creature_motion(obj->as_actor())) {
					auto* art = Shape_manager::get_instance()->get_shapes().extract_shape(shape);
					if (art && !art->get_from_patch() && !art->get_modified() && art->get_num_frames() == 32) {
						actor_profile = Relief::Cyclops;
					}
				}
				return;
			}
			if (GAME_BG && giant_shape(shape, obj->get_framenum())) {
				ground_pose = giant_pose(obj, x, y);
				if (ground_pose.map) {
					return;
				}
			}
			if (surface_decal(shape)) {
				ground_pose.decal = true;
				return;
			}
			if (auto* map = ground_map(obj, box)) {
				auto* art   = obj->get_shape();
				ground_pose = {map, x - art->get_xleft(), y - art->get_yabove()};
			}
		}

		~GroundScope() {
			ground_pose   = old;
			actor_profile = old_actor;
		}
	};
}    // namespace relit
