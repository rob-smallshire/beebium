// Copyright 2026 Robert Smallshire <robert@smallshire.org.uk>
//
// This file is part of Beebium.
//
// Beebium is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. Beebium is distributed in the hope that it will
// be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
// FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
// You should have received a copy of the GNU General Public License along with Beebium.
// If not, see <https://www.gnu.org/licenses/>.

// The function Beebium's loader looks for when it loads the Acorn 32016 Co-Processor plugin: it
// makes the extension and hands it the manifest. At the top of the folder, as Beebium's own
// coprocessors have it.

#include "Acorn32016Extension.hpp"

#include <beebium/extension/Extension.hpp>
#include <beebium/extension/ExtensionManifest.hpp>

extern "C" {
// Makes the extension and hands it the plugin's manifest; Beebium owns what it returns.
BEEBIUM_PLUGIN_EXPORT
beebium::Extension* beebium_create_extension(const beebium::ExtensionManifest& manifest) {
    auto* extension = new Acorn32016Extension();
    extension->set_manifest(manifest);
    return extension;
}
}
