cmake_minimum_required(VERSION 3.25)
project(DominionGodotBridge LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(RON_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")

if(WIN32)
    add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
endif()

# Build godot-cpp from vendored shallow clone (godot/godot-cpp)
add_subdirectory(godot-cpp EXCLUDE_FROM_ALL)

# Reuse exact deterministic core/sim/assets/bridge static libraries (zero OpenGL / SDL3!)
add_library(lz4_gd STATIC "${RON_ROOT}/external/lz4/lz4.c")
target_include_directories(lz4_gd PUBLIC "${RON_ROOT}/external/lz4")
target_compile_options(lz4_gd PRIVATE -O3 -w)

add_library(ron_core_gd STATIC
    "${RON_ROOT}/src/core/assert_log.cpp"
    "${RON_ROOT}/src/core/clock.cpp"
    "${RON_ROOT}/src/core/arena.cpp"
    "${RON_ROOT}/src/core/hash.cpp"
    "${RON_ROOT}/src/core/compression.cpp"
    "${RON_ROOT}/src/core/fixed_math.cpp"
    "${RON_ROOT}/src/core/fixed_geom.cpp"
    "${RON_ROOT}/src/core/job_system.cpp"
    "${RON_ROOT}/src/core/task_graph.cpp"
    "${RON_ROOT}/src/core/profiler.cpp"
)
target_include_directories(ron_core_gd PUBLIC "${RON_ROOT}/src" "${RON_ROOT}/external/lz4")
target_compile_options(ron_core_gd PRIVATE -O3 -fno-exceptions -fno-rtti -fno-strict-aliasing -march=x86-64-v2)
target_compile_definitions(ron_core_gd PUBLIC NDEBUG RON_DEBUG=0)
target_link_libraries(ron_core_gd PUBLIC lz4_gd kernel32)

add_library(ron_sim_gd STATIC
    "${RON_ROOT}/src/sim/entity_soa.cpp"
    "${RON_ROOT}/src/sim/command_bus.cpp"
    "${RON_ROOT}/src/sim/sim_world.cpp"
    "${RON_ROOT}/src/sim/sim_match_tick.cpp"
    "${RON_ROOT}/src/sim/game_db.cpp"
    "${RON_ROOT}/src/sim/spatial_grid.cpp"
    "${RON_ROOT}/src/sim/flowfield.cpp"
    "${RON_ROOT}/src/sim/orca_steering.cpp"
    "${RON_ROOT}/src/sim/economy_territory.cpp"
    "${RON_ROOT}/src/sim/building_specs.cpp"
    "${RON_ROOT}/src/sim/building_production.cpp"
    "${RON_ROOT}/src/sim/buildings_step.cpp"
    "${RON_ROOT}/src/sim/grand_systems.cpp"
    "${RON_ROOT}/src/sim/combat_projectiles.cpp"
    "${RON_ROOT}/src/sim/warfare_fow.cpp"
    "${RON_ROOT}/src/sim/strategic_ai.cpp"
)
target_include_directories(ron_sim_gd PUBLIC "${RON_ROOT}/src" "${RON_ROOT}/external/lz4")
target_compile_options(ron_sim_gd PRIVATE -O3 -fno-exceptions -fno-rtti -fno-strict-aliasing -fwrapv -march=x86-64-v2)
target_compile_definitions(ron_sim_gd PUBLIC NDEBUG RON_DEBUG=0 PRIVATE RON_SIM_NO_FLOAT=1)
target_link_libraries(ron_sim_gd PUBLIC ron_core_gd)

add_library(ron_assets_gd STATIC
    "${RON_ROOT}/src/assets/model_data.cpp"
    "${RON_ROOT}/src/assets/texture_data.cpp"
    "${RON_ROOT}/src/assets/theatre_data.cpp"
)
target_include_directories(ron_assets_gd PUBLIC "${RON_ROOT}/src")
target_compile_options(ron_assets_gd PRIVATE -O3 -fno-exceptions -fno-rtti -fno-strict-aliasing -march=x86-64-v2)
target_compile_definitions(ron_assets_gd PUBLIC NDEBUG RON_DEBUG=0)
target_link_libraries(ron_assets_gd PUBLIC ron_core_gd)

add_library(ron_bridge_gd STATIC
    "${RON_ROOT}/src/bridge/step_accumulator.cpp"
    "${RON_ROOT}/src/bridge/sim_bridge.cpp"
    "${RON_ROOT}/src/bridge/selection_state.cpp"
    "${RON_ROOT}/src/bridge/order_dispatch.cpp"
    "${RON_ROOT}/src/bridge/command_card.cpp"
    "${RON_ROOT}/src/bridge/command_tooltip.cpp"
    "${RON_ROOT}/src/bridge/replay_save.cpp"
    "${RON_ROOT}/src/bridge/campaign_ctw.cpp"
)
target_include_directories(ron_bridge_gd PUBLIC "${RON_ROOT}/src")
target_compile_options(ron_bridge_gd PRIVATE -O3 -fno-exceptions -fno-rtti -fno-strict-aliasing -march=x86-64-v2)
target_compile_definitions(ron_bridge_gd PUBLIC NDEBUG RON_DEBUG=0)
target_link_libraries(ron_bridge_gd PUBLIC ron_sim_gd ron_core_gd)

add_library(dominion_sim_gdext SHARED
    src/register_types.cpp
    src/dominion_sim_bridge.cpp
)
target_include_directories(dominion_sim_gdext PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${RON_ROOT}/src")
target_link_libraries(dominion_sim_gdext PRIVATE godot-cpp ron_bridge_gd ron_sim_gd ron_assets_gd ron_core_gd)
if(MINGW)
    target_link_options(dominion_sim_gdext PRIVATE -static -static-libgcc -static-libstdc++)
endif()

set_target_properties(dominion_sim_gdext PROPERTIES
    PREFIX ""
    OUTPUT_NAME "dominion_sim_gdext.windows.x86_64"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/project/bin"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/project/bin"
)
