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
 *  bloom.frag - One direction of a Gaussian blur, for spreading glow into a
 *  halo.  pass.zw is one source texel along the blur direction, in texture
 *  coordinates.  (Nine taps, read as five with linear filtering.)
 */

layout(location = 1) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

layout(set = 2, binding = 1) uniform sampler2D u_source;

#include "frame.glsl"

void main() {
	vec2 d   = pass.zw;
	vec3 sum = texture(u_source, v_uv).rgb * 0.2270270;
	sum += (texture(u_source, v_uv + d * 1.3846154).rgb + texture(u_source, v_uv - d * 1.3846154).rgb) * 0.3162162;
	sum += (texture(u_source, v_uv + d * 3.2307692).rgb + texture(u_source, v_uv - d * 3.2307692).rgb) * 0.0702703;
	o_color = vec4(sum, 1.0);
}
