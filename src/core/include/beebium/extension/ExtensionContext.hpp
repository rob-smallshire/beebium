// Copyright © 2026 Robert Smallshire <robert@smallshire.org.uk>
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

#ifndef BEEBIUM_EXTENSION_CONTEXT_HPP
#define BEEBIUM_EXTENSION_CONTEXT_HPP

#include "AudioSourcePort.hpp"
#include "Export.hpp"
#include "OneMHzBusPort.hpp"
#include "PeripheralExtension.hpp"
#include "AnaloguePort.hpp"
#include "ControllerRegistry.hpp"
#include "PointingDeviceRegistry.hpp"
#include "PrinterPort.hpp"
#include "SerialPort.hpp"
#include "UserPort.hpp"
#include "../tube/TubeSocket.hpp"
#include "CartridgeSlot.hpp"

#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>

namespace beebium {

// Forward declaration to avoid pulling Indicators.hpp transitively into every
// extension translation unit.
template<typename Clock> class IndicatorsBase;
struct SteadyClock;
using Indicators = IndicatorsBase<SteadyClock>;

// Provides type-safe access to port handles and initialised extension
// providers during extension init().
//
// Port handles are accessed via get<PortType>().
// Extension providers are accessed via provider(extension_point_name).
class BEEBIUM_EXT_API ExtensionContext {
public:
    explicit ExtensionContext(OneMHzBusPort* one_mhz_bus_port = nullptr,
                             UserPort* user_port = nullptr,
                             TubeSocket* tube_socket = nullptr,
                             Indicators* indicators = nullptr,
                             SerialPort* serial_port = nullptr,
                             PrinterPort* printer_port = nullptr,
                             AudioSourcePort* audio_source_port = nullptr,
                             AnaloguePort* analogue_port = nullptr,
                             ControllerRegistry* controller_registry = nullptr,
                             TubeSocket* internal_tube_socket = nullptr)
        : one_mhz_bus_port_(one_mhz_bus_port)
        , user_port_(user_port)
        , tube_socket_(tube_socket)
        , indicators_(indicators)
        , serial_port_(serial_port)
        , printer_port_(printer_port)
        , audio_source_port_(audio_source_port)
        , analogue_port_(analogue_port)
        , controller_registry_(controller_registry)
        , internal_tube_socket_(internal_tube_socket) {}

    // The point the extension being initialised is placed at, among its
    // manifest's attaches_to_one_of (empty for none): set by
    // ExtensionRegistry around each init(). It chooses which Tube
    // get<TubeSocket>() is: the internal one for "internal-tube".
    void set_placement(std::string placement) { placement_ = std::move(placement); }

    // The machine's cartridge slots (the Master's), which get<CartridgeSlot>()
    // chooses between by placement: cartridge-rear or cartridge-front.
    void set_cartridge_slots(CartridgeSlot* rear, CartridgeSlot* front) {
        cartridge_rear_ = rear;
        cartridge_front_ = front;
    }
    const std::string& placement() const { return placement_; }

    // The machine's registry of pointing devices, which a PointingDevice adds
    // itself to.
    void set_pointing_device_registry(PointingDeviceRegistry* registry) {
        pointing_device_registry_ = registry;
    }

    // Type-safe port handle access. get<ControllerRegistry>() is the
    // machine's registry of controllers, which a Controller adds itself to.
    template<typename T>
    T& get() {
        if constexpr (std::is_same_v<T, OneMHzBusPort>) {
            if (!one_mhz_bus_port_) {
                throw std::runtime_error(
                    "ExtensionContext: 1mhz-bus port not available on this machine");
            }
            return *one_mhz_bus_port_;
        } else if constexpr (std::is_same_v<T, UserPort>) {
            if (!user_port_) {
                throw std::runtime_error(
                    "ExtensionContext: user-port not available on this machine");
            }
            return *user_port_;
        } else if constexpr (std::is_same_v<T, TubeSocket>) {
            if (placement_ == "internal-tube") {
                if (!internal_tube_socket_) {
                    throw std::runtime_error(
                        "ExtensionContext: internal Tube not available on this machine");
                }
                return *internal_tube_socket_;
            }
            if (!tube_socket_) {
                throw std::runtime_error(
                    "ExtensionContext: tube connector not available on this machine");
            }
            return *tube_socket_;
        } else if constexpr (std::is_same_v<T, SerialPort>) {
            if (!serial_port_) {
                throw std::runtime_error(
                    "ExtensionContext: serial port not available on this machine");
            }
            return *serial_port_;
        } else if constexpr (std::is_same_v<T, PrinterPort>) {
            if (!printer_port_) {
                throw std::runtime_error(
                    "ExtensionContext: printer-port not available on this machine");
            }
            return *printer_port_;
        } else if constexpr (std::is_same_v<T, AudioSourcePort>) {
            if (!audio_source_port_) {
                throw std::runtime_error(
                    "ExtensionContext: audio output not available on this machine");
            }
            return *audio_source_port_;
        } else if constexpr (std::is_same_v<T, AnaloguePort>) {
            if (!analogue_port_) {
                throw std::runtime_error(
                    "ExtensionContext: analogue-port not available on this machine");
            }
            return *analogue_port_;
        } else if constexpr (std::is_same_v<T, CartridgeSlot>) {
            CartridgeSlot* slot = cartridge_slot_for_placement();
            if (!slot) {
                throw std::runtime_error(
                    "ExtensionContext: no cartridge slot '" + placement_ + "' on this machine");
            }
            return *slot;
        } else if constexpr (std::is_same_v<T, ControllerRegistry>) {
            if (!controller_registry_) {
                throw std::runtime_error(
                    "ExtensionContext: controller registry not available on this machine");
            }
            return *controller_registry_;
        } else if constexpr (std::is_same_v<T, PointingDeviceRegistry>) {
            if (!pointing_device_registry_) {
                throw std::runtime_error(
                    "ExtensionContext: pointing device registry not available on this machine");
            }
            return *pointing_device_registry_;
        } else {
            static_assert(!std::is_same_v<T, T>, "Unknown port type");
        }
    }

    // Query whether a port type is available.
    template<typename T>
    bool has() const {
        if constexpr (std::is_same_v<T, OneMHzBusPort>) {
            return one_mhz_bus_port_ != nullptr;
        } else if constexpr (std::is_same_v<T, UserPort>) {
            return user_port_ != nullptr;
        } else if constexpr (std::is_same_v<T, TubeSocket>) {
            return (placement_ == "internal-tube" ? internal_tube_socket_ : tube_socket_) != nullptr;
        } else if constexpr (std::is_same_v<T, SerialPort>) {
            return serial_port_ != nullptr;
        } else if constexpr (std::is_same_v<T, PrinterPort>) {
            return printer_port_ != nullptr;
        } else if constexpr (std::is_same_v<T, AudioSourcePort>) {
            return audio_source_port_ != nullptr;
        } else if constexpr (std::is_same_v<T, AnaloguePort>) {
            return analogue_port_ != nullptr;
        } else if constexpr (std::is_same_v<T, CartridgeSlot>) {
            return cartridge_slot_for_placement() != nullptr;
        } else if constexpr (std::is_same_v<T, ControllerRegistry>) {
            return controller_registry_ != nullptr;
        } else if constexpr (std::is_same_v<T, PointingDeviceRegistry>) {
            return pointing_device_registry_ != nullptr;
        } else {
            return false;
        }
    }

    // Access the central Indicators registry. Extensions may register their
    // own indicators here during init(); the registration window closes when
    // the server bootstrap calls Indicators::start() after resolve_and_init()
    // returns. Throws if indicators are not available on this machine.
    Indicators& indicators() {
        if (!indicators_) {
            throw std::runtime_error(
                "ExtensionContext: indicators not available on this machine");
        }
        return *indicators_;
    }

    // Query whether an Indicators registry was provided.
    bool has_indicators() const { return indicators_ != nullptr; }

    // Access an initialised extension that provides a named extension point.
    // The dependency resolver guarantees the provider is initialised before
    // any extension that attaches_to the same extension point.
    // Returns nullptr if no provider is registered for the given name.
    PeripheralExtension* provider(std::string_view extension_point) const;

    // Qualified provider lookup: find the provider of an extension point
    // that has a specific instance ID. For the case of multiple adapters
    // providing the same extension point (e.g. two SCSI adapters both
    // providing "scsi"), the child specifies which parent via its id.
    PeripheralExtension* provider(std::string_view extension_point,
                                   std::string_view instance_id) const;

    // Register an initialised extension as the provider of a named extension
    // point. Called by ExtensionRegistry after each extension's init().
    // Registers under both the bare name and (if the extension has an id)
    // a qualified "name:id" key for multi-provider resolution.
    void register_provider(std::string_view extension_point, PeripheralExtension* ext);

private:
    OneMHzBusPort* one_mhz_bus_port_;
    UserPort* user_port_;
    TubeSocket* tube_socket_;
    Indicators* indicators_;
    SerialPort* serial_port_;
    PrinterPort* printer_port_;
    AudioSourcePort* audio_source_port_;
    AnaloguePort* analogue_port_;
    ControllerRegistry* controller_registry_;
    TubeSocket* internal_tube_socket_ = nullptr;
    CartridgeSlot* cartridge_rear_ = nullptr;
    CartridgeSlot* cartridge_front_ = nullptr;
    PointingDeviceRegistry* pointing_device_registry_ = nullptr;
    std::string placement_;

    CartridgeSlot* cartridge_slot_for_placement() const {
        if (placement_ == "cartridge-rear") return cartridge_rear_;
        if (placement_ == "cartridge-front") return cartridge_front_;
        return nullptr;
    }
    std::unordered_map<std::string, PeripheralExtension*> providers_;
};

}  // namespace beebium

#endif  // BEEBIUM_EXTENSION_CONTEXT_HPP
