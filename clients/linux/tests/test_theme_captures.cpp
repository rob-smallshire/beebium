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

// Pictures of the client's screens in a desktop theme, for a person to
// review its legibility (#324): the Welcome window's pages, New Machine's
// sections, and each sidebar mode of machines launched from real presets.
// Nothing is asserted beyond the screens appearing; the PNGs are the result.
//
// Runs only when BEEBIUM_CAPTURE_DIRPATH names a directory to write into.
// BEEBIUM_CAPTURE_THEME picks the theme, as a desktop would give it:
//   pixonyx     Raspberry Pi OS's dark theme as qt6ct applies it (its
//               "gtk2" style falls back to Fusion), the default
//   gnome-dark  Fusion with a dark palette, as a GNOME dark session's
//   light       Fusion's own light palette
// The servers are those beside BEEBIUM_TEST_SERVER_FILEPATH, real ones, so
// the presets, libraries and extensions are what a user sees.

#include "app/Application.hpp"
#include "app/CassetteDeckRow.hpp"
#include "app/HomeWindow.hpp"
#include "app/MachineSession.hpp"
#include "app/MainWindow.hpp"
#include "app/NewMachineDialog.hpp"
#include "app/SidebarMode.hpp"
#include "servers/ServerLauncher.hpp"

#include "RealServer.hpp"
#include "ThemePalettes.hpp"
#include "WaitUntil.hpp"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QComboBox>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPalette>
#include <QProcessEnvironment>
#include <QStyleFactory>
#include <QTimer>
#include <QToolTip>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <memory>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;

namespace {

QString theme_name() {
    const QString name = QProcessEnvironment::systemEnvironment().value(QStringLiteral("BEEBIUM_CAPTURE_THEME"));
    return name.isEmpty() ? QStringLiteral("pixonyx") : name;
}

void apply_theme(const QString& name) {
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    if (name == QLatin1String("pixonyx")) {
        QApplication::setPalette(pixonyx());
    } else if (name == QLatin1String("gnome-dark")) {
        QApplication::setPalette(gnome_dark());
    } else {
        QApplication::setPalette(QApplication::style()->standardPalette());
    }
}

struct Captures {
    QDir directory;
    QString theme;
    int count = 0;

    void save(QWidget* widget, const QString& name) {
        settle(std::chrono::milliseconds(400));
        const QString filepath = directory.filePath(theme + QStringLiteral("-") + name + QStringLiteral(".png"));
        CHECK(widget->grab().save(filepath));
        ++count;
    }

    static void settle(std::chrono::milliseconds time) {
        wait_until([] { return false; }, time);
    }
};

QAction* action_named(QMenu* menu, const QString& text) {
    for (QAction* action : menu->actions()) {
        if (action->text().remove(QLatin1Char('&')) == text) {
            return action;
        }
    }
    return nullptr;
}

QMenu* menu_named(QMainWindow* window, const QString& text) {
    for (QAction* action : window->menuBar()->actions()) {
        if (action->text().remove(QLatin1Char('&')) == text) {
            return action->menu();
        }
    }
    return nullptr;
}

// The modal dialog the action opens, captured and then dismissed.
void capture_dialog(Captures& captures, QAction* opens, const QString& name) {
    bool seen = false;
    QTimer::singleShot(1500, [&] {
        if (QWidget* dialog = QApplication::activeModalWidget()) {
            captures.save(dialog, name);
            seen = true;
            dialog->close();
        }
    });
    opens->trigger();
    CHECK(seen);
}

// The first item of the deck's Library: a tape borrowed, its row shown,
// then its library actions' dialogs.
void capture_cassette(MainWindow* window, Captures& captures, const QString& name) {
    auto* deck = window->findChild<CassetteDeckRow*>();
    REQUIRE(deck);
    Q_EMIT deck->browse_menu()->aboutToShow();
    QMenu* library = nullptr;
    for (QAction* action : deck->browse_menu()->actions()) {
        library = action->text() == QStringLiteral("Library") ? action->menu() : library;
    }
    REQUIRE(library);
    REQUIRE_FALSE(library->actions().isEmpty());
    library->actions().front()->trigger();
    REQUIRE(wait_until([&] { return deck->shows_library_badge(); }, std::chrono::seconds(10)));
    captures.save(window, name + QStringLiteral("-storage-tape"));
    std::unique_ptr<QMenu> actions(deck->make_library_menu());
    if (!actions) {
        return;  // a tape the library does not let a user write
    }
    for (QAction* action : actions->actions()) {
        const QString text = action->text();
        capture_dialog(captures, action,
                       name + QStringLiteral("-dialog-") + text.toLower().remove(QLatin1Char('.')).replace(QLatin1Char(' '), QLatin1Char('-')));
    }
}

// A tooltip as the desktop shows it, over the widget.
void capture_tooltip(QWidget* over, const QString& text, Captures& captures, const QString& name) {
    QToolTip::showText(over->mapToGlobal(QPoint(4, 4)), text, over);
    Captures::settle(std::chrono::milliseconds(300));
    for (QWidget* top : QApplication::topLevelWidgets()) {
        if (top->inherits("QTipLabel") && top->isVisible()) {
            captures.save(top, name);
        }
    }
    QToolTip::hideText();
}

// A machine launched from the preset, each sidebar mode shown in turn, then
// the window's menus; the machine shut down after.
void capture_machine(Application& client, Captures& captures, const QString& preset_id,
                     const QString& name, bool with_tape = false, bool lose_server = false) {
    const std::size_t before = client.windows().size();
    client.launch_preset_by_id(preset_id, client.home_window());
    REQUIRE(wait_until([&] { return client.windows().size() > before; }, std::chrono::seconds(60)));
    MainWindow* window = client.windows().back();
    window->resize(1280, 860);
    if (!wait_until([&] { return window->session().connected(); }, std::chrono::seconds(30))) {
        captures.save(window, name + QStringLiteral("-not-connected"));
        FAIL("The machine window did not connect.");
    }
    Captures::settle(std::chrono::seconds(3));  // the machine boots, the sidebar fills
    QMenu* view = menu_named(window, QStringLiteral("View"));
    REQUIRE(view);
    for (SidebarMode mode : offered_sidebar_modes()) {
        QAction* show = action_named(view, sidebar_mode_label(mode));
        REQUIRE(show);
        show->trigger();
        captures.save(window, name + QStringLiteral("-") + sidebar_mode_label(mode).toLower().remove(QLatin1Char(' ')));
    }
    if (with_tape) {
        action_named(view, sidebar_mode_label(SidebarMode::storage))->trigger();
        capture_cassette(window, captures, name);
        capture_tooltip(window->findChild<QLabel*>(QStringLiteral("mappingName")),
                        QStringLiteral("The keyboard mapping in use"), captures, name + QStringLiteral("-tooltip"));
    }
    for (const QString& title : {QStringLiteral("File"), QStringLiteral("View")}) {
        QMenu* menu = menu_named(window, title);
        REQUIRE(menu);
        menu->popup(window->mapToGlobal(QPoint(0, 0)));
        captures.save(menu, name + QStringLiteral("-menu-") + title.toLower());
        menu->hide();
    }
    if (lose_server && window->session().launched_server()) {
        // The server gone without a word: the window says so over the picture.
        terminate_process(window->session().launched_server()->pid);
        Captures::settle(std::chrono::seconds(8));
        captures.save(window, name + QStringLiteral("-connection-lost"));
    }
    window->set_quitting(true);
    window->close();
    wait_until([&] { return client.windows().size() == before; }, std::chrono::seconds(30));
}

}  // namespace

TEST_CASE("The client's screens in a desktop theme, as pictures for review", "[theme][capture]") {
    const auto environment = QProcessEnvironment::systemEnvironment();
    const QString capture_dirpath = environment.value(QStringLiteral("BEEBIUM_CAPTURE_DIRPATH"));
    if (capture_dirpath.isEmpty()) {
        SKIP("Set BEEBIUM_CAPTURE_DIRPATH to capture the client's screens.");
    }
    const QString server_filepath = RealServer::executable_filepath();
    if (server_filepath.isEmpty()) {
        SKIP("No real server at BEEBIUM_TEST_SERVER_FILEPATH to run.");
    }
    QTemporaryDir user;
    REQUIRE(user.isValid());
    qputenv("BEEBIUM_USER_DIRPATH", user.path().toLocal8Bit());
    REQUIRE(QDir().mkpath(capture_dirpath));
    Captures captures{QDir(capture_dirpath), theme_name()};
    apply_theme(captures.theme);

    Application client(QRhiWidget::Api::OpenGL);
    client.settings().clear_machines();
    client.settings().set_servers_dirpath(QFileInfo(server_filepath).absolutePath());
    client.handle_arguments({});
    HomeWindow* home = client.home_window();
    REQUIRE(home);
    home->resize(1100, 760);
    Captures::settle(std::chrono::seconds(5));  // the presets listed, their thumbnails drawn
    const std::array<std::pair<HomePage, const char*>, 3> pages{
        {{HomePage::presets, "welcome-presets"},
         {HomePage::saved_machines, "welcome-recent"},
         {HomePage::running_machines, "welcome-discovered"}}};
    for (const auto& [page, name] : pages) {
        home->show_page(page);
        captures.save(home, QString::fromLatin1(name));
    }
    home->show_page(HomePage::presets);

    client.new_machine(home);
    NewMachineDialog* dialog = client.new_machine_dialog();
    REQUIRE(dialog);
    const QSize default_size = dialog->size();
    dialog->resize(900, 1000);
    Captures::settle(std::chrono::seconds(3));
    QListWidget* sections = dialog->section_list();
    for (int row = 0; row < sections->count(); ++row) {
        sections->setCurrentRow(row);
        captures.save(dialog, QStringLiteral("new-machine-") + sections->item(row)->text().toLower());
    }
    // As the dialog first opens, where a section squeezed to fit shows it,
    // on a Model B, whose Keyboard section holds the startup links.
    dialog->resize(default_size);
    QComboBox* picker = dialog->preset_picker();
    const int model_b = picker->findText(QStringLiteral("  Model B"));
    REQUIRE(model_b >= 0);
    picker->setCurrentIndex(model_b);
    Q_EMIT picker->activated(model_b);
    Captures::settle(std::chrono::seconds(3));
    for (int row = 0; row < sections->count(); ++row) {
        sections->setCurrentRow(row);
        captures.save(dialog, QStringLiteral("new-machine-default-size-") + sections->item(row)->text().toLower());
    }
    dialog->hide();

    capture_machine(client, captures, QStringLiteral("model-b-disc"), QStringLiteral("model-b-disc"), true, true);
    capture_machine(client, captures, QStringLiteral("model-b-plus-128k-music-5000"),
                    QStringLiteral("music-5000"));
    capture_machine(client, captures, QStringLiteral("model-b-disc-aun-80"), QStringLiteral("aun-80"));
    capture_machine(client, captures, QStringLiteral("model-b-l3fs-aun"), QStringLiteral("l3fs"));
    CHECK(captures.count > 0);
}
