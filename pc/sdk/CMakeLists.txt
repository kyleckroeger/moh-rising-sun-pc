# The parts of the GameCube SDK that Aurora doesn't provide (pc/sdk_surface.tsv
# lists them), built against Aurora's SDK headers, as the game is.
add_library(pc_sdk STATIC
  os/scheduler.cpp
  os/host_wait.cpp
  os/mutex.cpp
  os/message.cpp
  os/alarm.cpp
  os/lockstep.cpp
  os/host_timers.cpp
  vi/vi.cpp
  dvd/dvd.cpp
  os/system.cpp
  ar/ar.cpp
  ax/ax.cpp
  ax/mixer.cpp
  gba/gba.cpp
  si/si.cpp
  card/card.cpp
  os/game_types.cpp
  gx/gx.cpp
  gx/gx_data.cpp
  gx/skin.cpp
  os/script_ptr.cpp
)
# The game's C library's maths (pc/newlib_math.h), from the decomp's copy of Newlib, built as the original's was: as
# C++, with a*b+c rounded once.
file(GLOB NEWLIB_MATH CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/extern/decomp/src/newlib/libm/math/*.c"
  "${PROJECT_SOURCE_DIR}/extern/decomp/src/newlib/libm/common/*.c")
add_library(pc_newlib_math OBJECT ${NEWLIB_MATH})
set_source_files_properties(${NEWLIB_MATH} PROPERTIES LANGUAGE CXX)
target_include_directories(pc_newlib_math PRIVATE newlib/include include
  "${PROJECT_SOURCE_DIR}/extern/decomp/src/newlib/libm/common")
target_compile_options(pc_newlib_math PRIVATE -x c++ -O2 -mfma -ffp-contract=fast -fno-builtin -fno-strict-aliasing
  -fwrapv -w)
target_sources(pc_sdk PRIVATE $<TARGET_OBJECTS:pc_newlib_math>)
# Its qsort and bsearch too: they decide the order of equal elements, which Windows' put differently. As C, and renamed;
# game_prelude.h gives them to the game.
add_library(pc_newlib_sort OBJECT "${PROJECT_SOURCE_DIR}/extern/decomp/src/newlib/stdlib/qsort.c"
  "${PROJECT_SOURCE_DIR}/extern/decomp/src/newlib/stdlib/bsearch.c")
target_include_directories(pc_newlib_sort PRIVATE "${PROJECT_SOURCE_DIR}/extern/decomp/include/newlib")
target_compile_definitions(pc_newlib_sort PRIVATE qsort=pcGameQSort bsearch=pcGameBSearch)
target_compile_options(pc_newlib_sort PRIVATE -std=gnu17 -O2 -fno-builtin -fno-strict-aliasing -fwrapv -w)
target_sources(pc_sdk PRIVATE $<TARGET_OBJECTS:pc_newlib_sort>)
target_include_directories(pc_sdk PUBLIC include "${AURORA_DIR}/include")
target_compile_definitions(pc_sdk PUBLIC TARGET_PC)
target_compile_options(pc_sdk PRIVATE -Wall -Wextra)
target_link_libraries(pc_sdk PUBLIC winmm)

if (PC_BUILD_TESTS)
  add_executable(pc_sdk_tests tests/main.cpp tests/os_tests.cpp tests/vi_tests.cpp tests/dvd_tests.cpp
    tests/system_tests.cpp tests/card_tests.cpp tests/game_types_tests.cpp tests/ax_tests.cpp tests/gfx_tests.cpp
    tests/lockstep_tests.cpp tests/fake_dvd.cpp tests/fake_card.cpp tests/fake_game_heap.cpp tests/fake_aram.cpp
    tests/blend_tests.cpp ../main/blend_math.cpp tests/old_banks_tests.cpp ../main/old_banks.cpp tests/usage_tests.cpp ../main/process_usage.cpp tests/newlib_math_tests.cpp)
  target_link_libraries(pc_sdk_tests PRIVATE pc_sdk)
  target_compile_options(pc_sdk_tests PRIVATE -UNDEBUG)  # the 32-bit pointer checks
  set(PC_SDK_TESTS
    old_banks.the_latest_stay_and_the_oldest_goes old_banks.one_that_is_still_here_comes_back
    old_banks.a_header_never_lands_on_a_kept_one old_banks.no_room_drops_the_oldest
    old_banks.only_the_bank_of_the_mask_is_found old_banks.a_parity_run_keeps_none
    os.resume_higher_priority_preempts os.resume_lower_priority_waits os.yield_round_robin
    os.suspend_counts os.self_suspend os.thread_return_terminates os.cancel_waiting_thread
    os.exit_thread_ends_it_mid_call os.raising_a_priority_preempts
    os.current_thread os.mutex_priority_inheritance os.mutex_recursive os.message_queue
    os.interrupts_deferred_while_disabled os.handler_runs_with_interrupts_disabled
    os.interrupt_wakes_idle_thread os.interrupt_preempts_at_safe_point
    os.host_wait_lets_others_run os.host_wait_refused
    os.alarm_wakes_thread os.periodic_alarm os.cancelled_alarm_never_fires os.alarms_fire_in_order
    os.game_objects_untouched os.wait_for_interrupt_keeps_cpu os.idle_lets_woken_thread_run
    vi.wait_for_retrace_paces_at_ntsc_rate vi.callbacks_run_as_interrupts_in_order
    vi.frame_hook_gets_every_frame vi.retraces_merge_while_interrupts_off vi.screen_swap_loop
    vi.slow_frames_count_every_retrace
    dvd.callback_runs_as_interrupt dvd.finished_read_hidden_until_callback dvd.polling_without_callback
    dvd.cancel_queued_read dvd.callback_issues_next_read
    dvd.finished_read_still_under_way_until_callback dvd.check_finds_bytes_changed_before_the_callback
    sys.sound_mode sys.aram_base sys.aram_request_completes_as_an_interrupt si.sampling_follows_each_retrace
    card.init_takes_codes_from_disc card.a_change_marks_the_card_busy_for_a_while
    ax.aux_callback_every_5_ms ax.late_frames_are_made_up ax.quit_and_init_again ax.voices_end
    ax.plays_pcm_at_its_volume ax.resamples_linearly ax.plays_adpcm ax.adpcm_loops_with_its_context
    ax.ramps_volume ax.effect_send_returns_two_frames_late ax.cut_off_voice_fades_on_the_effect_buses
    ax.surround_folds_into_the_next_frame ax.pro_logic_2_has_four_effect_buses ax.device_paces_the_frames
    ax.late_frames_come_at_one_safe_point
    ax.looping_voice_goes_round ax.higher_priority_takes_the_oldest_voice
    ptr32.layout_matches_the_file ptr32.round_trip_and_null ptr32.relocates_a_loaded_file
    be.fields_keep_the_file_bytes
    script_ptr.round_trips stable_addr.game_globals_count_from_their_sections
    lockstep.retraces_come_at_exact_game_times_and_fast lockstep.time_stands_still_while_game_code_runs
    lockstep.a_loop_that_never_waits_still_sees_time_move
    lockstep.alarms_and_retraces_interleave_by_game_time lockstep.sound_frames_every_160_ai_samples_of_game_time
    lockstep.uneven_host_work_changes_nothing dvd.lockstep_read_is_done_on_return
    gfx.mesh_list_sizes_come_from_its_indices gfx.mesh_list_with_8_bit_indices gfx.skin_matrices_blend_bones gfx.objects_stay_where_they_are
    gfx.textures_are_put_back
    blend.decompose_gives_back_translation_rotation_and_scale blend.decompose_takes_a_mirror_on_the_first_axis
    blend.decompose_refuses_shear_and_degenerate_matrices blend.slerp_halfway_and_the_short_way_round
    blend.alpha_0_and_1_give_back_the_two_matrices blend.alpha_comes_from_time_and_stays_between_0_and_1
    blend.inverse_transpose blend.normals_follow_as_the_inverse_transpose
    blend.compose_with_normal_matches_compose_and_blended_normal blend.limits_reject_long_moves_and_turns
    blend.eye_change_moves_the_frame_befores_eye_space_into_this_ones
    newlib.matches_the_original_machine_code newlib.sort_leaves_ties_as_the_original_does
    blend.half_angle_cosine_is_the_cosine_of_half_the_turn_either_sign
    blend.quaternion_product_is_the_rotations_one_after_the_other blend.moved_parts_match_the_moved_matrix_taken_apart
    blend.polar_takes_the_turn_out_of_a_sum_of_rotations
    blend.a_screw_keeps_what_swings_round_a_point_at_its_distance
    blend.bones_stay_joined_and_keep_their_length
    blend.eye_change_is_right_for_a_view_that_something_carrying_the_camera_has_shrunk
    usage.others_heaps_may_change_and_go_meanwhile usage.counts_what_malloc_and_new_hold)
  foreach (name IN LISTS PC_SDK_TESTS)
    add_test(NAME ${name} COMMAND pc_sdk_tests ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 10)
  endforeach ()
  # Misuse that aborts with a message, as the SDK's asserts would.
  set(PC_SDK_ABORT_TESTS
    "os.foreign_call_aborts|isn't running game code"
    "os.wait_for_interrupt_disabled_aborts|interrupts disabled"
    "sys.font_aborts|boot ROM font"
    "sys.reset_runs_the_hook|reset hook ran"
    "ptr32.outside_game_memory_aborts|outside game memory"
    "script_ptr.low_host_memory_aborts|some memory is at")
  set(abort_names "")
  foreach (entry IN LISTS PC_SDK_ABORT_TESTS)
    string(REPLACE "|" ";" parts "${entry}")
    list(GET parts 0 name)
    list(GET parts 1 message)
    list(APPEND abort_names ${name})
    add_test(NAME ${name}
      COMMAND ${CMAKE_COMMAND} -DBIN=$<TARGET_FILE:pc_sdk_tests> -DTEST=${name} "-DMESSAGE=${message}"
              -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/expect_abort.cmake")
    set_tests_properties(${name} PROPERTIES TIMEOUT 10)
  endforeach ()
  # Every test the binary knows is registered above.
  add_test(NAME all_registered
    COMMAND ${CMAKE_COMMAND} -DBIN=$<TARGET_FILE:pc_sdk_tests> "-DEXPECTED=${PC_SDK_TESTS};${abort_names}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_registered.cmake")
  # The C++ replacements of the game's paired-single matrix code, once its source is generated
  # (tools/game_src.py prepare, tools/gen_sources.py).
  set(_gen "${PROJECT_SOURCE_DIR}/build/gen")
  if (EXISTS "${_gen}/game/src/game/matrix_ps.cpp" AND EXISTS "${_gen}/decomp_sources.cmake")
    function (add_matrix_tests)
      include("${_gen}/decomp_sources.cmake")
      add_executable(pc_matrix_tests tests/matrix_tests.cpp "${_gen}/game/src/game/matrix_ps.cpp"
        "${_gen}/game/src/game/matrix.cpp" "${_gen}/game/src/game/trig.cpp" "${AURORA_DIR}/lib/dolphin/mtx/mtx.c"
        "${AURORA_DIR}/lib/dolphin/mtx/vec.c")
      target_compile_options(pc_matrix_tests PRIVATE
        "$<$<COMPILE_LANGUAGE:CXX>:SHELL:${DECOMP_GAME_CXX_STD} -w -include \"${DECOMP_GAME_PRELUDE}\">")
      foreach (flag IN LISTS DECOMP_GAME_FLAGS)
        target_compile_options(pc_matrix_tests PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${flag}>")
      endforeach ()
      target_include_directories(pc_matrix_tests PRIVATE "${PROJECT_SOURCE_DIR}/pc/sdk/include"
        "${AURORA_DIR}/include" "${_gen}/game/include" "${DECOMP_DIR}/include")
      target_link_libraries(pc_matrix_tests PRIVATE pc_sdk)
      add_test(NAME gfx.matrix_replacements COMMAND pc_matrix_tests)
    endfunction ()
    add_matrix_tests()
  endif ()
endif ()
