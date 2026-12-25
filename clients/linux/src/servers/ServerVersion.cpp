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

#include "servers/ServerVersion.hpp"

#include <QCoreApplication>
#include <QRegularExpression>

namespace beebium::linux_client {

ServerBuild parse_server_version_output(const QByteArray& standard_output) {
    static const QRegularExpression line(
        QStringLiteral(R"(^beebium-server (\S+)(?: \((.*)\))?\s*$)"),
        QRegularExpression::MultilineOption);
    const auto match = line.match(QString::fromUtf8(standard_output));
    if (!match.hasMatch()) {
        return {};
    }
    return {match.captured(1), match.captured(2)};
}

QString server_version_notice(const QString& server_version, const QString& client_version) {
    if (server_version == client_version) {
        return {};
    }
    if (server_version.isEmpty()) {
        return QCoreApplication::translate(
                   "ServerVersion", "This server is an older version of Beebium; this app is %1.")
            .arg(client_version);
    }
    return QCoreApplication::translate("ServerVersion", "This server is Beebium %1; this app is %2.")
        .arg(server_version, client_version);
}

}  // namespace beebium::linux_client
