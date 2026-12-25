/**
 * Beebium TypeScript client library.
 *
 * Provides a typed interface for controlling BBC Micro emulator instances
 * via gRPC.
 */

export { Beebium } from "./client.js";
export { Connection } from "./connection.js";
export { ServerProcess, type ServerProcessOptions } from "./server-process.js";

export { Debugger, type ExecutionState, type ExecutionStateEvent, type WatchpointHit, type Breakpoint, type StepResult, type ConditionVariable, StopReason } from "./debugger.js";
export { CPU, type Registers, carry, zero, interruptDisable, decimal, breakFlag, overflow, negative, formatRegisters } from "./cpu.js";
export { Memory, AddressSpace, BusAccessor, PeekAccessor, Region, type MemoryRegionInfo } from "./memory.js";
export { Keyboard, type KeyboardState, type LockState, type TypingQueueStatus } from "./keyboard.js";
export {
    Controllers,
    type Controller,
    type ControllerControl,
    type ControllerControlKind,
} from "./controller.js";
export {
    Pointer,
    type PointerDevice,
    type PointerObserver,
    type PointerStatus,
} from "./pointer.js";
export {
    Video,
    type VideoConfig,
    type Frame,
    type TeletextScreen,
    type ScreenRegion,
    type PixelRegion,
    type ScreenText,
    type ScreenTextRun,
    type ScreenTextCell,
    type ScreenHold,
    type ScreenTextSearchMode,
    type ScreenTextCharactersMode,
    type ScreenGeometry,
    type ScreenBandGeometry,
    TELETEXT_ROWS,
    TELETEXT_COLUMNS,
} from "./video.js";
export { System, type Provenance, type MachineIdentity, type DescriptionPlaceholder, type DescriptionTemplateReport, type MachineDescriptionPreview, type SetMachineDescriptionResult, type ServerStatusEvent, type ShutdownResponse, type ShutdownConditionStatus, type AdvertisementState, type PacingStats, ServerStatus, ShutdownMode } from "./system.js";
export { Disc, Drive, type DiscMetadata, type DriveStatus, type DiscControllerStatus, type DiscEvent, type EjectResult, type BlankDisc, DriveState, DiscEventType, DiscErrorKind } from "./disc.js";
export { Cassette, type TapeMetadata, type DeckStatus, type SignalMap, type AppendPoint, type BlankTape, type StreamAudioSummary, type AudioStreamFormat, TapeTransport, CassetteErrorKind, CreateTapeErrorKind } from "./cassette.js";
export { Econet, type EconetStatus, type AdlcStatus, type HandshakeStatus } from "./econet.js";
export { Serial, type SerialStatus } from "./serial.js";
export {
    ExtensionChannel,
    ExtensionIdResolver,
    type ExtensionIdSource,
} from "./extension_rpc.js";
export { RpcSerial, type RpcSerialStatus } from "./rpc_serial.js";
export {
    HostSerial,
    type HostSerialConfig,
    type HostSerialSetConfigOptions,
} from "./host_serial.js";
export { FilePrinter, type FilePrinterStatus } from "./file_printer.js";
export { JobFilePrinter, type JobFilePrinterStatus } from "./job_file_printer.js";
export { TcpPrinter, type TcpPrinterStatus } from "./tcp_printer.js";
export {
    HostParallelPrinter,
    type HostParallelPrinterStatus,
    type HostPrinterDevice,
} from "./host_parallel_printer.js";
export { Tube, type TubeStatus } from "./tube.js";
export {
    Aun,
    type AunStatus,
    type PeerInfo,
    PeerSource,
    type MapPeer,
    type MapSubnet,
    type MapListing,
} from "./aun.js";
export { Piconet, type PiconetStatus } from "./piconet.js";
export { EconetTransport, type TransportInfo } from "./econet_transport.js";
export {
    ExtensionUi,
    SubscriptionHandle,
    IndicatorState,
    ControlKind,
    type Label,
    type Indicator,
    type Toggle,
    type Button,
    type Choice,
    type TextInput,
    type Group,
    type Control,
    type View,
    type DispatchResult,
} from "./extension_ui.js";
export { Via, ViaId, type ViaState } from "./via.js";
export { Crtc, type CrtcState } from "./crtc.js";
export { RealTimeClock, type RealTimeClockState, FIRST_CMOS_REGISTER } from "./real-time-clock.js";
export { VideoUla, type VideoUlaState } from "./video-ula.js";
export {
    Saa5050,
    type Saa5050State,
    type Saa5050CharacterSet,
    formatSaa5050State,
    FLASH_CYCLE_FIELDS,
    FLASH_HIDDEN_FIELDS,
} from "./saa5050.js";
export { AddressableLatch, type AddressableLatchState } from "./latch.js";
export { Sound, type SoundChannelState, type SoundGeneratorState } from "./sound.js";
export { TubeUlaInspection, type TubeUlaState } from "./tube-ula.js";
export { Basic } from "./basic.js";
export { TubeSystem } from "./tube-system.js";
export { cStr, parseCStr, pascalStr, parsePascalStr, paddedStr, parsePaddedStr } from "./strings.js";
export { readMode7Screen, screenContains, rowStartsWith, SCREEN_MODES, type TeletextSource, type ScreenModeInfo } from "./screen.js";

export {
    BeebiumError,
    ConnectionError,
    ServerStartupError,
    ServerNotFoundError,
    DebuggerError,
    InvalidConditionError,
    MemoryAccessError,
    TimeoutError,
    CassetteError,
    CreateTapeError,
    DiscError,
    EconetError,
    ProtocolMismatchError,
} from "./exceptions.js";

export const DEFAULT_GRPC_PORT = 0xBEEB;
export { VERSION } from "./version.js";
export { PROTOCOL_FINGERPRINT } from "./protocol_fingerprint.js";
