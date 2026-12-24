#pragma once
#include "giant-tree.h"
#include <array>

namespace relit {
	// Paint the four silhouettes into one mask before measuring the crown.
	// Positions and clipping still belong to the individual game objects.
	inline CreaturePose giant_pose(Game_object* obj, int x, int y) {
		auto&      shapes = Shape_manager::get_instance()->get_shapes();
		const int  frame  = obj->get_framenum();
		const bool trunk  = obj->get_shapenum() == 631;
		// The two trunks share a silhouette. Select the local version when
		// drawing the trunk so a replacement frame can still be displayed.
		const int                   root = trunk ? frame : 0;
		std::array<Shape_frame*, 4> parts
				= {shapes.get_shape(631, root), shapes.get_shape(643, 0), shapes.get_shape(643, 1), shapes.get_shape(643, 2)};
		std::array<const void*, 4> data;
		for (int i = 0; i < 4; i++) {
			if (!parts[i] || !parts[i]->is_rle()) {
				return {};
			}
			data[i] = parts[i]->get_data();
		}

		struct Entry {
			std::array<const void*, 4> data{};
			CreatureDepth              map;
		};

		static Entry  cache[2];
		auto&         entry = cache[root];
		constexpr int size = 136, foot = 127;
		if (data != entry.data || !entry.map.opaque) {
			Image_buffer8 mask(size, size);
			mask.fill8(255);
			parts[0]->paint(&mask, foot, foot);
			for (int i = 0; i < 3; i++) {
				const TreePart at = giant_part(i);
				parts[i + 1]->paint(&mask, foot - at.dx, foot - at.dy);
			}
			auto& m = entry.map;
			m.build(mask.get_bits(), mask.get_line_width(), size, size, foot, foot, 32, 32, 28, Relief::Crown);
			// Keep the broad canopy below the stereo search limit even
			// on a hill, without clipping its uppermost leaves.
			for (auto& h : m.height) {
				h = uint8((3 * int(h) + 2) / 4);
			}
			m.peak     = (3 * m.peak + 2) / 4;
			entry.data = data;
			if (std::getenv("VR_TRACE_RELIEF")) {
				std::fprintf(stderr, "VR giant tree %d pixels %d peak %d\n", root, m.opaque, m.peak);
			}
		}
		const TreePart at = trunk ? TreePart{0, 0} : giant_part(frame);
		return {&entry.map, x + at.dx - foot, y + at.dy - foot, false, false, trunk ? 0 : 4 * obj->get_lift()};
	}
}    // namespace relit
