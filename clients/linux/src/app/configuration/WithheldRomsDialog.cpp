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

#include "app/configuration/WithheldRomsDialog.hpp"

#include "app/Tones.hpp"

#include <QDialogButtonBox>
#include <QFrame>
#include <QLabel>
#include <QScrollArea>
#include <QVBoxLayout>

namespace beebium::linux_client {

WithheldRomsDialog::WithheldRomsDialog(const std::vector<RomLibraryItem>& items, QWidget* parent)
    : QDialog(parent),
      buttons_(new QDialogButtonBox(QDialogButtonBox::Close)) {
    setWindowTitle(tr("ROMs That Need Hardware"));
    auto* layout = new QVBoxLayout(this);
    auto* intro = new QLabel(tr("This machine could take these ROMs once it has what each needs. Fit the "
                                "hardware in another step, and the ROM is offered in the Library menu."));
    intro->setWordWrap(true);
    layout->addWidget(intro);

    // Each ROM's title with its reason beneath, in a list that scrolls when
    // it is long: a bare Model B withholds a dozen or more.
    auto* rows = new QWidget;
    auto* rows_layout = new QVBoxLayout(rows);
    rows_layout->setContentsMargins(8, 6, 8, 6);
    rows_layout->setSpacing(8);
    for (const RomLibraryItem& item : items) {
        auto* title = new QLabel(item.title);
        QFont bold = title->font();
        bold.setBold(true);
        title->setFont(bold);
        auto* reason = new QLabel(item.reason);
        reason->setWordWrap(true);
        make_secondary(reason);
        auto* row = new QVBoxLayout;
        row->setSpacing(1);
        row->addWidget(title);
        row->addWidget(reason);
        rows_layout->addLayout(row);
        titles_.push_back(title);
        reasons_.push_back(reason);
    }
    rows_layout->addStretch();
    auto* scroll = new QScrollArea;
    scroll->setWidget(rows);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::StyledPanel);
    layout->addWidget(scroll, 1);

    connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons_);
    resize(420, 360);
}

}  // namespace beebium::linux_client
