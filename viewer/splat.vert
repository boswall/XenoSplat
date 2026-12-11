#version 450
// One corner of a Splat's quad, by the drawing rules both this and the converter's Reference renderer follow
// (converter/FORMAT.md, "Drawing rules"). The Splat's 3D covariance R S S^T R^T goes to view space and is
// projected with the Jacobian at its centre; 0.3 px² is added to the 2D covariance's diagonal, and the quad lies
// along its eigenvectors, reaching 3 standard deviations along each.
//
// Inputs: the corner at the vertex's rate; the Draw record at the instance's. xsc gives each location a usage,
// 0 POSITION, 1 COLOR, 2 TEXCOORD, 3 TEXCOORD1 and up (xenos-toolchain/docs/xsc.md, "Interface conventions").
layout(location = 0) in vec2 a_corner;    // -1 or 1 along the major axis, then the minor
layout(location = 1) in vec4 a_color;     // colour and opacity
layout(location = 2) in vec3 a_center;    // position, metres
layout(location = 3) in vec4 a_scale;     // standard deviations along the Splat's own axes; w unused
layout(location = 4) in vec4 a_rotation;  // unit quaternion (w, x, y, z)
layout(location = 0) out vec2 v_offset;   // the corner's offset from the centre in standard deviations, each axis
layout(location = 1) out vec4 v_color;

layout(push_constant) uniform Camera {
	// The view's rows, right, up and forward, each with w the row's dot product with the eye negated, so that
	// dot(row.xyz, p) + row.w is the point's view coordinate.
	vec4 right;
	vec4 up;
	vec4 forward;
	// x the focal length in pixels, y the frame's width, z its height, w unused.
	vec4 frame;
	// x near, y far, in metres of view depth; z the dilation, 0.3 px²; w the share of its 1/255 reach a quad reaches,
	// 1 (camera.c).
	vec4 clip;
} camera;

const float CUTOFF = 3.0;
// How far past the frame's edges, as a multiple of its half-extent, a Splat's centre may lie and still be drawn: far
// enough for a Splat just off the frame to reach into it, near enough that one far off to the side, which the Jacobian
// blows up near the eye into a quad many frames wide, isn't.
const float FRUSTUM_MARGIN = 1.3;

void main()
{
	float f = camera.frame.x;
	float x = dot(camera.right.xyz, a_center) + camera.right.w;
	float y = dot(camera.up.xyz, a_center) + camera.up.w;
	float d_raw = dot(camera.forward.xyz, a_center) + camera.forward.w;
	// A Splat is drawn only if its centre lies strictly between the planes and inside the frustum widened
	// FRUSTUM_MARGIN times; elsewhere every corner goes off screen, so the whole quad is clipped. The depth used for
	// the maths stays positive, so both arms of each select are finite.
	float inside = float(d_raw > camera.clip.x) * float(d_raw < camera.clip.y)
		* float(abs(x) * f <= FRUSTUM_MARGIN * 0.5 * camera.frame.y * d_raw)
		* float(abs(y) * f <= FRUSTUM_MARGIN * 0.5 * camera.frame.z * d_raw);
	float d = max(d_raw, camera.clip.x);
	float rd = 1.0 / d;

	// The Jacobian's rows taken through the view: world-space vectors whose dot products with a world offset give
	// the screen offset in pixels, screen y growing down.
	vec3 j0 = (f * rd) * camera.right.xyz - (f * x * rd * rd) * camera.forward.xyz;
	vec3 j1 = (f * y * rd * rd) * camera.forward.xyz - (f * rd) * camera.up.xyz;

	// The rotation's columns, from the unit quaternion.
	vec4 q = normalize(a_rotation);
	float qw = q.x;
	float qx = q.y;
	float qy = q.z;
	float qz = q.w;
	vec3 c0 = vec3(1.0 - 2.0 * (qy * qy + qz * qz), 2.0 * (qx * qy + qw * qz), 2.0 * (qx * qz - qw * qy));
	vec3 c1 = vec3(2.0 * (qx * qy - qw * qz), 1.0 - 2.0 * (qx * qx + qz * qz), 2.0 * (qy * qz + qw * qx));
	vec3 c2 = vec3(2.0 * (qx * qz + qw * qy), 2.0 * (qy * qz - qw * qx), 1.0 - 2.0 * (qx * qx + qy * qy));

	// T = J V R S, a row at a time; the 2D covariance is T T^T, dilated.
	vec3 t0 = vec3(dot(j0, c0), dot(j0, c1), dot(j0, c2)) * a_scale.xyz;
	vec3 t1 = vec3(dot(j1, c0), dot(j1, c1), dot(j1, c2)) * a_scale.xyz;
	float dilation = camera.clip.z;
	float a = dot(t0, t0) + dilation;
	float b = dot(t0, t1);
	float c = dot(t1, t1) + dilation;

	// Eigenvalues, largest first, and the major axis: of (b, l1 - a) and (l1 - c, b), both eigenvectors of l1, the
	// longer; where both vanish (a round Splat) every direction is one, so x is taken.
	float mid = 0.5 * (a + c);
	float half_diff = 0.5 * (a - c);
	float radius = sqrt(half_diff * half_diff + b * b);
	float l1 = mid + radius;
	// Never below the dilation, which rounding could otherwise undercut, nor 0, which the dilation-broken build
	// could reach.
	float l2 = max(mid - radius, max(dilation, 1e-6));
	vec2 e1 = vec2(b, l1 - a);
	vec2 e2 = vec2(l1 - c, b);
	vec2 e = dot(e1, e1) > dot(e2, e2) ? e1 : e2;
	float length2 = dot(e, e);
	vec2 major = length2 > 1e-20 ? e * inversesqrt(max(length2, 1e-30)) : vec2(1.0, 0.0);
	vec2 minor = vec2(-major.y, major.x);

	// The pixel shader discards a pixel whose alpha, opacity * exp(-d^2 / 2), falls below 1/255: beyond
	// sqrt(2 ln(255 opacity)) standard deviations for every pixel. The quad reaches no further than that, nor than
	// CUTOFF, so it draws the same pixels and shades fewer of them: a faint Splat's quad is much smaller.
	float reach = sqrt(2.0 * log(max(255.0 * a_color.a, 1.0))) * camera.clip.w;
	vec2 sigmas = a_corner * min(CUTOFF, reach);
	vec2 screen = vec2(0.5 * camera.frame.y + f * x * rd, 0.5 * camera.frame.z - f * y * rd)
		+ sigmas.x * sqrt(l1) * major + sigmas.y * sqrt(l2) * minor;
	// Pixels to -1..1, pixel centres on whole coordinates as on the console: x grows right, y grows down the frame
	// but up the screen's -1..1.
	vec2 ndc = vec2(screen.x * 2.0 / camera.frame.y - 1.0, 1.0 - screen.y * 2.0 / camera.frame.z);
	ndc = inside > 0.5 ? ndc : vec2(4.0, 4.0);

	// gl_InstanceIndex is what makes xsc compile this shader for instanced draws, the Draw record at the instance's
	// rate (xsc.md, "Interface conventions"). Nothing else needs it, so it adds nothing.
	float instanced = 0.0 * float(gl_InstanceIndex);
	gl_Position = vec4(ndc.x + instanced, ndc.y, 0.5, 1.0);
	v_offset = sigmas;
	v_color = a_color;
}
