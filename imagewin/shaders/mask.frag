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
 *  mask.frag - Which game pixels are open water, for the water shaders.
 *  R: 1 = water (0.7 = swamp water), 0 = land; G: 1 = unknown (off the game area, or effects),
 *  or 0.5 for something standing up, like a person, a pier or a ship: not
 *  shore, but the water laps against it.  B: 1 = raised water (in a trough
 *  or a pool), which has no shore of its own.
 *
 *  Water tiles and the surf along coasts mix water with sand and foam, so
 *  it's decided by colour: blue pixels are water, and so are others (the
 *  art's twinkles, wave lines and dots) out in the water, but not among
 *  the sand.
 */

layout(location = 1) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

layout(set = 2, binding = 1) uniform sampler2D u_gbuf;
layout(set = 2, binding = 2) uniform sampler2D u_index;
layout(set = 2, binding = 3) uniform sampler2D u_palette;

#include "frame.glsl"

vec3 colour_at(ivec2 t) {
	return texelFetch(u_palette, ivec2(int(texelFetch(u_index, t, 0).r * 255.0 + 0.5), 0), 0).rgb;
}

bool blue_water(ivec2 t) {
	vec4 g = texelFetch(u_gbuf, t, 0);
	return (flags_of(g) & UNLIT) == 0 && is_water(material_of(g), colour_at(t));
}

void main() {
	ivec2 size  = ivec2(tex_size.xy);
	ivec2 texel = ivec2(floor(v_uv * tex_size.xy));
	vec4  g     = texelFetch(u_gbuf, texel, 0);
	if ((flags_of(g) & UNLIT) != 0) {
		o_color = vec4(0.0, 1.0, 0.0, 1.0);
		return;
	}
	if (sky_extra.y < 0.5) {    // Water drawn the original way.
		o_color = vec4(0.0);
		return;
	}
	vec3 c     = colour_at(texel);
	bool water = is_water(material_of(g), c);
	if (!water && (material_of(g) == MAT_WATER || material_of(g) == MAT_SWAMP)) {
		// Twinkles, wave lines and odd dots: water if most of what's around
		// it is.  So are stones in a stream bed (speckled among the water):
		// they're under shallow water, not little islands.
		int n  = 0;
		int nn = 0;
		for (int k = 0; k < 8; k++) {
			vec2 dir = vec2(cos(float(k) * 0.785398), sin(float(k) * 0.785398));
			n += blue_water(clamp(texel + ivec2(round(dir * 2.5)), ivec2(0), size - 1)) ? 1 : 0;
			nn += blue_water(clamp(texel + ivec2(round(dir * 1.5)), ivec2(0), size - 1)) ? 1 : 0;
		}
		water = n >= 5 || (material_of(g) == MAT_WATER && n + nn >= 6);
	}
	// Standing things have height: their surface is above the ground, or
	// the box their pixel belongs to is thick.  (Unless it's the water in a
	// trough or pool: B marks raised water.)
	bool standing = (flags_of(g) & (ACTOR | FLOATING)) != 0 || g.r * 255.0 > 3.0 || (g.r - g.g) * 255.0 > 1.5;
	if (standing) {
		bool raised = water && (flags_of(g) & FACE_MASK) == FACE_TOP && (flags_of(g) & ACTOR) == 0;
		o_color     = raised ? vec4(1.0, 0.0, 1.0, 1.0) : vec4(0.0, 0.5, 0.0, 1.0);
		return;
	}
	// (Swamp water is 0.7: murky, still water of its own.  So is plain
	// water in the middle of a swamp.)
	bool swampy = material_of(g) == MAT_SWAMP;
	for (int k = 0; water && !swampy && k < 8; k++) {
		int n = 0;
		for (int j = 0; j < 8; j++) {
			ivec2 d = ivec2(round(vec2(cos(float(j) * 0.785398), sin(float(j) * 0.785398)) * 12.0));
			n += material_of(texelFetch(u_gbuf, clamp(texel + d, ivec2(0), size - 1), 0)) == MAT_SWAMP ? 1 : 0;
		}
		swampy = n >= 3;
		break;
	}
	o_color = vec4(water ? (swampy ? 0.7 : 1.0) : 0.0, 0.0, 0.0, 1.0);
}
