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
add_library(moh_game OBJECT ${DECOMP_SOURCES} game_functions.cpp game_data.cpp)
set_source_files_properties(${DECOMP_SOURCES} PROPERTIES LANGUAGE CXX)  # also some named .c
set_source_files_properties(${DECOMP_C_SOURCES} PROPERTIES LANGUAGE C)
# tools/game_object.py gives the objects' .bss, .data and .ctors sections of the port's own.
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

add_executable(moh_rising_sun main.cpp options.cpp disc.cpp restart.cpp frame_dump.cpp keyboard.cpp mouse.cpp menu_mouse.cpp prompts.cpp keycaps.cpp bindings.cpp settings.cpp widescreen.cpp wide_pass.cpp smooth_view.cpp object_blend.cpp vertex_blend.cpp draw_tags.cpp blend_math.cpp
  motion_blur.cpp present_filter.cpp user_settings.cpp settings_overlay.cpp cheats.cpp first_start.cpp focus_pause.cpp window_state.cpp
  start_level.cpp crash.cpp log_file.cpp console.cpp disc_check.cpp audio_output.cpp
  game_memory.cpp game_constructors.cpp original_data.cpp moh_rising_sun.rc)
set_source_files_properties(moh_rising_sun.rc PROPERTIES OBJECT_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/moh_rising_sun.manifest;${CMAKE_CURRENT_SOURCE_DIR}/moh_rising_sun.ico;${CMAKE_CURRENT_SOURCE_DIR}/version.h")
# The commit the build is from (git_version.h, PC_GIT_HASH), checked at every build.
set(_git_version "${CMAKE_CURRENT_BINARY_DIR}/generated/git_version.h")
add_custom_target(pc_git_version BYPRODUCTS "${_git_version}"
  COMMAND "${CMAKE_COMMAND}" -DSOURCE=${PROJECT_SOURCE_DIR} -DOUT=${_git_version}
    -P "${CMAKE_CURRENT_SOURCE_DIR}/git_version.cmake"
  COMMENT "Noting the commit" VERBATIM)
add_dependencies(moh_rising_sun pc_git_version)
target_include_directories(moh_rising_sun PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(moh_rising_sun PRIVATE moh_game pc_sdk
  aurora::core aurora::os aurora::gx aurora::vi aurora::dvd aurora::card aurora::pad aurora::si aurora::mtx imgui dbghelp shell32 bcrypt ole32 uuid)  # nod comes with aurora::dvd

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
# cmake --install build/windows --prefix FOLDER
install(DIRECTORY "${_dist}/" DESTINATION .)
