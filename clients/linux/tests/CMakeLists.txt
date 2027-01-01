# Linux client tests: Catch2, as in the rest of the repository.
#
# Everything here runs headless. Tests that need Qt GUI types run under the
# offscreen platform plugin, set per test so a developer's display is never
# touched: ctest --test-dir <build> --output-on-failure

include(FetchContent)
FetchContent_Declare(
    Catch2
    URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.5.0.tar.gz
    URL_HASH SHA256=f6d4f8d78a9b59ec72a81d49f58d18eb317372ac07f8d9432710a079e69fd66a
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(Catch2)
list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(Catch)

# A Catch2 main that creates a QApplication first, for tests of widgets.
add_library(beebium_linux_qt_test_main STATIC support/QtTestMain.cpp)
target_link_libraries(beebium_linux_qt_test_main PUBLIC Qt6::Widgets Catch2::Catch2)

# beebium_linux_add_test(<name> [QT] SOURCES ... LIBRARIES ...)
#   QT: link the QApplication main instead of Catch2's own.
function(beebium_linux_add_test name)
    cmake_parse_arguments(ARG "QT" "" "SOURCES;LIBRARIES" ${ARGN})
    add_executable(${name} ${ARG_SOURCES})
    if(ARG_QT)
        target_link_libraries(${name} PRIVATE beebium_linux_qt_test_main)
    else()
        target_link_libraries(${name} PRIVATE Catch2::Catch2WithMain)
    endif()
    target_link_libraries(${name} PRIVATE ${ARG_LIBRARIES})
    target_compile_definitions(${name} PRIVATE
        BEEBIUM_KEYBOARD_CORPUS_DIRPATH="${BEEBIUM_KEYBOARD_CORPUS_DIRPATH}"
        BEEBIUM_PRESET_FIXTURES_DIRPATH="${BEEBIUM_PRESET_FIXTURES_DIRPATH}"
        BEEBIUM_PRESET_SCHEMA_FIXTURES_DIRPATH="${BEEBIUM_PRESET_SCHEMA_FIXTURES_DIRPATH}"
        BEEBIUM_LINUX_FIXTURES_DIRPATH="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support)
    # A case that SKIPs is scored as skipped, by Catch2's own summary line
    # for it. Not by exit code: Catch2 exits with the number of failed
    # assertions, so a SKIP's exit code 4 is also four failures. The line
    # is matched at the start, after the rule of = that Catch2 draws above
    # it ('.?.' is the line end, LF or CRLF), so a test's own messages,
    # which Catch2 indents, cannot match; and whole, so "1 skipped" is all
    # there is. The root suite's line is the same.
    catch_discover_tests(${name}
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                   SKIP_REGULAR_EXPRESSION "=.?.test cases: 1 [|] 1 skipped.")
endfunction()

beebium_linux_add_test(test_application_info
    SOURCES test_application_info.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_keyboard_classes
    SOURCES test_keyboard_classes.cpp
    LIBRARIES beebium_linux_keyboard)

beebium_linux_add_test(test_application_icon QT
    SOURCES test_application_icon.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_main_window QT
    SOURCES test_main_window.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_preset_document
    SOURCES test_preset_document.cpp
    LIBRARIES beebium_linux_preset)

beebium_linux_add_test(test_machine_draft
    SOURCES test_machine_draft.cpp
    LIBRARIES beebium_linux_preset)

beebium_linux_add_test(test_preset_resolution
    SOURCES test_preset_resolution.cpp
    LIBRARIES beebium_linux_preset)

beebium_linux_add_test(test_preset_schema
    SOURCES test_preset_schema.cpp
    LIBRARIES beebium_linux_preset)

beebium_linux_add_test(test_structured_item
    SOURCES test_structured_item.cpp
    LIBRARIES beebium_linux_preset)

beebium_linux_add_test(test_nvram_schema
    SOURCES test_nvram_schema.cpp
    LIBRARIES beebium_linux_preset)

beebium_linux_add_test(test_startup_links
    SOURCES test_startup_links.cpp
    LIBRARIES beebium_linux_preset)

beebium_linux_add_test(test_sideways_draft
    SOURCES test_sideways_draft.cpp
    LIBRARIES beebium_linux_preset)

beebium_linux_add_test(test_extensions_draft
    SOURCES test_extensions_draft.cpp
    LIBRARIES beebium_linux_preset)

beebium_linux_add_test(test_hard_discs_draft
    SOURCES test_hard_discs_draft.cpp
    LIBRARIES beebium_linux_preset)

beebium_linux_add_test(test_econet_station
    SOURCES test_econet_station.cpp
    LIBRARIES beebium_linux_preset)

beebium_linux_add_test(test_parameter_form
    SOURCES test_parameter_form.cpp
    LIBRARIES beebium_linux_preset beebium_linux_connection)

beebium_linux_add_test(test_preset_resolver QT
    SOURCES test_preset_resolver.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_parameter_form_widget QT
    SOURCES test_parameter_form_widget.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_new_machine_dialog QT
    SOURCES test_new_machine_dialog.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_configuration_sections QT
    SOURCES test_configuration_sections.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_configuration_nvram QT
    SOURCES test_configuration_nvram.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_configuration_cartridges QT
    SOURCES test_configuration_cartridges.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_compatibility
    SOURCES test_compatibility.cpp
    LIBRARIES beebium_linux_connection)

beebium_linux_add_test(test_frame_mailbox
    SOURCES test_frame_mailbox.cpp
    LIBRARIES beebium_linux_connection)

beebium_linux_add_test(test_frame_decode
    SOURCES test_frame_decode.cpp
    LIBRARIES beebium_linux_connection)

beebium_linux_add_test(test_natural_order
    SOURCES test_natural_order.cpp
    LIBRARIES beebium_linux_text)

beebium_linux_add_test(test_picture_geometry
    SOURCES test_picture_geometry.cpp
    LIBRARIES beebium_linux_connection)

beebium_linux_add_test(test_screen_reading
    SOURCES test_screen_reading.cpp
    LIBRARIES beebium_linux_connection)

beebium_linux_add_test(test_screen_selection
    SOURCES test_screen_selection.cpp
    LIBRARIES beebium_linux_connection)

beebium_linux_add_test(test_sideways_topology
    SOURCES test_sideways_topology.cpp
    LIBRARIES beebium_linux_connection)

beebium_linux_add_test(test_extension_dispatch
    SOURCES test_extension_dispatch.cpp
    LIBRARIES beebium_linux_connection)

beebium_linux_add_test(test_peripheral_tree
    SOURCES test_peripheral_tree.cpp
    LIBRARIES beebium_linux_connection)

beebium_linux_add_test(test_econet_presentation
    SOURCES test_econet_presentation.cpp
    LIBRARIES beebium_linux_connection)

beebium_linux_add_test(test_video_stream
    SOURCES test_video_stream.cpp
    LIBRARIES beebium_linux_connection)

beebium_linux_add_test(test_audio_stream QT
    SOURCES test_audio_stream.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_handshake
    SOURCES test_handshake.cpp
    LIBRARIES beebium_linux_connection)

beebium_linux_add_test(test_metrics
    SOURCES test_metrics.cpp
    LIBRARIES beebium_linux_metrics)

beebium_linux_add_test(test_display_uniforms
    SOURCES test_display_uniforms.cpp
    LIBRARIES beebium_linux_display)

beebium_linux_add_test(test_frame_upload
    SOURCES test_frame_upload.cpp
    LIBRARIES beebium_linux_display)

beebium_linux_add_test(test_picture_mapping
    SOURCES test_picture_mapping.cpp
    LIBRARIES beebium_linux_display)

beebium_linux_add_test(test_evdev_codes
    SOURCES test_evdev_codes.cpp
    LIBRARIES beebium_linux_keyboard)

beebium_linux_add_test(test_key_resolver
    SOURCES test_key_resolver.cpp
    LIBRARIES beebium_linux_keyboard)

beebium_linux_add_test(test_held_keys
    SOURCES test_held_keys.cpp
    LIBRARIES beebium_linux_keyboard)

beebium_linux_add_test(test_key_sender
    SOURCES test_key_sender.cpp
    LIBRARIES beebium_linux_connection)

beebium_linux_add_test(test_keyboard_input QT
    SOURCES test_keyboard_input.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_shortcut_inhibition
    SOURCES test_shortcut_inhibition.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_mapping_file
    SOURCES test_mapping_file.cpp
    LIBRARIES beebium_linux_keyboard)

beebium_linux_add_test(test_mapping_corpus
    SOURCES test_mapping_corpus.cpp
    LIBRARIES beebium_linux_keyboard)

beebium_linux_add_test(test_caps_lock_sync QT
    SOURCES test_caps_lock_sync.cpp
    LIBRARIES beebium_linux_app)
if(XKBCOMMON_FOUND)
    target_link_libraries(test_caps_lock_sync PRIVATE PkgConfig::XKBCOMMON)
endif()

beebium_linux_add_test(test_presentation QT
    SOURCES test_presentation.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_host_pointer
    SOURCES test_host_pointer.cpp
    LIBRARIES beebium_linux_app)
target_compile_definitions(test_host_pointer PRIVATE
    BEEBIUM_LINUX_TESTS_DIRPATH="${CMAKE_CURRENT_SOURCE_DIR}")

beebium_linux_add_test(test_pointer_client
    SOURCES test_pointer_client.cpp
    LIBRARIES beebium_linux_connection)

beebium_linux_add_test(test_pointer_controller
    SOURCES test_pointer_controller.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_pointer_window QT
    SOURCES test_pointer_window.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_immersive_window QT
    SOURCES test_immersive_window.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_audio
    SOURCES test_audio.cpp
    LIBRARIES beebium_linux_audio)

beebium_linux_add_test(test_sidebar QT
    SOURCES test_sidebar.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_indicators QT
    SOURCES test_indicators.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_storage QT
    SOURCES test_storage.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_cassette QT
    SOURCES test_cassette.cpp
    LIBRARIES beebium_linux_app)

# New Blank Tape, Record and SAVE against a real beebium-model-b. The server
# is BEEBIUM_TEST_SERVER_FILEPATH from the environment when set, else this
# cache entry, by default the repository's own build tree; the cases skip
# when there is none.
set(BEEBIUM_TEST_SERVER_FILEPATH "${BEEBIUM_REPO_DIRPATH}/build/src/server/beebium-model-b"
    CACHE FILEPATH "The beebium-model-b the real-server tests run")
beebium_linux_add_test(test_cassette_recording QT
    SOURCES test_cassette_recording.cpp
    LIBRARIES beebium_linux_app)
target_compile_definitions(test_cassette_recording PRIVATE
    BEEBIUM_TEST_SERVER_FILEPATH="${BEEBIUM_TEST_SERVER_FILEPATH}")

# The Memory mode's OS section on the beebium-master-128 beside that server.
beebium_linux_add_test(test_memory_os_rom QT
    SOURCES test_memory_os_rom.cpp
    LIBRARIES beebium_linux_app)
target_compile_definitions(test_memory_os_rom PRIVATE
    BEEBIUM_TEST_SERVER_FILEPATH="${BEEBIUM_TEST_SERVER_FILEPATH}")

# The presets catalogue's search over that server's listing.
beebium_linux_add_test(test_preset_search QT
    SOURCES test_preset_search.cpp
    LIBRARIES beebium_linux_app)
target_compile_definitions(test_preset_search PRIVATE
    BEEBIUM_TEST_SERVER_FILEPATH="${BEEBIUM_TEST_SERVER_FILEPATH}")

# A draft's MOS ROM launched on the beebium-master-128 beside that server.
beebium_linux_add_test(test_mos_launch QT
    SOURCES test_mos_launch.cpp
    LIBRARIES beebium_linux_app)
target_compile_definitions(test_mos_launch PRIVATE
    BEEBIUM_TEST_SERVER_FILEPATH="${BEEBIUM_TEST_SERVER_FILEPATH}")

beebium_linux_add_test(test_cartridge_launch QT
    SOURCES test_cartridge_launch.cpp
    LIBRARIES beebium_linux_app)
target_compile_definitions(test_cartridge_launch PRIVATE
    BEEBIUM_TEST_SERVER_FILEPATH="${BEEBIUM_TEST_SERVER_FILEPATH}")

# Against a real server with an AMX Mouse, gated on BEEBIUM_POINTER_INTEGRATION.
beebium_linux_add_test(test_pointer_server QT
    SOURCES test_pointer_server.cpp
    LIBRARIES beebium_linux_app)
target_compile_definitions(test_pointer_server PRIVATE
    BEEBIUM_TEST_SERVER_FILEPATH="${BEEBIUM_TEST_SERVER_FILEPATH}"
    BEEBIUM_ROMS_DIRPATH="${BEEBIUM_REPO_DIRPATH}/roms")

# The disc library against the beebium-model-b-plus-128k beside that server,
# gated further on BEEBIUM_LIBRARY_INTEGRATION, since it spawns a server.
beebium_linux_add_test(test_library_launch QT
    SOURCES test_library_launch.cpp
    LIBRARIES beebium_linux_app)
target_compile_definitions(test_library_launch PRIVATE
    BEEBIUM_TEST_SERVER_FILEPATH="${BEEBIUM_TEST_SERVER_FILEPATH}")

# The library ROM pickers against the servers beside that one, through the
# CLI only, gated as the disc library's check is.
beebium_linux_add_test(test_rom_library_launch QT
    SOURCES test_rom_library_launch.cpp
    LIBRARIES beebium_linux_app)
target_compile_definitions(test_rom_library_launch PRIVATE
    BEEBIUM_TEST_SERVER_FILEPATH="${BEEBIUM_TEST_SERVER_FILEPATH}")

beebium_linux_add_test(test_tones QT
    SOURCES test_tones.cpp
    LIBRARIES beebium_linux_app)

# Pictures of the client's screens in a desktop theme, for review (#324):
# against the real servers beside that one, gated on BEEBIUM_CAPTURE_DIRPATH.
beebium_linux_add_test(test_theme_captures QT
    SOURCES test_theme_captures.cpp
    LIBRARIES beebium_linux_app)
target_compile_definitions(test_theme_captures PRIVATE
    BEEBIUM_TEST_SERVER_FILEPATH="${BEEBIUM_TEST_SERVER_FILEPATH}")

beebium_linux_add_test(test_dialog_locations QT
    SOURCES test_dialog_locations.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_live_level
    SOURCES test_live_level.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_live_starve
    SOURCES test_live_starve.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_typing QT
    SOURCES test_typing.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_keyboard_mode QT
    SOURCES test_keyboard_mode.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_machine_distinction
    SOURCES test_machine_distinction.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_shortcuts QT
    SOURCES test_shortcuts.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_host_desktop QT
    SOURCES test_host_desktop.cpp
    LIBRARIES beebium_linux_app)

# Against the server's own key table, the whole catalogue a machine offers:
# a standalone file of the core, with no dependency beyond the standard library.
beebium_linux_add_test(test_shortcut_consistency QT
    SOURCES test_shortcut_consistency.cpp
            ${BEEBIUM_REPO_DIRPATH}/src/core/src/KeyboardMapping.cpp
    LIBRARIES beebium_linux_app)
target_include_directories(test_shortcut_consistency PRIVATE
    ${BEEBIUM_REPO_DIRPATH}/src/core/include)

beebium_linux_add_test(test_window_shortcuts QT
    SOURCES test_window_shortcuts.cpp
    LIBRARIES beebium_linux_app Qt6::GuiPrivate)

beebium_linux_add_test(test_sidebar_focus QT
    SOURCES test_sidebar_focus.cpp
    LIBRARIES beebium_linux_app Qt6::GuiPrivate)

beebium_linux_add_test(test_reference_keys QT
    SOURCES test_reference_keys.cpp
    LIBRARIES beebium_linux_app Qt6::GuiPrivate)

beebium_linux_add_test(test_mapping_switch QT
    SOURCES test_mapping_switch.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_graphics_api
    SOURCES test_graphics_api.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_liveness
    SOURCES test_liveness.cpp
    LIBRARIES beebium_linux_connection)

beebium_linux_add_test(test_machine_session QT
    SOURCES test_machine_session.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_error_presentation QT
    SOURCES test_error_presentation.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_reconnect_policy
    SOURCES test_reconnect_policy.cpp
    LIBRARIES beebium_linux_connection)

beebium_linux_add_test(test_connection_recovery QT
    SOURCES test_connection_recovery.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_endpoint
    SOURCES test_endpoint.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_client_settings QT
    SOURCES test_client_settings.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_user_directories QT
    SOURCES test_user_directories.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_file_reveal QT
    SOURCES test_file_reveal.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_settings_dialog QT
    SOURCES test_settings_dialog.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_discovered_machines QT
    SOURCES test_discovered_machines.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_home_window QT
    SOURCES test_home_window.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_card_grid QT
    SOURCES test_card_grid.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_connecting QT
    SOURCES test_connecting.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_servers QT
    SOURCES test_servers.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_preset_library QT
    SOURCES test_preset_library.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_machines_page QT
    SOURCES test_machines_page.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_machine_control QT
    SOURCES test_machine_control.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_session_speed QT
    SOURCES test_session_speed.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_selection_coordinator
    SOURCES test_selection_coordinator.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_selection_input QT
    SOURCES test_selection_input.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_selection_overlay QT
    SOURCES test_selection_overlay.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_selection_window QT
    SOURCES test_selection_window.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_session_screen_text QT
    SOURCES test_session_screen_text.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_session_sideways QT
    SOURCES test_session_sideways.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_speed_scale QT
    SOURCES test_speed_scale.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_processor_mode QT
    SOURCES test_processor_mode.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_video_mode QT
    SOURCES test_video_mode.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_memory_mode QT
    SOURCES test_memory_mode.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_extension_views QT
    SOURCES test_extension_views.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_peripherals_mode QT
    SOURCES test_peripherals_mode.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_network_mode QT
    SOURCES test_network_mode.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_picture_drop QT
    SOURCES test_picture_drop.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_window_geometry
    SOURCES test_window_geometry.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_run_hold QT
    SOURCES test_run_hold.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_new_machine QT
    SOURCES test_new_machine.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_close_decision QT
    SOURCES test_close_decision.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_machine_move QT
    SOURCES test_machine_move.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_keyboard_focus QT
    SOURCES test_keyboard_focus.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_launch_requests QT
    SOURCES test_launch_requests.cpp
    LIBRARIES beebium_linux_app)

beebium_linux_add_test(test_close_sequence QT
    SOURCES test_close_sequence.cpp
    LIBRARIES beebium_linux_app)
