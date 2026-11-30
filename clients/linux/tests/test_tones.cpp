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

// The client's tones against real desktop palettes, light and dark (#324).

#include "app/Tones.hpp"

#include "ThemePalettes.hpp"

#include <QApplication>
#include <QLabel>
#include <QStyle>
#include <QStyleFactory>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdlib>
#include <string>
#include <utility>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;

namespace {

std::pair<std::string, QPalette> desktop_palette(int which) {
    switch (which) {
    case 0: return {"Raspberry Pi OS dark (PiXonyx)", pixonyx()};
    case 1: return {"GNOME-style dark Fusion", gnome_dark()};
    default: return {"Fusion light", QStyleFactory::create(QStringLiteral("Fusion"))->standardPalette()};
    }
}

QColor window_of(const QPalette& palette) {
    return palette.color(QPalette::Active, QPalette::Window);
}

}  // namespace

TEST_CASE("The contrast ratio is WCAG's", "[tones]") {
    CHECK(contrast_ratio(Qt::black, Qt::white) == 21.0);
    CHECK(contrast_ratio(Qt::white, Qt::white) == 1.0);
    CHECK(contrast_ratio(Qt::white, Qt::black) == contrast_ratio(Qt::black, Qt::white));
}

TEST_CASE("Secondary text reads at a glance in every desktop theme, and disabled text below it",
          "[tones]") {
    const auto [name, palette] = desktop_palette(GENERATE(0, 1, 2));
    INFO(name);
    const QColor surface = window_of(palette);
    const double body = contrast_ratio(palette.color(QPalette::Active, QPalette::WindowText), surface);
    const double secondary = contrast_ratio(secondary_text(palette), surface);
    const double disabled =
        contrast_ratio(disabled_text(palette, QPalette::WindowText, QPalette::Window), surface);
    const double edge = contrast_ratio(outline(palette), surface);
    // The AA threshold for body-sized text.
    CHECK(secondary >= 4.5);
    CHECK(secondary < body);
    // Readable, and plainly a step below secondary.
    CHECK(disabled >= 2.2);
    CHECK(disabled < secondary * 0.75);
    // An edge is seen, and is quieter than any text.
    CHECK(edge >= 1.2);
    CHECK(edge < disabled);
}

TEST_CASE("The client's palette carries its tones in the roles that draw them", "[tones]") {
    const auto [name, palette] = desktop_palette(GENERATE(0, 1, 2));
    INFO(name);
    const QPalette toned = with_client_tones(palette);
    CHECK(toned.color(QPalette::Active, QPalette::PlaceholderText) == secondary_text(palette));
    CHECK(toned.color(QPalette::Inactive, QPalette::PlaceholderText) == secondary_text(palette));
    CHECK(toned.color(QPalette::Disabled, QPalette::WindowText) ==
          disabled_text(palette, QPalette::WindowText, QPalette::Window));
    CHECK(toned.color(QPalette::Disabled, QPalette::ButtonText) ==
          disabled_text(palette, QPalette::ButtonText, QPalette::Button));
    CHECK(toned.color(QPalette::Disabled, QPalette::Text) ==
          disabled_text(palette, QPalette::Text, QPalette::Base));
    // An enabled button's text stands well clear of a disabled one's.
    const QColor button = palette.color(QPalette::Active, QPalette::Button);
    CHECK(contrast_ratio(toned.color(QPalette::Active, QPalette::ButtonText), button) >
          1.8 * contrast_ratio(toned.color(QPalette::Disabled, QPalette::ButtonText), button));
    // The desktop's own text and surfaces are left as they are.
    for (QPalette::ColorRole role : {QPalette::Window, QPalette::WindowText, QPalette::Base, QPalette::Text,
                                     QPalette::Button, QPalette::ButtonText, QPalette::Highlight}) {
        CHECK(toned.color(QPalette::Active, role) == palette.color(QPalette::Active, role));
    }
}

TEST_CASE("In a dark palette frames and rules are quiet; a light palette's are left alone", "[tones]") {
    const auto [name, palette] = desktop_palette(GENERATE(0, 1, 2));
    INFO(name);
    const QPalette toned = with_client_tones(palette);
    const QColor surface = window_of(palette);
    if (!is_dark(palette)) {
        for (QPalette::ColorRole role : {QPalette::Light, QPalette::Midlight, QPalette::Mid, QPalette::Dark,
                                         QPalette::Shadow}) {
            CHECK(toned.color(QPalette::Active, role) == palette.color(QPalette::Active, role));
        }
        return;
    }
    // No frame role louder against the surface than an outline.
    const double edge = contrast_ratio(outline(palette), surface) + 0.01;
    for (QPalette::ColorRole role : {QPalette::Light, QPalette::Midlight, QPalette::Mid}) {
        CHECK(contrast_ratio(toned.color(QPalette::Active, role), surface) <= edge);
    }
    CHECK(contrast_ratio(toned.color(QPalette::Active, QPalette::Light), surface) > 1.05);
    // The shades go darker than the surface, Shadow the furthest.
    CHECK(contrast_ratio(toned.color(QPalette::Active, QPalette::Dark), Qt::black) <
          contrast_ratio(surface, Qt::black));
    CHECK(contrast_ratio(toned.color(QPalette::Active, QPalette::Shadow), Qt::black) <
          contrast_ratio(toned.color(QPalette::Active, QPalette::Dark), Qt::black));
}

TEST_CASE("Links read on the surface in every desktop theme, their hue kept", "[tones]") {
    const auto [name, palette] = desktop_palette(GENERATE(0, 1, 2));
    INFO(name);
    const QPalette toned = with_client_tones(palette);
    for (QPalette::ColorRole role : {QPalette::Link, QPalette::LinkVisited}) {
        CHECK(contrast_ratio(toned.color(QPalette::Active, role), window_of(palette)) >= 4.5);
        CHECK(std::abs(toned.color(QPalette::Active, role).hslHue() -
                       palette.color(QPalette::Active, role).hslHue()) <= 2);
    }
}

TEST_CASE("A groove is recessed in a dark palette, and the accent along it plain", "[tones]") {
    const auto [name, palette] = desktop_palette(GENERATE(0, 1, 2));
    INFO(name);
    const QColor track = groove(palette);
    if (is_dark(palette)) {
        CHECK(contrast_ratio(track, Qt::black) < contrast_ratio(window_of(palette), Qt::black));
    } else {
        CHECK(track == palette.color(QPalette::Active, QPalette::Mid));
    }
    const QColor accent = legible_on(palette.color(QPalette::Active, QPalette::Highlight), track, 2.5);
    CHECK(contrast_ratio(accent, track) >= 2.5);
}

TEST_CASE("A fallback icon is inked in the button text, its disabled form dimmer", "[tones]") {
    QPixmap black(16, 16);
    black.fill(Qt::black);
    const QPalette palette = pixonyx();
    const QIcon icon = inked(QIcon(black), palette, 16);
    CHECK(icon.pixmap(16, 16).toImage().pixelColor(8, 8) == palette.color(QPalette::Active, QPalette::ButtonText));
    CHECK(icon.pixmap(16, 16, QIcon::Disabled).toImage().pixelColor(8, 8).rgb() ==
          disabled_text(palette, QPalette::ButtonText, QPalette::Button).rgb());
}

TEST_CASE("Raspberry Pi OS's and GNOME's dark palettes are dark, Fusion's own is not", "[tones]") {
    CHECK(is_dark(pixonyx()));
    CHECK(is_dark(gnome_dark()));
    CHECK_FALSE(is_dark(QStyleFactory::create(QStringLiteral("Fusion"))->standardPalette()));
}

TEST_CASE("A status colour as text is made legible on the surface, its hue kept", "[tones]") {
    const auto [name, palette] = desktop_palette(GENERATE(0, 1, 2));
    INFO(name);
    const QColor surface = window_of(palette);
    for (const QColor status : {QColor(0xd0, 0x3b, 0x3b), QColor(0xd9, 0x7a, 0x00), QColor(0x2e, 0x9e, 0x44)}) {
        const QColor shown = legible_on(status, surface);
        CHECK(contrast_ratio(shown, surface) >= 4.5);
        CHECK(std::abs(shown.hslHue() - status.hslHue()) <= 2);
    }
    // Already legible: unchanged.
    CHECK(legible_on(Qt::white, Qt::black) == QColor(Qt::white));
}

TEST_CASE("A secondary label is drawn in the secondary role and follows the palette", "[tones]") {
    QLabel label(QStringLiteral("detail"));
    const double size = label.font().pointSizeF();
    make_secondary(&label, 0.9);
    CHECK(label.foregroundRole() == QPalette::PlaceholderText);
    CHECK(label.font().pointSizeF() == size * 0.9);
}
