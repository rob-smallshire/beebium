# AMX Mouse extension: a three-button quadrature mouse in the user port (#211).

# The extension is header-only; the unit tests construct it directly.
add_library(beebium_ext_amx_mouse INTERFACE)

target_include_directories(beebium_ext_amx_mouse
    INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(beebium_ext_amx_mouse
    INTERFACE
        beebium_core
)

# Shared library (the plugin), which links only the extension-API surface.
if(BEEBIUM_BUILD_SERVICE)
    add_library(beebium_ext_amx_mouse_plugin SHARED
        plugin_entry.cpp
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
