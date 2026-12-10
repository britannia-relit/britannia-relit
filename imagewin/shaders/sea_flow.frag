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
 *  sea_flow.frag - The first half of a step of the sea (sea.glsl): the
 *  flow through each texel's east and south sides, carried on by itself,
 *  pushed by the slope of the water's surface, slowed by the bed, and
 *  stopped where there's no water to flow.  Out at sea it's kept to the
 *  swell; people wading and ships push the water along.  Writes the
 *  surface height (moved with the view), the new flow and the bed.
 */

layout(location = 1) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

layout(set = 2, binding = 1) uniform sampler2D u_state;    // The last step (sea_level.frag).
layout(set = 2, binding = 2) uniform sampler2D u_gbuf;
layout(set = 2, binding = 3) uniform sampler2D u_mask;
layout(set = 2, binding = 4) uniform sampler2D u_shore;

#include "frame.glsl"
#include "sea.glsl"

// The last step's texel t (moved with the view).
vec4 last(ivec2 t) {
	return texelFetch(u_state, sea_clamp(t + ivec2(round(sea.xy))), 0);
}

// Its channel c (1: u, 2: v) at x, in texels (bilinear).
float last_at(vec2 x, int c) {
	ivec2 i = ivec2(floor(x));
	vec2  f = x - floor(x);
	return mix(mix(last(i)[c], last(i + ivec2(1, 0))[c], f.x), mix(last(i + ivec2(0, 1))[c], last(i + ivec2(1, 1))[c], f.x), f.y);
}

/*
 *  The flow through a side, 'across' it (+ out of the texel 'a' into 'b',
 *  whose beds are ba, bb) after the surface's slope pushed it, slowed by
 *  the bed; 0 if there's no water on the side it would come from.
 */
float flow(float across, vec4 a, vec4 b, float ba, float bb, float dt) {
	if (sea_wall(ba) || sea_wall(bb)) {
		return 0.0;
	}
	float sa = max(a.r, ba);
	float sb = max(b.r, bb);
	float u  = across - SEA_G * dt * (sb - sa);
	// (Only as deep as it is over the higher bed: a wave washing up onto
	// the sand pours over its edge.)
	float h = max((u > 0.0 ? sa : sb) - max(ba, bb), 0.0);
	if (h <= SEA_DRY) {
		return 0.0;
	}
	// Friction on the bed: little out at sea, more in the thin wash on the
	// sand, which runs up it, slows to a stop and drains back.  (Too much
	// of it and the wash stops a texel or two up the sand, and the beach
	// never moves.)
	float hh = max(h, 0.05);
	u /= 1.0 + dt * (0.01 + 0.012 * abs(u) / hh + 0.005 / hh);
	return clamp(u, -12.0, 12.0);
}

void main() {
	ivec2 t    = ivec2(floor(v_uv * tex_size.xy));
	float dt   = sea.z;
	float time = tex_size.z;
	// Afresh: the swell out at sea, still water nearer in (it comes in as
	// it's stepped on).  So too what's just come into the grid at its edge
	// as the view moved (nothing of it was in the last step).
	ivec2 from = t + ivec2(round(sea.xy));
	if (dt <= 0.0 || any(lessThan(from, ivec2(0))) || any(greaterThanEqual(from, sea_size()))) {
		float b = sea_bed(t);
		if (sea_wall(b) || b >= 0.0) {
			o_color = vec4(sea_wall(b) ? 0.0 : b, 0.0, 0.0, b);
			return;
		}
		float open_coast = sea_open_coast(t) * smoothstep(12.0, 40.0, texelFetch(u_shore, t, 0).r);
		o_color          = vec4(open_coast > 0.0 ? sea_swell(t, -b, time) * open_coast : vec3(0.0), b);
		return;
	}
	vec4 P0 = last(t);
	vec4 PE = last(t + ivec2(1, 0));
	vec4 PS = last(t + ivec2(0, 1));
	vec4 PW = last(t - ivec2(1, 0));
	vec4 PN = last(t - ivec2(0, 1));
	// (The bed as the last step found it: sea_level.frag finds it anew.)
	float b0 = P0.a;
	float bE = PE.a;
	float bS = PS.a;
	// Carried along by itself (back along the flow, a step's worth).
	vec2  xu = vec2(t) + vec2(0.5, 0.0);    // (u is on the east side, v on the south.)
	vec2  xv = vec2(t) + vec2(0.0, 0.5);
	float v_at_u = 0.25 * (P0.b + PE.b + PN.b + last(t + ivec2(1, -1)).b);
	float u_at_v = 0.25 * (P0.g + PW.g + PS.g + last(t + ivec2(-1, 1)).g);
	float u = last_at(xu - dt * vec2(P0.g, v_at_u) - vec2(0.5, 0.0), 1);
	float v = last_at(xv - dt * vec2(u_at_v, P0.b) - vec2(0.0, 0.5), 2);
	// Where a wave breaks, the churn evens the flow out: in the water, not
	// at the edge of the wash on the sand (there it only braked the
	// run-up against the stillness of the dry cells ahead, and the wash
	// stopped a texel or two up the beach).
	float steep_u = abs(max(PE.r, bE) - max(P0.r, b0)) * (b0 < 0.0 && bE < 0.0 ? 1.0 : 0.0);
	float steep_v = abs(max(PS.r, bS) - max(P0.r, b0)) * (b0 < 0.0 && bS < 0.0 ? 1.0 : 0.0);
	u += dt * 4.0 * smoothstep(0.15, 0.4, steep_u) * (PW.g + PE.g + PN.g + PS.g - 4.0 * P0.g) * 0.25;
	v += dt * 4.0 * smoothstep(0.15, 0.4, steep_v) * (PW.b + PE.b + PN.b + PS.b - 4.0 * P0.b) * 0.25;
	u = flow(u, P0, PE, b0, bE, dt);
	v = flow(v, P0, PS, b0, bS, dt);
	float eta = sea_wall(b0) ? 0.0 : max(P0.r, b0);

	// Out at sea, and round the edges of the grid (off the screen), kept to
	// the swell, or to still water; gently out at sea, so that the wakes of
	// ships and the like die away there only slowly.
	if (!sea_wall(b0) && b0 < 0.0) {
		vec2  edge_d = min(vec2(t), vec2(sea_size() - 1 - t));
		float edge   = 1.0 - smoothstep(4.0, 20.0, min(edge_d.x, edge_d.y));
		float deep   = smoothstep(34.0, 56.0, texelFetch(u_shore, t, 0).r);
		if (edge + deep > 0.0) {
			float open_coast = sea_open_coast(t);
			vec3  swell      = open_coast > 0.0 ? sea_swell(t, -b0, time) * open_coast : vec3(0.0);
			float k          = 1.0 - exp(-dt * (0.8 * deep * open_coast + 4.0 * edge));
			eta              = mix(eta, swell.x, k);
			u                = mix(u, swell.y, k);
			v                = mix(v, swell.z, k);
		}
	}

	// People wading draw the water along with them, and ships push it
	// aside: a bow wave, a trough behind, the wake running out from them.
	// Where a fish broke the water, a rise of it, spreading in rings.
	vec2 pu = xu + 0.5;    // (Texel centres: + 0.5.)
	vec2 pv = xv + 0.5;
	for (int i = 0; i < int(counts.z + 0.5); i++) {
		vec4 A      = walkers[2 * i];
		vec4 B      = walkers[2 * i + 1];
		int  ground = int(B.z + 0.5);
		vec2 at     = A.xy - A.z;
		if (ground == 1) {
			float r2 = max(A.w * A.w * 0.8, 4.0);
			float ku = exp(-dot(pu - at, pu - at) / r2);
			float kv = exp(-dot(pv - at, pv - at) / r2);
			u        = mix(u, B.x, 1.0 - exp(-dt * 5.0 * ku));
			v        = mix(v, B.y, 1.0 - exp(-dt * 5.0 * kv));
		} else if (ground == 4) {
			float speed = length(B.xy);
			if (speed > 0.5) {
				vec2  dir  = hull_way(B.xy / speed, B.w);
				vec2  side = vec2(-dir.y, dir.x);
				float beam = max(A.w * 0.6, 2.0);
				float len  = max(hull_half_length(B.w), 2.0);
				vec2  qu   = vec2(dot(pu - at, dir) / len, dot(pu - at, side) / beam);
				vec2  qv   = vec2(dot(pv - at, dir) / len, dot(pv - at, side) / beam);
				// (Most at the bow, which shoulders the water ahead of it.)
				float bow_u = 0.6 + 0.9 * smoothstep(-0.2, 1.0, qu.x);
				float bow_v = 0.6 + 0.9 * smoothstep(-0.2, 1.0, qv.x);
				u           = mix(u, B.x, 1.0 - exp(-dt * 8.0 * bow_u * (1.0 - smoothstep(0.6, 1.0, length(qu)))));
				v           = mix(v, B.y, 1.0 - exp(-dt * 8.0 * bow_v * (1.0 - smoothstep(0.6, 1.0, length(qv)))));
			}
		} else if (ground == 5 && B.w < 0.15 && b0 < 0.0) {
			vec2 c = vec2(t) + 0.5 - A.xy;
			eta += dt * 5.0 * exp(-dot(c, c) / 3.0) * A.w * 0.5;    // (Radius 2 a fish's, 1 a frog's.)
		}
	}
	o_color = vec4(eta, u, v, b0);
}
