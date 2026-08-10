/*
 * Copyright the Collabora Online contributors.
 *
 * SPDX-License-Identifier: MPL-2.0
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/.
 */

import SwiftUI
import Combine

/// State manager for SwiftUI chrome in the AppKit document window.
final class StateManager: ObservableObject {
    @Published var statusMessage: String = "Ready"
    @Published var isLoading: Bool = false
    @Published var documentURL: URL?
    @Published var isModified: Bool = false
    @Published var zoomPercent: Int = 100
    /// LibreOffice doc type: `text`, `spreadsheet`, `presentation`, `drawing`.
    @Published var docType: String = "text"
    /// Selected ribbon tab for Phase 4 shell.
    @Published var ribbonTab: RibbonTab = .home
    /// Native Style sidebar visibility (COOL HTML sidebar stays hidden).
    @Published var isSidebarVisible: Bool = false

    /// Generic native-only UI toggles that have no COMMANDSTATECHANGED backing
    /// (view modes, panel visibility, …) — keyed by a short local name so we
    /// don't need a dedicated @Published var per toggle.
    @Published private(set) var uiToggles: [String: Bool] = [
        "ruler": true, "statusBar": true, "showComments": true
    ]

    /// UNO short name → state string (`true` / `false` / `disabled` / …).
    @Published private(set) var commandState: [String: String] = [:]

    /// Staging area for high-frequency COMMANDSTATECHANGED updates.
    private var pendingCommandState: [String: String] = [:]
    private var commandStateFlushScheduled = false
    private var pendingModified: Bool?

    /// The 9 ribbon tabs, matching the COOL notebookbar layout (File is the
    /// Backstage entry point and isn't a ribbon content tab).
    enum RibbonTab: String, CaseIterable, Identifiable {
        case home
        case insert
        case layout
        case references
        case review
        case format
        case form
        case view
        case help

        var id: String { rawValue }

        var title: String {
            switch self {
            case .home: return "Home"
            case .insert: return "Insert"
            case .layout: return "Layout"
            case .references: return "References"
            case .review: return "Review"
            case .format: return "Format"
            case .form: return "Form"
            case .view: return "View"
            case .help: return "Help"
            }
        }
    }

    func updateStatus(_ message: String) {
        DispatchQueue.main.async {
            self.statusMessage = message
        }
    }

    func setLoading(_ loading: Bool) {
        DispatchQueue.main.async {
            self.isLoading = loading
        }
    }

    func setDocumentURL(_ url: URL?) {
        DispatchQueue.main.async {
            self.documentURL = url
        }
    }

    func setModified(_ modified: Bool) {
        DispatchQueue.main.async {
            self.isModified = modified
        }
    }

    func setZoomPercent(_ zoom: Int) {
        DispatchQueue.main.async {
            self.zoomPercent = zoom
        }
    }

    func setDocType(_ type: String) {
        DispatchQueue.main.async {
            self.docType = type
        }
    }

    func setRibbonTab(_ tab: RibbonTab) {
        DispatchQueue.main.async {
            self.ribbonTab = tab
        }
    }

    func setSidebarVisible(_ visible: Bool) {
        DispatchQueue.main.async {
            self.isSidebarVisible = visible
        }
    }

    func toggleSidebarVisible() {
        DispatchQueue.main.async {
            self.isSidebarVisible.toggle()
        }
    }

    func isUIToggled(_ key: String) -> Bool {
        uiToggles[key] ?? false
    }

    func toggleUI(_ key: String) {
        DispatchQueue.main.async {
            self.uiToggles[key] = !(self.uiToggles[key] ?? false)
        }
    }

    /// Apply a `COMMANDSTATECHANGED` payload (commandName is `.uno:Bold` form).
    /// Coalesces rapid updates (~1 frame) so the toolbar does not rebuild per message.
    func applyCommandStateChange(_ change: CommandStateChange) {
        let shortName: String
        if let colon = change.commandName.firstIndex(of: ":") {
            shortName = String(change.commandName[change.commandName.index(after: colon)...])
        } else {
            shortName = change.commandName
        }

        DispatchQueue.main.async {
            self.pendingCommandState[shortName] = change.state
            if change.commandName == ".uno:ModifiedStatus" {
                self.pendingModified = (change.state == "true")
            }
            guard !self.commandStateFlushScheduled else { return }
            self.commandStateFlushScheduled = true
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.016) { [weak self] in
                self?.flushCommandState()
            }
        }
    }

    private func flushCommandState() {
        commandStateFlushScheduled = false
        guard !pendingCommandState.isEmpty || pendingModified != nil else { return }

        var merged = commandState
        for (key, value) in pendingCommandState {
            merged[key] = value
        }
        pendingCommandState.removeAll(keepingCapacity: true)
        commandState = merged

        if let modified = pendingModified {
            isModified = modified
            pendingModified = nil
        }
    }

    func state(forUnoShortName name: String) -> String? {
        pendingCommandState[name] ?? commandState[name]
    }

    func isChecked(_ unoShortName: String) -> Bool {
        state(forUnoShortName: unoShortName) == "true"
    }

    func isEnabled(_ unoShortName: String) -> Bool {
        guard let state = state(forUnoShortName: unoShortName) else { return true }
        return state != "disabled"
    }
}
