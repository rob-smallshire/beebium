# AMX Mouse extension: a three-button quadrature mouse in the user port (#211).

# Static library -- linked by the unit test, which constructs the extension
# directly.
add_library(beebium_ext_amx_mouse STATIC
    AmxMouseExtension.cpp
)

target_include_directories(beebium_ext_amx_mouse
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(beebium_ext_amx_mouse
    PUBLIC
        beebium_core
)

# Shared library (the plugin). The quadrature engine and the wiring are
# header-only, so it links only the extension-API surface.
if(BEEBIUM_BUILD_SERVICE)
    add_library(beebium_ext_amx_mouse_plugin SHARED
        AmxMouseExtension.cpp
        plugin_entry.cpp
    )

    target_include_directories(beebium_ext_amx_mouse_plugin
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
    )

    target_link_libraries(beebium_ext_amx_mouse_plugin
        PRIVATE
            beebium_extension_api
    )

    set_target_properties(beebium_ext_amx_mouse_plugin PROPERTIES
        PREFIX ""
        OUTPUT_NAME "amx-mouse"
    )

    beebium_finalize_plugin(TARGET beebium_ext_amx_mouse_plugin NAME amx-mouse)
endif()
