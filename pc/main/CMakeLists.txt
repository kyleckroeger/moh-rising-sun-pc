# The game executable: the decomp's game source as tools/game_src.py prepares it,
# the PC SDK, Aurora and the host entry point.

find_package(Python3 REQUIRED COMPONENTS Interpreter)

# Unsaved edits in build/gen/game stop `prepare`; build them as they are.
execute_process(COMMAND ${Python3_EXECUTABLE} "${PROJECT_SOURCE_DIR}/tools/game_src.py" prepare
  RESULT_VARIABLE _prepared ERROR_VARIABLE _why)
if (NOT _prepared EQUAL 0)
  if (NOT EXISTS "${PROJECT_SOURCE_DIR}/build/gen/game/src")
    message(FATAL_ERROR "tools/game_src.py prepare: ${_why}")
  endif ()
  message(WARNING "building build/gen/game as it is: ${_why}")
endif ()
execute_process(COMMAND ${Python3_EXECUTABLE} "${PROJECT_SOURCE_DIR}/tools/gen_sources.py" COMMAND_ERROR_IS_FATAL ANY)

set(PC_GEN "${PROJECT_SOURCE_DIR}/build/gen")
set(PC_GAME_DIR "${PC_GEN}/game")  # the prepared game source
set(DECOMP_DIR_REAL "${DECOMP_DIR}")
set(DECOMP_DIR "${PC_GAME_DIR}")  # the list's paths are under DECOMP_DIR
include("${PC_GEN}/decomp_sources.cmake")
set(DECOMP_DIR "${DECOMP_DIR_REAL}")

# Debug-style checks (32-bit pointers outside game memory) stay on in optimised builds.
option(PC_GAME_CHECKS "Check every pointer stored in a 32-bit field" ON)

# In the original's link order, which is also the order of the static constructors (game_constructors.cpp).
# game_functions.cpp and game_data.cpp have what the decomp keeps in assembly or its headers: built like the game's own files.
add_library(moh_game OBJECT ${DECOMP_SOURCES} game_functions.cpp game_data.cpp
  "${PROJECT_SOURCE_DIR}/pc/parity/parity_trace.cpp")
set_source_files_properties("${PROJECT_SOURCE_DIR}/pc/parity/parity_trace.cpp" PROPERTIES COMPILE_DEFINITIONS PC_NOT_GAME_STATE)
set_source_files_properties(${DECOMP_SOURCES} PROPERTIES LANGUAGE CXX)  # also some named .c
set_source_files_properties(${DECOMP_C_SOURCES} PROPERTIES LANGUAGE C)
# Those the original built with -ffast-math: tools/game_object.py orders their products as that did.
set_property(SOURCE ${DECOMP_FAST_MATH_SOURCES} APPEND PROPERTY COMPILE_DEFINITIONS PC_ORIGINAL_FAST_MATH)
# tools/game_object.py fuses products as the original's compiler did, and gives the objects' .bss, .data and .ctors
# sections of the port's own.
set_property(SOURCE ${DECOMP_SOURCES} ${DECOMP_C_SOURCES} game_functions.cpp game_data.cpp APPEND PROPERTY OBJECT_DEPENDS
  "${PROJECT_SOURCE_DIR}/tools/game_object.py")
foreach (_language IN ITEMS C CXX)
  set_property(TARGET moh_game PROPERTY ${_language}_COMPILER_LAUNCHER ${Python3_EXECUTABLE}
    "${PROJECT_SOURCE_DIR}/tools/game_object.py")
endforeach ()
# -ftrivial-auto-var-init=zero: local variables the game leaves unset start as zero. On the GameCube they held
# whatever the stack had, the same every run; here that can be halves of host addresses, which differ each run.
target_compile_options(moh_game PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${DECOMP_GAME_CXX_FLAGS}>"
  "$<$<COMPILE_LANGUAGE:C>:${DECOMP_GAME_C_FLAGS}>" ${DECOMP_GAME_FLAGS} -w
  "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-x c++>"
  "SHELL:-include \"${DECOMP_GAME_PRELUDE}\"" -ftrivial-auto-var-init=zero)
if (PC_GAME_CHECKS)
  target_compile_options(moh_game PRIVATE -UNDEBUG)
endif ()
target_include_directories(moh_game PRIVATE ${DECOMP_GAME_INCLUDES})
# The host's main() calls it.
set_source_files_properties("${PC_GAME_DIR}/src/game/Moh3.cpp" PROPERTIES COMPILE_DEFINITIONS main=pcGameMain)

add_executable(moh_rising_sun main.cpp options.cpp disc.cpp restart.cpp inplace_restart.cpp process_usage.cpp fingerprint.cpp fixed_stack.cpp parity.cpp frame_dump.cpp keyboard.cpp pad_devices.cpp pad_glyphs.cpp pad_play.cpp mouse.cpp menu_mouse.cpp pause_settings.cpp prompts.cpp keycaps.cpp game_keys.cpp kept_options.cpp movie_picture.cpp bindings.cpp settings.cpp widescreen.cpp wide_pass.cpp smooth_view.cpp object_blend.cpp skin_pose.cpp vertex_blend.cpp draw_tags.cpp blend_math.cpp
  motion_blur.cpp present_filter.cpp user_settings.cpp settings_overlay.cpp cheats.cpp first_start.cpp focus_pause.cpp window_state.cpp
  start_level.cpp journal.cpp old_banks.cpp crash.cpp log_file.cpp console.cpp disc_check.cpp vc_runtime.cpp audio_output.cpp wasapi_output.cpp audio_probe.cpp
  game_memory.cpp game_constructors.cpp original_data.cpp moh_rising_sun.rc)
set_source_files_properties(moh_rising_sun.rc PROPERTIES OBJECT_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/moh_rising_sun.manifest;${CMAKE_CURRENT_SOURCE_DIR}/common_controls.manifest;${CMAKE_CURRENT_SOURCE_DIR}/moh_rising_sun.ico;${CMAKE_CURRENT_SOURCE_DIR}/version.h")
# The commit the build is from (git_version.h, PC_GIT_HASH), checked at every build.
set(_git_version "${CMAKE_CURRENT_BINARY_DIR}/generated/git_version.h")
add_custom_target(pc_git_version BYPRODUCTS "${_git_version}"
  COMMAND "${CMAKE_COMMAND}" -DSOURCE=${PROJECT_SOURCE_DIR} -DOUT=${_git_version}
    -P "${CMAKE_CURRENT_SOURCE_DIR}/git_version.cmake"
  COMMENT "Noting the commit" VERBATIM)
add_dependencies(moh_rising_sun pc_git_version)
target_include_directories(moh_rising_sun PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(moh_rising_sun PRIVATE moh_game pc_sdk
  aurora::core aurora::os aurora::gx aurora::vi aurora::dvd aurora::card aurora::pad aurora::si aurora::mtx imgui dbghelp shell32 avrt bcrypt ole32 uuid version winhttp wintrust crypt32)  # nod comes with aurora::dvd

# The DLLs that need the Visual C++ runtime load when first used, not with the .exe, so that vc_runtime.cpp can check
# for the runtime first (and offer to install it) instead of Windows refusing to start the game. vc_runtime.cpp loads
# them right after the check, as Windows did before. tools/package.py checks that nothing else loads the runtime.
foreach (_dll IN ITEMS SDL3.dll webgpu_dawn.dll nod.dll)
  target_link_options(moh_rising_sun PRIVATE "-Wl,--delayload=${_dll}")
endforeach ()

# The .exe and the DLLs it needs, alone in a folder that runs from anywhere.
set(_dist "${PROJECT_BINARY_DIR}/moh-rising-sun")
# A Windows program, not a console one, so players get no console window; console.cpp writes to the terminal or pipe
# it was started from, if any.
set_target_properties(moh_rising_sun PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${_dist}" WIN32_EXECUTABLE TRUE)
include("${AURORA_DIR}/cmake/AuroraCopyRuntimeDLLs.cmake")
aurora_copy_runtime_dlls(moh_rising_sun)

# The debug info goes in moh_rising_sun.debug next to the .exe, which names it (.gnu_debuglink), so llvm-symbolizer
# still finds function names and source lines for crash backtraces. The .exe keeps its symbol table.
set(_objcopy "${LLVM_MINGW}/bin/llvm-objcopy")
add_custom_command(TARGET moh_rising_sun POST_BUILD
  COMMAND "${_objcopy}" --only-keep-debug "$<TARGET_FILE:moh_rising_sun>" "${_dist}/moh_rising_sun.debug"
  COMMAND "${_objcopy}" --strip-debug --add-gnu-debuglink=moh_rising_sun.debug "$<TARGET_FILE:moh_rising_sun>"
  WORKING_DIRECTORY "${_dist}"
  COMMENT "Moving moh_rising_sun.exe's debug info to moh_rising_sun.debug"
  VERBATIM)
# The pipelines the game draws with (tools/pipeline_seed.py), next to the .exe: Aurora merges them into the
# player's pipeline cache and compiles them all at start, so a new install doesn't compile them mid-game.
set(_seed "${PROJECT_SOURCE_DIR}/pc/aurora/initial_pipeline_cache.db")
add_custom_command(OUTPUT "${_dist}/initial_pipeline_cache.db"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_seed}" "${_dist}/initial_pipeline_cache.db"
  DEPENDS "${_seed}" COMMENT "Copying the initial pipeline cache" VERBATIM)
add_custom_target(initial_pipeline_cache ALL DEPENDS "${_dist}/initial_pipeline_cache.db")

# THIRD_PARTY_NOTICES.md and the license texts it names, in the release folder.
include(FetchContent)
set(_licenses
  "${AURORA_DIR}/LICENSE" Aurora.txt
  "${LLVM_MINGW}/LICENSE.TXT" LLVM.txt
  "${LLVM_MINGW}/x86_64-w64-mingw32/share/mingw32/COPYING.MinGW-w64-runtime.txt" mingw-w64-runtime.txt
  "${LLVM_MINGW}/x86_64-w64-mingw32/share/mingw32/COPYING.winpthreads.txt" winpthreads.txt)
foreach (_kept IN ITEMS Dawn Dawn-third-party DirectXShaderCompiler DirectXShaderCompiler-third-party dxil nod magic_enum mssg-mpeg2decode libogc fdlibm newlib-qsort)
  list(APPEND _licenses "${PROJECT_SOURCE_DIR}/pc/licenses/${_kept}.txt" ${_kept}.txt)
endforeach ()
foreach (_dep IN ITEMS sdl3_prebuilt:licenses/SDL3/LICENSE.txt:SDL3 abseil-cpp:LICENSE:abseil imgui:LICENSE.txt:imgui
    freetype:docs/FTL.TXT:FreeType-FTL fmt:LICENSE:fmt xxhash:LICENSE:xxHash zstd:LICENSE:zstd tracy:LICENSE:Tracy
    nlohmann_json:LICENSE.MIT:nlohmann_json png:LICENSE:libpng zlib:LICENSE.md:zlib-ng)
  string(REPLACE ":" ";" _dep "${_dep}")
  list(GET _dep 0 _name)
  list(GET _dep 1 _file)
  list(GET _dep 2 _as)
  FetchContent_GetProperties(${_name} SOURCE_DIR _source)
  list(APPEND _licenses "${_source}/${_file}" ${_as}.txt)
endforeach ()
set(_copies COMMAND "${CMAKE_COMMAND}" -E make_directory "${_dist}/licenses"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md" "${_dist}")
set(_outputs "${_dist}/THIRD_PARTY_NOTICES.md")
set(_inputs "${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md")
while (_licenses)
  list(POP_FRONT _licenses _from _as)
  if (NOT EXISTS "${_from}")
    message(FATAL_ERROR "license text not found: ${_from}")
  endif ()
  list(APPEND _copies COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_from}" "${_dist}/licenses/${_as}")
  list(APPEND _outputs "${_dist}/licenses/${_as}")
  list(APPEND _inputs "${_from}")
endwhile ()
add_custom_command(OUTPUT ${_outputs} ${_copies} DEPENDS ${_inputs} COMMENT "Copying third-party notices" VERBATIM)
add_custom_target(third_party_notices ALL DEPENDS ${_outputs})

# cmake --install build/windows --prefix FOLDER
install(DIRECTORY "${_dist}/" DESTINATION .)
