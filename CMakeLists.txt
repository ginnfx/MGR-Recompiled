# mgr - ReXGlue Recompiled Project
#
# SDK boilerplate lives in generated/rexglue.cmake.

cmake_minimum_required(VERSION 3.25)
project(mgr LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(cmake/MgrCompilerOptions.cmake)
# Which game executable to build: the disc release (v4) or the disc release
# patched by title update 4 (tu4, code in generated/tu4, own build directory).
set(MGR_GAME_VARIANT "v4" CACHE STRING "Game executable: v4 (disc) or tu4 (title update 4)")
set_property(CACHE MGR_GAME_VARIANT PROPERTY STRINGS v4 tu4)
if(MGR_GAME_VARIANT STREQUAL "tu4")
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/generated/rexglue-tu4.cmake")
        message(FATAL_ERROR "Run scripts/codegen-tu4.sh first (inside experiments/lock.sh where you have it)")
    endif()
    include(generated/rexglue-tu4.cmake)
    set(MGR_GAME_VERSION_VALUE 44)  # MGR_GAME_TU4 (src/mgr_game_version.h)
elseif(MGR_GAME_VARIANT STREQUAL "v4")
    include(generated/rexglue.cmake)
    set(MGR_GAME_VERSION_VALUE 4)  # MGR_GAME_V4
else()
    message(FATAL_ERROR "MGR_GAME_VARIANT must be v4 or tu4, not '${MGR_GAME_VARIANT}'")
endif()
# Source-built recompiler with MGR codegen fixes (runtime/CMakeLists.txt), used
# for codegen in place of the SDK binary once built.
set(MGR_REXGLUE_BIN "${CMAKE_SOURCE_DIR}/build-tools/rexruntime/bin/rexglue"
    CACHE FILEPATH "Source-built rexglue to run codegen with instead of the SDK binary")
if(EXISTS "${MGR_REXGLUE_BIN}" AND TARGET rex::rexglue)
    message(STATUS "mgr: codegen with source-built ${MGR_REXGLUE_BIN}")
    set_target_properties(rex::rexglue PROPERTIES
        IMPORTED_LOCATION "${MGR_REXGLUE_BIN}" IMPORTED_LOCATION_RELEASE "${MGR_REXGLUE_BIN}")
endif()
# Every target (mgr, mgr_native, checks) reads the address table of this version.
add_compile_definitions(MGR_GAME_VERSION=${MGR_GAME_VERSION_VALUE})

# Sources
set(MGR_SOURCES
    src/main.cpp
    src/mgr_perf.cpp
    src/mgr_kernel_fixes.cpp
    src/mgr_timing.cpp
    src/mgr_input_prompts.cpp
    src/mgr_key_labels.cpp
    src/mgr_button_atlas.cpp
    src/mgr_icon_render_mac.cpp
    src/mgr_prompt_device.cpp
    src/mgr_settings.cpp
    src/mgr_qol.cpp src/mgr_cheats.cpp
    src/mgr_postfx.cpp
    src/mgr_ot_census.cpp
    src/mgr_lod.cpp
    src/mgr_subtitles.cpp
    src/mgr_d3d_trace.cpp
    src/mgr_options_dialog.cpp
    src/mgr_game_options.cpp
    src/mgr_native_options.cpp
    src/mgr_options_dump.cpp
    src/mgr_options_confirm.cpp
    src/mgr_confirm_popup.cpp
    src/mgr_aspect.cpp
    src/mgr_key_capture.cpp
    src/mgr_options_rows.cpp
    src/mgr_options_i18n.cpp
    src/mgr_crash_export.cpp
    src/mgr_background.cpp
    src/mgr_rumble.cpp
    src/mgr_camera.cpp
    src/mgr_gyro.cpp
    src/mgr_save_backup.cpp
    src/mgr_options_text.cpp
    src/mgr_options_pictures.cpp
    src/mgr_picture_codec.cpp
    src/mgr_options_sprite.cpp
    src/mgr_options_trace.cpp
    src/mgr_menu_fonts.cpp
    src/mgr_toast.cpp
    src/mgr_achievement_list.cpp
    src/mgr_test_script.cpp
    src/mgr_test_unlock.cpp
    src/mgr_test_window_mac.cpp
    src/thirdparty/mgrr_perf/perf_logger.cpp
)

if(WIN32)
    add_executable(mgr WIN32 ${MGR_SOURCES})
else()
    add_executable(mgr ${MGR_SOURCES})
endif()

add_subdirectory(gpu)
# Original font data is extracted locally, never tracked in Git.
if(EXISTS "${CMAKE_SOURCE_DIR}/private/game/media/data000.cpk")
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/mgr_ui_font.bin"
        COMMAND ${CMAKE_COMMAND} -E env PYTHONDONTWRITEBYTECODE=1
            $<TARGET_FILE:Python3::Interpreter> "${CMAKE_SOURCE_DIR}/tools/assets/prepare_ui_font.py"
            "${CMAKE_SOURCE_DIR}/private/game/media/data000.cpk"
            "${CMAKE_BINARY_DIR}/mgr_ui_font.bin"
        DEPENDS tools/assets/prepare_ui_font.py tools/assets/mgr_cpk.py
            "${CMAKE_SOURCE_DIR}/private/game/media/data000.cpk"
        VERBATIM)
    add_custom_target(mgr_menu_assets DEPENDS "${CMAKE_BINARY_DIR}/mgr_ui_font.bin")
    add_dependencies(mgr mgr_menu_assets)
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/private/mgr_native_shaders.xrnb")
    add_custom_target(mgr_native_shader_asset
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/private/mgr_native_shaders.xrnb"
            "${CMAKE_BINARY_DIR}/mgr_native_shaders.xrnb")
    add_dependencies(mgr mgr_native_shader_asset)
endif()
rexglue_setup_target(mgr GPU_PLUGINS xenos)

foreach(_target mgr mgr_recomp rexgpu-xenos)
    mgr_apply_compiler_options(${_target})
endforeach()
# rexgpu-mgrnull is staged next to mgr by its LIBRARY_OUTPUT_DIRECTORY.
add_dependencies(mgr rexgpu-mgrnull)
include(cmake/native_renderer.cmake)
# Guest addresses may alias through different scalar/vector access types.
# Higher optimization must not assume ordinary C++ typed-object alias rules.
# PPC integer arithmetic wraps; generated addi/addic use signed C++ intermediates.
# Preserve that behavior under stronger LLVM range/overflow analysis.
target_compile_options(mgr_recomp PRIVATE -fno-strict-aliasing -fwrapv)
target_compile_options(rexgpu-xenos PRIVATE -fno-strict-aliasing)

# Source-built runtime with MGR fixes (runtime/CMakeLists.txt, scripts/build-runtime.sh).
# Same exports and install name as the SDK binary; staged after (over) the SDK copy.
set(MGR_RUNTIME_LIB "${CMAKE_SOURCE_DIR}/build-tools/rexruntime/librexruntimerd.dylib"
    CACHE FILEPATH "Source-built librexruntimerd.dylib to stage instead of the SDK binary")
if(EXISTS "${MGR_RUNTIME_LIB}")
    message(STATUS "mgr: staging source-built runtime ${MGR_RUNTIME_LIB}")
    # A runtime-only rebuild must also update the launched copy when mgr does
    # not need relinking (POST_BUILD alone missed this case).
    add_custom_target(mgr_runtime_stage
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${MGR_RUNTIME_LIB}" "$<TARGET_FILE_DIR:mgr>/librexruntimerd.dylib")
    add_dependencies(mgr mgr_runtime_stage)
    add_custom_command(TARGET mgr POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy "${MGR_RUNTIME_LIB}" "$<TARGET_FILE_DIR:mgr>/"
        COMMENT "Staging source-built librexruntimerd.dylib")
else()
    message(WARNING "mgr: ${MGR_RUNTIME_LIB} not built; using the SDK runtime "
                    "(missing presenter/wait fixes). Run scripts/build-runtime.sh")
endif()

# mgr_register.cpp is one ~85k-statement function that takes Apple Clang 30+
# minutes even at -O0; swap it for an equivalent table loop.
get_target_property(_recomp_sources mgr_recomp SOURCES)
list(FILTER _recomp_sources EXCLUDE REGEX "mgr_register\\.cpp$")
set_target_properties(mgr_recomp PROPERTIES SOURCES "${_recomp_sources}")
target_sources(mgr_recomp PRIVATE src/mgr_register_fast.cpp)

# Audit and transform only call-free integer leaf bodies in the build tree.
# Guest RAM remains volatile; original generated files and symbol names stay intact.
option(MGR_LOCALIZE_LEAF_REGISTERS "Cache registers in audited call-free guest bodies" ON)
if(MGR_LOCALIZE_LEAF_REGISTERS)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    get_target_property(_leaf_sources mgr_recomp SOURCES)
    set(_optimized_sources "")
    foreach(_source IN LISTS _leaf_sources)
        if(_source MATCHES "mgr_recomp\\.[0-9]+\\.cpp$")
            get_filename_component(_source_abs "${_source}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
            get_filename_component(_source_name "${_source}" NAME)
            set(_output "${CMAKE_BINARY_DIR}/recomp-optimized/${_source_name}")
            set(_report "${_output}.json")
            add_custom_command(OUTPUT "${_output}" "${_report}"
                COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/codegen/localize_leaf_registers.py"
                    --input "${_source_abs}" --output "${_output}" --report "${_report}"
                DEPENDS "${_source_abs}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/codegen/localize_leaf_registers.py"
                VERBATIM)
            get_source_file_property(_source_options "${_source}" COMPILE_OPTIONS)
            if(_source_options)
                set_source_files_properties("${_output}" PROPERTIES COMPILE_OPTIONS "${_source_options}")
            endif()
            list(APPEND _optimized_sources "${_output}")
        else()
            list(APPEND _optimized_sources "${_source}")
        endif()
    endforeach()
    set_target_properties(mgr_recomp PROPERTIES SOURCES "${_optimized_sources}")
endif()


target_include_directories(mgr PRIVATE src/thirdparty/mgrr_perf common)
target_link_libraries(mgr PRIVATE "-framework CoreText" "-framework CoreGraphics"
                      "-framework CoreFoundation")
execute_process(COMMAND git describe --always --dirty WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
                OUTPUT_VARIABLE MGR_GIT_REV OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
target_compile_definitions(mgr PRIVATE MGR_BUILD_ID="${MGR_GIT_REV}")

# First-run install of the player's game files (packaged app only).
enable_language(OBJCXX)
target_sources(mgr PRIVATE src/mgr_game_install.cpp src/mgr_disc_source.cpp src/mgr_dlc.cpp
    src/mgr_dlc_package.cpp src/mgr_title_update.cpp src/mgr_setup_ui.cpp src/mgr_setup_wizard.cpp
    src/mgr_setup_wizard_intro.cpp src/mgr_setup_wizard_game.cpp src/mgr_setup_wizard_dlc.cpp src/mgr_setup_wizard_space.cpp
    src/mgr_setup_wizard_install.cpp src/mgr_setup_wizard_result.cpp
    src/mgr_mods.cpp src/mgr_mods_paths.cpp src/mgr_mods_report.cpp src/mgr_modtools.cpp src/mgr_uninstall.cpp src/mgr_safe_files.cpp
    src/mgr_image_mac.cpp src/mgr_first_run.cpp src/mgr_pc_game.cpp common/steam_library.c common/exe_check.c
    src/mgr_setup_mac.mm src/mgr_modtools_mac.mm src/mgr_uninstall_mac.mm src/mgr_achievements_menu_mac.mm src/mgr_display_mac.mm
    src/mgr_save_backup_mac.mm src/mgr_cursor_release_mac.mm)
set_source_files_properties(src/mgr_setup_mac.mm src/mgr_modtools_mac.mm src/mgr_uninstall_mac.mm
    src/mgr_achievements_menu_mac.mm src/mgr_display_mac.mm src/mgr_save_backup_mac.mm src/mgr_cursor_release_mac.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
target_link_libraries(mgr PRIVATE "-framework AppKit" "-framework UniformTypeIdentifiers"
                      "-framework ImageIO" "-framework IOKit")
# Auto-updates (src/mgr_updater.h). Off unless packaging points at an unpacked
# Sparkle release (scripts/fetch-sparkle.sh).
set(MGR_SPARKLE_DIR "" CACHE PATH "Folder holding Sparkle.framework; empty builds without updates")
if(MGR_SPARKLE_DIR)
    if(NOT EXISTS "${MGR_SPARKLE_DIR}/Sparkle.framework")
        message(FATAL_ERROR "No Sparkle.framework in MGR_SPARKLE_DIR=${MGR_SPARKLE_DIR}")
    endif()
    target_sources(mgr PRIVATE src/mgr_updater_mac.mm)
    set_source_files_properties(src/mgr_updater_mac.mm PROPERTIES
        COMPILE_OPTIONS "-fobjc-arc;-F${MGR_SPARKLE_DIR}")
    target_compile_definitions(mgr PRIVATE MGR_UPDATER=1)
    target_link_options(mgr PRIVATE "-F${MGR_SPARKLE_DIR}"
        "LINKER:-rpath,@executable_path/../Frameworks")
    target_link_libraries(mgr PRIVATE "-framework Sparkle")
endif()
# Setup screen fonts (OFL) and key art. private/setup_background.jpg is a
# local-only override; the shipped default is the app icon art.
set(MGR_SETUP_BACKGROUND "${CMAKE_SOURCE_DIR}/cmake/macos/AppIcon-source.jpg")
if(EXISTS "${CMAKE_SOURCE_DIR}/private/setup_background.jpg")
    set(MGR_SETUP_BACKGROUND "${CMAKE_SOURCE_DIR}/private/setup_background.jpg")
endif()
add_custom_target(mgr_setup_assets
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/assets/setup"
        "${CMAKE_BINARY_DIR}/setup"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MGR_SETUP_BACKGROUND}"
        "${CMAKE_BINARY_DIR}/setup/background.jpg"
    # Zoomed in-game crops beside the Options rows (tools/assets/make_option_pictures.py).
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/assets/options"
        "${CMAKE_BINARY_DIR}/options"
    VERBATIM)
add_dependencies(mgr mgr_setup_assets)
if(NOT MGR_NATIVE_RENDERER)  # cmake/native_renderer.cmake links it otherwise
    target_link_libraries(mgr PRIVATE rex::xxhash)
endif()

# Explicit target for the opt-in timing hook checks; excluded from normal builds.
add_executable(mgr_timing_checks EXCLUDE_FROM_ALL
    tests/mgr_timing_checks.cpp src/mgr_timing.cpp)
target_include_directories(mgr_timing_checks PRIVATE src)
target_link_libraries(mgr_timing_checks PRIVATE rex::runtime)

# Keyboard prompt atlas checks: mgr_prompt_checks <core.wtb> [out.ppm]
add_executable(mgr_prompt_checks EXCLUDE_FROM_ALL
    tests/mgr_prompt_checks.cpp src/mgr_key_labels.cpp src/mgr_button_atlas.cpp
    src/mgr_icon_render_mac.cpp)
target_include_directories(mgr_prompt_checks PRIVATE src)
target_link_libraries(mgr_prompt_checks PRIVATE rex::runtime "-framework CoreText"
                      "-framework CoreGraphics" "-framework CoreFoundation")

# Native XDK math reconstruction (MGR_NATIVE_MATH=0 restores the guest bodies).
find_package(Python3 REQUIRED COMPONENTS Interpreter)
target_sources(mgr PRIVATE src/mgr_native_math.cpp)
set_source_files_properties(src/mgr_native_math.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# The oracles compare against the v4 generated bodies (generated/default, v4 function names), so
# they are built for the v4 variant only.
if(MGR_GAME_VARIANT STREQUAL "v4")
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/native-math-oracle.cpp"
    COMMAND Python3::Interpreter "${CMAKE_SOURCE_DIR}/tools/codegen/extract_oracle.py"
        --generated "${CMAKE_SOURCE_DIR}/generated/default"
        --output "${CMAKE_BINARY_DIR}/native-math-oracle.cpp"
    DEPENDS mgr_codegen ${REXGLUE_ENTRYPOINT_GENERATED_SOURCES}
        tools/codegen/extract_oracle.py
    VERBATIM)
add_executable(mgr_native_math_checks EXCLUDE_FROM_ALL tests/mgr_native_math_checks.cpp
    src/mgr_native_math.cpp "${CMAKE_BINARY_DIR}/native-math-oracle.cpp")
target_include_directories(mgr_native_math_checks PRIVATE src generated/default)
target_link_libraries(mgr_native_math_checks PRIVATE rex::runtime)
mgr_apply_compiler_options(mgr_native_math_checks)
endif()

# D3D-library call census for native renderer bring-up (run with MGR_D3D_CENSUS=1).
option(MGR_D3D_CENSUS "Wrap every XDK D3D function to count calls per frame" OFF)
if(MGR_D3D_CENSUS)
    target_sources(mgr PRIVATE src/mgr_d3d_census.cpp)
    target_compile_definitions(mgr PRIVATE MGR_D3D_CENSUS=1)
endif()

# Native guest memcpy (MGR_NATIVE_MEMORY=0 restores the guest body).
target_sources(mgr PRIVATE src/mgr_native_memory.cpp)
if(MGR_GAME_VARIANT STREQUAL "v4")
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/native-memory-oracle.cpp"
    COMMAND Python3::Interpreter "${CMAKE_SOURCE_DIR}/tools/codegen/extract_oracle.py"
        --memory-only --generated "${CMAKE_SOURCE_DIR}/generated/default"
        --output "${CMAKE_BINARY_DIR}/native-memory-oracle.cpp"
    DEPENDS mgr_codegen ${REXGLUE_ENTRYPOINT_GENERATED_SOURCES}
        tools/codegen/extract_oracle.py VERBATIM)
add_executable(mgr_native_memory_checks EXCLUDE_FROM_ALL tests/mgr_native_memory_checks.cpp
    src/mgr_native_memory.cpp "${CMAKE_BINARY_DIR}/native-memory-oracle.cpp")
target_include_directories(mgr_native_memory_checks PRIVATE src generated/default)
target_link_libraries(mgr_native_memory_checks PRIVATE rex::runtime)
mgr_apply_compiler_options(mgr_native_memory_checks)
endif()

# lfs/stfs/frsp conversions checked against IEEE mode in every FPCR mode.
add_executable(mgr_fp_convert_checks EXCLUDE_FROM_ALL tests/fp_convert_test.cpp)
target_link_libraries(mgr_fp_convert_checks PRIVATE rex::runtime)
mgr_apply_compiler_options(mgr_fp_convert_checks)

# Inline texture untile helpers checked against the runtime functions they replace.
add_executable(mgr_texture_untile_checks EXCLUDE_FROM_ALL tests/texture_untile_test.cpp)
target_include_directories(mgr_texture_untile_checks PRIVATE src/native)
target_link_libraries(mgr_texture_untile_checks PRIVATE rex::runtime)
mgr_apply_compiler_options(mgr_texture_untile_checks)

# Resolve arena unit test; header-only SDK code from the patched vendor tree.
add_executable(mgr_resolve_arena_checks EXCLUDE_FROM_ALL tests/resolve_arena_test.cpp)
target_include_directories(mgr_resolve_arena_checks PRIVATE
    "${CMAKE_SOURCE_DIR}/vendor/rexglue-sdk/include")
target_compile_options(mgr_resolve_arena_checks PRIVATE -UNDEBUG)
add_executable(mgr_scale_ratio_checks EXCLUDE_FROM_ALL tests/scale_ratio_test.cpp)
target_include_directories(mgr_scale_ratio_checks PRIVATE
    "${CMAKE_SOURCE_DIR}/vendor/rexglue-sdk/include")
target_compile_options(mgr_scale_ratio_checks PRIVATE -UNDEBUG)
add_executable(mgr_msaa_twin_checks EXCLUDE_FROM_ALL tests/msaa_twin_test.cpp)
target_include_directories(mgr_msaa_twin_checks PRIVATE
    "${CMAKE_SOURCE_DIR}/src/native"
    "${CMAKE_SOURCE_DIR}/vendor/reblue/thirdparty/XenosRecomp/XenosRecomp"
    "${CMAKE_SOURCE_DIR}/vendor/rexglue-sdk/include")
target_compile_options(mgr_msaa_twin_checks PRIVATE -UNDEBUG)
add_executable(mgr_scaled_texture_address_checks EXCLUDE_FROM_ALL
    tests/scaled_texture_address_test.cpp)
target_include_directories(mgr_scaled_texture_address_checks PRIVATE
    "${CMAKE_SOURCE_DIR}/vendor/rexglue-sdk/include")
target_compile_options(mgr_scaled_texture_address_checks PRIVATE -UNDEBUG)
add_executable(mgr_scaled_viewport_checks EXCLUDE_FROM_ALL tests/scaled_viewport_test.cpp)
target_include_directories(mgr_scaled_viewport_checks PRIVATE
    "${CMAKE_SOURCE_DIR}/vendor/rexglue-sdk/include")
target_link_libraries(mgr_scaled_viewport_checks PRIVATE rex::runtime)
target_compile_options(mgr_scaled_viewport_checks PRIVATE -UNDEBUG)
add_executable(mgr_ot_key_checks EXCLUDE_FROM_ALL tests/ot_key_test.cpp)
target_include_directories(mgr_ot_key_checks PRIVATE src)
target_compile_options(mgr_ot_key_checks PRIVATE -UNDEBUG)
add_executable(mgr_picture_codec_checks EXCLUDE_FROM_ALL tests/picture_codec_test.cpp
    src/mgr_picture_codec.cpp src/mgr_options_pictures.cpp)
target_include_directories(mgr_picture_codec_checks PRIVATE src)
target_compile_options(mgr_picture_codec_checks PRIVATE -UNDEBUG)
add_executable(mgr_options_confirm_checks EXCLUDE_FROM_ALL tests/options_confirm_test.cpp src/mgr_options_confirm.cpp)
target_include_directories(mgr_options_confirm_checks PRIVATE src)
target_compile_options(mgr_options_confirm_checks PRIVATE -UNDEBUG)
add_executable(mgr_aspect_checks EXCLUDE_FROM_ALL tests/aspect_test.cpp)
target_include_directories(mgr_aspect_checks PRIVATE src)
target_compile_options(mgr_aspect_checks PRIVATE -UNDEBUG)
add_executable(mgr_display_scale_checks EXCLUDE_FROM_ALL tests/display_scale_test.cpp)
target_include_directories(mgr_display_scale_checks PRIVATE src)
target_compile_options(mgr_display_scale_checks PRIVATE -UNDEBUG)
add_executable(mgr_frame_pace_checks EXCLUDE_FROM_ALL tests/frame_pace_test.cpp)
target_include_directories(mgr_frame_pace_checks PRIVATE src)
target_compile_options(mgr_frame_pace_checks PRIVATE -UNDEBUG)
add_executable(mgr_window_mode_checks EXCLUDE_FROM_ALL tests/window_mode_test.cpp)
target_include_directories(mgr_window_mode_checks PRIVATE src)
target_compile_options(mgr_window_mode_checks PRIVATE -UNDEBUG)
add_executable(mgr_aa_choice_checks EXCLUDE_FROM_ALL tests/aa_choice_test.cpp)
target_include_directories(mgr_aa_choice_checks PRIVATE src)
target_compile_options(mgr_aa_choice_checks PRIVATE -UNDEBUG)
add_executable(mgr_keybind_text_checks EXCLUDE_FROM_ALL tests/keybind_text_test.cpp)
target_include_directories(mgr_keybind_text_checks PRIVATE src)
target_compile_options(mgr_keybind_text_checks PRIVATE -UNDEBUG)
add_executable(mgr_pad_remap_checks EXCLUDE_FROM_ALL tests/pad_remap_test.cpp)
target_include_directories(mgr_pad_remap_checks PRIVATE "${CMAKE_SOURCE_DIR}/vendor/rexglue-sdk/include")
target_compile_options(mgr_pad_remap_checks PRIVATE -UNDEBUG)
add_executable(mgr_options_choice_checks EXCLUDE_FROM_ALL tests/options_choice_test.cpp)
target_include_directories(mgr_options_choice_checks PRIVATE src)
target_compile_options(mgr_options_choice_checks PRIVATE -UNDEBUG)
add_executable(mgr_lod_bias_checks EXCLUDE_FROM_ALL tests/lod_bias_test.cpp)
target_include_directories(mgr_lod_bias_checks PRIVATE src)
target_compile_options(mgr_lod_bias_checks PRIVATE -UNDEBUG)
add_executable(mgr_scaled_extent_checks EXCLUDE_FROM_ALL tests/scaled_extent_test.cpp)
target_include_directories(mgr_scaled_extent_checks PRIVATE src
    "${CMAKE_SOURCE_DIR}/vendor/rexglue-sdk/include")
target_compile_options(mgr_scaled_extent_checks PRIVATE -UNDEBUG)
add_executable(mgr_upscale_math_checks EXCLUDE_FROM_ALL tests/upscale_math_test.cpp)
target_include_directories(mgr_upscale_math_checks PRIVATE src
    "${CMAKE_SOURCE_DIR}/vendor/rexglue-sdk/include")
target_compile_options(mgr_upscale_math_checks PRIVATE -UNDEBUG)
add_executable(mgr_bundle_paths_checks EXCLUDE_FROM_ALL tests/bundle_paths_test.cpp)
target_include_directories(mgr_bundle_paths_checks PRIVATE src)
target_compile_options(mgr_bundle_paths_checks PRIVATE -UNDEBUG)
add_executable(mgr_game_install_checks EXCLUDE_FROM_ALL tests/game_install_test.cpp
    src/mgr_game_install.cpp src/mgr_safe_files.cpp)
target_include_directories(mgr_game_install_checks PRIVATE src)
target_link_libraries(mgr_game_install_checks PRIVATE rex::xxhash)
target_compile_options(mgr_game_install_checks PRIVATE -UNDEBUG)
add_executable(mgr_pipeline_disk_format_checks EXCLUDE_FROM_ALL tests/pipeline_disk_format_test.cpp
    src/native/gpu/pipeline/pipeline_disk_format.cpp)
target_include_directories(mgr_pipeline_disk_format_checks PRIVATE src/native)
target_link_libraries(mgr_pipeline_disk_format_checks PRIVATE rex::xxhash)
target_compile_options(mgr_pipeline_disk_format_checks PRIVATE -UNDEBUG)
add_executable(mgr_dlc_package_checks EXCLUDE_FROM_ALL tests/dlc_package_test.cpp
    src/mgr_dlc_package.cpp)
target_include_directories(mgr_dlc_package_checks PRIVATE src)
target_compile_options(mgr_dlc_package_checks PRIVATE -UNDEBUG)

# GPU check of the resolution-scaled resolve and texture load SPIR-V on MoltenVK
# (Homebrew vulkan-headers and molten-vk); ctest reports it skipped without a
# Vulkan device.
find_path(MGR_VULKAN_INCLUDE_DIR vulkan/vulkan.h PATHS /opt/homebrew/include)
if(MGR_VULKAN_INCLUDE_DIR)
  add_executable(mgr_rational_shader_gpu_checks EXCLUDE_FROM_ALL tests/rational_shader_gpu_test.cpp)
  target_include_directories(mgr_rational_shader_gpu_checks PRIVATE
      "${CMAKE_SOURCE_DIR}/vendor/rexglue-sdk/include" "${MGR_VULKAN_INCLUDE_DIR}")
  target_link_libraries(mgr_rational_shader_gpu_checks PRIVATE rex::runtime)
  target_compile_options(mgr_rational_shader_gpu_checks PRIVATE -UNDEBUG)
endif()

# `ninja -C build mgr_tests && ctest --test-dir build` runs every host-only check.
enable_testing()
add_executable(mgr_mods_checks EXCLUDE_FROM_ALL tests/mods_test.cpp src/mgr_mods_paths.cpp
               src/mgr_mods_report.cpp src/mgr_safe_files.cpp)
target_include_directories(mgr_mods_checks PRIVATE src)
target_compile_options(mgr_mods_checks PRIVATE -UNDEBUG)
add_executable(mgr_modtools_checks EXCLUDE_FROM_ALL tests/modtools_test.cpp src/mgr_modtools.cpp
               src/mgr_mods_paths.cpp src/mgr_mods_report.cpp src/mgr_safe_files.cpp)
target_include_directories(mgr_modtools_checks PRIVATE src)
target_compile_options(mgr_modtools_checks PRIVATE -UNDEBUG)
add_executable(mgr_option_locks_checks EXCLUDE_FROM_ALL tests/option_locks_test.cpp)
target_include_directories(mgr_option_locks_checks PRIVATE src)
target_compile_options(mgr_option_locks_checks PRIVATE -UNDEBUG)
add_executable(mgr_cursor_release_checks EXCLUDE_FROM_ALL tests/cursor_release_test.cpp)
target_include_directories(mgr_cursor_release_checks PRIVATE src)
target_compile_options(mgr_cursor_release_checks PRIVATE -UNDEBUG)
add_executable(mgr_save_backup_checks EXCLUDE_FROM_ALL tests/save_backup_test.cpp
    src/mgr_save_backup.cpp src/mgr_safe_files.cpp)
target_include_directories(mgr_save_backup_checks PRIVATE src)
target_compile_options(mgr_save_backup_checks PRIVATE -UNDEBUG)
add_executable(mgr_menu_extras_checks EXCLUDE_FROM_ALL tests/menu_extras_test.cpp
    src/mgr_options_i18n.cpp src/mgr_crash_export.cpp)
target_include_directories(mgr_menu_extras_checks PRIVATE src)
target_compile_options(mgr_menu_extras_checks PRIVATE -UNDEBUG)
add_executable(mgr_rumble_checks EXCLUDE_FROM_ALL tests/rumble_test.cpp)
target_include_directories(mgr_rumble_checks PRIVATE src)
target_compile_options(mgr_rumble_checks PRIVATE -UNDEBUG)
add_executable(mgr_fov_checks EXCLUDE_FROM_ALL tests/fov_test.cpp)
target_include_directories(mgr_fov_checks PRIVATE src)
target_compile_options(mgr_fov_checks PRIVATE -UNDEBUG)
add_executable(mgr_gyro_checks EXCLUDE_FROM_ALL tests/gyro_test.cpp)
target_include_directories(mgr_gyro_checks PRIVATE src)
target_compile_options(mgr_gyro_checks PRIVATE -UNDEBUG)
add_executable(mgr_mash_checks EXCLUDE_FROM_ALL tests/mash_test.cpp)
target_include_directories(mgr_mash_checks PRIVATE src)
target_compile_options(mgr_mash_checks PRIVATE -UNDEBUG)
add_executable(mgr_subtitle_checks EXCLUDE_FROM_ALL tests/subtitle_test.cpp)
target_include_directories(mgr_subtitle_checks PRIVATE src)
target_compile_options(mgr_subtitle_checks PRIVATE -UNDEBUG)
add_executable(mgr_uninstall_checks EXCLUDE_FROM_ALL tests/uninstall_test.cpp src/mgr_uninstall.cpp src/mgr_safe_files.cpp)
target_include_directories(mgr_uninstall_checks PRIVATE src)
target_compile_options(mgr_uninstall_checks PRIVATE -UNDEBUG)
add_executable(mgr_first_run_checks EXCLUDE_FROM_ALL tests/first_run_test.cpp src/mgr_first_run.cpp)
target_include_directories(mgr_first_run_checks PRIVATE src)
target_compile_options(mgr_first_run_checks PRIVATE -UNDEBUG)
target_link_libraries(mgr_first_run_checks PRIVATE "-framework IOKit" "-framework CoreFoundation")
add_executable(mgr_safe_files_checks EXCLUDE_FROM_ALL tests/safe_files_test.cpp src/mgr_safe_files.cpp)
target_include_directories(mgr_safe_files_checks PRIVATE src)
target_compile_options(mgr_safe_files_checks PRIVATE -UNDEBUG)

# -DMGR_SANITIZE=ON builds the tests of the parsers and codecs with
# AddressSanitizer and UndefinedBehaviorSanitizer.
option(MGR_SANITIZE "Sanitize the self-contained test programs" OFF)
if(MGR_SANITIZE)
    foreach(_target mgr_game_install_checks mgr_dlc_package_checks mgr_picture_codec_checks
                    mgr_bundle_paths_checks mgr_lod_bias_checks mgr_options_choice_checks mgr_aa_choice_checks mgr_window_mode_checks mgr_keybind_text_checks mgr_pad_remap_checks mgr_frame_pace_checks mgr_options_confirm_checks mgr_aspect_checks mgr_display_scale_checks mgr_ot_key_checks mgr_mods_checks
                    mgr_modtools_checks mgr_uninstall_checks mgr_safe_files_checks mgr_save_backup_checks mgr_cursor_release_checks mgr_option_locks_checks mgr_rumble_checks mgr_menu_extras_checks mgr_fov_checks mgr_gyro_checks mgr_mash_checks mgr_subtitle_checks)
        target_compile_options(${_target} PRIVATE -fsanitize=address,undefined
            -fno-sanitize-recover=all)
        target_link_options(${_target} PRIVATE -fsanitize=address,undefined)
    endforeach()
endif()
set(MGR_TEST_TARGETS mgr_msaa_twin_checks mgr_resolve_arena_checks mgr_scale_ratio_checks mgr_scaled_viewport_checks
    mgr_scaled_texture_address_checks
    mgr_ot_key_checks mgr_lod_bias_checks mgr_options_choice_checks mgr_aa_choice_checks mgr_window_mode_checks mgr_keybind_text_checks mgr_pad_remap_checks mgr_frame_pace_checks mgr_options_confirm_checks mgr_aspect_checks mgr_display_scale_checks mgr_upscale_math_checks mgr_scaled_extent_checks mgr_bundle_paths_checks mgr_game_install_checks
    mgr_dlc_package_checks mgr_mods_checks mgr_modtools_checks mgr_uninstall_checks mgr_safe_files_checks mgr_save_backup_checks mgr_cursor_release_checks mgr_option_locks_checks mgr_rumble_checks mgr_menu_extras_checks mgr_fov_checks mgr_gyro_checks mgr_mash_checks mgr_subtitle_checks
    mgr_first_run_checks mgr_timing_checks mgr_picture_codec_checks mgr_pipeline_disk_format_checks
    mgr_texture_untile_checks
    mgr_fp_convert_checks)
if(MGR_GAME_VARIANT STREQUAL "v4")
  list(APPEND MGR_TEST_TARGETS mgr_native_math_checks mgr_native_memory_checks)
endif()
if(TARGET mgr_rational_shader_gpu_checks)
  list(APPEND MGR_TEST_TARGETS mgr_rational_shader_gpu_checks)
endif()
add_custom_target(mgr_tests DEPENDS ${MGR_TEST_TARGETS})
add_test(NAME resolve_arena COMMAND mgr_resolve_arena_checks)
add_test(NAME mods COMMAND mgr_mods_checks)
add_test(NAME modtools COMMAND mgr_modtools_checks)
add_test(NAME save_backup COMMAND mgr_save_backup_checks)
add_test(NAME cursor_release COMMAND mgr_cursor_release_checks)
add_test(NAME option_locks COMMAND mgr_option_locks_checks)
add_test(NAME rumble COMMAND mgr_rumble_checks)
add_test(NAME fov COMMAND mgr_fov_checks)
add_test(NAME gyro COMMAND mgr_gyro_checks)
add_test(NAME mash COMMAND mgr_mash_checks)
add_test(NAME subtitle COMMAND mgr_subtitle_checks)
add_test(NAME uninstall COMMAND mgr_uninstall_checks)
add_test(NAME safe_files COMMAND mgr_safe_files_checks)
add_test(NAME first_run COMMAND mgr_first_run_checks)
add_test(NAME scale_ratio COMMAND mgr_scale_ratio_checks)
add_test(NAME msaa_twin COMMAND mgr_msaa_twin_checks)
add_test(NAME scaled_viewport COMMAND mgr_scaled_viewport_checks)
add_test(NAME scaled_extent COMMAND mgr_scaled_extent_checks)
add_test(NAME scaled_texture_address COMMAND mgr_scaled_texture_address_checks)
if(TARGET mgr_rational_shader_gpu_checks)
  add_test(NAME rational_shader_gpu COMMAND mgr_rational_shader_gpu_checks)
  set_tests_properties(rational_shader_gpu PROPERTIES SKIP_RETURN_CODE 77)
endif()
add_test(NAME ot_key COMMAND mgr_ot_key_checks)
add_test(NAME lod_bias COMMAND mgr_lod_bias_checks)
add_test(NAME options_choice COMMAND mgr_options_choice_checks)
add_test(NAME aa_choice COMMAND mgr_aa_choice_checks)
add_test(NAME menu_extras COMMAND mgr_menu_extras_checks)
add_test(NAME window_mode COMMAND mgr_window_mode_checks)
add_test(NAME keybind_text COMMAND mgr_keybind_text_checks)
add_test(NAME pad_remap COMMAND mgr_pad_remap_checks)
add_test(NAME frame_pace COMMAND mgr_frame_pace_checks)
add_test(NAME options_confirm COMMAND mgr_options_confirm_checks)
add_test(NAME aspect COMMAND mgr_aspect_checks)
add_test(NAME display_scale COMMAND mgr_display_scale_checks)
add_test(NAME picture_codec COMMAND mgr_picture_codec_checks)
add_test(NAME upscale_math COMMAND mgr_upscale_math_checks)
add_test(NAME bundle_paths COMMAND mgr_bundle_paths_checks)
add_test(NAME game_install COMMAND mgr_game_install_checks)
add_test(NAME dlc_package COMMAND mgr_dlc_package_checks)
add_test(NAME pipeline_disk_format COMMAND mgr_pipeline_disk_format_checks)
add_test(NAME texture_untile COMMAND mgr_texture_untile_checks)
add_test(NAME fp_convert COMMAND mgr_fp_convert_checks)
foreach(_mode enabled disabled forced)
    add_test(NAME timing_${_mode} COMMAND mgr_timing_checks ${_mode})
endforeach()
add_test(NAME package_version COMMAND "${CMAKE_SOURCE_DIR}/tests/package_version_test.sh")
if(MGR_GAME_VARIANT STREQUAL "v4")
  add_test(NAME native_math COMMAND mgr_native_math_checks)
  add_test(NAME native_memory COMMAND mgr_native_memory_checks)
endif()
# The mod converter's Python tests; skipped when this Python has no pytest.
execute_process(COMMAND ${Python3_EXECUTABLE} -c "import pytest" RESULT_VARIABLE _mgr_pytest_missing
                OUTPUT_QUIET ERROR_QUIET)
if(_mgr_pytest_missing EQUAL 0)
  add_test(NAME mod_converter
           COMMAND ${Python3_EXECUTABLE} -m pytest "${CMAKE_SOURCE_DIR}/tools/mods/tests" -q -p no:cacheprovider)
  set_tests_properties(mod_converter PROPERTIES TIMEOUT 900)
else()
  message(STATUS "pytest not found for ${Python3_EXECUTABLE}: the mod_converter test is not registered")
endif()
