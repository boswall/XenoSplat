#version 450
// A Gaussian's colour at a pixel, premultiplied by its alpha: opacity times exp(-d^2 / 2), d the distance from its
// centre in standard deviations. Pixels it covers less than 1/255 are left alone.
layout(location = 0) in vec2 v_offset;
layout(location = 1) in vec4 v_color;
layout(location = 0) out vec4 o_color;

void main()
{
	float alpha = v_color.a * exp(-0.5 * dot(v_offset, v_offset));
	if (alpha < 1.0 / 255.0)
		discard;
	o_color = vec4(v_color.rgb * alpha, alpha);
}
