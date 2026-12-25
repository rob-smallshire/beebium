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

#include "app/WaylandShortcutInhibit.hpp"

#include <QWidget>

#if defined(BEEBIUM_HAS_WAYLAND_INHIBIT)
#include <QGuiApplication>
#include <QWindow>
#include <qpa/qplatformnativeinterface.h>

#include <wayland-client.h>

#include "keyboard-shortcuts-inhibit-unstable-v1-client-protocol.h"

#include <cstring>
#endif

namespace beebium::linux_client {

#if defined(BEEBIUM_HAS_WAYLAND_INHIBIT)

namespace {

struct Binding {
    bool wayland = false;
    wl_display* display = nullptr;
    zwp_keyboard_shortcuts_inhibit_manager_v1* manager = nullptr;
};

void on_global(void* data, wl_registry* registry, uint32_t name, const char* interface,
               uint32_t) {
    auto* binding = static_cast<Binding*>(data);
    if (!binding->manager &&
        std::strcmp(interface, zwp_keyboard_shortcuts_inhibit_manager_v1_interface.name) == 0) {
        binding->manager = static_cast<zwp_keyboard_shortcuts_inhibit_manager_v1*>(
            wl_registry_bind(registry, name, &zwp_keyboard_shortcuts_inhibit_manager_v1_interface, 1));
    }
}

void on_global_remove(void*, wl_registry*, uint32_t) {}

// The manager, bound once for the process and kept to its end. The globals
// are read on a queue of this function's own, so Qt's queue is not
// dispatched here; the manager then moves to Qt's queue, which its
// inhibitors inherit, so their events arrive on the GUI thread as Qt
// dispatches.
const Binding& binding() {
    static const Binding bound = [] {
        Binding result;
        auto* wayland = qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()
                                : nullptr;
        if (!wayland || !wayland->display()) {
            return result;
        }
        result.wayland = true;
        result.display = wayland->display();
        wl_event_queue* queue = wl_display_create_queue(result.display);
        auto* wrapper = static_cast<wl_display*>(wl_proxy_create_wrapper(result.display));
        wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(wrapper), queue);
        wl_registry* registry = wl_display_get_registry(wrapper);
        static const wl_registry_listener listener = {&on_global, &on_global_remove};
        wl_registry_add_listener(registry, &listener, &result);
        wl_display_roundtrip_queue(result.display, queue);
        if (result.manager) {
            wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(result.manager), nullptr);
        }
        wl_registry_destroy(registry);
        wl_proxy_wrapper_destroy(wrapper);
        wl_event_queue_destroy(queue);
        return result;
    }();
    return bound;
}

class WaylandInhibitor final : public ShortcutInhibitor {
public:
    WaylandInhibitor(wl_display* display, zwp_keyboard_shortcuts_inhibitor_v1* inhibitor,
                     InhibitorEvents events)
        : display_(display), inhibitor_(inhibitor), events_(std::move(events)) {
        static const zwp_keyboard_shortcuts_inhibitor_v1_listener listener = {&on_active,
                                                                              &on_inactive};
        zwp_keyboard_shortcuts_inhibitor_v1_add_listener(inhibitor_, &listener, this);
        // At once: the compositor should know before the next key.
        wl_display_flush(display_);
    }

    ~WaylandInhibitor() override {
        zwp_keyboard_shortcuts_inhibitor_v1_destroy(inhibitor_);
        // At once too: Alt or Meta going down destroys it, and the key that
        // follows (Tab, say) must find the desktop's shortcuts restored.
        wl_display_flush(display_);
    }

private:
    // Each event's handler is copied before it runs, since it may destroy
    // this inhibitor.
    static void on_active(void* data, zwp_keyboard_shortcuts_inhibitor_v1*) {
        const auto handler = static_cast<WaylandInhibitor*>(data)->events_.active;
        if (handler) {
            handler();
        }
    }
    static void on_inactive(void* data, zwp_keyboard_shortcuts_inhibitor_v1*) {
        const auto handler = static_cast<WaylandInhibitor*>(data)->events_.inactive;
        if (handler) {
            handler();
        }
    }

    wl_display* display_;
    zwp_keyboard_shortcuts_inhibitor_v1* inhibitor_;
    InhibitorEvents events_;
};

}  // namespace

InhibitionState shortcut_inhibition_available() {
    const Binding& bound = binding();
    if (!bound.wayland) {
        return InhibitionState::not_wayland;
    }
    return bound.manager ? InhibitionState::idle : InhibitionState::not_offered;
}

InhibitorFactory wayland_inhibitor_factory(QWidget* widget) {
    return [widget](InhibitorEvents events) -> std::unique_ptr<ShortcutInhibitor> {
        const Binding& bound = binding();
        auto* wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
        QWindow* window = widget->window()->windowHandle();
        QPlatformNativeInterface* native = QGuiApplication::platformNativeInterface();
        if (!bound.manager || !wayland || !window || !native) {
            return nullptr;
        }
        auto* surface = static_cast<wl_surface*>(
            native->nativeResourceForWindow(QByteArrayLiteral("surface"), window));
        wl_seat* seat = wayland->seat();
        if (!surface || !seat) {
            return nullptr;
        }
        auto* inhibitor =
            zwp_keyboard_shortcuts_inhibit_manager_v1_inhibit_shortcuts(bound.manager, surface, seat);
        if (!inhibitor) {
            return nullptr;
        }
        return std::make_unique<WaylandInhibitor>(bound.display, inhibitor, std::move(events));
    };
}

#else

InhibitionState shortcut_inhibition_available() {
    return InhibitionState::not_wayland;
}

InhibitorFactory wayland_inhibitor_factory(QWidget*) {
    return {};
}

#endif

}  // namespace beebium::linux_client
