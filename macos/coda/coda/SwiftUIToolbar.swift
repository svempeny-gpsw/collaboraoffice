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

/// Native SwiftUI toolbar for document operations
struct SwiftUIToolbar: View {
    let onCommand: (String) -> Void
    let stateManager: StateManager
    
    var body: some View {
        HStack(spacing: 12) {
            // File operations
            Button(action: { onCommand(".uno:Save") }) {
                Image(systemName: "square.and.arrow.down")
                    .font(.system(size: 16))
            }
            .help("Save")
            
            Button(action: { onCommand(".uno:Open") }) {
                Image(systemName: "folder")
                    .font(.system(size: 16))
            }
            .help("Open")
            
            Divider()
                .frame(height: 20)
            
            // Edit operations
            Button(action: { onCommand(".uno:Undo") }) {
                Image(systemName: "arrow.uturn.backward")
                    .font(.system(size: 16))
            }
            .help("Undo")
            
            Button(action: { onCommand(".uno:Redo") }) {
                Image(systemName: "arrow.uturn.forward")
                    .font(.system(size: 16))
            }
            .help("Redo")
            
            Divider()
                .frame(height: 20)
            
            // Text formatting
            Button(action: { onCommand(".uno:Bold") }) {
                Image(systemName: "bold")
                    .font(.system(size: 16))
            }
            .help("Bold")
            
            Button(action: { onCommand(".uno:Italic") }) {
                Image(systemName: "italic")
                    .font(.system(size: 16))
            }
            .help("Italic")
            
            Button(action: { onCommand(".uno:Underline") }) {
                Image(systemName: "underline")
                    .font(.system(size: 16))
            }
            .help("Underline")
            
            Divider()
                .frame(height: 20)
            
            // Alignment
            Button(action: { onCommand(".uno:LeftPara") }) {
                Image(systemName: "text.alignleft")
                    .font(.system(size: 16))
            }
            .help("Align Left")
            
            Button(action: { onCommand(".uno:CenterPara") }) {
                Image(systemName: "text.aligncenter")
                    .font(.system(size: 16))
            }
            .help("Center")
            
            Button(action: { onCommand(".uno:RightPara") }) {
                Image(systemName: "text.alignright")
                    .font(.system(size: 16))
            }
            .help("Align Right")
            
            Spacer()
            
            // Status indicator with state
            HStack(spacing: 8) {
                if stateManager.isLoading {
                    ProgressView()
                        .controlSize(.small)
                }
                Text(stateManager.statusMessage)
                    .font(.caption)
                    .foregroundColor(.secondary)
            }
        }
        .padding(.horizontal, 12)
        .padding(.vertical, 8)
        .background(Color(NSColor.controlBackgroundColor))
    }
}

#Preview {
    SwiftUIToolbar(
        onCommand: { print($0) },
        stateManager: StateManager()
    )
    .frame(width: 600, height: 50)
}
