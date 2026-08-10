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

/// State manager for SwiftUI components in AppKit integration
class StateManager: ObservableObject {
    @Published var statusMessage: String = "Ready"
    @Published var isLoading: Bool = false
    @Published var documentURL: URL?
    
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
    
    func setDocumentURL(_ url: URL) {
        DispatchQueue.main.async {
            self.documentURL = url
        }
    }
}
