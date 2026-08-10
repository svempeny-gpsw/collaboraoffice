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

struct StatusBarView: View {
    @ObservedObject var stateManager: StateManager
    
    var body: some View {
        HStack {
            if stateManager.isLoading {
                ProgressView()
                    .controlSize(.small)
            }
            
            Text(stateManager.statusMessage)
                .font(.caption)
                .foregroundColor(.secondary)
            
            Spacer()
            
            // Document info
            if let url = stateManager.documentURL {
                Text(url.lastPathComponent)
                    .font(.caption)
                    .foregroundColor(.secondary)
            } else {
                Text("No document")
                    .font(.caption)
                    .foregroundColor(.secondary)
            }
        }
        .padding(.horizontal, 16)
        .padding(.vertical, 6)
        .background(Color(NSColor.controlBackgroundColor))
    }
}

#Preview {
    StatusBarView(stateManager: StateManager())
}
