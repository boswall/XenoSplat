#version 450
// The frozen frame, each channel scaled by the dimming.
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o_color;
layout(set = 0, binding = 0) uniform sampler2D u_frame;
layout(push_constant) uniform Push { vec4 dim; } pc;

void main()
{
	o_color = texture(u_frame, v_uv) * pc.dim;
}
