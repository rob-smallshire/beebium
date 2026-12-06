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

#pragma once

#include "beebium/MachineModels.hpp"
#include "extension/OneMHzBusPort.hpp"
#include "extension/PrinterPort.hpp"
#include "extension/UserPort.hpp"
#include "extension/SerialPort.hpp"
#include "AddressableLatch.hpp"
#include "AudioBuffer.hpp"
#include "AudioFrameAssembler.hpp"
#include "BankBinding.hpp"
#include "ClockTypes.hpp"
#include "IrqAggregator.hpp"
#include "NmiAggregator.hpp"
#include "PacingConfig.hpp"
#include "MemoryMap.hpp"
#include "DebugVariable.hpp"
#include "MemoryRegion.hpp"
#include "MotherboardLinks.hpp"
#include "OutputQueue.hpp"
#include "Saa5050.hpp"
#include "SlotTopology.hpp"
#include "SystemViaPeripheral.hpp"
#include "UserViaPeripheral.hpp"
#include "Via6522.hpp"
#include "PixelBatch.hpp"
#include "devices/BankedMemory.hpp"
#include "devices/Crtc6845.hpp"
#include "devices/Ram.hpp"
#include "devices/Rom.hpp"
#include "devices/ConfigurableSlot.hpp"
#include "devices/UserRomSocketBank.hpp"
#include "devices/Sn76489.hpp"
#include "devices/Upd7002.hpp"
#include "extension/AnaloguePort.hpp"
#include "ClockBinding.hpp"
#include "devices/VideoUla.hpp"
#include "disc/DiscDrive.hpp"
#include "disc/WD1770.hpp"
#include "econet/EconetSocket.hpp"
#include "cassette/CassetteDeck.hpp"
#include "cassette/CassetteMotorLed.hpp"
#include "serial/SerialSocket.hpp"
#include "tube/TubeSocket.hpp"
#include "indicators/IndicatorFilter.hpp"
#include "indicators/Indicators.hpp"
#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

namespace beebium {

// BBC Model B+ 128K hardware configuration.
//
// Identical to the Model B+ 64K (see ModelBPlusHardware.hpp) except that
// the four sideways pages opposite IC71 + at slots 12/13 are sideways
// RAM, totalling an additional 64 KiB. See Acorn Support Group
// Application Note 030 ("BBC B+ 128K - Additional User Information") for
// the user-facing description; see the B+ Service Manual sec. 5.4 for
// the hardware.
//
// RAM bank positions, per AN 030:
//   - Always at slots 12 and 13 (DFS calls these W and X)
//   - At slots 0 and 1 when S13=South (DFS calls these Y and Z) - BASIC
//     is at slots 14 and 15
//   - At slots 14 and 15 when S13=North (DFS Y and Z) - BASIC at 0 and 1
//
// W/X/Y/Z are software aliases supplied by DFS 2.26's SRAM utilities;
// the emulator just exposes four RAM banks at the correct slot numbers
// and DFS handles the alphabetic translation.
//
// THE REST OF THIS FILE MIRRORS ModelBPlusHardware.hpp. Differences
// versus the 64K are localized to:
//   - The four w_ram/x_ram/y_ram/z_ram members
//   - The SidewaysType template pack (4 extra Ram bindings)
//   - The sideways{} construction (4 extra make_bank calls)
//   - slot_topology() emits four extra SocketSpec entries
//   - apply_motherboard_links() rebinds the Y/Z RAM pair based on S13
// Keep both files in sync for everything else.
//
// The B+ extends the Model B with:
// - 64KB total RAM (32KB main + 20KB shadow + 12KB private/ANDY)
// - ACCCON register at 0xFE34 controlling shadow RAM
// - Extended ROMSEL (0xFE30) bit 7 controlling private RAM (ANDY)
//
// Memory Map:
//   0x0000-0x7FFF: 32KB Main RAM
//   0x3000-0x7FFF: (also) 20KB Shadow RAM (when ACCCON bit 7 = 1, for MOS)
//   0x8000-0xAFFF: 12KB Private RAM (ANDY) or ROM bank (controlled by ROMSEL bit 7)
//   0xB000-0xBFFF: 4KB ROM bank (top 4KB of selected sideways ROM)
//   0xC000-0xFBFF: 16KB MOS ROM (minus I/O region)
//   0xFC00-0xFDFF: Reserved / External I/O (FRED/JIM)
//   0xFE00-0xFEFF: SHEILA (I/O devices)
//     0xFE00-0xFE07: CRTC (6845)
//     0xFE08-0xFE0F: Serial ACIA
//     0xFE10-0xFE1F: Serial ULA
//     0xFE20-0xFE2F: Video ULA
//     0xFE30-0xFE33: ROMSEL (extended with bit 7 for ANDY)
//     0xFE34-0xFE37: ACCCON (shadow control, bit 7)
//     0xFE40-0xFE5F: System VIA (16 regs, mirrored)
//     0xFE60-0xFE7F: User VIA (16 regs, mirrored)
//     0xFE80-0xFE9F: 1770 Disc controller (built-in on B+)
//     0xFEA0-0xFEBF: Econet
//     0xFEC0-0xFEDF: A/D converter
//     0xFEE0-0xFEFF: Tube
//
// Shadow RAM Behavior:
//   When ACCCON bit 7 = 1, MOS code (executing from 0xC000-0xFFFF) sees
//   shadow RAM at 0x3000-0x7FFF. User code always sees main RAM.
//   Video always reads from shadow RAM when enabled.
//
// Private RAM (ANDY) Behavior:
//   When ROMSEL bit 7 = 1, addresses 0x8000-0xAFFF map to 12KB ANDY RAM
//   instead of the ROM bank. 0xB000-0xBFFF still comes from ROM.
//
class ModelBPlus128KHardware {
public:
    // Machine identification and region names (compile-time constants)
    static constexpr std::string_view MACHINE_TYPE = machine_models::kModelBPlus128K.id;
    constexpr std::string_view machine_type() const { return MACHINE_TYPE; }
    static constexpr std::string_view MACHINE_DISPLAY_NAME = machine_models::kModelBPlus128K.display_name;
    static constexpr std::string_view MACHINE_DESCRIPTION = "Enhanced Model B with 64KB RAM and built-in FDC";
    static constexpr std::string_view REGION_MAIN_RAM = "main_ram";
    static constexpr std::string_view REGION_SHADOW_RAM = "shadow_ram";
    static constexpr std::string_view REGION_ANDY_RAM = "andy_ram";
    static constexpr std::string_view REGION_MOS_ROM = "mos_rom";

    // Default ROM filenames for this machine
    static constexpr std::string_view DEFAULT_MOS_ROM = "acorn-mos_2_0.rom";
    static constexpr std::string_view DEFAULT_LANGUAGE_ROM = "bbc-basic_2.rom";
    static constexpr uint8_t DEFAULT_LANGUAGE_SLOT = 15;
    static constexpr std::string_view DEFAULT_DFS_ROM = "acorn-dfs_2_26.rom";
    static constexpr uint8_t DEFAULT_DFS_SLOT = 11;

    // Default pacing configuration for this machine
    static constexpr PacingConfig default_pacing_config() {
        return {
            .base_clock_hz = timing::CPU_HZ,  // 2 MHz
            .pacing_hz = 200,                  // 200 Hz sync rate
            .speed_multiplier = 1.0            // Real-time
        };
    }

    // Hardware devices (owned by this struct)
    Ram<32768> main_ram;           // Main RAM 0x0000-0x7FFF
    Ram<20480> shadow_ram;         // Shadow screen memory (20KB for 0x3000-0x7FFF)
    Ram<12288> andy_ram;           // Private RAM (ANDY) 0x8000-0xAFFF
    Rom<16384> mos_rom;            // MOS ROM

    // Sideways ROM devices for 6 ROM sockets (Model B+ has 6 sockets, each supporting 16K or 32K EPROMs)
    // For 16K ROMs, the same device appears in both slots of a pair (mirrored)
    // Socket IC71 (slots 1/15): BASIC - link S13 selects which slot number addresses it
    // Socket IC68 (slots 10/11): DFS
    // Socket IC62 (slots 8/9): User ROM
    // Socket IC57 (slots 6/7): User ROM
    // Socket IC44 (slots 4/5): User ROM
    // Socket IC35 (slots 2/3): User ROM
    // IC71 stays aliased per real hardware - see ModelBPlusHardware.hpp.
    Rom<16384> basic_rom;          // IC71 - slots 14/15 or 0/1 per S13 (aliased)

    // User ROM sockets (IC35..IC68). Same component shared with the 64K
    // B+ - see devices/UserRomSocketBank.hpp for the per-socket layout
    // and rationale (ConfigurableSlot backing, runtime kind, *SRLOAD).
    // Declared here so the make_bank<>() calls in `sideways` below
    // capture stable storage.
    UserRomSocketBank user_sockets_;

    // Filepath of the BASIC ROM image loaded into IC71; see
    // ModelBPlusHardware.hpp for the same comment.
    std::string basic_rom_image_name_;

    // The 128K's extra 64 KiB of sideways RAM as four 16 KiB banks.
    // Per AN 030 the DFS-level labels are W=slot 12, X=slot 13, Y/Z =
    // the slot pair opposite BASIC (so {0, 1} when S13=South, {14, 15}
    // when S13=North). The Y/Z banks are wired into their final slot
    // numbers by apply_motherboard_links() at startup.
    Ram<16384> sram_w;             // SRAM W - slot 12 (always)
    Ram<16384> sram_x;             // SRAM X - slot 13 (always)
    Ram<16384> sram_y;             // SRAM Y - slot 0 or 14 per S13
    Ram<16384> sram_z;             // SRAM Z - slot 1 or 15 per S13

    // Reflects the currently-applied S13 setting. Default false ==
    // S13=South (factory default: BASIC at slots 14/15, SRAM Y/Z at
    // 0/1). apply_motherboard_links() updates it; load_sideways_rom /
    // load_sideways_data consult it to route slots 0/1/14/15 to the
    // right physical device (those four slots are shared between
    // IC71 BASIC and SRAM Y/Z, with S13 picking the assignment).
    bool s13_is_north_ = false;

    // Sideways banks type - each ROM device bound to both slots of its pair
    // IC71 has a special arrangement: link S13 selects whether BASIC appears at
    // slots 0/1 or 14/15. In the emulator, we bind all four slots to the same device.
    // Construction-time bindings reflect the factory-default S13=South
    // configuration: BASIC at slots 14/15, SRAM W/X always at 12/13,
    // SRAM Y/Z at slots 0/1. apply_motherboard_links() may rebind the
    // Y/Z pair to {14, 15} and BASIC to {0, 1} at startup when S13=North.
    using SidewaysType = BankedMemory<
        decltype(make_bank<15>(std::declval<Rom<16384>&>())),
        decltype(make_bank<14>(std::declval<Rom<16384>&>())),
        decltype(make_bank<13>(std::declval<Ram<16384>&>())),
        decltype(make_bank<12>(std::declval<Ram<16384>&>())),
        decltype(make_bank<11>(std::declval<ConfigurableSlot&>())),
        decltype(make_bank<10>(std::declval<ConfigurableSlot&>())),
        decltype(make_bank<9>(std::declval<ConfigurableSlot&>())),
        decltype(make_bank<8>(std::declval<ConfigurableSlot&>())),
        decltype(make_bank<7>(std::declval<ConfigurableSlot&>())),
        decltype(make_bank<6>(std::declval<ConfigurableSlot&>())),
        decltype(make_bank<5>(std::declval<ConfigurableSlot&>())),
        decltype(make_bank<4>(std::declval<ConfigurableSlot&>())),
        decltype(make_bank<3>(std::declval<ConfigurableSlot&>())),
        decltype(make_bank<2>(std::declval<ConfigurableSlot&>())),
        decltype(make_bank<1>(std::declval<Ram<16384>&>())),
        decltype(make_bank<0>(std::declval<Ram<16384>&>()))
    >;

    SidewaysType sideways{
        make_bank<15>(basic_rom),    // IC71 - slot 15 (BASIC, S13=South default)
        make_bank<14>(basic_rom),    // IC71 - slot 14 (BASIC, S13=South default)
        make_bank<13>(sram_x),       // SRAM X - slot 13 (always RAM)
        make_bank<12>(sram_w),       // SRAM W - slot 12 (always RAM)
        make_bank<11>(user_sockets_.at_slot(11)),            // IC68 high
        make_bank<10>(user_sockets_.at_slot(10)),            // IC68 low
        make_bank<9>(user_sockets_.at_slot(9)),              // IC62 high
        make_bank<8>(user_sockets_.at_slot(8)),              // IC62 low
        make_bank<7>(user_sockets_.at_slot(7)),              // IC57 high
        make_bank<6>(user_sockets_.at_slot(6)),              // IC57 low
        make_bank<5>(user_sockets_.at_slot(5)),              // IC44 high
        make_bank<4>(user_sockets_.at_slot(4)),              // IC44 low
        make_bank<3>(user_sockets_.at_slot(3)),              // IC35 high
        make_bank<2>(user_sockets_.at_slot(2)),              // IC35 low
        make_bank<1>(sram_z),        // SRAM Z - slot 1 (S13=South default)
        make_bank<0>(sram_y)         // SRAM Y - slot 0 (S13=South default)
    };

    Via6522 system_via;
    Via6522 user_via;

    // IRQ aggregator type - polls VIAs, Tube, and 1 MHz bus for IRQ status
    using IrqAggregatorType = IrqAggregator<
        IrqBinding<Via6522, 0>,        // System VIA → bit 0
        IrqBinding<Via6522, 1>,        // User VIA → bit 1
        IrqBinding<TubeSocket, 2>,     // Tube HIRQ → bit 2
        IrqBinding<OneMHzBusPort, 3>,  // 1 MHz bus devices (e.g. SCSI) → bit 3
        IrqBinding<SerialSocket, 4>    // Serial ACIA (MC6850) → bit 4
    >;

    // Video hardware
    Crtc6845 crtc;
    VideoUla video_ula;
    Saa5050 saa5050;

    // Video output queue (optional - only created if video output is enabled)
    std::optional<OutputQueue<PixelBatch>> video_output;

    // Sound hardware
    Sn76489 sound_chip{4'000'000, 48'000};  // 4 MHz clock, 48 kHz sample rate

    // Audio output buffer (optional - only created if audio output is enabled)
    std::optional<AudioBuffer> audio_buffer;

    // Sound sources added by extensions (fields 2 and 3 of each audio frame)

    AudioSourcePort audio_sources;


    // Builds each audio frame from its sources into audio_buffer, when enabled

    AudioFrameAssembler audio_frames{audio_sources};

    // Hardware indicators (LEDs, motors) - must be declared before components that use them
    Indicators indicators;

    // System VIA peripherals (registers its own LED indicators)
    AddressableLatch addressable_latch;
    SystemViaPeripheral system_via_peripheral{addressable_latch, indicators};

    // NEC uPD7002 analogue-to-digital converter at &FEC0-&FEDF. Its EOC pin
    // drives System VIA CB1. It has no reset pin, so Break leaves it alone.
    Upd7002 analogue_converter_;

    // Analogue port handle: attach point for an AnaloguePortDevice (must be
    // declared after system_via_peripheral and analogue_converter_).
    AnaloguePort analogue_port_{system_via_peripheral, analogue_converter_};

    // User VIA peripheral: the composite installed on user_via, carrying the
    // User Port (Port B, CB1/CB2) and printer port (Port A, CA1/CA2) halves.
    UserViaPeripheral user_via_peripheral;

    // User Port handle (must be declared after user_via_peripheral for init order)
    UserPort user_port_{user_via_peripheral};

    // Printer port handle (must be declared after user_via_peripheral for init order)
    PrinterPort printer_port_{user_via_peripheral};

    // Disc controller (WD1770 built-in on Model B+)
    WD1770 disc_controller;
    // Registered after the lock LEDs and before the drives' (CassetteMotorLed.hpp).
    CassetteMotorLed cassette_motor_led{indicators};
    DiscDrive disc_drive_0{indicators, "floppy-0-activity-led", "FDD 0", "568nm"};
    DiscDrive disc_drive_1{indicators, "floppy-1-activity-led", "FDD 1", "568nm"};

    // The drive the built-in controller brings (#292): it has two, always.
    // @param drive_num Drive number (0 or 1)
    // @return The drive, or nullptr with drive_num not 0 or 1
    DiscDrive* disc_drive(int drive_num) {
        return drive_num == 0 ? &disc_drive_0 : drive_num == 1 ? &disc_drive_1 : nullptr;
    }
    const DiscDrive* disc_drive(int drive_num) const {
        return drive_num == 0 ? &disc_drive_0 : drive_num == 1 ? &disc_drive_1 : nullptr;
    }

    // Econet subsystem -- optional networking hardware
    EconetSocket econet_socket;

    // Serial subsystem -- on-board MC6850 ACIA (&FE08) + Serial ULA (&FE10).
    // Always fitted on a real BBC; its IRQ output drives the shared CPU IRQ line.
    SerialSocket serial_socket;

    // The cassette deck behind the Serial ULA's cassette side: the user's
    // transport, which Break and power cycle leave alone.
    static constexpr bool has_cassette = true;
    CassetteDeck cassette_deck;

    // BBC serial port handle (RS423): attach point for a SerialPortDevice, the
    // UserPort analogue. Exposed to extensions via ExtensionContext.
    SerialPort serial_port_{serial_socket};

    // Tube subsystem -- optional second processor interface
    TubeSocket tube_socket;

    // Econet memory-mapped region adapters (thin wrappers for MemoryMappedDevice concept)
    struct EconetStationIdRegion {
        EconetSocket& econet_socket;
        uint8_t read(uint16_t offset) { return econet_socket.read_station_id(offset); }
        void write(uint16_t offset, uint8_t value) { econet_socket.write_station_id(offset, value); }
    };

    struct EconetAdlcRegion {
        EconetSocket& econet_socket;
        uint8_t read(uint16_t offset) { return econet_socket.read_adlc(offset); }
        void write(uint16_t offset, uint8_t value) { econet_socket.write_adlc(offset, value); }
    };

    // Video ULA wrapper that fires INTON on every access to &FE20-&FE2F.
    struct VideoUlaWithInton {
        VideoUla& video_ula;
        EconetSocket& econet_socket;
        uint8_t read(uint16_t offset) { econet_socket.on_inton(); return video_ula.read(offset); }
        void write(uint16_t offset, uint8_t value) { econet_socket.on_inton(); video_ula.write(offset, value); }
    };

    EconetStationIdRegion econet_station_id_region_{econet_socket};
    EconetAdlcRegion econet_adlc_region_{econet_socket};

    // Serial memory-mapped region adapters (thin wrappers for MemoryMappedDevice)
    struct SerialAciaRegion {
        SerialSocket& serial_socket;
        uint8_t read(uint16_t offset) { return serial_socket.read_acia(offset); }
        uint8_t peek(uint16_t offset) const { return serial_socket.peek_acia(offset); }
        void write(uint16_t offset, uint8_t value) { serial_socket.write_acia(offset, value); }
    };

    struct SerialUlaRegion {
        SerialSocket& serial_socket;
        uint8_t read(uint16_t offset) { return serial_socket.read_ula(offset); }
        uint8_t peek(uint16_t offset) const { return serial_socket.peek_ula(offset); }
        void write(uint16_t offset, uint8_t value) { serial_socket.write_ula(offset, value); }
    };

    SerialAciaRegion serial_acia_region_{serial_socket};
    SerialUlaRegion serial_ula_region_{serial_socket};
    VideoUlaWithInton video_ula_with_inton_{video_ula, econet_socket};

private:
    // B+ specific paging registers
    uint8_t romsel_ = 0;    // Bits 0-3: bank, Bit 7: ANDY enable
    uint8_t acccon_ = 0;    // Bit 7: shadow enable
    bool vdu_latch_ = false;  // the PAL's VDU driver flag; see note_opcode_fetch()
    bool last_access_shadow_ = false;  // where the last access went (shadow_access)

    // Disc control register state
    // Bit 0: Drive select (0=drive 0, 1=drive 1)
    // Bit 1: Side select
    // Bit 2: Density (0=double/MFM, 1=single/FM)
    // Bit 4: Motor on
    // Bit 5: Reset (directly resets WD1770)
    // Bit 6: NMI enable (gates INTRQ to NMI line)
    uint8_t disc_control_ = 0;
    bool nmi_enabled_ = false;

    // ROMSEL register wrapper for B+ - handles bank switching and ANDY control
    struct BPlusRomselRegister {
        SidewaysType& sideways;
        uint8_t& romsel;

        uint8_t read(uint16_t) { return 0xFF; }  // Write-only register
        void write(uint16_t, uint8_t value) {
            romsel = value & 0x8F;  // Only bits 0-3 and 7 are writable
            sideways.select_bank(value & 0x0F);
        }
    };

    // ACCCON register wrapper for B+ - controls shadow RAM
    struct AccconRegister {
        uint8_t& acccon;

        uint8_t read(uint16_t) { return acccon; }  // Readable on B+
        void write(uint16_t, uint8_t value) {
            acccon = value & 0x80;  // Only bit 7 is writable on B+ 64K
        }
    };

    // Disc control register wrapper (0xFE80) - controls 1770 interface
    struct DiscControlRegister {
        WD1770& controller;
        DiscDrive& drive0;
        DiscDrive& drive1;
        uint8_t& control;
        bool& nmi_enabled;

        uint8_t read(uint16_t) { return 0xFF; }  // Write-only register, open bus

        void write(uint16_t, uint8_t value) {
            // Save old control value for edge detection before updating
            uint8_t old_control = control;
            control = value;

            // Bit 0/1: Drive select (bit 0 = drive 0, bit 1 = drive 1)
            // DFS uses bits 0-1 for drive select, not as a binary number
            if (value & 0x01) {
                controller.set_drive(0);
            } else if (value & 0x02) {
                controller.set_drive(1);
            }
            // If neither bit set, drive selection is indeterminate
            drive0.set_selected((value & 0x01) != 0);
            drive1.set_selected((value & 0x02) != 0);

            // Bit 2: Side select (propagated to FDC and drives)
            uint8_t side = (value & 0x04) ? 1 : 0;
            controller.set_side(side);
            drive0.set_side(side);
            drive1.set_side(side);

            // Bit 3: Density (0=double/MFM, 1=single/FM)
            controller.set_density((value & 0x08) == 0);

            // Bit 4: Motor on (for 8271-style explicit control)
            // Note: WD1770 handles motor internally via spin_up()/spin_down()
            // during command execution, so this bit is effectively ignored.
            // DFS writes 0x29 (motor bit clear), relying on WD1770's motor control.

            // Bit 5: Reset (active low)
            // Reset is active when bit 5 is LOW (0), inactive when HIGH (1)
            // Only reset on the falling edge (transition from 1 to 0)
            bool reset_active = (value & 0x20) == 0;
            bool was_reset_active = (old_control & 0x20) == 0;
            if (reset_active && !was_reset_active) {
                controller.reset();
            }

            // Bit 6: NMI enable
            nmi_enabled = (value & 0x40) != 0;
        }
    };

    // 1 MHz expansion bus (FRED/JIM, 0xFC00-0xFDFF).
    OneMHzBusPort one_mhz_bus_;

public:
    BPlusRomselRegister romsel_reg{sideways, romsel_};
    AccconRegister acccon_reg{acccon_};
    DiscControlRegister disc_control_reg{disc_controller, disc_drive_0, disc_drive_1, disc_control_, nmi_enabled_};

    // Memory map type - note: I/O regions handled first, then RAM/ROM
    // For B+, we need custom read/write that handles paging
    // Note: FRED/JIM overlay MOS ROM (first match wins)
    using MemoryMapType = decltype(
        MemoryMap{
            make_region<0xFC00, 0xFDFF>(std::declval<OneMHzBusPort&>()),   // FRED/JIM (overlays MOS ROM)
            make_region<0xFE00, 0xFE07, Mirror<0x07>>(std::declval<Crtc6845&>()),
            make_region<0xFE08, 0xFE0F, Mirror<0x01>>(std::declval<SerialAciaRegion&>()),       // Serial ACIA (MC6850)
            make_region<0xFE10, 0xFE17, Mirror<0x07>>(std::declval<SerialUlaRegion&>()),        // Serial ULA (SERPROC)
            make_region<0xFE18, 0xFE1F, Mirror<0x07>>(std::declval<EconetStationIdRegion&>()),  // Econet station ID + INTOFF
            make_region<0xFE20, 0xFE2F, Mirror<0x01>>(std::declval<VideoUlaWithInton&>()),       // Video ULA + INTON
            make_region<0xFE40, 0xFE5F, Mirror<0x0F>>(std::declval<Via6522&>()),
            make_region<0xFE60, 0xFE7F, Mirror<0x0F>>(std::declval<Via6522&>()),
            make_region<0xFE30, 0xFE33, Mirror<0x03>>(std::declval<BPlusRomselRegister&>()),
            make_region<0xFE34, 0xFE37, Mirror<0x03>>(std::declval<AccconRegister&>()),
            make_region<0xFE80, 0xFE83, Mirror<0x03>>(std::declval<DiscControlRegister&>()),
            make_region<0xFE84, 0xFE87, Mirror<0x03>>(std::declval<WD1770&>()),
            make_region<0xFEA0, 0xFEBF, Mirror<0x03>>(std::declval<EconetAdlcRegion&>()),        // Econet ADLC
            make_region<0xFEC0, 0xFEDF, Mirror<0x03>>(std::declval<Upd7002&>()),                 // uPD7002 ADC
            make_region<0xFEE0, 0xFEFF, Mirror<0x07>>(std::declval<TubeSocket&>()),              // Tube ULA
            make_region<0x0000, 0x7FFF>(std::declval<Ram<32768>&>()),
            make_region<0x8000, 0xBFFF>(std::declval<SidewaysType&>()),
            make_region<0xC000, 0xFFFF>(std::declval<Rom<16384>&>())       // MOS ROM (occluded by I/O regions)
        }
    );

    // Default constructor - uses internal system_via_peripheral
    ModelBPlus128KHardware()
        : system_via()
        , user_via()
        , memory_map_(make_memory_map())
        , irq_aggregator_(make_irq_aggregator())
    {
        // Connect internal peripheral to system VIA
        system_via.set_peripheral(&system_via_peripheral);
        system_via_peripheral.set_analogue_converter(&analogue_converter_);
        user_via.set_peripheral(&user_via_peripheral);
        // Connect sound chip to system VIA peripheral
        system_via_peripheral.set_sound_chip(&sound_chip);
        // Connect disc drives to disc controller
        disc_controller.attach_drive(0, &disc_drive_0);
        disc_controller.attach_drive(1, &disc_drive_1);
        // Note: indicators.start() is deferred to the server bootstrap, after
        // extension init() runs. This keeps the registration window open for
        // extensions; closing it before extensions can register would violate
        // the Indicators register-before-start contract.
        // Wire 2MHz open bus regions to memory map's last bus value for open bus emulation
        econet_socket.set_last_bus_value_ptr(memory_map_.last_bus_value_ptr());
        serial_socket.set_last_bus_value_ptr(memory_map_.last_bus_value_ptr());
        serial_socket.ula().set_deck(&cassette_deck);
        cassette_motor_led.attach(serial_socket.ula());
        tube_socket.set_last_bus_value_ptr(memory_map_.last_bus_value_ptr());
    }

    // Constructor with custom peripherals (for testing or alternative configurations).
    // The supplied user peripheral replaces the user_via_peripheral composite on
    // the User VIA, so a device attached through user_port() is not reached by
    // the VIA in this configuration.
    ModelBPlus128KHardware(ViaPeripheral& system_peripheral, ViaPeripheral& user_peripheral)
        : system_via(system_peripheral)
        , user_via(user_peripheral)
        , memory_map_(make_memory_map())
        , irq_aggregator_(make_irq_aggregator())
    {
        // Connect disc drives to disc controller
        disc_controller.attach_drive(0, &disc_drive_0);
        disc_controller.attach_drive(1, &disc_drive_1);
        // Wire 2MHz open bus regions to memory map's last bus value for open bus emulation
        econet_socket.set_last_bus_value_ptr(memory_map_.last_bus_value_ptr());
        serial_socket.set_last_bus_value_ptr(memory_map_.last_bus_value_ptr());
        serial_socket.ula().set_deck(&cassette_deck);
        cassette_motor_led.attach(serial_socket.ula());
        tube_socket.set_last_bus_value_ptr(memory_map_.last_bus_value_ptr());
    }

    // Destructor - stops indicator consumer thread
    ~ModelBPlus128KHardware() {
        indicators.stop();
    }

    // MemoryMappedDevice interface with B+ paging logic
    uint8_t read(uint16_t addr) {
        // Handle ANDY RAM region (0x8000-0xAFFF) when ROMSEL bit 7 is set
        if (addr >= 0x8000 && addr < 0xB000 && (romsel_ & 0x80)) {
            return andy_ram.read(addr - 0x8000);
        }
        // Default to normal memory map
        return memory_map_.read(addr);
    }

    void write(uint16_t addr, uint8_t value) {
        // Handle ANDY RAM region (0x8000-0xAFFF) when ROMSEL bit 7 is set
        if (addr >= 0x8000 && addr < 0xB000 && (romsel_ & 0x80)) {
            andy_ram.write(addr - 0x8000, value);
            return;
        }
        // Default to normal memory map
        memory_map_.write(addr, value);
    }

    // The PAL's VDU driver flag (B+ Service Manual Section 2, PAL IC36): "the
    // PAL checks the address of each CPU opcode fetch. If the opcode address
    // is in the VDU driver code space then a temporary 1-bit flag is set ...
    // The flag remains set until an opcode outside the VDU driver code space
    // is read. While the flag is set, all CPU access to memory between &3000
    // and &7FFF is redirected to the shadow RAM" (when ACCCON bit 7 shows the
    // shadow screen). So the decision is made once an instruction, at its
    // opcode fetch, and holds for every operand and data access it makes; an
    // interrupt's entry sequence fetches no opcode and runs under the flag
    // before it. CpuBinding reports each opcode fetch here.
    void note_opcode_fetch(uint16_t addr) { vdu_latch_ = is_vdu_driver_code(addr); }

    // The PAL's VDU driver flag as last latched.
    bool vdu() const { return vdu_latch_; }

    // A CPU access, routed by the latched flag.
    uint8_t cpu_read(uint16_t addr) { return routed_read(addr, vdu_latch_); }
    void cpu_write(uint16_t addr, uint8_t value) { routed_write(addr, value, vdu_latch_); }

    // An access as code at `pc` would make it, for the debugger: routed as if
    // the instruction at `pc` had set the flag.
    uint8_t read_with_pc(uint16_t addr, uint16_t pc) {
        return routed_read(addr, is_vdu_driver_code(pc));
    }
    void write_with_pc(uint16_t addr, uint8_t value, uint16_t pc) {
        routed_write(addr, value, is_vdu_driver_code(pc));
    }

    // Side-effect-free read for debugger inspection.
    // Always reads from main RAM (not shadow).
    uint8_t peek(uint16_t addr) const {
        // VIA regions need special handling to avoid side effects
        if (addr >= 0xFE40 && addr <= 0xFE5F) {
            return system_via.peek(addr & 0x0F);
        }
        if (addr >= 0xFE60 && addr <= 0xFE7F) {
            return user_via.peek(addr & 0x0F);
        }
        // Tube registers have side effects (FIFO dequeue, flag clear)
        if (addr >= 0xFEE0 && addr <= 0xFEFF) {
            return tube_socket.peek(addr & 0x07);
        }
        // Handle ANDY RAM for debugger
        if (addr >= 0x8000 && addr < 0xB000 && (romsel_ & 0x80)) {
            return andy_ram.read(addr - 0x8000);
        }
        // All other regions - use main memory map
        return memory_map_.peek(addr);
    }

    // Video memory access - reads from currently configured video RAM.
    // When ACCCON bit 7 = 1, video reads from shadow RAM at 0x3000-0x7FFF.
    // Otherwise, video reads from main RAM.
    // Used by VideoBinding for screen rendering.
    uint8_t peek_video(uint16_t addr) const {
        if (addr >= 0x3000 && addr < 0x8000 && (acccon_ & 0x80)) {
            return shadow_ram.read(addr - 0x3000);
        }
        return main_ram.read(addr);
    }

    // The region the video shows: shadow RAM while ACCCON bit 7 selects it
    // for the display (the screen lies within &3000-&7FFF, all of which it
    // replaces), else main RAM.
    std::string_view video_region() const {
        return (acccon_ & 0x80) ? REGION_SHADOW_RAM : REGION_MAIN_RAM;
    }

    // Direct shadow RAM access for testing/debugging
    uint8_t peek_shadow(uint16_t addr) const {
        if (addr >= 0x3000 && addr < 0x8000) {
            return shadow_ram.read(addr - 0x3000);
        }
        return 0xFF;  // Outside shadow RAM range
    }

    // Write to shadow RAM directly (for testing)
    void write_shadow(uint16_t addr, uint8_t value) {
        if (addr >= 0x3000 && addr < 0x8000) {
            shadow_ram.write(addr - 0x3000, value);
        }
    }

    // Power-on reset: clear RAM and reset all devices including System VIA
    // This is the original reset() behavior, equivalent to powering off and on.
    void reset() {
        analogue_converter_.power_on();
        main_ram.clear();
        shadow_ram.clear();
        andy_ram.clear();
        system_via.reset();
        user_via.reset();
        crtc.reset();
        video_ula.reset();
        saa5050.reset();
        sound_chip.reset();
        addressable_latch.reset();
        sideways.select_bank(15);  // Default to BASIC ROM at slot 15
        romsel_ = 0x0F;  // ROMSEL bits 0-3 = 15 (BASIC), bit 7 = 0 (ANDY disabled)
        acccon_ = 0;
        vdu_latch_ = false;
        disc_controller.reset();
        one_mhz_bus_.reset(ResetCause::PowerOn);
        disc_control_ = 0;
        disc_drive_0.set_selected(false);
        disc_drive_1.set_selected(false);
        nmi_enabled_ = false;
        econet_socket.reset();
        serial_socket.reset();
        tube_socket.reset();
    }

    // Soft reset (Break key): reset peripherals but preserve System VIA state
    // The System VIA's preserved IER allows MOS to detect this as a warm reset.
    // Does NOT clear RAM - allows variables and programs to survive.
    // Note: Hardware does NOT distinguish Ctrl-Break from Break - MOS checks
    // the keyboard matrix during reset and clears VIA config if Ctrl is held.
    void soft_reset() {
        // The uPD7002 has no reset pin: a conversion in flight completes.
        // Do NOT reset system_via - this is how MOS detects soft vs hard reset
        user_via.reset();
        // Not the 6845, the Video ULA or the SAA5050: Break does not reach the
        // 6845's RESET, and the other two have none (#322).
        sound_chip.reset();
        addressable_latch.reset();
        disc_controller.reset();
        one_mhz_bus_.reset(ResetCause::Break);
        disc_control_ = 0;
        disc_drive_0.set_selected(false);
        disc_drive_1.set_selected(false);
        nmi_enabled_ = false;
        econet_socket.reset();
        serial_socket.reset();
        tube_socket.reset();
        // Do NOT clear RAM
        // Do NOT reset romsel_, acccon_, or sideways bank selection
    }

    // Enable video output with optional custom queue capacity
    void enable_video_output(size_t capacity = OutputQueue<PixelBatch>::DEFAULT_CAPACITY) {
        video_output.emplace(capacity);
    }

    // Disable video output and free queue memory
    void disable_video_output() {
        video_output.reset();
    }

    // Check if video output is enabled
    bool video_output_enabled() const {
        return video_output.has_value();
    }

    // Enable audio output with optional custom buffer capacity
    void enable_audio_output(size_t capacity = AudioBuffer::DEFAULT_CAPACITY) {
        if (!audio_buffer) {
            audio_buffer.emplace(capacity);
        }
        audio_frames.attach(&*audio_buffer);
    }

    // Disable audio output and free buffer memory
    void disable_audio_output() {
        audio_frames.attach(nullptr);
        audio_buffer.reset();
    }

    // Check if audio output is enabled
    bool audio_output_enabled() const {
        return audio_buffer.has_value();
    }

    // Poll IRQ status from VIAs (called from Machine::step after clock tick)
    uint8_t poll_irq() {
        return irq_aggregator_.poll();
    }

    // Poll NMI status from disc controller (called from Machine::step after clock tick)
    // Returns non-zero if NMI is pending from disc controller.
    // NMI is generated when the WD1770 DRQ or INTRQ line is asserted.
    //
    // DRQ fires during data transfer (each byte needs an NMI to trigger read),
    // INTRQ fires at command completion.
    //
    // Note: The disc control register bit 6 is nominally an NMI enable bit,
    // but B2 emulator doesn't gate NMI via this bit and DFS doesn't appear
    // to set it before disc operations. Following B2's approach here.
    //
    // Note: This also ticks the disc controller as this method is called
    // once per 1MHz cycle from Machine::step().
    uint8_t poll_nmi() {
        // Check NMI state BEFORE ticking the disc controller.
        // This is critical for edge detection: after the CPU reads the DATA
        // register (clearing DRQ), we return 0. Then tick() sets DRQ for the
        // next byte. On the next poll_nmi(), we return 1, creating an edge.
        // If we ticked first, DRQ would be re-set before we return, and the
        // NMI line would never go low.
        uint8_t nmi = disc_controller.nmi_pending() ? 0x01 : 0x00;

        // Tick the disc controller (1MHz peripheral clock)
        disc_controller.tick();

        // Tick 1 MHz bus devices
        one_mhz_bus_.tick();

        // Tick the analogue-to-digital converter (1 MHz)
        make_clock_binding(analogue_converter_).tick_falling();

        return nmi;
    }

    OneMHzBusPort& one_mhz_bus() { return one_mhz_bus_; }

    AudioSourcePort& audio_source_port() { return audio_sources; }

    UserPort& user_port() { return user_port_; }
    PrinterPort& printer_port() { return printer_port_; }
    Upd7002& analogue_converter() { return analogue_converter_; }
    const Upd7002& analogue_converter() const { return analogue_converter_; }
    AnaloguePort& analogue_port() { return analogue_port_; }
    // The analogue port's light pen strobe, for the CRTC (VideoBinding).
    uint8_t light_pen_strobe() { return system_via_peripheral.light_pen_strobe(); }
    SerialPort& serial_port() { return serial_port_; }

    // Paging register accessors for testing
    uint8_t romsel() const { return romsel_; }
    uint8_t acccon() const { return acccon_; }
    bool andy_enabled() const { return (romsel_ & 0x80) != 0; }
    bool paged_ram_enabled() const { return (romsel_ & 0x80) != 0; }  // Official Acorn terminology
    bool shadow_enabled() const { return (acccon_ & 0x80) != 0; }

    // Per B+ Service Manual Section 5.4.3:
    // VDU driver code detection determines which code can access shadow RAM.
    // - Code at 0xC000-0xDFFF (lower 8K of MOS) is always VDU driver
    // - Code at 0xA000-0xAFFF is VDU driver ONLY when paged RAM is selected
    // - "This special attribute is not available to any other sideways memory, ROM or RAM"
    bool is_vdu_driver_code(uint16_t pc) const {
        // Lower 8K of MOS ROM (0xC000-0xDFFF) - always VDU driver
        if (pc >= 0xC000 && pc < 0xE000) return true;

        // Top 4K at 0xA000-0xAFFF - VDU driver ONLY when paged RAM is selected
        // Per service manual: sideways ROMs at same address do NOT get VDU status
        if (pc >= 0xA000 && pc < 0xB000 && paged_ram_enabled()) return true;

        // Code at 0x0000-0x9FFF or 0xE000-0xFFFF never has VDU driver status
        return false;
    }

    // While ACCCON bit 7 shows the shadow screen, &3000-&7FFF is shadow RAM to
    // an access made with the VDU driver flag set, and main RAM otherwise.
    uint8_t routed_read(uint16_t addr, bool vdu) {
        last_access_shadow_ = vdu && shadow_enabled() && addr >= 0x3000 && addr < 0x8000;
        if (shadow_enabled() && addr >= 0x3000 && addr < 0x8000) {
            return vdu ? shadow_ram.read(addr - 0x3000) : main_ram.read(addr);
        }
        return read(addr);
    }
    void routed_write(uint16_t addr, uint8_t value, bool vdu) {
        last_access_shadow_ = vdu && shadow_enabled() && addr >= 0x3000 && addr < 0x8000;
        if (shadow_enabled() && addr >= 0x3000 && addr < 0x8000) {
            if (vdu) {
                shadow_ram.write(addr - 0x3000, value);
            } else {
                main_ram.write(addr, value);
            }
            return;
        }
        write(addr, value);
    }

    // =========================================================================
    // Open Bus Configuration
    // =========================================================================

    // Configure open bus behavior mode for unmapped address reads.
    // Default is Accurate mode which returns:
    //   - 0xFF for FRED/JIM (74LS245 transceiver)
    //   - 0x00 for slow 1MHz regions (pull-downs)
    //   - Last bus value for fast 2MHz regions (capacitance)
    //
    // Use JsbeebCompat mode for differential testing against jsbeeb.
    void set_open_bus_mode(OpenBusMode mode) {
        memory_map_.set_open_bus_mode(mode);
    }

    // Get current open bus behavior mode
    OpenBusMode open_bus_mode() const {
        return memory_map_.open_bus_mode();
    }

public:
    // ROM loading - directly access the owned ROM devices
    void load_mos(const uint8_t* data, size_t size) {
        mos_rom.load(data, size);
    }

    void load_basic(const uint8_t* data, size_t size) {
        basic_rom.load(data, size);
    }

    void load_dfs(const uint8_t* data, size_t size) {
        user_sockets_.load_rom(11, data, size, "");
    }

    // =========================================================================
    // Unified ROM Loading API
    // =========================================================================

    // Load ROM data into one of the B+ 128K's sideways slots. Slots
    // 0/1/14/15 are shared between IC71 (BASIC) and SRAM Y/Z based on
    // S13; user-socket slots (2..11) honour their ConfigurableSlot
    // kind. SRAM W/X (slots 12, 13) and SRAM Y/Z aren't legitimate ROM
    // destinations - they're fixed RAM banks; ROM loads to those slots
    // are dropped.
    void load_sideways_rom(uint8_t slot, const uint8_t* data, size_t len,
                          std::string_view image_name = "") {
        if (user_sockets_.load_rom(slot, data, len, image_name)) return;

        // IC71 BASIC pair (per S13). 32K mode wires both slots to the
        // same physical ROM half, so writing either fills basic_rom.
        const bool is_basic_pair =
            s13_is_north_ ? (slot == 0 || slot == 1)
                          : (slot == 14 || slot == 15);
        if (is_basic_pair) {
            const size_t copy_len = std::min<size_t>(len, 16384);
            std::copy_n(data, copy_len, basic_rom.data());
            if (!image_name.empty()) {
                basic_rom_image_name_ = std::string(image_name);
            }
        }
        // Slots 12, 13 plus the S13-inactive pair: quietly dropped.
    }
    // Fit a PALPROM carrier (#335) in a slot's socket. Returns whether the
    // slot takes one.
    // Only the user sockets (IC35 to IC68) take one; IC71 is BASIC's.
    bool fit_sideways_carrier(uint8_t slot, std::shared_ptr<PalpromCarrier> carrier,
                              std::string_view image_name) {
        return user_sockets_.fit_carrier(slot, std::move(carrier), image_name);
    }


    // Load data into a slot WITHOUT changing slot type. Used for RAM
    // preload images (and on the 128K specifically for the integral
    // SRAM banks).
    void load_sideways_data(uint8_t slot, const uint8_t* data, size_t len,
                           std::string_view image_name = "") {
        if (user_sockets_.load_data(slot, data, len, image_name)) return;

        const size_t copy_len = std::min<size_t>(len, 16384);
        // SRAM W/X always; SRAM Y/Z per S13.
        switch (slot) {
            case 12: std::copy_n(data, copy_len, sram_w.data()); break;
            case 13: std::copy_n(data, copy_len, sram_x.data()); break;
            case 0:
                if (!s13_is_north_) std::copy_n(data, copy_len, sram_y.data());
                break;
            case 1:
                if (!s13_is_north_) std::copy_n(data, copy_len, sram_z.data());
                break;
            case 14:
                if (s13_is_north_) std::copy_n(data, copy_len, sram_y.data());
                break;
            case 15:
                if (s13_is_north_) std::copy_n(data, copy_len, sram_z.data());
                break;
            default: break;
        }
        (void)image_name;
    }

    // Check if a slot can have ROM loaded.
    // B+ has slots in pairs; slots 12 and 13 are not present (would require 32K ROM in IC71).
    static constexpr bool is_slot_loadable(uint8_t slot) {
        // Valid slots: 0,1,2,3,4,5,6,7,8,9,10,11,14,15
        return slot <= 11 || slot >= 14;
    }

    // Configure a user-socket slot (IC35..IC68 half) as sideways RAM.
    // The five user ROM sockets accept third-party SRAM modules in
    // real hardware; mirror that by letting these slots actually
    // become RAM at runtime. The integral SRAM banks (W/X/Y/Z) are
    // already RAM by construction; configure_slot_as_ram is a no-op
    // for those slots. IC71's BASIC half cannot be reconfigured.
    void configure_slot_as_ram(uint8_t slot) {
        user_sockets_.configure_as_ram(slot);
    }

    void configure_slot_as_empty(uint8_t slot) {
        user_sockets_.configure_as_empty(slot);
    }

    // Uniform per-slot status query (see SlotInfo in ConfigurableSlot.hpp).
    //
    // User sockets (slots 2..11) reflect their ConfigurableSlot.
    //
    // SRAM W (slot 12) and SRAM X (slot 13) are always RAM, always
    // populated, no image name.
    //
    // IC71 (BASIC, Rom) and SRAM Y/Z (Ram) swap pairs based on S13:
    //   * S13=South: BASIC at 14/15, SRAM Y/Z at 0/1.
    //   * S13=North: BASIC at 0/1,   SRAM Y/Z at 14/15.
    SlotInfo slot_info(uint8_t slot) const {
        if (user_sockets_.owns(slot)) {
            return user_sockets_.slot_info(slot);
        }
        // An SRAM bank is populated once it has been loaded or written.
        const auto sram = [](const Ram<16384>& bank) {
            return SlotInfo{SlotType::Ram,
                            ConfigurableSlot::holds_content(
                                bank.data(), Ram<16384>::size,
                                ConfigurableSlot::blank_byte(SlotType::Ram)),
                            ""};
        };
        const SlotInfo basic{SlotType::Rom, true, basic_rom_image_name_};
        switch (slot) {
            case 12: return sram(sram_w);
            case 13: return sram(sram_x);
            case 14: return s13_is_north_ ? sram(sram_y) : basic;
            case 15: return s13_is_north_ ? sram(sram_z) : basic;
            case 0:  return s13_is_north_ ? basic : sram(sram_y);
            case 1:  return s13_is_north_ ? basic : sram(sram_z);
            default: return {};
        }
    }

    // Motherboard links on the BBC Model B+ that affect sideways slot
    // mapping. Today we model link S13, which selects which slot pair the
    // BASIC half of the IC71 system ROM responds at:
    //
    //   * South (default factory position): BASIC appears at slots 14 and
    //     15. The MOS scans from 15 downward for the language ROM, so this
    //     gives BASIC the highest priority.
    //
    //   * North: BASIC appears at slots 0 and 1. Used when slot 15 is
    //     needed for a different language ROM and BASIC is paged in at
    //     the lowest-priority pair.
    //
    // The directions match the Model B+ Service Manual (sec. 5.4.1, Fig 4).
    //
    // The other six links described in the service manual (S9, S11, S12,
    // S15, S18, S19) are device-size links, one per ROM socket. They select
    // whether the chip in that socket is operated as a 16K device (link
    // West, ROMSEL bit 0 not routed to A14, the 16K image is aliased at
    // both slots of the pair) or a 32K device (link East, ROMSEL bit 0 ->
    // A14, two distinct 16K halves at the pair):
    //
    //     S9  IC35   |   S15 IC62
    //     S11 IC44   |   S18 IC68
    //     S12 IC57   |   S19 IC71 (hardwired East for the 32K MOS+BASIC)
    //
    // Earlier comments here described S18/S19 as speed links - they aren't,
    // I'd confused them with the Model B's links of the same number. The
    // stock B+ ships every user socket in West (16K mode), which matches
    // our current behaviour (each socket aliased across both slots of the
    // pair). 32K-device mode isn't modelled today; if a user installed a
    // 32K dual-ROM chip in a user socket the emulator would alias the
    // first 16K to both slot numbers instead of presenting two distinct
    // halves. Rare enough that we leave it as future work.
    struct MotherboardLinks {
        // Compile-time flag: this machine has slot-mapping links the user
        // can configure with --motherboard-link.
        static constexpr bool has_slot_links = true;

        enum class S13Position { South, North };
        S13Position s13 = S13Position::South;

        std::optional<std::string> parse(std::string_view key,
                                         std::string_view value) {
            auto lower = [](std::string_view sv) {
                std::string out;
                out.reserve(sv.size());
                for (char c : sv) {
                    out.push_back(static_cast<char>(std::tolower(
                        static_cast<unsigned char>(c))));
                }
                return out;
            };
            const std::string lkey = lower(key);
            const std::string lvalue = lower(value);
            if (lkey == "s13") {
                if (lvalue == "south") { s13 = S13Position::South; return std::nullopt; }
                if (lvalue == "north") { s13 = S13Position::North; return std::nullopt; }
                std::ostringstream msg;
                msg << "Invalid value for motherboard link S13: '" << value
                    << "' (expected: south, north)";
                return msg.str();
            }
            std::ostringstream msg;
            msg << "Unknown motherboard link '" << key
                << "' on BBC Model B+ (expected: s13)";
            return msg.str();
        }

        // Report current state of every modelled link. The values returned
        // here are the same strings parse() accepts, so a client can round-
        // trip them.
        std::vector<MotherboardLinkInfo> describe() const {
            return {{
                "S13",
                s13 == S13Position::South ? "south" : "north",
                "IC71 (BASIC) slot pair: South=slots 14/15 (default), North=slots 0/1"
            }};
        }

        // Lines describing every available link, formatted for inclusion in
        // --help under "Available links". One line per supported KEY=VALUE
        // form; whitespace-only lines are not produced so callers can join
        // with newlines without worrying about trailing blanks.
        static std::vector<std::string> help_lines() {
            return {
                "s13=south|north  IC71 (BASIC) slot pair "
                "(south=slots 14/15, north=slots 0/1; default: south)"
            };
        }
    };

    // Topology of the six fixed ROM sockets on the Model B+ motherboard.
    //
    // Five sockets (IC35, IC44, IC57, IC62, IC68) are each wired to a fixed
    // pair of slot numbers by the standard PCB decoding. The sixth socket,
    // IC71 (BASIC), is wired through link S13 to one of two possible slot
    // pairs -- the topology reflects the configured S13 position.
    //
    // On the B+ 128K the four sideways RAM banks fill slots 12 and 13
    // (always) plus the slot pair opposite IC71 (so {0, 1} with
    // S13=South or {14, 15} with S13=North); see AN 030. These are
    // exposed as the SRAM W/X/Y/Z "sockets" in the topology even
    // though they're soldered down rather than physical IC sockets,
    // because the gRPC view of "slots that hold RAM/ROM" is the same
    // shape regardless of whether the RAM is socketed.
    //
    // The six ROM sockets (IC35..IC71) are ROM-only and not
    // runtime-configurable. The four RAM banks are RAM-only and not
    // runtime-configurable (the contents are mutable via CPU writes
    // and *SRLOAD, but the type is fixed by the hardware).
    static SlotTopology slot_topology() {
        return slot_topology(MotherboardLinks{});
    }

    static SlotTopology slot_topology(MotherboardLinks links) {
        SlotTopology topo;
        topo.has_aliasing = true;  // IC sockets respond to slot pairs

        // BASIC half of IC71 + the movable Y/Z RAM pair both follow S13:
        // they sit in opposite pairs.
        std::vector<int> ic71_slots;
        std::vector<int> sram_y_slots;  // single slot - non-aliased RAM bank
        std::vector<int> sram_z_slots;
        switch (links.s13) {
            case MotherboardLinks::S13Position::South:
                ic71_slots = {14, 15};
                sram_y_slots = {0};
                sram_z_slots = {1};
                break;
            case MotherboardLinks::S13Position::North:
                ic71_slots = {0, 1};
                sram_y_slots = {14};
                sram_z_slots = {15};
                break;
        }

        struct Entry {
            const char* label;
            std::vector<int> slots;
            bool ram_only = false;  // when true, this entry is a 128K RAM bank
        };
        const std::vector<Entry> entries = {
            {"IC71",          ic71_slots, false}, // BASIC (S13-selected pair, aliased)
            // User sockets: each 32K-capable chip presented as two
            // independent 16K slot rows. See ModelBPlusHardware.hpp.
            {"IC35",          {2}, false},
            {"IC35",          {3}, false},
            {"IC44",          {4}, false},
            {"IC44",          {5}, false},
            {"IC57",          {6}, false},
            {"IC57",          {7}, false},
            {"IC62",          {8}, false},
            {"IC62",          {9}, false},
            {"IC68",          {10}, false},
            {"IC68",          {11}, false},     // DFS by default
            {"SRAM W", {12}, true},             // always RAM at slot 12
            {"SRAM X", {13}, true},             // always RAM at slot 13
            {"SRAM Y", sram_y_slots, true},     // RAM opposite IC71
            {"SRAM Z", sram_z_slots, true}      // RAM opposite IC71
        };
        for (size_t i = 0; i < entries.size(); ++i) {
            SocketSpec spec;
            spec.socket_index = static_cast<int>(i);
            spec.label = entries[i].label;
            spec.slots = entries[i].slots;
            if (entries[i].ram_only) {
                // Integral sideways RAM (W/X/Y/Z): not a ROM socket,
                // can't be empty, and not runtime-reconfigurable.
                spec.supports_rom = false;
                spec.supports_ram = true;
                spec.supports_empty = false;
                spec.runtime_configurable = false;
            } else if (i == 0) {
                // IC71 - the soldered MOS+BASIC system ROM. Cannot
                // become RAM or be emptied.
                spec.supports_rom = true;
                spec.supports_ram = false;
                spec.supports_empty = false;
                spec.runtime_configurable = false;
            }
            // The user sockets (IC35..IC68) use the SocketSpec
            // defaults: ROM, RAM, or empty.
            topo.sockets.push_back(std::move(spec));
        }
        return topo;
    }

    // Apply motherboard link state to the runtime memory wiring. The
    // BankedMemory template binds IC71 (BASIC) to all four candidate slots
    // (0, 1, 14, 15) at construction; this method drops the inactive pair
    // based on the configured S13 position. Real hardware leaves those
    // slot numbers electrically unconnected when S13 routes IC71 to the
    // other pair, so reads should return open-bus (0xFF).
    //
    // Must be called once at start-up, after the Hardware is constructed
    // but before the BBC is allowed to fetch ROMs. Calling more than once
    // is harmless but unnecessary.
    void apply_motherboard_links(const MotherboardLinks& links) {
        // Stash the S13 position so load_sideways_rom and
        // load_sideways_data can route slots 0/1/14/15 to the correct
        // physical device. Those slots are shared between IC71's BASIC
        // half and the movable SRAM Y/Z banks; S13 picks who goes where.
        s13_is_north_ = (links.s13 == MotherboardLinks::S13Position::North);

        // Construction-time binding is the S13=South default - SRAM Y at
        // slot 0, SRAM Z at slot 1, BASIC at slots 14/15. For S13=North
        // the pairs swap: BASIC moves to slots 0/1 and SRAM Y/Z move to
        // slots 14/15.
        switch (links.s13) {
            case MotherboardLinks::S13Position::South:
                // Already in this configuration from construction. No-op,
                // explicit case so the switch is exhaustive and the intent
                // is documented.
                break;
            case MotherboardLinks::S13Position::North:
                sideways.rebind_bank(0, basic_rom);
                sideways.rebind_bank(1, basic_rom);
                sideways.rebind_bank(14, sram_y);
                sideways.rebind_bank(15, sram_z);
                break;
        }
    }

    // =========================================================================
    // Startup Options (keyboard links)
    // =========================================================================

    // Set raw startup options byte (all 8 keyboard links)
    void set_startup_options(uint8_t options) {
        system_via_peripheral.keyboard().set_startup_options(options);
    }

    // Get raw startup options byte
    uint8_t startup_options() const {
        return system_via_peripheral.keyboard().startup_options();
    }

    // Set boot screen mode (0-7) - modifies bits 0-2 of startup options
    // Mode 7 is the default if not set.
    void set_screen_mode(uint8_t mode) {
        system_via_peripheral.keyboard().set_screen_mode(mode);
    }

    // Get current screen mode from startup options
    uint8_t screen_mode() const {
        return system_via_peripheral.keyboard().screen_mode();
    }

    // Set auto-boot flag - modifies bit 3 of startup options
    // When enabled, reverses SHIFT-BREAK action
    void set_auto_boot(bool enabled) {
        system_via_peripheral.keyboard().set_auto_boot(enabled);
    }

    // Get auto-boot flag from startup options
    bool auto_boot() const {
        return system_via_peripheral.keyboard().auto_boot();
    }

    // =========================================================================
    // Disc Controller Configuration
    // =========================================================================

    // Enable/disable motor spin-up delay
    // @param enabled true to enable realistic delays, false to skip (fast)
    void set_spin_up_delay_enabled(bool enabled) {
        disc_controller.set_spin_up_delay_enabled(enabled);
    }

    // Check if spin-up delay is enabled
    bool spin_up_delay_enabled() const {
        return disc_controller.spin_up_delay_enabled();
    }

    // Memory region discovery for debugger
    std::vector<MemoryRegionDescriptor> get_memory_regions() const {
        std::vector<MemoryRegionDescriptor> regions{
            // Main RAM (0x0000-0x7FFF)
            {REGION_MAIN_RAM, 0x0000, 32768,
             RegionFlags::Readable | RegionFlags::Writable | RegionFlags::Populated},

            // Shadow RAM (B+ specific, 0x3000-0x7FFF)
            {REGION_SHADOW_RAM, 0x3000, 20480,
             RegionFlags::Readable | RegionFlags::Writable | RegionFlags::Populated},

            // ANDY private RAM (B+ specific, 0x8000-0xAFFF)
            {REGION_ANDY_RAM, 0x8000, 12288,
             RegionFlags::Readable | RegionFlags::Writable | RegionFlags::Populated},

            // MOS ROM (0xC000-0xFFFF)
            {REGION_MOS_ROM, 0xC000, 16384, RegionFlags::Readable | RegionFlags::Populated},
        };

        // Sideways banks (bank_0 through bank_15, all mapped at 0x8000-0xBFFF)
        regions.reserve(regions.size() + 16);
        for (uint8_t bank = 0; bank < 16; ++bank) {
            regions.push_back(sideways_bank_region(bank_names_[bank], slot_info(bank),
                                                   bank == sideways.selected_bank()));
        }

        return regions;
    }

    // The values a debugger condition can name on this machine (DebugVariable):
    // the latches by their hardware names, and whether the access a watchpoint
    // judges went to shadow RAM.
    std::vector<DebugVariable> debug_variables() const {
        auto variables = romsel_variables([this] { return uint64_t{romsel_}; });
        variables.insert(variables.end(), {
            {"acccon", "The ACCCON latch (&FE34) as last written; bit 7 is VDUSEL.",
             [this] { return uint64_t{acccon_}; }},
            {"andy", "1 while ROMSEL bit 7 pages ANDY's RAM in at &8000-&AFFF.",
             [this] { return uint64_t{(romsel_ >> 7) & 1u}; }},
            {"vdusel", "1 while ACCCON bit 7 (VDUSEL) shows the display, and VDU driver code, "
                       "shadow RAM at &3000-&7FFF.",
             [this] { return uint64_t{(acccon_ >> 7) & 1u}; }},
            {"vdu", "The PAL's VDU driver flag, latched at the last opcode fetch: 1 when that "
                    "fetch was in VDU driver code.",
             [this] { return uint64_t{vdu_latch_}; }},
            {"shadow_access", "1 if the access went to shadow RAM, 0 if to main RAM.",
             [this] { return uint64_t{last_access_shadow_}; }, /*watchpoint_only=*/true},
        });
        return variables;
    }

    /// Where the region `name` lies, which a by-name access is checked
    /// against; nullopt for no such region. What it can do is in
    /// get_memory_regions() alone.
    std::optional<RegionExtent> region_extent(std::string_view name) const {
        if (name == REGION_MAIN_RAM) return RegionExtent{REGION_MAIN_RAM, 0x0000, 0x8000};
        if (name == REGION_SHADOW_RAM) return RegionExtent{REGION_SHADOW_RAM, 0x3000, 0x5000};
        if (name == REGION_ANDY_RAM) return RegionExtent{REGION_ANDY_RAM, 0x8000, 0x3000};
        if (name == REGION_MOS_ROM) return RegionExtent{REGION_MOS_ROM, 0xC000, 0x4000};
        if (name.size() >= 6 && name.substr(0, 5) == "bank_") {
            uint8_t bank = parse_bank_number(name);
            if (bank < 16) return sideways_bank_extent(bank_names_[bank]);
        }
        return std::nullopt;
    }

    /// Check if a region name is valid for this machine type.
    bool has_region(std::string_view name) const {
        return region_extent(name).has_value();
    }

    /// Read from a named memory region without side effects.
    /// @throws std::invalid_argument for unknown region name or out-of-bounds address.
    uint8_t peek_region(std::string_view name, uint32_t address) const {
        const auto region = region_extent(name);
        if (!region) {
            throw std::invalid_argument("unknown region: '" + std::string(name) + "'");
        }
        validate_region_address(*region, address);
        return peek_region_unchecked(name, address);
    }

    /// Read from a named memory region (may have side effects).
    /// @throws std::invalid_argument for unknown region name or out-of-bounds address.
    uint8_t read_region(std::string_view name, uint32_t address) {
        const auto region = region_extent(name);
        if (!region) {
            throw std::invalid_argument("unknown region: '" + std::string(name) + "'");
        }
        validate_region_address(*region, address);
        return read_region_unchecked(name, address);
    }

    /// Write to a named memory region.
    /// @throws std::invalid_argument for unknown region name or out-of-bounds address.
    void write_region(std::string_view name, uint32_t address, uint8_t value) {
        const auto region = region_extent(name);
        if (!region) {
            throw std::invalid_argument("unknown region: '" + std::string(name) + "'");
        }
        validate_region_address(*region, address);
        write_region_unchecked(name, address, value);
    }

private:
    // Static bank names for string_view references
    static constexpr std::string_view bank_names_[16] = {
        "bank_0", "bank_1", "bank_2", "bank_3",
        "bank_4", "bank_5", "bank_6", "bank_7",
        "bank_8", "bank_9", "bank_10", "bank_11",
        "bank_12", "bank_13", "bank_14", "bank_15"
    };

    // Parse bank number from "bank_N" string
    static uint8_t parse_bank_number(std::string_view name) {
        if (name.size() < 6) return 255;
        if (name.size() == 6) {
            // Single digit: bank_0 through bank_9
            char c = name[5];
            if (c >= '0' && c <= '9') return static_cast<uint8_t>(c - '0');
        } else if (name.size() == 7) {
            // Two digits: bank_10 through bank_15
            if (name[5] == '1') {
                char c = name[6];
                if (c >= '0' && c <= '5') return static_cast<uint8_t>(10 + (c - '0'));
            }
        }
        return 255;  // Invalid
    }

    // Unchecked accessors - caller must validate region and address first
    uint8_t peek_region_unchecked(std::string_view name, uint32_t address) const {
        if (name == REGION_MAIN_RAM) {
            return main_ram.read(static_cast<uint16_t>(address));
        }
        if (name == REGION_SHADOW_RAM) {
            return shadow_ram.read(static_cast<uint16_t>(address - 0x3000));
        }
        if (name == REGION_ANDY_RAM) {
            return andy_ram.read(static_cast<uint16_t>(address - 0x8000));
        }
        if (name == REGION_MOS_ROM) {
            return mos_rom.read(static_cast<uint16_t>(address - 0xC000));
        }
        uint8_t bank = parse_bank_number(name);
        return sideways.peek_bank(bank, static_cast<uint16_t>(address - 0x8000));
    }

    uint8_t read_region_unchecked(std::string_view name, uint32_t address) {
        if (name == REGION_MAIN_RAM) {
            return main_ram.read(static_cast<uint16_t>(address));
        }
        if (name == REGION_SHADOW_RAM) {
            return shadow_ram.read(static_cast<uint16_t>(address - 0x3000));
        }
        if (name == REGION_ANDY_RAM) {
            return andy_ram.read(static_cast<uint16_t>(address - 0x8000));
        }
        if (name == REGION_MOS_ROM) {
            return mos_rom.read(static_cast<uint16_t>(address - 0xC000));
        }
        uint8_t bank = parse_bank_number(name);
        return sideways.read_bank(bank, static_cast<uint16_t>(address - 0x8000));
    }

    void write_region_unchecked(std::string_view name, uint32_t address, uint8_t value) {
        if (name == REGION_MAIN_RAM) {
            main_ram.write(static_cast<uint16_t>(address), value);
            return;
        }
        if (name == REGION_SHADOW_RAM) {
            shadow_ram.write(static_cast<uint16_t>(address - 0x3000), value);
            return;
        }
        if (name == REGION_ANDY_RAM) {
            andy_ram.write(static_cast<uint16_t>(address - 0x8000), value);
            return;
        }
        if (name == REGION_MOS_ROM) {
            return;  // ROM is read-only, silently ignore
        }
        uint8_t bank = parse_bank_number(name);
        sideways.write_bank(bank, static_cast<uint16_t>(address - 0x8000), value);
    }

private:
    MemoryMapType memory_map_;
    IrqAggregatorType irq_aggregator_;

    IrqAggregatorType make_irq_aggregator() {
        return beebium::make_irq_aggregator(
            make_irq_binding<0>(system_via),
            make_irq_binding<1>(user_via),
            make_irq_binding<2>(tube_socket),
            make_irq_binding<3>(one_mhz_bus_),
            make_irq_binding<4>(serial_socket)
        );
    }

    MemoryMapType make_memory_map() {
        // Order matters: first match wins
        // I/O regions overlay MOS ROM at 0xFC00-0xFEFF
        return MemoryMap{
            make_region<0xFC00, 0xFDFF>(one_mhz_bus_),                              // FRED/JIM (overlays MOS ROM)
            make_region<0xFE00, 0xFE07, Mirror<0x07>>(crtc),
            make_region<0xFE08, 0xFE0F, Mirror<0x01>>(serial_acia_region_),       // Serial ACIA (MC6850)
            make_region<0xFE10, 0xFE17, Mirror<0x07>>(serial_ula_region_),        // Serial ULA (SERPROC)
            make_region<0xFE18, 0xFE1F, Mirror<0x07>>(econet_station_id_region_), // Econet station ID + INTOFF
            make_region<0xFE20, 0xFE2F, Mirror<0x01>>(video_ula_with_inton_),     // Video ULA + INTON
            make_region<0xFE40, 0xFE5F, Mirror<0x0F>>(system_via),
            make_region<0xFE60, 0xFE7F, Mirror<0x0F>>(user_via),
            make_region<0xFE30, 0xFE33, Mirror<0x03>>(romsel_reg),
            make_region<0xFE34, 0xFE37, Mirror<0x03>>(acccon_reg),
            make_region<0xFE80, 0xFE83, Mirror<0x03>>(disc_control_reg),
            make_region<0xFE84, 0xFE87, Mirror<0x03>>(disc_controller),
            make_region<0xFEA0, 0xFEBF, Mirror<0x03>>(econet_adlc_region_),       // Econet ADLC
            make_region<0xFEC0, 0xFEDF, Mirror<0x03>>(analogue_converter_),       // uPD7002 ADC
            make_region<0xFEE0, 0xFEFF, Mirror<0x07>>(tube_socket),               // Tube ULA
            make_region<0x0000, 0x7FFF>(main_ram),
            make_region<0x8000, 0xBFFF>(sideways),
            make_region<0xC000, 0xFFFF>(mos_rom)                                   // MOS ROM (occluded by I/O regions)
        };
    }
};

} // namespace beebium
