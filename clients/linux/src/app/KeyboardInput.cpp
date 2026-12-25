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

#include "app/KeyboardInput.hpp"

#include "app/HostDesktop.hpp"
#include "app/HostKeyboards.hpp"

#include "keyboard/EvdevCodes.hpp"

#include <QApplication>
#include <QFile>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <utility>

namespace beebium::linux_client {

namespace {

// The character a key gives without CTRL. Qt reports Ctrl+M as text "\r",
// but key() still names M; letters come back as capitals, so take the case
// SHIFT selects (R9).
std::string character_ignoring_ctrl(const QKeyEvent& event, bool shift_held) {
    const int key = event.key();
    if (key >= Qt::Key_A && key <= Qt::Key_Z) {
        return std::string(1, static_cast<char>((shift_held ? 'A' : 'a') + (key - Qt::Key_A)));
    }
    if (key >= Qt::Key_Space && key <= Qt::Key_AsciiTilde) {
        return std::string(1, static_cast<char>(key));
    }
    return {};
}

// The right Alt's key, KEY_RIGHTALT. On a layout with a third level it is
// AltGr, and part of the character a key types; where it is a plain Alt,
// the left Alt still serves the window. Either way it is never a window
// modifier (#381), though a mapping's `with` Alt is satisfied by either.
const HeldKeys::KeyId RIGHT_ALT_ID = "evdev:100";

HeldKeys::KeyId key_id(const QKeyEvent& event) {
    const auto evdev = evdev_for_xkb_keycode(event.nativeScanCode());
    return evdev ? "evdev:" + std::to_string(*evdev) : std::string("evdev:none");
}

}  // namespace

std::optional<HostKey> host_key_from_event(const QKeyEvent& event, HostModifiers held) {
    const auto evdev = evdev_for_xkb_keycode(event.nativeScanCode());
    if (!evdev) {
        return std::nullopt;
    }
    HostKey key;
    key.evdev = evdev;
    key.code = std::string(w3c_code_for_evdev(*evdev));
    key.modifiers = held;
    key.text = (held & MODIFIER_CONTROL)
                   ? character_ignoring_ctrl(event, (held & MODIFIER_SHIFT) != 0)
                   : event.text().toStdString();
    return key;
}

std::optional<MappingFile> built_in_mapping(const QString& name) {
    QFile file(QStringLiteral(":/keyboard-mappings/%1.json").arg(name));
    if (!file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    const QByteArray bytes = file.readAll();
    auto result = parse_mapping_file(
        std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())),
        host_keyboard_classes());
    if (auto* mapping = std::get_if<MappingFile>(&result)) {
        return std::move(*mapping);
    }
    return std::nullopt;
}

std::chrono::milliseconds break_hold_from(const char* value) {
    constexpr std::chrono::milliseconds fallback{0};
    if (value == nullptr || *value == '\0') {
        return fallback;
    }
    char* end = nullptr;
    errno = 0;
    const long long parsed = std::strtoll(value, &end, 10);
    if (errno != 0 || *end != '\0' || parsed < 0) {
        return fallback;
    }
    return std::chrono::milliseconds(parsed);
}

std::chrono::milliseconds break_hold_from_environment() {
    static const std::chrono::milliseconds hold = [] {
        const char* value = std::getenv("BEEBIUM_BREAK_HOLD_MS");
        const auto chosen = break_hold_from(value);
        std::fprintf(stderr, "beebium: Break fires after %lld ms held%s\n",
                     static_cast<long long>(chosen.count()),
                     value ? " (BEEBIUM_BREAK_HOLD_MS)" : "");
        return chosen;
    }();
    return hold;
}

KeyboardInput::KeyboardInput() : switched_off_pressed_([] { QApplication::beep(); }) {
    break_timer_.setSingleShot(true);
    QObject::connect(&break_timer_, &QTimer::timeout, [this] { fire_break(); });
    if (auto mapping = built_in_mapping(QStringLiteral("Logical"))) {
        mapping_ = std::move(*mapping);
    }
}

void KeyboardInput::set_mapping(MappingFile mapping) {
    // The machine's keys go up, but the host's modifiers are still down: a
    // chord that switched the mapping, held for another press, is still a
    // chord (#264).
    release_machine_keys();
    mapping_ = std::move(mapping);
    switches_.clear();
    // Switching synchronisation on is a sync point (7.3).
    sync_caps_lock();
    report_desktop_chords();
}

std::vector<std::pair<std::string, bool>> KeyboardInput::switchable_keys() const {
    auto keys = linux_client::switchable_keys(mapping_, table_);
    for (auto& [name, off] : keys) {
        const auto found = switches_.find(name);
        if (found != switches_.end()) {
            off = found->second;
        }
    }
    return keys;
}

void KeyboardInput::set_key_switched_off(const std::string& key, bool off) {
    switches_[key] = off;
}

bool KeyboardInput::press_named_key(std::string_view source, std::string_view name) {
    if (!send_) {
        return false;
    }
    ResolvedKey key;
    if (name == "Break") {
        key.role = KeyRole::break_key;
    } else {
        const auto ik = table_.ik_by_name(name);
        if (!ik) {
            return false;
        }
        key.ik_number = *ik;
        key.role = name == "Shift" ? KeyRole::shift : name == "Ctrl" ? KeyRole::ctrl : KeyRole::matrix;
    }
    const std::string id = std::string(source) + ":" + std::string(name);
    send_(held_.press(id, key));
    return true;
}

void KeyboardInput::release_named_key(std::string_view source, std::string_view name) {
    const auto events = held_.release(std::string(source) + ":" + std::string(name));
    if (send_ && !events.empty()) {
        send_(events);
    }
}

void KeyboardInput::set_caps_lock_sync_override(std::optional<bool> on) {
    caps_lock_sync_override_ = on;
    sync_caps_lock();
}

void KeyboardInput::sync_caps_lock() {
    if (!send_ || !caps_lock_sync_enabled() || !host_caps_lock_ || (guest_ready_ && !guest_ready_())) {
        return;
    }
    if (const auto host_on = host_caps_lock_()) {
        WireEvent sync;
        sync.action = WireAction::caps_lock_sync;
        sync.caps_lock_on = *host_on;
        send_({sync});
    }
}

void KeyboardInput::attach(BbcKeyTable table, Sender send) {
    release_all();
    table_ = std::move(table);
    send_ = std::move(send);
    // Connecting is a sync point (7.3).
    sync_caps_lock();
    report_desktop_chords();
}

void KeyboardInput::report_desktop_chords() const {
    // The chords of the mapping the desktop takes before this client sees
    // them, on stderr, once a process for each mapping (#376): resolved
    // against the machine's catalogue, so only once one is attached.
    if (table_.empty()) {
        return;
    }
    static std::set<std::string> reported;
    if (!reported.insert(mapping_.id).second) {
        return;
    }
    for (const std::string& line :
         desktop_chord_report(mapping_, table_, desktop_family(), display_server())) {
        std::fprintf(stderr, "%s\n", line.c_str());
    }
}

void KeyboardInput::detach() {
    release_all();
    send_ = nullptr;
    table_ = BbcKeyTable();
}

HostModifiers KeyboardInput::window_modifiers(const QKeyEvent& event) const {
    HostModifiers held = 0;
    for (const auto& [id, modifier] : host_modifiers_down_) {
        if (id != RIGHT_ALT_ID) {
            held |= modifier;
        }
    }
    // The event's own flags count too, so the rule holds for a modifier
    // pressed before the window had focus, except an Alt that is the
    // right Alt's: AltGr's, by the key tracked or by the event's group
    // switch, with no left Alt down.
    const auto flags = event.modifiers();
    if (flags.testFlag(Qt::MetaModifier)) {
        held |= MODIFIER_META;
    }
    const bool alt_gr = host_modifiers_down_.count(RIGHT_ALT_ID) != 0 ||
                        flags.testFlag(Qt::GroupSwitchModifier) ||
                        event.key() == Qt::Key_AltGr;
    if (flags.testFlag(Qt::AltModifier) && !alt_gr) {
        held |= MODIFIER_ALT;
    }
    return held;
}

HostModifiers KeyboardInput::held_modifiers() const {
    HostModifiers held = 0;
    for (const auto& [id, modifier] : host_modifiers_down_) {
        held |= modifier;
    }
    return held;
}

namespace {

constexpr HostModifiers NOT_THE_MACHINES = MODIFIER_ALT | MODIFIER_META;

bool bound_with_alt_or_meta(const MappingFile& mapping, const BbcKeyTable& table,
                            const std::string& code) {
    return std::any_of(mapping.keys.begin(), mapping.keys.end(), [&](const MappingEntry& e) {
        return e.applies && e.code && *e.code == code && (e.with & NOT_THE_MACHINES) &&
               machine_has_key(table, e);
    });
}

// A modifier key going down with Alt or Meta already held as the window's:
// part of a host chord, never the machine's (frontend-modifier-keys.md
// R11). Meta is the desktop's shortcut modifier, Alt the screen text
// selection's, and every chord on either is the window's or the desktop's,
// so a SHIFT or CTRL pressed under one would only be left down on the
// machine when the chord takes the input elsewhere. A modifier already down
// when Alt or Meta arrives is not affected.
bool modifier_under_host_chord(HostModifiers modifier, HostModifiers window_held) {
    return modifier != 0 && (window_held & NOT_THE_MACHINES);
}

}  // namespace

bool KeyboardInput::window_chord(const QKeyEvent& event) const {
    const auto host_key = host_key_from_event(event, held_modifiers());
    if (!host_key || modifier_for_code(host_key->code) != 0) {
        return false;
    }
    return (window_modifiers(event) & NOT_THE_MACHINES) &&
           !bound_with_alt_or_meta(mapping_, table_, host_key->code);
}

bool KeyboardInput::takes(const QKeyEvent& event) const {
    if (!send_ || window_chord(event)) {
        return false;
    }
    const auto host_key = host_key_from_event(event, held_modifiers());
    if (!host_key ||
        modifier_under_host_chord(modifier_for_code(host_key->code), window_modifiers(event))) {
        return false;
    }
    if (host_key->code == "CapsLock" && caps_lock_sync_enabled()) {
        return true;
    }
    // A switched-off key is still the machine's: it does nothing, rather
    // than becoming the window's.
    return resolve_key(mapping_, table_, *host_key, switches_).has_value();
}

bool KeyboardInput::track_host_modifier(const QKeyEvent& event) {
    const auto host_key = host_key_from_event(event, held_modifiers());
    if (!host_key) {
        return false;
    }
    const HostModifiers modifier = modifier_for_code(host_key->code);
    if (modifier == 0) {
        return false;
    }
    if (event.type() == QEvent::KeyRelease) {
        host_modifiers_down_.erase(key_id(event));
    } else {
        host_modifiers_down_[key_id(event)] = modifier;
    }
    return true;
}

bool KeyboardInput::key_press(const QKeyEvent& event) {
    if (event.isAutoRepeat()) {
        return true;  // the MOS runs its own repeat (R7)
    }
    const auto host_key = host_key_from_event(event, held_modifiers());
    if (!host_key) {
        return false;
    }
    // Tracked before resolving anything else, mapped or not: a later key's
    // `with` is decided by it.
    const HostModifiers modifier = modifier_for_code(host_key->code);
    if (modifier != 0) {
        host_modifiers_down_[key_id(event)] = modifier;
    }
    if (!send_ || window_chord(event)) {
        return false;
    }
    if (modifier_under_host_chord(modifier, window_modifiers(event))) {
        // Not the machine's yet: part of a host chord. Kept for a key the
        // machine takes while it is down, one the mapping binds with Alt or
        // Meta.
        if (const auto resolved = resolve_key(mapping_, table_, *host_key, switches_);
            resolved && resolved->role != KeyRole::switched_off) {
            withheld_modifiers_[key_id(event)] = *resolved;
        }
        return false;
    }
    // A synchronised Caps Lock is a toggle with its own path, never a held
    // key (7.3); unsynchronised, a mapping may bind it like any other key.
    if (host_key->code == "CapsLock" && caps_lock_sync_enabled()) {
        if (user_pressed_) {
            user_pressed_();
        }
        if (caps_lock_pressed_) {
            caps_lock_pressed_();
        }
        return true;
    }
    const auto resolved = resolve_key(mapping_, table_, *host_key, switches_);
    if (!resolved) {
        return false;
    }
    if (resolved->role == KeyRole::switched_off) {
        if (switched_off_pressed_) {
            switched_off_pressed_();
        }
        return true;
    }
    if (resolved->role == KeyRole::break_key && break_hold_.count() > 0) {
        // The machine's key, but not the machine's Break until it has been
        // held for the hold (#339).
        pending_break_.emplace(key_id(event), *resolved);
        break_timer_.start(break_hold_);
        return true;
    }
    if (user_pressed_) {
        user_pressed_();
    }
    // A modifier held back under Alt or Meta goes down first: the key it
    // came with is the machine's, and so is the chord.
    for (const auto& [id, withheld] : std::exchange(withheld_modifiers_, {})) {
        send_(held_.press(id, withheld));
    }
    send_(held_.press(key_id(event), *resolved));
    return true;
}

bool KeyboardInput::key_release(const QKeyEvent& event) {
    if (event.isAutoRepeat()) {
        return true;
    }
    host_modifiers_down_.erase(key_id(event));
    withheld_modifiers_.erase(key_id(event));
    if (pending_break_ && pending_break_->first == key_id(event)) {
        // Let go inside the hold: nothing was sent, and nothing is.
        break_timer_.stop();
        pending_break_.reset();
        return true;
    }
    // By identity alone: what the key resolved to was decided at its press,
    // and a release of a key never pressed sends nothing (R8).
    const auto events = held_.release(key_id(event));
    if (send_) {
        send_(events);
    }
    return !events.empty();
}

namespace {

// The keys of the held-key set a click's tap holds (#288): the key, and the
// host Shift and Ctrl held at the click, each its own for each key tapped,
// so taps that overlap release only their own.
HeldKeys::KeyId clicked_id(std::string_view part, std::string_view name) {
    return "reference" + std::string(part) + ":" + std::string(name);
}

void append(std::vector<WireEvent>& to, const std::vector<WireEvent>& events) {
    to.insert(to.end(), events.begin(), events.end());
}

}  // namespace

bool KeyboardInput::press_clicked_key(std::string_view name, bool bbc_shift, bool bbc_ctrl,
                                      HostModifiers held) {
    if (!send_) {
        return false;
    }
    ResolvedKey key;
    if (name == "Break") {
        key.role = KeyRole::break_key;
    } else {
        const auto ik = table_.ik_by_name(name);
        if (!ik) {
            return false;
        }
        key.ik_number = *ik;
        key.role = name == "Shift"  ? KeyRole::shift
                   : name == "Ctrl" ? KeyRole::ctrl
                                    : KeyRole::matrix;
    }
    key.bbc_shift = bbc_shift;
    key.bbc_ctrl = bbc_ctrl;
    // The click's Shift and Ctrl are held as the user's own modifiers, so
    // the set's reconciliation sends one only if none of its keys already
    // has it down, and takes it up only when none does.
    std::vector<WireEvent> events;
    ResolvedKey modifier;
    if (held & MODIFIER_SHIFT) {
        modifier.role = KeyRole::shift;
        append(events, held_.press(clicked_id("-shift", name), modifier));
    }
    if (held & MODIFIER_CONTROL) {
        modifier.role = KeyRole::ctrl;
        append(events, held_.press(clicked_id("-ctrl", name), modifier));
    }
    append(events, held_.press(clicked_id("", name), key));
    if (!events.empty()) {
        send_(events);
    }
    return true;
}

void KeyboardInput::release_clicked_key(std::string_view name) {
    std::vector<WireEvent> events = held_.release(clicked_id("", name));
    append(events, held_.release(clicked_id("-shift", name)));
    append(events, held_.release(clicked_id("-ctrl", name)));
    if (send_ && !events.empty()) {
        send_(events);
    }
}

void KeyboardInput::press_break() {
    if (!send_) {
        return;
    }
    ResolvedKey key;
    key.role = KeyRole::break_key;
    if (user_pressed_) {
        user_pressed_();
    }
    send_(held_.press(QStringLiteral("bbc:Break").toStdString(), key));
}

void KeyboardInput::release_break() {
    const auto events = held_.release("bbc:Break");
    if (send_) {
        send_(events);
    }
}

void KeyboardInput::yield_to_window() {
    release_machine_keys();
}

void KeyboardInput::fire_break() {
    if (!pending_break_) {
        return;
    }
    const auto [id, key] = *std::exchange(pending_break_, std::nullopt);
    if (!send_) {
        return;
    }
    if (user_pressed_) {
        user_pressed_();
    }
    for (const auto& [withheld_id, withheld] : std::exchange(withheld_modifiers_, {})) {
        send_(held_.press(withheld_id, withheld));
    }
    // SHIFT and CTRL as the machine has them now: a Ctrl pressed during
    // the hold makes it Ctrl-Break.
    send_(held_.press(id, key));
}

void KeyboardInput::release_machine_keys() {
    break_timer_.stop();
    pending_break_.reset();
    const auto events = held_.release_all();
    if (send_) {
        send_(events);
    }
}

void KeyboardInput::release_all() {
    host_modifiers_down_.clear();
    withheld_modifiers_.clear();
    release_machine_keys();
}

}  // namespace beebium::linux_client
