// Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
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

#include "servers/CoreCli.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTimer>

#include <algorithm>
#include <memory>

namespace beebium::linux_client {

void CoreCli::run(const QString& executable_filepath, const QStringList& arguments, Done done,
                  int timeout_ms) {
    auto* process = new QProcess(this);
    auto finished = std::make_shared<bool>(false);
    const auto finish = [process, done, finished](CliResult result) {
        if (*finished) {
            return;
        }
        *finished = true;
        result.standard_output = process->readAllStandardOutput();
        result.standard_error = QString::fromUtf8(process->readAllStandardError()).trimmed();
        process->deleteLater();
        done(result);
    };
    connect(process, &QProcess::finished, this, [finish](int exit_code, QProcess::ExitStatus status) {
        CliResult result;
        result.started = true;
        result.exit_code = status == QProcess::NormalExit ? exit_code : -1;
        finish(result);
    });
    connect(process, &QProcess::errorOccurred, this, [process, finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            CliResult result;
            result.standard_error = process->errorString();
            finish(result);
        }
    });
    QTimer::singleShot(timeout_ms, process, [process, finish] {
        process->kill();
        CliResult result;
        result.started = true;
        result.exit_code = -1;
        finish(result);
    });
    process->start(executable_filepath, arguments);
}

QString RomDescription::display_title() const {
    if (!recognised || title.isEmpty()) {
        return {};
    }
    return version.isEmpty() ? title : title + QLatin1Char(' ') + version;
}

QStringList RomDescription::display_kinds() const {
    QStringList shown;
    for (const QString& kind : kinds) {
        shown << (kind == QLatin1String("romfs") ? QStringLiteral("ROMFS") : kind);
    }
    return shown;
}

std::optional<RomDescription> parse_rom_description(const QByteArray& json) {
    const QJsonObject row = QJsonDocument::fromJson(json).object();
    if (!row.contains(QStringLiteral("recognised"))) {
        return std::nullopt;
    }
    RomDescription rom;
    rom.recognised = row.value(QStringLiteral("recognised")).toBool();
    rom.title = row.value(QStringLiteral("title")).toString();
    rom.version = row.value(QStringLiteral("version")).toString();
    for (const QJsonValue kind : row.value(QStringLiteral("kinds")).toArray()) {
        if (kind.isString()) {
            rom.kinds << kind.toString();
        }
    }
    return rom;
}

QStringList parse_serial_ports(const QByteArray& jsonl) {
    QStringList paths;
    for (const QByteArray& line : jsonl.split('\n')) {
        const QJsonObject row = QJsonDocument::fromJson(line).object();
        const QString path = row.value(QStringLiteral("path")).toString();
        if (!path.isEmpty()) {
            paths << path;
        }
    }
    return paths;
}

std::vector<PresetListing> parse_preset_listing(const QByteArray& jsonl) {
    std::vector<PresetListing> presets;
    for (const QByteArray& line : jsonl.split('\n')) {
        const QJsonObject row = QJsonDocument::fromJson(line).object();
        if (row.isEmpty() || !row.contains(QStringLiteral("id")) ||
            !row.contains(QStringLiteral("model"))) {
            continue;
        }
        PresetListing preset;
        preset.id = row.value(QStringLiteral("id")).toString();
        preset.name = row.value(QStringLiteral("name")).toString(preset.id);
        preset.source = row.value(QStringLiteral("source")).toString();
        preset.model = row.value(QStringLiteral("model")).toString();
        preset.description = row.value(QStringLiteral("description")).toString();
        preset.release_date = row.value(QStringLiteral("release_date")).toString();
        preset.filepath = row.value(QStringLiteral("filepath")).toString();
        preset.has_thumbnail = row.value(QStringLiteral("thumbnail")).toBool();
        preset.base = row.value(QStringLiteral("base")).toBool();
        const QJsonObject facets = row.value(QStringLiteral("facets")).toObject();
        for (auto it = facets.begin(); it != facets.end(); ++it) {
            QStringList values;
            if (it.value().isString()) {
                values << it.value().toString();
            }
            for (const QJsonValue value : it.value().toArray()) {
                if (value.isString()) {
                    values << value.toString();
                }
            }
            preset.facets.emplace_back(it.key(), values);
        }
        for (const QJsonValue keyword : row.value(QStringLiteral("keywords")).toArray()) {
            if (keyword.isString()) {
                preset.keywords << keyword.toString();
            }
        }
        presets.push_back(preset);
    }
    return presets;
}

std::vector<DiscFormat> parse_disc_formats(const QByteArray& jsonl) {
    std::vector<DiscFormat> formats;
    for (const QByteArray& line : jsonl.split('\n')) {
        const QJsonObject row = QJsonDocument::fromJson(line).object();
        if (row.isEmpty() || !row.value(QStringLiteral("extensions")).isArray()) {
            continue;
        }
        DiscFormat format;
        format.name = row.value(QStringLiteral("name")).toString();
        format.kind = row.value(QStringLiteral("kind")).toString();
        for (const auto& extension : row.value(QStringLiteral("extensions")).toArray()) {
            QString text = extension.toString().toLower();
            if (text.startsWith(QLatin1Char('.'))) {
                text.remove(0, 1);
            }
            if (!text.isEmpty()) {
                format.extensions << text;
            }
        }
        formats.push_back(format);
    }
    return formats;
}

QStringList disc_extensions(const std::vector<DiscFormat>& formats, const QString& kind) {
    QStringList extensions;
    for (const auto& format : formats) {
        if (format.kind == kind) {
            extensions << format.extensions;
        }
    }
    extensions.removeDuplicates();
    return extensions;
}

std::optional<MachineDescription> parse_machine_description(const QByteArray& jsonl) {
    for (const QByteArray& line : jsonl.split('\n')) {
        const QJsonObject row = QJsonDocument::fromJson(line).object();
        const auto text = [&row](const char* key) {
            return row.value(QString::fromLatin1(key)).toString();
        };
        MachineDescription machine;
        machine.machine_dirpath = text("machine_dirpath");
        machine.name = text("name");
        machine.description = text("description");
        machine.uuid = text("uuid");
        machine.model = text("model");
        machine.model_name = text("model_name");
        machine.preset = text("preset");
        machine.created = text("created");
        machine.last_used = text("last_used");
        machine.thumbnail_filepath = text("thumbnail_filepath");
        // Present and null: running, by a process that cannot be named.
        machine.locked = row.contains(QStringLiteral("locked_by_pid"));
        if (row.value(QStringLiteral("locked_by_pid")).isDouble()) {
            machine.locked_by_pid =
                static_cast<qint64>(row.value(QStringLiteral("locked_by_pid")).toDouble());
        }
        if (!machine.machine_dirpath.isEmpty() && !machine.uuid.isEmpty() &&
            !machine.model.isEmpty()) {
            return machine;
        }
    }
    return std::nullopt;
}

QStringList rom_library_arguments(const QString& draft_filepath, const QString& rom_dirpath) {
    QStringList arguments{QStringLiteral("--format"), QStringLiteral("jsonl"),
                          QStringLiteral("list-library"), QStringLiteral("rom"),
                          QStringLiteral("--preset"), draft_filepath};
    if (!rom_dirpath.isEmpty()) {
        arguments << QStringLiteral("--rom-dir") << rom_dirpath;
    }
    return arguments;
}

QStringList blank_hard_discs_arguments() {
    return {QStringLiteral("--format"), QStringLiteral("jsonl"), QStringLiteral("list-blank-hard-discs")};
}

std::vector<BlankHardDisc> parse_blank_hard_discs(const QByteArray& jsonl) {
    std::vector<BlankHardDisc> blanks;
    for (const QByteArray& line : jsonl.split('\n')) {
        const QJsonObject row = QJsonDocument::fromJson(line).object();
        const QString label = row.value(QStringLiteral("label")).toString();
        if (!label.isEmpty()) {
            blanks.push_back({label, static_cast<qint64>(row.value(QStringLiteral("size_bytes")).toDouble())});
        }
    }
    return blanks;
}

QStringList create_hard_disc_arguments(const QString& label, const QString& destination_filepath,
                                       bool overwrite) {
    QStringList arguments{QStringLiteral("create-hard-disc"), label, destination_filepath};
    if (overwrite) {
        arguments << QStringLiteral("--overwrite");
    }
    return arguments;
}

QStringList created_disc_failure(const CliResult& result) {
    // create-disc's exit codes, which create-hard-disc shares.
    constexpr int EX_USAGE = 64;
    constexpr int EX_NOINPUT = 66;
    constexpr int EX_CANTCREAT = 73;
    constexpr int EX_IOERR = 74;
    QStringList lines;
    switch (result.started ? result.exit_code : -1) {
    case EX_NOINPUT: lines << QObject::tr("That blank hard disc template is not available."); break;
    case EX_CANTCREAT: lines << QObject::tr("A file already exists there."); break;
    case EX_IOERR: lines << QObject::tr("The hard disc could not be written."); break;
    case EX_USAGE: lines << QObject::tr("That name has the wrong file extension for a hard disc."); break;
    default: lines << QObject::tr("The hard disc could not be created."); break;
    }
    if (!result.started) {
        lines << QObject::tr("The server could not be run.");
        return lines;
    }
    QString words = result.standard_error.trimmed();
    if (words.startsWith(QLatin1String("Error: "))) {
        words = words.mid(7);
    }
    if (!words.isEmpty()) {
        lines << words;
    }
    return lines;
}

std::vector<RomLibraryItem> parse_rom_library(const QByteArray& jsonl) {
    std::vector<RomLibraryItem> items;
    for (const QByteArray& line : jsonl.split('\n')) {
        const QJsonObject row = QJsonDocument::fromJson(line).object();
        if (row.value(QStringLiteral("kind")).toString() != QLatin1String("rom") ||
            row.value(QStringLiteral("id")).toString().isEmpty()) {
            continue;
        }
        RomLibraryItem item;
        item.id = row.value(QStringLiteral("id")).toString();
        item.title = row.value(QStringLiteral("title")).toString();
        item.description = row.value(QStringLiteral("description")).toString();
        item.socket = row.value(QStringLiteral("socket")).toString();
        // A count, or the parts' file names.
        const QJsonValue parts = row.value(QStringLiteral("parts"));
        if (parts.isDouble()) {
            item.parts = std::max(1, parts.toInt());
        } else if (parts.isArray() && !parts.toArray().isEmpty()) {
            item.parts = static_cast<int>(parts.toArray().size());
        }
        item.usable = row.value(QStringLiteral("usable")).toBool();
        item.reason = row.value(QStringLiteral("reason")).toString();
        item.from_preset = row.value(QStringLiteral("origin")).toString() == QLatin1String("preset");
        item.could_fit = row.value(QStringLiteral("could_fit")).toBool();
        items.push_back(item);
    }
    return items;
}

namespace {

bool before_by_title(const RomLibraryItem& a, const RomLibraryItem& b) {
    const int order = a.title.compare(b.title, Qt::CaseInsensitive);
    return order != 0 ? order < 0 : a.id < b.id;
}

}  // namespace

std::vector<RomLibraryItem> offered_roms(const std::vector<RomLibraryItem>& items, const QString& socket) {
    std::vector<RomLibraryItem> offered;
    for (const auto& item : items) {
        if (item.usable && !item.socket.isEmpty() && item.socket == socket) {
            offered.push_back(item);
        }
    }
    std::stable_sort(offered.begin(), offered.end(), [](const RomLibraryItem& a, const RomLibraryItem& b) {
        if (a.from_preset != b.from_preset) {
            return a.from_preset;
        }
        return before_by_title(a, b);
    });
    return offered;
}

std::vector<RomLibraryItem> withheld_roms(const std::vector<RomLibraryItem>& items, const QString& socket) {
    std::vector<RomLibraryItem> withheld;
    for (const auto& item : items) {
        if (!item.usable && item.could_fit && !item.socket.isEmpty() && item.socket == socket) {
            withheld.push_back(item);
        }
    }
    std::stable_sort(withheld.begin(), withheld.end(), before_by_title);
    return withheld;
}

const RomLibraryItem* find_rom(const std::vector<RomLibraryItem>& items, const QString& id) {
    for (const auto& item : items) {
        if (item.id == id) {
            return &item;
        }
    }
    return nullptr;
}

}  // namespace beebium::linux_client
