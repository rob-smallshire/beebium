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

# The Acorn 32016 Co-Processor plugin, built inside Beebium's tree, after the AES pattern (the
# coprocessor-extension guide, section 7). Two directories are partitioned between two developers:
# ns32k/ holds the chips (the core developer's, landing from phase 2 on); everything else -- the
# board, the options, the beebium/ Tube side, the manifest and these build rules -- is here. The
# board library and its suite build now; the core library, the shared plugin and the preset light
# up automatically as their sources arrive.

# The version, held in manifest.json alone so that it has one home; Beebium reads only the manifest
# keys it knows.
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/manifest.json NS32016_MANIFEST)
string(JSON NS32016_VERSION GET "${NS32016_MANIFEST}" version)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/manifest.json)

# The NS32016 core (ns32k/): the chips, with no Beebium dependency. The core developer owns this
# subdirectory and its CMakeLists, which defines the static library beebium_ns32k; the board and the
# plugin link it. It lands from phase 2 on, so build it only once the subdirectory exists, keeping
# this tree buildable in the meantime.
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/ns32k/CMakeLists.txt)
    add_subdirectory(ns32k)
endif()

# The co-processor board's own code (address decoding, the boot latch, the memory map, the options):
# a static library the plugin and the board suite both link. It builds on the board interface and
# the option table both boards share (Ns32016Board.hpp, OptionTable.hpp, header-only) and on
# beebium_ns32k for the bus interface it implements.
add_library(beebium_ext_ns32016_board STATIC
    Board.cpp
    Options.cpp
)
target_include_directories(beebium_ext_ns32016_board PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(beebium_ext_ns32016_board PUBLIC beebium_core)
if(TARGET beebium_ns32k)
    target_link_libraries(beebium_ext_ns32016_board PUBLIC beebium_ns32k)
endif()
target_compile_definitions(beebium_ext_ns32016_board PUBLIC NS32016_VERSION="${NS32016_VERSION}")
set_target_properties(beebium_ext_ns32016_board PROPERTIES POSITION_INDEPENDENT_CODE ON)

# The beebium/ Tube side (Tube32016, Debug32016, Extension32016): a 32016 board as Beebium sees it,
# for any board behind Ns32016Board. Both Acorn boards' plugins link it, this one and
# acorn-acw-32016-coprocessor, so it names no board. It needs the core, so build it and this
# plugin only once both the core library and these sources exist.
file(GLOB NS32016_BEEBIUM_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/beebium/*.cpp)
if(BEEBIUM_BUILD_SERVICE AND TARGET beebium_ns32k AND NS32016_BEEBIUM_SOURCES
        AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/plugin_entry.cpp)
    add_library(beebium_ext_ns32016 STATIC ${NS32016_BEEBIUM_SOURCES})
    target_include_directories(beebium_ext_ns32016 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(beebium_ext_ns32016 PUBLIC beebium_core beebium_ns32k)
    set_target_properties(beebium_ext_ns32016 PROPERTIES POSITION_INDEPENDENT_CODE ON)

    # The co-processor's plugin: the shared Tube side over this board.
    add_library(beebium_ext_ns32016_plugin SHARED plugin_entry.cpp Acorn32016Extension.cpp)
    target_link_libraries(beebium_ext_ns32016_plugin PRIVATE
        beebium_ext_ns32016 beebium_ext_ns32016_board beebium_extension_api)
    set_target_properties(beebium_ext_ns32016_plugin PROPERTIES
        PREFIX ""
        OUTPUT_NAME "acorn-32016-coprocessor"
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN YES
    )
    beebium_finalize_plugin(TARGET beebium_ext_ns32016_plugin NAME acorn-32016-coprocessor)
endif()

# The board suite (section 3 of the brief): the decode equations, the repeats, the boot latch,
# Pandora's RAM size probe, the links, the Tube window and the acknowledge cycle, plus the refresh
# rule against ns32k::Bus (tagged pending until the core's Bus implementation lands). One executable,
# registered with ctest as ns32016_board.
if(BEEBIUM_BUILD_TESTS)
    # The core's own suites (test_ns32016_core, test_ns32016_pending) live in tests/CMakeLists.txt,
    # the core developer's; it registers them with ctest itself through catch_discover_tests. Add it
    # once it exists so the two suites build and run beside the board suite below.
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt)
        add_subdirectory(tests)
    endif()

    file(GLOB NS32016_BOARD_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/board/*.cpp)
    add_executable(test_ns32016_board ${NS32016_BOARD_TEST_SOURCES})
    target_link_libraries(test_ns32016_board PRIVATE beebium_ext_ns32016_board Catch2::Catch2WithMain)

    # The board suite reads the bundled Pandora V2.00 image where it ships (it always does in
    # Beebium's tree); without it the ROM-loading cases skip and say why.
    set(NS32016_BUNDLED_PANDORA_FILEPATH ${CMAKE_CURRENT_SOURCE_DIR}/roms/acorn-pandora_2_00.rom)
    if(EXISTS ${NS32016_BUNDLED_PANDORA_FILEPATH})
        target_compile_definitions(test_ns32016_board PRIVATE
            NS32016_BUNDLED_PANDORA_FILEPATH="${NS32016_BUNDLED_PANDORA_FILEPATH}")
    endif()

    add_test(NAME ns32016_board COMMAND test_ns32016_board)

    # Windows has no RPATH: a test executable loads beebium_extension_api.dll from its own
    # directory, so build it in tests/ beside Beebium's own, matching the AES plugin.
    if(WIN32)
        set_target_properties(test_ns32016_board PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
    endif()

    # As tests/CMakeLists.txt does: the tests poke registers and bytes with integer literals, which
    # MSVC /W4 reports as narrowing (C4244, C4267), Catch2's macros as bool/int mixes (C4805), and
    # the deliberate truncation of constants into bytes as C4310.
    if(MSVC)
        target_compile_options(test_ns32016_board PRIVATE /wd4244 /wd4267 /wd4805 /wd4310)
    endif()

    # The in-process machine suite: the plugin's Tube side (Tube32016) inside a real Model B+, for
    # what only a whole boot shows. It links the Tube side, so it builds only when that library does
    # (the same condition as the shared plugin above). Registered with ctest as ns32016_machine.
    if(TARGET beebium_ext_ns32016 AND EXISTS ${NS32016_BUNDLED_PANDORA_FILEPATH})
        file(GLOB NS32016_MACHINE_TEST_SOURCES CONFIGURE_DEPENDS
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/machine/*.cpp)
        add_executable(test_ns32016_machine ${NS32016_MACHINE_TEST_SOURCES})
        target_link_libraries(test_ns32016_machine PRIVATE
            beebium_ext_ns32016 beebium_ext_ns32016_board Catch2::Catch2WithMain)
        target_include_directories(test_ns32016_machine PRIVATE ${CMAKE_SOURCE_DIR}/tests)
        target_compile_definitions(test_ns32016_machine PRIVATE
            BEEBIUM_ROM_DIR="${BEEBIUM_ROM_DIR}"
            NS32016_BUNDLED_PANDORA_FILEPATH="${NS32016_BUNDLED_PANDORA_FILEPATH}")
        add_test(NAME ns32016_machine COMMAND test_ns32016_machine)
        if(WIN32)
            set_target_properties(test_ns32016_machine PROPERTIES
                RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
        endif()
    endif()
endif()
