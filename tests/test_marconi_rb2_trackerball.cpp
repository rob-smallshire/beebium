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

// The Marconi RB2 Tracker Ball (#211): its wiring, the extension, and software
// that reads it as Marconi's does. What every quadrature pointer shares is in
// test_amx_mouse.

#include "MarconiRb2TrackerballExtension.hpp"
#include "test_temp_paths.hpp"

#include <catch2/catch_test_macros.hpp>

#include <beebium/Machines.hpp>
#include <beebium/disc/DiscLoader.hpp>
#include <beebium/extension/AttachmentPlan.hpp>
#include <beebium/extension/ExtensionContext.hpp>
#include <beebium/extension/PluginLoader.hpp>
#include <beebium/extension/PointingDeviceRegistry.hpp>
#include <beebium/extension/UserPort.hpp>
#include <beebium/pointing/PointerFollower.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace beebium;

namespace {

const std::filesystem::path ROM_DIRPATH = BEEBIUM_ROM_DIR;
const std::filesystem::path ASSETS_DIRPATH = BEEBIUM_TEST_ASSETS_DIR;

std::vector<uint8_t> load_rom(std::string_view filename) {
    std::ifstream file(ROM_DIRPATH / filename, std::ios::binary);
    REQUIRE(file);
    return {std::istreambuf_iterator<char>(file), {}};
}

bool beebasm_available() {
    return std::system("beebasm --help >/dev/null 2>&1") == 0;
}

// The ball, and how long after each falling edge of X1 the software counted it.
struct TimedBall : UserPortDevice {
    MarconiRb2TrackerballExtension ball;
    uint8_t last_cb1 = 1;
    uint64_t ticks = 0;
    uint64_t edge_tick = 0;

    uint8_t update_port_b(uint8_t output, uint8_t ddr) override {
        return ball.update_port_b(output, ddr);
    }
    void update_control_lines(uint8_t& cb1, uint8_t& cb2) override {
        ++ticks;
        ball.update_control_lines(cb1, cb2);
        if (last_cb1 && !cb1) edge_tick = ticks;
        last_cb1 = cb1;
    }
};

// A Model B running tests/assets/pointing/read_ball.asm.
struct BallRig {
    ModelB machine;
    TimedBall timed;
    MarconiRb2TrackerballExtension& ball = timed.ball;

    BallRig() {
        auto& memory = machine.memory();
        const auto mos = load_rom("acorn-mos_1_20.rom");
        const auto basic = load_rom("bbc-basic_2.rom");
        const auto dfs = load_rom("acorn-dfs_2_26.rom");
        memory.load_mos(mos.data(), mos.size());
        memory.load_basic(basic.data(), basic.size());
        memory.load_sideways_rom(14, dfs.data(), dfs.size());
        memory.install_acorn_1770();
        memory.user_port().attach(timed);

        const auto ssd_filepath = beebium::test::unique_temp_path("beebium_read_ball_", ".ssd");
        const std::string command =
            "beebasm -i " + (ASSETS_DIRPATH / "pointing" / "read_ball.asm").string() + " -do " +
            ssd_filepath.string() + " -boot PROG -title BALL >/dev/null 2>&1";
        REQUIRE(std::system(command.c_str()) == 0);
        auto disc = load_disc_from_url_or_filepath(ssd_filepath.string());
        REQUIRE(disc.success());
        memory.disc_drive(0)->insert(std::move(disc.disc));
        // SHIFT held through the reset boots the disc.
        memory.system_via_peripheral.key_down(0, 0);
        machine.reset();
        machine.run(2'000'000);
        memory.system_via_peripheral.key_up(0, 0);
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

    void move(int dx, int dy) {
        ball.move(dx, dy);
        while (ball.owed().x != 0 || ball.owed().y != 0) machine.run(1000);
        machine.run(10'000);
    }

    uint8_t buttons() {
        machine.write(0x70, 0x00);
        for (int i = 0; i < 100 && machine.peek(0x70) != 0xFF; ++i) machine.run(10'000);
        REQUIRE(machine.peek(0x70) == 0xFF);
        return machine.peek(0x78);
    }
};

}  // namespace

TEST_CASE("The RB2 wiring leads with X1 for right and with Y2 for up", "[rb2_trackerball]") {
    using Pair = std::pair<int, int>;
    const auto trace = [](bool x_axis, int counts) {
        QuadratureEngine engine;
        const auto pair = [&] {
            const uint8_t pins = RB2_POINTER_WIRING.port_b(engine);
            return x_axis ? Pair{RB2_POINTER_WIRING.cb1(engine), (pins & 0x08) ? 1 : 0}
                          : Pair{RB2_POINTER_WIRING.cb2(engine), (pins & 0x10) ? 1 : 0};
        };
        std::vector<Pair> seen{pair()};
        engine.request(x_axis ? counts : 0, x_axis ? 0 : counts);
        for (int i = 0; i < 5000; ++i) {
            engine.tick();
            if (pair() != seen.back()) seen.push_back(pair());
        }
        return seen;
    };
    // The pulse line, then the level line: X1 and X2, or Y2 and Y1.
    const std::vector<Pair> positive = {{1, 0}, {1, 1}, {0, 1}, {0, 0}, {1, 0}};
    const std::vector<Pair> negative = {{1, 0}, {0, 0}, {0, 1}, {1, 1}, {1, 0}};
    CHECK(trace(true, 1) == positive);
    CHECK(trace(true, -1) == negative);
    CHECK(trace(false, 1) == positive);
    CHECK(trace(false, -1) == negative);
}

TEST_CASE("The RB2's buttons are active low and its unused pins read 1", "[rb2_trackerball]") {
    MarconiRb2TrackerballExtension ball;
    // PB3 and PB4 are the level waves, low at rest.
    CHECK(ball.update_port_b(0x00, 0x00) == 0xE7);
    ball.set_button("left", true);
    CHECK(ball.update_port_b(0x00, 0x00) == 0xE6);
    ball.set_button("middle", true);
    CHECK(ball.update_port_b(0x00, 0x00) == 0xE4);
    ball.set_button("right", true);
    CHECK(ball.update_port_b(0x00, 0x00) == 0xE0);
}

TEST_CASE("The tracker ball lists itself with its three buttons", "[rb2_trackerball]") {
    ModelBHardware hardware;
    PointingDeviceRegistry registry;
    ExtensionContext ctx(nullptr, &hardware.user_port());
    ctx.set_pointing_device_registry(&registry);
    MarconiRb2TrackerballExtension ball;
    ball.init(ctx);
    REQUIRE(registry.devices().size() == 1);
    CHECK(registry.devices()[0]->display_name() == "Marconi RB2 Tracker Ball");
    std::string names;
    for (const auto& button : registry.devices()[0]->buttons()) {
        names += std::string(button.id) + " ";
    }
    CHECK(names == "left middle right ");
    ball.shutdown();
    CHECK(registry.devices().empty());
}

TEST_CASE("The user port holds the tracker ball or the AMX Mouse, not both", "[rb2_trackerball]") {
    PluginLoader loader;
    const auto manifests = loader.scan_manifests(BEEBIUM_EXTENSIONS_SOURCE_DIRPATH);
    const auto* ball = PluginLoader::find_manifest(manifests, "marconi-rb2-trackerball");
    const auto* mouse = PluginLoader::find_manifest(manifests, "amx-mouse");
    REQUIRE(ball != nullptr);
    REQUIRE(mouse != nullptr);
    const auto problems = check_attachments({{"amx-mouse", {}}, {"marconi-rb2-trackerball", {}}},
                                            {mouse, ball}, {"user-port"});
    REQUIRE(problems.size() == 1);
    CHECK(problems[0].instance == 1);
    CHECK(problems[0].message == "User Port holds at most 1 extension");
}

TEST_CASE("Software counts the tracker ball's motion and reads its buttons",
          "[rb2_trackerball][e2e]") {
    if (!beebasm_available()) SKIP("beebasm not found");
    BallRig rig;
    REQUIRE(rig.x() == 320);
    REQUIRE(rig.y() == 250);
    rig.move(100, 0);
    CHECK(rig.x() == 420);
    CHECK(rig.y() == 250);
    rig.move(-40, 0);
    CHECK(rig.x() == 380);
    rig.move(0, 100);
    CHECK(rig.y() == 350);
    rig.move(0, -40);
    CHECK(rig.y() == 310);
    rig.move(50, -60);
    CHECK(rig.x() == 430);
    CHECK(rig.y() == 250);
    rig.move(500, 500);
    CHECK(rig.x() == 635);
    CHECK(rig.y() == 507);

    CHECK(rig.buttons() == 7);
    const std::pair<const char*, uint8_t> buttons[] = {{"left", 6}, {"middle", 5}, {"right", 3}};
    for (const auto& [id, pins] : buttons) {
        INFO(id);
        rig.ball.set_button(id, true);
        CHECK(rig.buttons() == pins);
        rig.ball.set_button(id, false);
        CHECK(rig.buttons() == 7);
    }
}

TEST_CASE("Software reads the tracker ball's direction well within half a count",
          "[rb2_trackerball][e2e]") {
    if (!beebasm_available()) SKIP("beebasm not found");
    BallRig rig;
    std::vector<int> latencies;
    int last = rig.x();
    rig.ball.move(-300, 0);
    while (rig.ball.owed().x != 0) {
        rig.machine.run(2);
        if (rig.x() == last) continue;
        last = rig.x();
        latencies.push_back(static_cast<int>(rig.timed.ticks - rig.timed.edge_tick));
    }
    REQUIRE(latencies.size() >= 300);
    CHECK(*std::max_element(latencies.begin(), latencies.end()) <
          static_cast<int>(MarconiRb2TrackerballExtension::CONFIG.ticks_per_count / 2));
}

TEST_CASE("A pointer in a program's own units is kept under the host's",
          "[rb2_trackerball][e2e]") {
    if (!beebasm_available()) SKIP("beebasm not found");
    BallRig rig;
    MachineRam<ModelB::Memory> ram(rig.machine.memory());
    PointerFollower follower(rig.ball);
    PointerVariable x{"main_ram", 0x72, 1, 0, 635};
    x.scale = 1279.0 / 635;
    PointerVariable y{"main_ram", 0x74, 1, 0, 507};
    y.scale = 1023.0 / 507;
    follower.know({{x}, {y}});
    const auto frame = [&] {
        rig.machine.run(40'000);
        follower.frame(ram);
    };
    GraphicsPoint hand{640, 512};
    const auto report = [&](GraphicsPoint at) {
        hand = at;
        follower.point_at(at);
    };
    for (int i = 0; i < 100 && !follower.observed(); ++i) {
        const double angle = i * 2 * 3.14159265 / 75;
        report({640 + 200 * std::sin(angle), 512 + 200 * (1 - std::cos(angle))});
        frame();
    }
    REQUIRE(follower.observed());
    // The hand goes to the target at 400 units a second, then circles it on
    // the screen's side until the ball's pointer is under it.
    const auto come_to = [&](GraphicsPoint to) {
        const GraphicsPoint from = hand;
        const int frames =
            std::max(1, static_cast<int>(std::ceil(std::hypot(to.x - from.x, to.y - from.y) / 8)));
        for (int i = 1; i <= frames; ++i) {
            const double u = static_cast<double>(i) / frames;
            report({from.x + u * (to.x - from.x), from.y + u * (to.y - from.y)});
            frame();
        }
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
    };
    for (const GraphicsPoint target : {GraphicsPoint{100, 900}, GraphicsPoint{1279, 1023},
                                       GraphicsPoint{0, 0}, GraphicsPoint{640, 512}}) {
        come_to(target);
        for (int i = 0; i < 10; ++i) frame();
        CHECK(std::abs(rig.x() * x.scale - target.x) <= 4);
        CHECK(std::abs(rig.y() * y.scale - target.y) <= 4);
        CHECK(follower.converged());
        CHECK_FALSE(follower.constrained());
    }
}
