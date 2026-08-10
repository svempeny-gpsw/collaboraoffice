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
    /// Selected ribbon tab for Phase 4 shell (`home`, `insert`, `layout`).
    @Published var ribbonTab: RibbonTab = .home

    /// UNO short name → state string (`true` / `false` / `disabled` / …).
    @Published private(set) var commandState: [String: String] = [:]

    enum RibbonTab: String, CaseIterable, Identifiable {
        case home
        case insert
        case layout

        var id: String { rawValue }

        var title: String {
            switch self {
            case .home: return "Home"
            case .insert: return "Insert"
            case .layout: return "Layout"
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

    /// Apply a `COMMANDSTATECHANGED` payload (commandName is `.uno:Bold` form).
    func applyCommandStateChange(_ change: CommandStateChange) {
        let shortName: String
        if let colon = change.commandName.firstIndex(of: ":") {
            shortName = String(change.commandName[change.commandName.index(after: colon)...])
        } else {
            shortName = change.commandName
        }

        DispatchQueue.main.async {
            self.commandState[shortName] = change.state
            if change.commandName == ".uno:ModifiedStatus" {
                self.isModified = (change.state == "true")
            }
        }
    }

    func state(forUnoShortName name: String) -> String? {
        commandState[name]
    }

    func isChecked(_ unoShortName: String) -> Bool {
        commandState[unoShortName] == "true"
    }

    func isEnabled(_ unoShortName: String) -> Bool {
        guard let state = commandState[unoShortName] else { return true }
        return state != "disabled"
    }
}
