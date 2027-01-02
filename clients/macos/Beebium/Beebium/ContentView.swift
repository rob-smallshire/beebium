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

import AppKit
import Combine
import SwiftUI

/// Identity of the Welcome window, shared so an opened URL can find and close
/// the empty Welcome that SwiftUI auto-opens (see BeebiumApp.handleOpenedURL and
/// SavedMachineOpening).
enum WelcomeWindow {
    static let title = "Welcome to Beebium"

    /// Close the empty Welcome window SwiftUI auto-opens at launch (and any
    /// other unconnected Welcome window), now that a machine window has taken
    /// its place. Deferred one runloop turn so the machine window -- opened
    /// synchronously just before -- already exists; windows are matched by
    /// title. Used by both a beebium:// connect launch and a saved machine
    /// opened from Finder, so neither leaves a Welcome behind.
    @MainActor
    static func closeAutoOpened() {
        DispatchQueue.main.async {
            for window in NSApplication.shared.windows where window.title == title {
                window.close()
            }
        }
    }
}

/// A main-group window's fixed role, decided once when the window is created: a
/// machine window (a connection target was pending) or the Welcome window.
enum MainWindowKind: Equatable {
    case welcome
    case machine(target: ConnectionTarget, needsRun: Bool,
                 provenanceUUID: String?, showSidebar: Bool?)

    /// Whether this is a machine window, for the branches that only care which
    /// of the two it is.
    var isMachine: Bool {
        if case .machine = self { return true }
        return false
    }
}

/// Latches a main window's kind exactly once, the moment the window is created,
/// by consuming any pending connection target from `ConnectWindowState`.
///
/// Held as a `@StateObject`, whose initialiser SwiftUI evaluates once per window
/// and never on a re-init, so the pending target is consumed by the one new
/// window it was set for -- never twice, and never by an existing window that
/// merely re-rendered. Deciding the kind here, before the first render, is what
/// lets a machine window's first render already be `ContentView`; see
/// `MainWindowRouter`.
@MainActor
final class MainWindowRole: ObservableObject {
    let kind: MainWindowKind

    init() {
        let (target, needsRun, provenanceUUID, showSidebar) =
            ConnectWindowState.shared.consumePendingTarget()
        if let target {
            kind = .machine(target: target, needsRun: needsRun,
                            provenanceUUID: provenanceUUID, showSidebar: showSidebar)
        } else {
            kind = .welcome
        }
    }
}

/// Routes the main WindowGroup to either welcome or emulator content based on whether
/// a connection target was pending when the window was created. This eliminates the need
/// for a separate Welcome Window scene and avoids the ghost Window menu entry caused by
/// SwiftUI's unconditional window creation on launch.
///
/// The welcome-vs-machine decision is made when the window's view is *created*
/// (a `@StateObject` that consumes the pending target in its initialiser), not
/// in `.onAppear`. Setting it in `.onAppear` meant every new window first
/// rendered `WelcomeWindowContent`, whose `WindowAccessor` then raced
/// `WelcomeWindowRegistry`: a window bound for a machine could lose that race to
/// the real Welcome, be ordered out and closed before its target was ever read.
/// That was the lost first preset click and the failed first Connect (#310 and
/// #309). A machine window now never renders the Welcome content at all, so it
/// never registers as a Welcome and never loses that race.
struct MainWindowRouter: View {
    @ObservedObject var keyboardMappingManager: KeyboardMappingManager
    @StateObject private var role = MainWindowRole()
    @State private var currentWindow: NSWindow?
    @Environment(\.openWindow) private var openWindow

    var body: some View {
        Group {
            switch role.kind {
            case .machine(let target, let needsRun, let provenanceUUID, let showSidebar):
                ContentView(
                    initialTarget: target,
                    initialNeedsRun: needsRun,
                    initialProvenanceUUID: provenanceUUID,
                    initialShowSidebar: showSidebar,
                    keyboardMappingManager: keyboardMappingManager
                )
            case .welcome:
                WelcomeWindowContent(onDismiss: { currentWindow?.close() })
                    .background(WindowAccessor(window: $currentWindow, configure: { window in
                        window.titlebarAppearsTransparent = true
                        window.titleVisibility = .hidden
                        window.title = WelcomeWindow.title
                        // A main window never usefully restores -- a machine
                        // window's target is transient (it would come back as a
                        // stray Welcome), and the Welcome screen is cheap to
                        // recreate. Opting out of restoration is the structural
                        // fix for the duplicate-Welcome-on-relaunch bug.
                        window.isRestorable = false
                        window.setContentSize(NSSize(width: 800, height: 640))
                        window.center()
                        // Enforce at most one Welcome window by identity: if a
                        // live Welcome is already registered, this one is a
                        // duplicate (e.g. macOS restored one and SwiftUI made
                        // another). Hide it SYNCHRONOUSLY the instant it is
                        // identified so it never visibly paints -- orderOut only
                        // orders the window out, no teardown, so it avoids the
                        // mid-setup glitch that closing does -- then bring the
                        // winner forward and close the loser on the next runloop
                        // turn (deferring the close, per the deep-link precedent).
                        if !WelcomeWindowRegistry.shared.register(window) {
                            window.orderOut(nil)
                            DispatchQueue.main.async {
                                WelcomeWindowRegistry.shared.focusExisting()
                                window.close()
                            }
                        }
                    }))
            }
        }
        .onAppear {
            // Register how to open a saved machine, now that this scene holds
            // openWindow. Any window works, and setting it again is harmless;
            // a request queued before the first window registers is flushed
            // here (a document opened at launch). See AppActions.
            AppActions.shared.openSavedMachine = { [openWindow] url, closeWelcomeWindows in
                Task { @MainActor in
                    await SavedMachineOpening.open(openedURL: url,
                                                   closeWelcomeWindows: closeWelcomeWindows,
                                                   openMainWindow: { openWindow(id: "main") })
                }
            }

            // A machine window taking its place is the cue for the Welcome
            // window to close itself (the target was already consumed at
            // creation, above).
            if role.kind.isMachine {
                NotificationCenter.default.post(name: .didOpenEmulatorWindow, object: nil)
            }
        }
    }
}

/// Main content view displaying the emulator output
struct ContentView: View {
    /// Watched so the duplicate-name warning appears and clears as machines
    /// come and go on the network.
    @ObservedObject private var discoveryClient = DiscoveryClient.shared
    /// The AppKit document behind this window, giving the title bar its standard
    /// document popover (Rename, Move To, Tags, Locked). Created when the window
    /// appears and kept for its lifetime; it follows the server's identity.
    @State private var machineDocument: MachineDocument?
    @StateObject private var videoClient = VideoClient()
    @StateObject private var keyboardClient = KeyboardClient()
    @StateObject private var systemClient = SystemClient()
    @StateObject private var indicatorClient = IndicatorClient()
    @StateObject private var discClient = DiscClient()
    @StateObject private var cassetteClient = CassetteClient()
    @StateObject private var audioClient = AudioClient()
    @StateObject private var debuggerClient = DebuggerClient()
    @StateObject private var audioMixerState = AudioMixerState()
    @StateObject private var econetClient = EconetClient()
    @StateObject private var serialClient = SerialClient()
    @StateObject private var extensionUiClient = ExtensionUiClient()
    @StateObject private var peripheralsClient = PeripheralsClient()
    @StateObject private var transportsClient = EconetTransportsClient()
    @StateObject private var sidewaysClient = SidewaysClient()
    @StateObject private var pointerClient = PointerClient()

    /// Open saved-machine windows, so this window's title can disambiguate by
    /// folder when another open window shares its name (#337).
    @ObservedObject private var openMachines = OpenMachineRegistry.shared

    /// The "Host Pointer" View-menu state, shared with the menu through the one
    /// UserDefaults key and pushed to the pointer client.
    @AppStorage(PointerPreferences.visibilityKey) private var hostPointerVisibility = HostPointerVisibility.shownWhenApart
    /// The app's authoritative mirror of the machine's CAPS/SHIFT LOCK state,
    /// followed from the lock-LED change signal (issue #73).
    @StateObject private var lockReconciler = LockStateReconciler()
    @StateObject private var videoSettings = VideoSettings.loadFromUserDefaults()
    @StateObject private var speedModel = SpeedControlModel()
    @StateObject private var pasteCoordinator = PasteCoordinator()
    @StateObject private var selectionCoordinator = SelectionCoordinator()
    /// Actively re-establishes the connection after an unexpected drop (a wake
    /// from sleep, a network blip, a server bounce). Configured in onAppear.
    @StateObject private var reconnectCoordinator = ReconnectCoordinator()

    /// Combine subscriptions for the focus-storm diagnostics (#153); empty unless
    /// BEEBIUM_DEBUG_FOCUS=1.
    @State private var focusDiagnosticsCancellables: [AnyCancellable] = []
    private let selectionPasteboard = SystemSelectionPasteboard()
    let initialTarget: ConnectionTarget
    let initialNeedsRun: Bool
    let initialProvenanceUUID: String?
    /// Initial sidebar visibility (e.g. from a beebium://…&sidebar=closed launch);
    /// nil leaves the default. Applied once in onAppear.
    let initialShowSidebar: Bool?
    /// Whether this window needs to call Run() after connection (for cores launched with --wait=api).
    /// Initialised from initialNeedsRun in onAppear; reset to false after Run() succeeds.
    @State private var needsRun: Bool = false
    @State private var showStatusBar: Bool = true
    @State private var showSidebar: Bool = true
    @State private var isImmersive: Bool = false
    @State private var preImmersiveShowSidebar: Bool = true
    @State private var preImmersiveShowStatusBar: Bool = true
    /// The NSWindow this ContentView is hosted in, captured once and never updated.
    /// `currentWindow` (set asynchronously by `WindowAccessor.onWindowChanged`) is
    /// transiently nil during the native fullscreen exit animation when AppKit moves
    /// views through bridge windows -- which would otherwise cause Immersive Mode
    /// enter/exit to operate on the wrong window or not at all on the second cycle.
    @State private var stableWindow: NSWindow?
    @ObservedObject var keyboardMappingManager: KeyboardMappingManager
    @State private var sidebarMode: SidebarMode = .storage
    @State private var currentWindow: NSWindow?
    @State private var closeCoordinator: WindowCloseCoordinator?
    @State private var lastSeenMachineUUID: String = ""
    private let clientGroup = ClientGroup()
    private let videoSettingsCache = VideoSettingsCache.shared
    @Environment(\.openWindow) private var openWindow

    private var columnVisibility: Binding<NavigationSplitViewVisibility> {
        Binding(
            get: { showSidebar ? .all : .detailOnly },
            set: { showSidebar = ($0 != .detailOnly) }
        )
    }

    private var sidebarPanel: some View {
        VStack(spacing: 0) {
            SidebarModeToolbar(selectedMode: $sidebarMode)
            Divider()
            SidebarModeContent(
                mode: sidebarMode,
                serverAvailability: ServerAvailability.resolve(
                    liveness: systemClient.liveness,
                    reconnectPhase: reconnectCoordinator.phase
                ),
                cassetteClient: cassetteClient,
                discClient: discClient,
                indicatorClient: indicatorClient,
                keyboardMappingManager: keyboardMappingManager,
                audioClient: audioClient,
                audioMixerState: audioMixerState,
                econetClient: econetClient,
                serialClient: serialClient,
                extensionUiClient: extensionUiClient,
                peripheralsClient: peripheralsClient,
                pointerClient: pointerClient,
                transportsClient: transportsClient,
                sidewaysClient: sidewaysClient,
                systemClient: systemClient,
                videoSettings: videoSettings,
                speedModel: speedModel,
                pressBreak: { keyboardClient.pressBreak() },
                tapReferenceKey: { bbcKeyName, modifiers in
                    keyboardClient.tapReferenceKey(bbcKeyName: bbcKeyName, hostModifiers: modifiers)
                }
            )
        }
        .background(Color(nsColor: .windowBackgroundColor))
    }

    /// What the window is called, here and everywhere else in the system.
    ///
    /// The machine's name alone. macOS names a window after the thing it
    /// shows and leaves the app's own name to the menu bar, so appending it
    /// here would only crowd out the part that tells one window from another.
    ///
    /// Falls back to the app name before the server has said who it is, so a
    /// window that is still connecting is not briefly nameless.
    private var windowTitle: String {
        let name = systemClient.machineName
        guard !name.isEmpty else { return "Beebium" }
        // A saved machine whose name another open window shares gains the
        // distinguishing folder (#337); a transient machine, and a saved one
        // with no clash, keep the plain name.
        if systemClient.machineSaved, !systemClient.machineDirpath.isEmpty {
            return openMachines.title(name: name, dirpath: systemClient.machineDirpath)
        }
        return name
    }

    /// The window's subtitle, beneath the name: the server's rendered machine
    /// description (its description template with the placeholders replaced,
    /// e.g. "Station 254 (AUN, Model B)"), re-rendered on the status stream.
    /// Empty when the machine has no description, which leaves the window with
    /// its name alone.
    private var windowSubtitle: String {
        systemClient.machineDescription
    }

    /// Rename a not-yet-saved machine. A saved machine renames through the title
    /// bar's own document popover (the standard way); a transient machine has no
    /// document popover yet, so File > Rename Machine... gives it a modest sheet
    /// that sets the plain name on the server.
    private func renameTransientMachine() {
        guard let window = currentWindow, !systemClient.machineSaved else { return }
        let alert = NSAlert()
        alert.messageText = "Rename Machine"
        alert.informativeText = "Enter a new name for this machine."
        alert.addButton(withTitle: "Rename")
        alert.addButton(withTitle: "Cancel")
        let field = NSTextField(frame: NSRect(x: 0, y: 0, width: 240, height: 24))
        field.stringValue = systemClient.machineName
        alert.accessoryView = field
        alert.window.initialFirstResponder = field
        alert.beginSheetModal(for: window) { response in
            guard response == .alertFirstButtonReturn else { return }
            let name = field.stringValue.trimmingCharacters(in: .whitespacesAndNewlines)
            guard !name.isEmpty else { return }
            Task { @MainActor in
                if case .failure(let error) = await systemClient.setMachineName(name) {
                    let failure = NSAlert()
                    failure.messageText = "Couldn't Rename Machine"
                    failure.informativeText = error.localizedDescription
                    failure.alertStyle = .warning
                    failure.addButton(withTitle: "OK")
                    failure.beginSheetModal(for: window) { _ in }
                }
            }
        }
    }

    /// Back the window with an NSDocument the first time the machine is saved (a
    /// first Save, Save As, or opening a window straight onto a saved machine),
    /// giving the title bar the standard document popover (Rename, Move To, Tags,
    /// Locked). A transient machine gets no document, and so no chevron, proxy
    /// icon or breadcrumbs: its title is the server's plain name (the SwiftUI
    /// navigationTitle) and File > Rename Machine... renames it without saving. A
    /// transient machine's directory is `machines/<uuid>`, deleted on shutdown,
    /// so it must never show as a document on disk.
    private func attachMachineDocumentIfSaved() {
        guard machineDocument == nil,
              systemClient.machineSaved,
              let window = currentWindow else { return }
        let document = MachineDocument()
        document.attach(to: window, systemClient: systemClient)
        machineDocument = document
    }

    /// Follow the server's identity on the window's document, once it has one:
    /// the proxy icon and popover (its saved directory) and the title (the plain
    /// name). A no-op while the machine is transient and has no document.
    private func syncMachineDocument() {
        machineDocument?.syncFromServer()
    }

    /// Keep the open-machine registry in step with this window's identity, so
    /// same-named open windows disambiguate their titles by folder (#337). A
    /// saved machine with a directory is registered; a transient or
    /// directoryless one is removed. Then re-sync this window's own document
    /// title, since its clash may have changed.
    private func updateOpenMachineRegistration() {
        let token = ObjectIdentifier(systemClient)
        if systemClient.machineSaved, !systemClient.machineDirpath.isEmpty {
            openMachines.setSavedMachine(token: token,
                                         name: systemClient.machineName,
                                         dirpath: systemClient.machineDirpath)
        } else {
            openMachines.remove(token: token)
        }
        syncMachineDocument()
    }

    /// Drop this window from the open-machine registry (its connection dropped or
    /// the window closed), so the titles of any windows that shared its name
    /// revert (#337).
    private func deregisterOpenMachine() {
        openMachines.remove(token: ObjectIdentifier(systemClient))
    }

    /// Show or clear the window's unsaved-changes dot (the black dot in the close
    /// button) from the server's template-media-written signal. Applied straight
    /// to the NSWindow so it works with or without a document: a transient window
    /// has no document (and so no window controller for the document to reach),
    /// and a saved machine reads false from the server, so the one rule serves
    /// both. The document itself always reports not edited, so AppKit never
    /// prompts or autosaves off this.
    private func applyUnsavedChangesDot() {
        currentWindow?.isDocumentEdited = systemClient.templateMediaWritten
    }

    private var emulatorView: some View {
        EmulatorView(
            videoClient: videoClient,
            keyboardClient: keyboardClient,
            indicatorClient: indicatorClient,
            videoSettings: videoSettings,
            bbcKeyCache: keyboardMappingManager.bbcKeyCache,
            pasteCoordinator: pasteCoordinator,
            selectionCoordinator: selectionCoordinator,
            pointerClient: pointerClient
        )
    }

    private var statusBar: some View {
        StatusBarView(
            systemClient: systemClient,
            indicatorClient: indicatorClient,
            keyboardClient: keyboardClient,
            keyboardMappingManager: keyboardMappingManager,
            machineManager: MachineManager.shared,
            connectionTarget: videoClient.target,
            onToggleUnlink: { toggleUnlinkCurrentMachine() }
        )
    }

    private var navigationLayout: some View {
        NavigationSplitView(columnVisibility: columnVisibility) {
            sidebarPanel
                .navigationSplitViewColumnWidth(min: 180, ideal: 260, max: 500)
        } detail: {
            VStack(spacing: 0) {
                ZStack {
                    emulatorView

                    if videoClient.connectionState != .connected
                        || systemClient.liveness != .active {
                        statusOverlay
                    }
                }

                if showStatusBar {
                    statusBar
                }
            }
            .frame(minWidth: 320, minHeight: 240)
        }
        .navigationSplitViewStyle(.balanced)
        .animation(.default, value: showSidebar)
    }

    private var immersiveLayout: some View {
        ZStack(alignment: .topLeading) {
            emulatorView
                .ignoresSafeArea()

            // Sidebar and status bar are always in the view tree; visibility is
            // driven by .offset / .opacity rather than `if` + `.transition`.
            // SwiftUI's conditional-plus-transition combo can drop the removal
            // animation, leaving a jarring asymmetry where reveal slides in but
            // hide vanishes instantly. Translating an always-present view animates
            // symmetrically in both directions.
            HStack(spacing: 0) {
                sidebarPanel
                    .frame(width: 280)
                Spacer(minLength: 0)
            }
            .offset(x: showSidebar ? 0 : -280)
            .opacity(showSidebar ? 1 : 0)
            .allowsHitTesting(showSidebar)

            VStack(spacing: 0) {
                Spacer(minLength: 0)
                statusBar
                    .background(Color(nsColor: .windowBackgroundColor))
            }
            .offset(y: showStatusBar ? 0 : 100)
            .opacity(showStatusBar ? 1 : 0)
            .allowsHitTesting(showStatusBar)
        }
        .animation(.default, value: showSidebar)
        .animation(.default, value: showStatusBar)
    }

    private var styledContent: some View {
        // #290 diagnostic: a body pass here is where the command-dependent
        // focused values are re-attached, which on macOS 26/27 rebuilds the open
        // menus. Correlate its rate with the heartbeat in the "menus" log.
        let _ = menuDiagnosticsLog.debug("ContentView.styledContent body pass")
        return Group {
            if isImmersive {
                immersiveLayout
            } else {
                navigationLayout
            }
        }
        // The window is titled with the machine's name, which is what tells
        // several emulator windows apart -- the model is already in the status
        // bar and is the same across instances. Binding it makes the title
        // editable in place, the way a document is renamed.
        // Not drawn -- the title bar shows the accessory instead -- but read by
        // the Window menu, Mission Control and every window switcher, so it
        // still has to say which machine this is.
        .navigationTitle(windowTitle)
        // Beneath the name: the machine's rendered description, or empty when it
        // has none, so an ordinary window carries the name alone.
        .navigationSubtitle(windowSubtitle)
        .focusedValue(\.renameMachine, RenameMachineAction(
            machineIdentity: ObjectIdentifier(systemClient)) { renameTransientMachine() })
        .focusedValue(\.machineSaveActions, MachineSaveActions(
            isSaved: systemClient.machineSaved,
            isServerLocal: systemClient.isServerLocal,
            save: { Task { await MachineSaving.save(systemClient: systemClient) } },
            saveAs: { Task { await MachineSaving.saveAs(systemClient: systemClient) } },
            machineIdentity: ObjectIdentifier(systemClient)))
        .onChange(of: systemClient.machineSaved) { _ in
            // Becoming saved (a first Save or Save As) is when the window gains
            // its document, and so its popover.
            attachMachineDocumentIfSaved()
            updateOpenMachineRegistration()
        }
        .onChange(of: systemClient.machineDirpath) { _ in updateOpenMachineRegistration() }
        .onChange(of: systemClient.machineName) { _ in updateOpenMachineRegistration() }
        .onChange(of: openMachines.entries) { _ in
            // Another window opened, closed, was renamed or moved: this window's
            // title may need to gain or drop its distinguishing folder, so
            // re-sync the document's title bar (#337). navigationTitle follows
            // the observed registry on its own.
            syncMachineDocument()
        }
        .onChange(of: systemClient.templateMediaWritten) { _ in applyUnsavedChangesDot() }
        .onChange(of: hostPointerVisibility) { newValue in
            pointerClient.setHostPointerVisibility(newValue)
        }
        .alert(
            "Server / app version mismatch",
            isPresented: Binding(
                get: { systemClient.protocolMismatchMessage != nil },
                set: { presented in
                    if !presented { systemClient.protocolMismatchMessage = nil }
                }
            ),
            presenting: systemClient.protocolMismatchMessage
        ) { message in
            // An alert's message is not selectable, and this one carries the
            // two fingerprints and the server's path -- exactly what has to be
            // quoted in a bug report or pasted into a rebuild command.
            Button("Copy Details") {
                NSPasteboard.general.clearContents()
                NSPasteboard.general.setString(message, forType: .string)
                systemClient.protocolMismatchMessage = nil
            }
            Button("OK", role: .cancel) { systemClient.protocolMismatchMessage = nil }
        } message: { message in
            Text(message)
        }
        .focusedValue(\.pasteCoordinator, pasteCoordinator)
        .focusedValue(\.selectionCoordinator, selectionCoordinator)
    }

    var body: some View {
        styledContent
        .onAppear {
            // The coordinator holds these weakly; ContentView owns them for
            // the window's lifetime.
            pasteCoordinator.typist = keyboardClient
            pasteCoordinator.speedControl = speedModel
            pasteCoordinator.audioMute = audioMixerState
            pasteCoordinator.realTimeTransportActive = { econetClient.requiresRealTime }

            // The selection coordinator holds these weakly too. Its
            // geometrySource is the Metal renderer, wired in EmulatorView where
            // the renderer is created.
            selectionCoordinator.textService = videoClient
            selectionCoordinator.freezer = videoClient
            selectionCoordinator.pasteboard = selectionPasteboard

            // Apply an initial sidebar state requested at launch (e.g. a
            // beebium://…&sidebar=closed connect URL); nil leaves the default.
            if let initialShowSidebar = initialShowSidebar {
                showSidebar = initialShowSidebar
            }
        }
        .focusedValue(\.sidebarMode, $sidebarMode)
        .focusedValue(\.showSidebar, $showSidebar)
        .focusedValue(\.showStatusBar, $showStatusBar)
        .focusedValue(\.isImmersive, $isImmersive)
        .onChange(of: isImmersive) { newValue in
            guard let window = stableWindow else { return }
            if newValue {
                preImmersiveShowSidebar = showSidebar
                preImmersiveShowStatusBar = showStatusBar
                showSidebar = false
                showStatusBar = false
                ImmersiveCoordinator.shared.enterImmersive(window: window)
            } else {
                ImmersiveCoordinator.shared.exitImmersive(window: window)
                showSidebar = preImmersiveShowSidebar
                showStatusBar = preImmersiveShowStatusBar
            }
        }
        .onReceive(NotificationCenter.default.publisher(
            for: .immersiveCoordinatorDidExitUnexpectedly)
        ) { notification in
            // Native fullscreen ended through some path other than our menu item
            // (e.g. the green button on hover, or Cmd+Ctrl+F). Bring isImmersive back
            // into agreement with the window's actual state, which restores
            // navigationLayout and the pre-immersive sidebar / status-bar visibility.
            if let window = notification.object as? NSWindow,
               window === stableWindow,
               isImmersive {
                isImmersive = false
            }
        }
        .onAppear {
            // Capture openWindow into shared AppActions for FileCommands
            AppActions.shared.openConnect = { [openWindow] in openWindow(id: "connect") }
            AppActions.shared.showWelcome = { [openWindow] page in
                // Focus the existing Welcome window if one is open; only open a
                // new one when none exists, so there is never a second Welcome.
                // Either way it lands on (or switches to) the requested page.
                if WelcomeWindowRegistry.shared.focusExisting() {
                    if let page {
                        NotificationCenter.default.post(name: .welcomePageRequested, object: page)
                    }
                    return
                }
                ConnectWindowState.shared.pendingTarget = nil
                ConnectWindowState.shared.pendingNeedsRun = false
                ConnectWindowState.shared.pendingProvenanceUUID = nil
                AppActions.shared.pendingWelcomePage = page
                openWindow(id: "main")
            }

            // Wire up keyboard client to mapping manager
            keyboardClient.mappingManager = keyboardMappingManager

            // Wire up audio mixer state to audio client
            audioMixerState.audioClient = audioClient

            // Lock handling (issue #73), two distinct concerns:
            //  - Caps Lock is host -> guest: KeyboardClient pushes the host caps
            //    into the guest on the rising edge of guest readiness (its
            //    WatchTypingStatus subscription), which fires on boot and on
            //    every reset. Between a reset and that edge no sync drives the
            //    latch -- a key held then is taken for the filing-system
            //    selection (#232). The window's own sync points (focus, the
            //    sync-enabled toggle, the host Caps key) are gated on readiness.
            //  - Shift Lock is guest-only on macOS: the app reflects the guest
            //    shift latch from the lock-LED change signal into lockReconciler
            //    (see the lockLedChangeToken observer). LEDs always show guest.
            // The host Caps Lock key also toggles the machine live
            // (handleCapsLockToggle). Which locks are host-synced is the
            // per-platform LockSyncPolicy.

            // Wire the speed control to the system client for its RPCs.
            speedModel.bind(to: systemClient)

            // Focus-storm diagnostics (#153): count how often each object the
            // sidebar observes publishes, so a [RATE] line while a popover is open
            // names what is re-evaluating it. No-op unless BEEBIUM_DEBUG_FOCUS=1.
            focusDiagnosticsCancellables = [
                FocusDiagnostics.observePublisher(econetClient, named: "EconetClient"),
                FocusDiagnostics.observePublisher(audioClient, named: "AudioClient"),
                FocusDiagnostics.observePublisher(audioMixerState, named: "AudioMixerState"),
                FocusDiagnostics.observePublisher(systemClient, named: "SystemClient"),
                FocusDiagnostics.observePublisher(indicatorClient, named: "IndicatorClient"),
                FocusDiagnostics.observePublisher(videoClient, named: "VideoClient"),
                FocusDiagnostics.observePublisher(serialClient, named: "SerialClient"),
                FocusDiagnostics.observePublisher(transportsClient, named: "EconetTransportsClient"),
                FocusDiagnostics.observePublisher(extensionUiClient, named: "ExtensionUiClient"),
                FocusDiagnostics.observePublisher(discClient, named: "DiscClient"),
                FocusDiagnostics.observePublisher(cassetteClient, named: "CassetteClient"),
                FocusDiagnostics.observePublisher(peripheralsClient, named: "PeripheralsClient"),
                FocusDiagnostics.observePublisher(sidewaysClient, named: "SidewaysClient"),
                FocusDiagnostics.observePublisher(speedModel, named: "SpeedControlModel"),
            ].compactMap { $0 }

            // Register clients with ClientGroup for bulk disconnect
            clientGroup.register(keyboardClient)
            clientGroup.register(systemClient)
            clientGroup.register(indicatorClient)
            clientGroup.register(discClient)
            clientGroup.register(cassetteClient)
            clientGroup.register(audioClient)
            clientGroup.register(debuggerClient)
            clientGroup.register(econetClient)
            clientGroup.register(serialClient)
            clientGroup.register(extensionUiClient)
            clientGroup.register(peripheralsClient)
            clientGroup.register(transportsClient)
            clientGroup.register(sidewaysClient)
            clientGroup.register(pointerClient)
            clientGroup.registerVideoClient(videoClient)

            // Reconnecting the VideoClient re-establishes every stream (it owns
            // the shared channel; the rest follow the .connected cascade). Never
            // fight an intentional stop: a graceful server shutdown announces
            // itself before/at the drop.
            reconnectCoordinator.configure(
                reconnect: { videoClient.reconnect(to: videoClient.target) },
                isIntentionalStop: {
                    systemClient.liveness == .stopped || systemClient.isServerShuttingDown
                }
            )

            // Connection target was passed from MainWindowRouter (which consumed the
            // pending target from ConnectWindowState). Connect immediately.
            needsRun = initialNeedsRun
            videoClient.reconnect(to: initialTarget)
        }
        // No onDisappear: SwiftUI's WindowGroup does not fire onDisappear on window
        // close. All cleanup (shutdown decisions, client disconnection) is handled by
        // WindowCloseCoordinator, which intercepts both the close button and Cmd+W.
        .background(WindowAccessor(window: $currentWindow, configure: { window in
            // Undo what the Welcome content did to this window: a window is
            // reused when it stops showing the welcome screen and starts
            // showing a machine, and the welcome screen makes the titlebar
            // transparent.
            // Undo what the Welcome content did to this window: a window is
            // reused when it stops showing the welcome screen and starts
            // showing a machine, and the welcome screen hides the title --
            // which would leave the machine's name, the one thing telling
            // several windows apart, permanently invisible.
            window.titlebarAppearsTransparent = false
            window.titleVisibility = .visible
            // A machine window never usefully restores (its target is transient
            // and it would come back as a stray Welcome), so opt out. If this
            // window was reused from the Welcome screen, drop it from the
            // Welcome slot so the registry does not treat a machine as Welcome.
            window.isRestorable = false
            WelcomeWindowRegistry.shared.unregister(window)
        }))
        .onChange(of: currentWindow) { window in
            guard let window = window else { return }
            // A window opened straight onto a saved machine gets its document
            // now; a transient one gets none until it is saved.
            attachMachineDocumentIfSaved()
            updateOpenMachineRegistration()
            // The unsaved-changes dot lives on the window, with or without a
            // document, so a transient machine's disc write still shows it.
            applyUnsavedChangesDot()
            // Capture the NSWindow once; never update it. Used by Immersive Mode to
            // sidestep the transient-nil currentWindow during fullscreen transitions.
            if stableWindow == nil {
                stableWindow = window
            }
            // Install close-button interception for the multi-client dialog case.
            // SwiftUI's WindowGroup manages its own window delegate, so we cannot
            // rely on windowShouldClose. Instead, redirect the close button's action
            // to our coordinator, which can show an alert and prevent/allow the close.
            if closeCoordinator == nil {
                let coordinator = WindowCloseCoordinator(
                    systemClient: systemClient,
                    videoClient: videoClient,
                    machineManager: MachineManager.shared,
                    window: window,
                    clientGroup: clientGroup,
                    reconnectCoordinator: reconnectCoordinator
                )
                coordinator.install(on: window)
                closeCoordinator = coordinator
            }
        }
        .onChange(of: videoClient.connectionState) { newState in
            // Drive active recovery: an unexpected .error starts/continues the
            // reconnect loop; .connected resets it.
            reconnectCoordinator.handleConnectionState(newState)

            // Immersive Mode is only meaningful while emulation is live. Any
            // transition out of .connected (network blip, server shutdown,
            // user-initiated disconnect) returns the window to its normal
            // chrome so the user can see what's happening and act.
            if isImmersive, case .connected = newState {
                // still connected -- no-op
            } else if isImmersive {
                isImmersive = false
            }

            // Connect clients when video client connects
            if case .connected = newState, let channel = videoClient.channel {
                keyboardClient.connect(channel: channel)
                systemClient.connect(channel: channel, provenanceUUID: initialProvenanceUUID)
                indicatorClient.connect(channel: channel)
                sidewaysClient.connect(channel: channel)
                discClient.connect(channel: channel)
                cassetteClient.connect(channel: channel)
                audioClient.connect(channel: channel)
                debuggerClient.connect(channel: channel)
                econetClient.connect(channel: channel)
                serialClient.connect(channel: channel)
                extensionUiClient.connect(channel: channel)
                peripheralsClient.connect(channel: channel)
                transportsClient.connect(channel: channel)
                pointerClient.connect(channel: channel)
                // Apply the persisted "Host Pointer" state to the new
                // connection (a controller built on ListPointers reads it).
                pointerClient.setHostPointerVisibility(hostPointerVisibility)

                // Register this connection
                if let window = currentWindow {
                    ConnectionRegistry.shared.register(
                        address: videoClient.target.address,
                        window: window
                    )
                }

                if closeCoordinator == nil {
                    NSLog("[ContentView] WARNING: closeCoordinator is nil at connection time")
                }

                // If this was a freshly launched core with --wait=api, start emulation
                if needsRun {
                    needsRun = false
                    Task {
                        do {
                            try await debuggerClient.run()
                        } catch {
                            NSLog("[ContentView] Failed to start emulation: \(error)")
                        }
                    }
                }

                // Load keyboard mappings from core
                Task {
                    await keyboardClient.loadKeyMappings()
                }

                // Caps Lock is synced host->guest by KeyboardClient on the
                // rising edge of guest readiness (its WatchTypingStatus
                // subscription), which fires on this boot and on every later
                // reset -- so there is nothing to trigger here (#232). The guest
                // shift latch is reflected continuously via the
                // lockLedChangeToken observer.
            } else {
                // Handle unexpected disconnection (server dropped connection).
                // IndicatorClient re-arms its lock-LED change detection inside
                // disconnect(), so the reconnected stream re-adopts the latch.
                if case .disconnected = newState {
                    ConnectionRegistry.shared.unregister(address: videoClient.target.address)
                    clientGroup.disconnectNonVideoClients()
                } else if case .error = newState {
                    ConnectionRegistry.shared.unregister(address: videoClient.target.address)
                    clientGroup.disconnectNonVideoClients()
                }
            }
        }
        .onChange(of: systemClient.liveness) { newLiveness in
            // A mid-session loss/stop must surface its overlay; immersive mode
            // hides the chrome, so drop back to the normal layout where the
            // overlay lives (mirrors the connectionState handler above).
            if isImmersive, newLiveness != .active {
                isImmersive = false
            }
        }
        .modifier(HostPowerEventsModifier(
            // A full system sleep suspends us and drops the connection; force a
            // fresh attempt on wake, and don't burn a backoff while asleep.
            onWake: { reconnectCoordinator.handleWake() },
            onWillSleep: { reconnectCoordinator.handleWillSleep() }
        ))
        .onChange(of: indicatorClient.lockLedChangeToken) { _ in
            // A lock LED changed (boot, reset, or another client): re-read the
            // exact guest latch and reflect it into the app's mirror. This is the
            // guest-only Shift Lock reflection (issue #73); caps is displayed the
            // same way but driven host->guest separately, on the readiness edge
            // (#232). A lock LED change is not a caps sync point (spec 7.3): the
            // guest's own change of its latch is followed here, not fought.
            Task {
                if let state = await keyboardClient.currentLockState() {
                    lockReconciler.adoptEmulated(state)
                }
            }
        }
        .onReceive(NotificationCenter.default.publisher(for: NSWindow.didBecomeKeyNotification)) { _ in
            // The host Caps Lock may have changed while we were unfocused; realign
            // the guest to it. syncCapsLockState no-ops if not yet connected, if
            // the guest is not ready (the readiness edge syncs then, #232), or if
            // host and guest already agree.
            keyboardClient.syncCapsLockState(macCapsLockIsOn: NSEvent.modifierFlags.contains(.capsLock))
        }
        .onChange(of: keyboardMappingManager.isCapsLockSyncEnabled) { isEnabled in
            // Enabling the feature aligns the guest caps to the host immediately.
            if isEnabled {
                keyboardClient.syncCapsLockState(macCapsLockIsOn: NSEvent.modifierFlags.contains(.capsLock))
            }
        }
        .onChange(of: systemClient.clientCount) { count in
            // Keep MachineManager's cached client count in sync for the quit handler
            MachineManager.shared.updateClientCount(
                address: videoClient.target.address,
                count: count
            )
        }
        // Per-machine VideoSettings cache: when SystemClient receives the
        // server's MachineIdentity for the first time (or for a different
        // machine after a reconnect), look the UUID up in the cache and
        // restore any previously-saved per-window settings for that machine.
        .onChange(of: systemClient.machineUUID) { uuid in
            guard !uuid.isEmpty, uuid != lastSeenMachineUUID else { return }
            lastSeenMachineUUID = uuid
            if let snapshot = videoSettingsCache.snapshot(forMachineUUID: uuid) {
                videoSettings.apply(snapshot)
            }
        }
        // Save the current per-window video settings back to the cache on
        // every change so a sibling window opened on the same machine picks
        // up the latest values immediately. The empty-UUID guard inside
        // VideoSettingsCache.save makes pre-connection edits a no-op.
        .onChange(of: videoSettings.activeStyleID) { _ in saveVideoSettingsSnapshot() }
        .onChange(of: videoSettings.pixelShape) { _ in saveVideoSettingsSnapshot() }
        .onChange(of: videoSettings.windowBackground) { _ in saveVideoSettingsSnapshot() }
    }

    private func saveVideoSettingsSnapshot() {
        let uuid = systemClient.machineUUID
        guard !uuid.isEmpty else { return }
        videoSettingsCache.save(videoSettings.makeSnapshot(), forMachineUUID: uuid)
    }

    /// Toggle the deferred unlink request for this window's machine
    private func toggleUnlinkCurrentMachine() {
        if let machine = MachineManager.shared.machine(forTarget: videoClient.target) {
            MachineManager.shared.setUnlinkRequested(id: machine.id, requested: !machine.unlinkRequested)
        }
    }

    /// Connect to a different machine target
    private func connectTo(_ target: ConnectionTarget) {
        // Reconnect video client to new target
        // The onChange handler will automatically cascade to other clients
        videoClient.reconnect(to: target)
    }

    /// A label identifying which emulator this window is connected to, for the
    /// disconnection overlay. The server's friendly name is preferred; the
    /// target address is a stable fallback (and survives if the name is later
    /// cleared by teardown).
    private var connectionLabel: String {
        systemClient.machineDisplayName.isEmpty
            ? videoClient.target.address
            : systemClient.machineDisplayName
    }

    @ViewBuilder
    private var statusOverlay: some View {
        // An active reconnect takes priority over the raw liveness state: a
        // dropped stream reads as .died even while we are already bringing the
        // connection back (e.g. after a wake from sleep), so show the honest
        // "reconnecting" spinner until it succeeds or the attempts are spent.
        switch reconnectCoordinator.phase {
        case .reconnecting(let attempt):
            reconnectingOverlay(label: connectionLabel, attempt: attempt)
        case .givenUp:
            recoveryFailedOverlay(label: connectionLabel)
        case .idle:
            livenessOverlay
        }
    }

    /// Overlay for the raw liveness state, shown when no active reconnect is in
    /// progress (see statusOverlay).
    @ViewBuilder
    private var livenessOverlay: some View {
        switch systemClient.liveness {
        case .died:
            // The server process ended unexpectedly (crash/kill). We know it was
            // the process, not the network, so we say so -- and there is nothing
            // to reconnect to, so the only honest action is to close the window.
            disconnectionOverlay(
                systemImage: "exclamationmark.triangle.fill",
                tint: .orange,
                title: "Emulator stopped unexpectedly",
                message: "\(connectionLabel) ended unexpectedly -- it may have "
                    + "crashed or been killed. There is nothing to reconnect to."
            )
        case .stopped:
            // A graceful shutdown: the emulator is intentionally gone. Just
            // inform and let the user close the window.
            disconnectionOverlay(
                systemImage: "stop.circle.fill",
                tint: .secondary,
                title: "Emulator stopped",
                message: "\(connectionLabel) was deliberately shut down. There "
                    + "is nothing to reconnect to."
            )
        case .unreachable:
            // Heartbeats stopped but the stream is still open: the server may be
            // unreachable temporarily (network blip). This is recoverable -- it
            // clears itself if heartbeats resume -- so show a spinner and a
            // single button to give up rather than a terminal message.
            reconnectingOverlay(label: connectionLabel, attempt: nil)
        case .active:
            connectStatusCard
        }
    }

    /// Connect-time states (initial connect / connect failure). These are not
    /// mid-session losses, so they keep the lighter, undimmed card.
    @ViewBuilder
    private var connectStatusCard: some View {
        VStack(spacing: 16) {
            switch videoClient.connectionState {
            case .disconnected:
                Text("Disconnected")
                    .font(.headline)
                Button("Connect") {
                    videoClient.connect()
                }

            case .connecting:
                ProgressView()
                    .scaleEffect(1.5)
                Text("Connecting to \(videoClient.target.address)...")
                    .font(.headline)

            case .connected:
                EmptyView()

            case .error(let message):
                Image(systemName: "exclamationmark.triangle")
                    .font(.system(size: 48))
                    .foregroundColor(.yellow)
                Text("Connection Error")
                    .font(.headline)
                Text(message)
                    .font(.caption)
                    .foregroundColor(.secondary)
                    .multilineTextAlignment(.center)
                    .padding(.horizontal)
                Button("Retry") {
                    videoClient.disconnect()
                    videoClient.connect()
                }
                .padding(.top, 8)
            }
        }
        .padding(32)
        .background(.ultraThinMaterial, in: RoundedRectangle(cornerRadius: 16))
    }

    /// Prominent, dimmed overlay for a mid-session disconnection. Dims the
    /// frozen last frame (so it reads as "stopped") while keeping it visible
    /// underneath, so you can still tell which emulator this window is.
    private func disconnectionOverlay(systemImage: String, tint: Color,
                                      title: String, message: String) -> some View {
        ZStack {
            Color.black.opacity(0.5)
                .ignoresSafeArea()

            VStack(spacing: 14) {
                Image(systemName: systemImage)
                    .font(.system(size: 52))
                    .foregroundColor(tint)
                Text(title)
                    .font(.title2.weight(.semibold))
                Text(message)
                    .font(.callout)
                    .foregroundColor(.secondary)
                    .multilineTextAlignment(.center)
                    .fixedSize(horizontal: false, vertical: true)
                // The server is gone either way -- there is no recovery, so the
                // only action is to close the window.
                Button("Close") {
                    closeWindow()
                }
                .keyboardShortcut(.defaultAction)
                .padding(.top, 6)
            }
            .padding(36)
            .frame(maxWidth: 420)
            .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 16))
            .shadow(radius: 24)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    /// Recoverable disconnection: either an active reconnect is in progress
    /// (`attempt` set) or heartbeats stopped on a still-open stream (`attempt`
    /// nil, passive recovery). A single button lets the user give up and close.
    private func reconnectingOverlay(label: String, attempt: Int?) -> some View {
        ZStack {
            Color.black.opacity(0.5)
                .ignoresSafeArea()

            VStack(spacing: 14) {
                ProgressView()
                    .scaleEffect(1.4)
                    .padding(.bottom, 4)
                Text("Connection lost")
                    .font(.title2.weight(.semibold))
                Text("Trying to reconnect to \(label)\u{2026}")
                    .font(.callout)
                    .foregroundColor(.secondary)
                    .multilineTextAlignment(.center)
                    .fixedSize(horizontal: false, vertical: true)
                if let attempt {
                    Text("Attempt \(attempt) of \(ReconnectCoordinator.maxAttempts)")
                        .font(.caption)
                        .foregroundColor(.secondary)
                }
                Button("Close") {
                    reconnectCoordinator.cancel()
                    closeWindow()
                }
                .padding(.top, 6)
            }
            .padding(36)
            .frame(maxWidth: 420)
            .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 16))
            .shadow(radius: 24)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    /// The active reconnect exhausted its automatic attempts. Honest terminal
    /// state, but with a manual Retry (the server may yet return -- a laptop
    /// opened much later, a network restored) alongside Close.
    private func recoveryFailedOverlay(label: String) -> some View {
        ZStack {
            Color.black.opacity(0.5)
                .ignoresSafeArea()

            VStack(spacing: 14) {
                Image(systemName: "wifi.exclamationmark")
                    .font(.system(size: 52))
                    .foregroundColor(.orange)
                Text("Couldn\u{2019}t reconnect")
                    .font(.title2.weight(.semibold))
                Text("Gave up trying to reach \(label). It may be off, asleep, "
                    + "or unreachable.")
                    .font(.callout)
                    .foregroundColor(.secondary)
                    .multilineTextAlignment(.center)
                    .fixedSize(horizontal: false, vertical: true)
                HStack(spacing: 12) {
                    Button("Retry") {
                        reconnectCoordinator.retryNow()
                    }
                    .keyboardShortcut(.defaultAction)
                    Button("Close") {
                        reconnectCoordinator.cancel()
                        closeWindow()
                    }
                }
                .padding(.top, 6)
            }
            .padding(36)
            .frame(maxWidth: 420)
            .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 16))
            .shadow(radius: 24)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    /// Close this window through the same path as the title-bar close button,
    /// so it runs the WindowCloseCoordinator's teardown rather than a raw close.
    private func closeWindow() {
        guard let window = currentWindow ?? stableWindow else { return }
        if let closeButton = window.standardWindowButton(.closeButton),
           let action = closeButton.action, let target = closeButton.target {
            _ = NSApp.sendAction(action, to: target, from: closeButton)
        } else {
            window.performClose(nil)
        }
    }
}

#if DEBUG
struct ContentView_Previews: PreviewProvider {
    static var previews: some View {
        ContentView(
            initialTarget: ConnectionTarget(host: "127.0.0.1", port: 50051),
            initialNeedsRun: false,
            initialProvenanceUUID: nil,
            initialShowSidebar: nil,
            keyboardMappingManager: KeyboardMappingManager()
        )
    }
}
#endif

// MARK: - Window Accessor

/// NSView subclass that reports window attachment synchronously via viewDidMoveToWindow(),
/// firing before the window is rendered on screen.
class WindowObserverView: NSView {
    var onWindowChanged: ((NSWindow?) -> Void)?

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        onWindowChanged?(window)
    }
}

/// Helper view to capture the NSWindow reference from SwiftUI into an @Binding.
/// Uses viewDidMoveToWindow for synchronous capture before the first render.
/// The optional `configure` closure runs synchronously in viewDidMoveToWindow,
/// allowing window properties (size, title bar style, etc.) to be set before
/// the window is first displayed on screen.
struct WindowAccessor: NSViewRepresentable {
    @Binding var window: NSWindow?
    var configure: ((NSWindow) -> Void)?

    func makeNSView(context: Context) -> WindowObserverView {
        let view = WindowObserverView()
        view.onWindowChanged = { [configure] newWindow in
            if let newWindow = newWindow {
                configure?(newWindow)
            }
            DispatchQueue.main.async {
                self.window = newWindow
            }
        }
        return view
    }

    func updateNSView(_ nsView: WindowObserverView, context: Context) {
        nsView.onWindowChanged = { [configure] newWindow in
            if let newWindow = newWindow {
                configure?(newWindow)
            }
            DispatchQueue.main.async {
                self.window = newWindow
            }
        }
    }
}

// MARK: - Window Close Coordinator

/// Delivers host sleep/wake (posted app-wide by the power monitor) to a window,
/// as its own modifier so the two publisher subscriptions do not swell
/// ContentView.body past the Swift type-checker's complexity budget.
private struct HostPowerEventsModifier: ViewModifier {
    let onWake: () -> Void
    let onWillSleep: () -> Void

    func body(content: Content) -> some View {
        content
            .onReceive(NotificationCenter.default.publisher(for: .beebiumHostDidWake)) { _ in
                onWake()
            }
            .onReceive(NotificationCenter.default.publisher(for: .beebiumHostWillSleep)) { _ in
                onWillSleep()
            }
    }
}

/// Intercepts the window close button to implement lifecycle-aware behavior.
///
/// SwiftUI's WindowGroup manages its own NSWindowDelegate, so we cannot rely on
/// windowShouldClose. Instead, this coordinator redirects the close button's
/// target/action to itself, enabling pre-close logic.
///
/// All decision logic is delegated to MachineManager.windowCloseAction().
/// This coordinator only handles the UI flow: close immediately, or show
/// a multi-client alert before closing.
@MainActor
class WindowCloseCoordinator: NSObject {
    let systemClient: SystemClient
    let videoClient: VideoClient
    let machineManager: MachineManager
    let clientGroup: ClientGroup
    let reconnectCoordinator: ReconnectCoordinator
    weak var window: NSWindow?

    init(systemClient: SystemClient, videoClient: VideoClient, machineManager: MachineManager, window: NSWindow, clientGroup: ClientGroup, reconnectCoordinator: ReconnectCoordinator) {
        self.systemClient = systemClient
        self.videoClient = videoClient
        self.machineManager = machineManager
        self.clientGroup = clientGroup
        self.reconnectCoordinator = reconnectCoordinator
        self.window = window
    }

    /// Redirect the window's close button to our handler
    func install(on window: NSWindow) {
        if let closeButton = window.standardWindowButton(.closeButton) {
            closeButton.target = self
            closeButton.action = #selector(handleCloseButton(_:))
        } else {
            NSLog("[WindowCloseCoordinator] WARNING: No close button found on window '%@'",
                  window.title)
        }
    }

    /// Check whether this coordinator is still installed as the close button target
    func verifyInstallation() -> Bool {
        guard let window = window,
              let closeButton = window.standardWindowButton(.closeButton) else {
            return false
        }
        return closeButton.target === self
    }

    /// Bring forward the open window showing `target`, whether or not it is
    /// connected at the moment. Returns false when there is none.
    static func activateWindow(showing target: ConnectionTarget) -> Bool {
        let window = NSApp.windows.first { window in
            guard window.isVisible || window.isMiniaturized,
                  let coordinator = window.standardWindowButton(.closeButton)?.target
                    as? WindowCloseCoordinator else { return false }
            return coordinator.videoClient.target == target
        }
        guard let window else { return false }
        if window.isMiniaturized { window.deminiaturize(nil) }
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
        return true
    }

    @objc private func handleCloseButton(_ sender: Any?) {
        guard let window = window else {
            NSLog("[WindowCloseCoordinator] handleCloseButton: window is nil")
            return
        }
        let address = videoClient.target.address
        let clientCount = systemClient.clientCount
        NSLog("[WindowCloseCoordinator] handleCloseButton for address %@, clientCount %d", address, clientCount)

        // Closing the window is intentional: stop any reconnect loop so a
        // pending backoff cannot re-dial while we tear the connection down.
        reconnectCoordinator.cancel()

        let action = machineManager.windowCloseAction(forAddress: address, clientCount: clientCount)

        // Closing a not-yet-saved machine that has written to its discs would
        // lose that work; offer to save first, the way a document app does.
        if MachineSaving.shouldPromptToSaveOnClose(
            closeAction: action, templateMediaWritten: systemClient.templateMediaWritten) {
            showSaveOnClosePrompt(window: window) { [weak self] decision in
                guard let self = self else { return }
                switch decision {
                case .cancel:
                    break  // leave the window open
                case .dontSave:
                    self.performClose(action, window: window, address: address)
                case .save:
                    Task { @MainActor in
                        // Only close if the save actually happened; a cancelled
                        // save panel or a failure cancels the close too.
                        if await MachineSaving.save(systemClient: self.systemClient) {
                            self.performClose(action, window: window, address: address)
                        }
                    }
                }
            }
            return
        }

        performClose(action, window: window, address: address)
    }

    /// Carry out the decided close: shut the server down, disconnect, or ask
    /// about other clients. Split out so the save-on-close prompt can run it
    /// after the user chooses to save or discard.
    private func performClose(_ action: WindowCloseAction, window: NSWindow, address: String) {
        // The window is going away: drop it from the open-machine registry so the
        // titles of any windows that shared its name revert (#337). Done for
        // every close action, before the teardown branches.
        OpenMachineRegistry.shared.remove(token: ObjectIdentifier(systemClient))
        switch action {
        case .shutdownServer:
            // Disconnect gRPC clients first — the server's graceful shutdown
            // waits for active streams to close, so we must drop them before
            // sending SIGTERM.
            ConnectionRegistry.shared.unregister(address: address)
            clientGroup.disconnectAll()
            machineManager.shutdownServer(forAddress: address)
            window.close()
        case .disconnect:
            // Finalize any pending unlink request. Hand the server off first,
            // while the connection is still up, so it redirects its own output
            // and a closed pipe cannot kill it once we are gone; then drop the
            // connection and close. A machine we did not launch (or one with no
            // pending unlink) is just disconnected.
            if let machine = machineManager.machine(forAddress: address), machine.unlinkRequested {
                Task { @MainActor in
                    await machineManager.releaseFromLauncher(forAddress: address, using: systemClient)
                    ConnectionRegistry.shared.unregister(address: address)
                    clientGroup.disconnectAll()
                    window.close()
                }
            } else {
                ConnectionRegistry.shared.unregister(address: address)
                clientGroup.disconnectAll()
                window.close()
            }
        case .promptUser(let count):
            showMultiClientAlert(window: window, address: address, clientCount: count)
        }
    }

    private enum SaveOnCloseDecision { case save, dontSave, cancel }

    @MainActor
    private func showSaveOnClosePrompt(window: NSWindow,
                                       proceed: @escaping (SaveOnCloseDecision) -> Void) {
        let content = MachineSaving.saveOnClosePrompt(
            machineName: systemClient.machineName,
            isServerLocal: systemClient.isServerLocal)
        let alert = NSAlert()
        alert.messageText = content.messageText
        alert.informativeText = content.informativeText
        alert.alertStyle = .warning

        if content.offersSave {
            alert.addButton(withTitle: "Save...")
            alert.addButton(withTitle: "Cancel")
            let dontSave = alert.addButton(withTitle: "Don't Save")
            dontSave.hasDestructiveAction = true

            alert.beginSheetModal(for: window) { response in
                switch response {
                case .alertFirstButtonReturn:  proceed(.save)
                case .alertThirdButtonReturn:  proceed(.dontSave)
                default:                       proceed(.cancel)
                }
            }
        } else {
            // A remote machine cannot be saved from here (#263), so the prompt
            // offers only discard or cancel -- the .save path, and so SaveMachine,
            // is never reachable for a remote server.
            let close = alert.addButton(withTitle: "Close")
            close.hasDestructiveAction = true
            alert.addButton(withTitle: "Cancel")

            alert.beginSheetModal(for: window) { response in
                switch response {
                case .alertFirstButtonReturn:  proceed(.dontSave)
                default:                       proceed(.cancel)
                }
            }
        }
    }

    @MainActor
    private func showMultiClientAlert(window: NSWindow, address: String, clientCount: Int) {
        let machineName = systemClient.machineDisplayName.isEmpty
            ? "This machine"
            : "\"\(systemClient.machineDisplayName)\""

        let alert = NSAlert()
        alert.messageText = "\(machineName) has \(clientCount - 1) other connected client\(clientCount - 1 == 1 ? "" : "s")."
        alert.informativeText = "You can shut down the machine (disconnecting other clients) or leave it running."
        alert.alertStyle = .informational

        let shutDownButton = alert.addButton(withTitle: "Shut Down")
        shutDownButton.hasDestructiveAction = true
        alert.addButton(withTitle: "Leave Running")
        alert.addButton(withTitle: "Cancel")

        alert.beginSheetModal(for: window) { [weak self] response in
            guard let self = self else { return }

            Task { @MainActor in
                switch response {
                case .alertFirstButtonReturn:
                    // Shut Down: gRPC shutdown (notifies other clients), then close
                    await self.machineManager.gracefulShutdownServer(forAddress: address, using: self.systemClient)
                    ConnectionRegistry.shared.unregister(address: address)
                    self.clientGroup.disconnectAll()
                    window.close()
                case .alertSecondButtonReturn:
                    // Leave Running: hand the server off (release it from this
                    // launcher so it redirects its own output and survives our
                    // exit), then disconnect and close.
                    await self.machineManager.releaseFromLauncher(
                        forAddress: address, using: self.systemClient)
                    ConnectionRegistry.shared.unregister(address: address)
                    self.clientGroup.disconnectAll()
                    window.close()
                default:
                    break
                }
            }
        }
    }
}
