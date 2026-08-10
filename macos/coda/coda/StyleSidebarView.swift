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

    var body: some View {
        HStack(spacing: 0) {
            Rectangle()
                .fill(Color(NSColor.separatorColor))
                .frame(width: 1)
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
            }
            .buttonStyle(.borderless)
            .help("Hide Sidebar")
        }
        .padding(.horizontal, 12)
        .padding(.vertical, 10)
    }

    // MARK: - Style

    /// "style:<Name>" routes through DocumentCommandBridge.applyParagraphStyle,
    /// which builds the JSON args .uno:StyleApply actually expects. A raw
    /// ".uno:StyleApply?Style=…&FamilyName=…" query string is not a command
    /// this protocol parses, so it would silently no-op.
    private var styleSection: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text("Paragraph Style").font(.caption).foregroundColor(.secondary)
            Menu {
                Button("Default Paragraph Style") { onCommand("style:Default Paragraph Style") }
                Button("Text Body") { onCommand("style:Text Body") }
                Button("Heading 1") { onCommand("style:Heading 1") }
                Button("Heading 2") { onCommand("style:Heading 2") }
                Button("Heading 3") { onCommand("style:Heading 3") }
                Button("Title") { onCommand("style:Title") }
                Button("Subtitle") { onCommand("style:Subtitle") }
            } label: {
                Text(stateManager.state(forUnoShortName: "ParaStyle") ?? "Default Paragraph Style")
                    .font(.system(size: 12))
                    .lineLimit(1)
                    .frame(maxWidth: .infinity, alignment: .leading)
            }
            .menuStyle(.borderlessButton)
            .padding(6)
            .background(Color(NSColor.controlBackgroundColor))
            .cornerRadius(4)

            HStack(spacing: 8) {
                styleChip("Default", command: "style:Default Paragraph Style")
                styleChip("Heading 1", command: "style:Heading 1")
            }
            HStack(spacing: 8) {
                styleChip("Heading 2", command: "style:Heading 2")
                styleChip("Title", command: "style:Title")
            }
        }
    }

    // MARK: - Character

    private var characterSection: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 6) {
                Text("Font Name").font(.caption2).foregroundColor(.secondary)
                Spacer()
                Text("Size").font(.caption2).foregroundColor(.secondary)
            }
            HStack(spacing: 6) {
                fontNameMenu
                fontSizeMenu
            }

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
                colorMenu("highlighter", "Highlight Color", "highlight:")
                colorMenu("character", "Font Color", "fontcolor:")
                tool("character", "Character…", ".uno:FontDialog")
            }
        }
    }

    private var fontNameMenu: some View {
        let fonts = ["Liberation Sans", "Liberation Serif", "Noto Sans", "Arial", "Calibri",
                     "Times New Roman", "Courier New"]
        return Menu {
            ForEach(fonts, id: \.self) { name in
                Button(name) { onCommand("font:" + name) }
            }
        } label: {
            Text(stateManager.state(forUnoShortName: "CharFontName") ?? "Font")
                .font(.system(size: 11))
                .lineLimit(1)
                .frame(maxWidth: .infinity, alignment: .leading)
        }
        .menuStyle(.borderlessButton)
        .padding(4)
        .background(Color(NSColor.controlBackgroundColor))
        .cornerRadius(4)
    }

    private var fontSizeMenu: some View {
        let sizes = ["8", "9", "10", "11", "12", "14", "16", "18", "20", "24", "28", "36", "48", "72"]
        return Menu {
            ForEach(sizes, id: \.self) { size in
                Button(size) { onCommand("fontsize:" + size) }
            }
        } label: {
            Text(stateManager.state(forUnoShortName: "FontHeight") ?? "–")
                .font(.system(size: 11))
                .frame(width: 30, alignment: .leading)
        }
        .menuStyle(.borderlessButton)
        .padding(4)
        .background(Color(NSColor.controlBackgroundColor))
        .cornerRadius(4)
    }

    // MARK: - Paragraph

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

            Text("Spacing").font(.caption2).foregroundColor(.secondary)
            HStack(spacing: 16) {
                stepperField("Above", increase: ".uno:ParaspaceIncrease", decrease: ".uno:ParaspaceDecrease")
                stepperField("Below", increase: ".uno:ParaspaceIncrease", decrease: ".uno:ParaspaceDecrease")
            }

            Text("Indent").font(.caption2).foregroundColor(.secondary)
            HStack(spacing: 16) {
                stepperField("Before", increase: ".uno:IncrementIndent", decrease: ".uno:DecrementIndent")
                stepperField("After", increase: ".uno:IncrementIndent", decrease: ".uno:DecrementIndent")
            }

            HStack(spacing: 6) {
                tool("paragraph", "Paragraph…", ".uno:ParagraphDialog")
            }
        }
    }

    /// Increment/decrement stepper matching the video's Above/Below/Before/After
    /// controls. Uses the documented step commands rather than a free-entry
    /// metric value (the exact .uno argument shape for direct cm/inch entry
    /// isn't verifiable without a live LOKit session).
    private func stepperField(_ label: String, increase: String, decrease: String) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(label).font(.caption2).foregroundColor(.secondary)
            HStack(spacing: 4) {
                Button { onCommand(decrease) } label: {
                    Image(systemName: "minus").font(.system(size: 9))
                }
                .buttonStyle(.bordered)
                Button { onCommand(increase) } label: {
                    Image(systemName: "plus").font(.system(size: 9))
                }
                .buttonStyle(.bordered)
            }
        }
    }

    private func colorMenu(_ systemName: String, _ help: String, _ prefix: String) -> some View {
        let palette: [(String, String)] = [
            ("Black", "000000"), ("Gray", "999999"), ("Red", "E53935"), ("Orange", "FB8C00"),
            ("Yellow", "FDD835"), ("Green", "43A047"), ("Blue", "1E88E5"), ("Purple", "8E24AA"),
            ("White", "FFFFFF")
        ]
        return Menu {
            ForEach(palette, id: \.0) { (name, hex) in
                Button(name) { onCommand(prefix + hex) }
            }
        } label: {
            Image(systemName: systemName)
                .frame(width: 28, height: 24)
        }
        .menuStyle(.borderlessButton)
        .help(help)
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

    private func styleChip(_ title: String, command: String) -> some View {
        Button(title) { onCommand(command) }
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
        .frame(width: 280, height: 700)
}
