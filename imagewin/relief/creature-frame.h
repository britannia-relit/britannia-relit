#pragma once
#include "creature-depth.h"
#include "ibuf8.h"
#include "vgafile.h"
#include <unordered_map>
#include <cstdio>
#include <cstdlib>

namespace relit {
	inline thread_local Relief actor_profile = Relief::None;

	inline Relief actor_relief(int shape, bool black_gate) {
		if (black_gate && shape == 534) {
			return Relief::Wisp;
		}
		return shape == 492 ? Relief::Alligator : Relief::None;
	}

	inline Relief tree_profile(const Gbuf_stamp& s) {
		if (s.material & Gbuf::Laden) {
			return Relief::Pine;
		}
		// The branch sections of a multipart tree are only one lift thick.
		return s.zb - s.za == 4 && s.xb - s.xa >= 56 ? Relief::Bough : Relief::Crown;
	}

	inline CreatureDepth creature_map(
			Shape_frame* f, int xs, int ys, int zs, Relief relief = Relief::None, int first = 255, int frame = 0,
			const uint8* palette = nullptr, int joins = 0) {
		CreatureDepth map;
		int           w = f->get_width(), h = f->get_height();
		if (w <= 0 || h <= 0 || w > 1024 || h > 1024 || !f->get_data()) {
			return map;
		}
		Image_buffer8 mask(w, h);
		mask.fill8(255);
		f->paint(&mask, f->get_xleft(), f->get_yabove());
		map.build(
				mask.get_bits(), mask.get_line_width(), w, h, f->get_xleft(), f->get_yabove(), xs, ys, zs, relief, first, frame,
				palette, joins);
		return map;
	}

	inline const CreatureDepth& cached_pose(Shape_frame* frame, const Gbuf_stamp& s, Relief kind) {
		struct Entry {
			const void*   data;
			int           xs, ys, zs;
			Relief        kind;
			CreatureDepth map;
		};

		static std::unordered_map<const Shape_frame*, Entry> cache;
		const int                                            xs = s.xb - s.xa, ys = s.yb - s.ya, zs = s.zb - s.za;
		auto                                                 it = cache.find(frame);
		if (it == cache.end() || it->second.data != frame->get_data() || it->second.xs != xs || it->second.ys != ys
			|| it->second.zs != zs || it->second.kind != kind) {
			if (cache.size() >= 2048) {
				cache.clear();
			}
			auto map = creature_map(frame, xs, ys, zs, kind);
			if (s.profile == Gbuf_stamp::Crown && std::getenv("VR_TRACE_RELIEF")) {
				std::fprintf(
						stderr, "VR %s %dx%d visible %d peak %d\n", kind == Relief::Pine ? "pine" : "tree", map.w, map.h,
						map.opaque, map.peak);
			}
			it = cache.insert_or_assign(frame, Entry{frame->get_data(), xs, ys, zs, kind, std::move(map)}).first;
		}
		return it->second.map;
	}

	// Called at the actual frame draw, after facing, animation and remapping
	// have selected the art. The temporary mask has no G-buffer and cannot
	// recursively build a map. Equipment is drawn separately.
	struct PoseScope {
		CreaturePose previous = painted_pose;

		PoseScope(Shape_frame* frame, Image_buffer8* win, int x, int y) {
			painted_pose = {};
			if (!win->get_gbuffer()) {
				return;
			}
			const auto& s = win->get_gstamp();
			if ((ground_pose.map || ground_pose.decal) && !(s.flags & Gbuf::Actor)) {
				painted_pose = ground_pose;
				return;
			}
			if (s.mode != Gbuf_stamp::Box) {
				return;
			}
			const bool tree  = s.profile == Gbuf_stamp::Crown;
			const bool actor = (s.flags & Gbuf::Actor) != 0;
			// A placed ghost can use the same artwork as a moving NPC.
			// Leave the equipment pass on its own stamp.
			if (!tree && (actor ? (s.material & (Gbuf::Held | 15)) != Gbuf::Person : !ground_pose.spectral)) {
				return;
			}
			const auto  kind = tree ? tree_profile(s) : actor_profile;
			const auto& map  = cached_pose(frame, s, kind);
			if (map.opaque) {
				painted_pose = {&map, x - frame->get_xleft(), y - frame->get_yabove(), false, ground_pose.spectral && !tree};
			}
		}

		~PoseScope() {
			painted_pose = previous;
		}
	};
}    // namespace relit
