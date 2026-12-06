shader_type sky;

uniform vec3 zenith_color : source_color = vec3(0.28, 0.50, 0.78);
uniform vec3 mid_sky_color : source_color = vec3(0.56, 0.70, 0.84);
uniform vec3 horizon_color : source_color = vec3(0.86, 0.77, 0.63);
uniform vec3 ground_color : source_color = vec3(0.72, 0.61, 0.46);
uniform vec3 sun_a_color : source_color = vec3(1.0, 0.96, 0.86);
uniform vec3 sun_b_color : source_color = vec3(1.0, 0.74, 0.45);
// The time of day and the weather (Lighting._tick_clock): daylight 1 by day,
// 0 at night; dusk 1 with the sun on the horizon (its glow along it); the
// stars' brightness; and the weather's overcast (0..1), in its color. At
// their defaults the sky is as it always was.
uniform float daylight = 1.0;
uniform float dusk = 0.0;
uniform float stars = 0.0;
uniform float overcast = 0.0;
uniform vec3 overcast_color : source_color = vec3(0.6, 0.63, 0.68);
uniform vec3 dusk_color : source_color = vec3(1.0, 0.48, 0.22);
uniform vec3 night_zenith : source_color = vec3(0.006, 0.010, 0.026);
uniform vec3 night_horizon : source_color = vec3(0.030, 0.038, 0.065);

float star_field(vec3 dir) {
	vec3 d = dir * 260.0;
	vec3 cell = floor(d);
	float h = fract(sin(dot(cell, vec3(12.9898, 78.233, 45.164))) * 43758.5453);
	if (h < 0.9975) {
		return 0.0;
	}
	float twinkle = fract(h * 731.0);
	float r = length(fract(d) - 0.5);
	return smoothstep(0.38, 0.05, r) * (0.35 + 0.65 * twinkle);
}

void sky() {
	vec3 dir = normalize(EYEDIR);
	float y = dir.y;
	vec3 col;
	if (y >= 0.0) {
		float h_t = pow(clamp(y, 0.0, 1.0), 0.38);
		float z_t = pow(clamp(y, 0.0, 1.0), 0.85);
		col = mix(horizon_color, mid_sky_color, h_t);
		col = mix(col, zenith_color, z_t);
	} else {
		col = mix(horizon_color, ground_color, clamp(-y * 3.0, 0.0, 1.0));
	}

	// Tatoo I (aligned with primary directional sun LIGHT0_DIRECTION); none
	// once it's down.
	vec3 sun_a_dir = LIGHT0_ENABLED ? normalize(LIGHT0_DIRECTION) : vec3(0.0, -1.0, 0.0);

	// Dusk: the horizon glowing warm, most toward the sun.
	vec2 flat_dir = normalize(dir.xz + vec2(1e-5));
	vec2 flat_sun = normalize(sun_a_dir.xz + vec2(1e-5));
	float toward = dot(flat_dir, flat_sun) * 0.5 + 0.5;
	float band = 1.0 - smoothstep(0.0, 0.45, abs(y));
	col = mix(col, dusk_color * (0.55 + 0.45 * toward), dusk * band * (0.35 + 0.65 * toward) * 0.8);

	// Night: the day's gradient gives way to a dark one.
	float n_t = pow(clamp(y, 0.0, 1.0), 0.5);
	vec3 night = mix(night_horizon, night_zenith, n_t);
	col = mix(night, col, daylight);

	// Overcast: the weather's grey over it all, darker overhead.
	vec3 cloud = overcast_color * mix(1.0, 0.72, clamp(y, 0.0, 1.0)) * mix(0.08, 1.0, daylight);
	col = mix(col, cloud, overcast * 0.85);

	if (LIGHT0_ENABLED) {
		float sun_up = 1.0 - overcast * 0.9;
		float cos_a = max(dot(dir, sun_a_dir), 0.0);
		float disc_a = smoothstep(0.99945, 0.99982, cos_a);
		float halo_a = pow(cos_a, 18.0) * 0.28 + pow(cos_a, 180.0) * 0.65;
		vec3 sun_tint_a = mix(sun_a_color, sun_a_color * dusk_color * 1.6, dusk * 0.6);
		col += sun_tint_a * (disc_a * 2.2 + halo_a) * sun_up;

		// Tatoo II (smaller warm-orange twin sun offset ~12 deg azimuth, ~7 deg lower)
		vec3 right = normalize(cross(vec3(0.0, 1.0, 0.0), sun_a_dir));
		vec3 up = normalize(cross(sun_a_dir, right));
		vec3 sun_b_dir = normalize(sun_a_dir + right * 0.21 - up * 0.12);
		float cos_b = max(dot(dir, sun_b_dir), 0.0);
		float disc_b = smoothstep(0.99968, 0.99990, cos_b);
		float halo_b = pow(cos_b, 26.0) * 0.18 + pow(cos_b, 240.0) * 0.45;
		col += sun_b_color * (disc_b * 1.8 + halo_b) * sun_up;
	}

	// Stars, over the horizon, at night.
	if (stars > 0.001 && y > 0.0) {
		col += vec3(0.9, 0.93, 1.0) * star_field(dir) * stars * smoothstep(0.0, 0.12, y);
	}

	COLOR = col;
}
