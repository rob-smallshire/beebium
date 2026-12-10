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

#ifndef BEEBIUM_LINUX_APP_CONFIGURATION_WITHHELD_ROMS_DIALOG_HPP
#define BEEBIUM_LINUX_APP_CONFIGURATION_WITHHELD_ROMS_DIALOG_HPP

#include "servers/CoreCli.hpp"

#include <QDialog>

#include <vector>

class QDialogButtonBox;
class QLabel;

namespace beebium::linux_client {

// What a ROM picker withheld because the draft lacks the hardware for it
// (client specification 5.10, #330): each ROM by title with the server's
// reason beneath it. It informs and fits nothing; its one control is Close.
class WithheldRomsDialog : public QDialog {
    Q_OBJECT

public:
    WithheldRomsDialog(const std::vector<RomLibraryItem>& items, QWidget* parent = nullptr);

    int row_count() const { return static_cast<int>(titles_.size()); }
    QLabel* title_label(int row) const { return titles_.at(static_cast<std::size_t>(row)); }
    QLabel* reason_label(int row) const { return reasons_.at(static_cast<std::size_t>(row)); }
    QDialogButtonBox* buttons() const { return buttons_; }

private:
    std::vector<QLabel*> titles_;
    std::vector<QLabel*> reasons_;
    QDialogButtonBox* buttons_;
};

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_CONFIGURATION_WITHHELD_ROMS_DIALOG_HPP
