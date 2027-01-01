shader_type canvas_item;

// An arcade cabinet's picture tube (ui/arcade_screen.gd): a field of lit and
// dark pixels drawn as a one-colour CRT would show it. Each pixel is a soft
// spot laid down by the beam, so the scan lines come from the spots
// themselves; bright parts bloom, what just went dark lingers in the
// phosphor, the glass bulges, and the bezel round it catches the light.

uniform sampler2D field : filter_linear, repeat_disable;   // the pixels now (r: 0 or 1)
uniform sampler2D past1 : filter_linear, repeat_disable;   // and as they were, newest first
uniform sampler2D past2 : filter_linear, repeat_disable;
uniform sampler2D past3 : filter_linear, repeat_disable;
uniform vec2 field_size = vec2(160.0, 120.0);
uniform vec3 phosphor = vec3(1.0, 0.56, 0.16);  // linear or not, it's only a tint
uniform vec2 bezel = vec2(0.035, 0.045);        // the dark surround, as a share of the rect
uniform float aspect = 1.333;
uniform float power = 1.0;   // 0: off; it opens from a line as it warms up
uniform float jolt = 0.0;    // 0..1, the picture knocked sideways

float hash(vec2 p) {
	return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453);
}

float lit(ivec2 p) {
	if (p.x < 0 || p.y < 0 || p.x >= int(field_size.x) || p.y >= int(field_size.y)) return 0.0;
	return texelFetch(field, p, 0).r;
}

// The beam's spots round `at` (in pixels): wide across, so neighbours on a
// line run together, and narrow down, so lines stay apart.
float beam(vec2 at) {
	ivec2 base = ivec2(floor(at));
	float sum = 0.0;
	for (int y = -1; y <= 1; y++) {
		for (int x = -1; x <= 1; x++) {
			ivec2 p = base + ivec2(x, y);
			vec2 d = at - (vec2(p) + 0.5);
			sum += lit(p) * exp(-d.x * d.x * 3.6 - d.y * d.y * 5.2);
		}
	}
	return sum;
}

// A picture between its pixels; dark off its edges (a plain sample there
// would smear the edge's own pixels outward).
float glow(sampler2D tex, vec2 uv) {
	vec2 in_it = step(vec2(0.0), uv) * step(uv, vec2(1.0));
	return texture(tex, uv).r * in_it.x * in_it.y;
}

float bloom(vec2 uv) {
	vec2 px = 1.0 / field_size;
	float near = 0.0;
	float far = 0.0;
	for (int i = 0; i < 8; i++) {
		float a = float(i) * 0.7853982;
		vec2 dir = vec2(cos(a), sin(a));
		near += glow(field, uv + dir * px * 1.8);
		far += glow(field, uv + dir.yx * px * 5.0);
	}
	return near * 0.045 + far * 0.022;
}

// How far inside a rounded box of half-size 1 (below 0: inside).
float rounded(vec2 p, float r) {
	vec2 q = abs(p * vec2(aspect, 1.0)) - vec2(aspect, 1.0) + r;
	return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

void fragment() {
	// -1..1 across the glass, the bezel outside it.
	vec2 p = (UV * 2.0 - 1.0) / (1.0 - 2.0 * bezel);
	vec2 bulged = p * (1.0 + p.yx * p.yx * vec2(0.022, 0.032));
	float edge = rounded(bulged, 0.09);
	float soft = fwidth(edge);

	vec2 uv = bulged * 0.5 + 0.5;
	// A little room between the picture and the glass's edge.
	uv = (uv - 0.5) * 1.045 + 0.5;
	// Knocked: each band of lines slips sideways by its own amount.
	float band = floor(uv.y * 24.0);
	uv.x += jolt * jolt * (hash(vec2(band, floor(TIME * 30.0))) - 0.5) * 0.12;
	uv.y += jolt * jolt * 0.03 * sin(TIME * 70.0);
	// Warming up: the picture opens from a bright line.
	float open = smoothstep(0.15, 1.0, power);
	uv.y = (uv.y - 0.5) / max(open, 0.012) + 0.5;
	float across = smoothstep(0.0, 0.3, power);
	uv.x = (uv.x - 0.5) / max(across, 0.02) + 0.5;

	float light = beam(uv * field_size);
	float trail = max(glow(past1, uv) * 0.30, max(glow(past2, uv) * 0.17, glow(past3, uv) * 0.09));
	light = max(light, trail) + bloom(uv);
	float in_picture = step(0.0, uv.x) * step(uv.x, 1.0) * step(0.0, uv.y) * step(uv.y, 1.0);
	light += in_picture * (1.0 - open) * 0.9;

	// The mains hum: a faint bright band rolling up, a breath of flicker, grain.
	float roll = fract(uv.y + TIME * 0.11);
	float idle = 0.020 + 0.012 * smoothstep(0.86, 1.0, roll);
	idle += (hash(FRAGCOORD.xy + fract(TIME) * 91.0) - 0.5) * 0.014;
	light = light * (0.985 + 0.015 * sin(TIME * 47.0)) + idle * across;

	// The beam's weaker at the corners. Full light runs a little hot, toward
	// a paler shade of the same colour.
	light *= 1.0 - 0.30 * dot(bulged, bulged) * 0.5;
	vec3 hot = mix(phosphor, vec3(1.0), 0.45);
	vec3 picture = phosphor * light + hot * pow(max(light - 0.55, 0.0), 2.0) * 0.55;

	// The glass: a soft reflection of the room, high on the left.
	float shine = smoothstep(0.55, 0.0, length((p - vec2(-0.55, -0.75)) * vec2(0.7, 1.3)));
	picture += vec3(0.55, 0.68, 0.85) * shine * 0.035;

	// The bezel: dark, lit from the picture beside it, in shadow at the lip.
	vec2 mirrored = clamp(uv, 0.0, 1.0) * 2.0 - uv;
	float spill = 0.0;
	for (int i = -2; i <= 2; i++) {
		vec2 o = vec2(float(i), float(i) * 0.7) * 0.03;
		spill += texture(field, clamp(mirrored + o, 0.0, 1.0)).r + texture(field, clamp(mirrored + o.yx * vec2(1.0, -1.0), 0.0, 1.0)).r;
	}
	float lip = smoothstep(0.0, 0.055, edge);
	vec3 plastic = vec3(0.095, 0.104, 0.122) * (0.30 + 0.70 * lip) * (1.20 - 0.50 * UV.y);
	plastic += phosphor * spill * 0.016 * open * (1.0 - 0.6 * lip);

	COLOR = vec4(mix(picture, plastic, smoothstep(-soft, soft, edge)), 1.0);
}
