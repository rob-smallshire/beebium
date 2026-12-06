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

// The cassette deck (client specification 9.0): its state from the server's
// status stream, the keys and inserts with classified outcomes, and blank
// tapes (9.0.1).

#include "app/CassetteDeckRow.hpp"
#include "app/ClientSettings.hpp"
#include "app/LiveLevelMeter.hpp"
#include "app/SessionCassette.hpp"
#include "app/SessionDiscs.hpp"
#include "app/StorageSidebar.hpp"

#include "FakeBeebiumServer.hpp"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QImage>
#include <QLabel>
#include <QLayout>
#include <QMenu>
#include <QPushButton>
#include <QSlider>
#include <QTemporaryDir>
#include <QToolButton>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <initializer_list>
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
    SessionCassette cassette;
    explicit Connected(bool has_interface = true) {
        server.cassette.has_interface = has_interface;
        cassette.start(channel_to(server));
        REQUIRE(wait_until([&] { return cassette.deck().known; }));
    }
    ~Connected() { cassette.stop(); }
    const DeckState& deck() const { return cassette.deck(); }
    // A key pressed, and its outcome once the server has answered.
    CassetteOutcome press(CassetteKey key) {
        std::optional<CassetteOutcome> outcome;
        auto connection = QObject::connect(&cassette, &SessionCassette::key_finished,
                                           [&](CassetteKey, const CassetteOutcome& o) { outcome = o; });
        cassette.press(key);
        REQUIRE(wait_until([&] { return outcome.has_value(); }));
        QObject::disconnect(connection);
        return *outcome;
    }
    void insert(const QString& path) {
        std::optional<CassetteOutcome> outcome;
        auto connection = QObject::connect(
            &cassette, &SessionCassette::insert_finished,
            [&](const QString&, const CassetteOutcome& o) { outcome = o; });
        cassette.insert(path);
        REQUIRE(wait_until([&] { return outcome.has_value(); }));
        QObject::disconnect(connection);
        REQUIRE(outcome->ok);
        REQUIRE(wait_until([&] { return deck().tape_inserted; }));
    }
};

beebium::DeckStatus waiting_tape() {
    beebium::DeckStatus status;
    status.set_has_cassette_interface(true);
    status.set_tape_inserted(true);
    auto* tape = status.mutable_tape();
    tape->set_name("Elite.uef");
    tape->set_url("file:///home/me/tapes/Elite.uef");
    tape->set_format("UEF");
    tape->set_title("Elite");
    tape->set_origin("UEF tools 0.1");
    tape->set_target_machine("BBC Model B");
    tape->set_duration_seconds(912.5);
    tape->set_recordable(true);
    status.set_transport(beebium::TAPE_TRANSPORT_PLAYING);
    status.set_position_seconds(65.9);
    status.set_motor_on(false);
    return status;
}

}  // namespace

TEST_CASE("The deck's state is the status as reported, the tape described", "[cassette]") {
    const DeckState deck = deck_state_from(waiting_tape());
    CHECK(deck.known);
    CHECK(deck.has_interface);
    CHECK(deck.tape_inserted);
    CHECK(deck.tape.name == QStringLiteral("Elite.uef"));
    CHECK(deck.tape.format == QStringLiteral("UEF"));
    CHECK(deck.tape.title == QStringLiteral("Elite"));
    CHECK(deck.tape.origin == QStringLiteral("UEF tools 0.1"));
    CHECK(deck.tape.target_machine == QStringLiteral("BBC Model B"));
    CHECK(deck.tape.duration_seconds == 912.5);
    CHECK(deck.tape.recordable);
    CHECK(deck.transport == DeckState::Transport::playing);
    CHECK(deck.position_seconds == 65.9);
    CHECK_FALSE(deck.motor_on);
}

TEST_CASE("An empty deck's status carries no tape, whatever the message holds", "[cassette]") {
    beebium::DeckStatus status = waiting_tape();
    status.set_tape_inserted(false);
    const DeckState deck = deck_state_from(status);
    CHECK_FALSE(deck.tape_inserted);
    CHECK(deck.tape == TapeInfo{});
}

TEST_CASE("A tape is described by its format, a WAV's rate and channel, then its own words",
          "[cassette]") {
    const DeckState uef = deck_state_from(waiting_tape());
    // Never the origin: the tool that made the image is provenance for the
    // server, not for the person at the deck.
    CHECK(tape_description(uef.tape) ==
          QStringList{QStringLiteral("UEF"), QStringLiteral("Elite"), QStringLiteral("BBC Model B")});
    TapeInfo wav;
    wav.format = QStringLiteral("WAV");
    wav.sample_rate = 44100;
    wav.channel = QStringLiteral("right");
    CHECK(tape_description(wav) == QStringList{QStringLiteral("WAV"), QStringLiteral("44.1 kHz"),
                                               QStringLiteral("right channel")});
    wav.sample_rate = 48000;
    CHECK(tape_description(wav).at(1) == QStringLiteral("48 kHz"));
}

namespace {

QByteArray levels_of(std::initializer_list<int> levels) {
    QByteArray bytes;
    for (int level : levels) {
        bytes.append(static_cast<char>(level));
    }
    return bytes;
}

std::vector<int> lit(const std::vector<bool>& columns) {
    std::vector<int> indices;
    for (std::size_t i = 0; i < columns.size(); ++i) {
        if (columns[i]) {
            indices.push_back(static_cast<int>(i));
        }
    }
    return indices;
}

}  // namespace

TEST_CASE("A signal map lights the columns whose seconds carry signal", "[cassette][signal]") {
    const std::vector<bool> columns = signal_columns(5, levels_of({0, 0, 255, 255, 0}), 10);
    REQUIRE(columns.size() == 10);
    CHECK(lit(columns) == std::vector<int>{4, 5, 6, 7});
    // Below half a second's worth of signal is quiet.
    CHECK(lit(signal_columns(5, levels_of({0, 127, 127, 0, 0}), 10)).empty());
    CHECK(lit(signal_columns(5, levels_of({0, 128, 0, 0, 0}), 10)) == std::vector<int>{2, 3});
}

TEST_CASE("A column spanning many seconds takes the loudest of them", "[cassette][signal]") {
    QByteArray levels(5400, '\0');
    levels[2700] = static_cast<char>(255);
    const std::vector<bool> columns = signal_columns(5400, levels, 200);
    REQUIRE(columns.size() == 200);
    CHECK(lit(columns) == std::vector<int>{100});
}

TEST_CASE("No map, or one not ready, lights nothing", "[cassette][signal]") {
    CHECK(signal_columns(0, QByteArray(), 10) == std::vector<bool>(10, false));
    CHECK(signal_columns(600, QByteArray(), 10) == std::vector<bool>(10, false));
    CHECK(signal_columns(5, levels_of({255, 255, 255, 255, 255}), 0).empty());
}

TEST_CASE("The signal map is fetched once when ready, again for a new generation, and dropped on eject",
          "[cassette][signal]") {
    Connected c;
    c.server.cassette.load("file:///home/me/tapes/Elite.uef");
    REQUIRE(wait_until([&] { return c.deck().tape_inserted; }));
    CHECK(c.cassette.signal_map().levels.isEmpty());
    CHECK(c.server.cassette.signal_map_fetches() == 0);
    c.server.cassette.publish_signal_map(std::string("\x00\xff\xff", 3));
    REQUIRE(wait_until([&] { return c.cassette.signal_map().levels.size() == 3; }));
    CHECK(c.cassette.signal_map().seconds == 3);
    // The position moving is no reason to fetch it again.
    for (double position : {1.0, 2.0, 3.0}) {
        c.server.cassette.set_position(position);
        REQUIRE(wait_until([&] { return c.deck().position_seconds == position; }));
    }
    CHECK(c.server.cassette.signal_map_fetches() == 1);
    // A recording publishes it again.
    c.server.cassette.publish_signal_map(std::string("\xff\xff\xff\xff", 4));
    REQUIRE(wait_until([&] { return c.cassette.signal_map().levels.size() == 4; }));
    CHECK(c.server.cassette.signal_map_fetches() == 2);
    CHECK(c.press(CassetteKey::eject).ok);
    REQUIRE(wait_until([&] { return c.cassette.signal_map().levels.isEmpty(); }));
    CHECK(c.server.cassette.signal_map_fetches() == 2);
}

TEST_CASE("The tape counter reads minutes and whole seconds", "[cassette]") {
    CHECK(tape_counter_text(0.0) == QStringLiteral("0:00"));
    CHECK(tape_counter_text(5.99) == QStringLiteral("0:05"));
    CHECK(tape_counter_text(65.9) == QStringLiteral("1:05"));
    CHECK(tape_counter_text(725.0) == QStringLiteral("12:05"));
    CHECK(tape_counter_text(4530.0) == QStringLiteral("75:30"));
    CHECK(tape_counter_text(-1.0) == QStringLiteral("0:00"));
}

TEST_CASE("The deck reads its transport, naming the relay while it holds the tape back",
          "[cassette]") {
    DeckState deck = deck_state_from(waiting_tape());
    // The ordinary state of a tape waiting for the machine, not a fault.
    CHECK(deck_state_text(deck) == QStringLiteral("Playing, motor off"));
    deck.motor_on = true;
    CHECK(deck_state_text(deck) == QStringLiteral("Playing"));
    deck.transport = DeckState::Transport::recording;
    CHECK(deck_state_text(deck) == QStringLiteral("Recording"));
    deck.motor_on = false;
    CHECK(deck_state_text(deck) == QStringLiteral("Recording, motor off"));
    deck.transport = DeckState::Transport::stopped;
    CHECK(deck_state_text(deck) == QStringLiteral("Stopped"));
    // A wind runs whether or not the relay is closed.
    deck.transport = DeckState::Transport::rewinding;
    CHECK(deck_state_text(deck) == QStringLiteral("Rewinding"));
    deck.transport = DeckState::Transport::fast_forwarding;
    deck.motor_on = true;
    CHECK(deck_state_text(deck) == QStringLiteral("Fast forwarding"));
}

TEST_CASE("The deck is the stream's first status, asked for at the counter's rate", "[cassette]") {
    Connected c;
    CHECK(c.deck().has_interface);
    CHECK_FALSE(c.deck().tape_inserted);
    CHECK(c.deck().transport == DeckState::Transport::stopped);
    std::lock_guard lock(c.server.cassette.calls_mutex);
    CHECK(c.server.cassette.min_interval_ms == 250);
}

TEST_CASE("A model without a cassette interface has no deck: a state, not an error",
          "[cassette]") {
    Connected c(false);
    CHECK_FALSE(c.deck().has_interface);
}

TEST_CASE("An insert sends the encoded URL and leaves the deck stopped at the start",
          "[cassette][insert]") {
    Connected c;
    c.insert(QStringLiteral("/tmp/My Tapes/Side A.uef"));
    {
        std::lock_guard lock(c.server.cassette.calls_mutex);
        REQUIRE(c.server.cassette.inserted_urls.size() == 1);
        CHECK(c.server.cassette.inserted_urls[0] == "file:///tmp/My%20Tapes/Side%20A.uef");
    }
    CHECK(c.deck().tape.name == QStringLiteral("Side A.uef"));
    CHECK(c.deck().transport == DeckState::Transport::stopped);
    CHECK(c.deck().position_seconds == 0.0);
    // Play is the user's, after the insert, never part of it.
    CHECK(c.server.cassette.pressed().empty());
}

TEST_CASE("The relay and the position follow the stream while the tape waits and moves",
          "[cassette]") {
    Connected c;
    c.insert(QStringLiteral("/tmp/Elite.uef"));
    CHECK(c.press(CassetteKey::play).ok);
    REQUIRE(wait_until([&] { return c.deck().transport == DeckState::Transport::playing; }));
    CHECK(deck_state_text(c.deck()) == QStringLiteral("Playing, motor off"));
    c.server.cassette.set_motor(true);
    REQUIRE(wait_until([&] { return c.deck().motor_on; }));
    c.server.cassette.set_position(42.0);
    REQUIRE(wait_until([&] { return c.deck().position_seconds == 42.0; }));
}

TEST_CASE("The keys go to the server, which changes the transport", "[cassette][keys]") {
    Connected c;
    c.insert(QStringLiteral("/tmp/Elite.uef"));
    c.server.cassette.set_position(100.0);
    REQUIRE(wait_until([&] { return c.deck().position_seconds == 100.0; }));
    CHECK(c.press(CassetteKey::rewind).ok);
    REQUIRE(wait_until([&] { return c.deck().transport == DeckState::Transport::rewinding; }));
    CHECK(c.press(CassetteKey::fast_forward).ok);
    REQUIRE(wait_until([&] { return c.deck().transport == DeckState::Transport::fast_forwarding; }));
    CHECK(c.press(CassetteKey::stop).ok);
    REQUIRE(wait_until([&] { return c.deck().transport == DeckState::Transport::stopped; }));
    CHECK(c.press(CassetteKey::record).ok);
    REQUIRE(wait_until([&] { return c.deck().transport == DeckState::Transport::recording; }));
    std::optional<CassetteOutcome> sought;
    QObject::connect(&c.cassette, &SessionCassette::key_finished,
                     [&](CassetteKey key, const CassetteOutcome& o) {
                         if (key == CassetteKey::seek) {
                             sought = o;
                         }
                     });
    // Back to the beginning is a seek to 0, which ends a recording.
    c.cassette.seek(0.0);
    REQUIRE(wait_until([&] { return sought.has_value(); }));
    CHECK(sought->ok);
    REQUIRE(wait_until([&] {
        return c.deck().position_seconds == 0.0 && c.deck().transport == DeckState::Transport::stopped;
    }));
    CHECK(c.press(CassetteKey::eject).ok);
    REQUIRE(wait_until([&] { return !c.deck().tape_inserted; }));
    CHECK(c.server.cassette.pressed() ==
          std::vector<std::string>{"rewind", "fast forward", "stop", "record", "seek 0", "eject"});
}

TEST_CASE("A refused key comes back with the server's sentence and its kind",
          "[cassette][errors]") {
    Connected c;
    const CassetteOutcome play = c.press(CassetteKey::play);
    CHECK_FALSE(play.ok);
    CHECK(play.reached);
    CHECK(play.kind == beebium::CASSETTE_ERROR_KIND_DECK_EMPTY);
    CHECK(play.message == QStringLiteral("There is no tape in the cassette deck."));
}

TEST_CASE("A CSW cannot be recorded on, and says so", "[cassette][errors]") {
    Connected c;
    c.insert(QStringLiteral("/tmp/Repton.csw"));
    CHECK(c.deck().tape.format == QStringLiteral("CSW"));
    CHECK_FALSE(c.deck().tape.recordable);
    const CassetteOutcome record = c.press(CassetteKey::record);
    CHECK_FALSE(record.ok);
    CHECK(record.kind == beebium::CASSETTE_ERROR_KIND_READ_ONLY);
    CHECK(record.message ==
          QStringLiteral("The tape Repton.csw is a CSW image, and Beebium records only on UEF tapes."));
    CHECK(c.deck().transport == DeckState::Transport::stopped);
}

TEST_CASE("The blank tapes are the server's templates; one is made with its extension",
          "[cassette][blank]") {
    Connected c;
    REQUIRE(wait_until([&] { return c.cassette.blank_tapes().size() == 2; }));
    const BlankTapeTemplate& c15 = c.cassette.blank_tapes().front();
    CHECK(c15.label == QStringLiteral("C15"));
    CHECK(c15.extension() == QStringLiteral(".uef"));
    CHECK(c15.duration_seconds == 450.0);
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    std::optional<CassetteOutcome> outcome;
    QObject::connect(&c.cassette, &SessionCassette::create_finished,
                     [&](const QString&, const CassetteOutcome& o) { outcome = o; });
    c.cassette.create_tape(c15.label, dir.filePath(QStringLiteral("Mine")));
    REQUIRE(wait_until([&] { return outcome.has_value(); }));
    CHECK(outcome->ok);
    CHECK(outcome->created_path == dir.filePath(QStringLiteral("Mine.uef")));
    CHECK(QFileInfo::exists(outcome->created_path));
}

TEST_CASE("Stopping the session forgets the deck", "[cassette]") {
    Connected c;
    c.insert(QStringLiteral("/tmp/Elite.uef"));
    bool told = false;
    QObject::connect(&c.cassette, &SessionCassette::deck_changed, [&] { told = true; });
    c.cassette.stop();
    CHECK(told);
    CHECK_FALSE(c.deck().known);
    CHECK_FALSE(c.deck().tape_inserted);
}

namespace {

// A deck row on a connected session, its settings in a scratch file.
struct Deck {
    FakeServer server;
    SessionCassette cassette;
    QTemporaryDir dir;
    ClientSettings settings{dir.filePath(QStringLiteral("Beebium.conf"))};
    bool local = true;
    CassetteDeckRow row{cassette, &settings, [this] { return local; }};
    Deck() {
        REQUIRE(dir.isValid());
        cassette.start(channel_to(server));
        REQUIRE(wait_until([&] { return cassette.deck().known; }));
        // Connected once the library has answered too: a test that starts
        // again to have a changed library listed would otherwise drop this
        // listing while it is still queued, and the server would see one.
        REQUIRE(wait_until([&] { return !cassette.library_tapes().empty(); }));
    }
    ~Deck() { cassette.stop(); }
    // A tape as a preset puts it in the deck, stopped at the start.
    void load(const char* url = "file:///home/me/tapes/Elite.uef") {
        server.cassette.load(url);
        REQUIRE(wait_until([&] { return cassette.deck().tape_inserted; }));
    }
    // A real file to insert.
    QString tape_file(const QString& name) {
        const QString path = dir.filePath(name);
        QFile file(path);
        REQUIRE(file.open(QIODevice::WriteOnly));
        return path;
    }
    std::vector<std::string> pressed() { return server.cassette.pressed(); }
};

QAction* action_named(QMenu* menu, const QString& text) {
    for (QAction* action : menu->actions()) {
        if (action->text() == text) {
            return action;
        }
    }
    return nullptr;
}

}  // namespace

TEST_CASE("An empty deck offers Browse where the server is local, and keys only with a tape",
          "[cassette][deck]") {
    Deck d;
    CHECK(d.row.name_text() == QStringLiteral("Empty - Drop tape image here"));
    CHECK(d.row.browse_button()->isEnabled());
    CHECK_FALSE(d.row.key_row()->isVisibleTo(&d.row));
    CHECK(d.row.state_text().isEmpty());
    CHECK(d.row.counter_text().isEmpty());
    d.local = false;
    d.row.refresh();
    d.row.clear_message();
    CHECK(d.row.name_text() == QStringLiteral("Empty - server is on another host"));
    // Still offered, for the live inputs its menu holds; its files are not.
    CHECK(d.row.browse_button()->isEnabled());
    Q_EMIT d.row.browse_menu()->aboutToShow();
    CHECK_FALSE(action_named(d.row.browse_menu(), QStringLiteral("Browse..."))->isEnabled());
    CHECK_FALSE(action_named(d.row.browse_menu(), QStringLiteral("Recent"))->isEnabled());
    CHECK_FALSE(action_named(d.row.browse_menu(), QStringLiteral("New Blank Tape"))->isEnabled());
    CHECK(action_named(d.row.browse_menu(), QStringLiteral("Input Device"))->isEnabled());
    d.row.browse_button()->click();
    CHECK(d.row.message_text() == QStringLiteral("The server is on another host, so it cannot open files here"));
}

TEST_CASE("An empty deck's Recent opens to one greyed line, \"No Recent Tapes\"",
          "[cassette][deck][recent]") {
    Deck d;
    Q_EMIT d.row.browse_menu()->aboutToShow();
    QAction* recent = action_named(d.row.browse_menu(), QStringLiteral("Recent"));
    REQUIRE(recent);
    CHECK(recent->isEnabled());
    REQUIRE(recent->menu());
    REQUIRE(recent->menu()->actions().size() == 1);
    CHECK(recent->menu()->actions().front()->text() == QStringLiteral("No Recent Tapes"));
    CHECK_FALSE(recent->menu()->actions().front()->isEnabled());
}

// --- the tape library (#321) -----------------------------------------------------------

TEST_CASE("The library's tapes are listed once on connect, by their kind",
          "[cassette][library]") {
    Deck d;
    REQUIRE(wait_until([&] { return d.cassette.library_tapes().size() == 3; }));
    CHECK(d.server.library.list_requests == 1);
    CHECK(d.server.library.last_kind == beebium::LIBRARY_ITEM_KIND_TAPE);
    const LibraryEntry* welcome = d.cassette.library_tape(QStringLiteral("acorn-welcome-tape"));
    REQUIRE(welcome);
    CHECK(welcome->title == QStringLiteral("Acorn Welcome Tape"));
    CHECK(welcome->filename == QStringLiteral("acorn-welcome-tape.uef"));
    CHECK(welcome->writable);
    CHECK_FALSE(d.cassette.library_tape(QStringLiteral("acorn-demonstration-tape"))->writable);
}

TEST_CASE("An empty deck's menu offers Library after New Blank Tape, inserting by id",
          "[cassette][deck][library]") {
    Deck d;
    REQUIRE(wait_until([&] { return !d.cassette.library_tapes().empty(); }));
    QMenu* menu = d.row.browse_menu();
    Q_EMIT menu->aboutToShow();
    QStringList top;
    for (QAction* action : menu->actions()) {
        if (!action->isSeparator()) {
            top << action->text();
        }
    }
    CHECK(top == QStringList{QStringLiteral("Browse..."), QStringLiteral("Recent"),
                             QStringLiteral("New Blank Tape"), QStringLiteral("Library"),
                             QStringLiteral("Input Device")});
    QMenu* library = action_named(menu, QStringLiteral("Library"))->menu();
    REQUIRE(library);
    CHECK(library->toolTipsVisible());
    QStringList titles;
    for (QAction* action : library->actions()) {
        titles << action->text();
    }
    CHECK(titles == QStringList{QStringLiteral("Acorn Demonstration Tape"),
                                QStringLiteral("Acorn Welcome Tape")});
    QAction* welcome = action_named(library, QStringLiteral("Acorn Welcome Tape"));
    CHECK(welcome->toolTip() == QStringLiteral("The cassette that came with the BBC Micro."));
    welcome->trigger();
    REQUIRE(wait_until([&] { return d.row.name_text() == QStringLiteral("Acorn Welcome Tape"); }));
    {
        std::lock_guard lock(d.server.cassette.calls_mutex);
        CHECK(d.server.cassette.inserted_urls == std::vector<std::string>{"acorn-welcome-tape"});
    }
    CHECK(d.cassette.deck().borrowed());
    CHECK(d.cassette.deck().library_title == QStringLiteral("Acorn Welcome Tape"));
    // Recent is for the user's own files.
    wait_until([] { return false; }, std::chrono::milliseconds(100));
    CHECK(d.settings.recent_tapes().isEmpty());
}

TEST_CASE("With no usable library tape the Library menu says so, and a remote server still lends",
          "[cassette][deck][library]") {
    Deck d;
    {
        std::lock_guard lock(d.server.library.mutex);
        for (auto& item : d.server.library.tapes) {
            item.usable = false;
        }
    }
    d.cassette.start(channel_to(d.server));
    REQUIRE(wait_until([&] { return d.server.library.list_requests == 2; }));
    // The second listing's answer, not the first's: the deck kept the
    // usable tapes the fixture's own start listed until this one arrives.
    REQUIRE(wait_until([&] {
        const auto& tapes = d.cassette.library_tapes();
        return d.cassette.deck().known && !tapes.empty() &&
               std::none_of(tapes.begin(), tapes.end(), [](const LibraryEntry& tape) { return tape.usable; });
    }));
    d.local = false;
    d.row.refresh();
    QMenu* menu = d.row.browse_menu();
    Q_EMIT menu->aboutToShow();
    QAction* library = action_named(menu, QStringLiteral("Library"));
    REQUIRE(library);
    CHECK(library->isEnabled());
    REQUIRE(library->menu()->actions().size() == 1);
    CHECK(library->menu()->actions().front()->text() ==
          QStringLiteral("No library tapes for this machine"));
    CHECK_FALSE(library->menu()->actions().front()->isEnabled());
}

TEST_CASE("The deck's Library lists the machine's own tapes, a separator, then the built-in tapes",
          "[cassette][deck][library]") {
    Deck d;
    {
        std::lock_guard lock(d.server.library.mutex);
        d.server.library.tapes.push_back(
            {"music-5000-tutorial", "Music 5000 Tutorial", true, "", true, "", ".uef", true});
    }
    d.cassette.start(channel_to(d.server));
    REQUIRE(wait_until([&] { return d.server.library.list_requests == 2; }));
    REQUIRE(wait_until([&] { return d.cassette.library_tapes().size() == 4; }));
    QMenu* menu = d.row.browse_menu();
    Q_EMIT menu->aboutToShow();
    QMenu* library = action_named(menu, QStringLiteral("Library"))->menu();
    REQUIRE(library);
    QStringList texts;
    for (QAction* action : library->actions()) {
        texts << (action->isSeparator() ? QStringLiteral("-") : action->text());
    }
    CHECK(texts == QStringList{QStringLiteral("Music 5000 Tutorial"), QStringLiteral("-"),
                               QStringLiteral("Acorn Demonstration Tape"),
                               QStringLiteral("Acorn Welcome Tape")});
}

TEST_CASE("A borrowed tape shows its title and a Library badge, and no path to copy",
          "[cassette][deck][library]") {
    Deck d;
    d.load();
    CHECK_FALSE(d.row.shows_library_badge());
    CHECK(std::unique_ptr<QMenu>(d.row.make_path_menu()) != nullptr);
    d.row.key(CassetteKey::eject)->click();
    REQUIRE(wait_until([&] { return !d.cassette.deck().tape_inserted; }));
    d.cassette.insert_from_library(QStringLiteral("acorn-welcome-tape"),
                                   QStringLiteral("Acorn Welcome Tape"));
    REQUIRE(wait_until([&] { return d.row.shows_library_badge(); }));
    CHECK(d.row.name_text() == QStringLiteral("Acorn Welcome Tape"));
    CHECK(d.row.library_badge()->text() == QStringLiteral("Library"));
    CHECK(d.row.library_badge()->toolTip() == QStringLiteral("Borrowed from the library"));
    CHECK_FALSE(d.row.name_label()->toolTip().contains(QStringLiteral("acorn-welcome-tape")));
    CHECK(std::unique_ptr<QMenu>(d.row.make_path_menu()) == nullptr);
}

TEST_CASE("A borrowed plain UEF offers Save a Copy and Restore Original; a CSW offers neither",
          "[cassette][deck][library][actions]") {
    Deck d;
    REQUIRE(wait_until([&] { return !d.cassette.library_tapes().empty(); }));
    d.cassette.insert_from_library(QStringLiteral("acorn-demonstration-tape"),
                                   QStringLiteral("Acorn Demonstration Tape"));
    REQUIRE(wait_until([&] { return d.row.shows_library_badge(); }));
    CHECK_FALSE(d.row.offers_library_actions());
    d.row.key(CassetteKey::eject)->click();
    REQUIRE(wait_until([&] { return !d.cassette.deck().tape_inserted; }));

    d.cassette.insert_from_library(QStringLiteral("acorn-welcome-tape"),
                                   QStringLiteral("Acorn Welcome Tape"));
    REQUIRE(wait_until([&] { return d.row.shows_library_badge(); }));
    CHECK(d.row.offers_library_actions());
    // On the row's own menu in place of the path actions; no control of
    // its own carries them.
    CHECK(std::unique_ptr<QMenu>(d.row.make_path_menu()) == nullptr);
    CHECK(d.row.findChild<QToolButton*>(QStringLiteral("libraryActions")) == nullptr);
    std::unique_ptr<QMenu> menu(d.row.make_library_menu());
    REQUIRE(menu);
    QStringList texts;
    for (QAction* action : menu->actions()) {
        texts << action->text();
    }
    CHECK(texts == QStringList{QStringLiteral("Save a Copy..."), QStringLiteral("Restore Original")});
    CHECK(d.row.save_copy_name() == QStringLiteral("acorn-welcome-tape.uef"));
    d.local = false;
    menu.reset(d.row.make_library_menu());
    CHECK_FALSE(action_named(menu.get(), QStringLiteral("Save a Copy..."))->isEnabled());
    CHECK(action_named(menu.get(), QStringLiteral("Restore Original"))->isEnabled());
}

TEST_CASE("A borrowed tape's Restore Original asks first; Save a Copy saves or says why not",
          "[cassette][deck][library][actions]") {
    Deck d;
    d.cassette.insert_from_library(QStringLiteral("acorn-welcome-tape"),
                                   QStringLiteral("Acorn Welcome Tape"));
    REQUIRE(wait_until([&] { return d.row.shows_library_badge(); }));
    QStringList asked;
    bool answer = false;
    d.row.set_confirm_restore([&](const QString& title) {
        asked << title;
        return answer;
    });
    d.row.restore_original();
    CHECK(asked == QStringList{QStringLiteral("Acorn Welcome Tape")});
    wait_until([] { return false; }, std::chrono::milliseconds(100));
    {
        std::lock_guard lock(d.server.cassette.calls_mutex);
        CHECK(d.server.cassette.restores == 0);
    }
    answer = true;
    d.row.restore_original();
    REQUIRE(wait_until([&] {
        std::lock_guard lock(d.server.cassette.calls_mutex);
        return d.server.cassette.restores == 1;
    }));

    d.row.save_copy_to(d.dir.filePath(QStringLiteral("Mine")));
    REQUIRE(wait_until([&] { return QFileInfo::exists(d.dir.filePath(QStringLiteral("Mine.uef"))); }));
    REQUIRE(wait_until([&] {
        return d.row.message_text() == QStringLiteral("Saved a copy as Mine.uef");
    }));
    {
        std::lock_guard lock(d.server.cassette.calls_mutex);
        CHECK(d.server.cassette.last_save_overwrite == true);
    }
    CHECK(d.settings.recent_tapes().isEmpty());
    d.row.save_copy_to(d.dir.filePath(QStringLiteral("Mine.csw")));
    // The server's sentence, verbatim, as the deck shows a refusal.
    REQUIRE(wait_until([&] {
        return d.row.message_text() == QStringLiteral("A copy of this tape must end in .uef.");
    }));
    CHECK(d.row.message().kind == CassetteMessage::Kind::failure);
}

TEST_CASE("A loaded tape shows its name, what it is, its state, the counter and its length",
          "[cassette][deck]") {
    Deck d;
    d.load();
    CHECK(d.row.name_text() == QStringLiteral("Elite.uef"));
    CHECK(d.row.metadata_text() == QStringLiteral("UEF - Side A - BBC Model B"));
    CHECK(d.row.state_text() == QStringLiteral("Stopped"));
    CHECK(d.row.counter_text() == QStringLiteral("0:00"));
    CHECK(d.row.duration_text() == QStringLiteral("10:00"));
    CHECK(d.row.slider()->isVisibleTo(&d.row));
    CHECK(d.row.slider()->maximum() == 6000);
    CHECK(d.row.key(CassetteKey::play)->isEnabled());
    CHECK_FALSE(d.row.key(CassetteKey::play)->isChecked());
    CHECK(d.row.key(CassetteKey::stop)->isEnabled());
    CHECK(d.row.key(CassetteKey::seek)->isEnabled());
    CHECK(d.row.key(CassetteKey::record)->isEnabled());
    CHECK(d.row.key(CassetteKey::eject)->isEnabled());
    CHECK_FALSE(d.row.browse_button()->isEnabled());
}

TEST_CASE("The keys run in the tape's order from the left edge, Eject alone at the right",
          "[cassette][deck][layout]") {
    Deck d;
    d.load();
    d.row.resize(360, 320);
    d.row.show();
    d.row.layout()->activate();
    const auto at = [&](CassetteKey key) {
        QToolButton* button = d.row.key(key);
        return QRect(button->mapTo(&d.row, QPoint(0, 0)), button->size());
    };
    const QRect inside = d.row.layout()->contentsRect();
    // From the tape's start on the left to its end on the right, as one
    // group, side by side.
    const std::vector<CassetteKey> group{CassetteKey::seek,   CassetteKey::rewind,
                                         CassetteKey::stop,   CassetteKey::play,
                                         CassetteKey::record, CassetteKey::fast_forward,
                                         CassetteKey::append};
    CHECK(at(group.front()).left() == inside.left());
    for (std::size_t i = 0; i + 1 < group.size(); ++i) {
        CAPTURE(i);
        CHECK(at(group[i]).right() + 1 == at(group[i + 1]).left());
        CHECK(at(group[i + 1]).top() == at(group.front()).top());
    }
    // The key that takes the tape away, apart at the right edge.
    const QRect eject = at(CassetteKey::eject);
    CHECK(eject.right() == inside.right());
    CHECK(eject.left() - at(group.back()).right() > 1);
    // Browse is not among the keys: it sits above them.
    const QRect browse(d.row.browse_button()->mapTo(&d.row, QPoint(0, 0)),
                       d.row.browse_button()->size());
    CHECK(browse.bottom() < at(group.front()).top());
}

TEST_CASE("The position is a marker on a plain timeline, neither side of it coloured",
          "[cassette][deck][layout]") {
    Deck d;
    d.load();
    d.row.resize(360, 320);
    d.row.show();
    d.row.layout()->activate();
    QSlider* slider = d.row.slider();
    slider->setValue(slider->maximum() / 2);
    const QImage image = slider->grab().toImage();
    const auto column = [&](double fraction) {
        const int x = static_cast<int>(image.width() * fraction);
        std::vector<QRgb> pixels;
        for (int y = 0; y < image.height(); ++y) {
            pixels.push_back(image.pixel(x, y));
        }
        return pixels;
    };
    // A tape has no played and unplayed portion: the bar reads the same
    // either side of the head.
    CHECK(column(0.25) == column(0.75));
    // And the head is marked where it is.
    CHECK(column(0.5) != column(0.25));
}

TEST_CASE("A C90's counter reads 90:00, in digits of one width", "[cassette][deck][counter]") {
    Deck d;
    d.server.cassette.duration_seconds = 5400.0;
    d.load();
    CHECK(d.row.duration_text() == QStringLiteral("90:00"));
    d.server.cassette.set_position(3599.0);
    REQUIRE(wait_until([&] { return d.row.counter_text() == QStringLiteral("59:59"); }));
    d.server.cassette.set_position(3600.0);
    REQUIRE(wait_until([&] { return d.row.counter_text() == QStringLiteral("60:00"); }));
    // Every digit as wide as every other, so the counter does not jitter.
    auto* counter = d.row.findChild<QLabel*>(QStringLiteral("tapeCounter"));
    REQUIRE(counter);
    const QFontMetrics metrics(counter->font());
    for (QChar digit : QStringLiteral("123456789")) {
        CHECK(metrics.horizontalAdvance(digit) == metrics.horizontalAdvance(QLatin1Char('0')));
    }
}

namespace {

// Whether a key is drawn in a colour as it stands: any solid pixel of its
// icon, for its enabled and checked state, of that colour.
bool drawn_in(QToolButton* button, const QColor& colour) {
    const QImage image = button->icon()
                             .pixmap(QSize(20, 20), button->isEnabled() ? QIcon::Normal : QIcon::Disabled,
                                     button->isChecked() ? QIcon::On : QIcon::Off)
                             .toImage();
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor pixel = image.pixelColor(x, y);
            if (pixel.alpha() > 200 && std::abs(pixel.red() - colour.red()) <= 8 &&
                std::abs(pixel.green() - colour.green()) <= 8 &&
                std::abs(pixel.blue() - colour.blue()) <= 8) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace

TEST_CASE("The keys latch: the current transport's key is down, and only the impossible is grey",
          "[cassette][deck][latch]") {
    enum class Tape { empty, uef, csw, live };
    using T = beebium::TapeTransport;
    struct Case {
        Tape tape;
        T transport;
        bool motor;
    };
    std::vector<Case> cases{{Tape::empty, beebium::TAPE_TRANSPORT_STOPPED, false}};
    for (bool motor : {false, true}) {
        for (Tape tape : {Tape::uef, Tape::csw}) {
            for (T transport : {beebium::TAPE_TRANSPORT_STOPPED, beebium::TAPE_TRANSPORT_PLAYING,
                                beebium::TAPE_TRANSPORT_RECORDING, beebium::TAPE_TRANSPORT_REWINDING,
                                beebium::TAPE_TRANSPORT_FAST_FORWARDING}) {
                if (tape == Tape::csw && transport == beebium::TAPE_TRANSPORT_RECORDING) {
                    continue;  // never recorded on
                }
                cases.push_back({tape, transport, motor});
            }
        }
        cases.push_back({Tape::live, beebium::TAPE_TRANSPORT_STOPPED, motor});
        cases.push_back({Tape::live, beebium::TAPE_TRANSPORT_PLAYING, motor});
    }

    for (const Case& c : cases) {
        CAPTURE(static_cast<int>(c.tape), static_cast<int>(c.transport), c.motor);
        Deck d;
        if (c.tape == Tape::uef) {
            d.load("file:///home/me/tapes/Elite.uef");
        } else if (c.tape == Tape::csw) {
            d.load("file:///home/me/tapes/Elite.csw");
        } else if (c.tape == Tape::live) {
            d.server.cassette.load_live("Line In");
            REQUIRE(wait_until([&] { return d.cassette.deck().live(); }));
        }
        d.server.cassette.set_position(30.0);
        d.server.cassette.set_motor(c.motor);
        d.server.cassette.set_transport(c.transport);
        const auto shown = [](T transport) {
            switch (transport) {
            case beebium::TAPE_TRANSPORT_PLAYING: return DeckState::Transport::playing;
            case beebium::TAPE_TRANSPORT_RECORDING: return DeckState::Transport::recording;
            case beebium::TAPE_TRANSPORT_REWINDING: return DeckState::Transport::rewinding;
            case beebium::TAPE_TRANSPORT_FAST_FORWARDING:
                return DeckState::Transport::fast_forwarding;
            default: return DeckState::Transport::stopped;
            }
        };
        REQUIRE(wait_until([&] {
            return d.cassette.deck().position_seconds == 30.0 && d.cassette.deck().motor_on == c.motor &&
                   d.cassette.deck().transport == shown(c.transport);
        }));
        const bool in = c.tape != Tape::empty;
        const bool live = c.tape == Tape::live;
        const bool recordable = c.tape == Tape::uef;
        const bool recording = c.transport == beebium::TAPE_TRANSPORT_RECORDING;
        // An empty deck has no keys, counter or timeline, only the ways in.
        CHECK(d.row.key_row()->isVisibleTo(&d.row) == in);
        if (!in) {
            CHECK(d.row.counter_text().isEmpty());
            CHECK_FALSE(d.row.slider()->isVisibleTo(&d.row));
            continue;
        }
        // Enabled for all the deck can do, whatever it is doing.
        CHECK(d.row.key(CassetteKey::play)->isEnabled());
        CHECK(d.row.key(CassetteKey::stop)->isEnabled());
        CHECK(d.row.key(CassetteKey::eject)->isEnabled());
        CHECK(d.row.key(CassetteKey::rewind)->isEnabled() == !live);
        CHECK(d.row.key(CassetteKey::fast_forward)->isEnabled() == !live);
        CHECK(d.row.key(CassetteKey::seek)->isEnabled() == !live);
        CHECK(d.row.key(CassetteKey::record)->isEnabled() == recordable);
        // Down for what it is doing: Record implies Play; Stop is momentary.
        CHECK(d.row.key(CassetteKey::play)->isChecked() ==
              (c.transport == beebium::TAPE_TRANSPORT_PLAYING || recording));
        CHECK(d.row.key(CassetteKey::record)->isChecked() == recording);
        CHECK(d.row.key(CassetteKey::rewind)->isChecked() ==
              (c.transport == beebium::TAPE_TRANSPORT_REWINDING));
        CHECK(d.row.key(CassetteKey::fast_forward)->isChecked() ==
              (c.transport == beebium::TAPE_TRANSPORT_FAST_FORWARDING));
        CHECK_FALSE(d.row.key(CassetteKey::stop)->isChecked());
        CHECK_FALSE(d.row.key(CassetteKey::seek)->isChecked());
        CHECK_FALSE(d.row.key(CassetteKey::eject)->isChecked());
        CHECK_FALSE(d.row.key(CassetteKey::append)->isChecked());
        // To the end of the recordings: greyed while the server says it
        // would refuse (here the map is never ready, or the tape is live),
        // with the server's sentence as its reason.
        QToolButton* append = d.row.key(CassetteKey::append);
        CHECK_FALSE(append->isEnabled());
        CHECK(append->toolTip() ==
              (live ? QStringLiteral("A live input has no end to append to.")
                    : QStringLiteral("The tape's signal map is not ready yet; try again in a moment.")));
        // Colour means tape moving: Play green while playing and red while
        // recording, Record red, each only with the relay closed; a wind
        // blue whatever the relay. A key not down is never coloured.
        const QColor green = CassetteDeckRow::PLAYING_COLOUR;
        const QColor red = CassetteDeckRow::RECORDING_COLOUR;
        const QColor blue = d.row.palette().color(QPalette::Active, QPalette::Highlight);
        const bool playing = c.transport == beebium::TAPE_TRANSPORT_PLAYING;
        QToolButton* play = d.row.key(CassetteKey::play);
        QToolButton* record = d.row.key(CassetteKey::record);
        CHECK(drawn_in(play, green) == (playing && c.motor));
        CHECK(drawn_in(play, red) == (recording && c.motor));
        CHECK_FALSE(drawn_in(play, blue));
        CHECK(drawn_in(record, red) == (recording && c.motor));
        CHECK_FALSE(drawn_in(record, green));
        CHECK(drawn_in(d.row.key(CassetteKey::rewind), blue) ==
              (c.transport == beebium::TAPE_TRANSPORT_REWINDING));
        CHECK(drawn_in(d.row.key(CassetteKey::fast_forward), blue) ==
              (c.transport == beebium::TAPE_TRANSPORT_FAST_FORWARDING));
        for (CassetteKey key : {CassetteKey::rewind, CassetteKey::fast_forward}) {
            CHECK_FALSE(drawn_in(d.row.key(key), green));
            CHECK_FALSE(drawn_in(d.row.key(key), red));
        }
        for (CassetteKey key :
             {CassetteKey::stop, CassetteKey::seek, CassetteKey::eject, CassetteKey::append}) {
            for (const QColor& colour : {green, red, blue}) {
                CHECK_FALSE(drawn_in(d.row.key(key), colour));
            }
        }
    }
}

TEST_CASE("To the end of the recordings seeks to where they end once the map is ready",
          "[cassette][deck][append]") {
    Deck d;
    d.load();  // ten minutes
    QToolButton* append = d.row.key(CassetteKey::append);
    REQUIRE_FALSE(append->isEnabled());
    // Recordings for the first 75 seconds.
    std::string levels(600, '\0');
    std::fill(levels.begin(), levels.begin() + 75, '\xff');
    d.server.cassette.publish_signal_map(levels);
    REQUIRE(wait_until([&] { return append->isEnabled(); }));
    CHECK(append->toolTip() == QStringLiteral("To the end of the recordings"));
    CHECK_FALSE(append->isCheckable());
    append->click();
    REQUIRE(wait_until([&] { return d.row.counter_text() == QStringLiteral("1:15"); }));
    CHECK(d.pressed() == std::vector<std::string>{"append"});
    CHECK(d.row.slider()->value() == 750);
    CHECK(d.row.state_text() == QStringLiteral("Stopped"));
    CHECK(d.row.message_text().isEmpty());
}

TEST_CASE("To the end of the recordings on a full tape stops at its end, the deck saying no more",
          "[cassette][deck][append]") {
    Deck d;
    d.load();
    d.server.cassette.publish_signal_map(std::string(600, '\xff'));
    QToolButton* append = d.row.key(CassetteKey::append);
    REQUIRE(wait_until([&] { return append->isEnabled(); }));
    d.row.key(CassetteKey::play)->click();
    REQUIRE(wait_until([&] { return d.row.key(CassetteKey::play)->isChecked(); }));
    append->click();
    REQUIRE(wait_until([&] { return d.row.counter_text() == QStringLiteral("10:00"); }));
    REQUIRE(wait_until([&] { return d.row.state_text() == QStringLiteral("Stopped"); }));
    CHECK(d.row.message_text().isEmpty());
}

TEST_CASE("A refused seek to the end of the recordings shows the server's sentence as a note",
          "[cassette][deck][append]") {
    Deck d;
    d.load();
    // As if the map went away between the status and the press.
    d.cassette.press(CassetteKey::append);
    REQUIRE(wait_until([&] { return !d.row.message_text().isEmpty(); }));
    CHECK(d.row.message_text() ==
          QStringLiteral("The tape's signal map is not ready yet; try again in a moment."));
    CHECK(d.row.message().icon == QStyle::SP_MessageBoxInformation);
    CHECK(cassette_error_icon(beebium::CASSETTE_ERROR_KIND_NOT_READY) == QStyle::SP_MessageBoxInformation);
}

TEST_CASE("The keys appear with the tape and go with it", "[cassette][deck][latch]") {
    Deck d;
    CHECK_FALSE(d.row.key_row()->isVisibleTo(&d.row));
    d.row.drop_files({d.tape_file(QStringLiteral("Elite.uef"))});
    REQUIRE(wait_until([&] { return d.row.key_row()->isVisibleTo(&d.row); }));
    CHECK(d.row.counter_text() == QStringLiteral("0:00"));
    CHECK(d.row.slider()->isVisibleTo(&d.row));
    // Browse gives way while a tape is in, as a floppy drive's does.
    CHECK_FALSE(d.row.browse_button()->isEnabled());
    d.row.key(CassetteKey::eject)->click();
    REQUIRE(wait_until([&] { return !d.row.key_row()->isVisibleTo(&d.row); }));
    CHECK(d.row.counter_text().isEmpty());
    CHECK(d.row.browse_button()->isEnabled());
}

TEST_CASE("A key follows the deck, not the click, and a key already down sends nothing",
          "[cassette][deck][latch]") {
    Deck d;
    d.load();
    QToolButton* play = d.row.key(CassetteKey::play);
    play->click();
    // Not down until the server says the deck plays.
    CHECK_FALSE(play->isChecked());
    REQUIRE(wait_until([&] { return play->isChecked(); }));
    play->click();
    QCoreApplication::processEvents();
    CHECK(play->isChecked());
    CHECK(d.pressed() == std::vector<std::string>{"play"});
    d.row.key(CassetteKey::stop)->click();
    REQUIRE(wait_until([&] { return !play->isChecked(); }));
    CHECK(d.pressed() == std::vector<std::string>{"play", "stop"});
}

TEST_CASE("A map republished every moment while recording is swapped in, never cleared between",
          "[cassette][signal]") {
    Connected c;
    c.server.cassette.load("file:///home/me/tapes/Mine.uef");
    REQUIRE(wait_until([&] { return c.deck().tape_inserted; }));
    c.server.cassette.publish_signal_map(std::string(10, '\0'));
    REQUIRE(wait_until([&] { return c.cassette.signal_map().levels.size() == 10; }));
    c.server.cassette.set_transport(beebium::TAPE_TRANSPORT_RECORDING);
    int cleared = 0;
    QObject::connect(&c.cassette, &SessionCassette::signal_map_changed, [&] {
        if (c.cassette.signal_map().levels.isEmpty()) {
            ++cleared;
        }
    });
    // The head's wake: one more second of tone each time, faster than the
    // client can fetch them all.
    std::string levels(10, '\0');
    for (int second = 0; second < 10; ++second) {
        levels[static_cast<std::size_t>(second)] = '\xff';
        c.server.cassette.publish_signal_map(levels);
        QCoreApplication::processEvents();
    }
    REQUIRE(wait_until([&] { return c.cassette.signal_map().levels == QByteArray::fromStdString(levels); }));
    CHECK(cleared == 0);
}

TEST_CASE("The timeline is coloured where the signal map says the tape carries signal",
          "[cassette][deck][signal]") {
    Deck d;
    d.load();  // ten minutes
    d.row.resize(360, 320);
    d.row.show();
    d.row.layout()->activate();
    // Quiet for the first half, signal for the second.
    std::string levels(600, '\0');
    std::fill(levels.begin() + 300, levels.end(), '\xff');
    d.server.cassette.publish_signal_map(levels);
    REQUIRE(wait_until([&] { return d.cassette.signal_map().levels.size() == 600; }));
    QCoreApplication::processEvents();
    const QImage image = d.row.slider()->grab().toImage();
    const auto column = [&](double fraction) {
        const int x = static_cast<int>(image.width() * fraction);
        std::vector<QRgb> pixels;
        for (int y = 0; y < image.height(); ++y) {
            pixels.push_back(image.pixel(x, y));
        }
        return pixels;
    };
    // The plain grey where it is quiet, the accent where there is signal,
    // the same along each.
    CHECK(column(0.2) == column(0.35));
    CHECK(column(0.7) == column(0.9));
    CHECK(column(0.7) != column(0.35));
}

TEST_CASE("A tape of unknown length has the counter alone, with no slider", "[cassette][deck]") {
    Deck d;
    d.server.cassette.duration_seconds = 0.0;
    d.load();
    CHECK(d.row.counter_text() == QStringLiteral("0:00"));
    CHECK(d.row.duration_text().isEmpty());
    CHECK_FALSE(d.row.slider()->isVisibleTo(&d.row));
}

TEST_CASE("Play with the motor off reads as a tape waiting; the relay shows as a dot",
          "[cassette][deck]") {
    Deck d;
    d.load();
    d.row.key(CassetteKey::play)->click();
    REQUIRE(wait_until([&] { return d.row.state_text() == QStringLiteral("Playing, motor off"); }));
    CHECK_FALSE(d.row.motor_shown());
    CHECK(d.row.key(CassetteKey::play)->isChecked());
    CHECK(d.row.key(CassetteKey::stop)->isEnabled());
    d.server.cassette.set_motor(true);
    REQUIRE(wait_until([&] { return d.row.motor_shown(); }));
    CHECK(d.row.state_text() == QStringLiteral("Playing"));
    d.server.cassette.set_position(125.4);
    REQUIRE(wait_until([&] { return d.row.counter_text() == QStringLiteral("2:05"); }));
    CHECK(d.row.slider()->value() == 1254);
    // Back to the beginning: a seek to 0, and the deck plays on.
    REQUIRE(d.row.key(CassetteKey::seek)->isEnabled());
    d.row.key(CassetteKey::seek)->click();
    REQUIRE(wait_until([&] { return d.row.counter_text() == QStringLiteral("0:00"); }));
    CHECK(d.row.state_text() == QStringLiteral("Playing"));
    CHECK(d.pressed() == std::vector<std::string>{"play", "seek 0"});
}

TEST_CASE("The slider seeks once, when let go, the counter following the drag meanwhile",
          "[cassette][deck][scrub]") {
    Deck d;
    d.load();
    d.row.key(CassetteKey::play)->click();
    REQUIRE(wait_until([&] { return d.row.state_text() == QStringLiteral("Playing, motor off"); }));
    QSlider* slider = d.row.slider();
    slider->setSliderDown(true);
    slider->setSliderPosition(3000);
    CHECK(d.row.counter_text() == QStringLiteral("5:00"));
    // The tape moving meanwhile does not take the slider from the hand.
    d.server.cassette.set_position(10.0);
    QCoreApplication::processEvents();
    REQUIRE(wait_until([&] { return d.cassette.deck().position_seconds == 10.0; }));
    CHECK(slider->sliderPosition() == 3000);
    CHECK(d.row.counter_text() == QStringLiteral("5:00"));
    CHECK(d.pressed() == std::vector<std::string>{"play"});
    slider->setSliderDown(false);
    REQUIRE(wait_until([&] { return d.pressed().size() == 2; }));
    CHECK(d.pressed().back() == "seek 300");
    REQUIRE(wait_until([&] { return d.row.counter_text() == QStringLiteral("5:00"); }));
    // A drag made while the deck plays: it plays on from there.
    CHECK(d.row.state_text() == QStringLiteral("Playing, motor off"));
}

TEST_CASE("Record is red and disabled with its reason for a tape Beebium only reads",
          "[cassette][deck][record]") {
    Deck d;
    d.load("file:///home/me/tapes/Repton.csw");
    QToolButton* record = d.row.key(CassetteKey::record);
    CHECK_FALSE(record->isEnabled());
    // The server's own sentence for why.
    CHECK(record->toolTip() ==
          QStringLiteral("The tape Repton.csw is a CSW image, and Beebium records only on UEF tapes."));
    CHECK(d.row.metadata_text() == QStringLiteral("CSW"));
}

TEST_CASE("A UEF the server cannot keep a recording of greys Record with the server's reason",
          "[cassette][deck][record]") {
    Deck d;
    d.server.cassette.uef_read_only = true;
    d.load("file:///usr/share/beebium/blank-tapes/C15.uef");
    QToolButton* record = d.row.key(CassetteKey::record);
    CHECK_FALSE(record->isEnabled());
    CHECK(record->toolTip() ==
          QStringLiteral("The tape C15.uef is in a folder Beebium cannot "
                         "write, so a recording on it could not be kept."));
    // Everything else it can do, it does.
    CHECK(d.row.key(CassetteKey::play)->isEnabled());
    CHECK(d.row.key(CassetteKey::rewind)->isEnabled());
}

TEST_CASE("A tape the server refuses as an image leaves the recent tapes, its sentence shown",
          "[cassette][deck][recent]") {
    Deck d;
    const QString template_path = d.tape_file(QStringLiteral("C15.uef"));
    const QString kept_path = d.tape_file(QStringLiteral("Mine.uef"));
    d.settings.remember_tape(kept_path);
    d.settings.remember_tape(template_path);
    const std::string sentence =
        "C15.uef is a blank tape template, which is never inserted; make a "
        "tape from it with create-tape.";
    d.server.cassette.fail_next_insert = {beebium::CASSETTE_ERROR_KIND_INVALID_IMAGE, sentence};
    // Chosen from the Recent menu, as Rob did.
    Q_EMIT d.row.browse_menu()->aboutToShow();
    QMenu* recent = action_named(d.row.browse_menu(), QStringLiteral("Recent"))->menu();
    QAction* pick = nullptr;
    for (QAction* action : recent->actions()) {
        if (action->toolTip() == template_path) {
            pick = action;
        }
    }
    REQUIRE(pick);
    pick->trigger();
    REQUIRE(wait_until([&] { return !d.row.message_text().isEmpty(); }));
    CHECK(d.row.message_text() == QString::fromStdString(sentence));
    CHECK_FALSE(d.cassette.deck().tape_inserted);
    CHECK(d.settings.recent_tapes() == QStringList{kept_path});
}

TEST_CASE("A tape refused for another reason stays among the recent tapes", "[cassette][deck][recent]") {
    Deck d;
    d.load("file:///home/me/tapes/Elite.uef");
    const QString path = d.tape_file(QStringLiteral("Repton.uef"));
    d.settings.remember_tape(path);
    // The deck is occupied: nothing wrong with the tape.
    d.cassette.insert(path);
    REQUIRE(wait_until([&] { return !d.row.message_text().isEmpty(); }));
    CHECK(d.settings.recent_tapes() == QStringList{path});
}

TEST_CASE("A WAV tape shows its rate and channel beside its format, and is not recorded on",
          "[cassette][deck][wav]") {
    Deck d;
    d.load("file:///home/me/tapes/Recorded%20side%20stereo.wav");
    CHECK(d.row.name_text() == QStringLiteral("Recorded side stereo.wav"));
    CHECK(d.row.metadata_text() == QStringLiteral("WAV - 44.1 kHz - left channel"));
    CHECK_FALSE(d.row.key(CassetteKey::record)->isEnabled());
    CHECK(d.row.key(CassetteKey::record)->toolTip() ==
          QStringLiteral("The tape Recorded side stereo.wav is a WAV image, and Beebium records "
                         "only on UEF tapes."));
}

TEST_CASE("A mono source shows no channel: a WAV of one, and a live input of one",
          "[cassette][deck][wav][live]") {
    Deck d;
    d.load("file:///home/me/tapes/Mono%20side.wav");
    CHECK(d.row.metadata_text() == QStringLiteral("WAV - 44.1 kHz"));
    TapeInfo live;
    live.format = QStringLiteral("LIVE");
    live.sample_rate = 48000;
    CHECK(tape_description(live) == QStringList{QStringLiteral("LIVE"), QStringLiteral("48 kHz")});
}

TEST_CASE("A refused request shows the server's sentence in full, its kind choosing the icon",
          "[cassette][deck][errors]") {
    Deck d;
    d.load("file:///home/me/tapes/Repton.csw");
    d.cassette.press(CassetteKey::record);
    REQUIRE(wait_until([&] { return !d.row.message_text().isEmpty(); }));
    CHECK(d.row.message_text() ==
          QStringLiteral("The tape Repton.csw is a CSW image, and Beebium records only on UEF tapes."));
    CHECK(d.row.message().kind == CassetteMessage::Kind::failure);
    CHECK(d.row.message().icon == QStyle::SP_MessageBoxInformation);
    CHECK(d.row.dismiss_button()->isVisibleTo(&d.row));
    CHECK_FALSE(d.row.eject_offer()->isVisibleTo(&d.row));
    // It stays until dismissed.
    d.row.dismiss_button()->click();
    CHECK(d.row.message_text().isEmpty());
}

TEST_CASE("A deck failure can be selected and copied whole, its detail with it, beside Dismiss",
          "[cassette][deck][errors]") {
    Deck d;
    CassetteMessage failure;
    failure.kind = CassetteMessage::Kind::failure;
    failure.text = QStringLiteral("Beebium could not reach the cassette deck.");
    failure.detail = QStringLiteral("failed to connect to all addresses");
    d.row.show_failure(failure);
    CHECK(d.row.message_text() == failure.text);
    CHECK(d.row.message_detail_text() == failure.detail);
    for (const char* name : {"deckMessage", "deckMessageDetail"}) {
        auto* label = d.row.findChild<QLabel*>(QLatin1String(name));
        REQUIRE(label);
        CHECK(label->textInteractionFlags().testFlag(Qt::TextSelectableByMouse));
    }
    REQUIRE(d.row.copy_button());
    CHECK(d.row.copy_button()->isVisibleTo(&d.row));
    CHECK(d.row.dismiss_button()->isVisibleTo(&d.row));
    QApplication::clipboard()->clear();
    d.row.copy_button()->click();
    CHECK(QApplication::clipboard()->text() ==
          QStringLiteral("Beebium could not reach the cassette deck.\n"
                         "failed to connect to all addresses"));
    // Copying leaves it showing; Dismiss takes it away.
    CHECK(d.row.message_text() == failure.text);
    d.row.dismiss_button()->click();
    CHECK(d.row.message_text().isEmpty());
    // A sentence alone is copied alone.
    failure.detail.clear();
    d.row.show_failure(failure);
    CHECK(d.row.message_detail_text().isEmpty());
    d.row.copy_button()->click();
    CHECK(QApplication::clipboard()->text() == failure.text);
    // A passing notice has nothing to keep.
    d.row.clear_message();
    d.row.show_notice(QStringLiteral("Drop one tape at a time."));
    CHECK_FALSE(d.row.copy_button()->isVisibleTo(&d.row));
}

TEST_CASE("The icon is the kind's, and an unknown kind still shows its sentence",
          "[cassette][errors]") {
    CHECK(cassette_error_icon(beebium::CASSETTE_ERROR_KIND_DECK_EMPTY) ==
          QStyle::SP_MessageBoxInformation);
    CHECK(cassette_error_icon(beebium::CASSETTE_ERROR_KIND_UNSUPPORTED_FORMAT) ==
          QStyle::SP_MessageBoxWarning);
    CHECK(cassette_error_icon(99) == QStyle::SP_MessageBoxWarning);
    CHECK(create_tape_error_sentence(beebium::CREATE_TAPE_ERROR_KIND_WRONG_EXTENSION) ==
          QStringLiteral("That name must end in .uef for a tape."));
    CHECK(create_tape_error_sentence(99) == QStringLiteral("The tape image could not be created."));
}

TEST_CASE("An unsupported file is the server's to refuse, and its sentence is shown",
          "[cassette][deck][errors]") {
    Deck d;
    {
        std::lock_guard lock(d.server.cassette.calls_mutex);
        d.server.cassette.fail_next_insert = std::make_pair(
            beebium::CASSETTE_ERROR_KIND_UNSUPPORTED_FORMAT,
            std::string("The file notes.uef is neither a UEF nor a CSW tape image."));
    }
    // Accepted here whatever its content: the client never judges the file.
    d.row.drop_files({d.tape_file(QStringLiteral("notes.uef"))});
    REQUIRE(wait_until([&] { return !d.row.message_text().isEmpty(); }));
    CHECK(d.row.message_text() ==
          QStringLiteral("The file notes.uef is neither a UEF nor a CSW tape image."));
    CHECK(d.row.message().icon == QStyle::SP_MessageBoxWarning);
    // A failed insert is not recent.
    CHECK(d.settings.recent_tapes().isEmpty());
}

TEST_CASE("An insert onto an occupied deck is refused with an Eject offer", "[cassette][deck][errors]") {
    Deck d;
    d.load();
    d.cassette.insert(QStringLiteral("/home/me/tapes/Other.uef"));
    REQUIRE(wait_until([&] { return d.row.eject_offer()->isVisibleTo(&d.row); }));
    CHECK(d.row.message().offer_eject);
    CHECK(d.row.message().icon == QStyle::SP_MessageBoxInformation);
    d.row.eject_offer()->click();
    REQUIRE(wait_until([&] { return !d.cassette.deck().tape_inserted; }));
    // The eject ends what the failure said.
    CHECK(d.row.message_text().isEmpty());
    CHECK(d.row.name_text() == QStringLiteral("Empty - Drop tape image here"));
}

TEST_CASE("A drop is refused for a remote server, then an occupied deck, then many files",
          "[cassette][deck][drop]") {
    Deck d;
    d.local = false;
    CHECK(d.row.drop_refusal() == QStringLiteral("Server is on another host"));
    d.local = true;
    CHECK(d.row.drop_refusal().isEmpty());
    d.row.drop_files({QStringLiteral("/a.uef"), QStringLiteral("/b.uef")});
    CHECK(d.row.message_text() == QStringLiteral("Drop a single tape image"));
    CHECK(d.row.message().kind == CassetteMessage::Kind::notice);
    d.load();
    CHECK(d.row.drop_refusal() == QStringLiteral("Eject tape first"));
    {
        std::lock_guard lock(d.server.cassette.calls_mutex);
        CHECK(d.server.cassette.inserted_urls.empty());
    }
}

TEST_CASE("A taken insert is recent, offered again from the menu with the blank tapes",
          "[cassette][deck][recent]") {
    Deck d;
    const QString path = d.tape_file(QStringLiteral("Side B.uef"));
    d.row.drop_files({path});
    REQUIRE(wait_until([&] { return d.cassette.deck().tape_inserted; }));
    REQUIRE(wait_until([&] { return !d.settings.recent_tapes().isEmpty(); }));
    CHECK(d.settings.recent_tapes().front() == path);
    CHECK(d.settings.recent_discs().isEmpty());
    REQUIRE(wait_until([&] { return d.cassette.blank_tapes().size() == 2; }));
    Q_EMIT d.row.browse_menu()->aboutToShow();
    QAction* recent = action_named(d.row.browse_menu(), QStringLiteral("Recent"));
    REQUIRE(recent);
    REQUIRE(recent->menu());
    QAction* entry = action_named(recent->menu(), QStringLiteral("Side B.uef"));
    REQUIRE(entry);
    CHECK(entry->isEnabled());
    CHECK(action_named(recent->menu(), QStringLiteral("Clear Recent Tapes")));
    QAction* blank = action_named(d.row.browse_menu(), QStringLiteral("New Blank Tape"));
    REQUIRE(blank);
    REQUIRE(blank->menu());
    CHECK(blank->isEnabled());
    QStringList labels;
    for (QAction* action : blank->menu()->actions()) {
        labels << action->text();
    }
    CHECK(labels == QStringList{QStringLiteral("C15"),
                                QStringLiteral("C30")});
}

TEST_CASE("A blank tape is made, then inserted stopped at the start, then recent",
          "[cassette][deck][blank]") {
    Deck d;
    d.cassette.create_tape(QStringLiteral("C30"), d.dir.filePath(QStringLiteral("Mine")));
    REQUIRE(wait_until([&] { return d.cassette.deck().tape_inserted; }));
    CHECK(d.cassette.deck().tape.name == QStringLiteral("Mine.uef"));
    CHECK(d.cassette.deck().transport == DeckState::Transport::stopped);
    CHECK(d.cassette.deck().position_seconds == 0.0);
    REQUIRE(wait_until([&] { return !d.settings.recent_tapes().isEmpty(); }));
    CHECK(d.settings.recent_tapes().front() == d.dir.filePath(QStringLiteral("Mine.uef")));
    // Recording stays the user's choice.
    CHECK(d.pressed().empty());
}

TEST_CASE("A blank tape the server refuses leads with the kind's sentence, its words beneath",
          "[cassette][deck][blank]") {
    Deck d;
    d.cassette.create_tape(QStringLiteral("C30"), d.dir.filePath(QStringLiteral("Mine.ssd")));
    REQUIRE(wait_until([&] { return !d.row.message_text().isEmpty(); }));
    CHECK(d.row.message_text() == QStringLiteral("That name must end in .uef for a tape."));
    CHECK(d.row.message().detail == QStringLiteral("a blank tape must end in .uef"));
    CHECK_FALSE(d.cassette.deck().tape_inserted);
}

TEST_CASE("The tape's menu copies its path and opens its folder where it is here",
          "[cassette][deck]") {
    Deck d;
    CHECK(d.row.make_path_menu() == nullptr);
    const QString path = d.tape_file(QStringLiteral("Elite.uef"));
    d.row.drop_files({path});
    REQUIRE(wait_until([&] { return d.cassette.deck().tape_inserted; }));
    std::unique_ptr<QMenu> menu(d.row.make_path_menu());
    REQUIRE(menu);
    QAction* copy = action_named(menu.get(), QStringLiteral("Copy Path"));
    REQUIRE(copy);
    copy->trigger();
    CHECK(QApplication::clipboard()->text() == path);
    QAction* reveal = action_named(menu.get(), QStringLiteral("Open Containing Folder"));
    REQUIRE(reveal);
    CHECK(reveal->isEnabled());
}

TEST_CASE("Nothing on the deck takes the keyboard from the machine", "[cassette][deck][focus]") {
    Deck d;
    d.load();
    for (QWidget* widget : d.row.findChildren<QWidget*>()) {
        INFO(widget->metaObject()->className());
        CHECK(widget->focusPolicy() == Qt::NoFocus);
    }
}

namespace {

struct Storage {
    FakeServer server;
    SessionDiscs discs;
    SessionCassette cassette;
    QTemporaryDir dir;
    ClientSettings settings{dir.filePath(QStringLiteral("Beebium.conf"))};
    std::unique_ptr<StorageSidebar> sidebar;
    Storage(bool controller, bool cassette_interface) {
        server.disc.has_controller = controller;
        server.cassette.has_interface = cassette_interface;
        sidebar = std::make_unique<StorageSidebar>(discs, &settings, [] { return true; });
        sidebar->set_cassette(cassette);
        sidebar->resize(280, 600);
        sidebar->show();
        discs.start(channel_to(server));
        cassette.start(channel_to(server));
        REQUIRE(wait_until([&] { return discs.loaded() && cassette.deck().known; }));
        QCoreApplication::processEvents();
    }
    ~Storage() {
        sidebar.reset();
        cassette.stop();
        discs.stop();
    }
};

}  // namespace

TEST_CASE("The cassette deck sits above the floppy drives", "[cassette][sidebar]") {
    Storage s(true, true);
    REQUIRE(s.sidebar->deck_shown());
    CassetteDeckRow* deck = s.sidebar->cassette_deck();
    REQUIRE(deck);
    REQUIRE(wait_until([&] { return deck->isVisible() && !s.sidebar->rows().empty(); }));
    DriveRow* drive = s.sidebar->rows().front();
    REQUIRE(wait_until([&] { return drive->isVisible(); }));
    CHECK(deck->mapTo(s.sidebar.get(), QPoint(0, 0)).y() <
          drive->mapTo(s.sidebar.get(), QPoint(0, 0)).y());
    CHECK(s.sidebar->status_text().isEmpty());
}

TEST_CASE("An empty deck's Browse sits in the drives' Browse column, at their size",
          "[cassette][sidebar]") {
    Storage s(true, true);
    CassetteDeckRow* deck = s.sidebar->cassette_deck();
    REQUIRE(wait_until([&] { return deck->isVisible() && !s.sidebar->rows().empty(); }));
    DriveRow* drive = s.sidebar->rows().front();
    REQUIRE(wait_until([&] { return drive->isVisible(); }));
    QCoreApplication::processEvents();
    QToolButton* tape = deck->browse_button();
    QToolButton* disc = drive->browse_button();
    REQUIRE(tape->isVisibleTo(s.sidebar.get()));
    const QRect tape_rect(tape->mapTo(s.sidebar.get(), QPoint(0, 0)), tape->size());
    const QRect disc_rect(disc->mapTo(s.sidebar.get(), QPoint(0, 0)), disc->size());
    CHECK(tape_rect.left() == disc_rect.left());
    CHECK(tape_rect.size() == disc_rect.size());
}

TEST_CASE("A model without a cassette interface has no deck, not a disabled one",
          "[cassette][sidebar]") {
    Storage s(true, false);
    CHECK_FALSE(s.sidebar->deck_shown());
    CHECK_FALSE(s.sidebar->cassette_deck()->isVisibleTo(s.sidebar.get()));
    CHECK(s.sidebar->rows().size() == 2);
}

TEST_CASE("A deck without a disc controller is still storage; neither says there is none",
          "[cassette][sidebar]") {
    {
        Storage s(false, true);
        CHECK(s.sidebar->status_text().isEmpty());
        CHECK(s.sidebar->cassette_deck()->isVisibleTo(s.sidebar.get()));
    }
    {
        Storage s(false, false);
        CHECK(s.sidebar->status_text() == QStringLiteral("No Storage Devices"));
    }
}

namespace {

// An input that prefers `rate`, `channels` and `sample`, and takes whatever
// `takes` allows besides.
AudioInputDevice input(int rate, int channels, AudioInputDevice::Sample sample,
                       std::function<bool(int, int, AudioInputDevice::Sample)> takes = {}) {
    AudioInputDevice device;
    device.id = "dev";
    device.name = QStringLiteral("USB Audio CODEC Analog Stereo");
    device.preferred_rate = rate;
    device.preferred_channels = channels;
    device.preferred_sample = sample;
    device.supports = [=](int r, int c, AudioInputDevice::Sample s) {
        if (r == rate && c == channels && s == sample) {
            return true;
        }
        return takes ? takes(r, c, s) : false;
    };
    return device;
}

}  // namespace

TEST_CASE("A device's own rate and format go to the stream, one channel taken of two",
          "[cassette][live]") {
    const auto stereo = live_input_format(input(48000, 2, AudioInputDevice::Sample::int16));
    REQUIRE(stereo);
    CHECK(stereo->sample_rate == 48000);
    CHECK(stereo->sample == LiveInputFormat::Sample::s16);
    CHECK(stereo->channels == 2);
    CHECK(stereo->channel == QStringLiteral("left"));  // the default
    CHECK(stereo->device_name == QStringLiteral("USB Audio CODEC Analog Stereo"));
    CHECK(stereo->bytes_per_frame() == 4);
    const auto right =
        live_input_format(input(48000, 2, AudioInputDevice::Sample::int16), QStringLiteral("right"));
    REQUIRE(right);
    CHECK(right->channel == QStringLiteral("right"));
    const auto mono = live_input_format(input(44100, 1, AudioInputDevice::Sample::f32));
    REQUIRE(mono);
    CHECK(mono->sample == LiveInputFormat::Sample::f32);
    CHECK(mono->channels == 1);
    CHECK(mono->channel.isEmpty());
    CHECK(mono->bytes_per_frame() == 4);
}

TEST_CASE("A device in another sample format is asked for float, then 16-bit; none is no stream",
          "[cassette][live]") {
    using Sample = AudioInputDevice::Sample;
    const auto takes_float = [](int, int, Sample s) { return s == Sample::f32; };
    const auto takes_s16 = [](int, int, Sample s) { return s == Sample::int16; };
    CHECK(live_input_format(input(48000, 2, Sample::int32, takes_float))->sample ==
          LiveInputFormat::Sample::f32);
    CHECK(live_input_format(input(48000, 2, Sample::uint8, takes_s16))->sample ==
          LiveInputFormat::Sample::s16);
    CHECK_FALSE(live_input_format(input(48000, 2, Sample::int32)));
    // More than two channels: two, if the device gives two.
    const auto six = live_input_format(input(48000, 6, Sample::f32, [](int, int c, Sample s) {
        return c == 2 && s == Sample::f32;
    }));
    REQUIRE(six);
    CHECK(six->channels == 2);
    // Rates the server does not take.
    CHECK_FALSE(live_input_format(input(4000, 1, Sample::int16)));
    CHECK_FALSE(live_input_format(input(384000, 1, Sample::int16)));
}

TEST_CASE("Captured bytes go out in 10 ms chunks of whole frames", "[cassette][live]") {
    LiveInputFormat format;
    format.sample_rate = 48000;
    format.sample = LiveInputFormat::Sample::s16;
    format.channels = 2;
    LiveChunker chunker(format);
    CHECK(chunker.chunk_bytes() == 480 * 4);
    CHECK(chunker.feed(QByteArray(1000, 'a')).empty());
    const auto chunks = chunker.feed(QByteArray(3000, 'b'));
    REQUIRE(chunks.size() == 2);
    CHECK(chunks[0].size() == 1920);
    CHECK(chunks[0].left(1000) == QByteArray(1000, 'a'));
    CHECK(chunks[1] == QByteArray(1920, 'b'));
    // 4000 - 3840 = 160 held; a partial frame is not sent at the end.
    chunker.feed(QByteArray(2, 'c'));
    CHECK(chunker.rest().size() == 160);
    CHECK(chunker.rest().isEmpty());
}

namespace {

LiveInputFormat stereo_s16(const char* name = "Line In") {
    LiveInputFormat format;
    format.sample_rate = 44100;
    format.sample = LiveInputFormat::Sample::s16;
    format.channels = 2;
    format.channel = QStringLiteral("right");
    format.device_name = QString::fromLatin1(name);
    return format;
}

}  // namespace

TEST_CASE("A live stream puts the live tape in, stopped; its samples go; closing it ejects",
          "[cassette][live]") {
    Connected c;
    std::optional<LiveSummary> ended;
    QObject::connect(&c.cassette, &SessionCassette::live_ended,
                     [&](const LiveSummary& summary) { ended = summary; });
    c.cassette.start_live(stereo_s16());
    REQUIRE(wait_until([&] { return c.deck().tape_inserted; }));
    CHECK(c.deck().live());
    CHECK(c.deck().tape.name == QStringLiteral("Line In"));
    CHECK(c.deck().transport == DeckState::Transport::stopped);
    {
        std::lock_guard lock(c.server.cassette.calls_mutex);
        REQUIRE(c.server.cassette.live_formats.size() == 1);
        const auto& sent = c.server.cassette.live_formats[0];
        CHECK(sent.sample_rate() == 44100);
        CHECK(sent.sample_format() == beebium::AUDIO_SAMPLE_FORMAT_S16);
        CHECK(sent.channels() == 2);
        CHECK(sent.channel() == "right");
        CHECK(sent.device_name() == "Line In");
    }
    CHECK(c.cassette.streaming());
    c.cassette.push_live(QByteArray(1764, '\x01'));
    c.cassette.push_live(QByteArray(1764, '\x02'));
    REQUIRE(wait_until([&] { return c.server.cassette.live_bytes_taken() == 3528; }));
    c.cassette.finish_live();
    CHECK(c.cassette.live_finishing());
    REQUIRE(wait_until([&] { return ended.has_value(); }));
    CHECK(ended->outcome.ok);
    CHECK(ended->samples_received == 1764);
    CHECK_FALSE(c.cassette.streaming());
    REQUIRE(wait_until([&] { return !c.deck().tape_inserted; }));
    std::lock_guard lock(c.server.cassette.calls_mutex);
    CHECK(c.server.cassette.live_closed_by_client);
}

TEST_CASE("A live stream onto an occupied deck ends with the server's sentence", "[cassette][live]") {
    Connected c;
    c.insert(QStringLiteral("/tmp/Elite.uef"));
    std::optional<LiveSummary> ended;
    QObject::connect(&c.cassette, &SessionCassette::live_ended,
                     [&](const LiveSummary& summary) { ended = summary; });
    c.cassette.start_live(stereo_s16());
    // The refusal is heard at the next write, as the capture's next chunk.
    REQUIRE(wait_until([&] {
        c.cassette.push_live(QByteArray(1764, '\0'));
        return ended.has_value();
    }));
    CHECK_FALSE(ended->outcome.ok);
    CHECK(ended->outcome.kind == beebium::CASSETTE_ERROR_KIND_DECK_OCCUPIED);
    CHECK(ended->outcome.message ==
          QStringLiteral("The cassette deck already holds Elite.uef; eject it before playing a live input."));
    CHECK_FALSE(c.cassette.streaming());
}

TEST_CASE("A live tape's ring is the deck's, and the connection's end is the stream's",
          "[cassette][live]") {
    Connected c;
    c.cassette.start_live(stereo_s16());
    REQUIRE(wait_until([&] { return c.deck().live(); }));
    c.server.cassette.set_live_ring(0.42, 3, 7);
    REQUIRE(wait_until([&] { return c.deck().live_overruns == 3; }));
    CHECK(c.deck().live_ring_fill == 0.42);
    CHECK(c.deck().live_underruns == 7);
    bool ended = false;
    QObject::connect(&c.cassette, &SessionCassette::live_ended, [&] { ended = true; });
    c.cassette.stop();
    CHECK_FALSE(c.cassette.streaming());
    QCoreApplication::processEvents();
    CHECK_FALSE(ended);  // cancelled with the connection: no summary to give
}

namespace {

// A capture that opens whatever it is asked to, and gives what the test
// hands it, as an input's samples would come.
class FakeCapture : public LiveCapture {
public:
    bool refuse = false;
    std::optional<LiveInputFormat> started;
    bool running = false;
    bool start(const AudioInputDevice& device, const LiveInputFormat& format,
               QString* refusal) override {
        if (refuse) {
            *refusal = QStringLiteral("The audio input %1 could not be opened.").arg(device.name);
            return false;
        }
        started = format;
        running = true;
        return true;
    }
    void stop() override { running = false; }
    bool capturing() const override { return running; }
    void give(const QByteArray& samples) { Q_EMIT chunk(samples); }
    // The input stops under the capture, as the host reports it.
    void lose(LiveCapture::Loss loss) {
        running = false;
        Q_EMIT lost(loss);
    }
};

struct LiveDeck : Deck {
    FakeCapture* capture = new FakeCapture;
    std::vector<AudioInputDevice> inputs{input(48000, 2, AudioInputDevice::Sample::int16),
                                         input(44100, 1, AudioInputDevice::Sample::f32)};
    LiveDeck() {
        inputs[1].id = "mic";
        inputs[1].name = QStringLiteral("Built-in Microphone");
        row.set_audio_inputs([this] { return inputs; });
        row.set_capture(capture);
    }
};

}  // namespace

TEST_CASE("The Input Device menu lists the host's inputs by name; a stereo one offers either channel",
          "[cassette][deck][live]") {
    LiveDeck d;
    Q_EMIT d.row.browse_menu()->aboutToShow();
    QAction* live = action_named(d.row.browse_menu(), QStringLiteral("Input Device"));
    REQUIRE(live);
    REQUIRE(live->menu());
    QAction* stereo = action_named(live->menu(), QStringLiteral("USB Audio CODEC Analog Stereo"));
    REQUIRE(stereo);
    REQUIRE(stereo->menu());
    CHECK(action_named(stereo->menu(), QStringLiteral("Left Channel")));
    QAction* right = action_named(stereo->menu(), QStringLiteral("Right Channel"));
    REQUIRE(right);
    QAction* mic = action_named(live->menu(), QStringLiteral("Built-in Microphone"));
    REQUIRE(mic);
    CHECK_FALSE(mic->menu());
    right->trigger();
    REQUIRE(d.capture->started);
    CHECK(d.capture->started->channel == QStringLiteral("right"));
    REQUIRE(wait_until([&] { return d.cassette.deck().live(); }));
    std::lock_guard lock(d.server.cassette.calls_mutex);
    REQUIRE(d.server.cassette.live_formats.size() == 1);
    CHECK(d.server.cassette.live_formats[0].sample_rate() == 48000);
    CHECK(d.server.cassette.live_formats[0].channel() == "right");
    CHECK(d.server.cassette.live_formats[0].device_name() == "USB Audio CODEC Analog Stereo");
}

TEST_CASE("With no audio inputs the menu says so", "[cassette][deck][live]") {
    LiveDeck d;
    d.inputs.clear();
    Q_EMIT d.row.browse_menu()->aboutToShow();
    QAction* live = action_named(d.row.browse_menu(), QStringLiteral("Input Device"));
    REQUIRE(live);
    QAction* none = action_named(live->menu(), QStringLiteral("No audio inputs"));
    REQUIRE(none);
    CHECK_FALSE(none->isEnabled());
}

TEST_CASE("A live tape plays and stops, but cannot be wound, sought or recorded on; no ring shows",
          "[cassette][deck][live]") {
    LiveDeck d;
    d.row.choose_live_input(d.inputs[1], {});
    REQUIRE(wait_until([&] { return d.cassette.deck().live(); }));
    CHECK(d.row.name_text() == QStringLiteral("Built-in Microphone"));
    CHECK(d.row.metadata_text() == QStringLiteral("LIVE - 44.1 kHz"));
    CHECK(d.row.state_text() == QStringLiteral("Stopped"));
    CHECK(d.row.counter_text() == QStringLiteral("0:00"));
    CHECK_FALSE(d.row.slider()->isVisibleTo(&d.row));
    CHECK(d.row.key(CassetteKey::play)->isEnabled());
    for (CassetteKey key : {CassetteKey::rewind, CassetteKey::fast_forward, CassetteKey::seek,
                            CassetteKey::record}) {
        CHECK_FALSE(d.row.key(key)->isEnabled());
    }
    CHECK(d.row.key(CassetteKey::record)->toolTip() ==
          QStringLiteral("A live input plays as it comes, so it cannot be wound, sought or recorded on"));
    // The ring's fill and counts are the server's to report, not the deck's
    // to show: they are not actionable.
    CHECK_FALSE(d.row.findChild<QLabel*>(QStringLiteral("liveRing")));
    d.server.cassette.set_live_ring(0.42, 3, 7);
    REQUIRE(wait_until([&] { return d.cassette.deck().live_underruns == 7; }));
    for (const QLabel* label : d.row.findChildren<QLabel*>()) {
        if (label->isVisibleTo(&d.row)) {
            CHECK_FALSE(label->text().contains(QStringLiteral("42")));
        }
    }
    d.row.key(CassetteKey::play)->click();
    REQUIRE(wait_until([&] { return d.row.state_text() == QStringLiteral("Playing, motor off"); }));
}

namespace {

// A second of the server's status, with these counts since the stream
// began, as the deck takes it.
void status_second(LiveDeck& d, std::uint64_t overruns, std::uint64_t underruns) {
    d.server.cassette.set_live_ring(0.5, overruns, underruns);
    REQUIRE(wait_until([&] {
        return d.cassette.deck().live_overruns == overruns &&
               d.cassette.deck().live_underruns == underruns;
    }));
    d.row.take_status_second();
}

}  // namespace

TEST_CASE("A live input starved for three seconds says so once, with the silence made up",
          "[cassette][deck][live]") {
    LiveDeck d;
    d.row.choose_live_input(d.inputs[1], {});  // 44.1 kHz
    REQUIRE(wait_until([&] { return d.cassette.deck().live(); }));
    const QString starved = QStringLiteral(
        "The live input is not keeping up with the Beeb; some of the tape is being made up as silence.");
    status_second(d, 0, 0);
    status_second(d, 0, 4410);
    status_second(d, 0, 8820);
    CHECK(d.row.message_text().isEmpty());
    status_second(d, 0, 35280);
    CHECK(d.row.message_text() == starved);
    CHECK(d.row.message_detail_text() == QStringLiteral("Made up 0.8 s of silence since the stream began."));
    CHECK(d.row.message().kind == CassetteMessage::Kind::failure);
    CHECK(d.row.copy_button()->isVisibleTo(&d.row));
    CHECK(d.row.dismiss_button()->isVisibleTo(&d.row));
    // Going on, it is not stated again: the counts stand as they were.
    status_second(d, 0, 44100);
    status_second(d, 0, 88200);
    CHECK(d.row.message_detail_text() == QStringLiteral("Made up 0.8 s of silence since the stream began."));
    // Dismissed, it stays away while the starving goes on.
    d.row.dismiss_button()->click();
    for (std::uint64_t n = 3; n < 8; ++n) {
        status_second(d, 0, 88200 * n);
    }
    CHECK(d.row.message_text().isEmpty());
    // The other condition is told, in its own sentence.
    status_second(d, 100, 88200 * 8);
    status_second(d, 1204, 88200 * 9);
    status_second(d, 2048, 88200 * 10);
    CHECK(d.row.message_text() ==
          QStringLiteral("The live input is arriving faster than the Beeb can take it; some of the tape "
                         "is being dropped."));
    // The tape's end takes it away, as any failure on the tape.
    d.row.key(CassetteKey::eject)->click();
    REQUIRE(wait_until([&] { return !d.cassette.deck().tape_inserted; }));
    CHECK(d.row.message_text().isEmpty());
}

TEST_CASE("A device change under the stream ends it at once and says so, over a starve",
          "[cassette][deck][live]") {
    LiveDeck d;
    d.row.choose_live_input(d.inputs[1], {});  // Built-in Microphone, 44.1 kHz float mono
    REQUIRE(wait_until([&] { return d.cassette.deck().live(); }));
    // The starve the change causes, two seconds in.
    status_second(d, 0, 0);
    status_second(d, 0, 4410);
    status_second(d, 0, 8820);
    // The host now gives the microphone in another format.
    d.inputs[1] = input(48000, 2, AudioInputDevice::Sample::int16);
    d.inputs[1].id = "mic";
    d.inputs[1].name = QStringLiteral("Built-in Microphone");
    d.capture->lose(LiveCapture::Loss::changed);
    const QString changed = QStringLiteral(
        "The input device changed while the live tape was playing; choose it again from Input Device.");
    CHECK(d.row.message_text() == changed);
    // The format it had, and the one it now has.
    CHECK(d.row.message_detail_text() ==
          QStringLiteral("Built-in Microphone: 44100 Hz, 1 channel, 32-bit float, "
                         "now 48000 Hz, 2 channels, 16-bit"));
    // Cancelled, not ended gracefully: nothing left is worth playing out.
    CHECK_FALSE(d.cassette.streaming());
    // The starve's third second, the same second, does not take its place.
    d.server.cassette.set_live_ring(0.0, 0, 13230);
    d.row.take_status_second();
    CHECK(d.row.message_text() == changed);
    // The server lets the tape go, and the message outlives it.
    REQUIRE(wait_until([&] { return !d.cassette.deck().tape_inserted; }));
    {
        std::lock_guard lock(d.server.cassette.calls_mutex);
        CHECK_FALSE(d.server.cassette.live_closed_by_client);
    }
    CHECK(d.row.message_text() == changed);
    CHECK(d.row.copy_button()->isVisibleTo(&d.row));
    // The next pick starts clean: no message, and no starve carried over.
    d.row.choose_live_input(d.inputs[1], {});
    CHECK(d.row.message_text().isEmpty());
    REQUIRE(wait_until([&] { return d.cassette.deck().live(); }));
    status_second(d, 0, 0);
    status_second(d, 0, 100);
    status_second(d, 0, 200);
    CHECK(d.row.message_text().isEmpty());
    status_second(d, 0, 300);
    CHECK_FALSE(d.row.message_text().isEmpty());
}

TEST_CASE("A device change the host lists no new format for names only the format it had",
          "[cassette][deck][live]") {
    LiveDeck d;
    d.row.choose_live_input(d.inputs[1], {});
    REQUIRE(wait_until([&] { return d.cassette.deck().live(); }));
    // Stopped with an error, but listed as it was: no new format to tell.
    d.capture->lose(LiveCapture::Loss::changed);
    CHECK(d.row.message_detail_text() ==
          QStringLiteral("Built-in Microphone: 44100 Hz, 1 channel, 32-bit float"));
    // Nor when it gives nothing the deck takes.
    d.row.choose_live_input(d.inputs[1], {});
    REQUIRE(wait_until([&] { return d.cassette.deck().live(); }));
    d.inputs[1] = input(48000, 1, AudioInputDevice::Sample::unknown);
    d.inputs[1].id = "mic";
    d.inputs[1].name = QStringLiteral("Built-in Microphone");
    d.capture->lose(LiveCapture::Loss::changed);
    CHECK(d.row.message_detail_text() ==
          QStringLiteral("Built-in Microphone: 44100 Hz, 1 channel, 32-bit float"));
}

TEST_CASE("A device disconnected under the stream ends it and names the device",
          "[cassette][deck][live]") {
    LiveDeck d;
    d.row.choose_live_input(d.inputs[0], QStringLiteral("right"));
    REQUIRE(wait_until([&] { return d.cassette.deck().live(); }));
    d.capture->lose(LiveCapture::Loss::disconnected);
    CHECK(d.row.message_text() ==
          QStringLiteral("The input device was disconnected while the live tape was playing."));
    CHECK(d.row.message_detail_text() == QStringLiteral("USB Audio CODEC Analog Stereo"));
    CHECK_FALSE(d.cassette.streaming());
    REQUIRE(wait_until([&] { return !d.cassette.deck().tape_inserted; }));
    CHECK_FALSE(d.row.message_text().isEmpty());
}

TEST_CASE("A new live stream starts clean", "[cassette][deck][live]") {
    LiveDeck d;
    d.row.choose_live_input(d.inputs[1], {});
    REQUIRE(wait_until([&] { return d.cassette.deck().live(); }));
    status_second(d, 0, 0);
    status_second(d, 0, 100);
    status_second(d, 0, 200);
    d.row.key(CassetteKey::eject)->click();
    REQUIRE(wait_until([&] { return !d.cassette.deck().tape_inserted && !d.cassette.streaming(); }));
    d.row.choose_live_input(d.inputs[1], {});
    REQUIRE(wait_until([&] { return d.cassette.deck().live(); }));
    // Two seconds of the old stream's growth do not count towards this one's,
    // and its first second, counts and all, is only the baseline.
    status_second(d, 0, 50);
    status_second(d, 0, 60);
    CHECK(d.row.message_text().isEmpty());
    status_second(d, 0, 70);
    CHECK(d.row.message_text().isEmpty());
    status_second(d, 0, 80);
    CHECK_FALSE(d.row.message_text().isEmpty());
}

TEST_CASE("A live tape shows its input's level where a file tape has its timeline",
          "[cassette][deck][live]") {
    LiveDeck d;
    REQUIRE(d.row.level_meter());
    CHECK_FALSE(d.row.level_meter()->isVisibleTo(&d.row));
    d.row.choose_live_input(d.inputs[1], {});  // 44.1 kHz float mono
    REQUIRE(wait_until([&] { return d.cassette.deck().live(); }));
    CHECK(d.row.level_meter()->isVisibleTo(&d.row));
    CHECK_FALSE(d.row.slider()->isVisibleTo(&d.row));
    CHECK(d.row.level_meter()->toolTip() ==
          QStringLiteral("The level of the live input, in decibels. Keep the held peak near the tick; "
                         "turn the source down if the red mark appears."));
    // Fed from the capture: a click at full scale is not clipping; a run is.
    const float click[] = {0.25F, -1.0F, 0.5F};
    d.capture->give(QByteArray(reinterpret_cast<const char*>(click), sizeof click));
    CHECK_FALSE(d.row.level_clip_lit());
    // A run cut short by a new stream is not carried into it.
    const float tail[] = {0.25F, 1.0F, 1.0F};
    d.capture->give(QByteArray(reinterpret_cast<const char*>(tail), sizeof tail));
    d.row.choose_live_input(d.inputs[1], {});
    const float head[] = {1.0F, 0.5F};
    d.capture->give(QByteArray(reinterpret_cast<const char*>(head), sizeof head));
    CHECK_FALSE(d.row.level_clip_lit());
    const float run[] = {0.25F, 1.0F, 1.0F, 1.0F, 0.5F};
    d.capture->give(QByteArray(reinterpret_cast<const char*>(run), sizeof run));
    CHECK(d.row.level_clip_lit());
}

namespace {

bool close_to(const QColor& a, const QColor& b) {
    return std::abs(a.red() - b.red()) <= 8 && std::abs(a.green() - b.green()) <= 8 &&
           std::abs(a.blue() - b.blue()) <= 8;
}

bool any_pixel(const QImage& image, const QRect& rect, const std::function<bool(QColor)>& test) {
    for (int y = rect.top(); y <= rect.bottom(); ++y) {
        for (int x = rect.left(); x <= rect.right(); ++x) {
            if (test(image.pixelColor(x, y))) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace

TEST_CASE("The meter draws its tick and held peak, and its clip mark only while lit",
          "[cassette][deck][live]") {
    LiveDeck d;
    d.row.choose_live_input(d.inputs[1], {});  // float mono
    REQUIRE(wait_until([&] { return d.cassette.deck().live(); }));
    LiveLevelMeter* meter = d.row.level_meter();
    // Laid out as the row lays it out, before anything is drawn.
    d.row.resize(260, d.row.sizeHint().height());
    d.row.show();
    REQUIRE(wait_until([&] { return meter->width() > 100; }));
    const QColor ink = meter->palette().color(QPalette::Active, QPalette::WindowText);
    const QColor red(0xd7, 0x26, 0x1e);
    const auto drawn = [&] {
        QImage image(meter->size(), QImage::Format_ARGB32);
        image.fill(Qt::transparent);
        meter->render(&image, QPoint(), QRegion(), QWidget::DrawChildren);
        return image;
    };
    // The tick, beneath the bar at the target level.
    QImage image = drawn();
    CHECK(close_to(image.pixelColor(meter->tick_rect().topLeft()), ink));
    CHECK(meter->x_of(METER_TARGET_DB) - meter->x_of(METER_FLOOR_DB) ==
          std::lround(0.8 * (meter->bar_rect().width() - 1)));
    // Nothing held yet: nothing above the bar.
    CHECK_FALSE(any_pixel(image, QRect(0, 0, meter->bar_rect().width(), 1),
                          [&](QColor c) { return c.alpha() > 0; }));
    // A chunk at -24 dB holds its peak there, standing above the bar.
    const float quiet[] = {0.0631F, -0.0631F};
    d.capture->give(QByteArray(reinterpret_cast<const char*>(quiet), sizeof quiet));
    image = drawn();
    CHECK(close_to(image.pixelColor(meter->x_of(-24.0), 0), ink));
    // The clip mark, unlit, is not drawn at all: not grey, simply absent.
    CHECK_FALSE(any_pixel(image, meter->clip_rect(), [](QColor c) { return c.alpha() > 0; }));
    // Sustained clipping that straddles two capture chunks.
    const float clipping_tail[] = {0.5F, 1.0F, 1.0F};
    const float clipping_head[] = {1.0F, 0.5F};
    d.capture->give(QByteArray(reinterpret_cast<const char*>(clipping_tail), sizeof clipping_tail));
    CHECK_FALSE(d.row.level_clip_lit());
    d.capture->give(QByteArray(reinterpret_cast<const char*>(clipping_head), sizeof clipping_head));
    CHECK(d.row.level_clip_lit());
    image = drawn();
    CHECK(any_pixel(image, meter->clip_rect(), [&](QColor c) { return c.alpha() > 200 && close_to(c, red); }));
}

TEST_CASE("A file tape has its timeline and no level meter", "[cassette][deck][live]") {
    Deck d;
    d.load();
    REQUIRE(wait_until([&] { return d.row.slider()->isVisibleTo(&d.row); }));
    CHECK_FALSE(d.row.level_meter()->isVisibleTo(&d.row));
}

TEST_CASE("The input's samples go to the stream in whole 10 ms chunks", "[cassette][deck][live]") {
    LiveDeck d;
    d.row.choose_live_input(d.inputs[1], {});  // 44.1 kHz float mono: 441 frames of 4 bytes
    REQUIRE(wait_until([&] { return d.cassette.deck().live(); }));
    d.capture->give(QByteArray(1000, '\x01'));
    d.capture->give(QByteArray(1000, '\x02'));
    REQUIRE(wait_until([&] { return d.server.cassette.live_bytes_taken() == 1764; }));
    QCoreApplication::processEvents();
    CHECK(d.server.cassette.live_bytes_taken() == 1764);
}

TEST_CASE("Ejecting this client's live input ends its stream, and the deck lets the tape go",
          "[cassette][deck][live]") {
    LiveDeck d;
    d.row.choose_live_input(d.inputs[1], {});
    REQUIRE(wait_until([&] { return d.cassette.deck().live(); }));
    CHECK(d.row.key(CassetteKey::eject)->toolTip() == QStringLiteral("End the live input"));
    d.row.key(CassetteKey::eject)->click();
    CHECK_FALSE(d.capture->running);
    REQUIRE(wait_until([&] { return !d.cassette.deck().tape_inserted; }));
    REQUIRE(wait_until([&] { return !d.cassette.streaming(); }));
    // The stream's close, not EjectTape.
    CHECK(d.pressed().empty());
    std::lock_guard lock(d.server.cassette.calls_mutex);
    CHECK(d.server.cassette.live_closed_by_client);
}

TEST_CASE("An input that will not open says so, and no stream begins", "[cassette][deck][live]") {
    LiveDeck d;
    d.capture->refuse = true;
    d.row.choose_live_input(d.inputs[1], {});
    CHECK(d.row.message_text() == QStringLiteral("The audio input Built-in Microphone could not be opened."));
    CHECK_FALSE(d.cassette.streaming());
}

TEST_CASE("A live input onto an occupied deck shows the server's sentence and offers Eject",
          "[cassette][deck][live]") {
    LiveDeck d;
    d.load();
    d.row.choose_live_input(d.inputs[1], {});
    REQUIRE(wait_until([&] {
        d.capture->give(QByteArray(1764, '\0'));
        return !d.row.message_text().isEmpty();
    }));
    CHECK(d.row.message_text() ==
          QStringLiteral("The cassette deck already holds Elite.uef; eject it before playing a live input."));
    CHECK(d.row.eject_offer()->isVisibleTo(&d.row));
    CHECK_FALSE(d.capture->running);
}
