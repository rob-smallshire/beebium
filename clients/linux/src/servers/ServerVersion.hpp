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

#ifndef BEEBIUM_LINUX_SERVERS_SERVER_VERSION_HPP
#define BEEBIUM_LINUX_SERVERS_SERVER_VERSION_HPP

#include <QByteArray>
#include <QString>

namespace beebium::linux_client {

// Which server this is: its version ("0.29.0") and its build identity
// ("d0f1d9bf, 2026-12-05", or "unknown" for a build outside a checkout).
// Either is empty when the server did not say.
struct ServerBuild {
    QString version;
    QString build_id;
};

// What `beebium-server --version` printed: "beebium-server 0.29.0
// (d0f1d9bf, 2026-12-05)", the build identity missing from servers older
// than #334. Anything else gives an empty build.
ServerBuild parse_server_version_output(const QByteArray& standard_output);

// The client's sentence when a server is not its own version (4.2a): "This
// server is Beebium 0.28.1; this app is 0.29.0.", an empty server version
// (a server too old to say) read as "an older version of Beebium". Empty
// when the versions are the same.
QString server_version_notice(const QString& server_version, const QString& client_version);

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_SERVERS_SERVER_VERSION_HPP
