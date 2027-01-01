// What the world's moving lights add to a Battlefront prop or building whose
// lighting is baked into its vertices' colors: its texture under them alone.
// BakedLights writes the shader round this (BakedLights._prop_shader): cut out
// (CUTOUT), see-through (SEE_THROUGH), one-sided or not, as the first pass is.
uniform sampler2D albedo_texture : source_color, hint_default_white, filter_linear_mipmap_anisotropic, repeat_enable;
uniform vec4 albedo_color : source_color = vec4(1.0);

#include "res://rendering/baked_fog.gdshaderinc"
#include "res://rendering/moving_lights.gdshaderinc"

void fragment() {
	vec4 texel = texture(albedo_texture, UV) * albedo_color;
#if defined(CUTOUT)
	if (texel.a * COLOR.a < 0.5) {
		discard;
	}
#elif defined(SEE_THROUGH)
	ALPHA = texel.a * COLOR.a;
#endif
	ALBEDO = texel.rgb * through_fog(VERTEX);
}
