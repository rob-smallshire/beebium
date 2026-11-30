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

#ifndef BEEBIUM_LINUX_APP_TONES_HPP
#define BEEBIUM_LINUX_APP_TONES_HPP

#include <QColor>
#include <QIcon>
#include <QObject>
#include <QPalette>

class QWidget;

namespace beebium::linux_client {

// The client's tones beyond the desktop's text and surfaces, each derived
// from the desktop's palette so it holds in a light theme and a dark one
// alike (#324). A dark theme is not lights off: secondary text stays
// legible at a glance, disabled text reads as disabled, and outlines are
// quieter than any text. Desktop palettes do not give these reliably (a
// dark one may make Mid nearly white, PlaceholderText half-transparent
// black, or disabled text as bright as enabled), so the client mixes them
// from the text and its surface instead.

// The status hues, as dots and as the base of status text (legible_on).
inline const QColor ERROR_COLOUR{0xd0, 0x3b, 0x3b};
inline const QColor WARNING_COLOUR{0xd9, 0x7a, 0x00};
inline const QColor SUCCESS_COLOUR{0x2e, 0x9e, 0x44};

// The colour `toward` of the way from `from` to `to`, opaque.
QColor blend(const QColor& from, const QColor& to, double toward);

// The WCAG contrast ratio of two opaque colours, 1 to 21.
double contrast_ratio(const QColor& a, const QColor& b);

// How far from the surface toward the text each tone sits.
inline constexpr double SECONDARY_TOWARD_TEXT = 0.70;
inline constexpr double DISABLED_TOWARD_TEXT = 0.42;
inline constexpr double OUTLINE_TOWARD_TEXT = 0.22;

// Text a step back from the body text: details, captions, the status bar.
QColor secondary_text(const QPalette& palette);
// A control's or a label's text while disabled: below secondary text.
QColor disabled_text(const QPalette& palette, QPalette::ColorRole text, QPalette::ColorRole surface);
// An edge around a card or a badge, quieter than any text.
QColor outline(const QPalette& palette);

// The track a level or a tape's signal runs along: a groove a step darker
// than the surface in a dark palette, the palette's Mid in a light one.
QColor groove(const QPalette& palette);

// The hue as text on `surface` with at least `ratio` contrast: lightened
// on a dark surface, darkened on a light one, its hue kept. A status
// colour (an error's red, a warning's orange) stays recognisable and
// readable in either theme.
QColor legible_on(const QColor& colour, const QColor& surface, double ratio = 4.5);

// Whether the palette is a dark one: light text on a darker surface.
bool is_dark(const QPalette& palette);

// The palette with the client's tones in it: PlaceholderText is the
// secondary text colour (secondary text is drawn in that role throughout),
// the disabled group's text roles are the disabled text colour, and links
// read at least as well as body-sized text needs on the surface. In a
// dark palette the roles frames, rules and bevels are drawn in (Light,
// Midlight, Mid, Dark, Shadow) are brought down to quiet steps either side
// of the surface, as a light palette has them; a dark desktop palette may
// make them nearly white.
QPalette with_client_tones(const QPalette& palette);

// A label drawn as secondary text, in the role that carries it, smaller by
// `scale`. Follows the theme as it changes.
void make_secondary(QWidget* widget, double scale = 1.0);

// A standard icon (the style's own, drawn for a light theme) in the ink
// of the widget's button text, so it reads on a dark surface too; for a
// fallback where the desktop's icon theme has no icon of its own.
QIcon inked(const QIcon& icon, const QPalette& palette, int size);

// Puts the client's tones into the application's palette now, and again
// whenever the desktop's theme changes.
class ClientTones : public QObject {
public:
    explicit ClientTones(QObject* parent = nullptr);

    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void apply();

    bool pending_ = false;
};

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_TONES_HPP
