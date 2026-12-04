# Marconi RB2 Tracker Ball extension: a quadrature tracker ball in the user port (#211).

# The extension is header-only; the unit tests construct it directly.
add_library(beebium_ext_marconi_rb2_trackerball INTERFACE)

target_include_directories(beebium_ext_marconi_rb2_trackerball
    INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(beebium_ext_marconi_rb2_trackerball
    INTERFACE
        beebium_core
)

# Shared library (the plugin), which links only the extension-API surface.
if(BEEBIUM_BUILD_SERVICE)
    add_library(beebium_ext_marconi_rb2_trackerball_plugin SHARED
        plugin_entry.cpp
    )

    target_link_libraries(beebium_ext_marconi_rb2_trackerball_plugin
        PRIVATE
            beebium_extension_api
    )

    set_target_properties(beebium_ext_marconi_rb2_trackerball_plugin PROPERTIES
        PREFIX ""
        OUTPUT_NAME "marconi-rb2-trackerball"
    )

    beebium_finalize_plugin(TARGET beebium_ext_marconi_rb2_trackerball_plugin NAME marconi-rb2-trackerball)
endif()
