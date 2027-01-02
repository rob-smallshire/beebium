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

#ifndef BEEBIUM_LINUX_APP_CONFIGURATION_NVRAM_SECTION_HPP
#define BEEBIUM_LINUX_APP_CONFIGURATION_NVRAM_SECTION_HPP

#include "app/NewMachineDialog.hpp"
#include "preset/NvramSchema.hpp"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

class QCheckBox;
class QComboBox;
class QGridLayout;
class QLabel;
class QLineEdit;

namespace beebium::linux_client {

class DiagnosticLine;

// The configuration editor's Configuration section (client specification
// 5.11): the start-up options of a model whose firmware keeps them in
// battery-backed memory, edited on the draft's `nvram`, in the place the
// Keyboard links section has on other models. Every row comes from the
// schema, in its order: a flag is a check box, a choice a pop-up, a number
// a field, several numbers a field each, and the banks sixteen check boxes.
// A number that names a sideways slot is a pop-up of the slots, each by what
// the draft puts in it, as the banks' boxes are labelled.
// Only options that differ from the seed are written (NvramConfiguration).
//
// Its widgets are named for tests: "nvram.<key>" for an option's control
// (the first field of several numbers is "nvram.<key>.0"), "nvram.<key>.none"
// for the box that holds none, "nvram.<key>.bank<n>" for a bank,
// "nvram.<key>.refusal" for the sentence under the row.
class NvramSection : public ConfigurationSection {
    Q_OBJECT

public:
    explicit NvramSection(NewMachineDialog& dialog);

    SidebarMode mode() const override { return SidebarMode::keyboard; }
    QString label() const override;
    bool changed() const override { return dialog_.draft().changed("/nvram"); }
    void reload() override;
    void set_diagnostics(const std::vector<PresetDiagnostic>& diagnostics) override;

private:
    struct Row {
        const NvramOption* option = nullptr;
        QLabel* refusal = nullptr;
        DiagnosticLine* diagnostic = nullptr;
        std::function<void()> show;  // show the value in force
        // Name the slots again by what the draft puts in them.
        std::function<void()> relabel;
    };

    void add_row(const NvramOption& option, int& grid_row);
    QWidget* flag_control(const NvramOption& option, Row& row);
    QWidget* choice_control(const NvramOption& option, Row& row);
    QWidget* named_number_control(const NvramOption& option, Row& row);
    QWidget* number_control(const NvramOption& option, Row& row);
    QWidget* numbers_control(const NvramOption& option, Row& row);
    QWidget* banks_control(const NvramOption& option, Row& row);
    QWidget* slot_control(const NvramOption& option, Row& row);
    QWidget* slots_control(const NvramOption& option, Row& row);
    // A pop-up of the sixteen slots by their contents; a number outside
    // them shows as itself, last, while it is in force.
    QComboBox* slot_combo(const QString& object_name, QWidget* parent, std::function<int()> current,
                          std::function<void(int)> commit, Row& row);
    // A field for a number in ranges: a refused entry goes back, with the
    // sentence under the row; a blank one goes back silently.
    QLineEdit* number_field(const QString& object_name, const std::vector<NvramRange>& ranges,
                            const std::string& name, QLabel* refusal,
                            std::function<int()> current, std::function<void(int)> commit);
    // The number shown when the option holds none: the seed's, else the
    // schema's default, else the lowest.
    int fallback_number(const NvramOption& option) const;

    nlohmann::ordered_json value(const NvramOption& option) const;
    void set(const NvramOption& option, const nlohmann::ordered_json& value);
    void show_values();
    void relabel_slots();

    NewMachineDialog& dialog_;
    std::optional<NvramSchema> schema_;
    QWidget* content_;
    QLabel* heading_;
    QGridLayout* grid_;
    std::vector<QWidget*> row_widgets_;
    std::vector<Row> rows_;
    DiagnosticLine* diagnostic_;
};

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_CONFIGURATION_NVRAM_SECTION_HPP
