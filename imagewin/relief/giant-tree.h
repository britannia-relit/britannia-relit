#pragma once

namespace relit {
	// The trunk (631) and boughs (643) form a single 136 by 136 sprite.
	// Offsets include the lift already projected into the original art.
	// All three Britannian trees use these offsets, with different lifts.
	struct TreePart {
		int dx, dy;

		int root_dx(int lift) const {
			return (dx - 4 * lift) / 8;
		}

		int root_dy(int lift) const {
			return (dy - 4 * lift) / 8;
		}
	};

	constexpr inline TreePart giant_part(int frame) {
		return {frame == 1 ? 8 : 64, frame == 0 ? 8 : 64};
	}

	constexpr inline bool giant_shape(int shape, int frame) {
		return (shape == 631 && frame >= 0 && frame <= 1) || (shape == 643 && frame >= 0 && frame <= 2);
	}
}    // namespace relit
