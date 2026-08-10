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
        HStack(spacing: 12) {
            if stateManager.isLoading {
                ProgressView()
                    .controlSize(.small)
            }

            Text(stateManager.statusMessage)
                .font(.caption)
                .foregroundColor(.secondary)
                .lineLimit(1)

            Spacer()

            if stateManager.isModified {
                Text("Edited")
                    .font(.caption)
                    .foregroundColor(.secondary)
            }

            Text(docTypeLabel)
                .font(.caption)
                .foregroundColor(.secondary)

            Text("\(stateManager.zoomPercent)%")
                .font(.caption.monospacedDigit())
                .foregroundColor(.secondary)
                .frame(minWidth: 40, alignment: .trailing)

            if let url = stateManager.documentURL {
                Text(url.lastPathComponent)
                    .font(.caption)
                    .foregroundColor(.secondary)
                    .lineLimit(1)
            } else {
                Text("Untitled")
                    .font(.caption)
                    .foregroundColor(.secondary)
            }
        }
        .padding(.horizontal, 16)
        .padding(.vertical, 6)
        .background(Color(NSColor.controlBackgroundColor))
    }

    private var docTypeLabel: String {
        switch stateManager.docType {
        case "spreadsheet": return "Spreadsheet"
        case "presentation": return "Presentation"
        case "drawing": return "Drawing"
        default: return "Document"
        }
    }
}

#Preview {
    StatusBarView(stateManager: StateManager())
}
