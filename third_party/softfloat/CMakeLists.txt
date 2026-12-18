# Berkeley SoftFloat 3e, in part. README.md says where it came from.
file(GLOB SOFTFLOAT_SOURCES CONFIGURE_DEPENDS source/*.c source/8086/*.c)
add_library(softfloat STATIC ${SOFTFLOAT_SOURCES})
target_include_directories(softfloat
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/source/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/source/8086
)
# The rounding mode and the flags are one to a thread, as each machine may have its own. Whoever
# includes softfloat.h must see them so. __thread, since C++'s thread_local expects a wrapper function.
target_compile_definitions(softfloat
    PUBLIC SOFTFLOAT_FAST_INT64 LITTLEENDIAN=1 "THREAD_LOCAL=$<IF:$<C_COMPILER_ID:MSVC>,__declspec(thread),__thread>"
    PRIVATE SOFTFLOAT_FAST_DIV32TO16 SOFTFLOAT_FAST_DIV64TO32
)
set_target_properties(softfloat PROPERTIES
    C_STANDARD 11
    POSITION_INDEPENDENT_CODE ON
    C_VISIBILITY_PRESET hidden
)

# Suppress warnings in third-party code
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    target_compile_options(softfloat PRIVATE -w)
elseif(MSVC)
    target_compile_options(softfloat PRIVATE /W0)
endif()
