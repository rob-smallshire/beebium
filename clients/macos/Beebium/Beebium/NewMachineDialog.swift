// Copyright © 2027 Robert Smallshire <robert@smallshire.org.uk>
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

import SwiftUI

struct NewMachineDialog: View {
    @Environment(\.dismiss) private var dismiss
    @Environment(\.openWindow) private var openWindow

    @StateObject private var presetManager = PresetManager.shared
    @ObservedObject private var windowState = ConnectWindowState.shared

    // Preset selection - persisted via @AppStorage
    @AppStorage("lastSelectedPresetId") private var lastSelectedPresetId: String = ""
    @State private var selectedPreset: MachinePreset?

    // Configuration state
    /// The draft preset document being edited: the single source of truth for
    /// every configuration section, launched and saved as-is.
    @State private var draft = MachineDraft()
    /// The draft as first loaded for the selected preset, so sections can show
    /// what the user changed.
    @State private var originalDraft = MachineDraft()
    @State private var storageSchema: StorageSchemaSection?
    @State private var memorySchema: SidewaysSchemaSection?
    /// The model's hard-disc capability (adapter + disc chain), if it has one.
    @State private var hardDiscCapability: HardDiscCapability?
    /// The model's extensions schema (attachment points), for Peripherals.
    @State private var extensionsSchema: ExtensionsSchemaSection?
    /// The model's econet schema (station rules + transports), for Network.
    @State private var econetSchema: EconetSchemaSection?
    /// The model's startup schema, for Keyboard.
    @State private var startupSchema: StartupSchemaSection?
    /// The model's non-volatile configuration schema, for Configuration.
    @State private var nvramSchema: NvramSchemaSection?
    /// What that memory holds on the machine being built before the draft's options.
    @State private var nvramSeed: [String: JSONValue] = [:]
    /// The model's MOS schema (its default MOS ROM), for Processor.
    @State private var mosSchema: MosSchemaSection?
    /// Host serial-port paths, for choices_from "serial-ports" fields.
    @State private var serialPorts: [String] = []
    /// The server's ROM library for the machine being built, for the Memory
    /// tab's MOS picker and an empty sideways slot's Library submenu (spec 5.10).
    /// Re-fetched (debounced) whenever the draft changes in a way that bears on
    /// the server's verdict; empty until it first arrives or when none is offered.
    @State private var romLibrary: [LibraryEntry] = []
    /// The "replace" listing for each occupied ROM slot, keyed by its bank: the
    /// library for the draft with that slot emptied, so an occupied slot's
    /// Library offers what could replace its ROM rather than nothing (the
    /// free-socket and already-fitted verdicts would otherwise hide it). Fetched
    /// alongside the base listing when the draft changes.
    @State private var replaceRomLibraries: [Int: [LibraryEntry]] = [:]
    @State private var isLoadingSchema = false

    /// resolve-preset diagnostics for the current draft. Errors block launching;
    /// re-evaluated (debounced) as the draft changes.
    @State private var diagnostics: [PresetManager.PresetDiagnostic] = []
    @State private var validationTask: Task<Void, Never>?

    // Save as preset
    @State private var saveAsNewPreset = false
    @State private var newPresetName = ""

    // Launch state
    @State private var isLaunching = false
    @State private var launchError: String?

    // The hosting NSWindow, captured via WindowAccessor so we can give a
    // freshly-opened dialog its natural height. The window stays
    // user-resizable; we just set a sensible baseline on each open.
    @State private var hostingWindow: NSWindow?

    private let dialogWidth: CGFloat = 520

    // The dialog's natural content height: tuned so it fits cleanly with no
    // scrollbar and no large gap below the button bar.
    private let contentHeight: CGFloat = 560

    var body: some View {
        VStack(spacing: 0) {
            // Content
            VStack(alignment: .leading, spacing: 16) {
                discoveryErrorSection
                presetPickerSection
                descriptionSection
                machineDescriptionSection
                configurationSection
                saveAsPresetSection
                PresetDiagnosticsView(diagnostics: diagnostics)
                errorSection
            }
            .padding(20)

            Divider()

            // Buttons
            buttonBar
        }
        .frame(minWidth: dialogWidth, maxWidth: .infinity)
        .background(WindowAccessor(window: $hostingWindow))
        .focusDiagnostics("new-machine")
        .task {
            // First-open initial setup. The dialog window is a singleton:
            // SwiftUI doesn't re-fire .task when the window is re-shown
            // after dismiss(), so anything that has to happen on EVERY
            // open goes in the willCloseNotification reset path below.
            if presetManager.systemPresets.isEmpty {
                await presetManager.discoverPresets()
            }
            restoreLastSelection()
            if let preset = selectedPreset {
                loadDraftForPreset(preset)
            }
        }
        // Reset transient state when the dialog closes so the next
        // open is fresh. .task on a singleton Window doesn't re-fire,
        // so we hook AppKit's close notification - it fires for every
        // dismiss path (Cancel button, Create-success, red close
        // button, Cmd-W) regardless of how the dialog goes away.
        .onReceive(NotificationCenter.default
            .publisher(for: NSWindow.willCloseNotification)) { note in
            guard let window = note.object as? NSWindow,
                  window === hostingWindow else { return }
            resetForNewSession(in: window)
        }
        .onChange(of: selectedPreset) { newPreset in
            if let preset = newPreset {
                loadDraftForPreset(preset)
            }
        }
        .onChange(of: draft) { _ in
            scheduleValidation()
        }
        .onChange(of: draft.mosImageUri) { _ in
            reresolveSideways()
        }
        .onChange(of: fittedCartridgeSignature) { _ in
            reresolveSideways()
        }
        .onChange(of: draft.extensions) { _ in
            refreshNvramSeed()
        }
        .task(id: librarySignature) {
            await fetchRomLibrary()
        }
    }

    /// What the ROM listing depends on, so a change here (and only here)
    /// re-fetches `list-library rom`: the model (the executable), the MOS, the
    /// disc controller, the sideways slots and the fitted extensions and Econet.
    /// A change to an unrelated field -- the name, the description -- does not
    /// refetch. `String(describing:)` over the value-type sub-documents is
    /// deterministic within a run, enough to key the task on.
    private var librarySignature: String {
        let slots = (draft.sidewaysBank?.slots ?? [])
            .map { "\($0.slot):\($0.type):\($0.imageUri ?? "")" }
            .joined(separator: ",")
        return [
            selectedPreset?.coreExecutablePath ?? "",
            draft.model ?? "",
            draft.mosImageUri ?? "",
            draft.storage?.fdcSocket?.id ?? "",
            slots,
            String(describing: draft.extensions ?? []),
            String(describing: draft.econet),
        ].joined(separator: "|")
    }

    /// Fetch the ROM library for the current draft, debounced so a burst of edits
    /// makes one call. A transient failure (nil) keeps the last listing rather
    /// than blanking the pickers; no selected preset clears it. `.task(id:)`
    /// cancels and restarts this when `librarySignature` changes, so the sleep is
    /// the debounce.
    private func fetchRomLibrary() async {
        guard let preset = selectedPreset else {
            romLibrary = []
            replaceRomLibraries = [:]
            return
        }
        let executablePath = preset.coreExecutablePath
        let current = draft
        try? await Task.sleep(nanoseconds: 300_000_000)
        if Task.isCancelled { return }
        guard let entries = await presetManager.listLibraryRoms(
            draft: current, executablePath: executablePath) else { return }
        if Task.isCancelled { return }
        romLibrary = entries
        replaceRomLibraries = await replaceListings(for: current, executablePath: executablePath)
    }

    /// The "replace" listing for each occupied ROM slot of `draft`: the library
    /// for the draft with that one slot emptied. An occupied slot's Library shows
    /// this, so it offers the ROMs that could replace what is there rather than
    /// nothing (spec 5.10). Fetched concurrently; a slot whose fetch fails is left
    /// out, so its menu falls back to the base listing.
    private func replaceListings(for draft: MachineDraft,
                                 executablePath: String) async -> [Int: [LibraryEntry]] {
        let occupiedRomSlots = (draft.sidewaysBank?.slots ?? [])
            .filter { $0.type == "rom" && !($0.imageUri ?? "").isEmpty }
            .map(\.slot)
        guard !occupiedRomSlots.isEmpty else { return [:] }
        return await withTaskGroup(of: (Int, [LibraryEntry]?).self) { group in
            for slot in occupiedRomSlots {
                let emptied = draft.withSidewaysSlotEmptied(slot)
                group.addTask { @MainActor in
                    (slot, await presetManager.listLibraryRoms(
                        draft: emptied, executablePath: executablePath))
                }
            }
            var result: [Int: [LibraryEntry]] = [:]
            for await (slot, listing) in group {
                if let listing { result[slot] = listing }
            }
            return result
        }
    }

    /// A signature of which cartridges the draft fits and where, so fitting,
    /// removing or moving a cartridge re-resolves the sideways banks (its banks
    /// become editable, or its orphaned entries are flagged) while an unrelated
    /// extension edit does not. Empty on a model with no cartridge slots.
    private var fittedCartridgeSignature: String {
        guard let extensionsSchema = extensionsSchema else { return "" }
        return CartridgeSockets(extensionsSchema: extensionsSchema).fittedSignature(in: draft)
    }

    /// Re-resolve the draft so the server's derived sideways banks show before
    /// launch, after a change that re-derives them: the MOS (the Master 128's
    /// MOS-derived banks 9-15, marked `"source": "mos"`) or the fitted cartridges
    /// (a cartridge's banks become editable; removing one leaves an orphaned entry
    /// the resolver flags). The server owns the topology, so only the sideways
    /// banks are adopted and only when nothing has changed since the snapshot --
    /// the MOS, the extensions and the sideways banks must all still match, so a
    /// later edit or a just-loaded ROM is never clobbered by a stale result.
    private func reresolveSideways() {
        guard let preset = selectedPreset else { return }
        let executablePath = preset.coreExecutablePath
        let current = draft
        Task { @MainActor in
            let (resolved, _) = await presetManager.resolveDraft(current, executablePath: executablePath)
            guard let resolved,
                  draft.mosImageUri == current.mosImageUri,
                  draft.extensions == current.extensions,
                  draft.sidewaysBank == current.sidewaysBank,
                  current.sidewaysBank != resolved.sidewaysBank else { return }
            draft.sidewaysBank = resolved.sidewaysBank
        }
    }

    /// Ask again what the machine's non-volatile memory starts with after the
    /// fitted extensions change, since the seed can depend on them (the
    /// Integra-B's `tube` follows whether a coprocessor is fitted).
    private func refreshNvramSeed() {
        guard nvramSchema != nil, let preset = selectedPreset else { return }
        let executablePath = preset.coreExecutablePath
        let current = draft
        Task { @MainActor in
            guard let seed = await presetManager.nvramSeed(for: current, executablePath: executablePath),
                  selectedPreset == preset,
                  draft.extensions == current.extensions else { return }
            nvramSeed = seed
        }
    }

    /// Whether an error diagnostic blocks launching/saving.
    private var hasBlockingError: Bool {
        diagnostics.contains(where: \.isError)
    }

    /// Re-validate the draft after a short debounce, so each keystroke does not
    /// spawn a resolver. Validation runs the server's resolve-preset over the
    /// current draft and keeps its diagnostics.
    private func scheduleValidation() {
        validationTask?.cancel()
        guard let preset = selectedPreset else {
            diagnostics = []
            return
        }
        let executablePath = preset.coreExecutablePath
        let current = draft
        validationTask = Task { @MainActor in
            try? await Task.sleep(nanoseconds: 300_000_000)
            if Task.isCancelled { return }
            let (_, diags) = await presetManager.resolveDraft(current, executablePath: executablePath)
            if Task.isCancelled { return }
            diagnostics = diags
        }
    }

    // MARK: - Preset Picker

    private var presetPickerSection: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text("Machine Preset")
                .font(.subheadline)
                .foregroundColor(.secondary)

            Picker("", selection: $selectedPreset) {
                PresetPickerItems(systemPresets: presetManager.systemPresets,
                                  userPresets: presetManager.userPresets)
            }
            .pickerStyle(.menu)
            .labelsHidden()
            .disabled(presetManager.isDiscovering || isLaunching)
            .onChange(of: selectedPreset) { newValue in
                if let preset = newValue {
                    lastSelectedPresetId = preset.presetId
                }
            }
        }
    }

    // MARK: - Description

    private var descriptionSection: some View {
        VStack(alignment: .leading, spacing: 4) {
            if let preset = selectedPreset, let description = preset.modelDescription {
                Text(description)
                    .font(.caption)
                    .foregroundColor(.secondary)
                    .frame(maxWidth: .infinity, alignment: .leading)
            } else if presetManager.isDiscovering {
                HStack(spacing: 8) {
                    ProgressView()
                        .scaleEffect(0.7)
                    Text("Discovering presets...")
                        .font(.caption)
                        .foregroundColor(.secondary)
                }
            } else if presetManager.systemPresets.isEmpty {
                Text("No presets available")
                    .font(.caption)
                    .foregroundColor(.secondary)
                    .italic()
            } else {
                Text("Select a preset to see its description")
                    .font(.caption)
                    .foregroundColor(.secondary)
                    .italic()
            }
        }
        .frame(height: 40, alignment: .top)
    }

    // MARK: - Machine Description

    /// Help explaining what the description is for and how its template works.
    static let machineDescriptionHelp =
        "Shown beneath the machine's name as the window subtitle. You can use "
        + "placeholders in braces, like {econet-station}, which are filled in "
        + "while the machine runs. Leave it blank for no subtitle."

    /// A String view of the optional draft description: an empty field clears it
    /// back to absent, so a blank description is never written as "".
    private var machineDescriptionBinding: Binding<String> {
        Binding(
            get: { draft.machineDescription ?? "" },
            set: { draft.machineDescription = $0.isEmpty ? nil : $0 })
    }

    /// The machine's description template, edited before launch and carried into
    /// the machine (via the temporary preset) so its subtitle is set from the
    /// start. A plain text field with help rather than a live preview: there is
    /// no running machine to render it against until launch.
    @ViewBuilder
    private var machineDescriptionSection: some View {
        if selectedPreset != nil {
            VStack(alignment: .leading, spacing: 4) {
                Text("Machine description")
                    .font(.subheadline.weight(.semibold))
                TextField("e.g. Station {econet-station} (AUN, Model B)",
                          text: machineDescriptionBinding)
                    .textFieldStyle(.roundedBorder)
                    .help(Self.machineDescriptionHelp)
                Text("Appears as the window subtitle. Leave blank for none.")
                    .font(.caption)
                    .foregroundColor(.secondary)
            }
        }
    }

    // MARK: - Configuration Section

    /// The configuration editor. This dialog has one job -- configure a preset,
    /// then Create -- so the editor is always shown (the Welcome window handles
    /// launching an existing preset unaltered). While the schema loads, a
    /// spinner stands in its place.
    @ViewBuilder
    private var configurationSection: some View {
        if isLoadingSchema {
            HStack {
                ProgressView()
                    .scaleEffect(0.7)
                Text("Loading configuration...")
                    .font(.caption)
                    .foregroundColor(.secondary)
            }
            .frame(height: 200)
        } else {
            ConfigurationEditor(
                draft: $draft,
                originalDraft: originalDraft,
                storageSchema: storageSchema,
                memorySchema: memorySchema,
                hardDiscCapability: hardDiscCapability,
                extensionsSchema: extensionsSchema,
                econetSchema: econetSchema,
                startupSchema: startupSchema,
                nvramSchema: nvramSchema,
                nvramSeed: nvramSeed,
                mosSchema: mosSchema,
                romResolver: romResolver(for: selectedPreset),
                romLibrary: romLibrary,
                replaceRomLibraries: replaceRomLibraries,
                serialPorts: serialPorts,
                diagnostics: diagnostics
            )
            // Grow with the window (resizable) so the sideways list can
            // show more rows; 220 is the floor.
            .frame(minHeight: 220, maxHeight: .infinity)
        }
    }

    // MARK: - Save as Preset Section

    private var saveAsPresetSection: some View {
        VStack(alignment: .leading, spacing: 8) {
            Toggle("Save as new preset", isOn: $saveAsNewPreset)
                .toggleStyle(.checkbox)

            if saveAsNewPreset {
                TextField("Preset name", text: $newPresetName)
                    .textFieldStyle(.roundedBorder)
            }
        }
    }

    // MARK: - Error Section

    @ViewBuilder
    private var errorSection: some View {
        if let error = launchError {
            ServerErrorView(message: error) { launchError = nil }
        }
    }

    /// Discovery failed and no presets are available, so the picker is empty and
    /// launching is impossible: say why, in full, here -- not only in Settings >
    /// Machines (issue #240). Persistent (no dismiss), since it is the reason the
    /// dialog cannot do anything.
    @ViewBuilder
    private var discoveryErrorSection: some View {
        if presetManager.systemPresets.isEmpty, !presetManager.isDiscovering,
           let error = presetManager.discoveryError {
            ServerErrorView(message: error)
        }
    }

    // MARK: - Button Bar

    private var buttonBar: some View {
        HStack {
            Spacer()

            Button("Cancel") {
                dismiss()
            }
            .keyboardShortcut(.cancelAction)
            .disabled(isLaunching)

            Button(isLaunching ? "Creating..." : "Create") {
                Task {
                    await createMachine()
                }
            }
            .keyboardShortcut(.defaultAction)
            .disabled(selectedPreset == nil || isLaunching || presetManager.isDiscovering ||
                     hasBlockingError ||
                     (saveAsNewPreset && newPresetName.trimmingCharacters(in: .whitespaces).isEmpty))
        }
        .padding(16)
    }

    // MARK: - Actions

    /// Reset everything except the selected preset so that re-opening
    /// the dialog feels fresh. Called from the AppKit
    /// willCloseNotification handler so it covers every dismiss path
    /// (Cancel, Create-success, red close button, Cmd-W) without us
    /// having to instrument each one.
    ///
    /// The window is also resized back to the natural content height
    /// so AppKit doesn't reopen at whatever size the user had stretched to.
    private func resetForNewSession(in window: NSWindow) {
        saveAsNewPreset = false
        newPresetName = ""
        isLaunching = false
        launchError = nil
        validationTask?.cancel()
        diagnostics = []
        // Re-resolve selectedPreset against the current preset list.
        // createPreset() calls discoverPresets() which rebuilds the
        // systemPresets/userPresets arrays with fresh MachinePreset
        // structs - the existing selectedPreset reference goes stale
        // and the Picker can no longer match it, so the dropdown
        // appears empty on next open. restoreLastSelection() looks
        // up the preset by id (from AppStorage) and re-sets
        // selectedPreset to a live struct in the current list.
        restoreLastSelection()
        // Configs revert to the preset's defaults the next time
        // loadDraftForPreset runs (triggered by .onChange of
        // selectedPreset on next open if the value differs, or
        // explicitly in .task on the first open of the app session).
        // Force it here too, so even within a single app session a
        // close-then-open clears any edits.
        if let preset = selectedPreset {
            loadDraftForPreset(preset)
        }
        // AppKit remembers the window's frame across hide/show. Resize
        // to the natural content height so the next open isn't stuck at
        // whatever size the user had stretched to. The user can still
        // resize manually after opening.
        let width = window.frame.size.width
        // setContentSize takes the content rect; the actual frame
        // includes title bar etc. Use setContentSize for accuracy.
        window.setContentSize(NSSize(width: width, height: contentHeight))
    }

    private func restoreLastSelection() {
        let allPresets = presetManager.systemPresets + presetManager.userPresets

        // Try to restore last selection
        if !lastSelectedPresetId.isEmpty,
           let preset = allPresets.first(where: { $0.presetId == lastSelectedPresetId }) {
            selectedPreset = preset
        } else if let first = presetManager.systemPresets.first {
            // Default to first system preset
            selectedPreset = first
        }
    }

    /// Load the draft for a preset and the schemas that describe what its model
    /// can hold. The draft is the preset document as written (so the dialog
    /// edits exactly what will be launched); the schemas drive the editors'
    /// capabilities (FDC options, socket layout, drive count).
    private func loadDraftForPreset(_ preset: MachinePreset) {
        isLoadingSchema = true
        storageSchema = nil
        memorySchema = nil

        Task {
            let manager = presetManager
            let storage = await manager.fetchStorageSchema(for: preset)
            let sideways = await manager.fetchSidewaysSchema(for: preset)
            let extensions = await manager.fetchExtensionsSchema(for: preset)
            let econet = await manager.fetchEconetSchema(for: preset)
            let startup = await manager.fetchStartupSchema(for: preset)
            let nvram = await manager.fetchNvramSchema(for: preset)
            let mos = await manager.fetchMosSchema(for: preset)
            let ports = await manager.serialPortSuggestions()
            // The resolved document is the editing source: defaults filled,
            // paths absolute, default ROMs expanded into explicit slots. The
            // raw-file decode is a defensive fallback for the rare case the
            // resolver cannot be run.
            let (resolved, _) = await manager.resolvePreset(preset)
            var loaded = resolved ?? Self.loadDraft(fromFile: preset.presetFilepath) ?? MachineDraft()
            // The resolved document has every non-volatile option filled in from
            // the seed. Keep only what the preset itself sets.
            var seed: [String: JSONValue] = [:]
            if nvram != nil {
                seed = await manager.nvramSeed(
                    for: loaded, executablePath: preset.coreExecutablePath) ?? [:]
                loaded.nvram = NvramConfiguration(seed: seed).reducing(loaded.nvram)
            }

            await MainActor.run {
                storageSchema = storage
                memorySchema = sideways
                extensionsSchema = extensions
                econetSchema = econet
                startupSchema = startup
                nvramSchema = nvram
                nvramSeed = seed
                mosSchema = mos
                serialPorts = ports
                hardDiscCapability = extensions.flatMap { HardDiscCapability(schema: $0) }

                // Fill the metadata the launch needs if it was omitted.
                if loaded.name == nil { loaded.name = preset.name }
                if loaded.machineDescription == nil { loaded.machineDescription = preset.machineDescription }

                // Ensure a drive row per drive the model offers (resolve-preset
                // already lists both; this also covers the raw-file fallback).
                let driveCount = storage?.floppyDrives?.count ?? 2
                loaded.storage = Self.ensuringFloppyDrives(loaded.storage, count: driveCount)

                draft = loaded
                originalDraft = loaded
                isLoadingSchema = false
            }
        }
    }

    /// Decode the draft from a preset file, or nil if it cannot be read/parsed.
    /// A defensive fallback when `resolve-preset` cannot be run.
    private static func loadDraft(fromFile filepath: String) -> MachineDraft? {
        guard let data = FileManager.default.contents(atPath: filepath) else { return nil }
        return try? MachineDraft.decode(from: data)
    }

    /// A storage section with a drive row for each of `count` drives, preserving
    /// any drives the preset already configures.
    private static func ensuringFloppyDrives(_ storage: MachineDraft.Storage?, count: Int) -> MachineDraft.Storage {
        var result = storage ?? MachineDraft.Storage()
        var drives = result.floppyDrives ?? []
        let present = Set(drives.map(\.drive))
        for drive in 0..<count where !present.contains(drive) {
            drives.append(MachineDraft.FloppyDrive(drive: drive))
        }
        result.floppyDrives = drives.sorted { $0.drive < $1.drive }
        return result
    }

    /// A ROM-title resolver bound to the preset's core executable, for the
    /// Memory tab; nil before a preset is selected.
    private func romResolver(for preset: MachinePreset?) -> (@MainActor (String) async -> RomHeaderInfo?)? {
        guard let preset else { return nil }
        let manager = presetManager
        let executablePath = preset.coreExecutablePath
        return { image in
            await manager.fetchRomHeader(image: image, executablePath: executablePath)
        }
    }

    private func createMachine() async {
        guard let preset = selectedPreset else { return }

        isLaunching = true
        launchError = nil

        // Capture the manager reference before async call to avoid
        // @StateObject wrapper issues
        let manager = presetManager

        // If "Save as new preset" is on with a non-empty name, write the whole
        // draft - storage, floppies, sideways and all - into a new user preset
        // before launching, so selecting it later launches the same machine. The
        // launched machine is identical either way (the same draft document is
        // launched); the new preset simply makes the configuration discoverable
        // in the Machine Preset picker next time.
        let trimmedName = newPresetName.trimmingCharacters(
            in: .whitespacesAndNewlines)
        if saveAsNewPreset && !trimmedName.isEmpty {
            let (createdId, errorMessage) = await manager.saveDraftAsPreset(
                draft, name: trimmedName, executablePath: preset.coreExecutablePath)
            if createdId == nil {
                // Surface the real stderr from the import-preset subcommand
                // so the user can act on it. Don't guess - the actual failure
                // mode varies (name conflict, validation error, write
                // permissions on the user-presets directory, ...).
                let detail = (errorMessage?.isEmpty == false)
                    ? errorMessage!
                    : "The import-preset subcommand failed with no error output."
                launchError = "Couldn't save preset \"\(trimmedName)\":\n\(detail)"
                isLaunching = false
                return
            }
        }

        let result = await manager.launchCore(draft: draft, executablePath: preset.coreExecutablePath)

        switch result {
        case .success(let core):
            MachineManager.shared.register(
                process: core.process,
                port: core.port,
                provenanceUUID: core.provenanceUUID
            )
            let target = ConnectionTarget(host: "127.0.0.1", port: core.port)
            windowState.pendingTarget = target
            windowState.pendingNeedsRun = true
            windowState.pendingProvenanceUUID = core.provenanceUUID
            openWindow(id: "main")
            // Reset transient state before dismissing. SwiftUI keeps the
            // View (and its @State) alive across the singleton window's
            // hide/show cycle, so without this the next File > New... shows
            // the dialog still wedged in "Creating..." with controls
            // disabled. The failure branch already resets isLaunching;
            // mirror it here so success doesn't leak the in-flight state.
            isLaunching = false
            launchError = nil
            dismiss()

        case .failure(let error):
            launchError = error.localizedDescription
            isLaunching = false
        }
    }
}

/// The items of the preset pop-up: the built-in base machines, a separator and
/// the other built-ins under "Built-in", then the user's under "My Presets".
struct PresetPickerItems: View {
    let systemPresets: [MachinePreset]
    let userPresets: [MachinePreset]

    var body: some View {
        if !systemPresets.isEmpty {
            Section("Built-in") {
                let groups = PresetCatalog.groups(systemPresets)
                ForEach(groups.indices, id: \.self) { index in
                    if index > 0 { Divider() }
                    items(groups[index])
                }
            }
        }
        if !userPresets.isEmpty {
            Section("My Presets") {
                items(userPresets)
            }
        }
    }

    private func items(_ presets: [MachinePreset]) -> some View {
        ForEach(presets) { preset in
            Text(preset.name).tag(Optional(preset))
        }
    }
}
