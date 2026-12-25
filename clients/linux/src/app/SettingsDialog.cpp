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

#include "app/SettingsDialog.hpp"

#include "app/ApplicationInfo.hpp"
#include "app/ClientSettings.hpp"
#include "app/DialogLocations.hpp"
#include "servers/ServerLocator.hpp"
#include "servers/ServerVersion.hpp"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace beebium::linux_client {

namespace {

// A folder row, its Browse keyed on its own (3.6).
QWidget* with_browse(QLineEdit* edit, QWidget* parent, const QString& caption,
                     ClientSettings* settings, const QString& function) {
    auto* row = new QWidget(parent);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(edit, 1);
    auto* browse = new QPushButton(QObject::tr("Browse..."), row);
    layout->addWidget(browse);
    QObject::connect(browse, &QPushButton::clicked, row, [edit, row, caption, settings, function] {
        const QString dirpath = choose_directory(row, DialogLocations(settings), function,
                                                 DialogDirection::open, caption);
        if (!dirpath.isEmpty()) {
            edit->setText(dirpath);
        }
    });
    return row;
}

}  // namespace

SettingsDialog::SettingsDialog(ClientSettings& settings, PresetLibraryHost library, QWidget* parent)
    : QDialog(parent), settings_(settings) {
    setWindowTitle(tr("Configure Beebium"));
    auto* layout = new QVBoxLayout(this);
    auto* pages = new QTabWidget(this);
    layout->addWidget(pages);
    auto* paths = new QWidget(pages);
    auto* paths_layout = new QVBoxLayout(paths);
    auto* form = new QFormLayout;

    servers_ = new QLineEdit(settings_.servers_dirpath(), this);
    servers_->setObjectName(QStringLiteral("serversFolder"));
    servers_->setPlaceholderText(tr("Search PATH, then /opt/beebium/bin"));
    form->addRow(tr("&Servers:"), with_browse(servers_, this, tr("Where the Beebium Servers Are"), &settings_,
                                               QStringLiteral("servers-folder")));
    servers_found_ = new QLabel(this);
    servers_found_->setWordWrap(true);
    servers_found_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow(QString(), servers_found_);
    // A server of another version than this app, named in a sentence (4.2a).
    servers_version_ = new QLabel(this);
    servers_version_->setObjectName(QStringLiteral("serversVersion"));
    servers_version_->setWordWrap(true);
    servers_version_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    servers_version_->hide();
    form->addRow(QString(), servers_version_);

    roms_ = new QLineEdit(settings_.rom_dirpath(), this);
    roms_->setPlaceholderText(tr("The servers' own"));
    form->addRow(tr("&ROMs:"), with_browse(roms_, this, tr("Where the ROMs Are"), &settings_,
                                            QStringLiteral("roms-folder")));
    paths_layout->addLayout(form);
    paths_layout->addStretch(1);
    pages->addTab(paths, tr("&Paths"));

    // The macOS client's Settings > Video: three defaults, no more.
    const VideoSettings defaults = settings_.video_defaults();
    auto* video = new QWidget(pages);
    auto* video_layout = new QVBoxLayout(video);
    auto* video_form = new QFormLayout;
    default_style_ = new QComboBox(video);
    default_style_->setObjectName(QStringLiteral("defaultStyle"));
    default_style_->addItems({tr("Standard"), tr("Debug")});
    default_style_->setCurrentIndex(defaults.style == DisplayStyle::debug ? 1 : 0);
    video_form->addRow(tr("Default &style:"), default_style_);
    default_pixels_ = new QComboBox(video);
    default_pixels_->setObjectName(QStringLiteral("defaultPixels"));
    default_pixels_->addItems({tr("Authentic"), tr("Crisp")});
    default_pixels_->setCurrentIndex(defaults.pixels == PixelShape::crisp ? 1 : 0);
    video_form->addRow(tr("Default &pixels:"), default_pixels_);
    boxing_ = new ColourChoice(QStringLiteral("defaultBoxingColour"), tr("Default Boxing Colour"),
                               VideoSettings{}.boxing, video);
    boxing_->set_colour(defaults.boxing);
    auto* boxing_row = new QHBoxLayout;
    boxing_row->addWidget(boxing_->well());
    boxing_row->addWidget(boxing_->reset());
    boxing_row->addStretch(1);
    video_form->addRow(tr("Default boxing colour:"), boxing_row);
    video_layout->addLayout(video_form);
    auto* footer = new QLabel(tr("Defaults apply to new emulator windows. Existing windows keep "
                                 "their current settings."),
                              video);
    footer->setWordWrap(true);
    video_layout->addWidget(footer);
    video_layout->addStretch(1);
    pages->addTab(video, tr("&Video"));

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    cancel_ = buttons->button(QDialogButtonBox::Cancel);
    if (library.list_presets) {
        machines_ = new MachinesPage(std::move(library), pages, &settings_);
        pages->addTab(machines_, tr("&Machines"));
        connect(machines_, &MachinesPage::changed, this, [this] { cancel_->setText(tr("Close")); });
    }
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(servers_, &QLineEdit::textChanged, this, &SettingsDialog::show_found);
    show_found();
    resize(620, sizeHint().height());
}

void SettingsDialog::show_found() {
    const auto found = locate_servers_on_this_host(servers_->text().trimmed());
    servers_version_->clear();
    servers_version_->hide();
    const int asked = ++version_request_;
    if (found) {
        servers_found_->setText(tr("Using the servers in %1.").arg(found->servers_dirpath));
        version_cli_.run(found->multi_call_filepath(), {QStringLiteral("--version")},
                         [this, asked](const CliResult& result) {
                             if (asked != version_request_) {
                                 return;  // the folder has changed since
                             }
                             const QString notice = server_version_notice(
                                 parse_server_version_output(result.standard_output).version,
                                 QString::fromLatin1(client_version().data(),
                                                     static_cast<qsizetype>(client_version().size())));
                             servers_version_->setText(notice);
                             servers_version_->setVisible(!notice.isEmpty());
                         },
                         5000);
    } else if (!servers_->text().trimmed().isEmpty()) {
        servers_found_->setText(tr("There are no Beebium servers in that directory."));
    } else {
        servers_found_->setText(tr("No Beebium servers were found on this computer."));
    }
}

void SettingsDialog::accept() {
    settings_.set_servers_dirpath(servers_->text().trimmed());
    settings_.set_rom_dirpath(roms_->text().trimmed());
    VideoSettings defaults;
    defaults.style = default_style_->currentIndex() == 1 ? DisplayStyle::debug
                                                         : DisplayStyle::standard;
    defaults.pixels = default_pixels_->currentIndex() == 1 ? PixelShape::crisp
                                                           : PixelShape::authentic;
    defaults.boxing = boxing_->colour();
    settings_.set_video_defaults(defaults);
    QDialog::accept();
}

}  // namespace beebium::linux_client
