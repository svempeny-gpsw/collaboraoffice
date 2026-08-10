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

/// Native Style / Character / Paragraph panel (replaces the COOL HTML sidebar).
struct StyleSidebarView: View {
    let onCommand: (String) -> Void
    @ObservedObject var stateManager: StateManager

    @State private var styleExpanded = true
    @State private var characterExpanded = true
    @State private var paragraphExpanded = true

    private let fontSizes: [String] = [
        "8", "9", "10", "11", "12", "14", "16", "18", "20", "24", "28", "36", "48", "72"
    ]

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            header
            Divider()
            ScrollView {
                VStack(alignment: .leading, spacing: 12) {
                    disclosure("Style", isExpanded: $styleExpanded) {
                        styleSection
                    }
                    disclosure("Character", isExpanded: $characterExpanded) {
                        characterSection
                    }
                    disclosure("Paragraph", isExpanded: $paragraphExpanded) {
                        paragraphSection
                    }
                }
                .padding(12)
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        .background(Color(NSColor.windowBackgroundColor))
    }

    private var header: some View {
        HStack {
            Text("Style")
                .font(.headline)
            Spacer()
            Button {
                stateManager.setSidebarVisible(false)
            } label: {
                Image(systemName: "sidebar.right")
                    .help("Hide Sidebar")
            }
            .buttonStyle(.borderless)
        }
        .padding(.horizontal, 12)
        .padding(.vertical, 10)
    }

    private var styleSection: some View {
        VStack(alignment: .leading, spacing: 8) {
            styleChip("Default", uno: ".uno:StyleApply?Style=Default Paragraph Style&FamilyName=ParagraphStyles")
            styleChip("Heading 1", uno: ".uno:StyleApply?Style=Heading 1&FamilyName=ParagraphStyles")
            styleChip("Heading 2", uno: ".uno:StyleApply?Style=Heading 2&FamilyName=ParagraphStyles")
            styleChip("Title", uno: ".uno:StyleApply?Style=Title&FamilyName=ParagraphStyles")
        }
    }

    private var characterSection: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 8) {
                Button("A−") { onCommand(".uno:DecrementFontSize") }
                    .help("Decrease Font Size")
                Button("A+") { onCommand(".uno:IncrementFontSize") }
                    .help("Increase Font Size")
                Spacer()
            }
            .buttonStyle(.bordered)

            LazyVGrid(columns: [GridItem(.adaptive(minimum: 32))], spacing: 6) {
                toggle("bold", "Bold", "Bold", ".uno:Bold")
                toggle("italic", "Italic", "Italic", ".uno:Italic")
                toggle("underline", "Underline", "Underline", ".uno:Underline")
                toggle("strikethrough", "Strikethrough", "Strikeout", ".uno:Strikeout")
                tool("textformat.subscript", "Subscript", ".uno:SubScript")
                tool("textformat.superscript", "Superscript", ".uno:SuperScript")
                tool("character", "Character…", ".uno:FontDialog")
            }
        }
    }

    private var paragraphSection: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 6) {
                toggle("text.alignleft", "Align Left", "AlignLeft", ".uno:AlignLeft")
                toggle("text.aligncenter", "Center", "AlignHorizontalCenter", ".uno:AlignHorizontalCenter")
                toggle("text.alignright", "Align Right", "AlignRight", ".uno:AlignRight")
                toggle("text.justify", "Justify", "AlignBlock", ".uno:AlignBlock")
            }
            HStack(spacing: 6) {
                tool("list.bullet", "Bullets", ".uno:DefaultBullet")
                tool("list.number", "Numbering", ".uno:DefaultNumbering")
                tool("increase.indent", "Increase Indent", ".uno:IncrementIndent")
                tool("decrease.indent", "Decrease Indent", ".uno:DecrementIndent")
            }
            HStack(spacing: 6) {
                tool("arrow.up.and.down.text.horizontal", "Line Spacing", ".uno:SpacePara1")
                tool("paragraph", "Paragraph…", ".uno:ParagraphDialog")
            }
        }
    }

    private func disclosure<Content: View>(_ title: String, isExpanded: Binding<Bool>,
                                           @ViewBuilder content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 8) {
            Button {
                isExpanded.wrappedValue.toggle()
            } label: {
                HStack {
                    Text(title).font(.subheadline.weight(.semibold))
                    Spacer()
                    Image(systemName: isExpanded.wrappedValue ? "chevron.down" : "chevron.right")
                        .font(.caption)
                        .foregroundColor(.secondary)
                }
            }
            .buttonStyle(.plain)
            if isExpanded.wrappedValue {
                content()
            }
        }
        .padding(8)
        .background(Color(NSColor.controlBackgroundColor))
        .cornerRadius(6)
    }

    private func styleChip(_ title: String, uno: String) -> some View {
        Button(title) { onCommand(uno) }
            .buttonStyle(.bordered)
            .frame(maxWidth: .infinity, alignment: .leading)
    }

    private func toggle(_ systemName: String, _ help: String, _ short: String, _ uno: String) -> some View {
        let on = stateManager.isChecked(short)
        return Button { onCommand(uno) } label: {
            Image(systemName: systemName)
                .frame(width: 28, height: 24)
                .background(on ? Color(NSColor.selectedControlColor).opacity(0.45) : Color.clear)
                .cornerRadius(4)
        }
        .buttonStyle(.borderless)
        .help(help)
        .disabled(!stateManager.isEnabled(short))
    }

    private func tool(_ systemName: String, _ help: String, _ uno: String) -> some View {
        Button { onCommand(uno) } label: {
            Image(systemName: systemName)
                .frame(width: 28, height: 24)
        }
        .buttonStyle(.borderless)
        .help(help)
    }
}

#Preview {
    StyleSidebarView(onCommand: { print($0) }, stateManager: StateManager())
        .frame(width: 280, height: 600)
}
