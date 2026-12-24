# BeebiumPlugin.cmake - Shared post-build deployment for extension plugins.
#
# Usage:
#   beebium_finalize_plugin(TARGET beebium_ext_piconet_plugin NAME piconet)
#
# What it does:
#   - Copies the plugin library and its manifest.json into
#     "<server-exe-dir>/extensions/<name>/" so the server's default
#     extension-dir search (exe_parent / "extensions") finds it on every
#     platform and every build configuration.
#   - On Windows additionally copies the plugin DLL into
#     the test executables' directory so test binaries that link the plugin
#     (or LoadLibrary it) can resolve it through the Windows DLL search,
#     matching the beebium_extension_api.dll / beebium_extension_ui_proto.dll
#     arrangement.
#
# Why a shared helper:
#   Every SHARED plugin (acorn-rtc, acorn-scsi, piconet, scsi-hard-disc,
#   test-scratch-ram) needs identical deployment -- the previous inline
#   manifest-copy pattern dropped manifests next to the build output,
#   which on MSBuild multi-config lands a $(Configuration) directory
#   below where the server's default extension-dir search looks. Placing
#   plugins alongside the server executable sidesteps the multi-config
#   layout mismatch entirely.
#
# TARGET   - the plugin's shared-library target name (e.g. beebium_ext_piconet_plugin)
# NAME     - the short directory name (e.g. "piconet"); also the expected
#            output name of the plugin DLL / .so / .dylib.

set(_BEEBIUM_PLUGIN_ABI_SOURCE
    "${CMAKE_CURRENT_LIST_DIR}/../src/core/extension-api/PluginAbiVersion.cpp")

# Copy a shared library beside the test executables after each link. Windows has
# no RPATH: a DLL is found in the directory of the executable that loads it.
# Does nothing on other platforms, or when the tests are not built.
#
# The directory is named without $<TARGET_FILE_DIR:some_test>: naming the test
# would make the library depend on it, and the test already depends on the
# library. Multi-configuration generators (Visual Studio) add a directory for
# the configuration; the others (Ninja) do not.
function(beebium_copy_dll_to_tests TARGET)
    if(NOT WIN32 OR NOT BEEBIUM_BUILD_TESTS)
        return()
    endif()
    get_property(_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    set(_tests_dirpath "${CMAKE_BINARY_DIR}/tests")
    if(_multi_config)
        string(APPEND _tests_dirpath "/$<CONFIG>")
    endif()
    add_custom_command(TARGET ${TARGET} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_tests_dirpath}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:${TARGET}> "${_tests_dirpath}/"
        COMMENT "Copying $<TARGET_FILE_NAME:${TARGET}> beside the test executables"
    )
endfunction()

function(beebium_finalize_plugin)
    cmake_parse_arguments(ARG "" "TARGET;NAME" "" ${ARGN})

    if(NOT ARG_TARGET)
        message(FATAL_ERROR "beebium_finalize_plugin: TARGET is required")
    endif()
    if(NOT ARG_NAME)
        message(FATAL_ERROR "beebium_finalize_plugin: NAME is required")
    endif()

    # Every plugin exports the extension ABI version it was built against,
    # which PluginLoader checks before loading it (#176).
    target_sources(${ARG_TARGET} PRIVATE "${_BEEBIUM_PLUGIN_ABI_SOURCE}")

    # An ELF shared object lets any function with default visibility be
    # interposed by another library, so its calls to its own functions go
    # through the PLT. A plugin links the core and the 6502 library whole,
    # with default visibility, and the coprocessor plugins call into them on
    # every emulated cycle. Bind those calls within the plugin. Only function
    # symbols are bound: typeinfo and vtables, which the server dynamic_casts
    # across, and the exported entry points dlsym finds, are unchanged. Mach-O
    # (two-level namespace) and Windows DLLs do not interpose, so this is ELF
    # only.
    if(NOT APPLE AND NOT WIN32)
        target_link_options(${ARG_TARGET} PRIVATE "LINKER:-Bsymbolic-functions")
    endif()

    # Plugins resolve the extension ABI (and the framework types they use) from
    # the linked beebium_extension_api dylib, and protobuf from the shared
    # libprotobuf, so they link cleanly with no undefined symbols. Extensions no
    # longer host gRPC services -- their APIs go through the core's ExtensionRpc
    # channel -- so the macOS -undefined dynamic_lookup / host-resolved-runtime
    # workaround for gRPC #39198 (and the matching server -rdynamic) is gone.

    # Server-adjacent deploy. Only meaningful when the server executables
    # are being built this configure; skip gracefully otherwise so that
    # tests-only / plugin-only configures still succeed.
    if(BEEBIUM_BUILD_SERVER)
        # $<TARGET_FILE_DIR:beebium-server> is evaluated at build-system
        # generation time; no dependency on subdirectory processing order.
        set(_deploy_dir "$<TARGET_FILE_DIR:beebium-server>/extensions/${ARG_NAME}")
        # The copy below runs only when the plugin relinks, so make an edit to
        # the manifest alone relink it; otherwise the deployed manifest goes
        # stale. (Honoured by the Makefile and Ninja generators.)
        set_property(TARGET ${ARG_TARGET} APPEND PROPERTY
            LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/manifest.json")
        add_custom_command(TARGET ${ARG_TARGET} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${_deploy_dir}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:${ARG_TARGET}>
                "${_deploy_dir}/"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${CMAKE_CURRENT_SOURCE_DIR}/manifest.json
                "${_deploy_dir}/manifest.json"
            COMMENT "Deploying ${ARG_NAME} plugin to <server>/extensions/${ARG_NAME}/"
        )
        # Firmware the plugin ships (declared in its manifest's `roms`) lives in
        # the plugin's roms/ directory and deploys beside the library and
        # manifest, so the extension resolves it against its own manifest dir.
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/roms")
            add_custom_command(TARGET ${ARG_TARGET} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                    "${CMAKE_CURRENT_SOURCE_DIR}/roms"
                    "${_deploy_dir}/roms"
                COMMENT "Deploying ${ARG_NAME} ROMs to <server>/extensions/${ARG_NAME}/roms/"
            )
        endif()
    endif()

    # Install the plugin alongside the server binaries, matching the runtime
    # discovery layout: <prefix>/bin/extensions/<name>/{<lib>.so, manifest.json}.
    # The server's default extension-dir search is exe_dir/extensions, and the
    # installed server lives in <prefix>/bin, so plugins install under
    # bin/extensions/<name>. The RPATH lets a freshly dlopen'd plugin resolve
    # the extension ABI libraries in <prefix>/lib even when not already loaded
    # by the host process (../../../lib: name -> extensions -> bin -> prefix).
    if(BEEBIUM_BUILD_SERVER)
        if(APPLE)
            set_target_properties(${ARG_TARGET} PROPERTIES
                INSTALL_RPATH "@loader_path/../../../lib")
        elseif(NOT WIN32)
            set_target_properties(${ARG_TARGET} PROPERTIES
                INSTALL_RPATH "$ORIGIN/../../../lib")
        endif()
        # A plugin is a SHARED library. On macOS and Linux its .dylib/.so is a
        # LIBRARY artifact; on Windows its .dll is a RUNTIME artifact and its
        # import .lib an ARCHIVE artifact. Both loadable kinds go beside the
        # manifest, where PluginLoader looks for <library><suffix>. The import
        # .lib is build-time only: it goes to lib/, which the packages leave
        # out (make-zip.ps1 zips only bin/ and share/).
        install(TARGETS ${ARG_TARGET}
            LIBRARY DESTINATION bin/extensions/${ARG_NAME}
            RUNTIME DESTINATION bin/extensions/${ARG_NAME}
            ARCHIVE DESTINATION lib
        )
        install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/manifest.json
            DESTINATION bin/extensions/${ARG_NAME}
        )
        # Ship the plugin's firmware beside it, so every package and the macOS
        # app bundle (which copies extensions/ whole) carries it.
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/roms")
            install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/roms
                DESTINATION bin/extensions/${ARG_NAME}
            )
        endif()
    endif()

    # Windows test runtime: any test binary that statically links the
    # plugin (or LoadLibrary's it directly) needs the DLL findable via
    # the Windows DLL search (which looks in the loading executable's
    # directory), as beebium_extension_api.dll and
    # beebium_extension_ui_proto.dll are.
    beebium_copy_dll_to_tests(${ARG_TARGET})
endfunction()
