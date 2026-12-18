# The suites of the ns32k library. The data they read is described in data/SOURCES.md.
add_executable(test_ns32016_core
    Replay.cpp
    test_ns32016_decoder.cpp
    test_ns32016_deferral.cpp
    test_ns32016_instructions.cpp
    test_ns32016_interrupts.cpp
    test_ns32016_probes.cpp
    test_ns32016_timing_oracle.cpp
)
add_executable(test_ns32016_pending
    test_ns32016_instructions.cpp
    test_ns32016_probes.cpp
)
# What the core cannot do yet is in test_ns32016_pending, whose cases must fail. When they pass, the
# definitions move them to test_ns32016_core.
target_compile_definitions(test_ns32016_core PRIVATE
    NS32016_TEST_INTEGER=1 NS32016_TEST_FPU=0 NS32016_TEST_TAGS="[core]")
target_compile_definitions(test_ns32016_pending PRIVATE
    NS32016_TEST_INTEGER=0 NS32016_TEST_FPU=1 NS32016_TEST_TAGS="[!shouldfail]")
foreach(target test_ns32016_core test_ns32016_pending)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(${target} PRIVATE
        NS32016_TEST_DATA_DIRPATH="${CMAKE_CURRENT_SOURCE_DIR}/data")
    target_link_libraries(${target} PRIVATE beebium_ns32k Catch2::Catch2WithMain)
    catch_discover_tests(${target})
endforeach()
