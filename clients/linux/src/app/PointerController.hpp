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

#ifndef BEEBIUM_LINUX_APP_POINTER_CONTROLLER_HPP
#define BEEBIUM_LINUX_APP_POINTER_CONTROLLER_HPP

#include "app/HostPointerState.hpp"
#include "display/PictureMapping.hpp"

#include "pointer.pb.h"

#include <QString>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace beebium::linux_client {

class DisplayCursor;

// The host's mouse buttons down at once, a bit each.
using HostButtons = unsigned;
constexpr HostButtons HOST_BUTTON_LEFT = 1U << 0;
constexpr HostButtons HOST_BUTTON_MIDDLE = 1U << 1;
constexpr HostButtons HOST_BUTTON_RIGHT = 1U << 2;

// The device's buttons with the host gestures that reach them, one line for
// its Peripherals entry (client specification 15): "Execute: click. Move:
// middle button. Cancel: right-click" for the AMX Mouse. The names are the
// server's, left to right; the gestures are this client's, the host's
// left, middle and right buttons, as the display widget reports them. A
// button past the third has no gesture and is left out.
QString pointer_button_legend(const beebium::PointerDescription& pointer);

// One mouse event over the display, as the display widget reports it.
struct HostPointerSample {
    // Where, in view units; nothing when the pointer has left the display.
    std::optional<ViewPoint> point;
    // Down once the event has happened.
    HostButtons buttons = 0;
    // The client's own, a screen text selection's, and not the machine's.
    bool clients = false;
};

// Whether the host cursor is hidden (client specification 15): only over the
// display's picture, and there always when Hidden, never when Shown, and
// when Shown When Apart while the server sees the guest's pointer and keeps
// it under the host's.
bool hides_host_pointer(bool over_display, beebium::PointerObserver observer, bool converged,
                        bool constrained, HostPointerState state);

// Turns the host's mouse over the display into the machine's pointing
// devices' events (client specification 15). The server owns the relation
// between the two pointers: this only reports where the host's is, in frame
// pixels, and hides the host cursor while the server says the guest's is
// under it. With no device attached it sends nothing and hides nothing.
class PointerController {
public:
    using Send = std::function<void(const beebium::PointerEvent&)>;
    // The picture as it is drawn now; nothing before the first frame.
    using Mapping = std::function<std::optional<PictureMapping>()>;

    PointerController(DisplayCursor& cursor, Mapping mapping);

    // A connection's devices, and where their events go.
    void attach(const std::vector<beebium::PointerDescription>& pointers, Send send);
    // The connection is ending or lost: the host cursor shows.
    void detach();
    // Whether the server is answering. While it is not the mouse is held
    // back and the host cursor shows; a server heard from again goes on with
    // the same streams.
    void set_live(bool live);
    // A device's streams ended by themselves.
    void ended(const std::string& pointer_id);
    bool attached() const { return !devices_.empty(); }

    void handle(const HostPointerSample& sample);
    void on_status(const beebium::PointerStatus& status);
    // View > Host Pointer.
    void set_state(HostPointerState state);

private:
    struct Device {
        beebium::PointerDescription description;
        std::uint64_t sequence = 0;
        beebium::PointerStatus status;
    };

    void send(const std::optional<FramePoint>& position, HostButtons buttons);
    // The mouse is not the machine's for now.
    void withhold();
    void update_cursor();

    DisplayCursor& cursor_;
    Mapping mapping_;
    Send send_;
    std::vector<Device> devices_;
    bool live_ = true;
    HostPointerState state_ = HostPointerState::shown_when_apart;
    bool over_display_ = false;
    // A press that was the client's keeps the mouse the client's until every
    // button is up.
    bool clients_gesture_ = false;
    // As last sent.
    HostButtons sent_buttons_ = 0;
    bool sent_left_ = false;
};

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_POINTER_CONTROLLER_HPP
