# The NS32016, the NS32081 and their bus. No Beebium dependency, so that the suites run without one.
add_library(beebium_ns32k STATIC
    Bus.cpp
    Cpu.cpp
    Decoder.cpp
    Step.cpp
    Timing.cpp
)
target_include_directories(beebium_ns32k PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(beebium_ns32k PUBLIC cxx_std_20)
set_target_properties(beebium_ns32k PROPERTIES POSITION_INDEPENDENT_CODE ON)
