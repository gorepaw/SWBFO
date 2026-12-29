#include "swbfo_info.h"

#include <cstdio>
#include <cstdlib>
#include <string>

#include <godot_cpp/core/class_db.hpp>

#include "swbfo/core/build_info.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace swbfo::godot_bindings {

static_assert(sizeof(godot::real_t) == 8, "the GDExtension must be built with double precision (GODOTCPP_PRECISION)");

godot::String SwbfoInfo::get_core_version() const {
    const std::string version(core::version());
    return godot::String::utf8(version.c_str());
}

int64_t SwbfoInfo::get_real_size() const {
    return sizeof(godot::real_t);
}

void SwbfoInfo::exit_now(int64_t code) {
    std::fflush(nullptr);  // (C streams; Godot's log is flushed by its caller)
#ifdef _WIN32
    // Not exit() or ExitProcess: those run atexit handlers and every dll's
    // detach (the graphics driver's among them) on the way out.
    ::TerminateProcess(::GetCurrentProcess(), static_cast<UINT>(code));
#endif
    std::_Exit(static_cast<int>(code));
}

void SwbfoInfo::_bind_methods() {
    godot::ClassDB::bind_method(godot::D_METHOD("get_core_version"), &SwbfoInfo::get_core_version);
    godot::ClassDB::bind_method(godot::D_METHOD("get_real_size"), &SwbfoInfo::get_real_size);
    godot::ClassDB::bind_static_method("SwbfoInfo", godot::D_METHOD("exit_now", "code"), &SwbfoInfo::exit_now);
}

} // namespace swbfo::godot_bindings
