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

// The floppy drives (client specification 9): the server's snapshot and
// events, and inserts, ejects and blank discs with classified outcomes.

#include "app/ClientSettings.hpp"
#include "app/ErrorPresentation.hpp"
#include "app/LibraryListing.hpp"
#include "app/SessionDiscs.hpp"
#include "app/SessionIndicators.hpp"
#include "app/SessionPeripherals.hpp"
#include "app/StorageSidebar.hpp"

#include "FakeBeebiumServer.hpp"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QToolButton>
#include <QFileInfo>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <memory>
#include <optional>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;

namespace {

std::shared_ptr<grpc::Channel> channel_to(const FakeServer& server) {
    return grpc::CreateChannel(server.endpoint().toStdString(), grpc::InsecureChannelCredentials());
}

struct Connected {
    FakeServer server;
    SessionDiscs discs;
    explicit Connected(bool controller = true) {
        server.disc.has_controller = controller;
        discs.start(channel_to(server));
        REQUIRE(wait_until([&] { return discs.loaded(); }));
        REQUIRE(wait_until([&] { return server.disc.subscriptions == 1; }));
        // Connected once the library has answered too: a test that starts
        // again to have a changed library listed would otherwise drop this
        // listing while it is still queued, and the server would see one.
        REQUIRE(wait_until([&] { return !discs.library_discs().empty(); }));
    }
    ~Connected() { discs.stop(); }
    DriveInfo::State state(int number) const { return discs.drive(number)->state; }
};

}  // namespace

TEST_CASE("A disc path goes as an encoded file URL, and comes back from either form",
          "[storage][url]") {
    CHECK(disc_url_for_path(QStringLiteral("/home/u/My Discs/Elite 2.ssd")) ==
          QStringLiteral("file:///home/u/My%20Discs/Elite%202.ssd"));
    CHECK(path_for_disc_url(QStringLiteral("file:///home/u/My%20Discs/Elite%202.ssd")) ==
          QStringLiteral("/home/u/My Discs/Elite 2.ssd"));
    // Mounted by a preset or the command line: a bare path, spaces as they are.
    CHECK(path_for_disc_url(QStringLiteral("/opt/discs/Welcome Disc.ssd")) ==
          QStringLiteral("/opt/discs/Welcome Disc.ssd"));
}

TEST_CASE("The drives are the server's snapshot, then its events", "[storage]") {
    Connected c;
    CHECK(c.discs.has_controller());
    CHECK(c.discs.controller_type() == QStringLiteral("WD1770"));
    REQUIRE(c.discs.drives().size() == 2);
    CHECK(c.state(0) == DriveInfo::State::empty);
    c.server.disc.announce(beebium::DISC_EVENT_MOTOR_ON, 1);
    REQUIRE(wait_until([&] { return c.discs.drive(1)->motor_on; }));
    c.server.disc.announce(beebium::DISC_EVENT_MOTOR_OFF, 1);
    REQUIRE(wait_until([&] { return !c.discs.drive(1)->motor_on; }));
}

TEST_CASE("No disc controller is a state, not an error", "[storage]") {
    Connected c(false);
    CHECK_FALSE(c.discs.has_controller());
    CHECK(c.discs.drives().empty());
}

TEST_CASE("An insert sends the encoded URL and the drive loads from the event",
          "[storage][insert]") {
    Connected c;
    std::optional<DiscOutcome> outcome;
    QObject::connect(&c.discs, &SessionDiscs::insert_finished,
                     [&](int, const QString&, const DiscOutcome& o) { outcome = o; });
    c.discs.insert(0, QStringLiteral("/tmp/With Space.ssd"));
    REQUIRE(wait_until([&] { return outcome.has_value(); }));
    CHECK(outcome->ok);
    {
        std::lock_guard lock(c.server.disc.calls_mutex);
        REQUIRE(c.server.disc.inserted_urls.size() == 1);
        CHECK(c.server.disc.inserted_urls[0] == "file:///tmp/With%20Space.ssd");
    }
    REQUIRE(wait_until([&] { return c.state(0) == DriveInfo::State::loaded; }));
    CHECK(c.discs.drive(0)->format == QStringLiteral("SSD"));
    CHECK(c.discs.drive(0)->sides == 1);
}

TEST_CASE("A failed insert comes back classified, in the server's own words",
          "[storage][insert]") {
    Connected c;
    {
        std::lock_guard lock(c.server.disc.calls_mutex);
        c.server.disc.fail_next_insert = std::make_pair(
            beebium::DISC_ERROR_KIND_UNRECOGNISED, std::string("no handler for this image"));
    }
    std::optional<DiscOutcome> outcome;
    QObject::connect(&c.discs, &SessionDiscs::insert_finished,
                     [&](int, const QString&, const DiscOutcome& o) { outcome = o; });
    c.discs.insert(1, QStringLiteral("/tmp/notes.txt"));
    REQUIRE(wait_until([&] { return outcome.has_value(); }));
    CHECK_FALSE(outcome->ok);
    CHECK(outcome->kind == beebium::DISC_ERROR_KIND_UNRECOGNISED);
    CHECK(outcome->message == QStringLiteral("no handler for this image"));
    CHECK(c.state(1) == DriveInfo::State::empty);
}

TEST_CASE("A safe eject waits on a busy drive until cancelled or forced", "[storage][eject]") {
    Connected c;
    c.discs.insert(0, QStringLiteral("/tmp/a.ssd"));
    REQUIRE(wait_until([&] { return c.state(0) == DriveInfo::State::loaded; }));
    {
        std::lock_guard lock(c.server.disc.calls_mutex);
        c.server.disc.drive_busy = true;
    }
    c.discs.eject(0, false);
    REQUIRE(wait_until([&] { return c.state(0) == DriveInfo::State::ejecting; }));
    c.discs.cancel_eject(0);
    REQUIRE(wait_until([&] { return c.state(0) == DriveInfo::State::loaded; }));
    c.discs.eject(0, false);
    REQUIRE(wait_until([&] { return c.state(0) == DriveInfo::State::ejecting; }));
    c.discs.eject(0, true);  // Force Eject
    REQUIRE(wait_until([&] { return c.state(0) == DriveInfo::State::empty; }));
    std::lock_guard lock(c.server.disc.calls_mutex);
    CHECK(c.server.disc.immediate_ejects == 1);
}

TEST_CASE("A write failure comes by the status and by events, and clears", "[storage][write-failure]") {
    const std::string sentence =
        "The disc image a.ssd could not be written: it is gone. Changes since then are held in "
        "memory.";
    Connected c;
    c.discs.insert(0, QStringLiteral("/tmp/a.ssd"));
    REQUIRE(wait_until([&] { return c.state(0) == DriveInfo::State::loaded; }));
    CHECK(c.discs.drive(0)->write_failure.isEmpty());
    c.server.disc.set_write_failure(0, sentence);
    REQUIRE(wait_until([&] { return !c.discs.drive(0)->write_failure.isEmpty(); }));
    CHECK(c.discs.drive(0)->write_failure == QString::fromStdString(sentence));
    // A window connecting now has it from the first status.
    c.discs.stop();
    c.discs.start(channel_to(c.server));
    REQUIRE(wait_until([&] { return c.discs.loaded() && c.discs.drive(0); }));
    CHECK(c.discs.drive(0)->write_failure == QString::fromStdString(sentence));
    c.server.disc.set_write_failure(0, {});
    REQUIRE(wait_until([&] { return c.discs.drive(0)->write_failure.isEmpty(); }));
    // A safe eject whose last write failed is cancelled, carrying the failure.
    beebium::DiscEvent cancelled;
    cancelled.set_type(beebium::DISC_EVENT_EJECT_CANCELLED);
    cancelled.set_drive(0);
    cancelled.set_write_failure(sentence);
    c.server.disc.push(cancelled);
    REQUIRE(wait_until([&] { return !c.discs.drive(0)->write_failure.isEmpty(); }));
    CHECK(c.state(0) == DriveInfo::State::loaded);
}

TEST_CASE("A safe eject of a quiet drive completes by itself", "[storage][eject]") {
    Connected c;
    c.discs.insert(0, QStringLiteral("/tmp/a.ssd"));
    REQUIRE(wait_until([&] { return c.state(0) == DriveInfo::State::loaded; }));
    c.discs.eject(0, false);
    REQUIRE(wait_until([&] { return c.state(0) == DriveInfo::State::empty; }));
    CHECK(c.discs.drive(0)->disc_name.isEmpty());
}

TEST_CASE("The blank discs are the server's templates; one is made with its extension",
          "[storage][blank]") {
    Connected c;
    REQUIRE(wait_until([&] { return c.discs.blank_discs().size() == 2; }));
    CHECK(c.discs.blank_discs()[0].extension() == QStringLiteral(".dsd"));
    QTemporaryDir directory;
    std::optional<DiscOutcome> outcome;
    QObject::connect(&c.discs, &SessionDiscs::create_finished,
                     [&](const QString&, const DiscOutcome& o) { outcome = o; });
    c.discs.create_disc(QStringLiteral("Acorn DFS 80T DS 400K"), directory.filePath(QStringLiteral("Mine")));
    REQUIRE(wait_until([&] { return outcome.has_value(); }));
    CHECK(outcome->ok);
    CHECK(outcome->created_path == directory.filePath(QStringLiteral("Mine.dsd")));
    CHECK(QFileInfo::exists(outcome->created_path));

    outcome.reset();
    c.discs.create_disc(QStringLiteral("Acorn DFS 80T DS 400K"),
                        directory.filePath(QStringLiteral("Wrong.ssd")));
    REQUIRE(wait_until([&] { return outcome.has_value(); }));
    CHECK_FALSE(outcome->ok);
    CHECK(outcome->kind == beebium::CREATE_DISC_ERROR_KIND_WRONG_EXTENSION);
}

TEST_CASE("The library's floppy discs are listed once on connect, usable or not",
          "[storage][library]") {
    Connected c;
    REQUIRE(wait_until([&] { return c.discs.library_discs().size() == 3; }));
    CHECK(c.server.library.list_requests == 1);
    CHECK(c.server.library.last_kind == beebium::LIBRARY_ITEM_KIND_FLOPPY_DISC);
    const LibraryEntry& welcome = c.discs.library_discs()[0];
    CHECK(welcome.id == QStringLiteral("acorn-welcome-disc_1_22"));
    CHECK(welcome.title == QStringLiteral("Acorn Welcome Disc 1.22"));
    CHECK(welcome.description == QStringLiteral("The disc that came with the BBC Micro."));
    CHECK(welcome.usable);
    CHECK(welcome.writable);
    CHECK_FALSE(c.discs.library_discs()[1].usable);
}

TEST_CASE("The Library menu holds the usable discs only, sorted by title as read",
          "[storage][library]") {
    const std::vector<LibraryEntry> listed{
        {QStringLiteral("b"), QStringLiteral("welcome"), {}, {}, true, true},
        {QStringLiteral("c"), QStringLiteral("Music"), {}, {}, false, true},
        {QStringLiteral("z"), QStringLiteral("Econet"), {}, {}, true, true},
        {QStringLiteral("a"), QStringLiteral("Econet"), {}, {}, true, true},
    };
    QStringList order;
    for (const LibraryEntry& disc : visible_library_entries(listed)) {
        order << disc.id;
    }
    // Case aside, by title; the id keeps equal titles in a steady order.
    CHECK(order == QStringList{QStringLiteral("a"), QStringLiteral("z"), QStringLiteral("b")});
    CHECK(visible_library_entries({}).empty());
}

TEST_CASE("The Library menu holds the machine's own discs first, then the built-in ones, each by title",
          "[storage][library]") {
    const std::vector<LibraryEntry> listed{
        {QStringLiteral("welcome"), QStringLiteral("Acorn Welcome Disc"), {}, {}, true, true, false},
        {QStringLiteral("amplinex_002"), QStringLiteral("Amplinex 002"), {}, {}, true, true, true},
        {QStringLiteral("econet"), QStringLiteral("Acorn Econet Utilities"), {}, {}, true, true, false},
        {QStringLiteral("amplinex_001"), QStringLiteral("Amplinex 001"), {}, {}, true, true, true},
        {QStringLiteral("amplinex_003"), QStringLiteral("Amplinex 003"), {}, {}, false, true, true},
    };
    QStringList order;
    for (const LibraryEntry& disc : visible_library_entries(listed)) {
        order << disc.id;
    }
    CHECK(order == QStringList{QStringLiteral("amplinex_001"), QStringLiteral("amplinex_002"),
                               QStringLiteral("econet"), QStringLiteral("welcome")});
}

TEST_CASE("A Library menu separates the machine's own items from the built-in ones only when it has both",
          "[storage][library]") {
    const auto layout = [](std::initializer_list<bool> from_preset) {
        QMenu menu;
        LibraryMenuSections sections(&menu);
        for (bool preset : from_preset) {
            sections.before_item(preset);
            menu.addAction(preset ? QStringLiteral("p") : QStringLiteral("b"));
        }
        QString texts;
        for (QAction* action : menu.actions()) {
            texts += action->isSeparator() ? QStringLiteral("-") : action->text();
        }
        return texts;
    };
    CHECK(layout({true, true, false, false}) == QStringLiteral("pp-bb"));
    CHECK(layout({true, true}) == QStringLiteral("pp"));
    CHECK(layout({false, false}) == QStringLiteral("bb"));
    CHECK(layout({}).isEmpty());
}

TEST_CASE("A library disc is inserted by its bare id, never as a file URL",
          "[storage][library]") {
    Connected c;
    std::optional<DiscOutcome> outcome;
    QObject::connect(&c.discs, &SessionDiscs::library_insert_finished,
                     [&](int, const QString&, const DiscOutcome& o) { outcome = o; });
    c.discs.insert_from_library(0, QStringLiteral("acorn-welcome-disc_1_22"),
                                QStringLiteral("Acorn Welcome Disc 1.22"));
    REQUIRE(wait_until([&] { return outcome.has_value(); }));
    CHECK(outcome->ok);
    {
        std::lock_guard lock(c.server.disc.calls_mutex);
        CHECK(c.server.disc.inserted_urls == std::vector<std::string>{"acorn-welcome-disc_1_22"});
    }
    REQUIRE(wait_until([&] { return c.state(0) == DriveInfo::State::loaded; }));
    CHECK(c.discs.drive(0)->disc_name == QStringLiteral("Acorn Welcome Disc 1.22"));
}

TEST_CASE("A borrowed disc is known by the drive status, read again after its insert",
          "[storage][library]") {
    Connected c;
    c.discs.insert_from_library(0, QStringLiteral("acorn-welcome-disc_1_22"),
                                QStringLiteral("Acorn Welcome Disc 1.22"));
    // The insert event carries no library fields; the status does.
    REQUIRE(wait_until([&] { return !c.discs.drive(0)->library_id.isEmpty(); }));
    CHECK(c.discs.drive(0)->library_id == QStringLiteral("acorn-welcome-disc_1_22"));
    CHECK(c.discs.drive(0)->library_title == QStringLiteral("Acorn Welcome Disc 1.22"));
    CHECK(c.discs.drive(0)->borrowed());
    c.discs.eject(0, false);
    REQUIRE(wait_until([&] { return c.state(0) == DriveInfo::State::empty; }));
    CHECK_FALSE(c.discs.drive(0)->borrowed());
    CHECK(c.discs.drive(0)->library_title.isEmpty());
    // The user's own file is not borrowed, wherever it came from.
    QTemporaryDir directory;
    const QString path = directory.filePath(QStringLiteral("Elite.ssd"));
    c.discs.insert(0, path);
    REQUIRE(wait_until([&] { return c.state(0) == DriveInfo::State::loaded; }));
    wait_until([] { return false; }, std::chrono::milliseconds(100));
    CHECK_FALSE(c.discs.drive(0)->borrowed());
}

TEST_CASE("A disc borrowed before the window connected is known from the first status",
          "[storage][library]") {
    FakeServer server;
    {
        std::lock_guard lock(server.disc.calls_mutex);
        auto& drive = server.disc.drives[1];
        drive.state = beebium::DISC_DRIVE_STATE_LOADED;
        drive.name = "Acorn Econet Utilities";
        drive.url = "acorn-econet-utilities";
        drive.library_id = "acorn-econet-utilities";
        drive.library_title = "Acorn Econet Utilities";
    }
    SessionDiscs discs;
    discs.start(channel_to(server));
    REQUIRE(wait_until([&] { return discs.loaded(); }));
    CHECK(discs.drive(1)->borrowed());
    CHECK(discs.drive(1)->library_title == QStringLiteral("Acorn Econet Utilities"));
    CHECK_FALSE(discs.drive(0)->borrowed());
    discs.stop();
}

TEST_CASE("A borrowed disc's working copy is saved to a path, or restored from the master",
          "[storage][library][actions]") {
    Connected c;
    REQUIRE(wait_until([&] { return !c.discs.library_discs().empty(); }));
    CHECK(c.discs.library_disc(QStringLiteral("acorn-welcome-disc_1_22"))->filename ==
          QStringLiteral("acorn-welcome-disc_1_22.ssd"));
    CHECK(c.discs.library_disc(QStringLiteral("no-such-disc")) == nullptr);
    c.discs.insert_from_library(0, QStringLiteral("acorn-welcome-disc_1_22"),
                                QStringLiteral("Acorn Welcome Disc 1.22"));
    REQUIRE(wait_until([&] { return c.discs.drive(0)->borrowed(); }));

    QTemporaryDir directory;
    std::optional<DiscOutcome> saved;
    QObject::connect(&c.discs, &SessionDiscs::save_copy_finished,
                     [&](int, const QString&, const DiscOutcome& o) { saved = o; });
    c.discs.save_disc_copy(0, QStringLiteral("Acorn Welcome Disc 1.22"),
                           directory.filePath(QStringLiteral("Mine")));
    REQUIRE(wait_until([&] { return saved.has_value(); }));
    CHECK(saved->ok);
    CHECK(saved->created_path == directory.filePath(QStringLiteral("Mine.ssd")));
    CHECK(QFileInfo::exists(saved->created_path));
    {
        std::lock_guard lock(c.server.disc.calls_mutex);
        // The file dialog has already asked about replacing it.
        CHECK(c.server.disc.last_save_overwrite == true);
    }

    std::optional<DiscOutcome> restored;
    QObject::connect(&c.discs, &SessionDiscs::restore_finished,
                     [&](int, const QString&, const DiscOutcome& o) { restored = o; });
    c.discs.restore_original(0, QStringLiteral("Acorn Welcome Disc 1.22"));
    REQUIRE(wait_until([&] { return restored.has_value(); }));
    CHECK(restored->ok);
    {
        std::lock_guard lock(c.server.disc.calls_mutex);
        CHECK(c.server.disc.restores == 1);
    }
    // Out and in again, and still borrowed once the status is read.
    REQUIRE(wait_until([&] {
        return c.state(0) == DriveInfo::State::loaded && c.discs.drive(0)->borrowed();
    }));
}

// --- the Storage mode -----------------------------------------------------------------

namespace {

QAction* menu_action(QMenu* menu, const QString& text) {
    for (QAction* action : menu->actions()) {
        if (action->text().remove(QLatin1Char('&')) == text) {
            return action;
        }
    }
    FAIL("no menu item " << text.toStdString());
    return nullptr;
}

struct Shown {
    Connected c;
    QTemporaryDir directory;
    ClientSettings settings{directory.filePath(QStringLiteral("Beebium.conf"))};
    bool local = true;
    StorageSidebar sidebar{c.discs, &settings, [this] { return local; }};
    explicit Shown(bool controller = true) : c(controller) {
        sidebar.show();
        REQUIRE(wait_until([&] { return !sidebar.rows().empty() || !controller; }));
    }
    DriveRow* row(int number) { return sidebar.row(number); }
    QString touch(const QString& name) {
        const QString path = directory.filePath(name);
        QFile file(path);
        REQUIRE(file.open(QIODevice::WriteOnly));
        return path;
    }
};

}  // namespace

TEST_CASE("A drive's Browse and Eject are bare icons, Browse with its menu arrow",
          "[storage][sidebar]") {
    Shown s;
    QToolButton* browse = s.row(0)->browse_button();
    QToolButton* eject = s.row(0)->eject_button();
    for (QToolButton* button : {browse, eject}) {
        CHECK(button->autoRaise());  // no border until the pointer is over it
        CHECK(button->toolButtonStyle() == Qt::ToolButtonIconOnly);
        CHECK_FALSE(button->icon().isNull());
        CHECK_FALSE(button->toolTip().isEmpty());
    }
    CHECK(browse->popupMode() == QToolButton::MenuButtonPopup);
    CHECK(browse->menu() != nullptr);
}

TEST_CASE("Each drive has its row; for a remote server its menu offers the library, not files",
          "[storage][sidebar]") {
    Shown s;
    REQUIRE(s.sidebar.rows().size() == 2);
    CHECK(s.row(0)->state_text() == QStringLiteral("Empty - Drop disc image here"));
    CHECK(s.row(0)->browse_button()->isEnabled());
    CHECK_FALSE(s.row(0)->eject_button()->isEnabled());
    s.local = false;
    s.row(0)->refresh();
    CHECK(s.row(0)->state_text() == QStringLiteral("Empty - server is on another host"));
    // Still offered: a library disc goes by its id, and no path crosses.
    CHECK(s.row(0)->browse_button()->isEnabled());
    QMenu* menu = s.row(0)->browse_menu();
    Q_EMIT menu->aboutToShow();
    CHECK_FALSE(menu_action(menu, QStringLiteral("Browse..."))->isEnabled());
    CHECK_FALSE(menu_action(menu, QStringLiteral("Recent"))->isEnabled());
    CHECK_FALSE(menu_action(menu, QStringLiteral("New Blank Disc"))->isEnabled());
    CHECK(menu_action(menu, QStringLiteral("Library"))->isEnabled());
    CHECK(s.row(0)->drop_refusal() == QStringLiteral("Server is on another host"));
}

TEST_CASE("An empty drive's menu ends in Library: the usable discs by title, inserting by id",
          "[storage][sidebar][library]") {
    Shown s;
    REQUIRE(wait_until([&] { return s.c.discs.library_discs().size() == 3; }));
    QMenu* menu = s.row(1)->browse_menu();
    Q_EMIT menu->aboutToShow();
    QStringList top;
    for (QAction* action : menu->actions()) {
        top << action->text();
    }
    CHECK(top == QStringList{QStringLiteral("Browse..."), QStringLiteral("Recent"),
                             QStringLiteral("New Blank Disc"), QStringLiteral("Library")});
    QMenu* library = menu_action(menu, QStringLiteral("Library"))->menu();
    REQUIRE(library);
    CHECK(library->toolTipsVisible());
    QStringList titles;
    for (QAction* action : library->actions()) {
        titles << action->text();
    }
    CHECK(titles == QStringList{QStringLiteral("Acorn Econet Utilities"),
                                QStringLiteral("Acorn Welcome Disc 1.22")});
    QAction* welcome = menu_action(library, QStringLiteral("Acorn Welcome Disc 1.22"));
    CHECK(welcome->toolTip() == QStringLiteral("The disc that came with the BBC Micro."));
    welcome->trigger();
    REQUIRE(wait_until([&] {
        return s.row(1)->state_text() == QStringLiteral("Acorn Welcome Disc 1.22");
    }));
    {
        std::lock_guard lock(s.c.server.disc.calls_mutex);
        CHECK(s.c.server.disc.inserted_urls == std::vector<std::string>{"acorn-welcome-disc_1_22"});
    }
    // Recent is for the user's own files.
    wait_until([] { return false; }, std::chrono::milliseconds(100));
    CHECK(s.settings.recent_discs().isEmpty());
}

TEST_CASE("A drive's Library lists the machine's own discs, a separator, then the built-in discs",
          "[storage][sidebar][library]") {
    Shown s;
    {
        std::lock_guard lock(s.c.server.library.mutex);
        auto& discs = s.c.server.library.floppy_discs;
        discs.push_back({"amplinex_002", "Amplinex 002", true, "", true, "", ".ssd", true});
        discs.push_back({"amplinex_001", "Amplinex 001", true, "", true, "", ".ssd", true});
    }
    s.c.discs.start(channel_to(s.c.server));
    REQUIRE(wait_until([&] { return s.c.server.library.list_requests == 2; }));
    REQUIRE(wait_until([&] { return !s.sidebar.rows().empty() && s.c.discs.library_discs().size() == 5; }));
    QMenu* menu = s.row(0)->browse_menu();
    Q_EMIT menu->aboutToShow();
    QMenu* library = menu_action(menu, QStringLiteral("Library"))->menu();
    REQUIRE(library);
    QStringList texts;
    for (QAction* action : library->actions()) {
        texts << (action->isSeparator() ? QStringLiteral("-") : action->text());
    }
    CHECK(texts == QStringList{QStringLiteral("Amplinex 001"), QStringLiteral("Amplinex 002"),
                               QStringLiteral("-"), QStringLiteral("Acorn Econet Utilities"),
                               QStringLiteral("Acorn Welcome Disc 1.22")});
}

TEST_CASE("A borrowed disc's row shows its title and a Library badge, and no path to copy",
          "[storage][sidebar][library]") {
    Shown s;
    const QString path = s.touch(QStringLiteral("Elite.ssd"));
    s.c.discs.insert(1, path);
    REQUIRE(wait_until([&] { return s.row(1)->state_text() == QStringLiteral("Elite.ssd"); }));
    CHECK_FALSE(s.row(1)->shows_library_badge());
    s.c.discs.insert_from_library(0, QStringLiteral("acorn-welcome-disc_1_22"),
                                  QStringLiteral("Acorn Welcome Disc 1.22"));
    REQUIRE(wait_until([&] { return s.row(0)->shows_library_badge(); }));
    CHECK(s.row(0)->state_text() == QStringLiteral("Acorn Welcome Disc 1.22"));
    CHECK(s.row(0)->library_badge()->text() == QStringLiteral("Library"));
    CHECK(s.row(0)->library_badge()->toolTip() == QStringLiteral("Borrowed from the library"));
    // Its id is not a path, so the name's tooltip does not offer it as one.
    CHECK_FALSE(s.row(0)->state_label()->toolTip().contains(QStringLiteral("acorn-welcome-disc")));
    // Copy Path and Open Containing Folder do not apply to a borrowed disc.
    CHECK(std::unique_ptr<QMenu>(s.row(0)->make_path_menu()) == nullptr);
    CHECK(std::unique_ptr<QMenu>(s.row(1)->make_path_menu()) != nullptr);
    s.c.discs.eject(0, false);
    REQUIRE(wait_until([&] { return !s.row(0)->shows_library_badge(); }));
}

namespace {

QStringList action_texts(QMenu* menu) {
    QStringList texts;
    for (QAction* action : menu->actions()) {
        texts << action->text();
    }
    return texts;
}

}  // namespace

TEST_CASE("A borrowed writable disc's row offers Save a Copy and Restore Original, and no other",
          "[storage][sidebar][library][actions]") {
    Shown s;
    REQUIRE(wait_until([&] { return !s.c.discs.library_discs().empty(); }));
    const QString path = s.touch(QStringLiteral("Elite.ssd"));
    s.c.discs.insert(1, path);
    s.c.discs.insert_from_library(0, QStringLiteral("acorn-welcome-disc_1_22"),
                                  QStringLiteral("Acorn Welcome Disc 1.22"));
    REQUIRE(wait_until([&] { return s.row(0)->shows_library_badge(); }));
    REQUIRE(wait_until([&] { return s.row(1)->state_text() == QStringLiteral("Elite.ssd"); }));

    // The user's own file: its path menu, no library actions.
    CHECK_FALSE(s.row(1)->offers_library_actions());
    CHECK(std::unique_ptr<QMenu>(s.row(1)->make_library_menu()) == nullptr);

    // The borrowed disc's pair takes the path actions' place on the row's
    // own menu; no control of its own carries them.
    CHECK(s.row(0)->offers_library_actions());
    CHECK(std::unique_ptr<QMenu>(s.row(0)->make_path_menu()) == nullptr);
    CHECK(s.row(0)->findChild<QToolButton*>(QStringLiteral("libraryActions")) == nullptr);
    std::unique_ptr<QMenu> menu(s.row(0)->make_library_menu());
    REQUIRE(menu);
    CHECK(action_texts(menu.get()) ==
          QStringList{QStringLiteral("Save a Copy..."), QStringLiteral("Restore Original")});
    CHECK(menu_action(menu.get(), QStringLiteral("Save a Copy..."))->isEnabled());
    CHECK(menu_action(menu.get(), QStringLiteral("Restore Original"))->isEnabled());
    // Its file dialog starts from the library's own file name.
    CHECK(s.row(0)->save_copy_name() == QStringLiteral("acorn-welcome-disc_1_22.ssd"));

    // A remote server: Save a Copy hands it a path, so it cannot; Restore
    // Original hands it none.
    s.local = false;
    menu.reset(s.row(0)->make_library_menu());
    QAction* save = menu_action(menu.get(), QStringLiteral("Save a Copy..."));
    CHECK_FALSE(save->isEnabled());
    CHECK(save->toolTip() == QStringLiteral("The server is on another host, so it cannot save files here"));
    CHECK(menu_action(menu.get(), QStringLiteral("Restore Original"))->isEnabled());
}

TEST_CASE("A borrowed read-only disc offers neither action", "[storage][sidebar][library][actions]") {
    Shown s;
    {
        std::lock_guard lock(s.c.server.library.mutex);
        s.c.server.library.floppy_discs[0].writable = false;
    }
    s.c.discs.start(channel_to(s.c.server));
    REQUIRE(wait_until([&] { return s.c.server.library.list_requests == 2; }));
    // The second listing's answer, in which the disc is read-only, not the
    // first's, which the discs keep until it arrives.
    REQUIRE(wait_until([&] {
        const LibraryEntry* disc =
            find_library_entry(s.c.discs.library_discs(), QStringLiteral("acorn-welcome-disc_1_22"));
        return !s.sidebar.rows().empty() && disc && !disc->writable;
    }));
    s.c.discs.insert_from_library(0, QStringLiteral("acorn-welcome-disc_1_22"),
                                  QStringLiteral("Acorn Welcome Disc 1.22"));
    REQUIRE(wait_until([&] { return s.row(0)->shows_library_badge(); }));
    CHECK_FALSE(s.row(0)->offers_library_actions());
    CHECK(std::unique_ptr<QMenu>(s.row(0)->make_library_menu()) == nullptr);
}

TEST_CASE("Restore Original asks first, naming the disc, and keeps the disc if declined",
          "[storage][sidebar][library][actions]") {
    Shown s;
    s.c.discs.insert_from_library(0, QStringLiteral("acorn-welcome-disc_1_22"),
                                  QStringLiteral("Acorn Welcome Disc 1.22"));
    REQUIRE(wait_until([&] { return s.row(0)->shows_library_badge(); }));
    QStringList asked;
    bool answer = false;
    s.row(0)->set_confirm_restore([&](const QString& title) {
        asked << title;
        return answer;
    });
    s.row(0)->restore_original();
    CHECK(asked == QStringList{QStringLiteral("Acorn Welcome Disc 1.22")});
    wait_until([] { return false; }, std::chrono::milliseconds(100));
    {
        std::lock_guard lock(s.c.server.disc.calls_mutex);
        CHECK(s.c.server.disc.restores == 0);
    }
    answer = true;
    s.row(0)->restore_original();
    REQUIRE(wait_until([&] {
        std::lock_guard lock(s.c.server.disc.calls_mutex);
        return s.c.server.disc.restores == 1;
    }));
    REQUIRE(wait_until([&] { return s.row(0)->shows_library_badge(); }));
    CHECK(s.row(0)->message().kind == DriveMessage::Kind::none);
}

TEST_CASE("Save a Copy adds the disc's extension, and a refusal stays on the row by its kind",
          "[storage][sidebar][library][actions][errors]") {
    CHECK(disc_error_marker(beebium::DISC_ERROR_KIND_NO_DISC) == QStringLiteral("No disc"));
    CHECK(disc_error_marker(beebium::DISC_ERROR_KIND_NOT_BORROWED) ==
          QStringLiteral("Not a library disc"));
    CHECK(disc_error_marker(beebium::DISC_ERROR_KIND_READ_ONLY_ITEM) == QStringLiteral("Read-only"));
    CHECK(disc_error_marker(beebium::DISC_ERROR_KIND_DESTINATION_EXISTS) ==
          QStringLiteral("File exists"));
    CHECK(disc_error_marker(beebium::DISC_ERROR_KIND_WRONG_EXTENSION) ==
          QStringLiteral("Wrong extension"));
    CHECK(disc_error_marker(beebium::DISC_ERROR_KIND_WRITE_FAILED) ==
          QStringLiteral("Couldn't write disc"));
    Shown s;
    REQUIRE(wait_until([&] { return !s.c.discs.library_discs().empty(); }));
    s.c.discs.insert_from_library(0, QStringLiteral("acorn-welcome-disc_1_22"),
                                  QStringLiteral("Acorn Welcome Disc 1.22"));
    REQUIRE(wait_until([&] { return s.row(0)->shows_library_badge(); }));
    // As the file dialog hands back a name typed without its extension.
    s.row(0)->save_copy_to(s.directory.filePath(QStringLiteral("Welcome")));
    REQUIRE(wait_until([&] {
        return QFileInfo::exists(s.directory.filePath(QStringLiteral("Welcome.ssd")));
    }));
    REQUIRE(wait_until([&] { return s.row(0)->message().kind == DriveMessage::Kind::notice; }));
    CHECK(s.row(0)->message().marker == QStringLiteral("Saved a copy as Welcome.ssd"));
    // Not recent: the copy is the user's now, but nothing was inserted.
    CHECK(s.settings.recent_discs().isEmpty());

    s.row(0)->save_copy_to(s.directory.filePath(QStringLiteral("Welcome.dsd")));
    REQUIRE(wait_until([&] { return s.row(0)->message().kind == DriveMessage::Kind::failure; }));
    CHECK(s.row(0)->message().marker == QStringLiteral("Wrong extension"));
    CHECK(s.row(0)->message().sentence ==
          QStringLiteral("Beebium could not save a copy of Acorn Welcome Disc 1.22."));
    CHECK(s.row(0)->message().detail == QStringLiteral("a copy of this disc must end in .ssd"));
}

TEST_CASE("With no usable library disc the Library menu says so in one greyed line",
          "[storage][sidebar][library]") {
    Shown s;
    {
        std::lock_guard lock(s.c.server.library.mutex);
        for (auto& item : s.c.server.library.floppy_discs) {
            item.usable = false;
        }
    }
    s.c.discs.start(channel_to(s.c.server));
    REQUIRE(wait_until([&] { return s.c.server.library.list_requests == 2; }));
    // The second listing's answer, not the first's, which the discs keep
    // until it arrives.
    REQUIRE(wait_until([&] {
        const auto& discs = s.c.discs.library_discs();
        return !s.sidebar.rows().empty() && !discs.empty() &&
               std::none_of(discs.begin(), discs.end(), [](const LibraryEntry& disc) { return disc.usable; });
    }));
    QMenu* menu = s.row(0)->browse_menu();
    Q_EMIT menu->aboutToShow();
    QMenu* library = menu_action(menu, QStringLiteral("Library"))->menu();
    REQUIRE(library);
    REQUIRE(library->actions().size() == 1);
    CHECK(library->actions().front()->text() == QStringLiteral("No library discs for this machine"));
    CHECK_FALSE(library->actions().front()->isEnabled());
}

TEST_CASE("A refused library insert stays on its row by its kind, naming the disc",
          "[storage][sidebar][library][errors]") {
    CHECK(disc_error_marker(beebium::DISC_ERROR_KIND_UNKNOWN_LIBRARY_DISC) ==
          QStringLiteral("Not in library"));
    CHECK(disc_error_marker(beebium::DISC_ERROR_KIND_LIBRARY_DISC_IN_OTHER_DRIVE) ==
          QStringLiteral("Already in other drive"));
    Shown s;
    {
        std::lock_guard lock(s.c.server.disc.calls_mutex);
        s.c.server.disc.fail_next_insert = {beebium::DISC_ERROR_KIND_LIBRARY_DISC_IN_OTHER_DRIVE,
                                            "acorn-welcome-disc_1_22 is already in drive 0"};
    }
    s.c.discs.insert_from_library(1, QStringLiteral("acorn-welcome-disc_1_22"),
                                  QStringLiteral("Acorn Welcome Disc 1.22"));
    REQUIRE(wait_until([&] { return s.row(1)->message().kind == DriveMessage::Kind::failure; }));
    CHECK(s.row(1)->message().marker == QStringLiteral("Already in other drive"));
    CHECK(s.row(1)->message().sentence ==
          QStringLiteral("Beebium could not insert Acorn Welcome Disc 1.22 in drive 1."));
    CHECK(s.row(1)->message().detail == QStringLiteral("acorn-welcome-disc_1_22 is already in drive 0"));
}

TEST_CASE("A machine with no disc controller says so", "[storage][sidebar]") {
    Shown s(false);
    REQUIRE(wait_until([&] { return s.sidebar.status_text() == QStringLiteral("No Storage Devices"); }));
    CHECK(s.sidebar.rows().empty());
}

TEST_CASE("A loaded drive shows the disc's name and offers Eject; a taken insert is recent",
          "[storage][sidebar]") {
    Shown s;
    const QString path = s.touch(QStringLiteral("Elite.ssd"));
    s.c.discs.insert(0, path);
    REQUIRE(wait_until([&] { return s.row(0)->state_text() == QStringLiteral("Elite.ssd"); }));
    CHECK(s.row(0)->eject_button()->isEnabled());
    CHECK_FALSE(s.row(0)->browse_button()->isEnabled());
    CHECK(s.row(0)->drop_refusal() == QStringLiteral("Eject disc first"));
    // No format or sides under the name: the server knows them, the row
    // does not need them.
    CHECK(s.row(0)->detail_text().isEmpty());
    REQUIRE(wait_until([&] { return !s.settings.recent_discs().isEmpty(); }));
    CHECK(s.settings.recent_discs().front() == path);
}

TEST_CASE("A failed insert stays on its row by its kind, with the server's words",
          "[storage][sidebar][errors]") {
    Shown s;
    {
        std::lock_guard lock(s.c.server.disc.calls_mutex);
        s.c.server.disc.fail_next_insert = std::make_pair(
            beebium::DISC_ERROR_KIND_UNRECOGNISED, std::string("no handler recognised notes.txt"));
    }
    s.c.discs.insert(1, s.touch(QStringLiteral("notes.txt")));
    REQUIRE(wait_until([&] { return s.row(1)->message().kind == DriveMessage::Kind::failure; }));
    CHECK(s.row(1)->message().marker == QStringLiteral("Unrecognised format"));
    CHECK(s.row(1)->message().detail == QStringLiteral("no handler recognised notes.txt"));
    CHECK(s.row(1)->message().sentence.endsWith(QLatin1Char('.')));
    // Not recent: the server did not take it.
    CHECK(s.settings.recent_discs().isEmpty());
    // A passing notice does not hide it; only clearing does.
    s.row(1)->show_notice(QStringLiteral("Eject disc first"));
    CHECK(s.row(1)->message().kind == DriveMessage::Kind::failure);
    s.row(1)->clear_message();
    CHECK(s.row(1)->message().kind == DriveMessage::Kind::none);
}

TEST_CASE("A failure is dismissed by the cross at the end of its line, in the narrowest sidebar",
          "[storage][sidebar][errors]") {
    Shown s;
    {
        std::lock_guard lock(s.c.server.disc.calls_mutex);
        s.c.server.disc.fail_next_insert = std::make_pair(
            beebium::DISC_ERROR_KIND_UNRECOGNISED, std::string("no handler recognised notes.txt"));
    }
    s.c.discs.insert(1, s.touch(QStringLiteral("notes.txt")));
    REQUIRE(wait_until([&] { return s.row(1)->message().kind == DriveMessage::Kind::failure; }));
    // The sidebar at its narrowest, a large font as the Raspberry Pi's.
    QFont large = s.sidebar.font();
    large.setPointSizeF(large.pointSizeF() * 1.25);
    s.sidebar.setFont(large);
    s.sidebar.resize(220, 400);
    wait_until([] { return false; }, std::chrono::milliseconds(100));
    QToolButton* dismiss = s.row(1)->dismiss_button();
    REQUIRE(dismiss->isVisibleTo(s.row(1)));
    // An icon, not a letter, and inside what the sidebar shows.
    CHECK_FALSE(dismiss->icon().isNull());
    CHECK(dismiss->text().isEmpty());
    CHECK(dismiss->toolTip() == QStringLiteral("Dismiss this error"));
    const QRect shown = QRect(dismiss->mapTo(&s.sidebar, QPoint(0, 0)), dismiss->size());
    CHECK(shown.right() < s.sidebar.width());
    CHECK(s.row(1)->width() <= s.sidebar.width());
    dismiss->click();
    CHECK(s.row(1)->message().kind == DriveMessage::Kind::none);
}

TEST_CASE("A failure's details offer Clear, which ends the failure", "[storage][sidebar][errors]") {
    Shown s;
    {
        std::lock_guard lock(s.c.server.disc.calls_mutex);
        s.c.server.disc.fail_next_insert = std::make_pair(
            beebium::DISC_ERROR_KIND_UNRECOGNISED, std::string("no handler recognised notes.txt"));
    }
    s.c.discs.insert(1, s.touch(QStringLiteral("notes.txt")));
    REQUIRE(wait_until([&] { return s.row(1)->message().kind == DriveMessage::Kind::failure; }));
    s.row(1)->details_button()->click();
    QPushButton* clear = nullptr;
    QWidget* dialog = nullptr;
    REQUIRE(wait_until([&] {
        for (QWidget* top : QApplication::topLevelWidgets()) {
            if (top->isVisible() && top->windowTitle() == QStringLiteral("Disc Problem")) {
                dialog = top;
                for (QPushButton* button : top->findChildren<QPushButton*>()) {
                    if (button->text() == QStringLiteral("Clear")) {
                        clear = button;
                    }
                }
            }
        }
        return clear != nullptr;
    }));
    clear->click();
    CHECK(s.row(1)->message().kind == DriveMessage::Kind::none);
    REQUIRE(wait_until([&] { return !dialog->isVisible(); }));
}

TEST_CASE("An empty drive's hint is set a level down: smaller, not bold, secondary",
          "[storage][sidebar]") {
    Shown s;
    const QLabel* hint = s.row(0)->state_label();
    REQUIRE(s.row(0)->state_text() == QStringLiteral("Empty - Drop disc image here"));
    CHECK(hint->font().pointSizeF() < s.row(0)->font().pointSizeF());
    CHECK(hint->font().weight() <= QFont::Normal);
    CHECK_FALSE(hint->font().bold());
    // Secondary: a state of the row, not a control turned off.
    CHECK(hint->isEnabled());
    CHECK(hint->foregroundRole() == QPalette::PlaceholderText);
    // A disc's name is the row's main line, at the row's own size.
    s.c.discs.insert(0, s.touch(QStringLiteral("a.ssd")));
    REQUIRE(wait_until([&] { return s.row(0)->state_text() == QStringLiteral("a.ssd"); }));
    CHECK(hint->font().pointSizeF() == s.row(0)->font().pointSizeF());
    CHECK(hint->foregroundRole() == QPalette::WindowText);
}

TEST_CASE("A long disc name ends in an ellipsis at the sidebar's edge, the whole in its tooltip",
          "[storage][sidebar]") {
    Shown s;
    const QString name =
        QStringLiteral("a-disc-image-with-a-very-long-name-longer-than-any-sidebar.ssd");
    s.c.discs.insert(0, s.touch(name));
    REQUIRE(wait_until([&] { return s.row(0)->state_text() == name; }));
    s.sidebar.resize(240, 400);
    wait_until([] { return false; }, std::chrono::milliseconds(100));
    const QLabel* line = s.row(0)->state_label();
    CHECK(line->text().endsWith(QChar(0x2026)));
    CHECK(line->text().size() < name.size());
    CHECK(line->toolTip().endsWith(name));
    CHECK(s.row(0)->width() <= s.sidebar.width());
}

TEST_CASE("An unknown failure kind reads as an honest generic", "[storage][errors]") {
    CHECK(disc_error_marker(beebium::DISC_ERROR_KIND_UNSPECIFIED).isEmpty());
    CHECK(disc_error_marker(99).isEmpty());
    CHECK(disc_error_marker(beebium::DISC_ERROR_KIND_CANNOT_OPEN) == QStringLiteral("Cannot open"));
    CHECK(create_disc_error_marker(beebium::CREATE_DISC_ERROR_KIND_WRONG_EXTENSION) ==
          QStringLiteral("Wrong extension"));
    CHECK(create_disc_error_sentence(0) == QStringLiteral("The disc image could not be created."));
}

TEST_CASE("A notice times out", "[storage][errors]") {
    Shown s;
    s.row(0)->show_notice(QStringLiteral("Drop a single disc image"));
    CHECK(s.row(0)->message().kind == DriveMessage::Kind::notice);
    REQUIRE(wait_until([&] { return s.row(0)->message().kind == DriveMessage::Kind::none; },
                       std::chrono::milliseconds(DriveRow::NOTICE_MS + 2000)));
}

TEST_CASE("A busy eject offers Force Eject after two seconds, and Cancel throughout",
          "[storage][sidebar][eject]") {
    Shown s;
    s.c.discs.insert(0, s.touch(QStringLiteral("a.ssd")));
    REQUIRE(wait_until([&] { return s.row(0)->eject_button()->isEnabled(); }));
    {
        std::lock_guard lock(s.c.server.disc.calls_mutex);
        s.c.server.disc.drive_busy = true;
    }
    s.row(0)->eject_button()->click();
    REQUIRE(wait_until([&] { return s.row(0)->state_text() == QStringLiteral("Ejecting..."); }));
    CHECK(s.row(0)->cancel_button()->isVisibleTo(s.row(0)));
    CHECK_FALSE(s.row(0)->force_button()->isVisibleTo(s.row(0)));
    REQUIRE(wait_until([&] { return s.row(0)->eject_stalled(); }, std::chrono::milliseconds(4000)));
    CHECK(s.row(0)->state_text() == QStringLiteral("Ejecting - drive busy"));
    CHECK(s.row(0)->force_button()->isVisibleTo(s.row(0)));
    s.row(0)->force_button()->click();
    REQUIRE(wait_until([&] { return s.row(0)->state_text() == QStringLiteral("Empty - Drop disc image here"); }));
}

TEST_CASE("A drive whose image cannot be written warns on its row until it can",
          "[storage][sidebar][write-failure]") {
    const std::string sentence =
        "The disc image a.ssd could not be written: it is gone. Changes since then are held in "
        "memory.";
    Shown s;
    s.c.discs.insert(0, s.touch(QStringLiteral("a.ssd")));
    REQUIRE(wait_until([&] { return s.row(0)->eject_button()->isEnabled(); }));
    CHECK(s.row(0)->write_failure_text().isEmpty());
    s.c.server.disc.set_write_failure(0, sentence);
    REQUIRE(wait_until([&] { return !s.row(0)->write_failure_text().isEmpty(); }));
    CHECK(s.row(0)->write_failure_text() == QString::fromStdString(sentence));
    // A condition of the drive, not an event: nothing to dismiss, and the
    // disc's name still shown.
    CHECK(s.row(0)->message().kind == DriveMessage::Kind::none);
    CHECK(s.row(0)->state_text() == QStringLiteral("a.ssd"));
    s.c.server.disc.set_write_failure(0, {});
    REQUIRE(wait_until([&] { return s.row(0)->write_failure_text().isEmpty(); }));
}

TEST_CASE("A safe eject refused while the image cannot be written offers Force Eject, which "
          "tells what was lost",
          "[storage][sidebar][eject][write-failure]") {
    const std::string sentence =
        "The disc image a.ssd could not be written: it is gone. Changes since then are held in "
        "memory.";
    Shown s;
    s.c.discs.insert(0, s.touch(QStringLiteral("a.ssd")));
    REQUIRE(wait_until([&] { return s.row(0)->eject_button()->isEnabled(); }));
    s.c.server.disc.set_write_failure(0, sentence);
    REQUIRE(wait_until([&] { return !s.row(0)->write_failure_text().isEmpty(); }));
    CHECK_FALSE(s.row(0)->force_button()->isVisibleTo(s.row(0)));
    s.row(0)->eject_button()->click();
    REQUIRE(wait_until([&] { return s.row(0)->message().kind == DriveMessage::Kind::failure; }));
    CHECK(s.row(0)->message().marker == QStringLiteral("Couldn't write disc"));
    CHECK(s.row(0)->message().detail == QString::fromStdString(sentence));
    CHECK(s.c.state(0) == DriveInfo::State::loaded);
    CHECK(s.row(0)->force_button()->isVisibleTo(s.row(0)));
    s.row(0)->force_button()->click();
    REQUIRE(wait_until([&] {
        return s.row(0)->state_text() == QStringLiteral("Empty - Drop disc image here");
    }));
    // The loss is told once, in the server's words, with only a Close.
    ServerMessageDialog* told = nullptr;
    REQUIRE(wait_until([&] {
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            if (auto* dialog = qobject_cast<ServerMessageDialog*>(widget); dialog && dialog->isVisible()) {
                told = dialog;
            }
        }
        return told != nullptr;
    }));
    const auto labels = told->findChildren<QLabel*>();
    CHECK(std::any_of(labels.begin(), labels.end(), [](const QLabel* label) {
        return label->text() == QStringLiteral("The changes to a.ssd were not saved.");
    }));
    CHECK(told->server_message().isEmpty());
    told->close();
    CHECK_FALSE(s.row(0)->force_button()->isVisibleTo(s.row(0)));
}

TEST_CASE("A drop is refused for a remote server, then an occupied drive, then many files",
          "[storage][sidebar][drop]") {
    Shown s;
    const QString one = s.touch(QStringLiteral("one.ssd"));
    const QString two = s.touch(QStringLiteral("two.ssd"));
    s.row(0)->drop_files({one, two});
    CHECK(s.row(0)->message().marker == QStringLiteral("Drop a single disc image"));
    s.row(0)->clear_message();
    s.row(0)->drop_files({one});
    REQUIRE(wait_until([&] { return s.row(0)->state_text() == QStringLiteral("one.ssd"); }));
    s.row(0)->drop_files({two});
    CHECK(s.row(0)->message().marker == QStringLiteral("Eject disc first"));
    s.local = false;
    s.row(1)->drop_files({two});
    CHECK(s.row(1)->message().marker == QStringLiteral("Server is on another host"));
}

TEST_CASE("Recent discs are labelled apart, and a missing one cannot be chosen",
          "[storage][sidebar][recent]") {
    CHECK(recent_disc_labels({QStringLiteral("/a/Games/Elite.ssd"), QStringLiteral("/b/Work/Elite.ssd"),
                              QStringLiteral("/a/Repton.ssd")}) ==
          QStringList{QStringLiteral("Elite.ssd (Games)"), QStringLiteral("Elite.ssd (Work)"),
                      QStringLiteral("Repton.ssd")});
    Shown s;
    const QString present = s.touch(QStringLiteral("Here.ssd"));
    s.settings.remember_disc(s.directory.filePath(QStringLiteral("Gone.ssd")));
    s.settings.remember_disc(present);
    Q_EMIT s.row(0)->browse_menu()->aboutToShow();
    QMenu* recent = nullptr;
    for (QAction* action : s.row(0)->browse_menu()->actions()) {
        if (action->menu() && action->text() == QStringLiteral("Recent")) {
            recent = action->menu();
        }
    }
    REQUIRE(recent);
    QStringList enabled;
    QStringList disabled;
    for (QAction* action : recent->actions()) {
        if (!action->isSeparator()) {
            (action->isEnabled() ? enabled : disabled) << action->text();
        }
    }
    CHECK(enabled.contains(QStringLiteral("Here.ssd")));
    CHECK(enabled.contains(QStringLiteral("Clear Recent Discs")));
    CHECK(disabled == QStringList{QStringLiteral("Gone.ssd")});
}

TEST_CASE("An empty Recent opens to one greyed line, \"No Recent Discs\"",
          "[storage][sidebar][recent]") {
    Shown s;
    QMenu* menu = s.row(0)->browse_menu();
    Q_EMIT menu->aboutToShow();
    QAction* recent = menu_action(menu, QStringLiteral("Recent"));
    CHECK(recent->isEnabled());
    REQUIRE(recent->menu());
    REQUIRE(recent->menu()->actions().size() == 1);
    CHECK(recent->menu()->actions().front()->text() == QStringLiteral("No Recent Discs"));
    CHECK_FALSE(recent->menu()->actions().front()->isEnabled());
}

TEST_CASE("A blank disc is made, then inserted, then recent", "[storage][sidebar][blank]") {
    Shown s;
    REQUIRE(wait_until([&] { return s.c.discs.blank_discs().size() == 2; }));
    // As New Blank Disc asks once its file dialog has a name.
    Q_EMIT s.row(1)->blank_disc_requested(1, QStringLiteral("Acorn DFS 80T DS 400K"),
                                          s.directory.filePath(QStringLiteral("Blank")));
    REQUIRE(wait_until([&] { return s.row(1)->state_text() == QStringLiteral("Blank.dsd"); }));
    REQUIRE(wait_until([&] { return !s.settings.recent_discs().isEmpty(); }));
    CHECK(s.settings.recent_discs().front() == s.directory.filePath(QStringLiteral("Blank.dsd")));
}

TEST_CASE("The disc's name is not selectable text; its menu is Copy Path and Open Containing "
          "Folder",
          "[storage][sidebar][reveal]") {
    Shown s;
    const QString path = s.touch(QStringLiteral("Elite.ssd"));
    s.c.discs.insert(0, path);
    REQUIRE(wait_until([&] { return s.row(0)->state_text() == QStringLiteral("Elite.ssd"); }));
    for (QLabel* label : s.row(0)->findChildren<QLabel*>()) {
        if (label->text() == QStringLiteral("Elite.ssd")) {
            // So a right-click reaches the row's menu, not QLabel's own.
            CHECK(label->textInteractionFlags() == Qt::NoTextInteraction);
        }
    }
    const auto items = [&] {
        std::unique_ptr<QMenu> menu(s.row(0)->make_path_menu());
        REQUIRE(menu);
        CHECK(menu->toolTipsVisible());
        std::vector<std::pair<QString, QAction*>> found;
        for (QAction* action : menu->actions()) {
            action->setParent(nullptr);  // outlive the menu, for the checks below
            found.emplace_back(action->text().remove(QLatin1Char('&')), action);
        }
        return found;
    };
    {
        const auto found = items();
        REQUIRE(found.size() == 2);
        CHECK(found[0].first == QStringLiteral("Copy Path"));
        CHECK(found[1].first == QStringLiteral("Open Containing Folder"));
        CHECK(found[0].second->isEnabled());
        CHECK(found[1].second->isEnabled());
        found[0].second->trigger();
        CHECK(QApplication::clipboard()->text() == path);
        for (const auto& [text, action] : found) {
            delete action;
        }
    }
    // A server on another host: its path means nothing here.
    s.local = false;
    {
        const auto found = items();
        CHECK(found[0].second->isEnabled());
        CHECK_FALSE(found[1].second->isEnabled());
        CHECK(found[1].second->toolTip() == QStringLiteral("The server is on another host"));
        for (const auto& [text, action] : found) {
            delete action;
        }
    }
    // Local, but the file has gone.
    s.local = true;
    QFile::remove(path);
    {
        const auto found = items();
        CHECK_FALSE(found[1].second->isEnabled());
        CHECK(found[1].second->toolTip() == QStringLiteral("The file is not on this computer"));
        for (const auto& [text, action] : found) {
            delete action;
        }
    }
}

// --- storage a peripheral publishes -----------------------------------------------------

namespace {

beebium::ListExtensionsResponse scsi_listing(const QString& image) {
    beebium::ListExtensionsResponse r;
    auto* point = r.add_attachment_points();
    point->set_id("1mhz-bus");
    point->set_display_name("1 MHz Bus");
    auto* adapter = r.add_extensions();
    adapter->set_id("adapter");
    adapter->set_label("Acorn SCSI Host Adapter");
    adapter->add_attaches_to("1mhz-bus");
    adapter->add_attachments()->set_point("1mhz-bus");
    auto* disc = r.add_extensions();
    disc->set_id("disc0");
    disc->set_label("Hard Disc (SCSI ID 0)");
    disc->add_attaches_to("scsi-bus");
    auto* attachment = disc->add_attachments();
    attachment->set_point("scsi-bus");
    attachment->set_provider_id("adapter");
    auto* device = disc->add_storage_devices();
    device->set_id("hdd-0");
    device->set_name("Hard Disc Drive 0");
    device->set_backing_path(image.toStdString());
    device->set_activity_indicator_name("hdd-0-activity-led");
    auto* ram = disc->add_storage_devices();
    ram->set_id("ram-0");
    ram->set_name("RAM Disc Drive 0");
    return r;
}

struct WithPeripherals {
    FakeServer server;
    QTemporaryDir directory;
    QString image = directory.filePath(QStringLiteral("scsi0.dat"));
    SessionDiscs discs;
    SessionPeripherals peripherals;
    SessionIndicators indicators;
    ClientSettings settings{directory.filePath(QStringLiteral("Beebium.conf"))};
    bool local = true;
    std::unique_ptr<StorageSidebar> sidebar;

    explicit WithPeripherals(bool controller = true) {
        {
            QFile file(image);
            REQUIRE(file.open(QIODevice::WriteOnly));
        }
        server.disc.has_controller = controller;
        {
            std::lock_guard lock(server.peripherals.mutex);
            server.peripherals.listing = scsi_listing(image);
        }
        const auto channel = channel_to(server);
        discs.start(channel);
        peripherals.start(channel);
        indicators.start(channel);
        sidebar = std::make_unique<StorageSidebar>(discs, &settings, [this] { return local; });
        sidebar->set_peripheral_storage(peripherals, indicators);
        sidebar->show();
        REQUIRE(wait_until([&] { return sidebar->peripheral_rows().size() == 2; }));
    }
    ~WithPeripherals() {
        discs.stop();
        peripherals.stop();
        indicators.stop();
    }
};

}  // namespace

TEST_CASE("Storage a peripheral publishes is listed below the floppy drives",
          "[storage][sidebar][peripheral]") {
    WithPeripherals w;
    REQUIRE(wait_until([&] { return w.sidebar->rows().size() == 2; }));
    const auto rows = w.sidebar->peripheral_rows();
    CHECK(rows[0]->title_text() == QStringLiteral("Hard Disc Drive 0"));
    CHECK(rows[0]->file_text() == QStringLiteral("scsi0.dat"));
    CHECK(rows[0]->toolTip() == w.image);
    CHECK(rows[1]->title_text() == QStringLiteral("RAM Disc Drive 0"));
    CHECK(rows[1]->file_text() == QStringLiteral("No image"));
    // Below the floppies, once the layout has placed the rows that came
    // last: until it runs they all sit at the top.
    const auto top = [&](const QWidget* row) { return row->mapTo(w.sidebar.get(), QPoint()).y(); };
    wait_until([&] { return top(rows[0]) > top(w.sidebar->rows().back()); });
    CHECK(top(rows[0]) > top(w.sidebar->rows().back()));
    // Read-only: no Browse or Eject of their own.
    CHECK(rows[0]->findChildren<QToolButton*>().isEmpty());
}

TEST_CASE("A peripheral drive's activity shows while its indicator is lit",
          "[storage][sidebar][peripheral]") {
    WithPeripherals w;
    PeripheralStorageRow* row = w.sidebar->peripheral_rows()[0];
    CHECK_FALSE(row->active());
    w.server.indicators.push(std::vector<std::pair<std::string, std::uint32_t>>{
        {"hdd-0-activity-led", 255}});
    REQUIRE(wait_until([&] { return row->active(); }));
    w.server.indicators.push(std::vector<std::pair<std::string, std::uint32_t>>{
        {"hdd-0-activity-led", 0}});
    REQUIRE(wait_until([&] { return !row->active(); }));
}

TEST_CASE("A floppy row's activity is its own drive's LED, not the shared motor line",
          "[storage][sidebar][activity]") {
    WithPeripherals w;
    REQUIRE(wait_until([&] { return w.sidebar->rows().size() == 2; }));
    // A 1770's MOTOR ON line is shared: both drives spin for either.
    w.server.disc.announce(beebium::DISC_EVENT_MOTOR_ON, 0);
    w.server.disc.announce(beebium::DISC_EVENT_MOTOR_ON, 1);
    REQUIRE(wait_until([&] { return w.discs.drive(0)->motor_on && w.discs.drive(1)->motor_on; }));
    CHECK_FALSE(w.sidebar->row(0)->active());
    CHECK_FALSE(w.sidebar->row(1)->active());
    w.server.indicators.push(std::vector<std::pair<std::string, std::uint32_t>>{
        {"floppy-0-activity-led", 255}, {"floppy-1-activity-led", 0}});
    REQUIRE(wait_until([&] { return w.sidebar->row(0)->active(); }));
    CHECK_FALSE(w.sidebar->row(1)->active());
    w.server.indicators.push(std::vector<std::pair<std::string, std::uint32_t>>{
        {"floppy-0-activity-led", 0}, {"floppy-1-activity-led", 255}});
    REQUIRE(wait_until([&] { return w.sidebar->row(1)->active(); }));
    CHECK_FALSE(w.sidebar->row(0)->active());
}

TEST_CASE("A peripheral drive's menu copies its path and opens its folder where it is here",
          "[storage][sidebar][peripheral][reveal]") {
    WithPeripherals w;
    PeripheralStorageRow* row = w.sidebar->peripheral_rows()[0];
    {
        std::unique_ptr<QMenu> menu(row->make_path_menu());
        REQUIRE(menu->actions().size() == 2);
        CHECK(menu->actions()[0]->text() == QStringLiteral("Copy Path"));
        CHECK(menu->actions()[1]->text() == QStringLiteral("Open Containing Folder"));
        CHECK(menu->actions()[1]->isEnabled());
        menu->actions()[0]->trigger();
        CHECK(QApplication::clipboard()->text() == w.image);
    }
    w.local = false;
    {
        std::unique_ptr<QMenu> menu(row->make_path_menu());
        CHECK_FALSE(menu->actions()[1]->isEnabled());
        CHECK(menu->actions()[1]->toolTip() == QStringLiteral("The server is on another host"));
    }
    // No image: nothing to copy or open.
    std::unique_ptr<QMenu> none(w.sidebar->peripheral_rows()[1]->make_path_menu());
    CHECK_FALSE(none->actions()[0]->isEnabled());
    CHECK_FALSE(none->actions()[1]->isEnabled());
}

TEST_CASE("Peripheral storage alone is not a machine without storage",
          "[storage][sidebar][peripheral]") {
    WithPeripherals w(false);
    REQUIRE(wait_until([&] { return w.discs.loaded(); }));
    CHECK(w.sidebar->rows().empty());
    CHECK(w.sidebar->status_text().isEmpty());
    CHECK(w.sidebar->peripheral_rows().size() == 2);
}
