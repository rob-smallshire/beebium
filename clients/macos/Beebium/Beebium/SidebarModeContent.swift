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

import AppKit
import SwiftUI

/// Header showing mode icon and title at top of sidebar content
private struct SidebarHeader: View {
    let mode: SidebarMode

    var body: some View {
        HStack(spacing: 8) {
            Image(systemName: mode.icon)
                .font(.system(size: 18))
                .foregroundColor(.secondary)
            Text(mode.label)
                .font(.headline)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(.horizontal, 16)
        .padding(.vertical, 12)
    }
}

/// Banner stating why the server state beneath it is not current.
private struct ServerUnavailableBanner: View {
    let availability: ServerAvailability

    var body: some View {
        HStack(alignment: .top, spacing: 8) {
            if let systemImage = availability.systemImage {
                Image(systemName: systemImage)
                    .foregroundColor(.orange)
            }
            VStack(alignment: .leading, spacing: 2) {
                if let title = availability.title {
                    Text(title)
                        .font(.callout)
                        .bold()
                }
                if let detail = availability.detail {
                    Text(detail)
                        .font(.caption)
                        .foregroundColor(.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                }
            }
            Spacer(minLength: 0)
        }
        .padding(10)
        .background(Color.orange.opacity(0.12))
        .overlay(
            RoundedRectangle(cornerRadius: 8)
                .stroke(Color.orange.opacity(0.4), lineWidth: 1)
        )
        .clipShape(RoundedRectangle(cornerRadius: 8))
        .padding(.horizontal, 12)
        .padding(.bottom, 8)
        .accessibilityElement(children: .combine)
        .accessibilityIdentifier("sidebar-server-unavailable-banner")
    }
}

/// Container view that displays content for the selected sidebar mode
struct SidebarModeContent: View {
    let mode: SidebarMode
    /// Whether the server is there to back the state the sidebar shows; the
    /// same resolution the emulator-area overlay uses.
    let serverAvailability: ServerAvailability
    @ObservedObject var cassetteClient: CassetteClient
    @ObservedObject var discClient: DiscClient
    @ObservedObject var indicatorClient: IndicatorClient
    @ObservedObject var keyboardMappingManager: KeyboardMappingManager
    @ObservedObject var audioClient: AudioClient
    @ObservedObject var audioMixerState: AudioMixerState
    @ObservedObject var econetClient: EconetClient
    @ObservedObject var serialClient: SerialClient
    @ObservedObject var extensionUiClient: ExtensionUiClient
    @ObservedObject var peripheralsClient: PeripheralsClient
    @ObservedObject var pointerClient: PointerClient
    @ObservedObject var transportsClient: EconetTransportsClient
    @ObservedObject var sidewaysClient: SidewaysClient
    @ObservedObject var systemClient: SystemClient
    @ObservedObject var videoSettings: VideoSettings
    @ObservedObject var speedModel: SpeedControlModel
    /// Presses Break on this machine. Used by the Econet station row to adopt a
    /// configured station number, which takes effect only at the next Break
    /// (#172). Defaults to a no-op for previews.
    var pressBreak: () -> Void = {}
    /// Taps a labelled BBC key from a click on its keyboard-reference row, with
    /// the host modifiers held at the click (#288). Defaults to a no-op for previews.
    var tapReferenceKey: (String, NSEvent.ModifierFlags) -> Void = { _, _ in }

    var body: some View {
        let stale = SidebarStalePresentation(mode: mode, availability: serverAvailability)
        VStack(spacing: 0) {
            SidebarHeader(mode: mode)

            if let banner = stale.banner {
                ServerUnavailableBanner(availability: banner)
            }

            modeContent
                .disabled(!stale.isContentEnabled)
                .opacity(stale.isContentDimmed ? 0.5 : 1.0)
        }
    }

    @ViewBuilder
    private var modeContent: some View {
        switch mode {
        case .storage:
            StorageModeView(cassetteClient: cassetteClient,
                            discClient: discClient,
                            peripheralsClient: peripheralsClient,
                            indicatorClient: indicatorClient,
                            isServerLocal: systemClient.isServerLocal)
        case .memory:
            MemoryModeView(sidewaysClient: sidewaysClient,
                           isServerLocal: systemClient.isServerLocal)
        case .peripherals:
            PeripheralsModeView(client: peripheralsClient,
                                extensionUiClient: extensionUiClient,
                                serialClient: serialClient,
                                isServerLocal: systemClient.isServerLocal,
                                pointerDevices: pointerClient.pointers)
        case .video:
            VideoModeView(videoSettings: videoSettings)
        case .sound:
            AudioMixerView(audioClient: audioClient, mixerState: audioMixerState)
        case .keyboard:
            KeyboardModeView(mappingManager: keyboardMappingManager,
                             onTapKey: tapReferenceKey)
        case .processor:
            ProcessorModeView(speedModel: speedModel)
        case .network:
            NetworkModeView(econetClient: econetClient,
                            keyboardMappingManager: keyboardMappingManager,
                            extensionUiClient: extensionUiClient,
                            transportsClient: transportsClient,
                            serverAvailability: serverAvailability,
                            isServerLocal: systemClient.isServerLocal,
                            pressBreak: pressBreak)
        }
    }
}

// MARK: - Placeholder Mode Views

/// Video mode: pick a display style and tweak its options.
struct VideoModeView: View {
    @ObservedObject var videoSettings: VideoSettings

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 16) {
                pixelShapeSection
                Divider()
                stylePickerSection
                if videoSettings.activeStyle.hasOptions {
                    Divider()
                    styleOptionsSection
                }
                Divider()
                backgroundColourSection
            }
            .padding(.horizontal, 16)
            .padding(.vertical, 12)
        }
    }

    // MARK: - Background colour

    private var backgroundColourSection: some View {
        HStack {
            Text("Boxing Colour")
            Spacer()
            ResettableColorPicker(
                accessibilityLabel: "Boxing colour",
                color: $videoSettings.windowBackground,
                defaultColor: VideoSettings.defaultWindowBackground
            )
        }
    }

    // MARK: - Pixels (PAR)

    private var pixelShapeSection: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text("Pixels")
                .font(.subheadline)
                .foregroundColor(.secondary)
            Picker("", selection: $videoSettings.pixelShape) {
                ForEach(PixelShape.allCases) { shape in
                    Text(shape.displayName).tag(shape)
                }
            }
            .labelsHidden()
            .pickerStyle(.segmented)
        }
    }

    // MARK: - Style Picker

    private var stylePickerSection: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text("Display Style")
                .font(.subheadline)
                .foregroundColor(.secondary)
            // Bind through a derived binding so changes go through
            // selectStyle(id:) (rejects unknown ids).
            Picker("", selection: stylePickerBinding) {
                ForEach(videoSettings.availableStyles, id: \.id) { style in
                    Text(style.displayName).tag(style.id)
                }
            }
            .labelsHidden()
            .pickerStyle(.segmented)
        }
    }

    private var stylePickerBinding: Binding<String> {
        Binding(
            get: { videoSettings.activeStyleID },
            set: { videoSettings.selectStyle(id: $0) }
        )
    }

    // MARK: - Per-style Options

    private var styleOptionsSection: some View {
        // .id() forces the view to rebuild when the active style changes, so
        // styles with @Published parameters bind to the right instance.
        videoSettings.activeStyle.makeOptionsView()
            .id(videoSettings.activeStyleID)
    }
}

// SoundModeView replaced by AudioMixerView

/// Keyboard mode view showing mapping selection
struct KeyboardModeView: View {
    @ObservedObject var mappingManager: KeyboardMappingManager
    /// Taps the BBC key a reference row names, with the host modifiers held at
    /// the click (#288). A no-op by default so previews need not supply one.
    var onTapKey: (String, NSEvent.ModifierFlags) -> Void = { _, _ in }

    private var builtInMappings: [KeyboardMapping] {
        mappingManager.mappings.filter { $0.isBuiltIn }
    }

    private var userMappings: [KeyboardMapping] {
        mappingManager.mappings.filter { !$0.isBuiltIn }
    }

    /// Binding for Caps Lock sync toggle that sets the session override
    private var capsLockSyncBinding: Binding<Bool> {
        Binding(
            get: { mappingManager.isCapsLockSyncEnabled },
            set: { mappingManager.capsLockSyncOverride = $0 }
        )
    }

    /// Binding for a specific key's disabled state
    private func disabledKeyBinding(for keyName: String) -> Binding<Bool> {
        Binding(
            get: {
                mappingManager.isKeyDisabled(keyName)
            },
            set: { newValue in
                // Initialize override dictionary if needed
                if mappingManager.disabledKeysOverride == nil {
                    mappingManager.disabledKeysOverride = [:]
                }
                mappingManager.disabledKeysOverride?[keyName] = newValue
            }
        )
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            List {
                Section {
                    ForEach(builtInMappings) { mapping in
                        MappingRowView(
                            mapping: mapping,
                            isActive: mapping.id == mappingManager.activeMapping?.id,
                            onSelect: { selectMapping(mapping) }
                        )
                    }
                } header: {
                    Text("Beebium")
                }

                if !userMappings.isEmpty {
                    Section {
                        ForEach(userMappings) { mapping in
                            MappingRowView(
                                mapping: mapping,
                                isActive: mapping.id == mappingManager.activeMapping?.id,
                                onSelect: { selectMapping(mapping) }
                            )
                            .contextMenu {
                                if let url = mappingManager.fileURL(for: mapping) {
                                    Button {
                                        NSWorkspace.shared.activateFileViewerSelecting([url])
                                    } label: {
                                        Label("Reveal in Finder", systemImage: "folder")
                                    }
                                }
                            }
                        }
                    } header: {
                        Text("Custom")
                    }
                }
            }
            .listStyle(.sidebar)

            Divider()

            // Mapping reference table (only if entries with actions exist). Each
            // row taps the BBC key it names when clicked (#288).
            if !mappingManager.mappingReferenceEntries.isEmpty {
                VStack(alignment: .leading, spacing: 4) {
                    ForEach(mappingManager.mappingReferenceEntries) { entry in
                        KeyboardReferenceRow(entry: entry, onTapKey: onTapKey)
                    }
                }
                .padding(.horizontal, 16)
                .padding(.vertical, 10)

                Divider()
            }

            // Disableable keys section
            if !mappingManager.disableableKeyNames.isEmpty {
                ForEach(mappingManager.disableableKeyNames, id: \.self) { keyName in
                    Toggle("Disable \(keyName)", isOn: disabledKeyBinding(for: keyName))
                        .toggleStyle(.checkbox)
                        .padding(.horizontal, 16)
                        .padding(.vertical, 10)
                }

                Divider()
            }

            Toggle("Synchronize Caps Lock", isOn: capsLockSyncBinding)
                .toggleStyle(.checkbox)
                .padding(.horizontal, 16)
                .padding(.vertical, 10)
        }
    }

    private func selectMapping(_ mapping: KeyboardMapping) {
        mappingManager.activeMapping = mapping
    }
}

/// One row of the keyboard reference: the host key on the left, the BBC key's
/// function on the right. Clicking the row taps that BBC key (#288), with the
/// host modifiers held at the click, and gives brief pressed feedback. The click
/// does not take keyboard focus from the display, and a tap gesture (not a
/// button) is used so the row is not a new control and never becomes first
/// responder. Disabled with the rest of the pane while the machine is not live.
private struct KeyboardReferenceRow: View {
    let entry: KeyboardMappingManager.MappingReferenceEntry
    let onTapKey: (String, NSEvent.ModifierFlags) -> Void
    @Environment(\.isEnabled) private var isEnabled
    @State private var isPressed = false

    var body: some View {
        HStack(spacing: 0) {
            Text(entry.hostKeyLabel)
                .font(.system(.body).weight(.medium))
                .foregroundColor(.primary)
                .frame(width: 80, alignment: .leading)

            Text(entry.action)
                .font(.body)
                .foregroundColor(.secondary)
                .lineLimit(1)

            Spacer()
        }
        .padding(.horizontal, 6)
        .padding(.vertical, 3)
        .background(
            RoundedRectangle(cornerRadius: 5)
                .fill(Color.accentColor.opacity(isPressed ? 0.25 : 0))
        )
        // A tap gesture rather than a Button: it does not take first responder,
        // so key events keep reaching the display (#286). The modifiers held at
        // the click are sampled from the current host state.
        .contentShape(Rectangle())
        .onLongPressGesture(minimumDuration: 0) { pressing in
            withAnimation(.easeOut(duration: 0.12)) { isPressed = pressing }
        } perform: {
            guard isEnabled else { return }
            onTapKey(entry.bbcKeyName, NSEvent.modifierFlags)
        }
    }
}

/// Row view for a single keyboard mapping
private struct MappingRowView: View {
    let mapping: KeyboardMapping
    let isActive: Bool
    let onSelect: () -> Void

    var body: some View {
        Button(action: onSelect) {
            HStack {
                Text(mapping.name)
                    .lineLimit(1)
                Spacer()
                if isActive {
                    Image(systemName: "checkmark")
                        .foregroundColor(.accentColor)
                        .font(.system(size: 12, weight: .semibold))
                }
            }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
    }
}

/// Processor mode: the host CPU (emulation speed) and, in future, Tube
/// coprocessors.
struct ProcessorModeView: View {
    @ObservedObject var speedModel: SpeedControlModel

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 20) {
                SpeedControlView(model: speedModel)
                // Future: Tube coprocessor selection/config.
            }
            .padding()
        }
        .onAppear { speedModel.startPolling() }
        .onDisappear { speedModel.stopPolling() }
    }
}

/// Network mode view showing Econet status, connection controls, and peer list
struct NetworkModeView: View {
    @ObservedObject var econetClient: EconetClient
    @ObservedObject var keyboardMappingManager: KeyboardMappingManager
    @ObservedObject var extensionUiClient: ExtensionUiClient
    @ObservedObject var transportsClient: EconetTransportsClient
    /// Whether the server is there to back the cached Econet state.
    var serverAvailability: ServerAvailability = .live
    /// Whether the server shares this host's filesystem; passed to a transport
    /// extension panel so a FileReference can gate "Reveal in Finder".
    var isServerLocal: Bool = false
    /// Presses Break on this machine, to adopt a configured station number (#172).
    var pressBreak: () -> Void = {}
    @State private var showStationIdPopover = false

    /// Every decision about what to show, taken from the cached client state
    /// and the server availability; the views below only lay it out.
    private var presentation: NetworkSidebarPresentation {
        NetworkSidebarPresentation(.init(
            availability: serverAvailability,
            econetIsLoaded: econetClient.isLoaded,
            econetIsStale: econetClient.isStale,
            econetEnabled: econetClient.enabled,
            econetConnected: econetClient.connected,
            transportsHaveListed: transportsClient.hasListed,
            transportsAttempted: transportsClient.isLoaded,
            transportPanelIDs: transportsClient.transports.filter(\.hasUI).map(\.id)
        ))
    }

    var body: some View {
        switch presentation.content {
        case .loading:
            loadingView
        case .unavailable:
            unavailableView
        case .notFitted:
            notFittedView
        case .status:
            econetContentView
        }
    }

    /// The station row's state: the number in force, and whether a configured
    /// change is pending its next Break (#172).
    private var stationPresentation: EconetStationPresentation {
        EconetStationPresentation(configured: econetClient.stationId,
                                  inForce: econetClient.stationInForce)
    }

    /// The Break button shown only while a station change is pending. It presses
    /// Break to adopt the configured number, is labelled with the host Break key
    /// (the same symbol the edit popover's hint uses) and carries a tooltip
    /// naming the configured number. Disabled with the rest of the editor when
    /// the server is not live.
    private var breakButton: some View {
        Button {
            pressBreak()
        } label: {
            if let label = keyboardMappingManager.breakKeyLabel {
                Text(label)
                    .font(.caption.monospaced())
            } else {
                Image(systemName: "restart")
            }
        }
        .buttonStyle(.borderless)
        .disabled(!presentation.isStationEditorEnabled)
        .help(stationPresentation.breakTooltip ?? "")
    }

    /// The station-collision warning text: the server's description of the most
    /// recent collision in effect, with the number in effect appended once more
    /// than one is.
    private var stationCollisionText: String {
        let base = "Station collision: \(econetClient.lastStationCollision)"
        return econetClient.stationCollisionCount > 1
            ? "\(base) (\(econetClient.stationCollisionCount))"
            : base
    }

    // MARK: - Loading State

    private var loadingView: some View {
        VStack(spacing: 12) {
            if let error = econetClient.errorMessage {
                Image(systemName: "exclamationmark.triangle")
                    .font(.system(size: 24))
                    .foregroundColor(.yellow)
                Text("Connection Error")
                    .font(.headline)
                    .foregroundColor(.secondary)
                Text(error)
                    .font(.caption)
                    .foregroundColor(.secondary)
                    .multilineTextAlignment(.center)
            } else {
                ProgressView()
                Text("Loading...")
                    .font(.caption)
                    .foregroundColor(.secondary)
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    // MARK: - Unavailable State

    // No Econet status was ever received and the server is not live. The
    // banner above the mode content says why; this says what is missing.
    private var unavailableView: some View {
        VStack(spacing: 12) {
            Image(systemName: "network.slash")
                .font(.system(size: 32))
                .foregroundColor(.secondary)
            Text(NetworkSidebarPresentation.statusUnavailableText)
                .font(.headline)
                .foregroundColor(.secondary)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    // MARK: - Not Fitted State

    private var notFittedView: some View {
        VStack(spacing: 12) {
            Image(systemName: "network")
                .font(.system(size: 32))
                .foregroundColor(.secondary)
            Text("Econet Not Fitted")
                .font(.headline)
                .foregroundColor(.secondary)
            Text("Econet hardware is not fitted in this machine configuration.")
                .font(.caption)
                .foregroundColor(.secondary)
                .multilineTextAlignment(.center)
                .padding(.horizontal, 16)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    // MARK: - Enabled Content

    private var econetContentView: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 0) {
                if econetClient.gatedBySpeed {
                    speedGatedBanner
                        .padding(.horizontal, 16)
                        .padding(.top, 12)
                }

                statusSection
                    .padding(.horizontal, 16)
                    .padding(.vertical, 12)

                Divider()
                    .padding(.horizontal, 12)

                // Per-transport panels driven by ExtensionUiService.
                // The active transports are discovered at runtime via
                // EconetTransportService.ListTransports; for each one
                // that implements an Extension UI we render its panel,
                // keyed by the server-assigned instance id. The client
                // holds no knowledge of specific transport types, so a
                // new transport extension surfaces here automatically.
                switch presentation.transportArea {
                case .none:
                    EmptyView()
                case .unavailable:
                    Text(NetworkSidebarPresentation.transportListUnavailableText)
                        .font(.callout)
                        .foregroundColor(.secondary)
                        .padding(.horizontal, 16)
                        .padding(.vertical, 12)
                case .panels(let ids, let isEnabled):
                    ForEach(ids, id: \.self) { id in
                        ExtensionPanelView(client: extensionUiClient,
                                           extensionID: id,
                                           isServerLocal: isServerLocal)
                            .padding(.horizontal, 16)
                            .padding(.vertical, 12)
                    }
                    .disabled(!isEnabled)
                    // When the server is not live the whole mode is already
                    // dimmed by its container; dim here only for a status
                    // stream lost on an otherwise live server.
                    .opacity(isEnabled || !serverAvailability.isLive ? 1.0 : 0.5)
                }
            }
        }
        .task { await transportsClient.refresh() }
        .onChange(of: presentation.isStationEditorEnabled) { isEnabled in
            // An editor left open would dispatch to a server that is not there.
            if !isEnabled {
                showStationIdPopover = false
            }
        }
    }

    // MARK: - Speed Gating Banner

    // Shown when the active transport requires real-time emulation (e.g.
    // Piconet) but the emulation speed is not 1x, so its traffic is severed.
    private var speedGatedBanner: some View {
        HStack(alignment: .top, spacing: 8) {
            Image(systemName: "exclamationmark.triangle.fill")
                .foregroundColor(.yellow)
            VStack(alignment: .leading, spacing: 2) {
                Text("Econet paused")
                    .font(.callout)
                    .bold()
                Text("This network bridges to real hardware and needs real-time speed. Set the emulation speed to 1x in the Processor panel to resume.")
                    .font(.caption)
                    .foregroundColor(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
            Spacer(minLength: 0)
        }
        .padding(10)
        .background(Color.yellow.opacity(0.12))
        .overlay(
            RoundedRectangle(cornerRadius: 8)
                .stroke(Color.yellow.opacity(0.4), lineWidth: 1)
        )
        .clipShape(RoundedRectangle(cornerRadius: 8))
    }

    // MARK: - Status Section

    private var statusSection: some View {
        VStack(alignment: .leading, spacing: 12) {
            // Transport-agnostic connection state. Driven by
            // EconetService.GetEconetStatus.connected which reflects
            // whatever the active transport's backend reports
            // (AunBackend's cable simulation for AUN; the serial
            // port's is_open() for Piconet). The previous aunMode
            // gate that hid this state for non-AUN transports was
            // dishonest -- a Piconet backend with the device
            // unplugged is just as "disconnected" as an AUN backend
            // with the cable virtually unplugged. The action button
            // (Connect/Disconnect for AUN, future Reconnect for
            // Piconet) lives in the per-transport panel below the
            // header, where it belongs.
            HStack {
                Text("Connection")
                    .foregroundColor(.secondary)
                Spacer()
                Image(systemName: "circle.fill")
                    .font(.system(size: 8))
                    .foregroundColor(presentation.linkState == .connected ? .green : .secondary)
                Text(presentation.linkState.label)
                    .fontWeight(.medium)
                    .foregroundColor(presentation.isStatusStale ? .secondary : .primary)
            }

            HStack(spacing: 6) {
                Text("Econet Station")
                    .foregroundColor(.secondary)
                Spacer()
                // The value carries the state (#172): the number in use in the
                // normal style, and -- while a configured change awaits its next
                // Break -- the configured number after an arrow in the secondary
                // colour. The whole thing collapses to one number once they
                // converge, which the status stream pushes at adoption.
                Text(stationPresentation.inForceText)
                    .fontWeight(.medium)
                    .foregroundColor(presentation.isStatusStale ? .secondary : .primary)
                if stationPresentation.isPending {
                    Text(stationPresentation.pendingSuffixText)
                        .fontWeight(.medium)
                        .foregroundColor(.secondary)
                    breakButton
                }
                Button {
                    showStationIdPopover = true
                } label: {
                    Image(systemName: "square.and.pencil")
                }
                .buttonStyle(.borderless)
                .disabled(!presentation.isStationEditorEnabled)
                .help("Edit Econet station")
                .popover(isPresented: $showStationIdPopover, arrowEdge: .trailing) {
                    StationIdPopover(
                        currentStationId: econetClient.stationId,
                        econetClient: econetClient,
                        breakKeyLabel: keyboardMappingManager.breakKeyLabel,
                        isPresented: $showStationIdPopover
                    )
                }
            }

            // A station-number collision warning is a gauge of collisions
            // currently in effect, not a running counter: two stations on the
            // network claim the same number (#68/#138). The server clears it
            // when the collisions end, so it shows only while one is in effect,
            // with the number in effect appended once more than one is.
            if econetClient.stationCollisionCount > 0 {
                HStack(alignment: .top, spacing: 4) {
                    Image(systemName: "exclamationmark.triangle.fill")
                        .foregroundColor(.orange)
                    Text(stationCollisionText)
                        .foregroundColor(.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                    Spacer(minLength: 0)
                }
                .font(.caption)
                .help("Two stations on the network claim the same number; the "
                      + "first live one keeps it. Give the machines distinct "
                      + "station numbers.")
            }

            // The status stream was lost while the server still reads as
            // live (its own liveness verdict follows separately), so the
            // rows above are last-known values: say so.
            if presentation.isStatusStale {
                Text(NetworkSidebarPresentation.statusUnavailableText)
                    .font(.caption)
                    .foregroundColor(.secondary)
            }

            // The transport-agnostic header shows only what every Econet
            // machine has: link state and station number. Transport-specific
            // controls (Connect/Disconnect, AUN port) live in the transport's
            // own panel below.
        }
    }

    // Peers Section deleted: AUN's peer list is now rendered by
    // ExtensionPanelView(extensionID: "aun") via AunUi (server-driven).
}

/// Popover for editing the Econet station ID
// Not private so a hosted test can open the real editor and observe its field.
struct StationIdPopover: View {
    let currentStationId: UInt32
    @ObservedObject var econetClient: EconetClient
    let breakKeyLabel: String?
    @Binding var isPresented: Bool
    @State private var stationIdText: String
    @State private var isSaving: Bool = false
    @State private var validationError: String?

    init(currentStationId: UInt32,
         econetClient: EconetClient,
         breakKeyLabel: String?,
         isPresented: Binding<Bool>) {
        self.currentStationId = currentStationId
        self._econetClient = ObservedObject(wrappedValue: econetClient)
        self.breakKeyLabel = breakKeyLabel
        self._isPresented = isPresented
        // Seed the field BEFORE it is created, so it opens showing the configured
        // number rather than empty: the AppKit field takes its initial string in
        // makeNSView, which runs before any onAppear could fill a binding (#153).
        self._stationIdText = State(initialValue: "\(currentStationId)")
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Econet Station")
                .font(.headline)

            // AppKit-backed like the rename field so focus is deterministic: it
            // takes first responder from the window becoming key, so the caret
            // shows reliably, and it survives the Network sidebar re-rendering on
            // every status event (#153 caret fix).
            PopoverTextField(text: $stationIdText,
                             placeholder: "\(econetClient.stationMin)\u{2013}\(econetClient.stationMax)",
                             diagnosticsLabel: "station",
                             onSubmit: { save() },
                             onCancel: { isPresented = false })
                .frame(width: 120, height: 22)

            if let error = validationError {
                Text(error)
                    .font(.caption)
                    .foregroundColor(.red)
            }

            HStack(spacing: 4) {
                Image(systemName: "info.circle")
                    .font(.caption)
                if let label = breakKeyLabel {
                    Text("Takes effect on next Break (\(label)).")
                        .font(.caption)
                } else {
                    Text("Takes effect on next Break.")
                        .font(.caption)
                }
            }
            .foregroundColor(.secondary)

            HStack {
                Button("Cancel") {
                    isPresented = false
                }
                .keyboardShortcut(.cancelAction)
                Spacer()
                Button("Save") {
                    save()
                }
                .keyboardShortcut(.defaultAction)
                .disabled(isSaving)
            }
        }
        .padding(16)
        .frame(width: 240)
        .activatesHostingWindow()
        .focusDiagnostics("station")
    }

    private func save() {
        guard let value = UInt32(stationIdText),
              value >= econetClient.stationMin, value <= econetClient.stationMax else {
            validationError =
                "Station number must be between \(econetClient.stationMin) and \(econetClient.stationMax)."
            return
        }
        validationError = nil
        isSaving = true
        Task {
            let result = await econetClient.setStationId(value)
            isSaving = false
            switch result {
            case .success:
                isPresented = false
            case .failure(let error):
                validationError = error.localizedDescription
            }
        }
    }
}

// MARK: - Common Placeholder

/// Generic placeholder view for unimplemented modes
private struct ModePlaceholder: View {
    let mode: SidebarMode

    var body: some View {
        Text("Coming soon")
            .font(.subheadline)
            .foregroundColor(.secondary)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
    }
}

#if DEBUG
struct SidebarModeContent_Previews: PreviewProvider {
    static var previews: some View {
        SidebarModeContent(
            mode: .keyboard,
            serverAvailability: .live,
            cassetteClient: CassetteClient(),
            discClient: DiscClient(),
            indicatorClient: IndicatorClient(),
            keyboardMappingManager: KeyboardMappingManager(),
            audioClient: AudioClient(),
            audioMixerState: AudioMixerState(),
            econetClient: EconetClient(),
            serialClient: SerialClient(),
            extensionUiClient: ExtensionUiClient(),
            peripheralsClient: PeripheralsClient(),
            pointerClient: PointerClient(),
            transportsClient: EconetTransportsClient(),
            sidewaysClient: SidewaysClient(),
            systemClient: SystemClient(),
            videoSettings: VideoSettings(),
            speedModel: SpeedControlModel()
        )
        .frame(width: 220, height: 300)
        .background(Color(nsColor: .windowBackgroundColor))
    }
}
#endif
