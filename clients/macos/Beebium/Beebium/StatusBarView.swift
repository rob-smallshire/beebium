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

/// Status bar displayed at the bottom of the main window
struct StatusBarView: View {
    @ObservedObject var systemClient: SystemClient
    @ObservedObject var indicatorClient: IndicatorClient
    @ObservedObject var keyboardClient: KeyboardClient
    @ObservedObject var keyboardMappingManager: KeyboardMappingManager
    @ObservedObject var machineManager: MachineManager
    var connectionTarget: ConnectionTarget
    var onToggleUnlink: (() -> Void)?

    var body: some View {
        HStack(spacing: 12) {
            // Indicators on left, every one the server reports, in server order
            if indicatorClient.isLoaded {
                ForEach(indicatorClient.orderedNames, id: \.self) { name in
                    if let meta = indicatorClient.metadata[name] {
                        IndicatorView(
                            value: indicatorClient.values[name] ?? 0,
                            label: meta.label,
                            color: meta.color,
                            relatedKey: meta.relatedKey,
                            onTap: meta.relatedKey != nil ? { handleIndicatorTap(name: name, keyName: meta.relatedKey) } : nil
                        )
                    }
                }
            }

            Spacer()

            // Lifetime link toggle (only for cores launched by this app)
            if machineManager.isLifetimeLinked(address: connectionTarget.address) {
                let unlinkRequested = machineManager.isUnlinkRequested(address: connectionTarget.address)
                Button(action: { onToggleUnlink?() }) {
                    if unlinkRequested {
                        Image("BrokenLink")
                            .font(.system(size: 10))
                    } else {
                        Image(systemName: "link")
                            .font(.system(size: 10))
                    }
                }
                .buttonStyle(.plain)
                .foregroundColor(.secondary)
                .help(unlinkRequested
                    ? "Unlinked: the machine will keep running when this window closes. Click to re-link."
                    : "Linked: closing this window will shut down the machine. Click to unlink.")
            }

            // Keyboard mapping name
            if let mappingName = keyboardMappingManager.activeMapping?.name {
                HStack(spacing: 3) {
                    Image(systemName: "keyboard")
                        .font(.system(size: 10))
                    Text(mappingName)
                        .font(.system(size: 11, design: .default))
                }
                .foregroundColor(.secondary)
            }

            // A notice when the connected server is a different version than
            // this app (#390). A notice, never a dialog: the connection
            // proceeds; nothing here asks to acknowledge it.
            if let notice = systemClient.serverVersionNotice {
                HStack(spacing: 3) {
                    Image(systemName: "exclamationmark.triangle.fill")
                        .font(.system(size: 10))
                        .foregroundColor(.yellow)
                    Text(notice)
                        .font(.system(size: 11))
                        .foregroundColor(.secondary)
                }
                .help(notice)
            }

            // Machine name on right, with the server's version and build
            // identity on hover -- where the machine's information appears (#334).
            if systemClient.isLoaded {
                Text(systemClient.machineDisplayName)
                    .font(.system(size: 12))
                    .foregroundColor(.secondary)
                    .help(systemClient.serverVersionAndBuild ?? systemClient.machineDisplayName)
            }
        }
        .frame(height: 22)
        .padding(.horizontal, 8)
        .background(.bar)
    }

    private func handleIndicatorTap(name: String, keyName: String?) {
        guard let keyName = keyName else { return }

        // Special case: Caps Lock with sync enabled
        if name == "caps-lock-led" && keyboardMappingManager.isCapsLockSyncEnabled {
            NSSound.beep()
            return
        }

        keyboardClient.tapKeyByName(keyName)
    }
}

#if DEBUG
struct StatusBarView_Previews: PreviewProvider {
    static var previews: some View {
        StatusBarView(
            systemClient: SystemClient(),
            indicatorClient: IndicatorClient(),
            keyboardClient: KeyboardClient(),
            keyboardMappingManager: KeyboardMappingManager(),
            machineManager: MachineManager.shared,
            connectionTarget: .localhost
        )
        .frame(width: 600)
    }
}
#endif
