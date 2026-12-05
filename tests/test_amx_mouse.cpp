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
#include <beebium/pointing/ServoPointerFollower.hpp>

#include "pointer_trace_replay.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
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
    for (int i = 0; i < 2 * TICKS_PER_COUNT; ++i) {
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
        for (int i = 0; i < 2 * TICKS_PER_COUNT; ++i) {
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
    const auto amx = load_rom("amx-super-rom_3_41.rom");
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
    MachineType machine;
    AmxMouseExtension mouse;

    RomRig() {
        load_machine_roms(machine);
        ExtensionContext ctx(nullptr, &machine.memory().user_port());
        mouse.init(ctx);

        const auto ssd_filepath = make_read_mouse_disc();
        auto disc = load_disc_from_url_or_filepath(ssd_filepath.string());
        REQUIRE(disc.success());
        machine.memory().disc_drive(0)->insert(std::move(disc.disc));
        // SHIFT held through the reset boots the disc.
        machine.memory().system_via_peripheral.key_down(0, 0);
        machine.reset();
        machine.run(2'000'000);
        machine.memory().system_via_peripheral.key_up(0, 0);
        for (int i = 0; i < 600 && machine.peek(0x70) != 0xFF; ++i) machine.run(40'000);
        std::error_code ec;
        std::filesystem::remove(ssd_filepath, ec);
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
    uint64_t first_edge_tick = 0;
    uint64_t last_edge_tick = 0;

    uint8_t update_port_b(uint8_t output, uint8_t ddr) override {
        return mouse.update_port_b(output, ddr);
    }
    void update_control_lines(uint8_t& cb1, uint8_t& cb2) override {
        ++ticks;
        mouse.update_control_lines(cb1, cb2);
        if (last_cb1 && !cb1) {
            if (x_edges++ == 0) first_edge_tick = ticks;
            last_edge_tick = ticks;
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
    rig.run(3 * TICKS_PER_COUNT);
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
    CHECK(counter.last_edge_tick - counter.first_edge_tick == 39 * TICKS_PER_COUNT);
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
    for (int i = 0; i < 512 * TICKS_PER_COUNT; ++i) engine.tick();
    CHECK(engine.x().owed() == 0);
    CHECK(engine.y().owed() == 0);
}

TEST_CASE("The bound holds when the direction reverses within a count", "[amx_mouse]") {
    QuadratureEngine engine;
    engine.request(1, 0);
    engine.tick();
    engine.request(-1000, 0);
    for (int i = 0; i < 4 * TICKS_PER_COUNT; ++i) {
        engine.tick();
        REQUIRE(engine.x().owed() >= -512);
    }
}

TEST_CASE("The level wave holds for half a count after each pulse edge", "[amx_mouse]") {
    const int direction = GENERATE(1, -1);
    INFO("direction " << direction);
    QuadratureEngine engine(QuadratureConfig{.ticks_per_count = 400, .max_owed = 512});
    const auto& wiring = AMX_POINTER_WIRING;
    engine.request(10 * direction, 0);
    std::vector<int> pulse_edges;
    uint8_t last_pulse = wiring.cb1(engine);
    uint8_t last_level = wiring.port_b(engine) & 0x01;
    for (int tick = 0; tick < 6000; ++tick) {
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
        run(6 * TICKS_PER_COUNT);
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
    int unobserved = 0;    // frames the pointer was not followed

    void frame() {
        for (int i = 0; i < 80; ++i) {
            if (polling) this->machine.write(0x70, 0x00);
            this->machine.run(500);
        }
        follower.frame(ram);
        unobserved += !follower.observed();
    }

    // The hand goes round in circles. How many frames it took to be observed.
    int wander() {
        for (int i = 0; i < 400; ++i) {
            const double angle = i * 2 * 3.14159265 / 75;
            report({640 + 200 * std::sin(angle), 512 + 200 * (1 - std::cos(angle))});
            frame();
            if (follower.observed()) return i;
        }
        return 400;
    }

    // Where the hand was last reported.
    GraphicsPoint hand{640, 512};
    void report(GraphicsPoint at) {
        hand = at;
        follower.point_at(at);
    }

    // The hand goes straight to `to` at 400 units a second, reported each
    // frame.
    void stroke_to(GraphicsPoint to) {
        const GraphicsPoint from = hand;
        const int frames =
            std::max(1, static_cast<int>(std::ceil(std::hypot(to.x - from.x, to.y - from.y) / 8)));
        for (int i = 1; i <= frames; ++i) {
            const double u = static_cast<double>(i) / frames;
            report({from.x + u * (to.x - from.x), from.y + u * (to.y - from.y)});
            frame();
        }
    }

    // The hand goes to `to` and circles it, on the screen's side, as a person
    // does, until the ROM's pointer is within a count or so of it.
    void come_to(GraphicsPoint to) {
        stroke_to(to);
        const double sx = to.x > 640 ? -1 : 1;
        const double sy = to.y > 512 ? -1 : 1;
        for (int i = 0; i < 8; ++i) {
            const auto& at = follower.position();
            if (at && std::abs(at->x - to.x) <= 4.5 && std::abs(at->y - to.y) <= 4.5) return;
            for (int k = 1; k <= 50; ++k) {
                const double a = k * 2 * 3.14159265358979 / 50;
                report({to.x + sx * 40 * std::sin(a), to.y + sy * 40 * (1 - std::cos(a))});
                frame();
            }
        }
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
        rig.come_to(target);
        for (int i = 0; i < 10; ++i) rig.frame();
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
    // It loses counts in every movement, and a still hand asks for nothing,
    // so the pointer comes within a few counts of the hand, not one: 8 to 16
    // units measured.
    for (const GraphicsPoint target : {GraphicsPoint{300, 800}, GraphicsPoint{900, 300}}) {
        rig.unobserved = 0;
        rig.come_to(target);
        for (int i = 0; i < 10; ++i) rig.frame();
        CHECK(rig.unobserved == 0);
        CHECK(std::abs(rig.rom_x() - target.x) <= 32);
        CHECK(std::abs(rig.rom_y() - target.y) <= 32);
        CHECK(rig.follower.converged());
    }
}

TEST_CASE("The AMX ROM's pointer is followed at any speed", "[amx_mouse][rom]") {
    if (!beebasm_available()) SKIP("beebasm is needed to build the test disc");
    const double speed = GENERATE(1.0, 0.3, 3.0);
    INFO("speed " << speed);
    FollowedRig<ModelB> rig;
    rig.wander();
    REQUIRE(rig.follower.observed());
    rig.come_to({300, 700});
    REQUIRE(rig.follower.converged());

    PlatformSleep sleeper;
    const auto quantum = measure_sleep_quantum(sleeper);
    auto config = ModelBHardware::default_pacing_config();
    config.speed_multiplier = speed;
    PacingClock clock(config, quantum, std::move(sleeper));
    clock.rebase(rig.machine.cycle_count());
    clock.start();
    // A position a frame, 400 units a second of emulated time, to (900, 300).
    const uint64_t start = rig.machine.cycle_count();
    uint64_t last_frame = start;
    int frames = 0;
    while (rig.machine.cycle_count() - start < 100 * 40'000) {
        clock.wait_for_tick();
        rig.machine.run(clock.cycles_for_next_tick());
        clock.report_cycles(rig.machine.cycle_count());
        if (rig.machine.cycle_count() - last_frame < 40'000) continue;
        last_frame = rig.machine.cycle_count();
        const double u = std::min(++frames / 90.0, 1.0);
        rig.follower.point_at({300 + u * 600, 700 - u * 400});
        rig.follower.frame(rig.ram);
    }
    clock.stop();
    CHECK(std::abs(rig.rom_x() - 900) <= 8);
    CHECK(std::abs(rig.rom_y() - 300) <= 8);
    CHECK(rig.follower.converged());
}

namespace {

// The ROM with a trace replayed into it, as the server would have it: the
// guest run up to each event's time within the frame.
struct ReplayRig : RomRig<ModelB> {
    MachineRam<ModelB::Memory> ram{machine.memory()};
    SelectedPointerFollower follower;
    int into_frame = 0;  // cycles

    explicit ReplayRig(bool servo) : follower(mouse, servo) {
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

TEST_CASE("A trace of a hand replayed into the AMX ROM has its pointer follow, by either law",
          "[amx_mouse][rom][trace]") {
    const bool servo = GENERATE(false, true);
    std::stringstream trace;
    beebium::test::write_hand_trace(
        trace,
        [](double t) {
            const double a = t * 200 / 160;
            return GraphicsPoint{450 + 160 * std::sin(a), 560 - 160 * std::cos(a)};
        },
        6.0, 60, "amx-mouse", 50);
    const auto records = read_pointer_trace(trace);

    ReplayRig rig(servo);
    const auto metrics = beebium::test::replay_pointer_trace(records, rig);
    CAPTURE(servo, metrics.stalls, metrics.cuts, metrics.reversals, metrics.flats,
            metrics.seen_flats, metrics.lost_while_still);
    CHECK(metrics.frames == 350);
    CHECK(rig.follower.observed());
    CHECK(rig.follower.converged());
    const GraphicsPoint end{450 + 160 * std::sin(7.5), 560 - 160 * std::cos(7.5)};
    CHECK(std::abs(rig.word(AMX_X) - end.x) <= 32);
    CHECK(std::abs(rig.word(AMX_Y) - end.y) <= 32);
}
