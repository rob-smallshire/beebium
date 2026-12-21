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

#include "app/configuration/StorageSection.hpp"

#include "app/configuration/SectionWidgets.hpp"

#include <QComboBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QFrame>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QTimer>
#include <QToolButton>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMimeData>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QUrl>
#include <QVBoxLayout>

namespace beebium::linux_client {

using nlohmann::ordered_json;

StorageSection::StorageSection(NewMachineDialog& dialog) : dialog_(dialog) {
    setObjectName(QStringLiteral("storageSection"));
    // Scrolled, so the drives and hard discs keep their height however many
    // there are, rather than squeezed to the dialog. Each widget added to
    // a layout below moves into the scrolled content.
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new VerticalScrollArea(this);
    outer->addWidget(scroll);
    auto* content = new QWidget(scroll);
    auto* layout = new QVBoxLayout(content);
    // The cassette first, as the sidebar puts the deck above the drives.
    cassette_row_ = new QWidget(this);
    cassette_row_->setObjectName(QStringLiteral("cassetteRow"));
    auto* cassette = new QVBoxLayout(cassette_row_);
    cassette->setContentsMargins(0, 0, 0, 8);
    cassette_label_ = section_heading(tr("Cassette"), cassette_row_);
    cassette->addWidget(cassette_label_);
    auto* tape_line = new QHBoxLayout;
    tape_field_ = new QLineEdit(cassette_row_);
    tape_field_->setObjectName(QStringLiteral("tape"));
    tape_field_->setPlaceholderText(tr("No tape"));
    // A drop is the row's, as a tape, not the field's, as text.
    tape_field_->setAcceptDrops(false);
    tape_browse_ = new QPushButton(tr("Browse..."), cassette_row_);
    tape_clear_ = new QPushButton(tr("Clear"), cassette_row_);
    tape_line->addWidget(tape_field_, 1);
    tape_line->addWidget(tape_browse_);
    tape_line->addWidget(tape_clear_);
    cassette->addLayout(tape_line);
    tape_diagnostic_ = new DiagnosticLine(cassette_row_);
    cassette->addWidget(tape_diagnostic_);
    cassette_row_->setAcceptDrops(true);
    cassette_row_->installEventFilter(this);
    layout->addWidget(cassette_row_);
    connect(tape_field_, &QLineEdit::editingFinished, this,
            [this] { set_tape(tape_field_->text().trimmed()); });
    connect(tape_clear_, &QPushButton::clicked, this, [this] {
        tape_field_->clear();
        set_tape(QString());
    });
    connect(tape_browse_, &QPushButton::clicked, this, [this] {
        FormBrowse browse;
        browse.key = "cassette-image";
        browse.chooser = FormBrowse::Chooser::open_file;
        browse.label = cassette_label_->text().toStdString();
        browse.current = tape_field_->text().toStdString();
        browse.extensions = tape_types_;
        if (const auto path = dialog_.choose(browse)) {
            tape_field_->setText(*path);
            set_tape(*path);
        }
    });

    controller_row_ = new QWidget(this);
    auto* controller_layout = new QVBoxLayout(controller_row_);
    controller_layout->setContentsMargins(0, 0, 0, 0);
    controller_layout->addWidget(section_heading(tr("Disc Controller"), controller_row_));
    controller_ = new QComboBox(controller_row_);
    controller_->setObjectName(QStringLiteral("discController"));
    controller_layout->addWidget(controller_);
    controller_description_ = section_caption(controller_row_);
    controller_layout->addWidget(controller_description_);
    controller_diagnostic_ = new DiagnosticLine(controller_row_);
    controller_layout->addWidget(controller_diagnostic_);
    layout->addWidget(controller_row_);
    drives_layout_ = new QVBoxLayout;
    layout->addLayout(drives_layout_);

    hard_discs_ = new QWidget(this);
    auto* hard = new QVBoxLayout(hard_discs_);
    hard->setContentsMargins(0, 8, 0, 0);
    auto* rule = new QFrame(hard_discs_);
    rule->setFrameShape(QFrame::HLine);
    rule->setFrameShadow(QFrame::Sunken);
    hard->addWidget(rule);
    auto* heading = new QHBoxLayout;
    heading->addWidget(section_heading(tr("Hard discs"), hard_discs_));
    heading->addStretch(1);
    add_disc_ = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), tr("Add disc"), hard_discs_);
    add_disc_->setObjectName(QStringLiteral("addHardDisc"));
    add_disc_->setFlat(true);
    heading->addWidget(add_disc_);
    hard->addLayout(heading);
    no_discs_ = section_caption(hard_discs_);
    no_discs_->setText(tr("No hard discs."));
    hard->addWidget(no_discs_);
    discs_layout_ = new QVBoxLayout;
    hard->addLayout(discs_layout_);
    layout->addWidget(hard_discs_);
    layout->addStretch(1);
    scroll->set_content(content);

    // The server's blank hard discs, asked once, offered on each row: the
    // rows are redrawn after the asking, which may answer at once.
    connect(
        &dialog_, &NewMachineDialog::blank_hard_discs_listed, this,
        [this] {
            if (hard_disc_draft_) {
                show_hard_discs();
            }
        },
        Qt::QueuedConnection);
    connect(add_disc_, &QPushButton::clicked, this, [this] {
        // With several adapters the button's menu asks which.
        if (hard_disc_draft_ && !add_disc_->menu()) {
            hard_disc_draft_->add();
            disc_edited();
        }
    });

    connect(controller_, &QComboBox::activated, this, [this](int index) {
        if (index < 0 || static_cast<std::size_t>(index) >= options_.size()) {
            return;
        }
        dialog_.draft().set("/storage/fdc_socket", ordered_json{{"id", options_[index].id}});
        reload();
        Q_EMIT edited();
    });
}

bool StorageSection::controller_fitted() const {
    const auto socket = dialog_.draft().get("/storage/fdc_socket");
    if (!socket) {
        return true;  // a controller built in
    }
    return socket->value("id", std::string("none")) != "none";
}

void StorageSection::reload() {
    const auto& schema = dialog_.schema();
    // The row and its label and image types are the schema's (9.0).
    const ordered_json* storage = schema ? schema->section("storage") : nullptr;
    const ordered_json deck =
        storage && storage->contains("cassette") ? (*storage)["cassette"] : ordered_json();
    const bool has_cassette = deck.is_object() && deck.value("has_cassette", false);
    cassette_row_->setVisible(has_cassette);
    tape_types_.clear();
    if (has_cassette) {
        cassette_label_->setText(QString::fromStdString(deck.value("label", std::string("Cassette"))));
        for (const auto& type : deck.value("image_types", ordered_json::array())) {
            if (type.is_string()) {
                tape_types_.push_back(type.get<std::string>());
            }
        }
        const auto tape = dialog_.draft().get("/storage/cassette/image_uri");
        tape_field_->setText(tape && tape->is_string() ? path_of_uri(tape->get<std::string>())
                                                       : QString());
    }

    options_ = schema ? schema->fdc_options() : std::vector<SchemaFdcOption>{};
    const auto socket = dialog_.draft().get("/storage/fdc_socket");
    // A model with its controller built in has no socket to choose.
    controller_row_->setVisible(!options_.empty() && socket.has_value());
    {
        const QSignalBlocker quiet(controller_);
        controller_->clear();
        const std::string fitted = socket ? socket->value("id", std::string("none")) : std::string();
        for (std::size_t i = 0; i < options_.size(); ++i) {
            controller_->addItem(QString::fromStdString(options_[i].label));
            if (options_[i].id == fitted) {
                controller_->setCurrentIndex(static_cast<int>(i));
                controller_description_->setText(QString::fromStdString(options_[i].description));
            }
        }
    }

    for (Drive& drive : drives_) {
        drive.row->deleteLater();
    }
    drives_.clear();
    const auto capability = schema ? HardDiscCapability::from_schema(*schema) : std::nullopt;
    hard_disc_draft_ = capability ? std::make_unique<HardDiscsDraft>(dialog_.draft(), *schema, *capability)
                                  : nullptr;
    hard_discs_->setVisible(capability.has_value());
    show_hard_discs();

    const auto floppies = dialog_.draft().get("/storage/floppy_drives");
    if (!controller_fitted() || !floppies || !floppies->is_array()) {
        return;
    }
    const ordered_json* layout_drives =
        schema && schema->section("storage") ? &(*schema->section("storage"))["floppy_drives"]
                                             : nullptr;
    for (std::size_t i = 0; i < floppies->size(); ++i) {
        Drive drive;
        drive.row = new QWidget(this);
        auto* rows = new QVBoxLayout(drive.row);
        rows->setContentsMargins(0, 8, 0, 0);
        QString label = tr("Floppy drive %1").arg(i);
        if (layout_drives && layout_drives->is_array() && i < layout_drives->size()) {
            label = QString::fromStdString((*layout_drives)[i].value("label", label.toStdString()));
        }
        rows->addWidget(section_heading(label, drive.row));
        auto* line = new QHBoxLayout;
        drive.field = new QLineEdit(drive.row);
        drive.field->setObjectName(QStringLiteral("floppy%1").arg(i));
        const auto uri = (*floppies)[i].value("image_uri", ordered_json());
        drive.field->setText(uri.is_string() ? path_of_uri(uri.get<std::string>()) : QString());
        drive.browse = new QPushButton(tr("Browse..."), drive.row);
        drive.clear = new QPushButton(tr("Clear"), drive.row);
        line->addWidget(drive.field, 1);
        line->addWidget(drive.browse);
        line->addWidget(drive.clear);
        rows->addLayout(line);
        drive.diagnostic = new DiagnosticLine(drive.row);
        rows->addWidget(drive.diagnostic);
        drives_layout_->addWidget(drive.row);
        const int number = static_cast<int>(i);
        connect(drive.field, &QLineEdit::editingFinished, this, [this, number] {
            set_image(number, drives_[static_cast<std::size_t>(number)].field->text().trimmed());
        });
        connect(drive.clear, &QPushButton::clicked, this, [this, number] {
            drives_[static_cast<std::size_t>(number)].field->clear();
            set_image(number, QString());
        });
        connect(drive.browse, &QPushButton::clicked, this, [this, number, label] {
            FormBrowse browse;
            browse.key = "disc-image";
            browse.chooser = FormBrowse::Chooser::open_file;
            browse.label = label.toStdString();
            browse.current = drives_[static_cast<std::size_t>(number)].field->text().toStdString();
            if (const auto path = dialog_.choose(browse)) {
                drives_[static_cast<std::size_t>(number)].field->setText(*path);
                set_image(number, *path);
            }
        });
        drives_.push_back(drive);
    }
}

void StorageSection::set_image(int drive, const QString& path) {
    auto drives = dialog_.draft().get("/storage/floppy_drives");
    if (!drives || !drives->is_array() || static_cast<std::size_t>(drive) >= drives->size()) {
        return;
    }
    ordered_json& entry = (*drives)[static_cast<std::size_t>(drive)];
    // An empty drive is null, as the server writes it.
    const ordered_json written = path.isEmpty() ? ordered_json() : ordered_json(uri_of_path(path));
    if (entry.value("image_uri", ordered_json()) == written) {
        return;
    }
    entry["image_uri"] = written;
    dialog_.draft().set("/storage/floppy_drives", *drives);
    Q_EMIT edited();
}

void StorageSection::set_tape(const QString& path) {
    // An empty deck is null, as the server writes it.
    const ordered_json written = path.isEmpty() ? ordered_json() : ordered_json(uri_of_path(path));
    auto cassette = dialog_.draft().get("/storage/cassette");
    ordered_json entry = cassette && cassette->is_object() ? *cassette : ordered_json::object();
    if (entry.contains("image_uri") && entry["image_uri"] == written) {
        return;
    }
    entry["image_uri"] = written;
    dialog_.draft().set("/storage/cassette", entry);
    Q_EMIT edited();
}

void StorageSection::drop_tape(const QStringList& paths) {
    if (paths.size() != 1) {
        return;
    }
    tape_field_->setText(paths.front());
    set_tape(paths.front());
}

bool StorageSection::eventFilter(QObject* watched, QEvent* event) {
    if (watched == cassette_row_) {
        if (event->type() == QEvent::DragEnter) {
            auto* drag = static_cast<QDragEnterEvent*>(event);
            if (drag->mimeData()->hasUrls()) {
                drag->acceptProposedAction();
            }
            return true;
        }
        if (event->type() == QEvent::Drop) {
            auto* drop = static_cast<QDropEvent*>(event);
            QStringList paths;
            for (const QUrl& url : drop->mimeData()->urls()) {
                if (url.isLocalFile()) {
                    paths << url.toLocalFile();
                }
            }
            drop->acceptProposedAction();
            drop_tape(paths);
            return true;
        }
    }
    return ConfigurationSection::eventFilter(watched, event);
}

bool StorageSection::changed() const {
    if (dialog_.draft().changed("/storage")) {
        return true;
    }
    if (!hard_disc_draft_) {
        return false;
    }
    const auto& capability = hard_disc_draft_->capability();
    const std::vector<std::string> names{capability.disc, capability.adapter};
    return dialog_.draft().changed_where(
        "/extensions", [&](const ordered_json& entry) { return names_one_of(entry, names); });
}

void StorageSection::disc_edited() {
    creation_failure_.reset();
    // Redrawn once the control that asked has finished.
    QTimer::singleShot(0, this, [this] { show_hard_discs(); });
    Q_EMIT edited();
}

void StorageSection::show_hard_discs() {
    for (DiscRow& row : discs_) {
        row.row->hide();
        row.row->deleteLater();
    }
    discs_.clear();
    if (!hard_disc_draft_) {
        return;
    }
    HardDiscsDraft& draft = *hard_disc_draft_;
    const auto adapters = draft.adapters();
    const HardDiscCapability& capability = draft.capability();
    // One adapter or none: the button adds; several: a menu of them.
    if (QMenu* old = add_disc_->menu()) {
        add_disc_->setMenu(nullptr);
        old->deleteLater();
    }
    if (adapters.size() > 1) {
        auto* menu = new QMenu(add_disc_);
        for (const auto& adapter : adapters) {
            QAction* on = menu->addAction(tr("On %1").arg(QString::fromStdString(adapter)));
            on->setEnabled(draft.can_add(adapter));
            connect(on, &QAction::triggered, this, [this, adapter] {
                hard_disc_draft_->add(adapter);
                disc_edited();
            });
        }
        add_disc_->setMenu(menu);
        add_disc_->setEnabled(true);
        add_disc_->setToolTip(QString());
    } else {
        const bool room = draft.can_add();
        add_disc_->setEnabled(room);
        add_disc_->setToolTip(room || !capability.per_adapter
                                  ? QString()
                                  : tr("This machine holds at most %1 hard discs")
                                        .arg(*capability.per_adapter));
    }

    const std::vector<BlankHardDisc>& blanks = dialog_.blank_hard_discs();
    const auto discs = draft.discs();
    no_discs_->setVisible(discs.empty());
    for (std::size_t i = 0; i < discs.size(); ++i) {
        DiscRow row;
        row.disc = discs[i];
        row.row = new QWidget(hard_discs_);
        auto* rows = new QVBoxLayout(row.row);
        rows->setContentsMargins(0, 4, 0, 4);
        auto* top = new QHBoxLayout;
        auto* id_label = new QLabel(tr("SCSI ID"), row.row);
        top->addWidget(id_label);
        row.id = new QComboBox(row.row);
        row.id->setObjectName(QStringLiteral("hardDiscId%1").arg(i));
        for (int id = capability.id_min; id <= capability.id_max; ++id) {
            row.id->addItem(QString::number(id), id);
        }
        row.id->setCurrentIndex(row.id->findData(row.disc.id));
        id_label->setBuddy(row.id);
        top->addWidget(row.id);
        if (!capability.unit_key.empty()) {
            auto* unit_label = new QLabel(QString::fromStdString(capability.unit_label), row.row);
            row.unit = new QComboBox(row.row);
            row.unit->setObjectName(QStringLiteral("hardDiscUnit%1").arg(i));
            for (int unit = capability.unit_min; unit <= capability.unit_max; ++unit) {
                row.unit->addItem(QString::number(unit), unit);
            }
            row.unit->setCurrentIndex(row.unit->findData(row.disc.unit));
            const QString hint = tr("ADFS sees logical units 0-3 of SCSI ID 0 as drives 0-3");
            unit_label->setToolTip(hint);
            row.unit->setToolTip(hint);
            unit_label->setBuddy(row.unit);
            top->addWidget(unit_label);
            top->addWidget(row.unit);
        }
        row.duplicate = new QLabel(row.row);
        const QIcon warning = QIcon::fromTheme(QStringLiteral("dialog-warning"));
        if (warning.isNull()) {
            row.duplicate->setText(QStringLiteral("!"));
        } else {
            row.duplicate->setPixmap(warning.pixmap(16, 16));
        }
        row.duplicate->setToolTip(row.unit ? tr("Another disc uses SCSI ID %1, logical unit %2")
                                                 .arg(row.disc.id)
                                                 .arg(row.disc.unit)
                                           : tr("Another disc uses SCSI ID %1").arg(row.disc.id));
        row.duplicate->setVisible(draft.duplicate_address(row.disc));
        top->addWidget(row.duplicate);
        if (adapters.size() > 1) {
            top->addWidget(new QLabel(tr("on"), row.row));
            row.adapter = new QComboBox(row.row);
            row.adapter->addItem(tr("Last adapter"), QString());
            for (const auto& adapter : adapters) {
                row.adapter->addItem(QString::fromStdString(adapter), QString::fromStdString(adapter));
            }
            row.adapter->setCurrentIndex(
                std::max(0, row.adapter->findData(QString::fromStdString(row.disc.adapter))));
            top->addWidget(row.adapter);
        }
        top->addStretch(1);
        row.remove = new QToolButton(row.row);
        row.remove->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
        if (row.remove->icon().isNull()) {
            row.remove->setText(tr("Remove"));
        }
        row.remove->setAutoRaise(true);
        row.remove->setToolTip(tr("Remove this hard disc"));
        row.remove->setAccessibleName(tr("Remove this hard disc"));
        top->addWidget(row.remove);
        rows->addLayout(top);

        auto* line = new QHBoxLayout;
        row.field = new QLineEdit(QString::fromStdString(row.disc.image), row.row);
        row.field->setObjectName(QStringLiteral("hardDisc%1").arg(i));
        row.field->setAccessibleName(tr("Hard disc image"));
        // With blank hard discs to offer, a Browse menu holds them (9.3.1).
        row.browse = new QPushButton(blanks.empty() ? tr("Browse...") : tr("Browse"), row.row);
        row.clear = new QPushButton(tr("Clear"), row.row);
        line->addWidget(row.field, 1);
        line->addWidget(row.browse);
        line->addWidget(row.clear);
        rows->addLayout(line);
        // A bare name is a bundled master, copied for each machine.
        if (!row.disc.image.empty() && row.disc.image.find('/') == std::string::npos) {
            QLabel* copy = section_caption(row.row);
            copy->setText(tr("A per-machine working copy is used"));
            rows->addWidget(copy);
        }
        row.diagnostic = new DiagnosticLine(row.row);
        rows->addWidget(row.diagnostic);
        discs_layout_->addWidget(row.row);

        const HardDisc disc = row.disc;
        connect(row.id, &QComboBox::activated, this, [this, disc, combo = row.id](int index) {
            const int id = combo->itemData(index).toInt();
            if (id != disc.id) {
                hard_disc_draft_->set_id(disc, id);
                disc_edited();
            }
        });
        if (row.unit) {
            connect(row.unit, &QComboBox::activated, this, [this, disc, combo = row.unit](int index) {
                const int unit = combo->itemData(index).toInt();
                if (unit != disc.unit) {
                    hard_disc_draft_->set_unit(disc, unit);
                    disc_edited();
                }
            });
        }
        if (row.adapter) {
            connect(row.adapter, &QComboBox::activated, this, [this, disc, combo = row.adapter](int index) {
                const std::string adapter = combo->itemData(index).toString().toStdString();
                if (adapter != disc.adapter) {
                    hard_disc_draft_->set_adapter(disc, adapter);
                    disc_edited();
                }
            });
        }
        connect(row.remove, &QToolButton::clicked, this, [this, disc] {
            hard_disc_draft_->remove(disc);
            disc_edited();
        });
        connect(row.field, &QLineEdit::editingFinished, this, [this, disc, field = row.field] {
            const std::string image = field->text().trimmed().toStdString();
            if (image != disc.image) {
                hard_disc_draft_->set_image(disc, image);
                disc_edited();
            }
        });
        connect(row.clear, &QPushButton::clicked, this, [this, disc] {
            if (!disc.image.empty()) {
                hard_disc_draft_->set_image(disc, {});
                disc_edited();
            }
        });
        const auto browse_for_image = [this, disc] {
            FormBrowse browse;
            browse.key = "hard-disc-image";
            browse.chooser = FormBrowse::Chooser::open_file;
            browse.label = tr("Select Hard Disc Image").toStdString();
            browse.current = disc.image;
            if (const auto path = dialog_.choose(browse)) {
                hard_disc_draft_->set_image(disc, path->toStdString());
                disc_edited();
            }
        };
        if (blanks.empty()) {
            connect(row.browse, &QPushButton::clicked, this, browse_for_image);
        } else {
            auto* menu = new QMenu(row.browse);
            menu->addAction(tr("Browse..."), this, browse_for_image);
            QMenu* blank = menu->addMenu(tr("New Blank Hard Disc"));
            for (const BlankHardDisc& template_disc : blanks) {
                blank->addAction(template_disc.label, this,
                                 [this, disc, label = template_disc.label] { new_blank_hard_disc(disc, label); });
            }
            row.browse->setMenu(menu);
        }
        discs_.push_back(row);
    }
    set_diagnostics(diagnostics_);
}

void StorageSection::new_blank_hard_disc(const HardDisc& disc, const QString& label) {
    FormBrowse browse;
    browse.key = "new-blank-hard-disc";
    browse.chooser = FormBrowse::Chooser::save_file;
    browse.label = tr("New Blank Hard Disc").toStdString();
    // The template's label as the name; the server takes only .dat.
    browse.current = (label + QStringLiteral(".dat")).toStdString();
    browse.extensions = {"dat"};
    const auto chosen = dialog_.choose(browse);
    if (!chosen) {
        return;
    }
    QString destination = *chosen;
    if (!destination.endsWith(QLatin1String(".dat"), Qt::CaseInsensitive)) {
        destination += QStringLiteral(".dat");
    }
    // A file the chooser itself confirmed replacing is replaced, with its
    // .dsc; any other already there is the server's to refuse.
    const bool overwrite = destination == *chosen && QFileInfo::exists(destination);
    QPointer<StorageSection> guard(this);
    dialog_.create_hard_disc(label, destination, overwrite, [guard, disc](const CliResult& result) {
        if (!guard || !guard->hard_disc_draft_) {
            return;
        }
        if (!result.ok()) {
            guard->creation_failure_ = std::make_pair(disc.index, created_disc_failure(result));
            guard->set_diagnostics(guard->diagnostics_);
            return;
        }
        // Created, then chosen: the row takes the new image's path.
        const QString created = QString::fromUtf8(result.standard_output).trimmed();
        guard->hard_disc_draft_->set_image(disc, created.toStdString());
        guard->disc_edited();
    });
}

void StorageSection::set_diagnostics(const std::vector<PresetDiagnostic>& diagnostics) {
    diagnostics_ = diagnostics;
    for (DiscRow& row : discs_) {
        const std::string pointer = "/extensions/" + std::to_string(row.disc.index);
        std::vector<PresetDiagnostic> shown = diagnostics;
        if (creation_failure_ && creation_failure_->first == row.disc.index) {
            PresetDiagnostic failure;
            failure.path = pointer;
            failure.message = creation_failure_->second.join(QLatin1Char('\n')).toStdString();
            shown.push_back(failure);
        }
        row.diagnostic->show_for(shown, pointer);
    }
    tape_diagnostic_->show_for(diagnostics, "/storage/cassette");
    controller_diagnostic_->show_for(diagnostics, "/storage/fdc_socket");
    for (std::size_t i = 0; i < drives_.size(); ++i) {
        drives_[i].diagnostic->show_for(diagnostics, "/storage/floppy_drives/" + std::to_string(i));
    }
}

}  // namespace beebium::linux_client
