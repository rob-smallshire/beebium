# Extension API shared library (must come before beebium_core)
add_subdirectory(extension-api)

# Beebium core library
# Headless BBC Micro emulator core

add_library(beebium_core STATIC
    src/Via6522.cpp
    src/Sn76489.cpp
    src/Upd7002.cpp
    src/KeyboardMapping.cpp
    src/ScreenText.cpp
    src/NameTemplate.cpp
    src/NamePlaceholderRegistry.cpp
    src/TeletextText.cpp
    src/TextTranslation.cpp
    src/TypeAheadQueue.cpp
    src/disc/formats/SsdFormatHandler.cpp
    src/disc/formats/AdfsFormatHandler.cpp
    src/disc/formats/HfeFormatHandler.cpp
    src/econet/AunBackend.cpp
    src/cassette/Inflate.cpp
    src/disc/BlankHardDiscs.cpp
    src/cassette/UefTape.cpp
    src/cassette/UefWriter.cpp
    src/cassette/WavSource.cpp
    src/cassette/SampledTape.cpp
    src/cassette/LiveSource.cpp
    src/cassette/CswTape.cpp
    src/cassette/TapeImage.cpp
    src/cassette/SignalMap.cpp
    include/beebium/cassette/TapeSignal.hpp
    include/beebium/cassette/UefTape.hpp
    include/beebium/cassette/UefWriter.hpp
    include/beebium/cassette/EdgeTrack.hpp
    include/beebium/cassette/SampledSource.hpp
    include/beebium/cassette/SampledTape.hpp
    include/beebium/cassette/LiveSource.hpp
    include/beebium/cassette/FrontEnd.hpp
    include/beebium/cassette/CswTape.hpp
    include/beebium/cassette/TapeImage.hpp
    include/beebium/cassette/TapeSink.hpp
    include/beebium/cassette/CassetteDeck.hpp
    include/beebium/cassette/SignalMap.hpp
    include/beebium/cassette/CassetteMotorLed.hpp
    src/TubeUla.cpp
    src/CoprocessorCpu.cpp
    src/CoprocessorRunner.cpp
    src/Expression.cpp
    # Serial-port enumeration -- platform-conditional; only one .cpp
    # compiles per build. Both are listed so IDEs see them.
    $<$<NOT:$<BOOL:${WIN32}>>:${CMAKE_CURRENT_SOURCE_DIR}/src/EnumeratePortsPosix.cpp>
    $<$<BOOL:${WIN32}>:${CMAKE_CURRENT_SOURCE_DIR}/src/EnumeratePortsWin32.cpp>
    include/beebium/serial/EnumeratePorts.hpp
    # Host serial transport primitives (promoted from the piconet extension).
    # POSIX compiles PosixSerialPort + PtyMaster; Windows compiles Win32SerialPort.
    $<$<NOT:$<BOOL:${WIN32}>>:${CMAKE_CURRENT_SOURCE_DIR}/src/PosixSerialPort.cpp>
    $<$<NOT:$<BOOL:${WIN32}>>:${CMAKE_CURRENT_SOURCE_DIR}/src/PtyMaster.cpp>
    $<$<BOOL:${WIN32}>:${CMAKE_CURRENT_SOURCE_DIR}/src/Win32SerialPort.cpp>
    include/beebium/serial/HostSerialPort.hpp
    include/beebium/serial/PosixSerialPort.hpp
    include/beebium/serial/Win32SerialPort.hpp
    include/beebium/serial/PtyMaster.hpp
    # Shared cross-platform TCP transport (network-backed serial devices).
    src/net/TcpClientSerialPort.cpp
    src/net/TcpServerSerialPort.cpp
    include/beebium/net/SocketPlatform.hpp
    include/beebium/net/TcpClientSerialPort.hpp
    include/beebium/net/TcpServerSerialPort.hpp
    include/beebium/net/EndpointUrl.hpp
    include/beebium/Types.hpp
    include/beebium/CpuPolicy.hpp
    include/beebium/ModelBHardware.hpp
    include/beebium/Machine.hpp
    include/beebium/Machines.hpp
    include/beebium/Via6522.hpp
    include/beebium/Via6522Types.hpp
    include/beebium/MemoryMap.hpp
    include/beebium/BankBinding.hpp
    include/beebium/devices/Mc6850.hpp
    include/beebium/serial/SerialDevice.hpp
    include/beebium/serial/SerialUla.hpp
    include/beebium/serial/SerialSocket.hpp
    include/beebium/serial/SerialConcepts.hpp
    include/beebium/devices/Ram.hpp
    include/beebium/devices/Rom.hpp
    include/beebium/devices/EmptySlot.hpp
    include/beebium/devices/BankedMemory.hpp
    include/beebium/devices/Sn76489.hpp
    include/beebium/devices/Upd7002.hpp
    include/beebium/AudioBuffer.hpp
)

target_include_directories(beebium_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

# Link to 6502 library
target_link_libraries(beebium_core PUBLIC 6502_lib)

# The core is linked whole into every plugin as well as the server. In an ELF
# plugin, GCC treats each of its functions as one another library might
# interpose, so it neither inlines nor calls them directly, and the
# coprocessor's per-cycle path goes through the PLT. The plugins are linked
# with -Bsymbolic-functions (beebium_finalize_plugin), so no interposition
# can happen; this tells the compiler so. Clang already assumes it.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND NOT APPLE AND NOT WIN32)
    target_compile_options(beebium_core PRIVATE -fno-semantic-interposition)
endif()

# Link to extension API shared library (provides PeripheralExtension,
# ExtensionContext, OneMHzBusPort, UserPort, PluginLoader, etc.)
target_link_libraries(beebium_core PUBLIC beebium_extension_api)

# Link to the standalone screen-text recognition library. The dependency points
# one way -- the core's bitmap strategy calls into the library; the library
# knows nothing of the emulator.
target_link_libraries(beebium_core PUBLIC screentext)

# zlib inflates gzipped UEF tape images and Z-RLE CSW ones. It is already in
# every build as a dependency of gRPC; it is named here because the core uses
# it directly.
find_package(ZLIB REQUIRED)
target_link_libraries(beebium_core PRIVATE ZLIB::ZLIB)

# USB serial-port identity enumeration needs platform SDKs: IOKit +
# CoreFoundation on macOS (IOSerialBSDClient registry walk), setupapi on
# Windows (SetupDi* COM-port device query). POSIX-Linux uses sysfs (no lib).
if(APPLE)
    target_link_libraries(beebium_core PUBLIC
        "-framework IOKit" "-framework CoreFoundation")
elseif(WIN32)
    target_link_libraries(beebium_core PUBLIC setupapi)
endif()
