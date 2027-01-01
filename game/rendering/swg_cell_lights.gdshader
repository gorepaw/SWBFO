// The moving lights on a building's rooms, opaque: see swg_cell_lights.gdshaderinc.
shader_type spatial;
render_mode blend_add, depth_draw_never, ambient_light_disabled, specular_disabled, shadows_disabled, fog_disabled;

#include "res://rendering/swg_cell_lights.gdshaderinc"
