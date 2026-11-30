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

/// One attachment point rendered as a tree node, shared by the Peripherals and
/// Processor sections: the point is the node, the extension instances on it are
/// its children, and a child that itself provides points (e.g. a SCSI host
/// adapter providing the SCSI bus) shows those as further child nodes -- this
/// view recursing on itself.
///
/// Every point is the same shape, whatever its occupancy. A single-occupancy
/// point (the user port, the Tube) is a node with at most one child: Add fills
/// the empty node, and the child carries Change (swap for another extension) and
/// Remove. A multi-occupancy point (the SCSI bus) is the same node with Add
/// available while there is room and each child removable. Being a concrete View
/// struct, the recursion for nested provided points needs no type erasure
/// (unlike a recursive @ViewBuilder function, which crashes the Release
/// optimiser).
struct AttachmentPointGroup: View {
    @Binding var draft: MachineDraft
    let schema: ExtensionsSchemaSection
    /// The sideways schema, so a cartridge instance can name and link to the
    /// banks it provides in the Memory section. nil where there are none.
    var sidewaysSchema: SidewaysSchemaSection? = nil
    let point: AttachmentPoint
    var diagnostics: [PresetManager.PresetDiagnostic] = []
    var serialPorts: [String] = []
    /// The provider instance this point hangs beneath, when it is a point an
    /// extension provides (e.g. the SCSI bus under one of several SCSI adapters).
    /// nil for a model-built point. Scopes the children, occupancy and Add to the
    /// discs that belong to this provider, so two same-kind adapters no longer
    /// share one pool.
    var providerInstance: ExtensionInstanceModel.Instance? = nil
    /// Whether this group also shows the point's orphans -- children whose
    /// `provider_of` parameter names a provider that is gone (spec 12.3). Set on
    /// the point's last provider's group, so the orphans appear once, with the
    /// resolver's diagnostic beside each and Remove available, rather than hidden.
    var showsOrphans: Bool = false

    /// The Configurator's shared focus owner: Add/Change/Remove commit and release
    /// a focused parameter field before they act. The instance parameter forms and
    /// nested points reach it from the environment.
    @Environment(\.fieldEditCoordinator) private var fieldEditCoordinator

    /// Cross-section navigation: a cartridge's "banks in Memory" affordance sends
    /// the user to the Memory section and highlights the bank row.
    @EnvironmentObject private var navigator: ConfigNavigator

    /// Whether the Add / Change chooser popover is open.
    @State private var showingAdd = false
    @State private var showingChange = false

    private var model: ExtensionInstanceModel { ExtensionInstanceModel(schema: schema) }
    private var instances: [ExtensionInstanceModel.Instance] {
        model.instances(onPoint: point.id, under: providerInstance, in: draft)
    }
    private var isSingleOccupancy: Bool {
        model.occupancy(onPoint: point.id, under: providerInstance, in: draft).max == 1
    }
    private var addable: [String] {
        model.addableExtensions(onPoint: point.id, under: providerInstance, in: draft)
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            header
            if let description = point.description, !description.isEmpty {
                Text(description)
                    .font(.caption)
                    .foregroundColor(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
            // The point's children: each attached instance, indented beneath the
            // node so the whole point reads as a tree.
            if instances.isEmpty {
                Text("Nothing attached.")
                    .font(.caption)
                    .foregroundColor(.secondary)
                    .padding(.leading, Self.childIndent)
            } else {
                ForEach(instances) { instance in
                    instanceNode(instance)
                        .padding(.leading, Self.childIndent)
                }
            }
            if showsOrphans {
                orphanSection
            }
        }
    }

    /// The point's orphans -- children naming a provider that is gone -- shown
    /// as an "Unattached" group beneath the point. Each is a full instance node,
    /// so the resolver's diagnostic appears beside it and Remove is available;
    /// the draft is not changed, so the orphan is neither re-aimed nor hidden.
    @ViewBuilder
    private var orphanSection: some View {
        let orphans = model.orphanInstances(onPoint: point.id, in: draft)
        if !orphans.isEmpty {
            VStack(alignment: .leading, spacing: 6) {
                Text("Unattached")
                    .font(.caption).fontWeight(.semibold)
                    .foregroundColor(.secondary)
                Text("Attached to hardware that is no longer present.")
                    .font(.caption2)
                    .foregroundColor(.secondary)
                ForEach(orphans) { instance in
                    instanceNode(instance)
                }
            }
            .padding(.leading, Self.childIndent)
            .padding(.top, 4)
        }
    }

    /// Indentation of a node's children, giving the tree its stepped shape.
    private static let childIndent: CGFloat = 14

    // MARK: - Header (the point node)

    private var header: some View {
        HStack {
            Text(point.displayName ?? point.id)
                .font(.headline)
            Text(occupancyLabel)
                .font(.caption)
                .foregroundColor(.secondary)
            Spacer()
            if !addable.isEmpty {
                addButton
            }
        }
    }

    private var occupancyLabel: String {
        let occ = model.occupancy(onPoint: point.id, under: providerInstance, in: draft)
        if let max = occ.max { return "\(occ.count) of \(max)" }
        return "\(occ.count)"
    }

    /// Add opens the chooser so the user can read about each candidate before
    /// attaching it, rather than picking blind from a menu of names.
    private var addButton: some View {
        Button {
            fieldEditCoordinator?.commitActiveEdit()
            showingAdd = true
        } label: {
            Label("Add", systemImage: "plus")
        }
        .buttonStyle(.borderless)
        .popover(isPresented: $showingAdd, arrowEdge: .bottom) {
            AttachmentChooserView(
                title: "Add to \(point.displayName ?? point.id)",
                candidates: AttachmentChooser.candidates(names: addable, schema: schema),
                commitTitle: "Add",
                onCommit: { name in
                    fieldEditCoordinator?.commitActiveEdit()
                    draft = model.draft(adding: name, onPoint: point.id, under: providerInstance, to: draft)
                    showingAdd = false
                },
                onCancel: { showingAdd = false })
        }
    }

    // MARK: - Instance node (a child of the point)

    private func instanceNode(_ instance: ExtensionInstanceModel.Instance) -> some View {
        let description = schema.description(forExtension: instance.name)
        return VStack(alignment: .leading, spacing: 6) {
            HStack(alignment: .firstTextBaseline) {
                // The extension names itself: its friendly name as the title, its
                // identifier as a quieter subheading beneath.
                VStack(alignment: .leading, spacing: 1) {
                    Text(schema.displayName(forExtension: instance.name))
                        .font(.subheadline).fontWeight(.medium)
                    Text(instance.name)
                        .font(.caption2)
                        .foregroundColor(.secondary)
                }
                Spacer()
                // On a single-occupancy point, Change swaps the one instance for
                // another extension the point hosts (a tree replace).
                if isSingleOccupancy, !changeAlternatives(for: instance).isEmpty {
                    changeButton(instance)
                }
                Button {
                    fieldEditCoordinator?.commitActiveEdit()
                    draft = model.draft(removingInstanceAt: instance.index, from: draft)
                } label: {
                    Image(systemName: "trash")
                }
                .buttonStyle(.borderless)
                .help("Remove \(schema.displayName(forExtension: instance.name))")
            }
            if !description.isEmpty {
                Text(description)
                    .font(.caption)
                    .foregroundColor(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
            instanceDetail(instance)
        }
        .padding(8)
        .background(Color(NSColor.textBackgroundColor).opacity(0.5))
        .cornerRadius(6)
    }

    /// The extensions a single-occupancy instance could be swapped for.
    private func changeAlternatives(for instance: ExtensionInstanceModel.Instance) -> [String] {
        point.extensions.filter { $0 != instance.name }
    }

    /// Change opens the same chooser, offering the extensions this single-occupancy
    /// point could swap the instance for (the current one excepted).
    private func changeButton(_ instance: ExtensionInstanceModel.Instance) -> some View {
        Button("Change") {
            fieldEditCoordinator?.commitActiveEdit()
            showingChange = true
        }
        .buttonStyle(.borderless)
        .popover(isPresented: $showingChange, arrowEdge: .bottom) {
            AttachmentChooserView(
                title: "Change \(point.displayName ?? point.id)",
                candidates: AttachmentChooser.candidates(
                    names: changeAlternatives(for: instance), schema: schema),
                commitTitle: "Change",
                onCommit: { name in
                    fieldEditCoordinator?.commitActiveEdit()
                    draft = model.draft(settingSoleInstance: name, onPoint: point.id, in: draft)
                    showingChange = false
                },
                onCancel: { showingChange = false })
        }
    }

    // MARK: - Instance detail (form + nested provided points)

    private func instanceDetail(_ instance: ExtensionInstanceModel.Instance) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            ExtensionParameterForm(
                manifest: schema.manifest(forExtension: instance.name),
                config: config(forInstanceAt: instance.index),
                diagnostics: diagnostics.forExtension(index: instance.index),
                bundledImages: schema.bundledImages ?? [:],
                bundledKindNames: schema.bundledKindNames,
                serialPortSuggestions: serialPorts,
                setValue: { key, value in setConfig(key, value, forInstanceAt: instance.index) })
                .padding(.leading, 8)
            // A ROM cartridge carries no image parameters: its ROM images are
            // loaded in the Memory section. Its view names the banks it provides
            // and links to each one's row there, so there is one loader.
            providedBanksSection(instance)
            // Points this instance provides (e.g. the SCSI bus) nest beneath it
            // as further child nodes.
            ForEach(model.pointsProvided(by: instance)) { provided in
                AttachmentPointGroup(
                    draft: $draft, schema: schema, sidewaysSchema: sidewaysSchema,
                    point: provided, diagnostics: diagnostics, serialPorts: serialPorts,
                    providerInstance: instance,
                    showsOrphans: model.isLastProvider(instance, ofPoint: provided.id, in: draft))
            }
        }
    }

    /// For a cartridge instance (one whose manifest provides sideways sockets),
    /// the banks it provides, each a link that reveals and highlights that bank's
    /// row in the Memory section. Nothing for an extension that provides none.
    @ViewBuilder
    private func providedBanksSection(_ instance: ExtensionInstanceModel.Instance) -> some View {
        if schema.providesSideways(forExtension: instance.name) != nil,
           let sidewaysSchema = sidewaysSchema {
            let sockets = CartridgeSockets(extensionsSchema: schema)
                .providedSockets(atPoint: point.id, in: sidewaysSchema)
            if !sockets.isEmpty {
                VStack(alignment: .leading, spacing: 4) {
                    Text("ROM images are loaded in the Memory section:")
                        .font(.caption)
                        .foregroundColor(.secondary)
                    ForEach(Array(sockets.enumerated()), id: \.element.id) { index, socket in
                        Button {
                            fieldEditCoordinator?.commitActiveEdit()
                            navigator.goToMemory(socketID: socket.id)
                        } label: {
                            Label(bankLinkText(socket, bankIndex: index,
                                               ofBanks: sockets.count),
                                  systemImage: "arrow.right.circle")
                        }
                        .buttonStyle(.link)
                        .help("Load this bank's ROM in the Memory section")
                    }
                }
                .padding(.leading, 8)
            }
        }
    }

    /// The text of a provided-bank link. A cartridge's banks share one label now
    /// (both "Rear cartridge"), so when it provides more than one, number them --
    /// "Bank 0 in the Memory section", "Bank 1 ..." -- so the links read
    /// differently (the surrounding section already names the cartridge). A lone
    /// bank keeps its label, which is unambiguous.
    private func bankLinkText(_ socket: SidewaysSocketSchema,
                              bankIndex: Int, ofBanks count: Int) -> String {
        count > 1
            ? "Bank \(bankIndex) in the Memory section"
            : "\(socket.label) in the Memory section"
    }

    // MARK: - Config read/write

    private func config(forInstanceAt index: Int) -> [String: JSONValue] {
        guard let extensions = draft.extensions, extensions.indices.contains(index) else { return [:] }
        return extensions[index].config ?? [:]
    }

    private func setConfig(_ key: String, _ value: JSONValue?, forInstanceAt index: Int) {
        guard var extensions = draft.extensions, extensions.indices.contains(index) else { return }
        var config = extensions[index].config ?? [:]
        if let value = value {
            config[key] = value
        } else {
            config.removeValue(forKey: key)
        }
        extensions[index].config = config.isEmpty ? nil : config
        draft.extensions = extensions
    }
}
