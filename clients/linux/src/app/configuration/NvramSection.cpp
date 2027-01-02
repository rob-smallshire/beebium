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

#include "app/configuration/NvramSection.hpp"

#include "app/Tones.hpp"
#include "app/configuration/SectionWidgets.hpp"
#include "app/configuration/SlotLabels.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>

namespace beebium::linux_client {

using nlohmann::ordered_json;

namespace {

// The banks boxes go down two columns of eight, as the other clients have them.
constexpr int BANKS_PER_COLUMN = 8;

QString name_of(const NvramOption& option, const char* part = nullptr) {
    QString name = QStringLiteral("nvram.") + QString::fromStdString(option.key);
    if (part) {
        name += QLatin1Char('.') + QLatin1String(part);
    }
    return name;
}

// The caption beside a number's field: its name with a capital first letter.
// The accessible name and the refusal sentence keep the name as it is.
QString caption_of(const NvramOption::Part& part) {
    QString caption = QString::fromStdString(part.display_name());
    if (!caption.isEmpty()) {
        caption[0] = caption[0].toUpper();
    }
    return caption;
}

}  // namespace

NvramSection::NvramSection(NewMachineDialog& dialog) : dialog_(dialog) {
    setObjectName(QStringLiteral("nvramSection"));
    // Read now too: the list names the section before it is loaded.
    if (dialog_.schema()) {
        schema_ = NvramSchema::from_schema(*dialog_.schema());
    }
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new VerticalScrollArea(this);
    outer->addWidget(scroll);
    content_ = new QWidget(scroll);
    auto* layout = new QVBoxLayout(content_);
    heading_ = section_heading(QString(), content_);
    layout->addWidget(heading_);
    QLabel* caption = section_caption(content_);
    caption->setText(tr("The start-up options the machine's firmware keeps in battery-backed memory "
                        "and reads at a reset, as *CONFIGURE sets them."));
    layout->addWidget(caption);
    grid_ = new QGridLayout;
    grid_->setColumnStretch(2, 1);
    layout->addLayout(grid_);
    diagnostic_ = new DiagnosticLine(content_);
    diagnostic_->setObjectName(QStringLiteral("nvramDiagnostic"));
    layout->addWidget(diagnostic_);
    layout->addStretch(1);
    scroll->set_content(content_);

    // The seed followed the hardware: the defaults, and what is in force, move.
    connect(&dialog_, &NewMachineDialog::nvram_seeded, this, &NvramSection::show_values);
    // The slots are named by the Memory section's contents, as they change
    // and as their ROMs are described.
    connect(&dialog_, &NewMachineDialog::draft_changed, this, &NvramSection::relabel_slots);
    connect(&dialog_, &NewMachineDialog::draft_rederived, this, &NvramSection::relabel_slots);
    connect(&dialog_, &NewMachineDialog::rom_described, this, &NvramSection::relabel_slots);
    connect(&dialog_, &NewMachineDialog::rom_library_listed, this, &NvramSection::relabel_slots);
}

QString NvramSection::label() const {
    return schema_ && !schema_->label.empty() ? QString::fromStdString(schema_->label)
                                              : tr("Configuration");
}

void NvramSection::reload() {
    const auto& schema = dialog_.schema();
    schema_ = schema ? NvramSchema::from_schema(*schema) : std::nullopt;
    heading_->setText(label());
    for (QWidget* widget : row_widgets_) {
        // Its controls' handlers name options of the schema being replaced.
        for (QObject* child : widget->findChildren<QObject*>()) {
            child->disconnect(this);
        }
        widget->disconnect(this);
        widget->hide();
        widget->deleteLater();
    }
    row_widgets_.clear();
    rows_.clear();
    if (!schema_) {
        return;
    }
    int grid_row = 0;
    for (const NvramOption* option : schema_->editable_options()) {
        add_row(*option, grid_row);
    }
    relabel_slots();
    show_values();
    set_diagnostics(dialog_.diagnostics());
}

void NvramSection::add_row(const NvramOption& option, int& grid_row) {
    Row row;
    row.option = &option;
    auto* label = new QLabel(QString::fromStdString(option.label), content_);
    label->setObjectName(name_of(option, "label"));
    row_widgets_.push_back(label);

    row.refusal = new QLabel(content_);
    row.refusal->setObjectName(name_of(option, "refusal"));
    row.refusal->setWordWrap(true);
    row.refusal->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QPalette palette = row.refusal->palette();
    palette.setColor(QPalette::WindowText, legible_on(ERROR_COLOUR, palette.color(QPalette::Window)));
    row.refusal->setPalette(palette);
    row.refusal->hide();
    row_widgets_.push_back(row.refusal);

    QWidget* control = nullptr;
    switch (option.kind) {
    case NvramOption::Kind::flag: control = flag_control(option, row); break;
    case NvramOption::Kind::choice: control = choice_control(option, row); break;
    case NvramOption::Kind::number:
        control = option.names_slot()       ? slot_control(option, row)
                  : option.values.empty() ? number_control(option, row)
                                          : named_number_control(option, row);
        break;
    case NvramOption::Kind::numbers:
        control = option.names_slot() ? slots_control(option, row) : numbers_control(option, row);
        break;
    case NvramOption::Kind::banks: control = banks_control(option, row); break;
    case NvramOption::Kind::unknown: {
        auto* unknown = section_caption(content_);
        unknown->setObjectName(name_of(option));
        unknown->setText(tr("This version of Beebium cannot edit this option."));
        control = unknown;
        break;
    }
    }
    row_widgets_.push_back(control);
    label->setBuddy(control);
    const Qt::Alignment top = option.kind == NvramOption::Kind::banks ? Qt::AlignTop : Qt::Alignment();
    grid_->addWidget(label, grid_row, 0, top | Qt::AlignLeft);
    grid_->addWidget(control, grid_row, 1, 1, 2, top | Qt::AlignLeft);
    ++grid_row;

    if (!option.description.empty()) {
        // Under the control in smaller secondary text, as the links' notes
        // are, and as its tooltip.
        QLabel* description = section_caption(content_);
        description->setObjectName(name_of(option, "description"));
        make_secondary(description, 0.9);
        description->setText(QString::fromStdString(option.description));
        label->setToolTip(description->text());
        control->setToolTip(description->text());
        grid_->addWidget(description, grid_row++, 1, 1, 2);
        row_widgets_.push_back(description);
    }
    grid_->addWidget(row.refusal, grid_row++, 1, 1, 2);
    row.diagnostic = new DiagnosticLine(content_);
    row.diagnostic->setObjectName(name_of(option, "diagnostic"));
    grid_->addWidget(row.diagnostic, grid_row++, 1, 1, 2);
    row_widgets_.push_back(row.diagnostic);
    // A little air before the next option.
    grid_->setRowMinimumHeight(grid_row++, 4);
    rows_.push_back(std::move(row));
}

QWidget* NvramSection::flag_control(const NvramOption& option, Row& row) {
    auto* box = new QCheckBox(content_);
    box->setObjectName(name_of(option));
    box->setAccessibleName(QString::fromStdString(option.label));
    connect(box, &QCheckBox::clicked, this, [this, &option](bool on) { set(option, on); });
    row.show = [this, box, &option] {
        const ordered_json now = value(option);
        box->setChecked(now.is_boolean() && now.get<bool>());
    };
    return box;
}

QWidget* NvramSection::choice_control(const NvramOption& option, Row& row) {
    auto* combo = new QComboBox(content_);
    combo->setObjectName(name_of(option));
    for (std::size_t i = 0; i < option.choices.size(); ++i) {
        combo->addItem(QString::fromStdString(option.choices[i].display_name()), static_cast<int>(i));
    }
    connect(combo, &QComboBox::activated, this, [this, &option, combo](int index) {
        const int chosen = combo->itemData(index).toInt();
        if (chosen >= 0 && chosen < static_cast<int>(option.choices.size())) {
            set(option, option.choices[static_cast<std::size_t>(chosen)].value);
        }
    });
    row.show = [this, combo, &option] {
        const ordered_json now = value(option);
        int index = -1;
        for (std::size_t i = 0; i < option.choices.size(); ++i) {
            if (option.choices[i].value == now) {
                index = combo->findData(static_cast<int>(i));
            }
        }
        const QSignalBlocker quiet(combo);
        combo->setCurrentIndex(index);
    };
    return combo;
}

QWidget* NvramSection::named_number_control(const NvramOption& option, Row& row) {
    // The names are the values' labels; the number is what is written.
    auto* combo = new QComboBox(content_);
    combo->setObjectName(name_of(option));
    for (const auto& named : option.values) {
        combo->addItem(QString::fromStdString(named.display_name()));
    }
    const int named_count = combo->count();
    connect(combo, &QComboBox::activated, this, [this, &option, named_count](int index) {
        if (index >= 0 && index < named_count) {
            set(option, option.values[static_cast<std::size_t>(index)].value);
        }
    });
    row.show = [this, combo, named_count, &option] {
        const ordered_json now = value(option);
        const auto found = std::find_if(option.values.begin(), option.values.end(),
                                        [&now](const NvramOption::Choice& named) { return named.value == now; });
        const QSignalBlocker quiet(combo);
        // A value the names do not cover (from a preset's bytes) is shown as
        // itself, last, for as long as it is in force.
        while (combo->count() > named_count) {
            combo->removeItem(combo->count() - 1);
        }
        if (found != option.values.end()) {
            combo->setCurrentIndex(static_cast<int>(found - option.values.begin()));
        } else if (now.is_number_integer()) {
            combo->addItem(QString::number(now.get<int>()));
            combo->setCurrentIndex(named_count);
        } else {
            combo->setCurrentIndex(-1);
        }
    };
    return combo;
}

int NvramSection::fallback_number(const NvramOption& option) const {
    const ordered_json seeded = dialog_.nvram_configuration().seed_value(option);
    if (seeded.is_number_integer()) {
        return seeded.get<int>();
    }
    if (option.default_value.is_number_integer()) {
        return option.default_value.get<int>();
    }
    return option.ranges.empty() ? 0 : option.ranges.front().min;
}

QLineEdit* NvramSection::number_field(const QString& object_name, const std::vector<NvramRange>& ranges,
                                      const std::string& name, QLabel* refusal,
                                      std::function<int()> current, std::function<void(int)> commit) {
    auto* field = new QLineEdit(content_);
    field->setObjectName(object_name);
    field->setMaximumWidth(field->fontMetrics().horizontalAdvance(QStringLiteral("-0000")) + 16);
    connect(field, &QLineEdit::editingFinished, this,
            [this, field, ranges, name, refusal, current, commit] {
                const std::string entry = field->text().trimmed().toStdString();
                if (entry.empty()) {
                    // Blank goes back silently.
                    refusal->hide();
                    field->setText(QString::number(current()));
                    return;
                }
                const auto number = parse_in_ranges(ranges, entry);
                if (!number) {
                    refusal->setText(QString::fromStdString(ranges_refusal(ranges, entry, name)));
                    refusal->show();
                    field->setText(QString::number(current()));
                    return;
                }
                refusal->hide();
                if (*number != current()) {
                    commit(*number);
                } else {
                    field->setText(QString::number(*number));
                }
            });
    return field;
}

QWidget* NvramSection::number_control(const NvramOption& option, Row& row) {
    auto* holder = new QWidget(content_);
    auto* layout = new QHBoxLayout(holder);
    layout->setContentsMargins(0, 0, 0, 0);
    const auto current = [this, &option] {
        const ordered_json now = value(option);
        return now.is_number_integer() ? now.get<int>() : fallback_number(option);
    };
    QLineEdit* field =
        number_field(name_of(option), option.ranges, option.label, row.refusal, current,
                     [this, &option](int number) { set(option, number); });
    layout->addWidget(field);
    QCheckBox* none = nullptr;
    if (option.none) {
        // The word the option takes in place of a number: ticked, the field
        // goes.
        none = new QCheckBox(QString::fromStdString(option.none->display_name()), holder);
        none->setObjectName(name_of(option, "none"));
        layout->addWidget(none);
        QLabel* refusal = row.refusal;
        connect(none, &QCheckBox::clicked, this, [this, &option, refusal](bool on) {
            refusal->hide();
            set(option, on ? option.none->value : ordered_json(fallback_number(option)));
        });
    }
    layout->addStretch(1);
    row.show = [this, field, none, current, &option] {
        const bool is_none = option.none && value(option) == option.none->value;
        field->setVisible(!is_none);
        field->setText(QString::number(current()));
        if (none) {
            none->setChecked(is_none);
        }
    };
    return holder;
}

QWidget* NvramSection::numbers_control(const NvramOption& option, Row& row) {
    auto* holder = new QWidget(content_);
    auto* layout = new QHBoxLayout(holder);
    layout->setContentsMargins(0, 0, 0, 0);
    std::vector<QLineEdit*> fields;
    for (std::size_t i = 0; i < option.numbers.size(); ++i) {
        const auto& part = option.numbers[i];
        auto* part_label = new QLabel(caption_of(part), holder);
        make_secondary(part_label);
        layout->addWidget(part_label);
        const auto current = [this, &option, i] { return option.integers(value(option))[i]; };
        QLineEdit* field = number_field(
            name_of(option, std::to_string(i).c_str()), part.ranges,
            option.label + " (" + part.display_name() + ")", row.refusal, current,
            [this, &option, i](int number) {
                // Read again: another field may have committed since. Always
                // written as the whole list, even for an option one number
                // fills (one_for_all, the Integra-B's lang), which the server
                // takes as well as the single number.
                std::vector<int> values = option.integers(value(option));
                values[i] = number;
                set(option, ordered_json(values));
            });
        part_label->setBuddy(field);
        layout->addWidget(field);
        fields.push_back(field);
    }
    layout->addStretch(1);
    row.show = [this, fields, &option] {
        const std::vector<int> values = option.integers(value(option));
        for (std::size_t i = 0; i < fields.size() && i < values.size(); ++i) {
            fields[i]->setText(QString::number(values[i]));
        }
    };
    return holder;
}

QWidget* NvramSection::banks_control(const NvramOption& option, Row& row) {
    auto* holder = new QWidget(content_);
    holder->setObjectName(name_of(option));
    auto* grid = new QGridLayout(holder);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(10);
    std::vector<std::pair<int, QCheckBox*>> boxes;
    const std::vector<int> banks = option.all_banks();
    for (std::size_t i = 0; i < banks.size(); ++i) {
        const int bank = banks[i];
        auto* box = new QCheckBox(QString::number(bank), holder);
        box->setObjectName(name_of(option, ("bank" + std::to_string(bank)).c_str()));
        box->setAccessibleName(tr("%1, bank %2").arg(QString::fromStdString(option.label)).arg(bank));
        connect(box, &QCheckBox::clicked, this, [this, &option, bank](bool on) {
            set(option, with_bank(value(option), bank, on));
        });
        grid->addWidget(box, static_cast<int>(i) % BANKS_PER_COLUMN, static_cast<int>(i) / BANKS_PER_COLUMN);
        boxes.emplace_back(bank, box);
    }
    row.relabel = [this, boxes] {
        const QStringList labels = slot_labels(dialog_);
        for (const auto& [bank, box] : boxes) {
            box->setText(bank >= 0 && bank < labels.size() ? labels[bank] : QString::number(bank));
        }
    };
    row.show = [this, boxes, &option] {
        const std::vector<int> listed = listed_banks(value(option));
        for (const auto& [bank, box] : boxes) {
            box->setChecked(std::find(listed.begin(), listed.end(), bank) != listed.end());
        }
    };
    return holder;
}

QComboBox* NvramSection::slot_combo(const QString& object_name, QWidget* parent, std::function<int()> current,
                                    std::function<void(int)> commit, Row& row) {
    auto* combo = new QComboBox(parent);
    combo->setObjectName(object_name);
    for (int slot = 0; slot < SIDEWAYS_SLOTS; ++slot) {
        combo->addItem(QString::number(slot));
    }
    connect(combo, &QComboBox::activated, this, [commit](int index) {
        if (index >= 0 && index < SIDEWAYS_SLOTS) {
            commit(index);
        }
    });
    auto relabel = [this, combo] {
        const QStringList labels = slot_labels(dialog_);
        for (int slot = 0; slot < SIDEWAYS_SLOTS && slot < labels.size(); ++slot) {
            combo->setItemText(slot, labels[slot]);
        }
    };
    auto show = [combo, current] {
        const int now = current();
        const QSignalBlocker quiet(combo);
        while (combo->count() > SIDEWAYS_SLOTS) {
            combo->removeItem(combo->count() - 1);
        }
        if (now >= 0 && now < SIDEWAYS_SLOTS) {
            combo->setCurrentIndex(now);
        } else {
            combo->addItem(QString::number(now));
            combo->setCurrentIndex(SIDEWAYS_SLOTS);
        }
    };
    // A row may hold several: each part's on to the row's.
    row.relabel = [before = row.relabel, relabel] {
        if (before) {
            before();
        }
        relabel();
    };
    row.show = [before = row.show, show] {
        if (before) {
            before();
        }
        show();
    };
    return combo;
}

QWidget* NvramSection::slot_control(const NvramOption& option, Row& row) {
    const auto current = [this, &option] {
        const ordered_json now = value(option);
        return now.is_number_integer() ? now.get<int>() : fallback_number(option);
    };
    QComboBox* combo = slot_combo(name_of(option), content_, current,
                                  [this, &option](int slot) { set(option, slot); }, row);
    combo->setAccessibleName(QString::fromStdString(option.label));
    return combo;
}

QWidget* NvramSection::slots_control(const NvramOption& option, Row& row) {
    auto* holder = new QWidget(content_);
    auto* layout = new QHBoxLayout(holder);
    layout->setContentsMargins(0, 0, 0, 0);
    for (std::size_t i = 0; i < option.numbers.size(); ++i) {
        auto* part_label = new QLabel(caption_of(option.numbers[i]), holder);
        make_secondary(part_label);
        layout->addWidget(part_label);
        QComboBox* combo = slot_combo(
            name_of(option, std::to_string(i).c_str()), holder,
            [this, &option, i] { return option.integers(value(option))[i]; },
            [this, &option, i](int slot) {
                // As the fields do: the whole list, read again.
                std::vector<int> values = option.integers(value(option));
                values[i] = slot;
                set(option, ordered_json(values));
            },
            row);
        combo->setAccessibleName(QString::fromStdString(option.label + " (" + option.numbers[i].display_name() + ")"));
        part_label->setBuddy(combo);
        layout->addWidget(combo);
    }
    layout->addStretch(1);
    return holder;
}

void NvramSection::relabel_slots() {
    for (const Row& row : rows_) {
        if (row.relabel) {
            row.relabel();
        }
    }
}

ordered_json NvramSection::value(const NvramOption& option) const {
    const auto nvram = dialog_.draft().get("/nvram");
    return dialog_.nvram_configuration().value(option, nvram ? *nvram : ordered_json());
}

void NvramSection::set(const NvramOption& option, const ordered_json& value) {
    const auto nvram = dialog_.draft().get("/nvram");
    dialog_.draft().set("/nvram",
                        dialog_.nvram_configuration().setting(option, value, nvram ? *nvram : ordered_json()));
    show_values();
    Q_EMIT edited();
}

void NvramSection::show_values() {
    for (const Row& row : rows_) {
        if (row.show) {
            row.show();
        }
    }
}

void NvramSection::set_diagnostics(const std::vector<PresetDiagnostic>& diagnostics) {
    // Each option's under its row; the rest (a byte overlapping a word) in
    // the section.
    std::vector<PresetDiagnostic> rest;
    for (const auto& d : diagnostics) {
        bool placed = false;
        for (const Row& row : rows_) {
            const std::string pointer = "/nvram/configure/" + row.option->key;
            if (d.path == pointer || d.path.rfind(pointer + "/", 0) == 0) {
                placed = true;
            }
        }
        if (!placed) {
            rest.push_back(d);
        }
    }
    for (const Row& row : rows_) {
        row.diagnostic->show_for(diagnostics, "/nvram/configure/" + row.option->key);
    }
    diagnostic_->show_for(rest, "/nvram");
}

}  // namespace beebium::linux_client
