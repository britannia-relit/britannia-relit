#version 450
#extension GL_GOOGLE_include_directive : require

/*
 *  Copyright (C) 2026  Britannia Relit
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 */
/*
 *  sea_level.frag - The second half of a step of the sea (sea.glsl): the
 *  water's surface rises or falls by what flows in and out through each
 *  texel's four sides (as deep as the water is on the side it comes from).
 *  And the bed under it is found anew: where it moved (under something
 *  moving, or as the shore's found a little differently as the view
 *  scrolls), the water in the shallows and on the sand keeps its depth,
 *  so the sand stays dry; out at sea, its height.
 */

layout(location = 1) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

layout(set = 2, binding = 1) uniform sampler2D u_state;    // sea_flow.frag.
layout(set = 2, binding = 2) uniform sampler2D u_gbuf;
layout(set = 2, binding = 3) uniform sampler2D u_mask;
layout(set = 2, binding = 4) uniform sampler2D u_shore;

#include "frame.glsl"
#include "sea.glsl"

vec4 at(ivec2 t) {
	return texelFetch(u_state, sea_clamp(t), 0);
}

bool wall(vec4 s) {
	return sea_wall(s.a);
}

// What flows across the side between a (the - side) and b, at 'across'.
float flux(vec4 a, vec4 b, float across) {
	if (wall(a) || wall(b)) {
		return 0.0;
	}
	float up = across > 0.0 ? max(a.r, a.a) : max(b.r, b.a);
	return across * max(up - max(a.a, b.a), 0.0);
}

void main() {
	ivec2 t  = ivec2(floor(v_uv * tex_size.xy));
	vec4  s  = at(t);
	float dt = sea.z;
	if (dt <= 0.0) {
		o_color = s;
		return;
	}
	float b = sea_bed(t);
	if (sea_wall(b)) {
		o_color = vec4(0.0, 0.0, 0.0, b);
		return;
	}
	float eta   = 0.0;
	float old_b = min(b, 0.0);    // (Where there was a wall: still water, or dry sand.)
	if (!wall(s)) {
		vec4  w    = at(t - ivec2(1, 0));
		vec4  n    = at(t - ivec2(0, 1));
		float out_ = flux(s, at(t + ivec2(1, 0)), s.g) - flux(w, s, w.g) + flux(s, at(t + ivec2(0, 1)), s.b) - flux(n, s, n.b);
		eta        = max(max(s.r, s.a) - dt * out_, s.a);
		old_b      = s.a;
	}
	vec2 flow_ = s.gb;
	if (abs(b - old_b) > 0.3) {
		// The bed jumped (land where there was sea, or sea where there was
		// land): water at rest there, or dry sand, not the water that was
		// (sea water kept on land would flood it).
		eta   = max(b, 0.0);
		flow_ = vec2(0.0);
	} else {
		eta += (b - old_b) * smoothstep(-1.5, -0.5, b);
	}
	// Land round the grid's edge (off the screen) stays dry, and the wash
	// is never deeper on the sand than a wave's run up it.
	vec2 edge_d = min(vec2(t), vec2(sea_size() - 1 - t));
	if (b > 0.0 && min(edge_d.x, edge_d.y) < 12.0) {
		eta = b;
	}
	eta     = clamp(eta, b, b > 0.0 ? b + 0.6 : 2.0);
	o_color = vec4(eta, flow_, b);
}
