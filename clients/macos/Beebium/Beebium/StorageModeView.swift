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

/// Naming rules for a blank disc the user saves, factored out of the view so
/// they can be tested without a panel. The server detects a disc's format from
/// its file extension, so a saved blank must keep the template's own.
enum BlankDiscNaming {
    /// The chosen save URL, made to carry the template's file extension:
    /// unchanged when it already matches (case-insensitive), otherwise the
    /// template's extension is appended. The save panel can return a name the
    /// user typed with no extension, or a different one, and either would have
    /// the server refuse the image or read it as the wrong format.
    static func url(forChosen chosenURL: URL, templateFilename: String) -> URL {
        let templateExtension = (templateFilename as NSString).pathExtension
        guard !templateExtension.isEmpty else { return chosenURL }
        if chosenURL.pathExtension.lowercased() == templateExtension.lowercased() {
            return chosenURL
        }
        return chosenURL.appendingPathExtension(templateExtension)
    }
}

/// Which indicator a floppy drive row follows, as a pure rule so the per-drive
/// binding is tested without a view. Each drive has its own activity LED in the
/// indicator stream ("floppy-0-activity-led", "floppy-1-activity-led", matching
/// the server), so a drive's row lights only for that drive. This replaces a
/// binding to the shared motor line, which is on for both drives during any
/// access and so lit both rows (#370). The status bar, which reflects the same
/// per-name stream, was already right.
enum FloppyActivityIndicator {
    /// The indicator-stream name for a drive's own activity LED.
    static func name(forDrive drive: Int) -> String {
        "floppy-\(drive)-activity-led"
    }

    /// Whether a drive's own activity LED is lit (any non-zero brightness) in
    /// the indicator values. A drive-0 access lights drive 0's LED, not drive 1's.
    static func isActive(drive: Int, indicatorValues: [String: UInt32]) -> Bool {
        (indicatorValues[name(forDrive: drive)] ?? 0) > 0
    }
}

/// Storage mode view: floppy drives at the top (powered by DiscClient
/// as before), then a section per media type for storage devices
/// published by peripheral extensions (hard discs today; RAM discs,
/// microdrives, etc. once we have them).
///
/// Peripheral storage devices are read from PeripheralsClient.tree by
/// walking the node hierarchy and collecting StorageDevice entries
/// in tree order. Activity indicators stream through the existing
/// IndicatorClient -- the StorageDevice.activityIndicatorName is the
/// key into that client's published values dictionary.
struct StorageModeView: View {
    @ObservedObject var cassetteClient: CassetteClient
    @ObservedObject var discClient: DiscClient
    @ObservedObject var peripheralsClient: PeripheralsClient
    @ObservedObject var indicatorClient: IndicatorClient
    /// Whether the server is on this host.
    ///
    /// Everything that hands the server a path, or opens a path the server
    /// reported, depends on the two processes sharing a filesystem.
    let isServerLocal: Bool

    var body: some View {
        if !discClient.isLoaded || !peripheralsClient.isLoaded || !cassetteClient.isLoaded {
            loadingView
        } else if !cassetteClient.hasCassetteInterface
                    && !discClient.hasDiscController && peripheralStorage.isEmpty {
            noStorageView
        } else {
            contentView
        }
    }

    /// All peripheral storage devices reachable from the current
    /// PeripheralTree, flattened in tree order. Recomputed on every
    /// access; the tree itself doesn't change often.
    private var peripheralStorage: [PeripheralStorageDevice] {
        var out: [PeripheralStorageDevice] = []
        for group in peripheralsClient.tree.groups {
            for node in group.nodes {
                collect(node, into: &out)
            }
        }
        for orphan in peripheralsClient.tree.orphans {
            collect(orphan, into: &out)
        }
        return out
    }

    private func collect(_ node: PeripheralNode,
                         into out: inout [PeripheralStorageDevice]) {
        out.append(contentsOf: node.storageDevices)
        for child in node.children {
            collect(child, into: &out)
        }
    }

    private var loadingView: some View {
        VStack(spacing: 12) {
            if let error = discClient.errorMessage {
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

    private var noStorageView: some View {
        VStack(spacing: 12) {
            Image(systemName: "internaldrive")
                .font(.system(size: 32))
                .foregroundColor(.secondary)
            Text("No Storage Devices")
                .font(.headline)
                .foregroundColor(.secondary)
            Text("This machine has no disc controller and no peripheral storage devices.")
                .font(.caption)
                .foregroundColor(.secondary)
                .multilineTextAlignment(.center)
                .padding(.horizontal, 16)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    private var contentView: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 0) {
                // The cassette deck sits above the floppy drives, which sit
                // above the hard discs (section 9.0).
                if cassetteClient.hasCassetteInterface {
                    CassetteDeckView(cassetteClient: cassetteClient,
                                     isServerLocal: isServerLocal)
                    if discClient.hasDiscController || !peripheralStorage.isEmpty {
                        Divider().padding(.horizontal, 12)
                    }
                }
                if discClient.hasDiscController {
                    floppyList
                }
                if !peripheralStorage.isEmpty {
                    if discClient.hasDiscController {
                        Divider().padding(.horizontal, 12)
                    }
                    peripheralStorageList
                }
            }
            .padding(.vertical, 8)
        }
    }

    private var floppyList: some View {
        LazyVStack(spacing: 0) {
            ForEach(Array(discClient.drives.enumerated()), id: \.offset) { index, drive in
                DriveRowView(
                    drive: drive,
                    discClient: discClient,
                    indicatorClient: indicatorClient,
                    isServerLocal: isServerLocal
                )
                if index < discClient.drives.count - 1 {
                    Divider()
                        .padding(.horizontal, 12)
                }
            }
        }
    }

    private var peripheralStorageList: some View {
        // Flat list of rows in tree order, with the same inter-row
        // divider treatment the floppy list uses above. No category
        // headers: the row title itself carries the device class
        // ("Hard Disc Drive 0", "RAM Disc Drive 0", ...).
        VStack(alignment: .leading, spacing: 0) {
            ForEach(Array(peripheralStorage.enumerated()),
                    id: \.element.id) { i, device in
                StorageDeviceRowView(device: device,
                                     indicatorClient: indicatorClient,
                                     isServerLocal: isServerLocal)
                if i < peripheralStorage.count - 1 {
                    Divider().padding(.horizontal, 12)
                }
            }
        }
    }
}

/// Row for one peripheral-published storage device. Mirrors the visual
/// layout of DriveRowView for floppies (header line with label +
/// activity dot, secondary line with detail) but without the eject /
/// browse buttons -- FIXED devices have no user-actionable affordance,
/// and REMOVABLE-device UI isn't built yet.
private struct StorageDeviceRowView: View {
    let device: PeripheralStorageDevice
    @ObservedObject var indicatorClient: IndicatorClient
    let isServerLocal: Bool

    /// The indicator value is a brightness 0-255; treat any non-zero
    /// value as "active" for the simple dot rendering. The 250ms
    /// pulse stretcher on the server side ensures brief bus
    /// transactions still register as a visible blink.
    private var isActive: Bool {
        guard !device.activityIndicatorName.isEmpty else { return false }
        return (indicatorClient.values[device.activityIndicatorName] ?? 0) > 0
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            HStack(alignment: .firstTextBaseline, spacing: 6) {
                Text(device.name)
                    .font(.headline)
                if isActive {
                    Image(systemName: "circle.fill")
                        .font(.system(size: 6))
                        .foregroundColor(.green)
                        .help("Disc activity")
                }
                Spacer()
            }
            if device.backingPath.isEmpty {
                Text("No image")
                    .font(.subheadline)
                    .foregroundColor(.secondary)
            } else {
                // Show the filename only, matching the floppy row's
                // disc-name convention. The full path stays available
                // via the tooltip and the Copy Path context menu item.
                Text(URL(fileURLWithPath: device.backingPath).lastPathComponent)
                    .font(.subheadline)
                    .foregroundColor(.secondary)
                    .lineLimit(1)
                    .truncationMode(.middle)
                    .help(device.backingPath)
                    // Same affordances as the floppy disc-name row.
                    .contextMenu {
                        Button {
                            NSPasteboard.general.clearContents()
                            NSPasteboard.general.setString(device.backingPath,
                                                           forType: .string)
                        } label: {
                            Label("Copy Path", systemImage: "doc.on.doc")
                        }
                        if isServerLocal {
                            Button {
                                let url = URL(fileURLWithPath: device.backingPath)
                                NSWorkspace.shared.activateFileViewerSelecting([url])
                            } label: {
                                Label("Reveal in Finder", systemImage: "folder")
                            }
                        }
                    }
            }
        }
        .padding(.horizontal, 16)
        .padding(.vertical, 8)
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}

/// Whether a refused eject should offer Force Eject, as a pure rule so the
/// decision is tested without a view (#375). A safe eject the server refuses
/// because the disc's changes cannot be written (DISC_ERROR_KIND_WRITE_FAILED)
/// is the one refusal on which Force Eject is offered up front: the disc would
/// otherwise be stuck until the file is restored. Every other refusal keeps the
/// existing behaviour, where Force Eject appears only once a safe eject has been
/// waiting on a busy drive.
enum EjectForceOffer {
    static func shouldOfferAfterRefusal(kind: Beebium_DiscErrorKind) -> Bool {
        kind == .writeFailed
    }
}

extension Beebium_DriveStatus {
    /// Whether this drive holds a disc borrowed from the library, as opposed to
    /// one opened from the user's own file. The server marks a borrowed disc
    /// with a library id.
    var isBorrowedFromLibrary: Bool {
        !libraryID.isEmpty
    }

    /// Whether the disc's image file cannot currently be written, so its changes
    /// are held in memory only (#375). The server sets a sentence while the
    /// condition holds and clears it once every change has been written; the row
    /// shows the sentence as a persistent warning, like write-protect, while this
    /// is true.
    var hasWriteFailure: Bool {
        !writeFailure.isEmpty
    }

    /// The title to show for a borrowed disc: the manifest title, falling back
    /// to the disc name, which the server fills with the title too.
    var borrowedDiscTitle: String {
        libraryTitle.isEmpty ? discName : libraryTitle
    }
}

/// Row view for a single floppy drive
private struct DriveRowView: View {
    let drive: Beebium_DriveStatus
    @ObservedObject var discClient: DiscClient
    @ObservedObject var indicatorClient: IndicatorClient
    /// The shared recent-discs list, behind the Browse icon's menu and fed by
    /// every successful insert this row makes.
    @ObservedObject private var recentDiscs = RecentDiscsManager.shared
    /// See StorageModeView.isServerLocal.
    let isServerLocal: Bool
    @State private var isDropTargeted = false
    @State private var isProcessing = false
    /// Reason a hovering drag will not be accepted, shown while it hovers.
    @State private var dropRefusal: DiscDropRefusal?
    /// Why the last insert or eject did not happen. A request the server
    /// turned down has to be visible -- the row would otherwise simply not
    /// change and look like nothing was tried -- but it is a passing status,
    /// so it dismisses on its own.
    @StateObject private var driveError = TransientMessage()
    /// True once a pending eject has been waiting long enough that the drive
    /// is evidently busy. The server waits indefinitely rather than pulling
    /// the disc out of a spinning drive, so this is where the user is offered
    /// that decision.
    @State private var ejectIsStalled = false
    /// Counts the wait so the offer appears at a steady delay.
    @State private var ejectWaitTask: Task<Void, Never>?
    /// True when a safe eject was refused because the disc's changes cannot be
    /// written (#375): Force Eject is offered up front, since the disc would
    /// otherwise be stuck until the file is restored. Reset once the disc leaves
    /// the drive or the write failure clears.
    @State private var offerForceEjectAfterWriteFailure = false

    private var isEmpty: Bool {
        drive.state == .empty
    }

    private var isEjecting: Bool {
        drive.state == .ejecting
    }

    private var isLoaded: Bool {
        drive.state == .loaded
    }

    /// Lit from this drive's own activity LED in the indicator stream, so a
    /// drive-0 access does not light drive 1's row (#370). The status bar shows
    /// the same per-name stream.
    private var isActive: Bool {
        FloppyActivityIndicator.isActive(
            drive: Int(drive.drive), indicatorValues: indicatorClient.values)
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            // Drive header
            HStack {
                Text("Floppy Disc Drive \(drive.drive)")
                    .font(.headline)
                Spacer()
                if isActive {
                    Image(systemName: "circle.fill")
                        .font(.system(size: 6))
                        .foregroundColor(.green)
                        .help("Disc activity")
                }
            }

            // A drop refusal or a failed action takes the same single line the
            // drive's state would otherwise occupy -- the empty prompt or the
            // disc name -- rather than adding a line below it and pushing the
            // rest of the sidebar down. Only ever one of them is shown.
            if dropRefusal != nil || driveError.kind != nil {
                DriveStatusLine(refusalMessage: dropRefusal?.message, message: driveError)
            } else if isEjecting {
                ejectingContent
            } else if isLoaded {
                loadedContent
            } else {
                emptyContent
            }

            // Actions row
            HStack(spacing: 8) {
                browseButton
                Spacer()
                if isEjecting {
                    cancelEjectButton
                    if ejectIsStalled {
                        forceEjectButton
                    }
                } else if offerForceEjectAfterWriteFailure {
                    // A safe eject was refused because the changes cannot be
                    // written; the disc is still in, so offer to force it out.
                    forceEjectButton
                }
                ejectButton
            }
        }
        .padding(12)
        .background(isDropTargeted ? Color.accentColor.opacity(0.1) : Color.clear)
        .contentShape(Rectangle())
        .onAppear { trackEjectProgress() }
        .onDisappear {
            ejectWaitTask?.cancel()
            ejectWaitTask = nil
        }
        .onChange(of: drive.state) { newState in
            trackEjectProgress()
            // Once the disc is no longer simply sitting loaded -- it is ejecting,
            // or gone -- the up-front Force Eject offer has done its job.
            if newState != .loaded { offerForceEjectAfterWriteFailure = false }
        }
        // If the file is restored and the server clears the failure, a safe eject
        // would now work, so the up-front Force Eject offer is no longer needed.
        .onChange(of: drive.writeFailure) { failure in
            if failure.isEmpty { offerForceEjectAfterWriteFailure = false }
        }
        // A fresh, acceptable drag makes any lingering error beside the point:
        // shed it as the drag arrives so retrying reads cleanly.
        .onChange(of: isDropTargeted) { targeted in
            if targeted { driveError.clear() }
        }
        .onDrop(of: [.fileURL], delegate: DiscImageDropDelegate(
            isSlotEmpty: isEmpty,
            occupiedReason: "Eject disc first",
            isServerLocal: isServerLocal,
            isTargeted: $isDropTargeted,
            refusal: $dropRefusal,
            accept: { url in insertDisc(url: url) },
            report: { message in driveError.show(message) }
        ))
    }

    // MARK: - Content Views

    private var emptyContent: some View {
        Text(isServerLocal
             ? "Empty - Drop disc image here"
             : "Empty - server is on another host")
            .font(.caption)
            .foregroundColor(.secondary)
            .frame(maxWidth: .infinity, alignment: .leading)
    }

    private var loadedContent: some View {
        VStack(alignment: .leading, spacing: 4) {
            if drive.isBorrowedFromLibrary {
                // A borrowed disc shows its library title and a small Library
                // badge where a file-backed disc shows its path. Its actions --
                // Save a Copy... and Restore Original -- sit on the name's
                // context menu, in place of Copy Path and Reveal in Finder,
                // which a borrowed disc does not have: the working copy is the
                // library's, not a file the user chose. A read-only borrowed
                // disc has no actions and so no context menu.
                HStack(spacing: 6) {
                    borrowedDiscName
                    LibraryBadge()
                        .help("Borrowed from the library")
                }
            } else if !drive.discName.isEmpty {
                // Disc name with path tooltip and context menu
                Text(drive.discName)
                    .font(.subheadline)
                    .fontWeight(.medium)
                    .lineLimit(1)
                    .help(fullPath)
                    .contextMenu {
                        Button {
                            NSPasteboard.general.clearContents()
                            NSPasteboard.general.setString(fullPath, forType: .string)
                        } label: {
                            Label("Copy Path", systemImage: "doc.on.doc")
                        }

                        // The path names a file on the server's host, so
                        // Finder can only find it when that is this host.
                        // Copy Path stays either way: the path is still what
                        // the server reported, and still worth quoting.
                        if isServerLocal {
                            Button {
                                NSWorkspace.shared.activateFileViewerSelecting([fileURL])
                            } label: {
                                Label("Reveal in Finder", systemImage: "folder")
                            }
                        }
                    }
            }

            // Write protection status
            if drive.writeProtected {
                HStack(spacing: 4) {
                    Image(systemName: "lock.fill")
                        .font(.caption2)
                    Text("Read-only")
                        .font(.caption)
                }
                .foregroundColor(.secondary)
                .help("Disc is write-protected")
            }

            // Write-back failure (#375): a persistent condition of the drive,
            // like write-protect -- not an event, so no dialog or banner. The
            // server's sentence is shown as it is, with a warning triangle, and
            // disappears the moment the server reports it has written the changes.
            if drive.hasWriteFailure {
                HStack(alignment: .firstTextBaseline, spacing: 4) {
                    Image(systemName: "exclamationmark.triangle.fill")
                        .font(.caption2)
                    Text(drive.writeFailure)
                        .font(.caption)
                        .fixedSize(horizontal: false, vertical: true)
                }
                .foregroundColor(.yellow)
                .help(drive.writeFailure)
            }
        }
    }

    private var fullPath: String {
        // drive.discURL can be either a file:// URL or a plain
        // filesystem path depending on how the disc was mounted
        // (drop vs CLI). URL(string:) parses both, but for the
        // already-plain case it returns a URL with no scheme so
        // url.path strips information; fall through to the raw
        // string in that case.
        if let url = URL(string: drive.discURL),
           url.scheme != nil && !url.scheme!.isEmpty {
            return url.path
        }
        return drive.discURL
    }

    private var fileURL: URL {
        // Always produce a file:// URL from the path string.
        // URL(string:) succeeds for plain paths too but the result
        // has no scheme, which NSWorkspace.activateFileViewerSelecting
        // silently refuses to act on -- previously the Reveal in
        // Finder menu item never fired for plain-path mounts.
        URL(fileURLWithPath: fullPath)
    }

    private var ejectingContent: some View {
        HStack(spacing: 8) {
            ProgressView()
                .scaleEffect(0.7)
            Text(ejectIsStalled ? "Ejecting - drive busy" : "Ejecting...")
                .font(.caption)
                .foregroundColor(.secondary)
        }
        .help(ejectIsStalled
              ? "Waiting for the drive to stop. Force Eject removes the disc now."
              : "Waiting for the drive to stop")
    }

    // MARK: - Buttons

    private var browseButton: some View {
        // Browsing picks a file on this host and sends its path for the
        // server to open, which only works when the server is here too.
        //
        // The folder icon is a menu whose primary action is still Browse, so a
        // plain click opens the file panel exactly as before; a small
        // disclosure chevron beside it opens the menu, which adds a Recent
        // submenu of recently inserted images. It sits on this icon because the
        // icon exists only while the drive is empty and the server is local --
        // the same gating a recent insert needs. Room is left for a future
        // New... item (#25) without adding it here.
        //
        // The .button menu style with a borderless button is what renders the
        // primary action and a visible, clickable chevron together; the legacy
        // borderless-button style draws no usable affordance for the menu.
        // The chevron menu is reachable whenever the drive is empty and idle,
        // even against a remote server: the Library submenu inserts by id with
        // no path crossing the connection, so a remote server offers its own
        // library. The items that do hand the server a local path -- Browse...,
        // Recent and New Blank Disc -- stay gated on the server being local;
        // Library is not.
        let menuReachable = isEmpty && !isProcessing
        return Menu {
            Button("Browse...") { browseForDisc() }
                .disabled(!isServerLocal)
            recentMenu
                .disabled(!isServerLocal)
            newBlankDiscMenu
                .disabled(!isServerLocal)
            libraryMenu
        } label: {
            Image(systemName: "folder")
                .font(.system(size: 16))
                .foregroundColor(menuReachable ? .primary.opacity(0.6) : .secondary.opacity(0.3))
        } primaryAction: {
            // A plain click keeps its old meaning -- Browse -- where that is
            // possible; against a remote server the chevron still opens the menu
            // for Library.
            if isServerLocal { browseForDisc() }
        }
        .menuStyle(.button)
        .buttonStyle(.borderless)
        .fixedSize()
        .disabled(!menuReachable)
        .help(browseHelp)
    }

    /// The Recent submenu: recently inserted images newest first, each
    /// reinserting through the same path as Browse. An entry whose file is
    /// gone is shown disabled so the user still sees what was there. When the
    /// list is empty the submenu holds the single greyed "No Recent Discs"
    /// line, matching the Library submenu, so nothing in this menu disables
    /// itself.
    @ViewBuilder
    private var recentMenu: some View {
        let discs = recentDiscs.discs
        let labels = RecentDiscsManager.menuLabels(for: discs)
        Menu("Recent") {
            if discs.isEmpty {
                Button("No Recent Discs") { }
                    .disabled(true)
            } else {
                ForEach(Array(zip(discs, labels)), id: \.0.id) { disc, label in
                    Button(label) {
                        insertDisc(url: URL(fileURLWithPath: disc.filepath))
                    }
                    .disabled(!FileManager.default.fileExists(atPath: disc.filepath))
                }
                Divider()
                Button("Clear Recent Discs") { recentDiscs.clear() }
            }
        }
    }

    /// The New Blank Disc submenu: one entry per shipped template, labelled by
    /// the server. Choosing one saves a copy to a path the user picks and
    /// inserts it. The labels come from the server (nothing hard-coded), so the
    /// submenu is disabled when the server offers none.
    @ViewBuilder
    private var newBlankDiscMenu: some View {
        let blanks = discClient.blankDiscs
        Menu("New Blank Disc") {
            ForEach(blanks, id: \.label) { disc in
                Button(disc.label) { newBlankDisc(disc) }
            }
        }
        .disabled(blanks.isEmpty)
    }

    /// The Library submenu: the server's floppy-disc library, usable items only,
    /// flat and sorted by title, each inserting by its bare id. Unusable items
    /// are hidden (the server has already decided); when nothing is usable the
    /// submenu holds the single greyed "No library discs for this machine" line,
    /// so the menu still opens and explains itself. It is not gated on a local
    /// server: the insert is by id, with no path crossing the connection.
    @ViewBuilder
    private var libraryMenu: some View {
        let groups = LibraryItemMenu.visibleGroups(from: discClient.libraryDiscs)
        Menu("Library") {
            if groups.isEmpty {
                Button("No library discs for this machine") { }
                    .disabled(true)
            } else {
                // The machine's own (preset) discs first, then a separator, then
                // the built-in ones; the separator is drawn only when both
                // groups are present.
                ForEach(groups.preset, id: \.id, content: libraryDiscButton)
                if groups.hasSeparator { Divider() }
                ForEach(groups.builtin, id: \.id, content: libraryDiscButton)
            }
        }
    }

    private func libraryDiscButton(_ disc: LibraryEntry) -> some View {
        Button(disc.title) { insertLibraryDisc(id: disc.id) }
            .help(disc.description)
    }

    private var browseHelp: String {
        if !isServerLocal {
            return "The server is on another host, so it cannot open a disc image from this one"
        }
        return isEmpty ? "Browse for disc image" : "Eject disc first"
    }

    private var ejectButton: some View {
        Button {
            ejectDisc()
        } label: {
            Image(systemName: "eject.fill")
                .font(.system(size: 14))
        }
        .buttonStyle(.bordered)
        .controlSize(.regular)
        .disabled(isEmpty || isEjecting || isProcessing)
        .help("Eject disc")
    }

    private var cancelEjectButton: some View {
        Button("Cancel") {
            cancelEject()
        }
        .buttonStyle(.bordered)
        .controlSize(.small)
        .disabled(isProcessing)
        .help("Stop ejecting and keep the disc in the drive")
    }

    private var forceEjectButton: some View {
        // Only offered once waiting has plainly not worked. Forcing takes the
        // disc out from under whatever the drive is doing, so it is never
        // something the machine decides by itself.
        Button("Force Eject") {
            forceEject()
        }
        .buttonStyle(.bordered)
        .controlSize(.small)
        .disabled(isProcessing)
        .help("Remove the disc now, without waiting for the drive to stop")
    }

    // MARK: - Actions

    private func browseForDisc() {
        // The picker filter comes from the server, so the first browse may
        // wait briefly on it (cached thereafter). Running on the main actor
        // keeps NSOpenPanel where AppKit needs it.
        Task { @MainActor in
            let panel = NSOpenPanel()
            panel.title = "Select Disc Image"
            panel.allowedContentTypes = await PresetManager.shared.discImageContentTypes(kind: "floppy")
            panel.allowsMultipleSelection = false
            panel.canChooseDirectories = false
            panel.directoryURL = DialogLocations.shared.startDirectory(for: .insertDisc)

            if panel.runModal() == .OK, let url = panel.url {
                DialogLocations.shared.remember(url, for: .insertDisc)
                insertDisc(url: url)
            }
        }
    }

    /// Make a blank disc from a shipped template: suggest the template's own
    /// file name in a save panel (keeping its extension), then copy and insert.
    /// Picking the path on this host is why the menu is gated on a local server.
    private func newBlankDisc(_ disc: Beebium_BlankDisc) {
        Task { @MainActor in
            let panel = NSSavePanel()
            panel.title = "New Blank Disc"
            panel.nameFieldStringValue = disc.filename
            // Only the template's own type, so the panel appends the template's
            // extension -- not the first of every floppy type, which turned a
            // .dsd template into a .ssd file the server then refused to insert.
            let templateExtension = (disc.filename as NSString).pathExtension
            if let type = UTType(filenameExtension: templateExtension) {
                panel.allowedContentTypes = [type]
            }
            panel.directoryURL = DialogLocations.shared.startDirectory(for: .newBlankDisc)

            guard panel.runModal() == .OK, let url = panel.url else { return }
            DialogLocations.shared.remember(url, for: .newBlankDisc)
            // Belt and braces: if the returned name still does not carry the
            // template's extension, add it rather than creating a wrong name.
            let destination = BlankDiscNaming.url(forChosen: url, templateFilename: disc.filename)
            createDisc(label: disc.label, destination: destination)
        }
    }

    /// Copy the template to `destination` and, on success, insert it -- which
    /// also records it in Recent. The save panel has already confirmed any
    /// replacement, so overwrite is passed true. A failure takes the row's
    /// usual marker and popover, the server's fragment completed into a
    /// sentence as the save and move alerts do.
    private func createDisc(label: String, destination: URL) {
        dropRefusal = nil
        driveError.clear()
        isProcessing = true
        Task {
            let result = await discClient.createDisc(
                label: label, destinationPath: destination.path, overwrite: true)
            await MainActor.run {
                switch result {
                case .success(let createdPath):
                    // Hand straight to the insert path; it manages isProcessing
                    // and records Recent on the server's success.
                    isProcessing = false
                    insertDisc(url: URL(fileURLWithPath: createdPath))
                case .failure(let error):
                    isProcessing = false
                    NSLog("[StorageModeView] Create disc failed: \(error.localizedDescription)")
                    driveError.showFailure(
                        error.kind.markerLabel ?? "Couldn't create disc",
                        detail: SaveClient.sentence(error.kind.sentenceLead,
                                                    detail: error.localizedDescription))
                }
            }
        }
    }

    private func insertDisc(url: URL) {
        guard isEmpty else {
            driveError.show("Eject disc first")
            return
        }

        // An insert is not a live drag, so any lingering hover refusal is stale;
        // drop it so it cannot mask this insert's own outcome (the Open dialog
        // path in particular never clears it otherwise).
        dropRefusal = nil
        driveError.clear()
        isProcessing = true
        Task {
            let result = await discClient.insertDisc(drive: Int(drive.drive), url: url)
            await MainActor.run {
                isProcessing = false
                switch result {
                case .success:
                    // Recorded on the server's success, not on the attempt, so
                    // the list only holds images that really went in.
                    recentDiscs.record(filepath: url.path)
                case .failure(let error):
                    NSLog("[StorageModeView] Insert failed: \(error.localizedDescription)")
                    // The inline marker is a short label chosen from the server's
                    // failure kind ("Cannot open", "Empty disc image", ...),
                    // falling back to "Insert failed" for an unclassified kind.
                    // The popover shows the server's verbatim message in full.
                    driveError.showFailure(error.kind.markerLabel ?? "Insert failed",
                                           detail: error.localizedDescription)
                }
            }
        }
    }

    /// Whether this drive's borrowed disc offers Save a Copy... and Restore
    /// Original: only a disc borrowed from the library whose item the server
    /// lists as writable. A file-backed disc and a read-only borrowed item show
    /// neither.
    private var showsBorrowedActions: Bool {
        BorrowedItemActions.showsSaveAndRestore(
            libraryID: drive.libraryID, in: discClient.libraryDiscs)
    }

    /// The borrowed disc's name, with its actions on a context menu. Save a
    /// Copy... writes the working copy, as it now stands, to a path the user
    /// picks, and so is gated on a local server; Restore Original discards the
    /// user's changes and needs no path, so it works against a remote server
    /// too. A read-only borrowed disc offers neither, so it gets no context
    /// menu at all -- never a second menu beside the name.
    @ViewBuilder
    private var borrowedDiscName: some View {
        let name = Text(drive.borrowedDiscTitle)
            .font(.subheadline)
            .fontWeight(.medium)
            .lineLimit(1)
        if showsBorrowedActions {
            name.contextMenu {
                Button("Save a Copy...") { saveDiscCopy() }
                    .disabled(!isServerLocal || isProcessing)
                Button("Restore Original") { confirmRestoreOriginal() }
                    .disabled(isProcessing)
            }
        } else {
            name
        }
    }

    /// Save the working copy, as it now stands, to a path the user picks. The
    /// drive keeps the working copy. The server adds the disc's extension to a
    /// bare name; the Save panel has confirmed any replacement, so overwrite.
    private func saveDiscCopy() {
        Task { @MainActor in
            let panel = NSSavePanel()
            panel.title = "Save a Copy"
            // The library id is a clean file-name stem; the server adds the
            // disc's own extension.
            panel.nameFieldStringValue = drive.libraryID
            panel.directoryURL = DialogLocations.shared.startDirectory(for: .saveDiscCopy)
            guard panel.runModal() == .OK, let url = panel.url else { return }
            DialogLocations.shared.remember(url, for: .saveDiscCopy)

            dropRefusal = nil
            driveError.clear()
            isProcessing = true
            let result = await discClient.saveDiscCopy(
                drive: Int(drive.drive), destinationPath: url.path, overwrite: true)
            isProcessing = false
            if case .failure(let error) = result {
                NSLog("[StorageModeView] Save a Copy failed: \(error.localizedDescription)")
                driveError.showFailure(error.kind.markerLabel ?? "Couldn't save copy",
                                       detail: error.localizedDescription)
            }
        }
    }

    /// Confirm, naming the disc, then discard the working copy and reinsert a
    /// fresh master. Destructive, so it always asks first.
    private func confirmRestoreOriginal() {
        let alert = NSAlert()
        alert.messageText = "Restore '\(drive.borrowedDiscTitle)' to its original contents?"
        alert.informativeText = "Your changes to it will be lost."
        alert.alertStyle = .warning
        alert.addButton(withTitle: "Restore")
        alert.addButton(withTitle: "Cancel")
        guard alert.runModal() == .alertFirstButtonReturn else { return }

        dropRefusal = nil
        driveError.clear()
        isProcessing = true
        Task {
            let result = await discClient.restoreOriginalDisc(drive: Int(drive.drive))
            await MainActor.run {
                isProcessing = false
                if case .failure(let error) = result {
                    NSLog("[StorageModeView] Restore Original failed: \(error.localizedDescription)")
                    driveError.showFailure(error.kind.markerLabel ?? "Couldn't restore disc",
                                           detail: error.localizedDescription)
                }
            }
        }
    }

    /// Insert a library disc by its bare id. Like Browse, it refuses when the
    /// drive is not empty and surfaces a server refusal inline. Unlike Browse,
    /// it is not recorded in Recent (Recent is for the user's own files) and it
    /// does not need a local server.
    private func insertLibraryDisc(id: String) {
        guard isEmpty else {
            driveError.show("Eject disc first")
            return
        }

        dropRefusal = nil
        driveError.clear()
        isProcessing = true
        Task {
            let result = await discClient.insertLibraryDisc(drive: Int(drive.drive), id: id)
            await MainActor.run {
                isProcessing = false
                switch result {
                case .success:
                    break  // Not recorded in Recent: a library disc is not the user's own file.
                case .failure(let error):
                    NSLog("[StorageModeView] Library insert failed: \(error.localizedDescription)")
                    driveError.showFailure(error.kind.markerLabel ?? "Insert failed",
                                           detail: error.localizedDescription)
                }
            }
        }
    }

    private func ejectDisc() {
        guard isLoaded else { return }

        driveError.clear()
        offerForceEjectAfterWriteFailure = false
        isProcessing = true
        Task {
            let result = await discClient.ejectDisc(drive: Int(drive.drive), immediate: false)
            await MainActor.run {
                isProcessing = false
                if case .failure(let error) = result {
                    NSLog("[StorageModeView] Eject failed: \(error.localizedDescription)")
                    driveError.showFailure(error.kind.markerLabel ?? "Eject failed",
                                           detail: error.localizedDescription)
                    // A write-back failure is the one refusal we offer Force Eject
                    // on up front: the disc is otherwise stuck until the file is
                    // restored.
                    if EjectForceOffer.shouldOfferAfterRefusal(kind: error.kind) {
                        offerForceEjectAfterWriteFailure = true
                    }
                }
            }
        }
    }

    private func forceEject() {
        driveError.clear()
        isProcessing = true
        Task {
            let result = await discClient.ejectDisc(drive: Int(drive.drive), immediate: true)
            await MainActor.run {
                isProcessing = false
                offerForceEjectAfterWriteFailure = false
                switch result {
                case .success(let writeFailure):
                    // The disc has left the drive. If its final changes could not
                    // be written they are now lost; the user has to be told, so
                    // show the server's sentence once (same inline presentation as
                    // a refusal, but with nothing to act on -- the disc is gone).
                    if !writeFailure.isEmpty {
                        driveError.showFailure("Changes not saved", detail: writeFailure)
                    }
                case .failure(let error):
                    NSLog("[StorageModeView] Force eject failed: \(error.localizedDescription)")
                    driveError.showFailure(error.kind.markerLabel ?? "Eject failed",
                                           detail: error.localizedDescription)
                }
            }
        }
    }

    private func cancelEject() {
        driveError.clear()
        isProcessing = true
        Task {
            let result = await discClient.cancelEject(drive: Int(drive.drive))
            await MainActor.run {
                isProcessing = false
                if case .failure(let error) = result {
                    NSLog("[StorageModeView] Cancel eject failed: \(error.localizedDescription)")
                    driveError.showFailure(error.kind.markerLabel ?? "Couldn't cancel eject",
                                           detail: error.localizedDescription)
                }
            }
        }
    }

    /// Start or stop the wait that decides when to offer Force Eject.
    private func trackEjectProgress() {
        ejectWaitTask?.cancel()
        ejectWaitTask = nil

        guard isEjecting else {
            ejectIsStalled = false
            return
        }

        ejectIsStalled = false
        ejectWaitTask = Task {
            try? await Task.sleep(nanoseconds: UInt64(Self.stalledEjectDelay * 1_000_000_000))
            guard !Task.isCancelled else { return }
            await MainActor.run { ejectIsStalled = true }
        }
    }

    /// How long an eject may be pending before the drive counts as busy. Long
    /// enough that an ordinary eject -- which waits 500ms for the motor --
    /// completes without ever showing the offer.
    private static let stalledEjectDelay: Double = 2.0
}

#if DEBUG
struct StorageModeView_Previews: PreviewProvider {
    static var previews: some View {
        StorageModeView(cassetteClient: CassetteClient(),
                        discClient: DiscClient(),
                        peripheralsClient: PeripheralsClient(),
                        indicatorClient: IndicatorClient(),
                        isServerLocal: true)
            .frame(width: 220, height: 300)
            .background(Color(nsColor: .windowBackgroundColor))
    }
}
#endif
