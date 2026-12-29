// A muzzle flash (Bf2Effects.spawn_muzzle_flash; owner report 344: the flash
// was "a faint red smudge"). Two parts, both added onto what's behind them:
// - Battlefront's flash mesh (com_sfx_muzzleflash: its petals out along the
//   shot) drawn as it's modeled, its texture tinted. It had been drawn with
//   the bolt's beam shader, which flattened it to a strip along the shot and
//   faded it looked at end on: from behind the gun, as its shooter sees it,
//   it all but vanished.
// - `star`: a quad turned to face the camera, a soft round glow with SPIKES
//   points, turned `spin` (per flash), pulled a little toward the camera so
//   the barrel's own end doesn't cut it in half: seen from any side.
// Worked out in view space (Galaxies' planets are kilometres across).
shader_type spatial;
render_mode unshaded, blend_add, depth_draw_never, cull_disabled, skip_vertex_transform, fog_disabled;

uniform sampler2D flash_texture : source_color, hint_default_white, filter_linear_mipmap;
uniform bool use_texture = false;
uniform bool star = false;
uniform vec4 tint : source_color = vec4(1.0);
uniform float energy = 1.0;
const float SPIKES = 6.0;
// A city battle spectator's flash drawn faint (Bf2Effects.ghost), and each
// flash's own turn of its star.
instance uniform float fade = 1.0;
instance uniform float spin = 0.0;

void vertex() {
	if (star) {
		vec3 origin = (MODELVIEW_MATRIX * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
		float size = length(mat3(MODELVIEW_MATRIX) * vec3(1.0, 0.0, 0.0));
		float dist = length(origin);
		origin -= origin / max(dist, 1e-4) * min(0.06, dist * 0.3);
		VERTEX = origin + vec3(VERTEX.xy * size, 0.0);
	} else {
		VERTEX = (MODELVIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
	}
}

void fragment() {
	float a;
	vec3 c = tint.rgb;
	if (star) {
		vec2 p = UV * 2.0 - 1.0;
		float r = length(p);
		float ang = atan(p.y, p.x) + spin;
		float spikes = pow(abs(cos(ang * SPIKES * 0.5)), 12.0);
		float core = exp(-r * r * 18.0);
		float halo = exp(-r * r * 4.0) * 0.45;
		float rays = spikes * clamp(1.0 - r, 0.0, 1.0) * 0.8;
		a = clamp(core + halo + rays, 0.0, 1.0) * smoothstep(1.0, 0.85, r);
		c = mix(c, vec3(1.0), core * 0.6);  // a white-hot middle
	} else {
		vec4 t = use_texture ? texture(flash_texture, UV) : vec4(1.0);
		a = t.a;
		c *= t.rgb;
	}
	ALBEDO = c * energy;
	ALPHA = clamp(a * tint.a * fade, 0.0, 1.0);
}
