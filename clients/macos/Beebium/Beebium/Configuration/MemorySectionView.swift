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

import SwiftUI
import UniformTypeIdentifiers

/// Memory configuration section, editing the draft directly.
///
/// At the top it offers the MOS (operating-system) ROM -- the host's own
/// firmware -- above the sideways banks, matching the memory map's order and the
/// running machine's Memory sidebar (OS over sideways). Below it lists the
/// machine's physical sideways sockets, highest boot-priority first, showing the
/// slot number(s) each answers and what it holds. The rows are a projection of
/// the sideways schema over the draft's slot assignments (`SidewaysSocketEditor`);
/// every edit -- kind, image, write-protect, reorder -- writes straight back into
/// `draft.sidewaysBank.slots`, so the draft is the only source of truth. The
/// ROM-title cache is the one piece of transient UI state here; it adorns both
/// the MOS field and the socket rows and is never written to the draft.
struct MemorySectionView: View {
    @Binding var draft: MachineDraft
    /// The preset as loaded, used to mark the MOS and sockets changed from it.
    let originalDraft: MachineDraft
    let schema: SidewaysSchemaSection?
    /// The model's extensions schema, so a cartridge-provided socket
    /// (`provided_by_point`) can read whether a cartridge is fitted at its point
    /// and the bank capabilities that cartridge gives. nil on a model with no
    /// cartridge slots, where every socket is ordinary. See spec 5.9, #300/#301.
    var extensionsSchema: ExtensionsSchemaSection? = nil
    /// The model's MOS schema (its default MOS ROM); nil hides the MOS field.
    var mosSchema: MosSchemaSection?
    /// Resolves a ROM image to its header (describe-rom), supplied by the host.
    let romResolver: (@MainActor (String) async -> RomHeaderInfo?)?
    /// The server's ROM library for the machine being built (`list-library rom`),
    /// for the MOS field's picker and an empty sideways slot's Library submenu
    /// (spec 5.10). Empty until the listing arrives or when none is offered.
    var romLibrary: [LibraryEntry] = []

    /// The "replace" listing for each occupied ROM slot, keyed by its bank: the
    /// library for the draft with that slot emptied, so an occupied slot's
    /// Library offers what could replace its ROM rather than nothing (spec 5.10).
    var replaceRomLibraries: [Int: [LibraryEntry]] = [:]
    /// resolve-preset diagnostics, so the MOS field and a socket row show the
    /// server's own problem for their path (e.g. a Master bank 9-15 image that
    /// does not match the MOS).
    var diagnostics: [PresetManager.PresetDiagnostic] = []

    @StateObject private var titles = RomTitleCache()

    /// The Configurator's shared focus owner: Browse commits and releases a
    /// focused field before it opens the panel.
    @Environment(\.fieldEditCoordinator) private var fieldEditCoordinator

    /// Cross-section navigation: a cartridge socket's "No cartridge" row sends the
    /// user to the slot under Peripherals.
    @EnvironmentObject private var navigator: ConfigNavigator

    /// The id of the socket row to momentarily highlight, set when a cartridge's
    /// Peripherals view sends the user to a bank here. Cleared after a short
    /// interval. Keyed by the row's id, not its label, since labels can repeat.
    @State private var highlightedRowID: String?

    /// The "what was withheld" sheet, when open: the socket's `could_fit` items
    /// the draft cannot yet take, each with the server's reason (spec 5.10). nil
    /// when closed. Driven by the "N more need hardware not yet fitted..." line
    /// of either ROM picker.
    @State private var withheldSheet: WithheldRomsSheet.Model?

    private typealias Content = SidewaysSocketEditor.Content
    private typealias SocketKind = SidewaysSocketEditor.SocketKind

    private var editor: SidewaysSocketEditor? {
        schema.map { SidewaysSocketEditor(schema: $0) }
    }

    private var currentSlots: [MachineDraft.SidewaysSlot] {
        draft.sidewaysBank?.slots ?? []
    }

    private var rows: [SidewaysSocketEditor.Row] {
        editor?.rows(currentSlots: currentSlots,
                     originalSlots: originalDraft.sidewaysBank?.slots ?? []) ?? []
    }

    /// A key over all loaded images, so title resolution re-runs when they change.
    private var imagesKey: String {
        rows.compactMap { $0.content.image }.sorted().joined(separator: "|")
    }

    /// The cartridge-socket projection, when the model has an extensions schema.
    private var cartridgeSockets: CartridgeSockets? {
        extensionsSchema.map { CartridgeSockets(extensionsSchema: $0) }
    }

    /// The cartridge state of a socket row: ordinary for a motherboard socket, or
    /// (for a `provided_by_point` socket) whether a cartridge is fitted at its
    /// point.
    private func cartridgeState(for row: SidewaysSocketEditor.Row) -> CartridgeSockets.SocketState {
        cartridgeSockets?.state(of: row.socket, in: draft) ?? .ordinary
    }

    /// The capabilities that govern a row's controls: the fitted cartridge's bank
    /// capabilities when a cartridge provides the socket, else the socket's own.
    /// (A cartridge-provided socket's own capabilities are just "empty".)
    private func effectiveCapabilities(for row: SidewaysSocketEditor.Row) -> [String] {
        if case .cartridgePresent(_, _, _, _, let caps) = cartridgeState(for: row) { return caps }
        return row.socket.capabilities
    }

    /// The indices (into `rows`) of the unfitted cartridge banks: the rows that
    /// are fixed anchors in the reorder list.
    private var cartridgeAbsentRowIndices: Set<Int> {
        var result = Set<Int>()
        for (index, row) in rows.enumerated() {
            if case .cartridgeAbsent = cartridgeState(for: row) { result.insert(index) }
        }
        return result
    }

    /// The indices (into `rows`) of the rows a drag may neither move nor cross:
    /// the unfitted cartridge banks, where no ROM belongs. A ROM set's part rows
    /// are no longer anchors -- each part moves on its own, and the pair may end
    /// up apart, since the server fits the parts wherever they sit.
    private var reorderAnchorRowIndices: Set<Int> {
        cartridgeAbsentRowIndices
    }

    /// Whether a drag-to-reorder move is allowed: a move may not include or cross
    /// an anchor row (an unfitted cartridge bank), since that would displace the
    /// anchor or discard a dragged ROM into it. A move entirely above, or entirely
    /// below, the anchors is fine. Pure, so the rule is pinned in tests.
    static func reorderAllowed(source: IndexSet, destination: Int,
                               anchorRowIndices: Set<Int>) -> Bool {
        if anchorRowIndices.isEmpty { return true }
        var touched = source
        touched.insert(destination)
        guard let lo = touched.min(), let hi = touched.max() else { return true }
        return !anchorRowIndices.contains { ($0 >= lo && $0 <= hi) }
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            // The OS (MOS) ROM heads the section, above the sideways banks: the
            // host's own firmware, in the memory map's order (OS over sideways).
            if mosSchema != nil {
                mosControl
                    .padding(.horizontal, 12)
                    .padding(.top, 12)
                Divider()
                    .padding(.horizontal, 12)
                    .padding(.top, 12)
            }

            header
                .padding(.horizontal, 12)
                .padding(.top, 12)

            if rows.isEmpty {
                Text("This machine has no configurable sideways sockets.")
                    .font(.caption)
                    .foregroundColor(.secondary)
                    .padding(12)
                Spacer()
            } else {
                // Rows are draggable to reorder: dragging moves a socket's
                // contents (image + kind), not its identity, so the sockets stay
                // in priority order while the ROMs move between them.
                ScrollViewReader { proxy in
                List {
                    ForEach(rows) { row in
                        socketRow(row)
                            .id(row.id)
                            // Pin every row to the section's 12pt gutter (the
                            // header and MOS row use the same), so the rows align
                            // with the header and, crucially, each row's trailing
                            // action menu shares one x with the MOS row's -- which
                            // the MOS row below matches explicitly. The inner row
                            // keeps its own vertical padding, so the insets carry
                            // only the horizontal gutter.
                            .listRowInsets(EdgeInsets(top: 0, leading: 12, bottom: 0, trailing: 12))
                            .listRowBackground(highlightedRowID == row.id
                                ? Color.accentColor.opacity(0.15) : Color.clear)
                    }
                    .onMove { source, destination in
                        guard let editor else { return }
                        // An unfitted cartridge bank ("No cartridge") is a fixed
                        // anchor: not a drag source, taking no drop, and a move may
                        // not cross one (that would discard a ROM). Reject any move
                        // touching one. A set's parts move freely, each on its own.
                        guard Self.reorderAllowed(source: source, destination: destination,
                                                  anchorRowIndices: reorderAnchorRowIndices)
                        else { return }
                        let newSlots = editor.slots(
                            movingContentsFromOffsets: source, toOffset: destination,
                            currentSlots: currentSlots,
                            originalSlots: originalDraft.sidewaysBank?.slots ?? [])
                        setSlots(newSlots)
                    }
                }
                .listStyle(.plain)
                .onAppear { revealIfNeeded(proxy) }
                .onChange(of: navigator.revealSocketID) { _ in revealIfNeeded(proxy) }
                }
            }
        }
        .onAppear { titles.resolver = romResolver }
        .task(id: imagesKey) {
            for image in rows.compactMap({ $0.content.image }) {
                await titles.resolve(image)
            }
        }
        .task(id: effectiveMos) {
            if let image = effectiveMos, !image.isEmpty { await titles.resolve(image) }
        }
        .sheet(item: $withheldSheet) { model in
            WithheldRomsSheet(model: model) { withheldSheet = nil }
        }
    }

    // MARK: - MOS ROM

    /// The MOS image the machine will boot with: the draft's own, else the
    /// model's default from the schema. nil only when there is no MOS schema.
    private var effectiveMos: String? {
        if let image = draft.mosImageUri, !image.isEmpty { return image }
        return mosSchema?.default
    }

    /// Whether the MOS differs from the preset as loaded.
    private var mosChanged: Bool {
        draft.mosImageUri != originalDraft.mosImageUri
    }

    /// The MOS ROM control, heading the Memory section above the sideways banks:
    /// the MOS the machine will boot with -- its title over its file name, the
    /// file name alone when the server does not recognise the image. It is built
    /// like the sideways rows beneath it (spec 5.8): one three-dots action menu
    /// at the row's end, holding Browse for ROM image…, Library (the #330 picker
    /// with its withheld line, spec 5.10) and Use Default, in that order.
    private var mosControl: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(mosSchema?.label.isEmpty == false ? mosSchema!.label : "MOS ROM")
                .font(.headline)

            HStack(spacing: 8) {
                mosValue

                // Pin the action menu to the row's trailing edge so its "..."
                // lands in the same column as every sideways row's "..." below
                // (both now sit inside the section's 12pt gutter). The flexible
                // spacer is what pushes it there; dropping the old 420 cap lets
                // the row span the full gutter width the rows use. A two-line MOS
                // value (a recognised ROM) keeps the glyph vertically centred, as
                // a sideways row's does, since the HStack centres by default.
                Spacer(minLength: 8)

                if mosChanged {
                    Image(systemName: "pencil.circle.fill")
                        .font(.caption)
                        .foregroundColor(.accentColor)
                        .help("Changed from the preset's MOS ROM")
                }

                mosActionsMenu
            }

            Text("The operating-system ROM. Leave as the model's default unless you have a reason to change it.")
                .font(.caption)
                .foregroundColor(.secondary)

            DiagnosticLabels(diagnostics: diagnostics.atPath("/mos_image_uri"))
        }
    }

    /// The MOS row's three-dots action menu (spec 5.8): Browse for a ROM image,
    /// the Library picker (spec 5.10, #330, with its "N more need hardware..."
    /// line), then Use Default. Use Default stands where a sideways row's Clear
    /// stands -- it is the MOS row's way of emptying the user's choice -- and is
    /// disabled until the MOS has been changed from the preset. No Clear, no Copy
    /// Path: the MOS always has a value (its default), so there is nothing to
    /// clear and no useful path to copy.
    private var mosActionsMenu: some View {
        romActionMenu(help: "Image actions for the MOS ROM") {
            Button("Browse for ROM image…") { browseForMos() }
            mosLibraryMenu
            Button("Use Default") { draft.mosImageUri = originalDraft.mosImageUri }
                .disabled(!mosChanged)
        }
    }

    /// The MOS value: its title over its file name, or the file name alone when
    /// the server does not recognise the image ("Default" when there is none).
    /// The title is the server's (describe-rom from the OS ROM manifest), never
    /// guessed here.
    @ViewBuilder
    private var mosValue: some View {
        let image = effectiveMos
        let fileName = (image?.isEmpty == false)
            ? URL(fileURLWithPath: image!).lastPathComponent : "Default"
        let title = image.flatMap { titles.title(forImage: $0) }
        VStack(alignment: .leading, spacing: 1) {
            if let title {
                Text(title)
                    .font(.subheadline)
                    .lineLimit(1)
                    .truncationMode(.middle)
                Text(fileName)
                    .font(.caption)
                    .foregroundColor(.secondary)
                    .lineLimit(1)
                    .truncationMode(.middle)
            } else {
                Text(fileName)
                    .font(.subheadline)
                    .lineLimit(1)
                    .truncationMode(.middle)
            }
        }
    }

    /// Browse for a MOS ROM image file and record its path in the draft.
    private func browseForMos() {
        fieldEditCoordinator?.commitActiveEdit()
        let panel = NSOpenPanel()
        panel.title = "Select MOS ROM Image"
        panel.allowedContentTypes = [UTType(filenameExtension: "rom") ?? .data]
        panel.allowsMultipleSelection = false
        panel.canChooseDirectories = false
        panel.directoryURL = DialogLocations.shared.startDirectory(for: .chooseRom)

        guard panel.runModal() == .OK, let url = panel.url else { return }
        DialogLocations.shared.remember(url, for: .chooseRom)
        draft.mosImageUri = url.path
        Task { await titles.resolve(url.path) }
    }

    /// The Library picker of the shipped MOS ROMs the server offers this machine
    /// (the usable "mos"-socket items, by title). Choosing one carries its bare
    /// id into the draft's MOS; the server resolves it at launch, and the field
    /// shows the server's title for it (describe-rom) as it does a browsed file.
    /// When none is offered the menu holds the single greyed line, so it still
    /// opens and explains itself.
    private var mosLibraryMenu: some View {
        let groups = RomLibraryMenu.mosGroups(from: romLibrary)
        let withheld = RomLibraryMenu.mosWithheld(from: romLibrary)
        return Menu("Library") {
            if groups.isEmpty {
                Button("No library MOS ROMs for this machine") { }
                    .disabled(true)
            } else {
                // The machine's own (preset) MOS ROMs first, then a separator,
                // then the built-in ones; the separator only when both present.
                ForEach(groups.preset, id: \.id, content: mosLibraryButton)
                if groups.hasSeparator { Divider() }
                ForEach(groups.builtin, id: \.id, content: mosLibraryButton)
            }
            withheldLine(withheld)
        }
    }

    private func mosLibraryButton(_ item: LibraryEntry) -> some View {
        Button(item.title) { chooseLibraryMos(item) }
            .help(item.description)
    }

    /// Set the draft's MOS to a library item by its bare id.
    private func chooseLibraryMos(_ item: LibraryEntry) {
        draft.mosImageUri = item.id
        Task { await titles.resolve(item.id) }
    }

    // MARK: - Header

    private var header: some View {
        VStack(alignment: .leading, spacing: 4) {
            Text("Sideways ROM / RAM")
                .font(.headline)
            Text("Listed highest-priority first. At reset the machine enters the language ROM in the highest-numbered slot.")
                .font(.caption)
                .foregroundColor(.secondary)
            if schema?.hasAliasing == true {
                Text("Each socket on this machine answers several aliased slot numbers.")
                    .font(.caption2)
                    .foregroundColor(.secondary)
            }
        }
        .padding(.bottom, 8)
    }

    /// Scroll a bank row into view and briefly highlight it when a cartridge's
    /// Peripherals view sends the user here, then clear the one-shot cue.
    private func revealIfNeeded(_ proxy: ScrollViewProxy) {
        guard let rowID = navigator.revealSocketID else { return }
        navigator.revealSocketID = nil
        // The navigator names the socket by its own unique id (the rows' key), so
        // a cartridge's two banks, which share a label, still reveal the right one.
        guard rows.contains(where: { $0.id == rowID }) else { return }
        withAnimation { proxy.scrollTo(rowID, anchor: .center) }
        highlightedRowID = rowID
        Task { @MainActor in
            try? await Task.sleep(nanoseconds: 1_600_000_000)
            if highlightedRowID == rowID { withAnimation { highlightedRowID = nil } }
        }
    }

    // MARK: - Socket Row

    @ViewBuilder
    private func socketRow(_ row: SidewaysSocketEditor.Row) -> some View {
        // A cartridge slot with no cartridge fitted is not an empty ROM socket:
        // it reads "No cartridge" and sends the user to fit one under Peripherals.
        if case .cartridgeAbsent(let point, let pointName) = cartridgeState(for: row) {
            noCartridgeRow(row, point: point, pointName: pointName)
        } else {
            populatedSocketRow(row)
        }
    }

    /// An ordinary socket row (a motherboard socket, or a cartridge bank with a
    /// cartridge fitted): the image, the kind picker and the actions menu, with
    /// the controls governed by the socket's effective capabilities.
    private func populatedSocketRow(_ row: SidewaysSocketEditor.Row) -> some View {
        let caps = effectiveCapabilities(for: row)
        let setPart = romSetPart(row)
        return VStack(alignment: .leading, spacing: 3) {
            HStack(spacing: 8) {
                // Every populated socket row is draggable to reorder. A set's
                // parts move on their own now, so each shows a drag handle; the
                // pair may end up apart, each row still reading as its set part.
                Image(systemName: "line.3.horizontal")
                    .font(.system(size: 12))
                    .foregroundColor(.secondary)
                    .help("Drag to reorder this socket's contents")
                    .frame(width: 14)

                Text(row.label)
                    .font(.subheadline)
                    .fontWeight(.medium)
                    .frame(width: 52, alignment: .leading)

                Text(rowContentText(row, setPart: setPart))
                    .font(.subheadline)
                    .foregroundColor(row.content.kind == .empty ? .secondary : .primary)
                    .lineLimit(1)
                    .truncationMode(.middle)
                    .frame(maxWidth: .infinity, alignment: .leading)

                if row.isChanged {
                    Image(systemName: "pencil.circle.fill")
                        .font(.caption)
                        .foregroundColor(.accentColor)
                        .help("Changed from the preset's configuration")
                }

                Group {
                    if caps.contains("write_protect") && row.content.kind == .ram {
                        writeProtectPadlock(row)
                    } else {
                        Color.clear
                    }
                }
                .frame(width: 16)

                // A set's banks are a ROM each, fixed by the set; the kind picker
                // would only let the user break the pair, so a set part shows it
                // disabled (the Library submenu replaces, Clear clears the pair).
                kindPicker(row, caps: caps)
                    .disabled(setPart != nil)

                actionsMenu(row, caps: caps)
            }

            Text(captionText(for: row))
                .font(.caption2)
                .foregroundColor(.secondary)
                .padding(.leading, 82)

            let rowDiagnostics = diagnostics(for: row)
            if !rowDiagnostics.isEmpty {
                DiagnosticLabels(diagnostics: rowDiagnostics)
                    .padding(.leading, 82)
            }
        }
        .padding(.vertical, 6)
    }

    /// A cartridge bank whose slot has no cartridge fitted: "No cartridge", no
    /// image browse or kind change, and a link to the slot under Peripherals.
    private func noCartridgeRow(_ row: SidewaysSocketEditor.Row,
                                point: String, pointName: String) -> some View {
        VStack(alignment: .leading, spacing: 3) {
            HStack(spacing: 8) {
                // No drag handle: there is nothing to reorder in an unfitted slot.
                Color.clear.frame(width: 14)

                Text(row.label)
                    .font(.subheadline)
                    .fontWeight(.medium)
                    .frame(width: 52, alignment: .leading)

                Text("No cartridge")
                    .font(.subheadline)
                    .foregroundColor(.secondary)
                    .frame(maxWidth: .infinity, alignment: .leading)

                Button {
                    navigator.goToPeripherals(point: point)
                } label: {
                    Label("Fit a cartridge…", systemImage: "arrow.right.circle")
                }
                .buttonStyle(.link)
                .help("Fit a cartridge in the \(pointName) under Peripherals")

                // A bank whose cartridge was removed while a ROM was loaded keeps
                // that entry as an orphan (the resolver's sentence). Offer a
                // Clear-only menu so it can be dropped without refitting a
                // cartridge; a plain unfitted bank has no menu.
                if cartridgeSockets?.hasOrphanEntry(socket: row.socket, in: draft) == true {
                    Menu {
                        Button("Clear") { clearOrphanEntry(row) }
                    } label: {
                        Image(systemName: "ellipsis.circle")
                    }
                    .menuStyle(.borderlessButton)
                    .fixedSize()
                    .help("Drop the leftover ROM entry for this bank")
                }
            }

            Text("The \(pointName) takes a cartridge, fitted under Peripherals.")
                .font(.caption2)
                .foregroundColor(.secondary)
                .padding(.leading, 82)

            let rowDiagnostics = diagnostics(for: row)
            if !rowDiagnostics.isEmpty {
                DiagnosticLabels(diagnostics: rowDiagnostics)
                    .padding(.leading, 82)
            }
        }
        .padding(.vertical, 6)
    }

    /// The server's diagnostics for this socket's slot. resolve-preset keys a
    /// slot diagnostic by its index in the draft's slots array, so map the
    /// socket to that index first.
    private func diagnostics(for row: SidewaysSocketEditor.Row) -> [PresetManager.PresetDiagnostic] {
        guard let index = currentSlots.firstIndex(where: { row.socket.slots.contains($0.slot) })
        else { return [] }
        return diagnostics.forSidewaysSlot(index: index)
    }

    private func kindPicker(_ row: SidewaysSocketEditor.Row, caps: [String]) -> some View {
        let supportsRom = caps.contains("rom")
        let supportsRam = caps.contains("ram")
        let supportsEmpty = caps.contains("empty")
        let optionCount = (supportsRom ? 1 : 0)
            + (supportsRam ? 1 : 0)
            + (supportsEmpty ? 1 : 0)
        return Picker("", selection: Binding(
            get: { row.content.kind },
            set: { newKind in changeKind(of: row, to: newKind) }
        )) {
            if supportsRom { Text("ROM").tag(SocketKind.rom) }
            if supportsRam { Text("RAM").tag(SocketKind.ram) }
            if supportsEmpty { Text("Empty").tag(SocketKind.empty) }
        }
        .pickerStyle(.menu)
        .labelsHidden()
        .frame(width: 88)
        .disabled(optionCount <= 1)
        .help(optionCount <= 1
              ? "This socket only ever holds \(row.content.kind.label)"
              : "ROM (read-only), RAM (writable), or empty")
    }

    private func writeProtectPadlock(_ row: SidewaysSocketEditor.Row) -> some View {
        Button {
            var content = row.content
            content.writeProtected.toggle()
            setContent(content, for: row)
        } label: {
            Image(systemName: row.content.writeProtected ? "lock.fill" : "lock.open")
                .foregroundColor(row.content.writeProtected ? .accentColor : .secondary)
        }
        .buttonStyle(.borderless)
        .help(row.content.writeProtected
              ? "Allow writes to this sideways RAM"
              : "Write-protect this sideways RAM")
    }

    /// The three-dots action control that sits at the end of the MOS row and
    /// every sideways row (spec 5.8, 5.10): an ellipsis menu holding that row's
    /// image actions. The chrome -- the icon, the borderless style, the sizing --
    /// is shared here so the MOS row is built like the sideways rows rather than
    /// as a second copy; only the menu items differ by row.
    private func romActionMenu<Content: View>(help: String,
                                              @ViewBuilder content: () -> Content) -> some View {
        Menu(content: content) {
            Image(systemName: "ellipsis.circle")
        }
        .menuStyle(.borderlessButton)
        .fixedSize()
        .help(help)
    }

    private func actionsMenu(_ row: SidewaysSocketEditor.Row, caps: [String]) -> some View {
        let setPart = romSetPart(row)
        return romActionMenu(help: "Image actions for this socket") {
            if caps.contains("write_protect") && row.content.kind == .ram {
                Toggle("Write-Protect", isOn: Binding(
                    get: { row.content.writeProtected },
                    set: { var c = row.content; c.writeProtected = $0; setContent(c, for: row) }
                ))
                Divider()
            }
            // Browse and the library both load a ROM in one step, so they are
            // offered only where the socket can hold a ROM (#300); an
            // "empty"-only socket shows neither. Library sits under Browse, as it
            // does on the disc and tape menus.
            if caps.contains("rom") {
                Button("Browse for ROM image…") { browseForImage(row) }
                sidewaysLibraryMenu(row)
            }
            Button("Clear") {
                if let setPart {
                    clearSet(setPart)
                } else {
                    var c = row.content
                    c.image = nil
                    setContent(c, for: row)
                }
            }
            .disabled(row.content.image == nil)
            Button("Copy Path") {
                if let image = row.content.image {
                    NSPasteboard.general.clearContents()
                    NSPasteboard.general.setString(image, forType: .string)
                }
            }
            .disabled(row.content.image == nil)
            if let filepath = row.content.revealableFilepath {
                Button("Reveal in Finder") {
                    NSWorkspace.shared.activateFileViewerSelecting([URL(fileURLWithPath: filepath)])
                }
            }
            if row.isChanged {
                Divider()
                Button("Revert to Default") { revert(row) }
            }
        }
    }

    /// The text for a socket row's content. A set part shows the set's title on
    /// its chosen bank and the title plus a part note on a lower bank, so the
    /// user sees the pair. A single library ROM shows the server's listing title,
    /// found by its id, so the row reads the same whether the draft holds the
    /// bare id (just chosen) or its resolved "<id>.rom" file (loaded, or after a
    /// re-resolve). Anything else -- a browsed file, RAM, empty -- shows the
    /// server's ROM title or the socket kind, as before (`RomTitleCache`).
    private func rowContentText(_ row: SidewaysSocketEditor.Row, setPart: RomSetPart?) -> String {
        if let setPart {
            return setPart.partNumber == 1
                ? setPart.setTitle
                : "\(setPart.setTitle) part \(setPart.partNumber)"
        }
        if let image = row.content.image, !image.isEmpty, !image.contains("/"),
           let item = RomLibraryMenu.item(forID: libraryStem(of: image), in: romLibrary) {
            return item.title
        }
        return titles.displayText(for: row.content)
    }

    /// A bare image's library id: its name with a trailing ".rom" dropped, so a
    /// single ROM's id and its resolved "<id>.rom" file both resolve to the id.
    private func libraryStem(of image: String) -> String {
        image.hasSuffix(".rom") ? String(image.dropLast(".rom".count)) : image
    }

    private func captionText(for row: SidewaysSocketEditor.Row) -> String {
        let slotsLabel = row.slots.count > 1 ? "Slots" : "Slot"
        var segments = ["\(slotsLabel) \(row.slotsLabel) · priority \(row.priority)"]
        if let setPart = romSetPart(row) {
            segments.append("Part \(setPart.partNumber) of \(setPart.totalParts)")
        }
        let kinds = titles.kinds(for: row.content)
        if !kinds.isEmpty {
            segments.append(kinds.map { $0 == "romfs" ? "ROMFS" : $0 }.joined(separator: " · "))
        }
        // A cartridge-provided bank names the cartridge that brings it.
        if case .cartridgePresent(_, _, _, let cartridgeDisplayName, _) = cartridgeState(for: row) {
            segments.append(cartridgeDisplayName)
        }
        return segments.joined(separator: " · ")
    }

    // MARK: - Library (spec 5.10)

    /// The Library submenu for a sideways slot: the usable "sideways" ROMs the
    /// server offers this machine, by title, ROM sets among them on the same
    /// terms (the server's usability verdict already accounts for the free banks a
    /// set's later parts need). Choosing a single ROM sets the slot to its bare
    /// id; choosing a set fills this bank and the nearest free bank(s). When none
    /// is offered the submenu holds the single greyed line, so it still opens and
    /// explains itself, as the disc and tape menus do.
    private func sidewaysLibraryMenu(_ row: SidewaysSocketEditor.Row) -> some View {
        let listing = libraryListing(for: row)
        let groups = RomLibraryMenu.sidewaysGroups(from: listing)
        let withheld = RomLibraryMenu.sidewaysWithheld(from: listing)
        return Menu("Library") {
            if groups.isEmpty {
                Button("No library ROMs for this slot") { }
                    .disabled(true)
            } else {
                // The machine's own (preset) ROMs first, then a separator, then
                // the built-in ones; the separator only when both are present.
                ForEach(groups.preset, id: \.id) { sidewaysLibraryButton($0, for: row) }
                if groups.hasSeparator { Divider() }
                ForEach(groups.builtin, id: \.id) { sidewaysLibraryButton($0, for: row) }
            }
            withheldLine(withheld)
        }
    }

    /// The "N more need hardware not yet fitted..." line that ends a ROM picker
    /// when the listing holds `could_fit` items the draft cannot yet take (spec
    /// 5.10). After a separator, so it reads apart from the usable items;
    /// choosing it opens the reason sheet. Absent (and no separator) when nothing
    /// is withheld, so an ordinary picker looks exactly as before.
    @ViewBuilder
    private func withheldLine(_ withheld: [LibraryEntry]) -> some View {
        if !withheld.isEmpty {
            Divider()
            Button(LibraryItemMenu.withheldLineLabel(count: withheld.count)) {
                withheldSheet = WithheldRomsSheet.Model(items: withheld)
            }
        }
    }

    private func sidewaysLibraryButton(_ item: LibraryEntry,
                                       for row: SidewaysSocketEditor.Row) -> some View {
        Button(libraryItemLabel(item)) { chooseLibraryItem(item, for: row) }
            .help(item.description)
    }

    /// The listing a slot's Library submenu reads: for an occupied slot, the
    /// "replace" listing for the draft with that slot emptied (so the free-socket
    /// and already-fitted verdicts do not hide the ROM the user means to swap
    /// in); for an empty slot, the draft's own listing. The replace listing falls
    /// back to the base one until it has been fetched.
    private func libraryListing(for row: SidewaysSocketEditor.Row) -> [LibraryEntry] {
        if let slot = occupiedRomSlot(of: row), let replace = replaceRomLibraries[slot] {
            return replace
        }
        return romLibrary
    }

    /// The bank at which `row`'s socket holds a ROM, if it holds one; nil for an
    /// empty or RAM socket. Keys the socket's replace listing.
    private func occupiedRomSlot(of row: SidewaysSocketEditor.Row) -> Int? {
        guard let entry = currentSlots.first(where: { row.socket.slots.contains($0.slot) }),
              entry.type == "rom", !(entry.imageUri ?? "").isEmpty else { return nil }
        return entry.slot
    }

    /// A library ROM's menu label: its title, with a note for a set so the user
    /// knows it takes more than one bank.
    private func libraryItemLabel(_ item: LibraryEntry) -> String {
        item.parts >= 2 ? "\(item.title) (\(item.parts) ROMs)" : item.title
    }

    /// Fit a library ROM in `row`'s socket: a set across this bank and the banks
    /// below, a single ROM in this bank alone.
    private func chooseLibraryItem(_ item: LibraryEntry, for row: SidewaysSocketEditor.Row) {
        if item.parts >= 2 {
            chooseSet(item, for: row)
        } else {
            var content = row.content
            content.kind = .rom
            content.image = item.id
            content.writeProtected = false
            content.source = nil
            setContent(content, for: row)
            Task { await titles.resolve(item.id) }
        }
    }

    /// Fit the set `set` at `row`'s bank: part 1 in this bank, each later part in
    /// the nearest free bank (below for preference, then above), each written as
    /// its own part file (the form the server resolves a set id to, so every bank
    /// reads as a set part on its own and both rows show taken at once). The parts
    /// need not be adjacent. `banksForSet` returns the banks, or nil if there is
    /// no room -- which the server's usability verdict should already have ruled
    /// out, so this does nothing then rather than fit a partial set.
    private func chooseSet(_ set: LibraryEntry, for row: SidewaysSocketEditor.Row) {
        guard let editor else { return }
        let startBank = row.socket.representativeSlot
        let images = RomLibraryMenu.partImages(forSet: set)
        guard let banks = RomLibraryMenu.banksForSet(
            partCount: images.count, startBank: startBank,
            freeBanks: freeRomBanks(excluding: startBank)) else { return }
        var slots = currentSlots
        for (image, bank) in zip(images, banks) {
            guard let socket = socket(owningBank: bank) else { continue }
            let content = Content(kind: .rom, image: image, writeProtected: false, source: nil)
            slots = editor.slots(settingSocket: socket, to: content, in: slots)
        }
        setSlots(slots)
    }

    /// Clear every bank holding a part of the set `setPart` names, so clearing
    /// either part of a set clears the pair.
    private func clearSet(_ setPart: RomSetPart) {
        guard let editor, let schema else { return }
        var slots = currentSlots
        for socket in schema.sockets {
            let content = editor.content(for: socket, in: slots)
            guard let image = content.image,
                  let part = RomLibraryMenu.setPart(ofImage: image, in: romLibrary),
                  part.setID == setPart.setID else { continue }
            slots = editor.slots(settingSocket: socket, to: .empty, in: slots)
        }
        setSlots(slots)
    }

    /// How this row's bank reads as a part of a ROM set, or nil when it is an
    /// ordinary ROM, RAM or empty. Drives the row's set title and part label.
    private func romSetPart(_ row: SidewaysSocketEditor.Row) -> RomSetPart? {
        guard let image = row.content.image else { return nil }
        return RomLibraryMenu.setPart(ofImage: image, in: romLibrary)
    }

    /// The socket answering `bank`, if the machine has one.
    private func socket(owningBank bank: Int) -> SidewaysSocketSchema? {
        schema?.sockets.first { $0.slots.contains(bank) }
    }

    /// The banks a set's later parts may land in: every bank the machine has that
    /// can hold a ROM, is not a cartridge bank, and is empty, except `startBank`
    /// itself (part 1's home, written regardless). `banksForSet` picks from these
    /// by nearest, below first.
    private func freeRomBanks(excluding startBank: Int) -> Set<Int> {
        guard let editor, let schema else { return [] }
        var free = Set<Int>()
        for socket in schema.sockets where socket.supportsRom && !socket.isCartridgeProvided {
            let bank = socket.representativeSlot
            guard bank != startBank,
                  editor.content(for: socket, in: currentSlots).kind == .empty else { continue }
            free.insert(bank)
        }
        return free
    }

    // MARK: - Edits (write through to the draft)

    private func setSlots(_ slots: [MachineDraft.SidewaysSlot]) {
        draft.sidewaysBank = MachineDraft.SidewaysBank(
            slots: slots, extra: draft.sidewaysBank?.extra ?? [:])
    }

    private func setContent(_ content: Content, for row: SidewaysSocketEditor.Row) {
        guard let editor else { return }
        setSlots(editor.slots(settingSocket: row.socket, to: content, in: currentSlots))
    }

    /// Drop a cartridge bank's orphaned entry entirely, so the bank returns to a
    /// clean unfitted state (no entry, no resolver sentence) without refitting a
    /// cartridge.
    private func clearOrphanEntry(_ row: SidewaysSocketEditor.Row) {
        guard let editor else { return }
        setSlots(editor.slots(clearingSocket: row.socket, in: currentSlots))
    }

    /// Change a socket's kind. Selecting ROM on a socket with no image opens a
    /// browse so the draft only ever records a ROM once an image is chosen;
    /// cancelling leaves the socket unchanged.
    private func changeKind(of row: SidewaysSocketEditor.Row, to newKind: SocketKind) {
        var content = row.content
        content.kind = newKind
        // Changing the kind is an explicit override, so this is no longer a
        // MOS-derived bank. (The browse path below drops it too.)
        content.source = nil
        switch newKind {
        case .empty:
            content.image = nil
            content.writeProtected = false
            setContent(content, for: row)
        case .ram:
            setContent(content, for: row)
        case .rom:
            if let image = content.image, !image.isEmpty {
                content.writeProtected = false
                setContent(content, for: row)
            } else {
                // No image yet: pick one, else leave the socket as it was.
                browseForImage(row, forcingKind: .rom)
            }
        }
    }

    /// Reset a socket to the preset's original content for it.
    private func revert(_ row: SidewaysSocketEditor.Row) {
        guard let editor else { return }
        let original = editor.content(for: row.socket,
                                      in: originalDraft.sidewaysBank?.slots ?? [])
        setContent(original, for: row)
    }

    /// Browse for a ROM image. For a ROM socket this is the ROM; for a RAM socket
    /// it is an optional startup pre-load image.
    private func browseForImage(_ row: SidewaysSocketEditor.Row, forcingKind: SocketKind? = nil) {
        let panel = NSOpenPanel()
        panel.title = "Select ROM Image"
        panel.allowedContentTypes = [UTType(filenameExtension: "rom") ?? .data]
        panel.allowsMultipleSelection = false
        panel.canChooseDirectories = false
        panel.directoryURL = DialogLocations.shared.startDirectory(for: .chooseRom)

        guard panel.runModal() == .OK, let url = panel.url else { return }
        DialogLocations.shared.remember(url, for: .chooseRom)
        var content = row.content
        if let forcingKind { content.kind = forcingKind }
        // Browsing into an empty socket loads it as a ROM (one less step); a RAM
        // socket keeps its kind and treats the image as a preload.
        if content.kind == .empty { content.kind = .rom }
        content.image = url.path
        // The user has chosen their own image, so this is no longer a MOS-derived
        // bank: drop the marker (the server will then honour the explicit image,
        // and flag it if it does not match the MOS).
        content.source = nil
        setContent(content, for: row)
        Task { await titles.resolve(url.path) }
    }
}
