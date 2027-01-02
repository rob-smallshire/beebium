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

#ifndef BEEBIUM_LINUX_SERVERS_CORE_CLI_HPP
#define BEEBIUM_LINUX_SERVERS_CORE_CLI_HPP

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace beebium::linux_client {

// What a run-to-completion subcommand produced.
struct CliResult {
    bool started = false;  // false: the executable could not be run at all
    int exit_code = -1;
    QByteArray standard_output;
    QString standard_error;  // the server's own words, for a failure (3.4)

    bool ok() const { return started && exit_code == 0; }
};

// Runs server subcommands for work with no running machine: listings,
// descriptions, thumbnails (client specification 5, "the CLI and gRPC
// split"). Asynchronous: the GUI thread never waits on a process.
class CoreCli : public QObject {
    Q_OBJECT

public:
    using Done = std::function<void(const CliResult&)>;

    using QObject::QObject;

    // Run `executable_filepath arguments...`; `done` runs on this object's
    // thread once it has exited, or failed to start, or after `timeout_ms`.
    void run(const QString& executable_filepath, const QStringList& arguments, Done done,
             int timeout_ms = 30000);
};

// One row of `list-presets --format jsonl`.
struct PresetListing {
    QString id;
    QString name;
    QString source;  // "system" (built-in) or "user"
    QString model;   // "model-b": the server executable is beebium-<model>
    QString description;
    QString release_date;
    QString filepath;
    bool has_thumbnail = false;
    // The server's plainest machine of its model or board, listed before
    // the other built-ins (5.1). Absent from the row means not.
    bool base = false;
    // The server's index for the catalogue's search (5.1): each facet's key
    // and its values, one for an exclusive facet, any number for a set
    // facet; and its keywords. The client classifies nothing itself.
    std::vector<std::pair<QString, QStringList>> facets;
    QStringList keywords;

    bool built_in() const { return source == QLatin1String("system"); }
};

// Parse the listing. A line that is not a preset is skipped.
std::vector<PresetListing> parse_preset_listing(const QByteArray& jsonl);

// The host's serial ports' paths from `list-serial-ports --format jsonl`,
// the values a "serial-ports" parameter offers. A line without one is skipped.
QStringList parse_serial_ports(const QByteArray& jsonl);

// `describe-machine --format jsonl`, for Open (5.3).
struct MachineDescription {
    QString machine_dirpath;
    QString name;
    QString description;
    QString uuid;
    QString model;
    // The model's display name ("BBC Master 128"), empty from a server
    // that does not give it.
    QString model_name;
    QString preset;
    QString created;
    QString last_used;
    QString thumbnail_filepath;
    // Whether a server holds the machine's lock, and its pid when the lock
    // names one.
    bool locked = false;
    std::optional<qint64> locked_by_pid;

    bool running() const { return locked; }
    bool operator==(const MachineDescription&) const = default;
};

// Nullopt unless the output describes a machine (dirpath, uuid and model).
std::optional<MachineDescription> parse_machine_description(const QByteArray& jsonl);

// One row of `list-disc-formats`: the formats a server loads, so a file
// picker offers exactly those and the client keeps no list of its own.
struct DiscFormat {
    QString name;
    QString kind;  // "floppy" or "hard-disc"
    QStringList extensions;  // lower case, without the dot: "ssd"
};

std::vector<DiscFormat> parse_disc_formats(const QByteArray& jsonl);
// The extensions of every format of a kind, for a file dialog's filter.
QStringList disc_extensions(const std::vector<DiscFormat>& formats, const QString& kind);

// `describe-rom`: a sideways ROM image's header, for its title in place of
// its file name.
struct RomDescription {
    bool recognised = false;
    QString title;
    QString version;
    QStringList kinds;  // the ROM's roles: "language", "service", "romfs"

    // "<title> <version>", or the title alone; empty when unrecognised.
    QString display_title() const;
    // The roles as shown: verbatim, but "romfs" as "ROMFS".
    QStringList display_kinds() const;
};

// Nullopt unless the output is a ROM's description.
std::optional<RomDescription> parse_rom_description(const QByteArray& json);

// One row of `list-library rom --format jsonl` for a draft's options
// (client specification 5.10): the server's verdict for the machine being
// built, and the socket the ROM is for, which alone decides which picker
// offers it.
struct RomLibraryItem {
    QString id;  // what a sideways entry's image or mos_image_uri takes
    QString title;
    QString description;
    QString socket;  // "mos", "sideways", "phrom", "cartridge"; empty when not given
    int parts = 1;   // more for a set, fitted into adjacent banks
    bool usable = false;
    QString reason;
    bool from_preset = false;  // the machine's own library's, from its preset
    // Unusable only for hardware or configuration the draft could still
    // gain (a coprocessor, an extension, a disc controller): the server's
    // verdict, never read from the reason (client specification 5.10).
    bool could_fit = false;

    bool is_set() const { return parts > 1; }
};

// The arguments that list the ROM library for a draft written as a preset
// file, from the ROM directory given or the server's own when empty.
QStringList rom_library_arguments(const QString& draft_filepath, const QString& rom_dirpath);

// One of the server's blank hard disc templates (9.3.1): its label, which
// create-hard-disc takes, and the size of the image it makes.
struct BlankHardDisc {
    QString label;
    qint64 size_bytes = 0;
};

// list-blank-hard-discs, as rows of JSON.
QStringList blank_hard_discs_arguments();
// The listing's templates, in its order; any other line is skipped.
std::vector<BlankHardDisc> parse_blank_hard_discs(const QByteArray& jsonl);
// create-hard-disc: the .dat at the destination and the .dsc beside it,
// replacing them only when overwrite is given.
QStringList create_hard_disc_arguments(const QString& label, const QString& destination_filepath,
                                       bool overwrite);
// Why a disc could not be created, by create-hard-disc's exit code: a
// sentence, then the server's own words when it gave any (3.4).
QStringList created_disc_failure(const CliResult& result);
// The listing's ROM rows; any other line is skipped.
std::vector<RomLibraryItem> parse_rom_library(const QByteArray& jsonl);
// What a picker for the socket offers: the usable items for it, by title
// ignoring case, the unusable dropped.
std::vector<RomLibraryItem> offered_roms(const std::vector<RomLibraryItem>& items, const QString& socket);
// What a picker for the socket withholds but counts: the items other
// hardware would make fit, by title ignoring case. The ones this model can
// never take are not among them.
std::vector<RomLibraryItem> withheld_roms(const std::vector<RomLibraryItem>& items, const QString& socket);
// An item by its id, usable or not; null for none.
const RomLibraryItem* find_rom(const std::vector<RomLibraryItem>& items, const QString& id);

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_SERVERS_CORE_CLI_HPP
