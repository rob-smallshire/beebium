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

#include "app/Tones.hpp"

#include <QApplication>
#include <QEvent>
#include <QFont>
#include <QPainter>
#include <QPixmap>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <cmath>

namespace beebium::linux_client {

namespace {

double channel_luminance(double value) {
    return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
}

double luminance(const QColor& colour) {
    return 0.2126 * channel_luminance(colour.redF()) + 0.7152 * channel_luminance(colour.greenF()) +
           0.0722 * channel_luminance(colour.blueF());
}

// The palette's colour for a role as drawn in an active window.
QColor active(const QPalette& palette, QPalette::ColorRole role) {
    return palette.color(QPalette::Active, role);
}

}  // namespace

QColor blend(const QColor& from, const QColor& to, double toward) {
    const double t = std::clamp(toward, 0.0, 1.0);
    const auto mix = [t](double a, double b) { return a + (b - a) * t; };
    return QColor::fromRgbF(static_cast<float>(mix(from.redF(), to.redF())),
                            static_cast<float>(mix(from.greenF(), to.greenF())),
                            static_cast<float>(mix(from.blueF(), to.blueF())));
}

double contrast_ratio(const QColor& a, const QColor& b) {
    const double la = luminance(a);
    const double lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

QColor secondary_text(const QPalette& palette) {
    return blend(active(palette, QPalette::Window), active(palette, QPalette::WindowText),
                 SECONDARY_TOWARD_TEXT);
}

QColor disabled_text(const QPalette& palette, QPalette::ColorRole text, QPalette::ColorRole surface) {
    return blend(active(palette, surface), active(palette, text), DISABLED_TOWARD_TEXT);
}

QColor outline(const QPalette& palette) {
    return blend(active(palette, QPalette::Window), active(palette, QPalette::WindowText),
                 OUTLINE_TOWARD_TEXT);
}

QColor groove(const QPalette& palette) {
    return is_dark(palette) ? blend(active(palette, QPalette::Window), Qt::black, 0.30)
                            : active(palette, QPalette::Mid);
}

QIcon inked(const QIcon& icon, const QPalette& palette, int size) {
    QIcon result;
    for (QIcon::Mode mode : {QIcon::Normal, QIcon::Disabled}) {
        QPixmap pixmap = icon.pixmap(size, size);
        QPainter painter(&pixmap);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(pixmap.rect(),
                         mode == QIcon::Normal
                             ? active(palette, QPalette::ButtonText)
                             : disabled_text(palette, QPalette::ButtonText, QPalette::Button));
        painter.end();
        result.addPixmap(pixmap, mode);
    }
    return result;
}

QColor legible_on(const QColor& colour, const QColor& surface, double ratio) {
    const QColor extreme = luminance(surface) < 0.18 ? QColor(Qt::white) : QColor(Qt::black);
    QColor shown = colour.toRgb();
    for (double toward = 0.0; toward <= 1.0 && contrast_ratio(shown, surface) < ratio; toward += 0.05) {
        shown = blend(colour, extreme, toward);
    }
    return shown;
}

bool is_dark(const QPalette& palette) {
    return luminance(active(palette, QPalette::Window)) < luminance(active(palette, QPalette::WindowText));
}

QPalette with_client_tones(const QPalette& palette) {
    QPalette toned = palette;
    if (is_dark(palette)) {
        const QColor surface = active(palette, QPalette::Window);
        const QColor text = active(palette, QPalette::WindowText);
        const QColor black(Qt::black);
        for (QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
            toned.setColor(group, QPalette::Light, blend(surface, text, 0.15));
            toned.setColor(group, QPalette::Midlight, blend(surface, text, 0.08));
            toned.setColor(group, QPalette::Mid, blend(surface, text, OUTLINE_TOWARD_TEXT));
            toned.setColor(group, QPalette::Dark, blend(surface, black, 0.30));
            toned.setColor(group, QPalette::Shadow, blend(surface, black, 0.55));
        }
    }
    const QColor secondary = secondary_text(palette);
    const QColor dim = disabled_text(palette, QPalette::WindowText, QPalette::Window);
    for (QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive}) {
        toned.setColor(group, QPalette::PlaceholderText, secondary);
    }
    toned.setColor(QPalette::Disabled, QPalette::PlaceholderText, dim);
    toned.setColor(QPalette::Disabled, QPalette::WindowText, dim);
    toned.setColor(QPalette::Disabled, QPalette::Text,
                   disabled_text(palette, QPalette::Text, QPalette::Base));
    toned.setColor(QPalette::Disabled, QPalette::ButtonText,
                   disabled_text(palette, QPalette::ButtonText, QPalette::Button));
    // A palette left with Qt's default link blue is unreadable on a dark
    // surface; a link keeps its hue and reads.
    const QColor surface = active(palette, QPalette::Window);
    for (QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive}) {
        for (QPalette::ColorRole role : {QPalette::Link, QPalette::LinkVisited}) {
            toned.setColor(group, role, legible_on(palette.color(group, role), surface));
        }
    }
    return toned;
}

void make_secondary(QWidget* widget, double scale) {
    widget->setForegroundRole(QPalette::PlaceholderText);
    if (scale != 1.0) {
        QFont font = widget->font();
        font.setPointSizeF(font.pointSizeF() * scale);
        widget->setFont(font);
    }
}

ClientTones::ClientTones(QObject* parent) : QObject(parent) {
    apply();
    qApp->installEventFilter(this);
}

bool ClientTones::eventFilter(QObject* watched, QEvent* event) {
    // The desktop's theme changed: its new palette has arrived without the
    // client's tones, which are mixed again from it, once, after every
    // window has heard.
    if (event->type() == QEvent::ThemeChange && !pending_) {
        pending_ = true;
        QTimer::singleShot(0, this, [this] {
            pending_ = false;
            apply();
        });
    }
    return QObject::eventFilter(watched, event);
}

void ClientTones::apply() {
    QApplication::setPalette(with_client_tones(QApplication::palette()));
}

}  // namespace beebium::linux_client
