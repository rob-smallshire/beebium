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

#ifndef BEEBIUM_LINUX_APP_CONFIGURATION_MEMORY_SECTION_HPP
#define BEEBIUM_LINUX_APP_CONFIGURATION_MEMORY_SECTION_HPP

#include "app/NewMachineDialog.hpp"
#include "preset/SidewaysDraft.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class QComboBox;
class QLabel;
class QMenu;
class QPushButton;
class QToolButton;
class QVBoxLayout;

namespace beebium::linux_client {

class DiagnosticLine;

// The configuration editor's Memory section (client specification 5.2,
// 5.8, 11), as the macOS client's: the MOS ROM first, a name found on the
// ROM search path or a file chosen as a sideways image is, with Use Default
// returning to the preset's; then the sideways sockets highest priority first,
// each with its image's title, its slots and the ROM's roles, a kind, a
// padlock where the socket's RAM can be write-protected, and a menu. A
// socket a cartridge provides reads "No cartridge", with nothing to load
// and the way to its slot under Peripherals, until one is fitted there; then
// it is an ordinary socket naming its cartridge (5.9).
class MemorySection : public ConfigurationSection {
    Q_OBJECT

public:
    explicit MemorySection(NewMachineDialog& dialog);

    SidebarMode mode() const override { return SidebarMode::memory; }
    // The MOS ROM and the sideways banks.
    bool changed() const override {
        return dialog_.draft().changed("/mos_image_uri") || dialog_.draft().changed("/sideways_bank");
    }
    void reload() override;
    void set_diagnostics(const std::vector<PresetDiagnostic>& diagnostics) override;
    // A bank's row, by its slot number.
    void reveal(const std::string& target) override;

    int row_count() const { return static_cast<int>(rows_.size()); }
    QLabel* row_label(int row) const { return at(row).label; }
    QLabel* row_title(int row) const { return at(row).title; }
    QLabel* row_caption(int row) const { return at(row).caption; }
    QComboBox* row_kind(int row) const { return at(row).kind; }
    QToolButton* row_padlock(int row) const { return at(row).padlock; }
    // The row's menu button.
    QToolButton* row_actions(int row) const { return at(row).actions; }
    // The way to the slot of a cartridge that provides the socket.
    QPushButton* row_cartridge(int row) const { return at(row).cartridge; }
    // The row of the socket that answers at a slot; -1 for none.
    int row_at_slot(int slot) const;
    // The row last revealed from another section; -1 for none.
    int revealed_row() const { return revealed_; }
    // The row's menu, as its menu button opens it; the caller owns it.
    QMenu* row_menu(int row);
    QLabel* aliasing_note() const { return aliasing_; }
    QLabel* mos_title() const { return mos_title_; }
    QLabel* mos_caption() const { return mos_caption_; }
    // The MOS row's menu button, the control a sideways row carries (5.8).
    QToolButton* mos_actions() const { return mos_actions_; }
    // Its menu, as the button opens it: Browse for ROM Image..., Library
    // (the library's MOS ROMs for the draft, 5.10) and Use Default; the
    // caller owns it.
    QMenu* mos_menu();

private:
    struct Row {
        QWidget* widget = nullptr;
        QLabel* label = nullptr;
        QLabel* title = nullptr;
        QLabel* caption = nullptr;
        QComboBox* kind = nullptr;
        QToolButton* padlock = nullptr;
        QToolButton* actions = nullptr;
        QPushButton* cartridge = nullptr;
        DiagnosticLine* diagnostic = nullptr;
        DraftSocket fit;  // the socket as the draft's cartridges make it
    };
    const Row& at(int row) const { return rows_.at(static_cast<std::size_t>(row)); }
    void describe();
    // The draft's cartridges, by slot point: a change rebuilds the rows.
    std::vector<std::string> fits() const;
    void set(int row, const SocketContent& content);
    // Empty the row, and the set it is part of, whole (5.10).
    void clear(int row);
    // The library's ROM fitted by its id; a set's parts by their own file
    // names, part 1 here and each further part in the nearest free row,
    // below for preference and above otherwise (5.10).
    void fit_library(int row, const RomLibraryItem& item);
    void add_library_menu(QMenu* menu, int row);
    // Move Up and Move Down, after a separator.
    void add_moves(QMenu* menu, int row);
    // The Library submenu's items from the listing; null for one not yet in.
    void fill_library_menu(QMenu* library, int row, const std::vector<RomLibraryItem>* items);
    // A Library submenu's items for one socket, the MOS's or a sideways
    // row's: the offered ROMs by title, `none` greyed when there are none,
    // then the count of the withheld (5.10).
    void fill_rom_menu(QMenu* library, const std::vector<RomLibraryItem>& items, const QString& socket,
                       const QString& none, const std::function<void(const RomLibraryItem&)>& choose);
    // Ends a Library menu with the count of what it withheld for want of
    // hardware, after a separator, when there is any (#330).
    void add_withheld_line(QMenu* menu, const std::vector<RomLibraryItem>& items, const QString& socket);
    // The library item the row's entry names; null for none.
    const RomLibraryItem* library_item(int row) const;
    // The library set and part the row's image names ("<id>.<n>.rom");
    // nullopt for any other row.
    struct Part {
        const RomLibraryItem* set = nullptr;
        int number = 0;
    };
    std::optional<Part> part_of(int row) const;
    // The other rows holding parts of the set this row holds a part of.
    std::vector<int> other_parts(int row) const;
    // The nearest row free for a ROM to the row's slot, below for
    // preference and above otherwise, skipping those taken; -1 for none.
    int nearest_free(int row, const std::vector<int>& taken) const;
    void browse(int row);
    void show_mos();
    void browse_mos();
    void set_mos(const std::string& reference);
    // The model's MOS, as the schema gives it; empty without one.
    std::string default_mos() const;

    NewMachineDialog& dialog_;
    std::unique_ptr<SidewaysDraft> sideways_;
    QWidget* mos_;
    QLabel* mos_heading_;
    QLabel* mos_title_;
    QLabel* mos_caption_;
    QToolButton* mos_actions_;
    DiagnosticLine* mos_diagnostic_;
    QWidget* mos_rule_;
    QLabel* heading_;
    QLabel* aliasing_;
    QVBoxLayout* rows_layout_;
    std::vector<Row> rows_;
    std::vector<std::string> fits_;
    int revealed_ = -1;
    DiagnosticLine* diagnostic_;
    std::vector<PresetDiagnostic> diagnostics_;
};

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_CONFIGURATION_MEMORY_SECTION_HPP
