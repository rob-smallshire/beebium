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

#ifndef BEEBIUM_LINUX_APP_CONFIGURATION_STORAGE_SECTION_HPP
#define BEEBIUM_LINUX_APP_CONFIGURATION_STORAGE_SECTION_HPP

#include "app/NewMachineDialog.hpp"
#include "preset/HardDiscsDraft.hpp"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QToolButton;
class QVBoxLayout;

namespace beebium::linux_client {

class DiagnosticLine;

// The configuration editor's Storage section (client specification 5.2,
// 9), as the macOS client's: the cassette's tape where the schema reports a
// cassette, then the disc controller in its socket, from the schema's
// options, and a floppy drive's disc for each drive while a controller is
// fitted. Images are written as file:// URIs, which the server reads for a
// tape as for a disc.
class StorageSection : public ConfigurationSection {
    Q_OBJECT

public:
    explicit StorageSection(NewMachineDialog& dialog);

    SidebarMode mode() const override { return SidebarMode::storage; }
    // The drives, and the hard discs and their adapters.
    bool changed() const override;
    void reload() override;
    void set_diagnostics(const std::vector<PresetDiagnostic>& diagnostics) override;

    // The Cassette row, above the drives (9.0).
    QWidget* cassette_row() const { return cassette_row_; }
    QLabel* cassette_label() const { return cassette_label_; }
    QLineEdit* tape_field() const { return tape_field_; }
    QPushButton* tape_browse() const { return tape_browse_; }
    QPushButton* tape_clear() const { return tape_clear_; }
    // As a drop of these files on the row would go: one tape, written.
    void drop_tape(const QStringList& paths);

    QComboBox* controller() const { return controller_; }
    int drive_count() const { return static_cast<int>(drives_.size()); }
    QLineEdit* drive_field(int drive) const { return drives_.at(static_cast<std::size_t>(drive)).field; }
    QPushButton* drive_browse(int drive) const {
        return drives_.at(static_cast<std::size_t>(drive)).browse;
    }
    QPushButton* drive_clear(int drive) const { return drives_.at(static_cast<std::size_t>(drive)).clear; }

    // The Hard discs group, where the model can take them.
    QWidget* hard_discs() const { return hard_discs_; }
    QPushButton* add_disc() const { return add_disc_; }
    int disc_count() const { return static_cast<int>(discs_.size()); }
    QComboBox* disc_id(int disc) const { return disc_row(disc).id; }
    QComboBox* disc_unit(int disc) const { return disc_row(disc).unit; }
    QLabel* disc_duplicate(int disc) const { return disc_row(disc).duplicate; }
    QComboBox* disc_adapter(int disc) const { return disc_row(disc).adapter; }
    QLineEdit* disc_field(int disc) const { return disc_row(disc).field; }
    QPushButton* disc_browse(int disc) const { return disc_row(disc).browse; }
    QPushButton* disc_clear(int disc) const { return disc_row(disc).clear; }
    QToolButton* disc_remove(int disc) const { return disc_row(disc).remove; }

private:
    struct Drive {
        QWidget* row = nullptr;
        QLineEdit* field = nullptr;
        QPushButton* browse = nullptr;
        QPushButton* clear = nullptr;
        DiagnosticLine* diagnostic = nullptr;
    };
    struct DiscRow {
        HardDisc disc;
        QWidget* row = nullptr;
        QComboBox* id = nullptr;
        QComboBox* unit = nullptr;
        QLabel* duplicate = nullptr;
        QComboBox* adapter = nullptr;
        QLineEdit* field = nullptr;
        QPushButton* browse = nullptr;
        QPushButton* clear = nullptr;
        QToolButton* remove = nullptr;
        DiagnosticLine* diagnostic = nullptr;
    };
    const DiscRow& disc_row(int disc) const { return discs_.at(static_cast<std::size_t>(disc)); }
    void show_hard_discs();
    void disc_edited();
    // Make a blank hard disc from a template, and put it in the row (9.3.1).
    void new_blank_hard_disc(const HardDisc& disc, const QString& label);
    bool controller_fitted() const;
    void set_image(int drive, const QString& path);
    void set_tape(const QString& path);
    bool eventFilter(QObject* watched, QEvent* event) override;

    NewMachineDialog& dialog_;
    QWidget* cassette_row_;
    QLabel* cassette_label_;
    QLineEdit* tape_field_;
    QPushButton* tape_browse_;
    QPushButton* tape_clear_;
    DiagnosticLine* tape_diagnostic_;
    std::vector<std::string> tape_types_;
    QWidget* controller_row_;
    QComboBox* controller_;
    QLabel* controller_description_;
    DiagnosticLine* controller_diagnostic_;
    QVBoxLayout* drives_layout_;
    std::vector<Drive> drives_;
    std::vector<SchemaFdcOption> options_;
    std::unique_ptr<HardDiscsDraft> hard_disc_draft_;
    QWidget* hard_discs_;
    QPushButton* add_disc_;
    QLabel* no_discs_;
    QVBoxLayout* discs_layout_;
    std::vector<DiscRow> discs_;
    // A blank hard disc that could not be made: the disc's index in
    // /extensions and what to say, until the discs are next edited.
    std::optional<std::pair<std::size_t, QStringList>> creation_failure_;
    std::vector<PresetDiagnostic> diagnostics_;
};

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_CONFIGURATION_STORAGE_SECTION_HPP
