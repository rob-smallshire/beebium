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

/// A disc's address on its adapter: the (SCSI ID, logical unit) pair the schema
/// declares unique together, so the view can flag a clashing pair instantly.
private struct ScsiUnit: Hashable {
    let scsiId: Int
    let lun: Int
}

/// The "Hard discs" group of the Storage section: the SCSI hard discs attached
/// to the machine, as a projection over the draft's extension instances.
///
/// Each disc is a `scsi-hard-disc` extension in the draft; the adapter is an
/// `acorn-scsi` instance the user never manages directly here (adding the first
/// disc adds it, removing the last disc removes it). Every edit writes straight
/// through to `draft.extensions` via ScsiDiscEditor.
struct HardDiscsSectionView: View {
    @Binding var draft: MachineDraft
    let capability: HardDiscCapability
    var diagnostics: [PresetManager.PresetDiagnostic] = []

    /// The server's blank hard-disc templates, behind each row's New Blank Hard
    /// Disc submenu. Fetched once when the section appears (the configurator's
    /// server is this host's own executable, so the images it creates land on a
    /// shared filesystem); empty means the server ships none and no submenu is
    /// shown.
    @State private var blankHardDiscs: [BlankHardDisc] = []

    private var editor: ScsiDiscEditor { ScsiDiscEditor(capability: capability) }
    private var discs: [ScsiDiscEditor.Disc] { editor.discs(in: draft) }
    private var adapters: [ScsiDiscEditor.Adapter] { editor.adapters(in: draft) }

    /// The (SCSI ID, logical unit) pairs used by more than one disc, so rows can
    /// flag a clash instantly (ahead of the debounced server validation). The
    /// pair is what the schema declares unique on the adapter, so two discs may
    /// share a SCSI ID as long as their logical units differ.
    private var duplicatePairs: Set<ScsiUnit> {
        var counts: [ScsiUnit: Int] = [:]
        for disc in discs { counts[ScsiUnit(scsiId: disc.scsiId, lun: disc.lun), default: 0] += 1 }
        return Set(counts.filter { $0.value > 1 }.keys)
    }

    /// The most discs the user may add (the disc point's occupancy per adapter;
    /// unbounded points cap at the 8 SCSI IDs).
    private var maxDiscs: Int { capability.maxDiscsPerAdapter ?? 8 }

    /// Add disc: a plain button with one (or no) adapter, a menu asking which
    /// adapter when there are several.
    @ViewBuilder
    private var addControl: some View {
        let full = discs.count >= maxDiscs
        if adapters.count > 1 {
            Menu {
                ForEach(adapters) { adapter in
                    Button("On \(adapter.id)") {
                        draft = editor.draft(addingDiscTo: draft, adapterId: adapter.id)
                    }
                }
            } label: {
                Label("Add disc", systemImage: "plus")
            }
            .menuStyle(.borderlessButton)
            .fixedSize()
            .disabled(full)
        } else {
            Button {
                draft = editor.draft(addingDiscTo: draft)
            } label: {
                Label("Add disc", systemImage: "plus")
            }
            .buttonStyle(.borderless)
            .disabled(full)
            .help(full ? "This machine holds at most \(maxDiscs) hard discs"
                       : "Attach a SCSI hard disc")
        }
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack {
                Text("Hard discs")
                    .font(.headline)
                Spacer()
                addControl
            }

            if discs.isEmpty {
                Text("No hard discs. Add one to attach a SCSI drive.")
                    .font(.caption)
                    .foregroundColor(.secondary)
            } else {
                ForEach(discs) { disc in
                    HardDiscRowView(
                        disc: disc,
                        duplicateUnit: duplicatePairs.contains(ScsiUnit(scsiId: disc.scsiId, lun: disc.lun)),
                        adapters: adapters.count > 1 ? adapters : [],
                        blankHardDiscs: blankHardDiscs,
                        diagnostics: diagnostics.forExtension(index: disc.instanceIndex),
                        setScsiId: { draft = editor.draft(settingScsiId: $0, forDiscAt: disc.instanceIndex, in: draft) },
                        setLun: { draft = editor.draft(settingLun: $0, forDiscAt: disc.instanceIndex, in: draft) },
                        setImage: { draft = editor.draft(settingImage: $0, forDiscAt: disc.instanceIndex, in: draft) },
                        setAdapterId: { draft = editor.draft(settingAdapterId: $0, forDiscAt: disc.instanceIndex, in: draft) },
                        remove: { draft = editor.draft(removingDiscAt: disc.instanceIndex, from: draft) })
                    if disc.id != discs.last?.id {
                        Divider()
                    }
                }
            }
        }
        .task {
            if blankHardDiscs.isEmpty {
                blankHardDiscs = await PresetManager.shared.blankHardDiscTemplates()
            }
        }
    }
}

/// One hard-disc row, with its own transient drop state. Accepts a dropped image
/// file through the shared DiscImageDropDelegate (the same handler the floppy
/// rows use); what the file is gets judged downstream by the server.
private struct HardDiscRowView: View {
    let disc: ScsiDiscEditor.Disc
    let duplicateUnit: Bool
    /// The adapters to choose from; empty when there is only one (no picker).
    let adapters: [ScsiDiscEditor.Adapter]
    /// The server's blank hard-disc templates; empty means no New Blank Hard
    /// Disc submenu.
    let blankHardDiscs: [BlankHardDisc]
    let diagnostics: [PresetManager.PresetDiagnostic]
    let setScsiId: (Int) -> Void
    let setLun: (Int) -> Void
    let setImage: (String?) -> Void
    let setAdapterId: (String?) -> Void
    let remove: () -> Void

    @State private var isDropTargeted = false
    @State private var dropRefusal: DiscDropRefusal?
    @StateObject private var dropError = TransientMessage()

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            HStack(spacing: 8) {
                Text("SCSI ID")
                    .font(.subheadline)
                    .foregroundColor(.secondary)
                Picker("", selection: Binding(get: { disc.scsiId }, set: setScsiId)) {
                    ForEach(0..<8, id: \.self) { Text("\($0)").tag($0) }
                }
                .labelsHidden()
                .frame(width: 60)

                Text("Logical unit")
                    .font(.subheadline)
                    .foregroundColor(.secondary)
                Picker("", selection: Binding(get: { disc.lun }, set: setLun)) {
                    ForEach(0..<8, id: \.self) { Text("\($0)").tag($0) }
                }
                .labelsHidden()
                .frame(width: 60)
                .help("The drive number ADFS gives this disc: it reaches units 0-3 of SCSI ID 0 as its drives 0-3 (as in *MOUNT 1)")

                if duplicateUnit {
                    Image(systemName: "exclamationmark.triangle.fill")
                        .foregroundColor(.orange)
                        .help("Another disc uses SCSI ID \(disc.scsiId), logical unit \(disc.lun)")
                }

                if !adapters.isEmpty {
                    Text("on")
                        .font(.caption)
                        .foregroundColor(.secondary)
                    Picker("", selection: Binding(
                        get: { disc.adapterId ?? "" },
                        set: { setAdapterId($0.isEmpty ? nil : $0) }
                    )) {
                        Text("Last adapter").tag("")
                        ForEach(adapters) { adapter in
                            Text(adapter.id).tag(adapter.id)
                        }
                    }
                    .labelsHidden()
                    .frame(maxWidth: 160)
                }

                Spacer()

                Button(action: remove) {
                    Image(systemName: "trash")
                }
                .buttonStyle(.borderless)
                .help("Remove this hard disc")
            }

            HStack(spacing: 8) {
                imageLabel
                    .frame(maxWidth: .infinity, alignment: .leading)
                imageMenu
                if disc.image != nil {
                    Button("Clear") { setImage(nil) }
                        .controlSize(.small)
                }
            }

            DiagnosticLabels(diagnostics: diagnostics, font: .caption)

            if dropRefusal != nil || dropError.kind != nil {
                DriveStatusLine(refusalMessage: dropRefusal?.message, message: dropError)
            }
        }
        .padding(.vertical, 4)
        .background(isDropTargeted ? Color.accentColor.opacity(0.1) : Color.clear)
        .contentShape(Rectangle())
        .onDrop(of: [.fileURL], delegate: DiscImageDropDelegate(
            isSlotEmpty: disc.image == nil,
            occupiedReason: "Clear disc first",
            isTargeted: $isDropTargeted,
            refusal: $dropRefusal,
            accept: { url in setImage(url.path) },
            report: { message in dropError.show(message) }))
        .onChange(of: isDropTargeted) { targeted in
            if targeted { dropError.clear() }
        }
    }

    @ViewBuilder
    private var imageLabel: some View {
        if let name = disc.displayName {
            VStack(alignment: .leading, spacing: 1) {
                Text(name)
                    .font(.subheadline)
                    .lineLimit(1)
                    .truncationMode(.middle)
                    .help(disc.image ?? "")
                if disc.isBundledMaster {
                    Text("A per-machine working copy is used")
                        .font(.caption2)
                        .foregroundColor(.secondary)
                }
            }
        } else {
            Text("Empty - Drop a disc image here")
                .font(.subheadline)
                .foregroundColor(.secondary)
        }
    }

    /// The image control: a Browse menu with "Browse…" (a file picker) and,
    /// when the server ships templates, a "New Blank Hard Disc" submenu that
    /// creates one and takes its path. A preset may still ship a disc by bare
    /// name (resolved inside its archive), but there is no catalogue of bundled
    /// masters to pick from here.
    private var imageMenu: some View {
        Menu {
            Button("Browse…") { browseForImage() }
            if BlankHardDiscMenu.showsNewBlankSubmenu(templates: blankHardDiscs) {
                Menu("New Blank Hard Disc") {
                    ForEach(blankHardDiscs) { template in
                        Button(template.label) { newBlankHardDisc(template) }
                    }
                }
            }
        } label: {
            Text(disc.image == nil ? "Choose…" : "Change…")
        }
        .menuStyle(.borderlessButton)
        .fixedSize()
    }

    /// Create a blank hard disc from a shipped template: a save panel restricted
    /// to `.dat` proposing the template's label, then the server writes the image
    /// and its `.dsc` beside it and the row takes the path. Create and choose are
    /// distinct steps; the row shows the result as a browsed path (section
    /// 9.3.1). Picking the path on this host is why this rests on a local server.
    private func newBlankHardDisc(_ template: BlankHardDisc) {
        Task { @MainActor in
            let panel = NSSavePanel()
            panel.title = "New Blank Hard Disc"
            panel.nameFieldStringValue = template.label
            if let type = UTType(filenameExtension: HardDiscImageNaming.datExtension) {
                panel.allowedContentTypes = [type]
            }
            panel.directoryURL = DialogLocations.shared.startDirectory(for: .newBlankHardDisc)

            guard panel.runModal() == .OK, let url = panel.url else { return }
            DialogLocations.shared.remember(url, for: .newBlankHardDisc)
            // Belt and braces: the server demands .dat, so ensure it even if the
            // returned name lost or changed the extension.
            let destination = HardDiscImageNaming.url(forChosen: url)

            dropRefusal = nil
            dropError.clear()
            // The save panel has confirmed any replacement, so overwrite.
            let result = await PresetManager.shared.createHardDisc(
                label: template.label, destinationPath: destination.path, overwrite: true)
            switch result {
            case .success(let createdPath):
                setImage(createdPath)
            case .failure(let error):
                // Our own sentence leads; the server's words complete it, as the
                // floppy and tape creation paths do.
                dropError.showFailure(
                    error.kind.markerLabel ?? "Couldn't create disc",
                    detail: SaveClient.sentence(error.kind.sentenceLead, detail: error.serverMessage))
            }
        }
    }

    /// Browse for a hard-disc image file. Stored as an absolute path (the preset
    /// takes an absolute image path as-is); a bundled master is a bare name set
    /// from the menu above.
    private func browseForImage() {
        // The picker filter comes from the server (hard-disc formats), so the
        // first browse may wait briefly on it (cached thereafter). Running on the
        // main actor keeps NSOpenPanel where AppKit needs it.
        Task { @MainActor in
            let panel = NSOpenPanel()
            panel.title = "Select Hard Disc Image"
            panel.allowedContentTypes =
                await PresetManager.shared.discImageContentTypes(kind: "hard-disc")
            panel.allowsMultipleSelection = false
            panel.canChooseDirectories = false
            panel.directoryURL = DialogLocations.shared.startDirectory(for: .chooseHardDisc)
            guard panel.runModal() == .OK, let url = panel.url else { return }
            DialogLocations.shared.remember(url, for: .chooseHardDisc)
            setImage(url.path)
        }
    }
}
