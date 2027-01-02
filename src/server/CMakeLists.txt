# The beebium server executable: one multi-call binary, beebium-server, running
# every machine model, with a name per model (beebium-<model>) beside it -- a
# relative symlink on Linux and macOS (docs/deployment.md, "One executable").

# Common include directory for server templates
set(SERVER_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include)

# What a target including the server headers (include/beebium/server) needs
# beyond them: the servers and the tests of those headers link it.
add_library(beebium_server_headers INTERFACE)
target_include_directories(beebium_server_headers INTERFACE ${SERVER_INCLUDE_DIR})
target_link_libraries(beebium_server_headers INTERFACE beebium_zip beebium_build_identity)

# The build identity `--version` and SystemInfo report, in a library of its own
# so that a new commit recompiles one small file and no machine model.
include(${CMAKE_SOURCE_DIR}/cmake/BeebiumBuildIdentity.cmake)
set(BUILD_IDENTITY_DIRPATH ${CMAKE_CURRENT_BINARY_DIR}/build-identity)
add_library(beebium_build_identity STATIC BuildIdentity.cpp)
beebium_add_build_identity(beebium_build_identity ${BUILD_IDENTITY_DIRPATH}/beebium_build_identity.h)
target_include_directories(beebium_build_identity
    PUBLIC ${SERVER_INCLUDE_DIR}
    PRIVATE ${BUILD_IDENTITY_DIRPATH})

# Presets output directory. The install() rules below read presets from here,
# so it MUST be a fixed, config-independent path: install(DIRECTORY) does not
# evaluate generator expressions. Presets are generated straight into this
# directory (below), and on multi-config generators are also copied beside the
# per-config executable for the server's exe-relative discovery from the build
# tree.
set(PRESETS_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/presets")
file(MAKE_DIRECTORY ${PRESETS_OUTPUT_DIR})

# Bundled discs: a disc a system preset carries, committed as it ships
# (discs/library/<id>.<ext>: the L3FS hard disc is <id>.dat + <id>.dsc, a
# floppy its one image) and copied into the preset as it is put together, so
# it ships inside the preset's archive.
# l3fs-v1_26c is the auto-starting revision (see packaging/discs/build-l3fs-image.sh).
set(BUNDLED_DISCS_SRC_DIR "${CMAKE_SOURCE_DIR}/discs/library")
# hybrid-music-5000-system-4 (the Music 5000 System Disk, adapted; the AMPLE
# ROMs extracted from it go to roms/) is built by
# packaging/discs/build-music5000-discs.sh. acorn-master-128-welcome-rel3 is
# a library item only (acheton1984's reconstruction of the Master 128 Welcome
# disc, as downloaded), and so are marconi-rb2-softball, the AMX Mouse
# discs, the six ARM Evaluation System discs, the 65C102 support disc and the
# seven Panos 1.40 floppies; no preset carries them. panos-1_40-winchester-30mb
# is the hard disc those seven were installed on, by
# packaging/discs/build-panos-image.py; the two 32016 presets carry it.
set(BUNDLED_DISC_IDS l3fs-v1_26c hybrid-music-5000-system-4 acorn-master-128-welcome-rel3
    marconi-rb2-softball amx-art amx-super-art amx-paintpot amx-desk amx-database
    amx-super-art-master amx-pagemaker-plus amx-pagemaker-plus-fonts
    acorn-aes-disc-1-twin-and-assemblers acorn-aes-disc-2-utilities-1
    acorn-aes-disc-3-basic-and-utilities-2 acorn-aes-disc-4-cambridge-lisp
    acorn-aes-disc-5-prolog acorn-aes-disc-6-fortran-77 acorn-65c102-turbo-support-disc
    panos-1_40-disc-1-startup-and-utilities panos-1_40-disc-2-system
    panos-1_40-disc-3-fortran-77 panos-1_40-disc-4-iso-pascal panos-1_40-disc-5-c
    panos-1_40-disc-6-cambridge-lisp panos-1_40-disc-7-welcome
    panos-1_40-winchester-30mb)

# A preset's own library (#321): discs/preset-libraries/<preset id>/, a
# directory in the built-in library's form (each <id>.json beside its
# payload), which the preset carries as library/ (create-preset --library
# reads it where it is, checking every item).
set(PRESET_LIBRARIES_SRC_DIR "${CMAKE_SOURCE_DIR}/discs/preset-libraries")

# Set OUT_SOURCES to the files of preset PRESET_ID's library and OUT_ARGS to
# the create-preset arguments that carry it; both empty for a preset with no
# library.
function(preset_library_items PRESET_ID OUT_SOURCES OUT_ARGS)
    set(library_dirpath "${PRESET_LIBRARIES_SRC_DIR}/${PRESET_ID}")
    file(GLOB sources CONFIGURE_DEPENDS "${library_dirpath}/*")
    set(args "")
    if(sources)
        set(args --library "${library_dirpath}")
    endif()
    set(${OUT_SOURCES} "${sources}" PARENT_SCOPE)
    set(${OUT_ARGS} "${args}" PARENT_SCOPE)
endfunction()

# Set OUT_VAR to the committed files of each bundled disc that a preset's
# create-preset arguments name (every discs/library/<id>.* but its sidecar).
# The preset carries the disc: its files are copied into the preset before it
# is archived, so the preset depends on them -- derived from the arguments,
# not listed by hand.
function(bundled_disc_files_named OUT_VAR)
    set(files "")
    foreach(disc_id ${BUNDLED_DISC_IDS})
        foreach(arg ${ARGN})
            string(FIND "${arg}" "${disc_id}." position)
            if(NOT position EQUAL -1)
                file(GLOB disc_files CONFIGURE_DEPENDS "${BUNDLED_DISCS_SRC_DIR}/${disc_id}.*")
                list(FILTER disc_files EXCLUDE REGEX "\\.json$")
                list(APPEND files ${disc_files})
                break()
            endif()
        endforeach()
    endforeach()
    set(${OUT_VAR} "${files}" PARENT_SCOPE)
endfunction()

# Set OUT_VAR to the commands that copy each of the files into the preset
# directory `source_dirpath`, where the preset names the disc by bare name.
function(bundled_disc_copy_commands OUT_VAR source_dirpath)
    set(commands "")
    if(ARGN)
        list(APPEND commands COMMAND ${CMAKE_COMMAND} -E copy ${ARGN} "${source_dirpath}/")
    endif()
    set(${OUT_VAR} "${commands}" PARENT_SCOPE)
endfunction()

# The per-user directory every build-time create-preset and capture runs
# with: the build's own, so a bare name a preset gives is never found in the
# developer's per-user discs/ or roms/. They run in this directory's binary
# directory (add_custom_command's default), which holds no disc or ROM images,
# so the working-directory step of the search finds nothing there either.
set(PRESET_USER_DIRPATH "${CMAKE_CURRENT_BINARY_DIR}/user-state")

# Where a system preset is put together before it is archived: a directory
# laid out as its archive (preset.json, then the captured thumbnail.png).
set(PRESET_SOURCES_DIR "${CMAKE_CURRENT_BINARY_DIR}/preset-sources")

# Generate a system preset at build time, using the same create-preset code
# path that users create their own presets with, on the server's MODEL (an id
# of MachineModels, run as beebium-server <model>), as <id>.beebium-preset: the
# preset is created unpacked, booted to capture its thumbnail into it, and
# exported as the archive. Extra create-preset arguments (e.g. --fdc,
# --sideways) are forwarded via ARGN.
function(add_system_preset MODEL PRESET_ID PRESET_NAME RELEASE_DATE)
    # DESCRIPTION is a one-value keyword forwarded as create-preset's
    # --description (the concise one-liner the picker card shows); the rest of
    # ARGN goes to create-preset unchanged.
    cmake_parse_arguments(PRESET "" "DESCRIPTION" "" ${ARGN})
    set(description_args "")
    if(DEFINED PRESET_DESCRIPTION)
        set(description_args --description "${PRESET_DESCRIPTION}")
    endif()
    # A bundled disc the arguments name is copied into the preset from its
    # committed files (source files, so always there for POST_BUILD).
    bundled_disc_files_named(disc_files ${PRESET_UNPARSED_ARGUMENTS})
    # Generate into the config-independent PRESETS_OUTPUT_DIR that install()
    # reads. (Writing to $<TARGET_FILE_DIR:...>/presets instead put the presets
    # in a per-config Release/presets on multi-config generators, where the
    # fixed install() source never found them -- so the Windows bundle shipped
    # an empty share/beebium/presets.)
    set(preset_filepath "${PRESETS_OUTPUT_DIR}/${PRESET_ID}.beebium-preset")
    set(source_dirpath "${PRESET_SOURCES_DIR}/${PRESET_ID}")
    bundled_disc_copy_commands(copy_disc_commands "${source_dirpath}" ${disc_files})
    preset_library_items(${PRESET_ID} library_sources library_args)
    add_custom_command(TARGET beebium-server POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${PRESETS_OUTPUT_DIR}" "${PRESET_SOURCES_DIR}"
        COMMAND ${CMAKE_COMMAND} -E rm -rf "${source_dirpath}"
        COMMAND ${CMAKE_COMMAND} -E env "BEEBIUM_USER_DIRPATH=${PRESET_USER_DIRPATH}"
            $<TARGET_FILE:beebium-server> ${MODEL} create-preset
            --name "${PRESET_NAME}"
            --release-date "${RELEASE_DATE}"
            ${description_args}
            ${library_args}
            ${PRESET_UNPARSED_ARGUMENTS}
            --output "${source_dirpath}" --unpack
        ${copy_disc_commands}
        # Capture boots the preset: a disc it carries is copied into the
        # capture's own machine directory, so every build boots a pristine
        # image (deterministic thumbnail).
        COMMAND ${CMAKE_COMMAND} -E env
            "BEEBIUM_USER_DIRPATH=${PRESET_USER_DIRPATH}"
            $<TARGET_FILE:beebium-server> ${MODEL} capture-screenshot
            --preset "${source_dirpath}"
            --output "${source_dirpath}/thumbnail.png"
            --rom-dir "${BEEBIUM_ROM_DIR}"
            --crop auto
        COMMAND ${CMAKE_COMMAND} -E rm -f "${preset_filepath}"
        COMMAND ${CMAKE_COMMAND} -E env "BEEBIUM_USER_DIRPATH=${PRESET_USER_DIRPATH}"
            $<TARGET_FILE:beebium-server> ${MODEL} export-preset "${source_dirpath}"
            --output "${preset_filepath}"
        COMMENT "Generating preset ${PRESET_ID}"
        VERBATIM
    )
    # Multi-config generators (e.g. Visual Studio) nest the executable in a
    # per-config subdirectory, so PRESETS_OUTPUT_DIR is not beside it. Copy the
    # presets next to the binary too, for exe-relative discovery from the build
    # tree. On single-config generators PRESETS_OUTPUT_DIR already IS
    # $<TARGET_FILE_DIR:...>, so no copy is needed.
    if(CMAKE_CONFIGURATION_TYPES)
        add_custom_command(TARGET beebium-server POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:beebium-server>/presets"
            COMMAND ${CMAKE_COMMAND} -E copy
                "${preset_filepath}"
                "$<TARGET_FILE_DIR:beebium-server>/presets/"
            VERBATIM
        )
    endif()
endfunction()

# A system preset that references a dlopened PLUGIN extension (a Tube
# coprocessor). Unlike add_system_preset, generation cannot hang off the
# server's POST_BUILD: the plugin deploys into <server>/extensions via its OWN
# POST_BUILD and its target depends on the server (it deploys into the server's
# directory), so a fresh build would run create-preset BEFORE the plugin exists
# ("Unknown argument: --tube-65c02"). Generate via a custom target that DEPENDS
# on the plugin -- which transitively builds the server first and deploys the
# plugin -- so the extension resolves. THUMBNAIL_DELAY is forwarded to
# capture-screenshot as --duration (the parasite's "Acorn TUBE ..." banner
# settles after the 2.0s default); the rest of ARGN goes to create-preset.
function(add_plugin_preset MODEL PLUGIN_TARGET PRESET_ID PRESET_NAME RELEASE_DATE)
    # EXTRA_DEPENDS: further coprocessor/peripheral plugin targets, beyond the
    # primary PLUGIN_TARGET, that create-preset/capture need. Bundled discs the
    # arguments name are found by bundled_disc_files_named. CAPTURE_ARGS go
    # to capture-screenshot only, never into the preset: what the thumbnail
    # needs fixed so that every build captures the same image (a clock the
    # screen shows), where the preset itself follows the host.
    cmake_parse_arguments(PRESET "" "THUMBNAIL_DELAY;DESCRIPTION" "EXTRA_DEPENDS;CAPTURE_ARGS"
                          ${ARGN})
    set(capture_duration_args "")
    if(DEFINED PRESET_THUMBNAIL_DELAY)
        set(capture_duration_args --duration ${PRESET_THUMBNAIL_DELAY})
    endif()
    set(description_args "")
    if(DEFINED PRESET_DESCRIPTION)
        set(description_args --description "${PRESET_DESCRIPTION}")
    endif()
    bundled_disc_files_named(disc_files ${PRESET_UNPARSED_ARGUMENTS})
    set(preset_filepath "${PRESETS_OUTPUT_DIR}/${PRESET_ID}.beebium-preset")
    set(source_dirpath "${PRESET_SOURCES_DIR}/${PRESET_ID}")
    bundled_disc_copy_commands(copy_disc_commands "${source_dirpath}" ${disc_files})
    preset_library_items(${PRESET_ID} library_sources library_args)
    set(copy_commands "")
    if(CMAKE_CONFIGURATION_TYPES)
        set(copy_commands
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:beebium-server>/presets"
            COMMAND ${CMAKE_COMMAND} -E copy
                "${preset_filepath}"
                "$<TARGET_FILE_DIR:beebium-server>/presets/")
    endif()
    # One command makes the archive from nothing, so its OUTPUT is everything
    # preset_<id> needs: the unpacked directory and the thumbnail captured into
    # it are made and consumed within it, never by another target.
    add_custom_command(
        OUTPUT "${preset_filepath}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${PRESETS_OUTPUT_DIR}" "${PRESET_SOURCES_DIR}"
        COMMAND ${CMAKE_COMMAND} -E rm -rf "${source_dirpath}"
        COMMAND ${CMAKE_COMMAND} -E env "BEEBIUM_USER_DIRPATH=${PRESET_USER_DIRPATH}"
            $<TARGET_FILE:beebium-server> ${MODEL} create-preset
            --name "${PRESET_NAME}"
            --release-date "${RELEASE_DATE}"
            ${description_args}
            ${library_args}
            ${PRESET_UNPARSED_ARGUMENTS}
            --output "${source_dirpath}" --unpack
        ${copy_disc_commands}
        # A disc the preset carries boots from a pristine copy in the
        # capture's own machine directory (see add_system_preset).
        COMMAND ${CMAKE_COMMAND} -E env
            "BEEBIUM_USER_DIRPATH=${PRESET_USER_DIRPATH}"
            $<TARGET_FILE:beebium-server> ${MODEL} capture-screenshot
            --preset "${source_dirpath}"
            --output "${source_dirpath}/thumbnail.png"
            --rom-dir "${BEEBIUM_ROM_DIR}"
            --crop auto
            ${capture_duration_args}
            ${PRESET_CAPTURE_ARGS}
        COMMAND ${CMAKE_COMMAND} -E rm -f "${preset_filepath}"
        COMMAND ${CMAKE_COMMAND} -E env "BEEBIUM_USER_DIRPATH=${PRESET_USER_DIRPATH}"
            $<TARGET_FILE:beebium-server> ${MODEL} export-preset "${source_dirpath}"
            --output "${preset_filepath}"
        ${copy_commands}
        DEPENDS beebium-server ${PLUGIN_TARGET} ${PRESET_EXTRA_DEPENDS} ${disc_files}
            ${library_sources}
        COMMENT "Generating plugin preset ${PRESET_ID}"
        VERBATIM
    )
    add_custom_target(preset_${PRESET_ID} ALL DEPENDS "${preset_filepath}")
    # Unlike add_system_preset (whose POST_BUILD runs when beebium-servers builds
    # beebium-server), this preset is its own target, so wire it into the
    # beebium-servers aggregate that CI and the release build actually build --
    # otherwise `cmake --build --target beebium-servers` never generates it.
    if(TARGET beebium-servers)
        add_dependencies(beebium-servers preset_${PRESET_ID})
    endif()
endfunction()

# The machine models, by the ids of MachineModels.hpp: each has an entry point
# in main_<model>.cpp (dashes as underscores), and a name beside the
# executable, beebium-<model>.
set(BEEBIUM_SERVER_MODELS
    model-b
    model-b-plus
    model-b-plus-128k
    model-b-romram
    model-b-atpl-sidewise
    model-b-watford-rom-ram
    model-b-integra-b
    master-128
)

# The one executable: the dispatch main and a translation unit per model, so
# the eight Machine<Hardware> instantiations still compile separately.
function(add_beebium_server TARGET_NAME)
    set(sources main.cpp)
    foreach(model ${BEEBIUM_SERVER_MODELS})
        string(REPLACE "-" "_" model_identifier "${model}")
        list(APPEND sources main_${model_identifier}.cpp)
    endforeach()
    add_executable(${TARGET_NAME} ${sources})

    # A model's main is the single most memory-hungry TU in the tree (full
    # Machine<Hardware> template + static gRPC/protobuf headers). Pin its
    # compilation to the depth-1 beebium_heavy_compile pool (defined in the
    # top-level CMakeLists) so a parallel Ninja build never compiles two of
    # them at once and OOM-kills the compiler on memory-limited hosts.
    set_target_properties(${TARGET_NAME} PROPERTIES
        JOB_POOL_COMPILE beebium_heavy_compile)

    target_compile_definitions(${TARGET_NAME}
        PRIVATE
            BEEBIUM_VERSION="${PROJECT_VERSION}"
    )

    # Most Beebium extensions ship as plugins, deployed via
    # beebium_finalize_plugin() to <exe-dir>/extensions/<name>/, and
    # loaded at runtime through PluginLoader. Plugin targets are
    # aggregated into beebium-servers (the convenience target below)
    # so a single build invocation produces a complete extension tree.
    #
    # The built-in exceptions (aun, host-serial, file-printer, job-file-printer,
    # joystick, acorn-rom-cartridge and voltmace-delta-14b)
    # are statically linked.
    # See BuiltinExtensions.hpp for their rationale and what would be required
    # to convert each to a plugin. acorn-65c02-coprocessor is now a plugin.
    target_link_libraries(${TARGET_NAME}
        PRIVATE
            beebium_server_headers
            beebium_service
            beebium_ext_aun
            beebium_ext_host_serial
            beebium_ext_file_printer
            beebium_ext_job_file_printer
            beebium_ext_joystick
            beebium_ext_acorn_rom_cartridge
            beebium_ext_voltmace_delta_14b
            nlohmann_json::nlohmann_json
            stb_image_write
    )

    # No -rdynamic needed: dlopened plugins resolve the extension ABI from the
    # linked beebium_extension_api dylib, not from the host executable's exported
    # symbols. Extensions no longer host gRPC services (their APIs go through the
    # core's ExtensionRpc channel), so the host no longer needs to export a
    # shared gRPC/protobuf runtime for plugins to bind to.

    # Installed layout: server binaries live in <prefix>/bin and resolve the
    # extension ABI shared libraries from <prefix>/lib via an $ORIGIN-relative
    # RPATH (@loader_path on macOS). This only affects the installed binaries;
    # the build-tree RPATH (auto-added by CMake to build/lib) is unaffected, so
    # running from the build directory continues to work unchanged.
    if(APPLE)
        set_target_properties(${TARGET_NAME} PROPERTIES
            INSTALL_RPATH "@loader_path/../lib")
    elseif(NOT WIN32)
        set_target_properties(${TARGET_NAME} PROPERTIES
            INSTALL_RPATH "$ORIGIN/../lib")
    endif()
endfunction()

add_beebium_server(beebium-server)

# The models' names beside the executable, in the build tree as in an
# installed one: the clients, the tests and the documentation run a model by
# its name, and beebium-model-b is the name both GUI clients probe a directory
# for. On Linux and macOS each is a relative symlink (beebium-model-b ->
# beebium-server), so a tree copied with its links (the macOS app's embed
# phase) keeps them working. Windows has no symlinks a user can rely on, so
# each name there is a small launcher executable (windows/model_launcher.c)
# that runs the beebium-server.exe beside it with its own command line, so the
# server dispatches on the launcher's name as it does on a link's.
if(WIN32)
    include(${CMAKE_CURRENT_SOURCE_DIR}/windows/model_launchers.cmake)
    beebium_add_model_launchers(SERVER_TARGET beebium-server MODELS ${BEEBIUM_SERVER_MODELS})
else()
    set(server_name_commands "")
    foreach(model ${BEEBIUM_SERVER_MODELS})
        list(APPEND server_name_commands
            COMMAND ${CMAKE_COMMAND} -E create_symlink beebium-server beebium-${model})
    endforeach()
    add_custom_command(TARGET beebium-server POST_BUILD
        ${server_name_commands}
        WORKING_DIRECTORY "$<TARGET_FILE_DIR:beebium-server>"
        COMMENT "Naming beebium-server for each model"
        VERBATIM
    )
endif()

# System presets are generated below (after the ROM copy) via add_system_preset,
# which runs the create-preset subcommand as a POST_BUILD step.

# Convenience target to build the server executable and its bundled
# extension plugins. Plugins are loaded at runtime from
# <exe-dir>/extensions/<name>/ via beebium_finalize_plugin() post-build
# deployment, not linked, so we list them here to ensure a complete
# build in one invocation.
set(BEEBIUM_SERVERS_DEPS
    beebium-server
)
if(BEEBIUM_BUILD_SERVICE)
    list(APPEND BEEBIUM_SERVERS_DEPS
        beebium_ext_acorn_65c02_plugin
        beebium_ext_acorn_65c102_plugin
        beebium_ext_aes_plugin
        beebium_ext_acorn_rtc_plugin
        beebium_ext_acorn_scsi_plugin
        beebium_ext_amx_mouse_plugin
        beebium_ext_marconi_rb2_trackerball_plugin
        beebium_ext_piconet_plugin
        beebium_ext_scsi_hard_disc_plugin
        beebium_ext_test_scratch_ram_plugin
        beebium_ext_loopback_serial_plugin
        beebium_ext_ip232_serial_plugin
        beebium_ext_rpc_serial_plugin
        beebium_ext_rfc2217_client_plugin
        beebium_ext_rfc2217_server_plugin
        beebium_ext_tcp_printer_plugin
        beebium_ext_host_parallel_printer_plugin
        beebium_ext_hybrid_music_5000_plugin
    )
    # The Acorn 32016 Co-Processor plugin builds only once its NS32016 core has landed, so add it to
    # the aggregate only when its target exists, keeping the tree buildable before then.
    if(TARGET beebium_ext_ns32016_plugin)
        list(APPEND BEEBIUM_SERVERS_DEPS beebium_ext_ns32016_plugin)
    endif()
    # The Cambridge Workstation's 32016 board shares that core, so it follows the same rule.
    if(TARGET beebium_ext_acw32016_plugin)
        list(APPEND BEEBIUM_SERVERS_DEPS beebium_ext_acw32016_plugin)
    endif()
endif()
if(WIN32)
    list(APPEND BEEBIUM_SERVERS_DEPS ${BEEBIUM_MODEL_LAUNCHER_TARGETS})
endif()
add_custom_target(beebium-servers DEPENDS ${BEEBIUM_SERVERS_DEPS})

# Copy ROMs to build output directory for development
set(ROM_OUTPUT_DIR "${CMAKE_BINARY_DIR}/roms")
file(MAKE_DIRECTORY ${ROM_OUTPUT_DIR})

# Every bundled ROM, as an installed bundle ships them all, so a dev-tree or
# BEEBIUM_SERVERS_DIRPATH launch finds any ROM a preset or --sideways names.
# (Tube coprocessor ROMs are not here: they ship inside each coprocessor
# plugin's roms/ directory and load via the extension.) Staged by one target
# the server depends on, like the blank templates below, so building
# beebium-server alone stages the ROMs it boots. Each ROM's library sidecar
# (<id>.json, #321) is staged beside it, as LibraryService reads it there.
file(GLOB BUNDLED_ROM_FILEPATHS CONFIGURE_DEPENDS
    "${BEEBIUM_ROM_DIR}/*.rom" "${BEEBIUM_ROM_DIR}/*.json")
add_custom_target(beebium-bundled-roms
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${BUNDLED_ROM_FILEPATHS}
        "${ROM_OUTPUT_DIR}/"
    COMMENT "Staging the bundled ROMs"
    VERBATIM
)

# Blank disc, hard disc and tape templates (discs/blank/, made by
# scripts/make-blank-discs.sh; discs/blank-hard-discs/, made by
# scripts/make-blank-hard-discs.sh; tapes/blank/, made by
# scripts/make_blank_tapes.py), staged beside the executables for exe-relative
# discovery from the build tree, as the presets are, and installed to
# share/beebium/blank-discs, share/beebium/blank-hard-discs and
# share/beebium/blank-tapes below.
#
# Staged once, by one target every server depends on, not by a POST_BUILD step
# per server: the servers share one directory, and under a parallel build one
# server's rm -rf of blank-tapes would land between another's make_directory
# and copy. The tape and hard disc directories are emptied first, so a template renamed or
# removed in the source does not linger in an existing build tree. The target
# always runs; it copies a handful of small files, and so it restages after a
# configuration switch in a multi-config generator too.
set(BLANK_DISCS_SRC_DIR "${CMAKE_SOURCE_DIR}/discs/blank")
file(GLOB BLANK_DISC_FILEPATHS CONFIGURE_DEPENDS "${BLANK_DISCS_SRC_DIR}/*")
set(BLANK_TAPES_SRC_DIR "${CMAKE_SOURCE_DIR}/tapes/blank")
file(GLOB BLANK_TAPE_FILEPATHS CONFIGURE_DEPENDS "${BLANK_TAPES_SRC_DIR}/*.uef")
set(BLANK_HARD_DISCS_SRC_DIR "${CMAKE_SOURCE_DIR}/discs/blank-hard-discs")
file(GLOB BLANK_HARD_DISC_FILEPATHS CONFIGURE_DEPENDS
    "${BLANK_HARD_DISCS_SRC_DIR}/*.dat.gz" "${BLANK_HARD_DISCS_SRC_DIR}/*.dsc")

# The servers' one runtime directory, named without $<TARGET_FILE_DIR> (a
# target named in a generator expression would make this target depend on the
# servers that depend on it). It holds only while no server sets its own
# output directory, so check that.
get_property(beebium_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(beebium_multi_config)
    set(BEEBIUM_SERVERS_OUTPUT_DIRPATH "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>")
else()
    set(BEEBIUM_SERVERS_OUTPUT_DIRPATH "${CMAKE_CURRENT_BINARY_DIR}")
endif()
add_custom_target(beebium-blank-templates
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "${BEEBIUM_SERVERS_OUTPUT_DIRPATH}/blank-discs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${BLANK_DISC_FILEPATHS}
        "${BEEBIUM_SERVERS_OUTPUT_DIRPATH}/blank-discs/"
    COMMAND ${CMAKE_COMMAND} -E rm -rf
        "${BEEBIUM_SERVERS_OUTPUT_DIRPATH}/blank-tapes"
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "${BEEBIUM_SERVERS_OUTPUT_DIRPATH}/blank-tapes"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${BLANK_TAPE_FILEPATHS}
        "${BEEBIUM_SERVERS_OUTPUT_DIRPATH}/blank-tapes/"
    COMMAND ${CMAKE_COMMAND} -E rm -rf
        "${BEEBIUM_SERVERS_OUTPUT_DIRPATH}/blank-hard-discs"
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "${BEEBIUM_SERVERS_OUTPUT_DIRPATH}/blank-hard-discs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${BLANK_HARD_DISC_FILEPATHS}
        "${BEEBIUM_SERVERS_OUTPUT_DIRPATH}/blank-hard-discs/"
    COMMENT "Staging the blank disc, hard disc and tape templates"
    VERBATIM
)
get_target_property(server_output_dirpath beebium-server RUNTIME_OUTPUT_DIRECTORY)
if(server_output_dirpath)
    message(FATAL_ERROR
        "beebium-server sets RUNTIME_OUTPUT_DIRECTORY (${server_output_dirpath}); "
        "beebium-blank-templates stages into ${CMAKE_CURRENT_BINARY_DIR} and must follow it.")
endif()
# The floppy disc library (#321): each bundled disc that has a sidecar
# manifest (discs/library/<id>.json beside its image), copied with its
# sidecar into discs/library/ beside the servers, where LibraryService finds
# it, and installed read-only to share/beebium/discs/library. A bundled disc
# without a sidecar is not a library item and is not staged. The directory is
# emptied first, so an item whose sidecar is removed does not linger.
set(FLOPPY_LIBRARY_STAGE_DIRPATH "${CMAKE_CURRENT_BINARY_DIR}/discs/library")
set(floppy_library_commands "")
set(floppy_library_sidecar_filepaths "")
foreach(disc_id ${BUNDLED_DISC_IDS})
    set(sidecar_filepath "${BUNDLED_DISCS_SRC_DIR}/${disc_id}.json")
    if(EXISTS "${sidecar_filepath}")
        list(APPEND floppy_library_sidecar_filepaths "${sidecar_filepath}")
        file(GLOB disc_files CONFIGURE_DEPENDS "${BUNDLED_DISCS_SRC_DIR}/${disc_id}.*")
        list(APPEND floppy_library_commands
            COMMAND ${CMAKE_COMMAND} -E copy ${disc_files} "${FLOPPY_LIBRARY_STAGE_DIRPATH}/")
    endif()
endforeach()
set(floppy_library_config_copy "")
if(beebium_multi_config)
    # The servers run from $<CONFIG>/, so the library goes beside them there.
    set(floppy_library_config_copy
        COMMAND ${CMAKE_COMMAND} -E rm -rf "${BEEBIUM_SERVERS_OUTPUT_DIRPATH}/discs/library"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${FLOPPY_LIBRARY_STAGE_DIRPATH}"
            "${BEEBIUM_SERVERS_OUTPUT_DIRPATH}/discs/library")
endif()
add_custom_target(beebium-floppy-library
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${FLOPPY_LIBRARY_STAGE_DIRPATH}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${FLOPPY_LIBRARY_STAGE_DIRPATH}"
    ${floppy_library_commands}
    ${floppy_library_config_copy}
    COMMENT "Staging the floppy disc library"
    VERBATIM
)
# The tape library (#321): tapes/library/, each payload beside its sidecar,
# staged beside the servers and installed read-only to
# share/beebium/tapes/library. Emptied first, as the floppy library is.
set(TAPE_LIBRARY_SRC_DIRPATH "${CMAKE_SOURCE_DIR}/tapes/library")
set(TAPE_LIBRARY_STAGE_DIRPATH "${CMAKE_CURRENT_BINARY_DIR}/tapes/library")
file(GLOB TAPE_LIBRARY_FILEPATHS CONFIGURE_DEPENDS "${TAPE_LIBRARY_SRC_DIRPATH}/*")
set(tape_library_copy "")
if(TAPE_LIBRARY_FILEPATHS)
    set(tape_library_copy
        COMMAND ${CMAKE_COMMAND} -E copy ${TAPE_LIBRARY_FILEPATHS} "${TAPE_LIBRARY_STAGE_DIRPATH}/")
endif()
set(tape_library_config_copy "")
if(beebium_multi_config)
    set(tape_library_config_copy
        COMMAND ${CMAKE_COMMAND} -E rm -rf "${BEEBIUM_SERVERS_OUTPUT_DIRPATH}/tapes/library"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${TAPE_LIBRARY_STAGE_DIRPATH}"
            "${BEEBIUM_SERVERS_OUTPUT_DIRPATH}/tapes/library")
endif()
add_custom_target(beebium-tape-library
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${TAPE_LIBRARY_STAGE_DIRPATH}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${TAPE_LIBRARY_STAGE_DIRPATH}"
    ${tape_library_copy}
    ${tape_library_config_copy}
    COMMENT "Staging the tape library"
    VERBATIM
)
add_dependencies(beebium-server beebium-blank-templates beebium-bundled-roms
                 beebium-floppy-library beebium-tape-library)

# Generate the shipped system presets (and their thumbnails). Model B serves
# two presets: a bare cassette machine and a disc-equipped variant. A filing
# system is provisioned explicitly via --sideways; no machine auto-loads DFS
# except the Model B+, whose disc controller and DFS are integral hardware.
# One preset of each model is marked --base: the plainest machine of it, with
# nothing fitted beyond what the board itself brings, which a picker lists first.
add_system_preset(model-b "model-b" "Model B" "1981-12"
    --base DESCRIPTION "32K Model B, no disc")
add_system_preset(model-b "model-b-disc" "Model B (Disc)" "1982"
    DESCRIPTION "32K Model B, 1770 DFS"
    --fdc acorn-1770 --sideways slot=14:type=rom:image=acorn-dfs_2_26.rom)
# The Model B's original disc interface: the Intel 8271 with Acorn DFS 1.22
# (with NFS 3.62), for software written for the 8271 era.
add_system_preset(model-b "model-b-8271-disc" "Model B (8271 Disc)" "1982"
    DESCRIPTION "32K Model B, 8271 DFS 1.22"
    --fdc acorn-8271 --sideways slot=14:type=rom:image=acorn-dnfs_3_02.rom)
add_system_preset(model-b-romram "model-b-romram-disc"
    "Model B with ROM/RAM Board (Disc)" "1984"
    --base DESCRIPTION "Model B, ROM/RAM board, 1770 DFS"
    --fdc acorn-1770 --sideways slot=14:type=rom:image=acorn-dfs_2_26.rom)
# BASIC auto-loads into slot 14 (this machine's default language slot), so the
# DFS goes in slot 13 and slot 15 is the board's sideways RAM.
add_system_preset(model-b-atpl-sidewise "model-b-atpl-sidewise-disc"
    "Model B with ATPL Sidewise (Disc)" "1984"
    --base DESCRIPTION "Model B, ATPL Sidewise board, 1770 DFS, 16K sideways RAM in slot 15"
    --fdc acorn-1770 --sideways slot=13:type=rom:image=acorn-dfs_2_26.rom --sideways slot=15:type=ram)
# One preset for the Watford ROM/RAM board: the 128K sideways-RAM configuration
# (all eight DRAM banks 0-7). BASIC auto-loads into slot 15 (this machine's
# default language slot, the board socket the manual recommends); DFS goes in
# board ROM slot 13. Other sizes are a matter of fitting fewer RAM banks via
# --sideways slot=N:type=ram.
add_system_preset(model-b-watford-rom-ram "model-b-watford-rom-ram-128k"
    "Model B with Watford ROM/RAM (128K)" "1985"
    --base DESCRIPTION "Model B, Watford ROM/RAM board, 1770 DFS, 128K sideways RAM (banks 0-7)"
    --fdc acorn-1770 --sideways slot=13:type=rom:image=acorn-dfs_2_26.rom
    --sideways slot=0:type=ram --sideways slot=1:type=ram
    --sideways slot=2:type=ram --sideways slot=3:type=ram
    --sideways slot=4:type=ram --sideways slot=5:type=ram
    --sideways slot=6:type=ram --sideways slot=7:type=ram)
# Integra-B: IBOS auto-loads into slot 15 and BASIC into motherboard slot 3
# (this machine's defaults); DFS goes in motherboard slot 1, as in the IBOS
# guide's own *ROMS example. Board RAM banks 4-7 are always fitted.
add_system_preset(model-b-integra-b "model-b-integra-b-disc"
    "Model B with Integra-B (Disc)" "1988"
    --base DESCRIPTION "Model B, Integra-B board (IBOS 1.26), 1770 DFS, shadow RAM, RTC"
    --fdc acorn-1770 --sideways slot=1:type=rom:image=acorn-dfs_2_26.rom)
add_system_preset(model-b-plus "model-b-plus" "Model B+ 64K" "1985-06"
    --base DESCRIPTION "64K Model B+, integral DFS")
add_system_preset(model-b-plus-128k "model-b-plus-128k"
    "Model B+ 128K" "1985-06"
    --base DESCRIPTION "128K Model B+, sideways RAM")
add_system_preset(master-128 "master-128" "Master 128" "1986-01"
    --base DESCRIPTION "BBC Master 128, MOS 3.20, Welcome Guide configuration")
add_system_preset(master-128 "master-128-mos-3-50" "Master 128 (MOS 3.50)" "1989"
    DESCRIPTION "BBC Master 128 with the MOS 3.50 ROM set"
    # Banks 9-15 follow the MOS: its ROM set fills them.
    --mos acorn-mos_3_50.rom)

# Econet presets, so users can try networking out of the box: model-b-disc
# plus a network filing system (ANFS 4.18) and a station number, one per
# transport. ANFS sits in slot 14 and DFS in slot 13 (not slot 14 as the plain
# disc preset uses): the MOS polls filing-system ROMs from the top socket down,
# so the higher-slotted ANFS becomes the default filing system while DFS stays
# fitted (*DISC / SHIFT+BREAK still work). Slot 15 is left to its aliased BASIC
# socket (IC101) so the machine still boots to BASIC. DNFS 3.02 is deliberately
# NOT used here -- it is 8271-only and silently fatal with the 1770 controller.
add_system_preset(model-b "model-b-disc-aun-80"
    "Station 80 (AUN, Model B)" "1985"
    DESCRIPTION "Econet over AUN (UDP), ANFS + DFS"
    # The name follows the station number in force (#153), so a renumbered
    # machine's title follows it at the next Break.
    --machine-description "Station {econet-station} (AUN, Model B)"
    --fdc acorn-1770
    --sideways slot=13:type=rom:image=acorn-dfs_2_26.rom
    --sideways slot=14:type=rom:image=acorn-anfs_4_18.rom
    # port=0: bind an OS-ephemeral UDP port rather than the fixed 32768, so
    # this station and a file-server station (both AUN) can run on ONE host
    # without a bind conflict. Each advertises its real bound port over
    # _aun._udp and discovers the peer via mDNS -- no fixed port, no map=.
    --station 80 --aun port=0)

# As above but with an automatically-chosen station number (issue #67): the
# server browses _aun._udp at launch and takes the lowest free number in the
# default range, so several clients can be started together with no renumbering
# (the trigger for #68/#148/#155). The name is a template (#153), so each
# machine is titled with the number it chose.
add_system_preset(model-b "model-b-disc-aun-auto"
    "AUN client, auto station (Model B)" "1985"
    DESCRIPTION "Econet over AUN (UDP), automatic station number, ANFS + DFS"
    --machine-description "Station {econet-station} (AUN, Model B)"
    --fdc acorn-1770
    --sideways slot=13:type=rom:image=acorn-dfs_2_26.rom
    --sideways slot=14:type=rom:image=acorn-anfs_4_18.rom
    --station auto --aun port=0)

# Tube coprocessor presets, so users can try the second processors (the machine
# config UI has no Tube axis yet). Each is its disc-capable sibling plus a Tube
# coprocessor plugin; both boot to the Tube banner (the DFS ROM carries the Tube
# host code). The 3 MHz / 4 MHz speeds are inherent to the variants. Each
# machine's name takes the CPU and clock from the coprocessor's own report
# (#173), rendering to the preset's title. Generated
# with add_plugin_preset (depends on the coprocessor plugin so it is deployed
# before create-preset resolves --tube-*). The plugin targets exist only when the
# servers are built (src/extensions is configured before src/server).
# Each also fits Hi-BASIC (#341), BASIC assembled at &B800 for the parasite,
# which leaves about 44K for programs where BASIC at &8000 leaves 30K or so:
# Hi-BASIC 3 with the 65C02, Hi-BASIC 4.01 (CMOS) with the 65C102. It goes
# in a free socket below the machine's own BASIC, which stays the default
# language, since Hi-BASIC cannot run in the host and hangs there if the Tube
# is off. *BASIC selects the highest BASIC, and the ROM has no command of its
# own (*HIBASIC runs a disc file of that name), so *FX142 and its slot number
# select it: *FX142,13 on the Model B, *FX142,9 on the B+ 128K (IC62, as slot
# 14 is IC71's, BASIC's own), *FX142,8 on the Master (its internal socket, not
# a MegaROM bank) and *FX142,2 on the Integra-B (BASIC is in slot 3).
if(TARGET beebium_ext_acorn_65c02_plugin)
    add_plugin_preset(model-b beebium_ext_acorn_65c02_plugin
        "model-b-disc-65c02-copro"
        "Model B (Disc), 65C02 Copro (3 MHz)" "1984"
        DESCRIPTION "Model B disc, 65C02 copro (3 MHz), Hi-BASIC 3 (*FX142,13)"
        THUMBNAIL_DELAY 6
        --machine-description "Model B (Disc), {coprocessor-cpu} Copro ({coprocessor-clock})"
        --fdc acorn-1770 --sideways slot=14:type=rom:image=acorn-dfs_2_26.rom
        --sideways slot=13:type=rom:image=acorn-hibasic_3.rom
        --tube-65c02)
endif()
if(TARGET beebium_ext_acorn_65c102_plugin)
    add_plugin_preset(model-b-plus-128k beebium_ext_acorn_65c102_plugin
        "model-b-plus-128k-65c102-copro"
        "Model B+ 128K, 65C102 Copro (4 MHz)" "1986"
        DESCRIPTION "128K B+, 65C102 copro (4 MHz), Hi-BASIC 4.01 (*FX142,9)"
        THUMBNAIL_DELAY 6
        --machine-description "Model B+ 128K, {coprocessor-cpu} Copro ({coprocessor-clock})"
        --sideways slot=9:type=rom:image=acorn-hibasic_4_01.rom
        --tube-65c102)
endif()
# The 6502 Second Processor on the B+ 128K and the Integra-B. An Integra-B
# launched with a coprocessor is seeded *CONFIGURE TUBE (#203), so it boots
# with the Tube in; the disc set-up is model-b-integra-b-disc's.
if(TARGET beebium_ext_acorn_65c02_plugin)
    add_plugin_preset(model-b-plus-128k beebium_ext_acorn_65c02_plugin
        "model-b-plus-128k-65c02-copro"
        "Model B+ 128K, 65C02 Copro (3 MHz)" "1985-06"
        DESCRIPTION "128K B+, 65C02 copro (3 MHz), Hi-BASIC 3 (*FX142,9)"
        THUMBNAIL_DELAY 6
        --machine-description "Model B+ 128K, {coprocessor-cpu} Copro ({coprocessor-clock})"
        --sideways slot=9:type=rom:image=acorn-hibasic_3.rom
        --tube-65c02)
    # The Master Turbo in all but name: the 65C102 on the internal Tube.
    add_plugin_preset(master-128 beebium_ext_acorn_65c102_plugin
        "master-128-65c102-copro"
        "Master 128, internal 65C102 Copro (4 MHz)" "1986"
        DESCRIPTION "Master 128, MOS 3.20, 65C102 copro (4 MHz) on the internal Tube, Hi-BASIC 4.01 (*FX142,8)"
        THUMBNAIL_DELAY 6
        --machine-description "Master 128, internal {coprocessor-cpu} Copro ({coprocessor-clock})"
        --sideways slot=8:type=rom:image=acorn-hibasic_4_01.rom
        --tube-65c102 at=internal-tube)
    add_plugin_preset(model-b-integra-b beebium_ext_acorn_65c02_plugin
        "model-b-integra-b-disc-65c02-copro"
        "Model B with Integra-B (Disc), 65C02 Copro (3 MHz)" "1988"
        DESCRIPTION "Integra-B (IBOS 1.26), 1770 DFS, 65C02 copro (3 MHz), Hi-BASIC 3 (*FX142,2)"
        THUMBNAIL_DELAY 6
        --machine-description "Model B with Integra-B (Disc), {coprocessor-cpu} Copro ({coprocessor-clock})"
        --fdc acorn-1770 --sideways slot=1:type=rom:image=acorn-dfs_2_26.rom
        --sideways slot=2:type=rom:image=acorn-hibasic_3.rom
        --tube-65c02)
endif()
# The Acorn ARM Evaluation System: an ARM1 with 4 MB of its own memory, in
# a box of its own on the Tube cable, so on the Master's external Tube, not
# its internal one. The Executive ROM ships with the plugin. The AES system
# discs are ADFS, so the Model B preset makes ADFS the default filing system:
# ADFS in slot 14 outranks DFS in 13 at Break, BASIC stays in 15, and *DISC
# still selects the DFS. The Master's ADFS is in its MOS.
if(TARGET beebium_ext_aes_plugin)
    add_plugin_preset(model-b beebium_ext_aes_plugin
        "model-b-disc-aes-copro"
        "Model B (Disc), ARM1 Copro (6.67 MHz)" "1986"
        DESCRIPTION "Model B, ADFS + 1770 DFS, ARM Evaluation System: ARM1 copro (6.67 MHz, 4 MB)"
        THUMBNAIL_DELAY 6
        --machine-description "Model B (Disc), {coprocessor-cpu} Copro ({coprocessor-clock})"
        --fdc acorn-1770
        --sideways slot=13:type=rom:image=acorn-dfs_2_26.rom
        --sideways slot=14:type=rom:image=acorn-adfs_1_30.rom
        --tube-aes)
    add_plugin_preset(master-128 beebium_ext_aes_plugin
        "master-128-aes-copro"
        "Master 128, ARM1 Copro (6.67 MHz)" "1986"
        DESCRIPTION "Master 128, MOS 3.20, ARM Evaluation System: ARM1 copro (6.67 MHz, 4 MB) on the external Tube"
        THUMBNAIL_DELAY 6
        --machine-description "Master 128, {coprocessor-cpu} Copro ({coprocessor-clock})"
        --tube-aes)
endif()

# The Acorn 32016 Second Processor preset: a Model B+ 64K with the NS32016 coprocessor on the Tube
# -- 6 MHz, 1 MB and Pandora V2.00, all the plugin's own defaults, so --tube-32016 alone configures
# it -- and a 30 MB hard disc with Panos 1.40 installed. The machine starts at Pandora's prompt with
# ADFS current and the hard disc mounted, so *Panos starts Panos; *DISC selects DFS for floppies.
# ADFS is 1.40, the version made for the 32016 (1.30 loses bytes over the Tube). The MOS offers Break
# to the highest ROM first, so ADFS has to be above DFS: it takes slot 11, the highest that a B+ has a
# socket for (there is no 12 or 13), and DFS moves from there to slot 9. The B+ is the shipped host
# (the brief of 18 Dec 2026); the plugin also runs on a Model B and a Master 128 by flag.
if(TARGET beebium_ext_ns32016_plugin
   AND TARGET beebium_ext_acorn_scsi_plugin
   AND TARGET beebium_ext_scsi_hard_disc_plugin)
    add_plugin_preset(model-b-plus beebium_ext_ns32016_plugin
        "model-b-plus-32016-copro"
        "Model B+, 32016 Copro (6 MHz)" "1985"
        DESCRIPTION "Model B+ 64K, ADFS 1.40 (slot 11) and DFS (slot 9), Acorn 32016 Second Processor: NS32016 copro (6 MHz, 1 MB) with Pandora, and a 30 MB hard disc with Panos 1.40 (*Panos starts it, *DISC selects DFS)"
        THUMBNAIL_DELAY 6
        --machine-description "Model B+, {coprocessor-cpu} Copro ({coprocessor-clock})"
        --sideways slot=9:type=rom:image=acorn-dfs_2_26.rom
        --sideways slot=11:type=rom:image=acorn-adfs_1_40.rom
        --acorn-scsi
        --scsi-hdd scsi-id=0:image=panos-1_40-winchester-30mb.dat:id=disc
        --tube-32016
        EXTRA_DEPENDS
            beebium_ext_acorn_scsi_plugin
            beebium_ext_scsi_hard_disc_plugin)
endif()

# The Large 32016 Second Processor preset: a Model B+ 64K with the Cambridge Workstation's 32016 board
# on the Tube, at 10 MHz with 4 MB (wait auto gives its wait state), and otherwise the 32016 preset
# above: the same slots and the same 30 MB hard disc with Panos 1.40, but ADFS 1.30, the release the
# Workstation shipped, which has the floppy driver that 1.40 lacks. 1.40 was slowed for the 6 MHz
# co-processor; 1.30 is reliable on this board at 8 and 10 MHz with hard and floppy discs, as
# clients/beebium-python-client/tests/ns32016/test_ns32016_acw_adfs_1_30.py shows. It is not an
# ACW 443, whose ROMs, mouse and the rest are a later programme.
if(TARGET beebium_ext_acw32016_plugin
   AND TARGET beebium_ext_acorn_scsi_plugin
   AND TARGET beebium_ext_scsi_hard_disc_plugin)
    add_plugin_preset(model-b-plus beebium_ext_acw32016_plugin
        "model-b-plus-large-32016-copro"
        "Model B+, Large 32016 Copro (10 MHz)" "1985"
        DESCRIPTION "Model B+ 64K, ADFS 1.30 (slot 11), the release the Workstation shipped, and DFS (slot 9), Large 32016 Second Processor: NS32016 copro (10 MHz, 4 MB) with Pandora, and a 30 MB hard disc with Panos 1.40 (*Panos starts it, *DISC selects DFS)"
        THUMBNAIL_DELAY 6
        --machine-description "Model B+, Large {coprocessor-cpu} Copro ({coprocessor-clock})"
        --sideways slot=9:type=rom:image=acorn-dfs_2_26.rom
        --sideways slot=11:type=rom:image=acorn-adfs_1_30.rom
        --acorn-scsi
        --scsi-hdd scsi-id=0:image=panos-1_40-winchester-30mb.dat:id=disc
        --tube-acw-32016 clock=10:ram=4096:wait=auto
        EXTRA_DEPENDS
            beebium_ext_acorn_scsi_plugin
            beebium_ext_scsi_hard_disc_plugin)
endif()

# The Hybrid Music 5000 preset: a B+ 128K with the synthesiser on the 1 MHz
# bus (JIM pages &30-&3F), ready for AMPLE. The AMPLE Nucleus ROM is in slot 4
# and its Help File ROM in slot 5 (both in roms/, extracted from the original
# system disc), and the Music 5000 System Disk in drive 0, carried by the
# preset (copy-on-write per machine, like the L3FS disc). The preset's own
# library (discs/preset-libraries/model-b-plus-128k-music-5000/) carries the
# sixteen Amplinex issues and the music compilation; drive 1 holds Amplinex
# 001 from it, named by its id, and the built-in floppy discs and tapes are
# hidden, so either drive's Library menu offers the Amplinex discs alone. The
# system disc's !BOOT is AMPLE Studio's own runner script, so a power-on (or
# Shift-)Break goes straight into Studio 5000; the B+ 128K's sideways RAM
# banks stay free for AMPLE. See packaging/discs/music5000-parts/PROVENANCE.md.
if(TARGET beebium_ext_hybrid_music_5000_plugin)
    add_plugin_preset(model-b-plus-128k beebium_ext_hybrid_music_5000_plugin
        "model-b-plus-128k-music-5000"
        "B+ 128K, Music 5000" "1986"
        DESCRIPTION "128K Model B+, Hybrid Music 5000, AMPLE Studio 5000 and Amplinex discs"
        THUMBNAIL_DELAY 30
        --auto-boot
        --sideways slot=4:type=rom:image=hybrid-ample_1_00.rom
        --sideways slot=5:type=rom:image=hybrid-anhf.rom
        --floppy 0:hybrid-music-5000-system-4.ssd
        --floppy 1:amplinex_001
        --hide-builtin-library floppy-disc,tape
        --hybrid-music-5000)
endif()

# AMX Mouse preset: a Model B disc machine with the mouse in its user port and
# the AMX Super ROM 3.41 in slot 13, below DFS, so *POINTER ON, Ctrl-Break and
# *ART draw at once. The Master has no AMX preset: the Super Art Master disc
# carries its own driver and expects no AMX ROM fitted. The plugin target exists
# only when the servers are built.
if(TARGET beebium_ext_amx_mouse_plugin)
    add_plugin_preset(model-b beebium_ext_amx_mouse_plugin
        "model-b-disc-amx-mouse"
        "Model B (Disc), AMX Mouse" "1985"
        DESCRIPTION "32K Model B, 1770 DFS, AMX Mouse with Super ROM 3.41"
        --fdc acorn-1770
        --sideways slot=14:type=rom:image=acorn-dfs_2_26.rom
        --sideways slot=13:type=rom:image=amx-super-rom_3_41.rom
        --amx-mouse)
endif()

# Econet-over-Piconet preset. Piconet is a plugin, so this uses add_plugin_preset
# (depends on the plugin so it is deployed before create-preset resolves
# --piconet). No device_path is baked in: the extension discovers the connected
# Piconet at boot, and on a host with none attached it boots cleanly with no
# network (create-preset generation and the thumbnail capture never need the
# device). Slot layout matches the AUN preset: ANFS(14) outranks DFS(13) so
# ANFS is the default filing system, BASIC stays in slot 15.
if(TARGET beebium_ext_piconet_plugin)
    add_plugin_preset(model-b beebium_ext_piconet_plugin
        "model-b-disc-eco-81"
        "Station 81 (Piconet, Model B)" "1985"
        DESCRIPTION "Econet via Piconet USB, ANFS + DFS"
        --machine-description "Station {econet-station} (Piconet, Model B)"
        --fdc acorn-1770
        --sideways slot=13:type=rom:image=acorn-dfs_2_26.rom
        --sideways slot=14:type=rom:image=acorn-anfs_4_18.rom
        --station 81 --piconet)
endif()

# Acorn Level 3 File Server preset. A full server machine: a 65C02 second
# processor (3 MHz) runs the L3FS software off a bundled SCSI hard disc, with
# ADFS as the DEFAULT filing system (ANFS in slot 9, ADFS in the higher-priority
# slot 10) so the machine boots into ADFS to load the server, ANFS present for
# the Econet side, station 254 (the conventional file-server station) over AUN
# so clients find it via _aun._udp discovery, and the RTC in its L3-v1.26 layout
# for date/time. The disc image is referenced by its bare, version-named
# filename and copied into each launch's machine directory (see DiscPaths);
# the shipped master is never modified. Needs the SCSI adapter + hard-disc + RTC
# plugins deployed before create-preset/capture run, hence EXTRA_DEPENDS; the
# disc it names is depended on automatically. Advertising (--advertise) is a
# launch-time flag, not preset config, so the launcher enables mDNS
# advertisement, not the preset.
if(TARGET beebium_ext_acorn_65c02_plugin
   AND TARGET beebium_ext_acorn_scsi_plugin
   AND TARGET beebium_ext_scsi_hard_disc_plugin
   AND TARGET beebium_ext_acorn_rtc_plugin)
    add_plugin_preset(model-b beebium_ext_acorn_65c02_plugin
        "model-b-l3fs-aun"
        "Station 254 (L3 File Server, Model B)" "1985"
        DESCRIPTION "Level 3 File Server: ADFS + ANFS, SCSI disc, 65C02 copro"
        # The image auto-starts the file server on boot (its !BOOT chains a
        # soft-key StartFS), so --auto-boot lets a cold boot reach a SERVING
        # server unattended; the thumbnail then captures "Starting - Ready".
        # THUMBNAIL_DELAY covers the parasite's SCSI bitmap read + FS start.
        THUMBNAIL_DELAY 30
        --machine-description "L3 File Server, station {econet-station}"
        --auto-boot
        --fdc acorn-1770
        --sideways slot=9:type=rom:image=acorn-anfs_4_18.rom
        --sideways slot=10:type=rom:image=acorn-adfs_1_30.rom
        # port=0: OS-ephemeral UDP port (not fixed 32768) so this server and a
        # client station (both AUN) coexist on one host with no bind conflict;
        # the real bound port is advertised over _aun._udp for mDNS discovery.
        --station 254 --aun port=0
        # The clock has an id so that the capture can start it at a fixed time
        # (CAPTURE_ARGS below) without the preset doing so.
        --acorn-rtc id=clock:layout=7bit-year-in-r7
        --acorn-scsi
        # The disc has an id so that a machine made from the preset can be
        # given another image in its place (--scsi-hdd id=disc:image=...).
        --scsi-hdd scsi-id=0:image=l3fs-v1_26c.dat:id=disc
        --tube-65c02
        EXTRA_DEPENDS
            beebium_ext_acorn_scsi_plugin
            beebium_ext_scsi_hard_disc_plugin
            beebium_ext_acorn_rtc_plugin
        # The file server shows the clock's date and time once ready.
        CAPTURE_ARGS --acorn-rtc id=clock:time=1985-03-15T1030)
endif()

# Install rules
install(TARGETS beebium-server
    RUNTIME DESTINATION bin
)
# The models' names, as in the build tree (above): relative symlinks on Linux
# and macOS, made under DESTDIR as CPack's DEB and RPM stages need. On Windows
# the launchers install themselves to bin/ (windows/model_launchers.cmake).
if(NOT WIN32)
    install(CODE "
        foreach(model ${BEEBIUM_SERVER_MODELS})
            set(link_filepath \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/bin/beebium-\${model}\")
            message(STATUS \"Installing: \${link_filepath} -> beebium-server\")
            file(REMOVE \"\${link_filepath}\")
            file(CREATE_LINK beebium-server \"\${link_filepath}\" SYMBOLIC)
        endforeach()
    ")
endif()
install(DIRECTORY ${BEEBIUM_ROM_DIR}/
    DESTINATION share/beebium/roms
    FILES_MATCHING PATTERN "*.rom" PATTERN "*.json"
)
install(DIRECTORY ${PRESETS_OUTPUT_DIR}/
    DESTINATION share/beebium/presets
    FILES_MATCHING
        PATTERN "*.beebium-preset"
)
install(DIRECTORY ${BLANK_DISCS_SRC_DIR}/
    DESTINATION share/beebium/blank-discs
)
# The floppy disc library, its masters read-only (a user's writes go to their
# own working copy, never here).
install(DIRECTORY ${FLOPPY_LIBRARY_STAGE_DIRPATH}/
    DESTINATION share/beebium/discs/library
    FILE_PERMISSIONS OWNER_READ GROUP_READ WORLD_READ
)
install(DIRECTORY ${TAPE_LIBRARY_STAGE_DIRPATH}/
    DESTINATION share/beebium/tapes/library
    FILE_PERMISSIONS OWNER_READ GROUP_READ WORLD_READ
)
install(DIRECTORY ${BLANK_HARD_DISCS_SRC_DIR}/
    DESTINATION share/beebium/blank-hard-discs
    FILES_MATCHING PATTERN "*.dat.gz" PATTERN "*.dsc"
)
install(DIRECTORY ${BLANK_TAPES_SRC_DIR}/
    DESTINATION share/beebium/blank-tapes
    FILES_MATCHING PATTERN "*.uef"
)
