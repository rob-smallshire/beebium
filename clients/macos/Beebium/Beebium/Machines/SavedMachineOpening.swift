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

import Foundation
import AppKit

/// Opening a saved machine, from wherever the request comes -- File > Open...,
/// a double-clicked .beebium-machine package, or the Welcome window's Machines
/// page. It reads the machine with describe-machine, decides via OpenMachinePlan
/// whether this app is already running it (bring its window forward, or open one
/// if that was closed) or it must be launched, and on launch opens a window on
/// the new server and records the machine in recents.
///
/// `openMainWindow` is the one piece the caller supplies: opening a window needs
/// SwiftUI's openWindow, which only a scene or view holds. Everything else is
/// the same wherever the request originates.
enum SavedMachineOpening {

    @MainActor
    static func open(openedURL: URL,
                     closeWelcomeWindows: Bool = false,
                     openMainWindow: @escaping () -> Void) async {
        let machineDirpath = MachinePackage.machineDirectory(forOpenedPath: openedURL)

        guard let description = await PresetManager.shared.describeMachine(path: machineDirpath.path) else {
            presentError("Beebium could not read a saved machine at \"\(machineDirpath.lastPathComponent)\".")
            return
        }

        switch OpenMachinePlan.plan(for: description,
                                    appLaunchedPids: MachineManager.shared.launchedProcessIdentifiers) {
        case .bringForward(let pid):
            guard let machine = MachineManager.shared.machine(forProcessIdentifier: pid) else {
                presentInUse(description, pid: pid)
                return
            }
            bringForward(machine, openMainWindow: openMainWindow)
            if closeWelcomeWindows { WelcomeWindow.closeAutoOpened() }
        case .reportInUse(let pid):
            presentInUse(description, pid: pid)
        case .launch:
            await launch(description: description, machineDirpath: machineDirpath,
                         closeWelcomeWindows: closeWelcomeWindows, openMainWindow: openMainWindow)
        }
    }

    /// Show a machine this app is running: bring its window forward, or open one
    /// when there is none -- its window was closed and the machine left running.
    @MainActor
    static func bringForward(_ machine: ManagedMachine, openMainWindow: () -> Void) {
        // The connection registry knows only connected windows; one that is still
        // connecting, or reconnecting, is found by the window itself.
        if ConnectionRegistry.shared.activateWindow(for: machine.target)
            || WindowCloseCoordinator.activateWindow(showing: machine.target) {
            return
        }
        let state = ConnectWindowState.shared
        state.pendingTarget = machine.target
        // Already running, or paused by its user: either way not ours to run.
        state.pendingNeedsRun = false
        state.pendingProvenanceUUID = machine.provenanceUUID
        openMainWindow()
    }

    @MainActor
    private static func launch(description: MachineDescription,
                               machineDirpath: URL,
                               closeWelcomeWindows: Bool,
                               openMainWindow: @escaping () -> Void) async {
        let result = await PresetManager.shared.launchMachine(
            machineDirpath: machineDirpath.path, model: description.model)
        switch result {
        case .success(let core):
            MachineManager.shared.register(process: core.process, port: core.port,
                                           provenanceUUID: core.provenanceUUID)
            let state = ConnectWindowState.shared
            state.pendingTarget = ConnectionTarget(host: "127.0.0.1", port: core.port)
            state.pendingNeedsRun = true
            state.pendingProvenanceUUID = core.provenanceUUID
            openMainWindow()
            // openMainWindow() creates the machine window synchronously, so the
            // empty Welcome can be closed right after (deferred one turn) and
            // never outlives the machine it was replaced by.
            if closeWelcomeWindows { WelcomeWindow.closeAutoOpened() }
            MachineRecents().remember(machineDirpath: machineDirpath)
        case .failure(let error):
            presentError("Beebium could not open \"\(description.name)\": \(error.localizedDescription)")
        }
    }

    @MainActor
    private static func presentInUse(_ description: MachineDescription, pid: Int) {
        presentError("\"\(description.name)\" is already open in another process (pid \(pid)).")
    }

    @MainActor
    private static func presentError(_ message: String) {
        let alert = NSAlert()
        alert.messageText = "Couldn't Open Machine"
        alert.informativeText = message
        alert.alertStyle = .warning
        alert.addButton(withTitle: "OK")
        alert.runModal()
    }
}
