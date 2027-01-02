#include <gdextension_interface.h>

#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/defs.hpp>
#include <godot_cpp/godot.hpp>

#include "swbfo_arcade.h"
#include "swbfo_info.h"
#include "swbfo_net.h"
#include "swbfo_overhead.h"
#include "swbfo_pose.h"
#include "swbfo_store.h"
#include "swbfo_terrain.h"
#include "swbfo/core/melee_combo.h"

namespace {

void initialize_swbfo(godot::ModuleInitializationLevel level) {
    if (level != godot::MODULE_INITIALIZATION_LEVEL_SCENE) {
        return;
    }
    GDREGISTER_CLASS(swbfo::godot_bindings::SwbfoInfo);
    GDREGISTER_CLASS(swbfo::godot_bindings::SwbfoBrickbreaker);
    GDREGISTER_CLASS(swbfo::godot_bindings::SwbfoClient);
    GDREGISTER_CLASS(swbfo::godot_bindings::SwbfoServer);
    GDREGISTER_CLASS(swbfo::godot_bindings::SwbfoCharacterStore);
    GDREGISTER_CLASS(swbfo::godot_bindings::SwbfoTerrain);
    GDREGISTER_CLASS(swbfo::godot_bindings::SwbfoBoneAimer);
    GDREGISTER_CLASS(swbfo::godot_bindings::SwbfoNoiseSynth);
    GDREGISTER_CLASS(swbfo::godot_bindings::SwbfoOverheadStack);
    // Melee weapons' combos, for predicting swings as the server runs them
    // (core/melee_combo.h).
    const godot::String combos =
        godot::ProjectSettings::get_singleton()->globalize_path("res://imported_assets/combos");
    const godot::CharString utf8 = combos.utf8();
    swbfo::core::load_melee_combos(std::filesystem::path(std::u8string(
        reinterpret_cast<const char8_t*>(utf8.get_data()), size_t(utf8.length()))));
}

void uninitialize_swbfo(godot::ModuleInitializationLevel level) {
    if (level == godot::MODULE_INITIALIZATION_LEVEL_SCENE) {
        swbfo::godot_bindings::clear_overhead_stack();
    }
}

} // namespace

extern "C" {

// Entry point named in game/swbfo.gdextension.
GDExtensionBool GDE_EXPORT swbfo_library_init(GDExtensionInterfaceGetProcAddress get_proc_address,
                                            GDExtensionClassLibraryPtr library,
                                            GDExtensionInitialization* initialization) {
    godot::GDExtensionBinding::InitObject init(get_proc_address, library, initialization);
    init.register_initializer(initialize_swbfo);
    init.register_terminator(uninitialize_swbfo);
    init.set_minimum_library_initialization_level(godot::MODULE_INITIALIZATION_LEVEL_SCENE);
    return init.init();
}

}
