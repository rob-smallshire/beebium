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

#ifndef BEEBIUM_LINUX_APP_KEYBOARD_INPUT_HPP
#define BEEBIUM_LINUX_APP_KEYBOARD_INPUT_HPP

#include "keyboard/BbcKeyTable.hpp"
#include "keyboard/HeldKeys.hpp"
#include "keyboard/KeyResolver.hpp"
#include "keyboard/MappingFile.hpp"

#include <QKeyEvent>
#include <QString>
#include <QTimer>

#include <chrono>
#include <functional>
#include <string_view>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace beebium::linux_client {

// The physical identity and character of a Qt key event, as resolution needs
// them, given the host modifiers held besides it. Nullopt for an event with
// no physical key (synthesised).
std::optional<HostKey> host_key_from_event(const QKeyEvent& event, HostModifiers held);

// A built-in mapping (docs/keyboard-mapping-files.md 5), from the copies of
// the conformance corpus compiled into the client: "Logical", or a game's
// name. Nullopt for an unknown name.
std::optional<MappingFile> built_in_mapping(const QString& name);

// How long Break's host key must be held before the machine's Break line
// goes down (#339), from a BEEBIUM_BREAK_HOLD_MS value: whole milliseconds,
// 0 to fire at the press. Under trial and off by default: none when unset or
// not understood.
std::chrono::milliseconds break_hold_from(const char* value);
// The hold this run uses: read from the environment once, and told on stderr.
std::chrono::milliseconds break_hold_from_environment();

// Where the keyboard's keys go now: to the machine while the display has
// focus and a machine is attached, else to the application (client
// specification 7.1, 13.2). Shown in the status bar.
enum class KeysGoTo { machine, application };

inline KeysGoTo keys_go_to(bool display_focused, bool machine_attached) {
    return display_focused && machine_attached ? KeysGoTo::machine : KeysGoTo::application;
}

// The keyboard path of one machine window: Qt key events in, wire events out
// through `send`, on the GUI thread (client specification 7.1, 7.2, 7.4).
class KeyboardInput {
public:
    using Sender = std::function<void(const std::vector<WireEvent>&)>;

    KeyboardInput();

    // Resolve with this mapping from now on. Keys already down are released
    // first, so none is left resolved by the old one, and the user's key
    // switches start again from the new mapping's defaults.
    void set_mapping(MappingFile mapping);
    const MappingFile& mapping() const { return mapping_; }

    // Connected: resolve against this server's catalogue and send with `send`.
    void attach(BbcKeyTable table, Sender send);

    // Disconnected: release what is held, then send nothing more.
    void detach();

    bool attached() const { return static_cast<bool>(send_); }

    // BREAK from a control rather than a key (5.5): held like any key, in
    // the one held-key set, so focus loss and detaching release it (R10).
    void press_break();
    void release_break();

    // A BBC key by its catalogue name ("Shift Lock", or "Break"), as a
    // control rather than a host key presses it: an LED's related key (10).
    // It goes in the one held-key set, keyed "<source>:<name>" so paths are
    // told apart, so release_all() covers it (rule R10); Break keeps its own
    // message. False when detached or the catalogue has no such key.
    bool press_named_key(std::string_view source, std::string_view name);
    void release_named_key(std::string_view source, std::string_view name);

    // A BBC key tapped by a click on its row of the labelled keys (#288),
    // through the one held-key set (R10) as the mapped host key would be:
    // with the SHIFT and CTRL its entry holds, and the host Shift and Ctrl
    // held at the click as the machine's. A modifier the keyboard path
    // already holds down on the machine stays down across the tap and is
    // not released by it; only what the click asserted comes up. Break goes
    // down and up as Break, the hold not applying. False when detached or
    // the catalogue has no such key.
    bool press_clicked_key(std::string_view name, bool bbc_shift, bool bbc_ctrl,
                           HostModifiers held);
    void release_clicked_key(std::string_view name);

    // Whether a key would go to the machine rather than to the application,
    // for deciding shortcut overrides. Not while detached, and not with Alt
    // or Meta held unless the mapping binds this key with one of them, Alt being the host's menu key here
    // (frontend-modifier-keys.md R5). A modifier key pressed with Alt or
    // Meta held is never the machine's: it is part of a host chord (R11).
    bool takes(const QKeyEvent& event) const;
    // A key other than a modifier, pressed with the left Alt or Meta, that
    // the mapping does not bind with either: the window's. The BBC Micro has
    // neither key, so every application shortcut of the machine window
    // carries one (WindowShortcuts.hpp), and such a chord is never typed.
    // The right Alt is AltGr, part of the character, never the window's: a
    // key under it is typed as its text, as a plain key would be (#381).
    bool window_chord(const QKeyEvent& event) const;
    // A window chord is about to fire: the CTRL and SHIFT that reached the
    // machine on their way down come up now, never left held. Which host
    // modifiers are physically down is kept: the chord may be pressed again.
    void yield_to_window();

    // A host gesture owns the qualifier modifiers (a screen text
    // selection): a modifier key's press or release is tracked, so later
    // keys resolve with what is physically down, but nothing reaches the
    // machine. False, and nothing tracked, for any other key.
    bool track_host_modifier(const QKeyEvent& event);

    // How long Break's host key must be held before the machine's Break
    // line goes down: a shorter press sends nothing, a stray touch of the key
    // no reset. When it elapses, Break goes down with the machine's SHIFT and
    // CTRL as they are then, and comes up with the key. Zero, the default,
    // asserts Break at the press.
    void set_break_hold(std::chrono::milliseconds hold) { break_hold_ = hold; }

    // Return true if the event was the machine's.
    bool key_press(const QKeyEvent& event);
    bool key_release(const QKeyEvent& event);

    // Focus loss or a host takeover: release everything, now (R4, R5), and
    // forget which host modifiers were down; their releases go elsewhere.
    void release_all();

    // The host modifiers held now, from tracking (section 4).
    HostModifiers held_modifiers() const;
    // The modifiers held as the window's, for an event: those tracked and
    // those the event carries, the right Alt not among them.
    HostModifiers window_modifiers(const QKeyEvent& event) const;

    // Caps Lock synchronisation (client specification 7.3), when the mapping
    // asks for it: where the host state comes from, and what to call when the
    // host Caps Lock key is pressed (its new state is not known until the
    // windowing system has applied the press, so the caller syncs later).
    using HostCapsLock = std::function<std::optional<bool>()>;
    void set_host_caps_lock(HostCapsLock host_caps_lock) { host_caps_lock_ = std::move(host_caps_lock); }
    void set_caps_lock_pressed(std::function<void()> pressed) { caps_lock_pressed_ = std::move(pressed); }
    // Whether the guest is ready for input. Between a reset and its
    // readiness no sync drives the guest's latch: the MOS takes a key held
    // then for the filing system selection (#338), and the readiness that
    // follows is itself a sync point. Ready always when not given.
    void set_guest_ready(std::function<bool()> ready) { guest_ready_ = std::move(ready); }
    // The user pressed a key the machine takes, or Break: called before it
    // is sent. Not for what the client sends of its own accord (lock
    // syncs, paste, releases).
    void on_user_press(std::function<void()> pressed) { user_pressed_ = std::move(pressed); }

    // Caps Lock synchronisation for this session, overriding the mapping's
    // default (the Keyboard mode's toggle); nullopt to follow the mapping.
    // Switching it on is a sync point (7.3).
    void set_caps_lock_sync_override(std::optional<bool> on);
    bool caps_lock_sync_enabled() const {
        return caps_lock_sync_override_.value_or(mapping_.synchronize_caps_lock);
    }

    // The keys the mapping lets the user switch off, by BBC key name in
    // name order, each with whether it is off now (the Keyboard mode's
    // Disable toggles, for this window's session). Switching affects the
    // next press: a key already down releases as usual.
    std::vector<std::pair<std::string, bool>> switchable_keys() const;
    void set_key_switched_off(const std::string& key, bool off);
    // A switched-off key was pressed: the desktop's bell by default.
    void on_switched_off_press(std::function<void()> pressed) {
        switched_off_pressed_ = std::move(pressed);
    }

    // Align the guest's Caps Lock to the host's, if the mapping synchronises
    // it, the host state is known, the machine is attached and the guest is
    // ready. The guest is tapped only if it differs.
    void sync_caps_lock();

    const HeldKeys& held_keys() const { return held_; }

private:
    // Release the keys held on the machine, keeping track of the host's
    // modifiers, which are still down. A Break still in its hold is dropped.
    void release_machine_keys();
    // Break's host key has been held for the hold: the machine's now.
    void fire_break();
    // Say on stderr which of the mapping's chords the desktop takes (#376).
    void report_desktop_chords() const;

    MappingFile mapping_;
    BbcKeyTable table_;
    Sender send_;
    std::function<void()> user_pressed_;
    HeldKeys held_;
    // Host modifier keys down, by physical identity, whether or not the
    // mapping sends them to the machine.
    std::map<std::string, HostModifiers> host_modifiers_down_;
    // The machine's SHIFT or CTRL for a modifier key pressed with Alt or
    // Meta held, held back until a key the machine takes comes with it, and
    // dropped if none does.
    std::map<std::string, ResolvedKey> withheld_modifiers_;
    HostCapsLock host_caps_lock_;
    std::chrono::milliseconds break_hold_{0};
    // Break's host key, down and not yet held for the hold: its identity and
    // what it resolved to.
    std::optional<std::pair<HeldKeys::KeyId, ResolvedKey>> pending_break_;
    QTimer break_timer_;
    std::function<bool()> guest_ready_;
    std::optional<bool> caps_lock_sync_override_;
    KeySwitches switches_;
    std::function<void()> switched_off_pressed_;
    std::function<void()> caps_lock_pressed_;
};

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_KEYBOARD_INPUT_HPP
