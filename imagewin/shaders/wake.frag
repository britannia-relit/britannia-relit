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
 *  wake.frag - The wakes of ships, at game resolution: the fan of waves a
 *  hull leaves behind it (Kelvin's), as the sum of the rings of deep-water
 *  waves the bow sends out from every point along its path ('wakes' in
 *  frame.glsl, at its bow, recorded by the game every 100 ms while a ship's under way,
 *  and taken a few times between each pair of points, so the pattern
 *  doesn't flicker as the points slide on).
 *  Each ring spreads as deep water lets it, its long waves running out
 *  ahead of its short ones, so the rings pile up along the two arms of
 *  the fan and in the waves across it; the fan follows the ship round its
 *  turns, and goes on spreading after it has stopped.
 *
 *  The path's points are far apart next to the waves' phase, so a ring
 *  counts here only where its phase changes slowly enough from one point
 *  to the next for the points to follow it: where it changes fast, the
 *  rings cancel out among themselves, as they do in the water.  That is
 *  the method of stationary phase, done numerically.
 *
 *  The waves' dispersion is omega = c k^alpha (sea_info.w): 0.5 is deep
 *  water, Kelvin's fan of 19.5 degrees each side, which under a ship as
 *  long as the view is mostly hidden by the hull; nearer 1 the water's
 *  shallower and the fan opens out (0.7: about 33 degrees).
 *
 *  Writes R the surface's height times the wavenumber of the waves
 *  straight behind the ship (a steepness, for shading), GB its slope, A
 *  how much of the wake there is here (0-1: the hull leaves the water
 *  smoother, so the chop and the whitecaps are damped in it) + how much
 *  the crests are tumbling over (foam: sea_foam.frag, water.frag).
 */

layout(location = 1) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

#include "frame.glsl"

const float WAKE_SCALE = 1400.0;   // Height per unit of wake_info.y (the arms' slope about 0.3 by the ship).
const float NEAR       = 28.0;     // Softening of a ring's height close to its source, texels.
const float BOW_LIFT   = 3.5;      // How much higher the wave is at the bow than along the tail...
const float BOW_FADE   = 0.8;      // ...fading aft over this long (seconds of path).
const float LIFE       = 3.0;      // The rings' fading, seconds: a big hull's wake soon settles.
const float LAMBDA_MIN = 12.0;     // The shortest waves drawn, texels.
const float STEP       = 0.1;      // How often a ship's path is recorded (gamerend.cc), seconds.
const int   SUB        = 3;        // Rings taken between each pair of points.

void main() {
	ivec2 t = ivec2(floor(v_uv * tex_size.xy));
	vec2  p = vec2(t) + 0.5;
	int   n = int(wake_info.x + 0.5);
	if (n <= 0 || wake_info.y <= 0.0) {
		o_color = vec4(0.0);
		return;
	}
	// The dispersion omega = c k^alpha, with c such that the waves straight
	// behind a ship at the sailing speed are the length wanted (they keep
	// up with it).
	float u_ref = max(wake_info.w, 1.0);
	float alpha = clamp(sea_info.w, 0.3, 0.9);
	float k_t   = TAU / max(wake_info.z, 4.0);
	float c     = u_ref * pow(k_t, 1.0 - alpha);
	float k_max = TAU / LAMBDA_MIN;
	float lim   = 3.1415927 / (STEP / float(SUB));    // The fastest change of phase between rings that they can follow.
	float h     = 0.0;
	vec2  slope = vec2(0.0);
	float hs    = 0.0;    // (The height with the phase a quarter turn on: with h, the waves' envelope.)
	for (int i = 0; i + 1 < min(n, MAX_WAKES); i++) {
		vec4  W0       = wakes[i];        // The newer point of the pair...
		vec4  W1       = wakes[i + 1];    // ...and the one before it.
		if (distance(W0.xy, W1.xy) > 40.0) {    // (Another ship's, or a jump.)
			continue;
		}
		float half_len = floor(W0.z / 100.0);
		float age0     = W0.z - 100.0 * half_len;
		float age1     = W1.z - 100.0 * floor(W1.z / 100.0);
		float speed    = floor(W0.w / 8.0);
		float ang0     = W0.w - 8.0 * speed;
		vec2  dir      = vec2(cos(ang0), sin(ang0));
		vec2  src0     = W0.xy;    // (The bow: gamerend.cc puts the point there.)
		vec2  src1     = W1.xy;
		float s        = speed / u_ref;
		for (int j = 0; j < SUB; j++) {
			float f   = (float(j) + 0.5) / float(SUB);
			float age = mix(age0, age1, f);
			vec2  d   = p - mix(src0, src1, f);
			float r   = max(length(d), 1.0);
			vec2  rh  = d / r;
			// The ring's waves here are those whose group speed brought
			// them this far in this time; then their phase, and how fast it
			// changes.
			float k = pow(alpha * c * age / r, 1.0 / (1.0 - alpha));
			if (k > k_max) {
				continue;
			}
			float omega = c * pow(k, alpha);
			float phi   = k * r - omega * age;
			// From this ring to the next along the path: as the wave
			// passes, less as the source moved on.  And only the waves
			// running well off the track: the fan's arms, not the waves
			// across its middle (on a sea they hardly show).
			float along = abs(dot(rh, dir));
			float dopp  = abs(omega - k * along * speed);
			float keep  = smoothstep(lim, 0.5 * lim, dopp) * smoothstep(k_max, 0.6 * k_max, k) * smoothstep(0.04, 0.22, age)
						 * smoothstep(0.966, 0.883, along);
			if (keep <= 0.0) {
				continue;
			}
			// (Highest at the bow, where the hull shoulders the water aside,
			// settling along the tail.)
			float a = s * s * age / ((r + NEAR) * (r + NEAR)) * exp(-age / LIFE) * (1.0 + BOW_LIFT * exp(-age / BOW_FADE)) * keep
					  / float(SUB);
			h += a * cos(phi);
			hs += a * sin(phi);
			slope -= a * k * sin(phi) * rh;
		}
	}
	float amp      = WAKE_SCALE * wake_info.y;
	float presence = smoothstep(0.012, 0.05, length(vec2(h, hs)) * amp * k_t);
	h *= amp;
	slope *= amp;
	// Where the crests are steep enough to tumble over: by the ship (behind
	// it they've spread and settled), and in the fan of its present course
	// only (not where an old wake crosses the new one as it turns).
	vec4  L      = wakes[0];
	float ang0   = L.w - 8.0 * floor(L.w / 8.0);
	vec2  dir0   = vec2(cos(ang0), sin(ang0));
	vec2  rel    = p - L.xy;
	float behind = max(-dot(rel, dir0), 0.0);
	float side   = abs(dot(rel, vec2(-dir0.y, dir0.x)));
	float in_fan = smoothstep(-10.0, 20.0, -dot(rel, dir0)) * (1.0 - smoothstep(0.93 * behind + 30.0, 0.93 * behind + 60.0, side));
	float near   = 1.0 - smoothstep(150.0, 450.0, length(rel));
	float brk    = smoothstep(0.5, 1.0, length(slope)) * near * in_fan;
	o_color    = vec4(h * k_t, slope, presence + brk);
}
