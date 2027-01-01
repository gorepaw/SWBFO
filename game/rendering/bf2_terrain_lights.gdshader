// What the world's moving lights add to Battlefront II terrain
// (bf2_terrain.gdshader): a second pass over it, drawn while one reaches it
// (BakedLights).
shader_type spatial;
render_mode blend_add, depth_draw_never, ambient_light_disabled, specular_disabled, shadows_disabled, fog_disabled;

#define MOVING_LIGHTS
#include "res://rendering/baked_fog.gdshaderinc"
#include "res://rendering/moving_lights.gdshaderinc"
#include "res://rendering/bf2_terrain.gdshaderinc"
