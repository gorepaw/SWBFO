shader_type canvas_item;

// Composites 3 live 3D planetary SubViewports into wide, smoothly scrolling
// parallelogram panels separated by glowing SWBFO holo-cyan / gold diagonal frames.
uniform sampler2D tex0 : filter_linear;
uniform sampler2D tex1 : filter_linear;
uniform sampler2D tex2 : filter_linear;

// Top-edge normalized X position of each slice along the scrolling conveyor.
uniform float x0 = 0.0;
uniform float x1 = 0.62;
uniform float x2 = 1.24;

uniform float slice_w = 0.62;       // width of each slice in screen widths
uniform float slant_tan = 0.40;     // ~21.8 deg off vertical (horizontal shift / height)
uniform vec2 viewport_size = vec2(1920.0, 1080.0);
uniform float blur_mix = 0.0;       // subtle softening behind Character Select (0..1)

vec3 sample_slot(int idx, vec2 uv, float blur) {
	vec2 clamped = clamp(uv, vec2(0.002), vec2(0.998));
	if (blur <= 0.001) {
		if (idx == 0) return texture(tex0, clamped).rgb;
		if (idx == 1) return texture(tex1, clamped).rgb;
		return texture(tex2, clamped).rgb;
	}
	// Lightweight 5-tap soften when Character Select is open.
	vec2 d = (vec2(3.5, 3.5) / max(viewport_size, vec2(1.0))) * blur;
	vec3 c = vec3(0.0);
	if (idx == 0) {
		c = texture(tex0, clamped).rgb * 0.36
			+ texture(tex0, clamp(clamped + vec2(d.x, d.y), vec2(0.002), vec2(0.998))).rgb * 0.16
			+ texture(tex0, clamp(clamped + vec2(-d.x, d.y), vec2(0.002), vec2(0.998))).rgb * 0.16
			+ texture(tex0, clamp(clamped + vec2(d.x, -d.y), vec2(0.002), vec2(0.998))).rgb * 0.16
			+ texture(tex0, clamp(clamped + vec2(-d.x, -d.y), vec2(0.002), vec2(0.998))).rgb * 0.16;
	} else if (idx == 1) {
		c = texture(tex1, clamped).rgb * 0.36
			+ texture(tex1, clamp(clamped + vec2(d.x, d.y), vec2(0.002), vec2(0.998))).rgb * 0.16
			+ texture(tex1, clamp(clamped + vec2(-d.x, d.y), vec2(0.002), vec2(0.998))).rgb * 0.16
			+ texture(tex1, clamp(clamped + vec2(d.x, -d.y), vec2(0.002), vec2(0.998))).rgb * 0.16
			+ texture(tex1, clamp(clamped + vec2(-d.x, -d.y), vec2(0.002), vec2(0.998))).rgb * 0.16;
	} else {
		c = texture(tex2, clamped).rgb * 0.36
			+ texture(tex2, clamp(clamped + vec2(d.x, d.y), vec2(0.002), vec2(0.998))).rgb * 0.16
			+ texture(tex2, clamp(clamped + vec2(-d.x, d.y), vec2(0.002), vec2(0.998))).rgb * 0.16
			+ texture(tex2, clamp(clamped + vec2(d.x, -d.y), vec2(0.002), vec2(0.998))).rgb * 0.16
			+ texture(tex2, clamp(clamped + vec2(-d.x, -d.y), vec2(0.002), vec2(0.998))).rgb * 0.16;
	}
	return c;
}

void fragment() {
	float aspect = max(viewport_size.x / max(viewport_size.y, 1.0), 0.5);
	float slant_u = slant_tan / aspect;
	// Un-slanted coordinate along the conveyor: constant along top-right -> bottom-left diagonals.
	float s = UV.x + UV.y * slant_u;

	int pick = 0;
	float pick_x = x0;
	if (s >= x1 && s < x1 + slice_w) {
		pick = 1;
		pick_x = x1;
	} else if (s >= x2 && s < x2 + slice_w) {
		pick = 2;
		pick_x = x2;
	} else if (s >= x0 && s < x0 + slice_w) {
		pick = 0;
		pick_x = x0;
	} else {
		// Fallback to nearest slice center (handles any floating-point seam).
		float d0 = abs(s - (x0 + slice_w * 0.5));
		float d1 = abs(s - (x1 + slice_w * 0.5));
		float d2 = abs(s - (x2 + slice_w * 0.5));
		if (d1 < d0 && d1 <= d2) {
			pick = 1;
			pick_x = x1;
		} else if (d2 < d0 && d2 < d1) {
			pick = 2;
			pick_x = x2;
		}
	}

	// Map each slice's center at mid-height to SubViewport UV 0.5 so buildings stay
	// strictly vertical and 1:1 aspect ratio while gliding smoothly inside the frame.
	float slice_mid_x = pick_x + slice_w * 0.5 - 0.5 * slant_u;
	vec2 sample_uv = vec2(0.5 + (UV.x - slice_mid_x), UV.y);
	vec3 col = sample_slot(pick, sample_uv, blur_mix);

	// Distance to the nearest diagonal slice boundary, converted to perpendicular screen pixels.
	float edge_u = min(abs(s - x0), min(abs(s - x1), abs(s - x2)));
	edge_u = min(edge_u, min(abs(s - (x0 + slice_w)), min(abs(s - (x1 + slice_w)), abs(s - (x2 + slice_w)))));
	float cos_a = 1.0 / sqrt(1.0 + slant_tan * slant_tan);
	float px_dist = edge_u * viewport_size.x * cos_a;
	float scale = max(viewport_size.y / 1080.0, 0.6);
	float d = px_dist / scale;

	// Soft drop shadow cast onto adjacent planets along the diagonal frame.
	float shadow = (1.0 - smoothstep(5.0, 22.0, d)) * 0.72;
	col *= (1.0 - shadow);

	// Dark structural metal bevel seam (12px total width -> 6px half-width).
	float seam = 1.0 - smoothstep(5.5, 7.2, d);
	col = mix(col, vec3(0.02, 0.04, 0.08), seam * 0.96);

	// Glowing SWBFO holo-cyan aura + razor-sharp pinstripe + warm gold center glint.
	float glow = exp(-d * 0.24) * 0.58;
	float core = 1.0 - smoothstep(0.8, 2.0, d);
	float gold_band = smoothstep(0.30, 0.42, UV.y) * (1.0 - smoothstep(0.50, 0.64, UV.y));
	vec3 cyan = vec3(0.31, 0.85, 1.0);
	vec3 cyan_hi = vec3(0.68, 0.94, 1.0);
	vec3 gold_hi = vec3(1.0, 0.84, 0.43);
	col += cyan * glow;
	col = mix(col, mix(cyan_hi, gold_hi, gold_band * 0.88), core * 0.94);

	COLOR = vec4(col, 1.0);
}
