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

/// Native SwiftUI ribbon shell for document operations.
struct SwiftUIToolbar: View {
    let onCommand: (String) -> Void
    let onToggleSidebar: () -> Void
    @ObservedObject var stateManager: StateManager

    var body: some View {
        VStack(spacing: 0) {
            tabBar
            Divider()
            commandBar
        }
        .background(Color(NSColor.controlBackgroundColor))
    }

    private var tabBar: some View {
        HStack(spacing: 4) {
            ForEach(StateManager.RibbonTab.allCases) { tab in
                Button {
                    stateManager.setRibbonTab(tab)
                } label: {
                    Text(tab.title)
                        .font(.system(size: 12, weight: stateManager.ribbonTab == tab ? .semibold : .regular))
                        .padding(.horizontal, 10)
                        .padding(.vertical, 4)
                        .background(
                            stateManager.ribbonTab == tab
                                ? Color(NSColor.selectedControlColor).opacity(0.35)
                                : Color.clear
                        )
                        .cornerRadius(4)
                }
                .buttonStyle(.plain)
            }
            Spacer()
            if stateManager.isLoading {
                ProgressView()
                    .controlSize(.small)
            }
        }
        .padding(.horizontal, 10)
        .padding(.top, 4)
        .padding(.bottom, 2)
    }

    @ViewBuilder
    private var commandBar: some View {
        HStack(spacing: 10) {
            switch stateManager.ribbonTab {
            case .home:
                homeCommands
            case .insert:
                insertCommands
            case .layout:
                layoutCommands
            case .references:
                layoutCommands
            case .review:
                layoutCommands
            case .view:
                layoutCommands
            }
            Spacer()
            sidebarButton
        }
        .padding(.horizontal, 12)
        .padding(.vertical, 6)
    }

    private var homeCommands: some View {
        HStack(spacing: 10) {
            group {
                toolButton(systemName: "square.and.arrow.down", help: "Save", uno: ".uno:Save")
                toolButton(systemName: "arrow.uturn.backward", help: "Undo", uno: ".uno:Undo")
                toolButton(systemName: "arrow.uturn.forward", help: "Redo", uno: ".uno:Redo")
            }

            group {
                toggleButton(systemName: "bold", help: "Bold", shortName: "Bold", uno: ".uno:Bold")
                toggleButton(systemName: "italic", help: "Italic", shortName: "Italic", uno: ".uno:Italic")
                toggleButton(systemName: "underline", help: "Underline", shortName: "Underline", uno: ".uno:Underline")
            }

            group {
                toggleButton(systemName: "text.alignleft", help: "Align Left",
                             shortName: "AlignLeft", uno: ".uno:AlignLeft")
                toggleButton(systemName: "text.aligncenter", help: "Center",
                             shortName: "AlignHorizontalCenter", uno: ".uno:AlignHorizontalCenter")
                toggleButton(systemName: "text.alignright", help: "Align Right",
                             shortName: "AlignRight", uno: ".uno:AlignRight")
                toggleButton(systemName: "text.justify", help: "Justify",
                             shortName: "AlignBlock", uno: ".uno:AlignBlock")
            }

            if stateManager.docType == "spreadsheet" {
                group {
                    toolButton(systemName: "function", help: "Insert Function", uno: ".uno:InsertFunction")
                    toolButton(systemName: "chart.bar", help: "Insert Chart", uno: ".uno:InsertObjectChart")
                }
            } else if stateManager.docType == "presentation" {
                group {
                    toolButton(systemName: "plus.rectangle.on.rectangle", help: "New Slide",
                               uno: ".uno:InsertPage")
                }
            }
        }
    }

    private var insertCommands: some View {
        HStack(spacing: 10) {
            group {
                toolButton(systemName: "photo", help: "Insert Image", uno: ".uno:InsertGraphic")
                toolButton(systemName: "table", help: "Insert Table", uno: ".uno:InsertTable")
                toolButton(systemName: "link", help: "Insert Hyperlink", uno: ".uno:HyperlinkDialog")
                toolButton(systemName: "text.bubble", help: "Insert Comment", uno: ".uno:InsertAnnotation")
            }
            if stateManager.docType == "text" {
                group {
                    toolButton(systemName: "text.justify.leading", help: "Insert Footnote",
                               uno: ".uno:InsertFootnote")
                    toolButton(systemName: "text.justify.trailing", help: "Insert Endnote",
                               uno: ".uno:InsertEndnote")
                }
            }
        }
    }

    private var layoutCommands: some View {
        HStack(spacing: 10) {
            group {
                toolButton(systemName: "doc.landscape.trailing",
                           help: "Page Orientation", uno: ".uno:Orientation")
                toolButton(systemName: "doc.plaintext", help: "Page Format", uno: ".uno:PageDialog")
                toolButton(systemName: "rectangle.split.3x1", help: "Columns", uno: ".uno:FormatColumns")
            }
            if stateManager.docType == "spreadsheet" {
                group {
                    toolButton(systemName: "arrow.up.and.down.text.horizontal", help: "Row Height",
                               uno: ".uno:RowHeight")
                    toolButton(systemName: "arrow.left.and.right.square", help: "Column Width",
                               uno: ".uno:ColumnWidth")
                }
            }
        }
    }

    private var sidebarButton: some View {
        Button(action: onToggleSidebar) {
            Image(systemName: "sidebar.right")
                .font(.system(size: 14))
                .frame(width: 28, height: 24)
        }
        .buttonStyle(.borderless)
        .help("Toggle Sidebar")
    }

    private func group<Content: View>(@ViewBuilder content: () -> Content) -> some View {
        HStack(spacing: 4) {
            content()
        }
        .padding(.trailing, 6)
        .overlay(alignment: .trailing) {
            Divider().frame(height: 18)
        }
    }

    private func toolButton(systemName: String, help: String, uno: String) -> some View {
        let short = uno.replacingOccurrences(of: ".uno:", with: "")
        return Button(action: { onCommand(uno) }) {
            Image(systemName: systemName)
                .font(.system(size: 14))
                .frame(width: 28, height: 24)
        }
        .buttonStyle(.borderless)
        .help(help)
        .disabled(!stateManager.isEnabled(short))
    }

    private func toggleButton(systemName: String, help: String, shortName: String, uno: String) -> some View {
        let checked = stateManager.isChecked(shortName)
        return Button(action: { onCommand(uno) }) {
            Image(systemName: systemName)
                .font(.system(size: 14, weight: checked ? .bold : .regular))
                .frame(width: 28, height: 24)
                .background(checked ? Color(NSColor.selectedControlColor).opacity(0.45) : Color.clear)
                .cornerRadius(4)
        }
        .buttonStyle(.borderless)
        .help(help)
        .disabled(!stateManager.isEnabled(shortName))
    }
}

#Preview {
    SwiftUIToolbar(
        onCommand: { print($0) },
        onToggleSidebar: {},
        stateManager: StateManager()
    )
    .frame(width: 720, height: 72)
}
