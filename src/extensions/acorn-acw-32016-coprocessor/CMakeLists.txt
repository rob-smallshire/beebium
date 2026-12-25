# Copyright 2026 Robert Smallshire <robert@smallshire.org.uk>
#
# This file is part of Beebium.
#
# Beebium is free software: you can redistribute it and/or modify it under the terms of the
# GNU General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version. Beebium is distributed in the hope that it will
# be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
# FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
# You should have received a copy of the GNU General Public License along with Beebium.
# If not, see <https://www.gnu.org/licenses/>.

# The Cambridge Workstation's 32016 board ("Large 32016 Second Processor"), a second plugin over the
# 32016 Co-Processor's shared code: the NS32016 core (beebium_ns32k), the Tube side, debugger and
# extension (beebium_ext_ns32016) and the header-only board interface and option table, all from
# ../acorn-32016-coprocessor. Only the board, its options and its extension are here
# (docs/discussion/acw-32016-board.md).

file(READ ${CMAKE_CURRENT_SOURCE_DIR}/manifest.json ACW32016_MANIFEST)
string(JSON ACW32016_VERSION GET "${ACW32016_MANIFEST}" version)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/manifest.json)

if(NOT TARGET beebium_ns32k)
    return()
endif()

# The board and its options: a static library the plugin and the board suite both link.
add_library(beebium_ext_acw32016_board STATIC AcwBoard.cpp AcwOptions.cpp)
target_include_directories(beebium_ext_acw32016_board PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../acorn-32016-coprocessor)
target_link_libraries(beebium_ext_acw32016_board PUBLIC beebium_ns32k)
target_compile_definitions(beebium_ext_acw32016_board PUBLIC ACW32016_VERSION="${ACW32016_VERSION}")
set_target_properties(beebium_ext_acw32016_board PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(BEEBIUM_BUILD_SERVICE AND TARGET beebium_ext_ns32016)
    add_library(beebium_ext_acw32016_plugin SHARED plugin_entry.cpp AcwExtension.cpp)
    target_link_libraries(beebium_ext_acw32016_plugin PRIVATE
        beebium_ext_ns32016 beebium_ext_acw32016_board beebium_extension_api)
    set_target_properties(beebium_ext_acw32016_plugin PROPERTIES
        PREFIX ""
        OUTPUT_NAME "acorn-acw-32016-coprocessor"
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN YES
    )
    beebium_finalize_plugin(TARGET beebium_ext_acw32016_plugin NAME acorn-acw-32016-coprocessor)
endif()

if(BEEBIUM_BUILD_TESTS)
    # The board suite: the decoder, the RAM banks, the links, the acknowledge cycles and the
    # options. Registered with ctest as acw32016_board.
    file(GLOB ACW32016_BOARD_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/board/*.cpp)
    add_executable(test_acw32016_board ${ACW32016_BOARD_TEST_SOURCES})
    target_link_libraries(test_acw32016_board PRIVATE beebium_ext_acw32016_board Catch2::Catch2WithMain)
    add_test(NAME acw32016_board COMMAND test_acw32016_board)

    # The in-process machine suite: the board behind the shared Tube side, on a bare Tube chip and
    # inside a real Model B+ booting Pandora. Registered with ctest as acw32016_machine.
    set(ACW32016_BUNDLED_PANDORA_FILEPATH ${CMAKE_CURRENT_SOURCE_DIR}/roms/acorn-pandora_2_00.rom)
    if(TARGET beebium_ext_ns32016)
        file(GLOB ACW32016_MACHINE_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/machine/*.cpp)
        add_executable(test_acw32016_machine ${ACW32016_MACHINE_TEST_SOURCES})
        target_link_libraries(test_acw32016_machine PRIVATE
            beebium_ext_ns32016 beebium_ext_acw32016_board Catch2::Catch2WithMain)
        target_compile_definitions(test_acw32016_machine PRIVATE
            BEEBIUM_ROM_DIR="${BEEBIUM_ROM_DIR}"
            ACW32016_BUNDLED_PANDORA_FILEPATH="${ACW32016_BUNDLED_PANDORA_FILEPATH}")
        add_test(NAME acw32016_machine COMMAND test_acw32016_machine)
    endif()

    # As the co-processor's suites: Windows has no RPATH, and MSVC /W4 reports the tests' integer
    # literals as narrowing.
    foreach(_acw_test test_acw32016_board test_acw32016_machine)
        if(TARGET ${_acw_test})
            if(WIN32)
                set_target_properties(${_acw_test} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
            endif()
            if(MSVC)
                target_compile_options(${_acw_test} PRIVATE /wd4244 /wd4267 /wd4805 /wd4310)
            endif()
        endif()
    endforeach()
endif()
