cmake_minimum_required(VERSION 3.28)
project(swbfo VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static MSVC runtime everywhere, matching godot-cpp's default. Set before any
# target is created so every library agrees.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded" CACHE STRING "MSVC runtime library")

option(SWBFO_BUILD_GODOT "Build the GDExtension (fetches godot-cpp)" ON)

function(swbfo_target_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endfunction()

# Precompiled headers: swbfo_core compiles the standard library headers nearly
# every file includes once (core/CMakeLists.txt), and the tests and servers
# built with the same flags reuse that PCH. Project headers stay out of it, so
# editing one never rebuilds the PCH.
option(SWBFO_PCH "Precompile the standard library headers for core, its tests and the servers" ON)
function(swbfo_reuse_pch target)
  if(SWBFO_PCH)
    target_precompile_headers(${target} REUSE_FROM swbfo_core)
  endif()
endfunction()

enable_testing()

add_subdirectory(third_party)
add_subdirectory(core)
add_subdirectory(server)
add_subdirectory(tools)
if(WIN32)
  add_subdirectory(launcher)
endif()
if(SWBFO_BUILD_GODOT)
  add_subdirectory(godot)
endif()
