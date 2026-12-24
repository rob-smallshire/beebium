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

// The AMX Mouse (#211): the quadrature engine, the wiring that puts it on the
// User Port's pins, and the extension, up to the AMX ROM reading it.

#include "AmxMouseExtension.hpp"
#include "test_temp_paths.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <beebium/Machines.hpp>
#include <beebium/PacingClock.hpp>
#include <beebium/PlatformSleep.hpp>
#include <beebium/SleepQuantum.hpp>
#include <beebium/UserViaPeripheral.hpp>
#include <beebium/disc/DiscLoader.hpp>
#include <beebium/extension/AttachmentPlan.hpp>
#include <beebium/extension/ExtensionContext.hpp>
#include <beebium/extension/PluginLoader.hpp>
#include <beebium/extension/PointingDeviceRegistry.hpp>
#include <beebium/extension/UserPort.hpp>
#include <beebium/pointing/PointerFollower.hpp>
#include <beebium/pointing/PointerTrace.hpp>
#include <beebium/devices/PalpromCarrier.hpp>
#include <beebium/server/LibraryLoader.hpp>
#include <beebium/server/PointerTraceHeader.hpp>

#include "pointer_trace_replay.hpp"
#include "test_keyboard_helpers.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <sstream>
#include <utility>
#include <vector>

using namespace beebium;

namespace {

constexpr uint16_t REG_ORB = 0x0;
constexpr uint16_t REG_PCR = 0xC;
constexpr uint16_t REG_IFR = 0xD;
constexpr uint8_t IFR_CB1 = 0x10;
constexpr uint8_t IFR_CB2 = 0x08;
constexpr int TICKS_PER_COUNT = 2048;
// The longest a count takes: one owed alone.
constexpr int LONGEST_COUNT = static_cast<int>(QuadratureEngine::PACE_TICKS);

const std::filesystem::path ROM_DIRPATH = BEEBIUM_ROM_DIR;
const std::filesystem::path ASSETS_DIRPATH = BEEBIUM_TEST_ASSETS_DIR;

// The levels of one axis's pair as the guest sees them, as "pulse,level".
using Pair = std::pair<int, int>;

// Every change of an axis's pair while it works off `dx`, `dy`.
std::vector<Pair> trace(bool x_axis, int dx, int dy) {
    QuadratureEngine engine;
    const auto& wiring = AMX_POINTER_WIRING;
    auto pair = [&] {
        const uint8_t pins = wiring.port_b(engine);
        return x_axis ? Pair{wiring.cb1(engine), (pins & 0x01) ? 1 : 0}
                      : Pair{wiring.cb2(engine), (pins & 0x04) ? 1 : 0};
    };
    std::vector<Pair> seen{pair()};
    engine.request(dx, dy);
    for (int i = 0; i < 2 * LONGEST_COUNT; ++i) {
        engine.tick();
        if (pair() != seen.back()) seen.push_back(pair());
    }
    return seen;
}

// A user VIA with the mouse in its port, ticked directly.
struct ViaRig {
    UserViaPeripheral peripheral;
    UserPort port{peripheral};
    Via6522 via;
    AmxMouseExtension mouse;

    ViaRig() {
        via.set_peripheral(&peripheral);
        ExtensionContext ctx(nullptr, &port);
        mouse.init(ctx);
        run(4);
    }

    void run(int ticks) {
        for (int i = 0; i < ticks; ++i) {
            via.tick_rising();
            via.tick_falling();
        }
    }

    // Ticks until `flag` is raised; false if it is not within two counts.
    bool run_to_flag(uint8_t flag) {
        for (int i = 0; i < 2 * LONGEST_COUNT; ++i) {
            run(1);
            if (via.read(REG_IFR) & flag) return true;
        }
        return false;
    }
};

std::vector<uint8_t> load_rom(std::string_view filename) {
    std::ifstream file(ROM_DIRPATH / filename, std::ios::binary);
    if (!file) throw std::runtime_error("Failed to open ROM: " + std::string(filename));
    return {std::istreambuf_iterator<char>(file), {}};
}

bool beebasm_available() {
    return std::system("beebasm --help >/dev/null 2>&1") == 0;
}

// A disc that boots into tests/assets/pointing/read_mouse.asm.
std::filesystem::path make_read_mouse_disc() {
    const auto ssd_filepath = beebium::test::unique_temp_path("beebium_read_mouse_", ".ssd");
    const std::string command =
        "beebasm -i " + (ASSETS_DIRPATH / "pointing" / "read_mouse.asm").string() + " -do " +
        ssd_filepath.string() + " -boot PROG -title MOUSE >/dev/null 2>&1";
    REQUIRE(std::system(command.c_str()) == 0);
    return ssd_filepath;
}

void load_machine_roms(ModelB& machine) {
    auto& memory = machine.memory();
    const auto mos = load_rom("acorn-mos_1_20.rom");
    const auto basic = load_rom("bbc-basic_2.rom");
    const auto dfs = load_rom("acorn-dfs_2_26.rom");
    const auto amx = load_rom("amx-super-rom_3_41.rom");
    memory.load_mos(mos.data(), mos.size());
    memory.load_basic(basic.data(), basic.size());
    memory.load_sideways_rom(14, dfs.data(), dfs.size());
    memory.load_sideways_rom(13, amx.data(), amx.size());
    memory.install_acorn_1770();
}

void load_machine_roms(Master128& machine) {
    auto& memory = machine.memory();
    const auto mos = load_rom(Master128Hardware::DEFAULT_MOS_ROM);
    const auto basic = load_rom(Master128Hardware::DEFAULT_LANGUAGE_ROM);
    // The Master's own release of the driver, in 65C02 code.
    const auto amx = load_rom("amx-super-rom_m3_61.rom");
    memory.load_mos(mos.data(), mos.size());
    memory.load_sideways_rom(Master128Hardware::DEFAULT_LANGUAGE_SLOT, basic.data(), basic.size());
    for (const auto& rom : Master128Hardware::DEFAULT_SIDEWAYS_ROMS) {
        const auto image = load_rom(rom.image_filename);
        memory.load_sideways_rom(rom.slot, image.data(), image.size());
    }
    memory.load_sideways_rom(8, amx.data(), amx.size());
    // The disc is a DFS one: *CONFIGURE FILE 9.
    master_128_cmos_seed::apply_to_clock(memory.rtc);
    memory.rtc.poke_ram(
        Mc146818Rtc::FIRST_RAM_REGISTER + master_128_cmos_seed::CMOS_FILE_LANG, (12 << 4) | 9);
}

// A machine running read_mouse under the AMX ROM, with the mouse attached.
template<typename MachineType>
struct RomRig {
    // On the heap: a test with two rigs would need a large stack frame.
    std::unique_ptr<MachineType> owned_machine = std::make_unique<MachineType>();
    MachineType& machine = *owned_machine;
    AmxMouseExtension mouse;

    RomRig() {
        load_machine_roms(machine);
        ExtensionContext ctx(nullptr, &machine.memory().user_port());
        mouse.init(ctx);

        const auto ssd_filepath = make_read_mouse_disc();
        auto disc = load_disc_from_url_or_filepath(ssd_filepath.string());
        REQUIRE(disc.success());
        machine.memory().disc_drive(0)->insert(std::move(disc.disc));
        boot(false);
        // The Master's release, M3.61, takes up *MOUSE ON only at the next
        // CTRL-BREAK, when it claims its workspace and the interrupt.
        if constexpr (std::is_same_v<MachineType, Master128>) boot(true);
        std::error_code ec;
        std::filesystem::remove(ssd_filepath, ec);
    }

    // SHIFT held through a reset boots the disc; CTRL as well makes the
    // reset a hard one.
    void boot(bool hard) {
        auto& keys = machine.memory().system_via_peripheral;
        machine.write(0x70, 0x00);
        keys.key_down(0, 0);
        if (hard) {
            keys.key_down(0, 1);
            machine.soft_reset();
        } else {
            machine.reset();
        }
        machine.run(1'000'000);
        keys.key_up(0, 1);
        machine.run(1'000'000);
        keys.key_up(0, 0);
        for (int i = 0; i < 600 && machine.peek(0x70) != 0xFF; ++i) machine.run(40'000);
        REQUIRE(machine.peek(0x70) == 0xFF);
    }

    int word(uint16_t address) {
        return machine.peek(address) | (machine.peek(static_cast<uint16_t>(address + 1)) << 8);
    }
    int x() { return word(0x72); }
    int y() { return word(0x74); }
    uint8_t buttons() { return machine.peek(0x78); }

    // Let the ROM finish, then have the program read the mouse.
    void settle() {
        machine.run(100'000);
        machine.write(0x70, 0x00);
        for (int i = 0; i < 100 && machine.peek(0x70) != 0xFF; ++i) machine.run(10'000);
        REQUIRE(machine.peek(0x70) == 0xFF);
    }

    void move(int dx, int dy) {
        mouse.move(dx, dy);
        while (mouse.owed().x != 0 || mouse.owed().y != 0) machine.run(1000);
        settle();
    }
};

// Counts what passes the user port's connector, on its way from the mouse.
struct EdgeCounter : UserPortDevice {
    AmxMouseExtension mouse;
    uint8_t last_cb1 = 1;
    uint8_t last_cb2 = 1;
    int x_edges = 0;
    int y_edges = 0;
    uint64_t ticks = 0;
    std::vector<uint64_t> x_edge_ticks;

    uint8_t update_port_b(uint8_t output, uint8_t ddr) override {
        return mouse.update_port_b(output, ddr);
    }
    void update_control_lines(uint8_t& cb1, uint8_t& cb2) override {
        ++ticks;
        mouse.update_control_lines(cb1, cb2);
        if (last_cb1 && !cb1) {
            ++x_edges;
            x_edge_ticks.push_back(ticks);
        }
        if (last_cb2 && !cb2) ++y_edges;
        last_cb1 = cb1;
        last_cb2 = cb2;
    }
};

}  // namespace

TEST_CASE("The AMX wiring steps each axis through a whole quadrature cycle per count",
          "[amx_mouse]") {
    // One wave changes at a time, so the level is settled at each pulse edge:
    // high at the falling one for a positive count and low for a negative one.
    const std::vector<Pair> positive = {{1, 0}, {1, 1}, {0, 1}, {0, 0}, {1, 0}};
    const std::vector<Pair> negative = {{1, 0}, {0, 0}, {0, 1}, {1, 1}, {1, 0}};
    CHECK(trace(true, 1, 0) == positive);
    CHECK(trace(true, -1, 0) == negative);
    CHECK(trace(false, 0, 1) == positive);
    CHECK(trace(false, 0, -1) == negative);
}

TEST_CASE("One count raises one interrupt flag whichever edge the PCR selects", "[amx_mouse]") {
    struct Edge {
        const char* name;
        uint8_t pcr;
        bool positive;
    };
    // CB1 in bit 4, CB2's mode in bits 5 to 7.
    const auto edge = GENERATE(Edge{"negative", 0x00, false}, Edge{"positive", 0x50, true},
                               Edge{"independent negative", 0x20, false},
                               Edge{"independent positive", 0x70, true});
    const bool x_axis = GENERATE(true, false);
    const int direction = GENERATE(1, -1);
    INFO(edge.name << (x_axis ? " X " : " Y ") << direction);

    ViaRig rig;
    const uint8_t flag = x_axis ? IFR_CB1 : IFR_CB2;
    const uint8_t level_mask = x_axis ? 0x01 : 0x04;
    rig.via.write(REG_PCR, edge.pcr);
    rig.via.write(REG_IFR, 0x7F);
    rig.run(10);
    REQUIRE((rig.via.read(REG_IFR) & (IFR_CB1 | IFR_CB2)) == 0);

    rig.mouse.move(x_axis ? direction : 0, x_axis ? 0 : direction);
    REQUIRE(rig.run_to_flag(flag));
    CHECK((rig.via.read(REG_IFR) & (IFR_CB1 | IFR_CB2)) == flag);
    // The level after the active edge is the direction, and the opposite one
    // after the other edge.
    const bool level = (rig.via.read(REG_ORB) & level_mask) != 0;
    CHECK(level == ((direction > 0) != edge.positive));

    rig.via.write(REG_IFR, 0x7F);
    rig.run(2 * LONGEST_COUNT);
    CHECK((rig.via.read(REG_IFR) & (IFR_CB1 | IFR_CB2)) == 0);
    CHECK(rig.mouse.owed().x == 0);
    CHECK(rig.mouse.owed().y == 0);
}

TEST_CASE("The edges counted are the counts requested at any speed", "[amx_mouse]") {
    const double speed = GENERATE(1.0, 0.3, 3.0);
    INFO("speed " << speed);

    // A machine that only loops, so nothing but the clock touches the VIA.
    std::vector<uint8_t> mos(16384, 0xEA);
    mos[0] = 0x4C;  // JMP &C000
    mos[1] = 0x00;
    mos[2] = 0xC0;
    mos[0x3FFC] = 0x00;
    mos[0x3FFD] = 0xC0;
    ModelB machine;
    machine.memory().load_mos(mos.data(), mos.size());
    EdgeCounter counter;
    machine.memory().user_port().attach(counter);
    machine.reset();

    PlatformSleep sleeper;
    const auto quantum = measure_sleep_quantum(sleeper);
    auto config = ModelBHardware::default_pacing_config();
    config.speed_multiplier = speed;
    PacingClock clock(config, quantum, std::move(sleeper));
    clock.start();

    counter.mouse.move(40, -25);
    const uint64_t end = machine.cycle_count() + 50 * 2 * TICKS_PER_COUNT;
    while (machine.cycle_count() < end) {
        clock.wait_for_tick();
        machine.run(clock.cycles_for_next_tick());
        clock.report_cycles(machine.cycle_count());
    }
    clock.stop();

    CHECK(counter.x_edges == 40);
    CHECK(counter.y_edges == 25);
    // At the ceiling while five or more are owed, then slower.
    REQUIRE(counter.x_edge_ticks.size() == 40);
    for (size_t i = 1; i < 36; ++i) {
        CHECK(counter.x_edge_ticks[i] - counter.x_edge_ticks[i - 1] == TICKS_PER_COUNT);
    }
}

TEST_CASE("Motion beyond the bound is dropped", "[amx_mouse]") {
    QuadratureEngine engine;
    engine.request(400, -400);
    engine.request(400, -400);
    CHECK(engine.x().owed() == 512);
    CHECK(engine.y().owed() == -512);
    engine.request(INT32_MAX, INT32_MIN);
    CHECK(engine.x().owed() == 512);
    CHECK(engine.y().owed() == -512);

    // What was dropped does not come back: the axis stops after the bound.
    for (int i = 0; i < 512 * TICKS_PER_COUNT + 2 * LONGEST_COUNT; ++i) engine.tick();
    CHECK(engine.x().owed() == 0);
    CHECK(engine.y().owed() == 0);
}

TEST_CASE("A count or two owed is spread over half a frame, and a backlog runs at the ceiling",
          "[amx_mouse]") {
    // The ticks from one count finished to the next, kept owing `counts`.
    const auto period = [](int32_t counts) {
        QuadratureEngine engine;
        engine.request(counts, 0);
        std::vector<int> finished;
        for (int tick = 0; finished.size() < 4; ++tick) {
            engine.tick();
            if (engine.x().owed() != counts) {
                finished.push_back(tick);
                engine.request(counts - engine.x().owed(), 0);
            }
        }
        return finished[3] - finished[2];
    };
    CHECK(period(1) == LONGEST_COUNT);
    CHECK(period(-1) == LONGEST_COUNT);
    CHECK(period(2) == LONGEST_COUNT / 2);
    CHECK(period(4) == LONGEST_COUNT / 4);
    // Five or more owed: as fast as the ROM can read them.
    CHECK(period(5) == TICKS_PER_COUNT);
    CHECK(period(-40) == TICKS_PER_COUNT);
}

TEST_CASE("Both axes work off what they owe together, so the pointer moves in a straight line",
          "[amx_mouse]") {
    // The tick at which each count of each axis finished, and how far off
    // the straight line what was left ever was, in counts of the axis owing
    // less.
    struct Drained {
        std::vector<int> x, y;
        double most_off = 0;
    };
    const auto drain = [](int32_t dx, int32_t dy, QuadratureConfig config = {}) {
        QuadratureEngine engine(config);
        engine.request(dx, dy);
        Drained d;
        int32_t x_owed = dx, y_owed = dy;
        const double larger = std::max(std::abs(dx), std::abs(dy));
        for (int tick = 1; (x_owed != 0 || y_owed != 0) && tick < 200 * LONGEST_COUNT; ++tick) {
            engine.tick();
            if (engine.x().owed() != x_owed) d.x.push_back(tick);
            if (engine.y().owed() != y_owed) d.y.push_back(tick);
            x_owed = engine.x().owed();
            y_owed = engine.y().owed();
            d.most_off = std::max(d.most_off, std::abs(double(x_owed) * dy - double(y_owed) * dx) /
                                                  larger);
        }
        return d;
    };
    const auto interval = [](const std::vector<int>& done, size_t n) {
        return done.at(n + 1) - done.at(n);
    };

    SECTION("The larger axis runs at the ceiling and the smaller at the ratio") {
        const auto d = drain(40, 10);
        REQUIRE(d.x.size() == 40);
        REQUIRE(d.y.size() == 10);
        CHECK(interval(d.x, 2) == TICKS_PER_COUNT);
        CHECK(interval(d.y, 2) == 4 * TICKS_PER_COUNT);
        CHECK(d.most_off <= 1.0);
    }
    SECTION("Either way round, and in any direction") {
        const auto d = drain(10, -40);
        REQUIRE(d.x.size() == 10);
        REQUIRE(d.y.size() == 40);
        CHECK(interval(d.x, 2) == 4 * TICKS_PER_COUNT);
        CHECK(interval(d.y, 2) == TICKS_PER_COUNT);
        CHECK(d.most_off <= 1.0);
    }
    SECTION("A long way") {
        const auto d = drain(-400, 100);
        CHECK(interval(d.x, 50) == TICKS_PER_COUNT);
        CHECK(interval(d.y, 50) == 4 * TICKS_PER_COUNT);
        CHECK(d.most_off <= 1.0);
    }
    SECTION("At the tracker ball's ceiling") {
        const auto d = drain(40, 10, QuadratureConfig{.ticks_per_count = 1024});
        CHECK(interval(d.x, 2) == 1024);
        CHECK(interval(d.y, 2) == 4 * 1024);
        CHECK(d.most_off <= 1.0);
    }
    SECTION("One axis alone is unchanged") {
        const auto d = drain(40, 0);
        REQUIRE(d.x.size() == 40);
        for (size_t n = 0; n + 5 < 40; ++n) CHECK(interval(d.x, n) == TICKS_PER_COUNT);
    }
    SECTION("A count or two owed is paced as before") {
        // Each count spread over half a frame by what was owed as it began,
        // 3,333, 5,000 and 10,000 ticks: a count finishes half way through
        // its last phase step, so these are the means of two.
        const auto d = drain(3, 1);
        REQUIRE(d.x.size() == 3);
        REQUIRE(d.y.size() == 1);
        CHECK(interval(d.x, 0) == (LONGEST_COUNT / 3 + LONGEST_COUNT / 2) / 2);
        CHECK(interval(d.x, 1) == (LONGEST_COUNT / 2 + LONGEST_COUNT) / 2);
    }
}

TEST_CASE("The bound holds when the direction reverses within a count", "[amx_mouse]") {
    QuadratureEngine engine;
    engine.request(1, 0);
    engine.tick();
    engine.request(-1000, 0);
    for (int i = 0; i < 2 * LONGEST_COUNT; ++i) {
        engine.tick();
        REQUIRE(engine.x().owed() >= -512);
    }
}

TEST_CASE("The level wave holds for half a count after each pulse edge", "[amx_mouse]") {
    const int direction = GENERATE(1, -1);
    INFO("direction " << direction);
    QuadratureEngine engine(QuadratureConfig{.ticks_per_count = 400, .max_owed = 512});
    const auto& wiring = AMX_POINTER_WIRING;
    // Enough owed that the first ten counts are all at the ceiling.
    engine.request(40 * direction, 0);
    std::vector<int> pulse_edges;
    uint8_t last_pulse = wiring.cb1(engine);
    uint8_t last_level = wiring.port_b(engine) & 0x01;
    for (int tick = 0; tick < 4000; ++tick) {
        const unsigned phase = engine.x().phase();
        engine.tick();
        const unsigned step = (engine.x().phase() - phase) & 3u;
        REQUIRE((step == 0 || step == (direction > 0 ? 1u : 3u)));
        const uint8_t pulse = wiring.cb1(engine);
        const uint8_t level = wiring.port_b(engine) & 0x01;
        if (level != last_level && !pulse_edges.empty()) {
            CHECK(tick - pulse_edges.back() >= 190);
        }
        if (pulse != last_pulse) pulse_edges.push_back(tick);
        last_pulse = pulse;
        last_level = level;
    }
    REQUIRE(pulse_edges.size() == 20);
    for (size_t i = 1; i < pulse_edges.size(); ++i) {
        CHECK(pulse_edges[i] - pulse_edges[i - 1] == 200);
    }
}

TEST_CASE("A reversal part way through a count loses no edge", "[amx_mouse]") {
    QuadratureEngine engine;
    const auto& wiring = AMX_POINTER_WIRING;
    int position = 0;
    uint8_t last = 1;
    auto run = [&](int ticks) {
        for (int i = 0; i < ticks; ++i) {
            engine.tick();
            const uint8_t cb1 = wiring.cb1(engine);
            if (last && !cb1) position += (wiring.port_b(engine) & 0x01) ? 1 : -1;
            last = cb1;
        }
    };
    for (int offset = 1; offset < TICKS_PER_COUNT; offset += 100) {
        INFO("reversed after " << offset << " ticks");
        position = 0;
        engine.request(1, 0);
        run(offset);
        engine.request(-3, 0);
        run(6 * LONGEST_COUNT);
        CHECK(position == -2);
    }
}

TEST_CASE("The AMX wiring's unused pins read 1 and its buttons are active low", "[amx_mouse]") {
    AmxMouseExtension mouse;
    // PB0 and PB2 are the level waves, low at rest.
    CHECK(mouse.update_port_b(0x00, 0x00) == 0xFA);
    mouse.set_button("execute", true);
    CHECK(mouse.update_port_b(0x00, 0x00) == 0xDA);
    mouse.set_button("move", true);
    mouse.set_button("cancel", true);
    CHECK(mouse.update_port_b(0x00, 0x00) == 0x1A);
    mouse.set_button("execute", false);
    CHECK(mouse.update_port_b(0x00, 0x00) == 0x3A);
    CHECK_THROWS_AS(mouse.set_button("left", true), std::invalid_argument);

    mouse.move(3, -3);
    for (int i = 0; i < 3 * TICKS_PER_COUNT; ++i) {
        uint8_t cb1 = 1;
        uint8_t cb2 = 1;
        mouse.update_control_lines(cb1, cb2);
        REQUIRE((mouse.update_port_b(0x00, 0x00) & 0x1A) == 0x1A);
    }
}

TEST_CASE("A pointer trace says what machine it was made on", "[amx_mouse][trace]") {
    ModelB machine;
    load_machine_roms(machine);
    PointingDeviceRegistry registry;
    ExtensionContext ctx(nullptr, &machine.memory().user_port());
    ctx.set_pointing_device_registry(&registry);
    AmxMouseExtension mouse;
    mouse.set_config({{"id", "amx-mouse"}});
    mouse.init(ctx);
    const auto preset = nlohmann::ordered_json::parse(R"({
        "model": "model-b",
        "storage": {"fdc_socket": {"id": "acorn-1770"}},
        "extensions": [{"name": "amx-mouse"}]
    })");

    const auto lines = beebium::server::pointer_trace_header(machine, registry, preset, "9.9.9");
    mouse.shutdown();

    const auto has = [&](const std::string& line) {
        return std::find(lines.begin(), lines.end(), line) != lines.end();
    };
    CHECK(lines.front() == "server Beebium 9.9.9");
    CHECK(has("model BBC Model B"));
    // Each of the four sockets once, though each answers four slots.
    CHECK(has("slot 12 (IC52): empty"));
    CHECK(has("slot 13 (IC88): ROM (AMX Mouse Support V3.41)"));
    CHECK(has("slot 14 (IC100): ROM (DFS 2.26)"));
    CHECK(has("slot 15 (IC101): ROM bbc-basic_2.rom (BASIC)"));
    CHECK(std::count_if(lines.begin(), lines.end(),
                        [](const std::string& l) { return l.rfind("slot ", 0) == 0; }) == 4);
    CHECK(has("fdc acorn-1770"));
    CHECK(has("pointing device amx-mouse (AMX Mouse) config default"));
    CHECK(lines.back().rfind("preset {", 0) == 0);
}

TEST_CASE("The AMX Mouse lists itself with the machine's pointing devices", "[amx_mouse]") {
    ModelBHardware hardware;
    PointingDeviceRegistry registry;
    ExtensionContext ctx(nullptr, &hardware.user_port());
    ctx.set_pointing_device_registry(&registry);
    AmxMouseExtension mouse;
    mouse.init(ctx);
    REQUIRE(registry.devices().size() == 1);
    CHECK(registry.devices()[0]->display_name() == "AMX Mouse");
    CHECK(registry.devices()[0]->buttons().size() == 3);
    CHECK(registry.find(mouse.device_id()) == &mouse);
    mouse.shutdown();
    CHECK(registry.devices().empty());
}

TEST_CASE("The user port holds the AMX Mouse or the real-time clock, not both", "[amx_mouse]") {
    PluginLoader loader;
    const auto manifests = loader.scan_manifests(BEEBIUM_EXTENSIONS_SOURCE_DIRPATH);
    const auto* mouse = PluginLoader::find_manifest(manifests, "amx-mouse");
    const auto* rtc = PluginLoader::find_manifest(manifests, "acorn-rtc");
    REQUIRE(mouse != nullptr);
    REQUIRE(rtc != nullptr);
    const auto problems =
        check_attachments({{"acorn-rtc", {}}, {"amx-mouse", {}}}, {mouse, rtc}, {"user-port"});
    REQUIRE(problems.size() == 1);
    CHECK(problems[0].instance == 1);
    CHECK(problems[0].message == "User Port holds at most 1 extension");
}

TEMPLATE_TEST_CASE("The AMX ROM follows the mouse and reads its buttons", "[amx_mouse][e2e]",
                   ModelB, Master128) {
    if (!beebasm_available()) SKIP("beebasm not found");
    RomRig<TestType> rig;
    const int x = rig.x();
    const int y = rig.y();
    INFO("PCR " << int(rig.machine.peek(0xFE6C)) << " x " << x << " y " << y);

    // *SENSITIVITY 2 is the default: four graphics units a count.
    rig.move(50, 0);
    CHECK(rig.x() == x + 200);
    CHECK(rig.y() == y);
    rig.move(-20, 0);
    CHECK(rig.x() == x + 120);
    rig.move(0, 50);
    CHECK(rig.y() == y + 200);
    CHECK(rig.x() == x + 120);
    rig.move(0, -20);
    CHECK(rig.y() == y + 120);
    rig.move(30, 30);
    CHECK(rig.x() == x + 240);
    CHECK(rig.y() == y + 240);

    CHECK((rig.buttons() & 0xE0) == 0xE0);
    const std::pair<const char*, uint8_t> buttons[] = {
        {"execute", 0x20}, {"move", 0x40}, {"cancel", 0x80}};
    for (const auto& [id, mask] : buttons) {
        INFO(id);
        rig.mouse.set_button(id, true);
        rig.settle();
        CHECK((rig.buttons() & 0xE0) == (0xE0 & ~mask));
        rig.mouse.set_button(id, false);
        rig.settle();
        CHECK((rig.buttons() & 0xE0) == 0xE0);
    }
}

namespace {

// Where the AMX ROM 3.41 keeps what OSWORD 64 returns.
constexpr uint16_t AMX_X = 0x0DA6;
constexpr uint16_t AMX_Y = 0x0DA8;

// The ROM with its pointer being followed, as the server does it.
template<typename MachineType>
struct FollowedRig : RomRig<MachineType> {
    MachineRam<typename MachineType::Memory> ram{this->machine.memory()};
    PointerFollower follower{this->mouse};
    bool polling = false;  // the program reads the mouse without pause

    void frame() {
        for (int i = 0; i < 80; ++i) {
            if (polling) this->machine.write(0x70, 0x00);
            this->machine.run(500);
        }
        follower.frame(ram);
    }

    // The hand goes round in circles. How many frames it took to be observed.
    int wander() {
        for (int i = 0; i < 400; ++i) {
            const double angle = i * 2 * 3.14159265 / 75;
            follower.point_at({640 + 200 * std::sin(angle), 512 + 200 * (1 - std::cos(angle))});
            frame();
            if (follower.observed()) return i;
        }
        return 400;
    }

    int rom_x() { return this->word(AMX_X); }
    int rom_y() { return this->word(AMX_Y); }
};

}  // namespace

TEMPLATE_TEST_CASE("The AMX ROM's pointer is found and followed", "[amx_mouse][rom]", ModelB,
                   Master128) {
    if (!beebasm_available()) SKIP("beebasm is needed to build the test disc");
    FollowedRig<TestType> rig;
    const int frames = rig.wander();
    INFO("observed after " << frames << " frames");
    REQUIRE(frames < 100);
    const auto found = rig.follower.variables(rig.ram);
    REQUIRE(found.x.size() == 1);
    REQUIRE(found.y.size() == 1);
    CHECK(found.x[0].region == "main_ram");
    CHECK(found.x[0].address == AMX_X);
    CHECK(found.x[0].units_per_count == 4);
    CHECK(found.y[0].address == AMX_Y);
    CHECK(found.y[0].units_per_count == 4);

    for (const GraphicsPoint target : {GraphicsPoint{100, 900}, GraphicsPoint{1279, 1023},
                                       GraphicsPoint{0, 0}, GraphicsPoint{640, 512}}) {
        rig.follower.point_at(target);
        for (int i = 0; i < 60; ++i) rig.frame();
        rig.settle();
        CHECK(std::abs(rig.x() - target.x) <= 4);
        CHECK(std::abs(rig.y() - target.y) <= 4);
        CHECK(rig.follower.converged());
        CHECK_FALSE(rig.follower.constrained());
    }

    // The next machine with these ROMs needs no search.
    FollowedRig<TestType> warm;
    warm.follower.remember(found);
    CHECK(warm.wander() < 40);
}

TEST_CASE("A program that polls the mouse does not lose the AMX ROM's pointer",
          "[amx_mouse][rom]") {
    if (!beebasm_available()) SKIP("beebasm is needed to build the test disc");
    FollowedRig<ModelB> rig;
    rig.wander();
    REQUIRE(rig.follower.observed());
    rig.polling = true;
    for (const GraphicsPoint target : {GraphicsPoint{300, 800}, GraphicsPoint{900, 300}}) {
        rig.follower.point_at(target);
        bool always = true;
        for (int i = 0; i < 300; ++i) {
            rig.frame();
            always = always && rig.follower.observed();
        }
        CHECK(always);
        CHECK(std::abs(rig.rom_x() - target.x) <= 4);
        CHECK(std::abs(rig.rom_y() - target.y) <= 4);
    }
}

TEST_CASE("The AMX ROM's pointer is followed at any speed", "[amx_mouse][rom]") {
    if (!beebasm_available()) SKIP("beebasm is needed to build the test disc");
    const double speed = GENERATE(1.0, 0.3, 3.0);
    INFO("speed " << speed);
    FollowedRig<ModelB> rig;
    rig.wander();
    REQUIRE(rig.follower.observed());

    PlatformSleep sleeper;
    const auto quantum = measure_sleep_quantum(sleeper);
    auto config = ModelBHardware::default_pacing_config();
    config.speed_multiplier = speed;
    PacingClock clock(config, quantum, std::move(sleeper));
    clock.rebase(rig.machine.cycle_count());
    clock.start();
    rig.follower.point_at({900, 300});
    const uint64_t start = rig.machine.cycle_count();
    uint64_t last_frame = start;
    while (rig.machine.cycle_count() - start < 40 * 40'000) {
        clock.wait_for_tick();
        rig.machine.run(clock.cycles_for_next_tick());
        clock.report_cycles(rig.machine.cycle_count());
        if (rig.machine.cycle_count() - last_frame < 40'000) continue;
        last_frame = rig.machine.cycle_count();
        rig.follower.frame(rig.ram);
    }
    clock.stop();
    CHECK(std::abs(rig.rom_x() - 900) <= 4);
    CHECK(std::abs(rig.rom_y() - 300) <= 4);
    CHECK(rig.follower.converged());
}

namespace {

// The ROM with a trace replayed into it, as the server would have it: the
// guest run up to each event's time within the frame.
struct ReplayRig : RomRig<ModelB> {
    MachineRam<ModelB::Memory> ram{machine.memory()};
    PointerFollower follower{mouse};
    int into_frame = 0;  // cycles

    ReplayRig() {
        follower.know({{{"main_ram", AMX_X, 4, 0, 1276}}, {{"main_ram", AMX_Y, 4, 0, 1020}}});
    }

    void run_to(double fraction) {
        const int to = static_cast<int>(fraction * 40000);
        if (to > into_frame) machine.run(to - into_frame);
        into_frame = std::max(into_frame, to);
    }
    void frame() {
        run_to(1.0);
        into_frame = 0;
        follower.frame(ram);
    }
    void press(const std::string& id, bool down) { mouse.set_button(id, down); }
};

}  // namespace

TEST_CASE("A trace of a hand replayed into the AMX ROM has its pointer follow",
          "[amx_mouse][rom][trace]") {
    if (!beebasm_available()) SKIP("beebasm is needed to build the test disc");
    std::stringstream trace;
    beebium::test::write_hand_trace(
        trace,
        [](double t) {
            const double a = t * 200 / 160;
            return GraphicsPoint{450 + 160 * std::sin(a), 560 - 160 * std::cos(a)};
        },
        6.0, 60, "amx-mouse", 50);
    const auto records = read_pointer_trace(trace);

    ReplayRig rig;
    const auto metrics = beebium::test::replay_pointer_trace(records, rig);
    CAPTURE(metrics.stalls, metrics.cuts, metrics.reversals, metrics.flats,
            metrics.seen_flats, metrics.lost_while_still);
    CHECK(metrics.frames == 350);
    CHECK(rig.follower.observed());
    CHECK(rig.follower.converged());
    const GraphicsPoint end{450 + 160 * std::sin(7.5), 560 - 160 * std::cos(7.5)};
    CHECK(std::abs(rig.word(AMX_X) - end.x) <= 32);
    CHECK(std::abs(rig.word(AMX_Y) - end.y) <= 32);
}

namespace {

// The AMX Super ROM's own *ART, with no disc, the brush down, its pointer
// followed as the server does it.
struct ArtRig {
    ModelB machine;
    AmxMouseExtension mouse;
    MachineRam<ModelB::Memory> ram{machine.memory()};
    PointerFollower follower{mouse};
    ArtRig() {
        load_machine_roms(machine);
        ExtensionContext ctx(nullptr, &machine.memory().user_port());
        mouse.init(ctx);
        machine.reset();
        machine.run(4'000'000);
        type("*POINTER ON\r");
        machine.run(2'000'000);
        auto& keys = machine.memory().system_via_peripheral;
        keys.key_down(0, 1);  // CTRL held through BREAK
        machine.soft_reset();
        machine.run(1'000'000);
        keys.key_up(0, 1);
        machine.run(2'000'000);
        type("*ART\r");
        machine.run(8'000'000);
        follower.know({{{"main_ram", AMX_X, 4, 0, 1276}}, {{"main_ram", AMX_Y, 4, 0, 1020}}});
    }

    void type(const char* text) {
        auto& keys = machine.memory().system_via_peripheral;
        for (const char* p = text; *p; ++p) {
            const auto ch = static_cast<uint8_t>(*p);
            const bool shift = beebium::test::needs_shift(ch);
            if (shift) keys.key_down(0, 0);
            beebium::test::press_key(machine, ch);
            machine.run(60'000);
            beebium::test::release_key(machine, ch);
            if (shift) keys.key_up(0, 0);
            machine.run(60'000);
        }
    }

    // The server follows once 40,000 cycles have passed, at the end of a
    // pacing slice, so its frames are a little longer than the guest's field
    // and drift through it: counts start at every point of the guest's frame,
    // where frames of exactly 40,000 cycles start them at one (#211).
    static constexpr uint64_t FRAME_CYCLES = 40'160;
    uint64_t frame_start = 0;
    void run_to(double fraction) {
        if (frame_start == 0) frame_start = machine.cycle_count();
        const uint64_t to = frame_start + static_cast<uint64_t>(fraction * FRAME_CYCLES);
        if (machine.cycle_count() < to) machine.run(to - machine.cycle_count());
    }
    void frame() {
        run_to(1.0);
        frame_start += FRAME_CYCLES;
        follower.frame(ram);
        frames.push_back(follower.last_frame());
    }
    void press(const std::string& id, bool down) { mouse.set_button(id, down); }

    std::vector<PointerFollowerFrame> frames;

    // Frames in which the ROM's pointer moved against the counts the mouse
    // passed it since the frame before, on either axis.
    int wrong_way_frames(size_t from) const {
        int wrong = 0;
        for (size_t i = std::max<size_t>(from, 1); i < frames.size(); ++i) {
            const auto& a = frames[i - 1];
            const auto& b = frames[i];
            if (!a.position || !b.position) continue;
            const int x_passed = a.owed.x + a.asked.x - b.owed.x;
            const int y_passed = a.owed.y + a.asked.y - b.owed.y;
            const double x_step = b.position->x - a.position->x;
            const double y_step = b.position->y - a.position->y;
            wrong += (x_passed * x_step < 0) || (y_passed * y_step < 0);
        }
        return wrong;
    }
};

}  // namespace

TEST_CASE("A slow circle drawn in the AMX ROM's *ART is never read the wrong way",
          "[amx_mouse][rom][trace]") {
    // Where the ROM is busy in its frame it serves the mouse's interrupt
    // milliseconds late, so a count passed at the ceiling to a slow hand had
    // its level changed again before it was read, and was read the wrong way
    // in a person's circles; spread over half a frame, none are.
    const double hz = GENERATE(60.0, 120.0);
    INFO(hz << " Hz");
    const double radius = 160;
    const double speed = 200;  // units a second
    const auto circle = [&](double t) {
        const double a = t * speed / radius;
        return GraphicsPoint{450 + radius * std::sin(a), 600 - radius * std::cos(a)};
    };
    // To the brush sizes, where the hand picks the one a person drew with,
    // to the circle, and round it twice with the brush down.
    const GraphicsPoint size{1147, 351};
    const GraphicsPoint start = circle(0);
    const auto line = [](GraphicsPoint from, GraphicsPoint to, double u) {
        u = std::clamp(u, 0.0, 1.0);
        return GraphicsPoint{from.x + u * (to.x - from.x), from.y + u * (to.y - from.y)};
    };
    const double drawing = 2 * 2 * 3.14159265358979 * radius / speed;
    std::stringstream trace;
    beebium::test::write_hand_trace(
        trace,
        [&](double t) {
            if (t < 2.0) return line({640, 512}, size, t / 1.5);
            if (t < 4.0) return line(size, start, (t - 2.0) / 1.5);
            return circle(t - 4.0);
        },
        4.0 + drawing, hz, "amx-mouse", 25);
    auto records = read_pointer_trace(trace);
    for (auto& r : records) {
        if (r.is_frame) continue;
        const double t = r.event.host_us / 1e6;
        r.event.buttons = {{"execute", (t >= 1.7 && t < 1.8) || t >= 4.0}};
    }

    ArtRig rig;
    beebium::test::replay_pointer_trace(records, rig);
    REQUIRE(rig.follower.observed());
    CHECK(rig.wrong_way_frames(200) == 0);
    CHECK(rig.follower.converged());
}

TEST_CASE("A pointer far from the hand in the AMX ROM's *ART comes to it in a straight line",
          "[amx_mouse][rom][trace]") {
    // Each axis working off its counts at the ceiling alone took the pointer
    // along a diagonal until the shorter was done, then along the other axis.
    const GraphicsPoint from{400, 400};
    const GraphicsPoint to{from.x + 400, from.y + 100};
    const double jump = 3.0;
    // The hand moves to `from` so that the pointer is found, and waits there.
    std::stringstream trace;
    beebium::test::write_hand_trace(
        trace,
        [&](double t) {
            if (t >= jump) return to;
            const double u = std::min(t / 1.5, 1.0);
            return GraphicsPoint{640 + u * (from.x - 640), 512 + u * (from.y - 512)};
        },
        6.0, 60, "amx-mouse");
    auto records = read_pointer_trace(trace);

    ArtRig rig;
    beebium::test::replay_pointer_trace(records, rig);
    REQUIRE(rig.follower.observed());
    CHECK(rig.follower.converged());

    // The guest's path from where it was when the hand moved.
    size_t first = 0;
    while (first < rig.frames.size() &&
           !(rig.frames[first].target && rig.frames[first].target->x == to.x)) {
        ++first;
    }
    REQUIRE(first < rig.frames.size());
    REQUIRE(rig.frames[first].position);
    const GraphicsPoint start = *rig.frames[first].position;
    const GraphicsPoint end = *rig.frames.back().position;
    CHECK(std::hypot(end.x - to.x, end.y - to.y) < 32);
    const double length = std::hypot(end.x - start.x, end.y - start.y);
    REQUIRE(length > 300);
    double widest = 0;
    std::string path;
    for (size_t i = first; i < rig.frames.size(); ++i) {
        const auto& p = *rig.frames[i].position;
        const double off =
            std::abs((end.x - start.x) * (p.y - start.y) - (end.y - start.y) * (p.x - start.x)) /
            length;
        widest = std::max(widest, off);
        if (i < first + 40) {
            path += "(" + std::to_string(int(p.x)) + "," + std::to_string(int(p.y)) + ") ";
        }
    }
    INFO("path " << path);
    CHECK(widest < 32);
}

namespace {

// Where in a recorded hand the button was held: circles drawn with it down,
// and the still hold.
struct HandWindows {
    std::vector<std::pair<int64_t, int64_t>> circles;  // host microseconds
    std::vector<std::pair<int64_t, int64_t>> still;
};

HandWindows hand_windows(const std::vector<PointerTraceRecord>& records) {
    HandWindows windows;
    std::optional<int64_t> down;
    int64_t last_event = 0;
    int64_t longest_gap = 0;
    int events = 0;
    for (const auto& r : records) {
        if (r.is_frame) continue;
        const auto& e = r.event;
        bool held = false;
        for (const auto& [id, pressed] : e.buttons) held = held || (id == "execute" && pressed);
        if (down) longest_gap = std::max(longest_gap, e.host_us - last_event);
        if (held && !down) {
            down = e.host_us;
            longest_gap = 0;
            events = 0;
        } else if (held) {
            ++events;
        } else if (down) {
            const int64_t length = e.host_us - *down;
            // Circles: four to nine seconds of a hand moving all the while.
            if (length > 4'000'000 && length < 9'000'000 && longest_gap < 1'000'000) {
                windows.circles.push_back({*down, e.host_us});
            }
            // The still hold: nine seconds or more and no motion at all.
            if (length >= 9'000'000 && events == 0) windows.still.push_back({*down, e.host_us});
            down.reset();
        }
        last_event = e.host_us;
    }
    return windows;
}

// A hand recorded in the server on 2026-12-05 (README.md beside the traces),
// replayed on frames that drift through the guest's field as the server's do.
// Before counts were paced, the server read 19 and 48 counts the wrong way in
// these hands' circles and jerked 15 times; now none, and none.
void follow_recorded_hand(const std::string& name) {
    std::ifstream in(ASSETS_DIRPATH / "pointing" / "traces" / name);
    REQUIRE(in);
    const auto records = read_pointer_trace(in);
    const auto windows = hand_windows(records);
    REQUIRE(windows.circles.size() == 4);
    REQUIRE(windows.still.size() == 1);

    std::vector<int64_t> frame_us;
    for (const auto& r : records) {
        if (r.is_frame) frame_us.push_back(r.frame.host_us);
    }
    ArtRig rig;
    beebium::test::replay_pointer_trace(records, rig);
    REQUIRE(rig.frames.size() == frame_us.size());

    constexpr double UNITS_PER_COUNT = 4;
    constexpr double JERK_UNITS = 10;
    const auto passed = [&](size_t i, int axis) {  // counts, frame i - 1 to i
        const auto& a = rig.frames[i - 1];
        const auto& b = rig.frames[i];
        return axis == 0 ? a.owed.x + a.asked.x - b.owed.x : a.owed.y + a.asked.y - b.owed.y;
    };
    const auto within = [&](size_t i, const std::vector<std::pair<int64_t, int64_t>>& spans) {
        return std::any_of(spans.begin(), spans.end(), [&](const auto& span) {
            return frame_us[i] >= span.first && frame_us[i] <= span.second;
        });
    };
    int misreads = 0;
    int jerks = 0;
    int unconverged = 0;
    int unconverged_still = 0;
    std::string jerk_lines;
    for (size_t i = 2; i < rig.frames.size(); ++i) {
        const bool circling = within(i, windows.circles);
        const bool still = within(i, windows.still);
        if (!circling && !still) continue;
        const auto& before = rig.frames[i - 2];
        const auto& a = rig.frames[i - 1];
        const auto& b = rig.frames[i];
        REQUIRE(a.position);
        REQUIRE(b.position);
        (still ? unconverged_still : unconverged) += !b.converged;
        if (!circling) continue;
        const double step[2] = {b.position->x - a.position->x, b.position->y - a.position->y};
        // The ROM's pointer moved against the counts passed to it, other than
        // by showing late, at a turn, the counts of the frame before.
        bool misread = false;
        for (int axis = 0; axis < 2; ++axis) {
            const bool against = passed(i, axis) * step[axis] < 0;
            const bool late = std::abs(step[axis] - UNITS_PER_COUNT * passed(i - 1, axis)) <=
                              UNITS_PER_COUNT;
            misread = misread || (against && !late);
        }
        misreads += misread;
        // The pointer stepped other than as the hand did in the frame before,
        // by more than the servo closing an error of two counts, which it may
        // do with the hand all but still.
        if (a.target && before.target) {
            const double hand_x = a.target->x - before.target->x;
            const double hand_y = a.target->y - before.target->y;
            const double off = std::hypot(step[0] - hand_x, step[1] - hand_y);
            if (off >= JERK_UNITS) {
                std::ostringstream jerk;
                jerk << "jerk at " << frame_us[i] / 1e6 << " s: step " << step[0] << "," << step[1]
                     << " hand " << hand_x << "," << hand_y << "\n";
                jerk_lines += jerk.str();
                ++jerks;
            }
        }
    }
    CHECK(misreads == 0);
    INFO(jerk_lines);
    CHECK(jerks == 0);
    CHECK(unconverged == 0);
    CHECK(unconverged_still == 0);
}

}  // namespace

TEST_CASE("A hand recorded under the servo is followed in *ART without a misread",
          "[amx_mouse][rom][trace]") {
    follow_recorded_hand("art-hand-servo.txt");
}

TEST_CASE("A hand recorded under the motion law is followed in *ART without a misread",
          "[amx_mouse][rom][trace]") {
    follow_recorded_hand("art-hand-motion.txt");
}

namespace {

// Watford's Quest Paint, a PALPROM, fitted as the library fits it, with
// *PAINT running and the AMX Mouse in the user port. Its driver steps its own
// words, &0D92 across and &0D94 up, a unit for each edge of either pulse wave,
// so two a count, across a 320 by 256 screen. The follower knows nothing of
// them.
struct QuestPaintRig {
    ModelB machine;
    AmxMouseExtension mouse;
    MachineRam<ModelB::Memory> ram{machine.memory()};
    PointerFollower follower{mouse};
    FrameMetadata display;
    int into_frame = 0;  // cycles

    QuestPaintRig() {
        auto& memory = machine.memory();
        const auto mos = load_rom("acorn-mos_1_20.rom");
        const auto basic = load_rom("bbc-basic_2.rom");
        const auto dfs = load_rom("acorn-dfs_2_26.rom");
        const auto quest = load_rom("watford-quest-paint_1_10.rom");
        std::ifstream sidecar(ROM_DIRPATH / "watford-quest-paint_1_10.json");
        REQUIRE(sidecar);
        const auto spec = beebium::server::library_detail::parse_palprom(
            nlohmann::json::parse(sidecar).at("palprom"));
        memory.load_mos(mos.data(), mos.size());
        memory.load_basic(basic.data(), basic.size());
        memory.load_sideways_rom(14, dfs.data(), dfs.size());
        REQUIRE(memory.fit_sideways_carrier(13, std::make_shared<PalpromCarrier>(quest, spec),
                                            "watford-quest-paint_1_10.rom"));
        memory.install_acorn_1770();
        ExtensionContext ctx(nullptr, &memory.user_port());
        mouse.init(ctx);
        machine.reset();
        machine.run(4'000'000);
        type("*PAINT\r");
        machine.run(8'000'000);
        display.width = 320;
        display.height = 256;
        display.regions = {{0, 256, 320}};
    }

    void type(const char* text) {
        auto& keys = machine.memory().system_via_peripheral;
        for (const char* p = text; *p; ++p) {
            const auto ch = static_cast<uint8_t>(*p);
            const bool shift = beebium::test::needs_shift(ch);
            if (shift) keys.key_down(0, 0);
            beebium::test::press_key(machine, ch);
            machine.run(60'000);
            beebium::test::release_key(machine, ch);
            if (shift) keys.key_up(0, 0);
            machine.run(60'000);
        }
    }

    int word(uint16_t address) {
        return machine.peek(address) | (machine.peek(static_cast<uint16_t>(address + 1)) << 8);
    }

    void run_to(double fraction) {
        const int to = static_cast<int>(fraction * 40000);
        if (to > into_frame) machine.run(to - into_frame);
        into_frame = std::max(into_frame, to);
    }
    void frame() {
        run_to(1.0);
        into_frame = 0;
        follower.frame(ram, display);
    }
    void press(const std::string& id, bool down) { mouse.set_button(id, down); }
};

}  // namespace

// A hand recorded in the server on 2026-12-06 (README.md beside the traces):
// to each edge of Quest Paint's screen and a moment there, circles, then six
// points held still. Before the search learned the units of a count only from
// readings with no count half done, it found nothing in Quest Paint, whose
// words are odd half way through a count; and it took every word it found to
// be in graphics units.
TEST_CASE("Quest Paint's own pointer is found and placed on its screen and followed",
          "[amx_mouse][rom][trace]") {
    std::ifstream in(ASSETS_DIRPATH / "pointing" / "traces" / "quest-paint-sweep.txt");
    REQUIRE(in);
    const auto records = read_pointer_trace(in);
    QuestPaintRig rig;
    REQUIRE(rig.machine.memory().sideways.carrier_at(13));
    REQUIRE(rig.word(0x0D92) == 160);  // *PAINT is running
    beebium::test::replay_pointer_trace(records, rig);

    CAPTURE(rig.follower.last_frame().x_stage, rig.follower.last_frame().y_stage);
    REQUIRE(rig.follower.observed());
    const auto found = rig.follower.variables(rig.ram);
    REQUIRE_FALSE(found.x.empty());
    REQUIRE_FALSE(found.y.empty());
    CHECK(found.x[0].address == 0x0D92);
    CHECK(found.x[0].units_per_count == 2);
    CHECK(found.x[0].mapped);
    CHECK(found.x[0].scale == Catch::Approx(1279.0 / 319));
    CHECK(found.y[0].address == 0x0D94);
    CHECK(found.y[0].units_per_count == 2);
    CHECK(found.y[0].mapped);
    CHECK(found.y[0].scale == Catch::Approx(1023.0 / 255));

    // The hand ended still at (40, 23) in graphics units, Quest Paint's
    // (10, 5) counting up; the pointer is within a character cell of it.
    CHECK(rig.follower.converged());
    CHECK(std::abs(rig.word(0x0D92) - 10) <= 8);
    CHECK(std::abs(rig.word(0x0D94) - 5) <= 8);
}
