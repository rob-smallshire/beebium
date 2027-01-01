# The suites of the ns32k library. The data they read is described in data/SOURCES.md.
add_executable(test_ns32016_core
    Replay.cpp
    test_ns32016_bus.cpp
    test_ns32016_decoder.cpp
    test_ns32016_deferral.cpp
    test_ns32016_fpu.cpp
    test_ns32016_instructions.cpp
    test_ns32016_interrupts.cpp
    test_ns32016_probes.cpp
    test_ns32016_timing_oracle.cpp
)
target_include_directories(test_ns32016_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(test_ns32016_core PRIVATE
    NS32016_TEST_DATA_DIRPATH="${CMAKE_CURRENT_SOURCE_DIR}/data")
target_link_libraries(test_ns32016_core PRIVATE beebium_ns32k Catch2::Catch2WithMain)
catch_discover_tests(test_ns32016_core)
