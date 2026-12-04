#version 450
// A corner of a Splat's quad: where it is on screen (-1 to 1), how far it lies from the Splat's centre in
// standard deviations, and the Splat's colour and opacity. xsc gives each input location a usage, 0 POSITION, 1 COLOR,
// 2 TEXCOORD (xenos-toolchain/docs/xsc.md, "Interface conventions"), and the layout's elements must match them.
layout(location = 0) in vec2 a_position;
layout(location = 1) in vec4 a_color;
layout(location = 2) in vec2 a_offset;
layout(location = 0) out vec2 v_offset;
layout(location = 1) out vec4 v_color;

void main()
{
	gl_Position = vec4(a_position, 0.0, 1.0);
	v_offset = a_offset;
	v_color = a_color;
}
