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
 *  crt.frag - The finished picture (post.frag) as a cathode-ray tube would
 *  show the game's 200 lines: the ideas of the well-liked CRT shaders
 *  (Timothy Lottes' public-domain CRT, guest.r's crt-guest-advanced), in
 *  code of our own.
 *
 *  - The beam: each of the game's rows is a scanline, a Gaussian across
 *    the row, narrow where it's dark and wider where it's bright (so dark
 *    parts show the lines and bright ones bloom into them), per colour.
 *    Along the line the picture is a little soft, as a beam is.
 *  - The phosphors, in screen pixels: an aperture grille (stripes, a
 *    Trinitron), a slot mask (a TV) or a shadow mask (dots, an arcade
 *    monitor); bright enough to make up for what they darken.
 *  - Halation: light spreading in the glass round bright parts.
 *  - The glass: curved (a barrel, with rounded corners) or flat.
 *  - Linear light throughout: the picture taken in at a CRT's 2.4 gamma
 *    and given out at 2.2, as the shaders do.
 *
 *  crt (Frame uniforms): x on (2 with UI coverage), y mask kind (0 none, 1 grille, 2 slot,
 *  3 shadow), z curvature, w mask strength.  crt2: x scanline strength,
 *  y narrowest beam, z widest beam (widths in rows), w halation.  crt3:
 *  x brightness, y softness along the line (source pixels), z the
 *  mask's triad width (screen pixels), w the corners' rounding.
 */

layout(location = 1) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

layout(set = 2, binding = 0) uniform sampler2D u_img;    // The finished picture (post.frag).

#include "frame.glsl"

vec3 decode(vec3 c) {
	return pow(max(c, 0.0), vec3(2.4));
}

// The picture along one row (y: its middle, in uv) at x (uv), as a beam
// sweeps it: the game's pixels along the row (read at their middles), each
// a Gaussian spot round its place, in linear light; and each read over a
// band of the row, as the HD picture has more lines than the game.
vec3 row(float y, float x, float row_h) {
	float cols  = view_rect.z;
	float sigma = max(crt3.y, 0.05);
	float tx    = view_rect.x + x * cols - 0.5;    // Game pixels, from their middles.
	float i0    = floor(tx);
	float fx    = tx - i0;
	vec3  sum   = vec3(0.0);
	float wsum  = 0.0;
	for (int k = -1; k <= 2; k++) {
		float d = float(k) - fx;
		float w = exp(-0.5 * d * d / (sigma * sigma));
		float u = (i0 + float(k) + 0.5 - view_rect.x) / cols;
		sum += w * (decode(texture(u_img, vec2(u, y - 0.2 * row_h)).rgb) + decode(texture(u_img, vec2(u, y + 0.2 * row_h)).rgb));
		wsum += 2.0 * w;
	}
	return sum / wsum;
}

// A beam's brightness at a distance d (rows) from its middle, for its
// colour: narrower where dark.
vec3 beam(vec3 c, float d) {
	vec3 width = mix(vec3(crt2.y), vec3(crt2.z), sqrt(clamp(c, 0.0, 1.0)));
	vec3 s     = width * 0.5;    // (Half the width: the Gaussian's sigma.)
	return exp(-0.5 * (d * d) / (s * s)) / (s * 2.5066) * 0.5;    // (Area ~ half a row per sigma.)
}

vec3 mask(vec2 frag) {
	float m = crt.w;
	if (crt.y < 0.5 || m <= 0.0) {
		return vec3(1.0);
	}
	float w     = max(crt3.z, 1.0);    // A triad's width (screen pixels).
	float dark  = 1.0 - 0.5 * m;
	float light = 1.0 + 0.5 * m;
	float x     = frag.x;
	if (crt.y > 2.5) {
		// Shadow mask: triads of dots, each row of them half a triad along.
		x += floor(frag.y / w) * w * 0.5;
	}
	int  ch = int(mod(floor(x / (w / 3.0)), 3.0));
	vec3 v  = vec3(dark);
	v[ch]   = light;
	if (crt.y > 1.5 && crt.y < 2.5) {
		// Slot mask: the stripes broken into slots, alternate triads' slots
		// half a slot down.
		float slot = w * 1.333;
		float col  = floor(frag.x / w);
		float y    = mod(frag.y + mod(col, 2.0) * slot * 0.5, slot);
		if (y < 1.0) {
			v *= dark;
		}
	} else if (crt.y > 2.5) {
		float y = mod(frag.y, w);
		if (y < 1.0) {
			v *= dark;
		}
	}
	return v;
}

void main() {
	vec2 out_size = vec2(textureSize(u_img, 0));
	vec2 frag     = v_uv * out_size;

	// The glass: a barrel over the game's picture (crt4; the window's
	// borders round it stay as they are), the middles of its edges kept
	// where they are (the corners curve away and are rounded off).
	vec2  a0     = crt4.xy;
	vec2  as     = max(crt4.zw, vec2(1e-3));
	vec2  local  = (v_uv - a0) / as;
	vec2  c      = local - 0.5;
	float k      = crt.z;
	vec2  bend   = vec2(1.0 + k * c.y * c.y * 1.6, 1.0 + k * c.x * c.x * 2.4);
	vec2  lb     = 0.5 + c * bend;
	vec2  uv     = a0 + lb * as;
	vec2  edge_d = min(lb, 1.0 - lb) * as * out_size;    // Screen pixels in from the picture's edge.
	float inside = clamp(min(edge_d.x, edge_d.y) + 0.5, 0.0, 1.0);
	if (crt3.w > 0.0) {
		float round_px = max(crt3.w * as.y * out_size.y, 1.0);
		vec2 q = max(vec2(round_px) - edge_d, 0.0);
		inside *= clamp(round_px - length(q) + 0.5, 0.0, 1.0);
	}
	if (inside <= 0.0) {
		o_color = vec4(0.0, 0.0, 0.0, 1.0);
		return;
	}

	// The game's rows: view_rect.w of them over the picture.
	float rows   = view_rect.w;
	float cols   = view_rect.z;
	float row_h  = 1.0 / rows;             // A row's height in uv.
	float src_px = 1.0 / cols;             // A source pixel's width in uv.
	float t      = view_rect.y + uv.y * rows - 0.5;    // In game texels, from row middles.
	float r0     = floor(t);
	float f      = t - r0;
	float y0     = (r0 + 0.5 - view_rect.y) * row_h;
	float y1     = y0 + row_h;

	vec3 c0 = row(y0, uv.x, row_h);
	vec3 c1 = row(y1, uv.x, row_h);
	vec3 lines = c0 * beam(c0, f) + c1 * beam(c1, 1.0 - f);
	// Where the beam is wide its two rows sum to more than the row's light:
	// as a CRT, which a mask then takes back.  Without scanlines, the
	// picture as it is, softened along the line.
	vec3 flat_col = mix(c0, c1, smoothstep(0.0, 1.0, f));
	vec3 col      = mix(flat_col, lines * 2.0, crt2.x);

	// UI glyphs may be finer than a game pixel. Sample them at their
	// displayed resolution, with the same scanline phase and phosphors.
	// Keep a little beam spread without losing narrow strokes.
	if (crt.x > 1.5) {
		vec4 ui = texture(u_img, uv);
		if (ui.a > 0.0) {
			vec3 ink = decode(ui.rgb);
			vec3 gain = 2.0 * (beam(ink, f) + beam(ink, 1.0 - f));
			vec3 detail = ink * mix(vec3(1.0), gain, 0.65 * crt2.x);
			col = mix(col, detail, ui.a * 0.88);
		}
	}

	// Halation: light spreading in the glass from what's bright nearby.
	if (crt2.w > 0.0) {
		vec3 glow = vec3(0.0);
		for (int i = 0; i < 12; i++) {
			float a = float(i) * 0.5236 + 0.26;
			vec2  o = vec2(cos(a), sin(a)) * vec2(src_px, row_h);
			glow += decode(texture(u_img, uv + o * 2.5).rgb) + decode(texture(u_img, uv + o * 6.0).rgb);
		}
		glow /= 24.0;
		col += crt2.w * glow;
	}

	col *= mask(frag) * crt3.x;
	// Highlights rolled off rather than clipped (the brightness making up
	// for the mask pushes the brightest past white).
	vec3 over = max(col - 0.8, 0.0);
	col       = min(col, 0.8) + 0.2 * (1.0 - exp(-over / 0.2));
	col       = pow(clamp(col, 0.0, 1.0), vec3(1.0 / 2.2));
	o_color = vec4(col * inside, 1.0);
}
