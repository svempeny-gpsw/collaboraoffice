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

/// Native SwiftUI ribbon shell for document operations. Mirrors the 9-tab
/// COOL notebookbar (Home/Insert/Layout/References/Review/Format/Form/View/Help).
///
/// Confidence note: buttons wired to well-documented, stable UNO commands
/// (clipboard, font, paragraph, alignment, styles, footnote/endnote, word
/// count, spelling, comments, track changes, dialogs) are high confidence.
/// Buttons for newer/less common surfaces (Form content controls, Theme,
/// object Wrap/Align/Arrange, some Layout dialogs) use best-effort UNO
/// command names and are flagged inline — verify against a COOL debug log
/// (Safari Web Inspector on the WKWebView) if one turns out to be a no-op.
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
        ScrollView(.horizontal, showsIndicators: false) {
            HStack(spacing: 10) {
                switch stateManager.ribbonTab {
                case .home: homeCommands
                case .insert: insertCommands
                case .layout: layoutCommands
                case .references: referencesCommands
                case .review: reviewCommands
                case .format: formatCommands
                case .form: formCommands
                case .view: viewCommands
                case .help: helpCommands
                }
                Spacer(minLength: 8)
                sidebarButton
            }
            .padding(.horizontal, 12)
            .padding(.vertical, 6)
        }
    }

    // MARK: - Home

    private var homeCommands: some View {
        HStack(spacing: 10) {
            group {
                toolButton(systemName: "doc.on.clipboard", help: "Paste", uno: ".uno:Paste")
                toolButton(systemName: "scissors", help: "Cut", uno: ".uno:Cut")
                toolButton(systemName: "doc.on.doc", help: "Copy", uno: ".uno:Copy")
                toolButton(systemName: "paintbrush", help: "Clone Formatting", uno: ".uno:FormatPaintbrush")
            }

            group {
                fontNamePicker()
                fontSizePicker()
                toolButton(systemName: "textformat.size.larger", help: "Grow Font", uno: ".uno:Grow")
                toolButton(systemName: "textformat.size.smaller", help: "Shrink Font", uno: ".uno:Shrink")
            }

            group {
                toggleButton(systemName: "bold", help: "Bold", shortName: "Bold", uno: ".uno:Bold")
                toggleButton(systemName: "italic", help: "Italic", shortName: "Italic", uno: ".uno:Italic")
                toggleButton(systemName: "underline", help: "Underline", shortName: "Underline", uno: ".uno:Underline")
                toggleButton(systemName: "strikethrough", help: "Strikethrough", shortName: "Strikeout", uno: ".uno:Strikeout")
                toolButton(systemName: "textformat.subscript", help: "Subscript", uno: ".uno:SubScript")
                toolButton(systemName: "textformat.superscript", help: "Superscript", uno: ".uno:SuperScript")
                colorMenu(systemImage: "highlighter", help: "Highlight Color", prefix: "highlight:")
                colorMenu(systemImage: "character", help: "Font Color", prefix: "fontcolor:")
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
                toolButton(systemName: "list.bullet", help: "Bullets", uno: ".uno:DefaultBullet")
                toolButton(systemName: "list.number", help: "Numbering", uno: ".uno:DefaultNumbering")
                toolButton(systemName: "increase.indent", help: "Increase Indent", uno: ".uno:IncrementIndent")
                toolButton(systemName: "decrease.indent", help: "Decrease Indent", uno: ".uno:DecrementIndent")
            }

            group {
                styleChip("Default", command: "style:Default Paragraph Style")
                styleChip("Body Text", command: "style:Text Body")
                styleChip("Heading 1", command: "style:Heading 1")
                styleChip("Heading 2", command: "style:Heading 2")
                styleChip("Title", command: "style:Title")
                styleChip("Subtitle", command: "style:Subtitle")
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

            bigButton("Search", systemImage: "magnifyingglass", help: "Find & Replace", command: ".uno:SearchDialog")
        }
    }

    // MARK: - Insert
    // Not captured in the reference recording (Insert tab wasn't clicked in
    // that session) — this is the standard LO Writer Insert set.

    private var insertCommands: some View {
        HStack(spacing: 10) {
            group {
                bigButton("Image", systemImage: "photo", help: "Insert Image", command: ".uno:InsertGraphic")
                bigButton("Table", systemImage: "table", help: "Insert Table", command: ".uno:InsertTable")
                bigButton("Text Box", systemImage: "textbox", help: "Insert Text Box", command: ".uno:InsertTextBox")
                bigButton("Shape", systemImage: "square.on.circle", help: "Insert Shape", command: ".uno:BasicShapes")
            }
            group {
                bigButton("Header/Footer", systemImage: "text.append", help: "Header & Footer",
                          command: ".uno:InsertPageHeader")
                bigButton("Page Break", systemImage: "arrow.turn.down.right", help: "Insert Page Break",
                          command: ".uno:InsertPagebreak")
                bigButton("Special Char.", systemImage: "textformat.abc", help: "Special Character",
                          command: ".uno:InsertSpecialCharacter")
            }
            group {
                toolButton(systemName: "link", help: "Insert Hyperlink", uno: ".uno:HyperlinkDialog")
                toolButton(systemName: "text.bubble", help: "Insert Comment", uno: ".uno:InsertAnnotation")
                toolButton(systemName: "bookmark", help: "Insert Bookmark", uno: ".uno:InsertBookmark")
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

    // MARK: - Layout

    private var layoutCommands: some View {
        HStack(spacing: 10) {
            group {
                menuButton("Margin", systemImage: "square.dashed.inset.filled", help: "Page Margins", options: [
                    ("Normal", ".uno:PageDialog"), ("Narrow", ".uno:PageDialog"),
                    ("Wide", ".uno:PageDialog"), ("Custom Margins…", ".uno:PageDialog")
                ])
                menuButton("Size", systemImage: "arrow.up.left.and.arrow.down.right", help: "Page Size", options: [
                    ("A4", ".uno:PageDialog"), ("Letter", ".uno:PageDialog"), ("Legal", ".uno:PageDialog")
                ])
                bigButton("Orientation", systemImage: "doc.landscape.trailing", help: "Page Orientation",
                          command: ".uno:Orientation")
                bigButton("Columns", systemImage: "rectangle.split.3x1", help: "Columns", command: ".uno:FormatColumns")
            }
            group {
                bigButton("Page Break", systemImage: "arrow.turn.down.right", help: "Insert Page Break",
                          command: ".uno:InsertPagebreak")
                bigButton("Hyphenation", systemImage: "text.word.spacing", help: "Hyphenation",
                          command: ".uno:Hyphenate")
                bigButton("Manual Break", systemImage: "arrow.turn.down.left", help: "Insert Manual Break",
                          command: ".uno:InsertBreak")
                bigButton("Line Numbering", systemImage: "list.number", help: "Line Numbering",
                          command: ".uno:LineNumberingDialog")
            }
            group {
                bigButton("Title Page", systemImage: "doc.badge.plus", help: "Title Page",
                          command: ".uno:TitlePageDialog")
                bigButton("Watermark", systemImage: "drop", help: "Watermark", command: ".uno:Watermark")
            }
            group {
                bigButton("Select All", systemImage: "selection.pin.in.out", help: "Select All",
                          command: ".uno:SelectAll")
            }
            group {
                // Wrap/Align/Arrange act on a selected object; best-effort UNO IDs.
                menuButton("Wrap", systemImage: "text.word.spacing", help: "Text Wrap", options: [
                    ("None", ".uno:WrapOff"), ("Parallel", ".uno:WrapOn"),
                    ("Before", ".uno:WrapLeft"), ("After", ".uno:WrapRight"),
                    ("Through", ".uno:WrapThrough")
                ])
                menuButton("Align", systemImage: "align.horizontal.left", help: "Align Object", options: [
                    ("Left", ".uno:ObjectAlignLeft"), ("Center", ".uno:AlignCenter"),
                    ("Right", ".uno:ObjectAlignRight"), ("Top", ".uno:AlignTop"),
                    ("Middle", ".uno:AlignMiddle"), ("Bottom", ".uno:AlignBottom")
                ])
                menuButton("Arrange", systemImage: "square.3.layers.3d", help: "Arrange Object", options: [
                    ("Bring to Front", ".uno:BringToFront"), ("Bring Forward", ".uno:BringForward"),
                    ("Send Backward", ".uno:SendBackward"), ("Send to Back", ".uno:SendToBack")
                ])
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

    // MARK: - References

    private var referencesCommands: some View {
        HStack(spacing: 10) {
            group {
                bigButton("TOC & Index", systemImage: "list.bullet.indent", help: "Table of Contents and Index",
                          command: ".uno:InsertMultiIndex")
                toolButton(systemName: "text.badge.plus", help: "Index Entry", uno: ".uno:InsertIndexesEntry")
                toolButton(systemName: "arrow.clockwise", help: "Update Index", uno: ".uno:UpdateCurIndex")
            }
            group {
                bigButton("Footnote", systemImage: "text.justify.leading", help: "Insert Footnote",
                          command: ".uno:InsertFootnote")
                bigButton("Endnote", systemImage: "text.justify.trailing", help: "Insert Endnote",
                          command: ".uno:InsertEndnote")
                toolButton(systemName: "gearshape", help: "Footnote/Endnote Settings", uno: ".uno:FootnoteDialog")
            }
            group {
                bigButton("Bookmark", systemImage: "bookmark", help: "Insert Bookmark",
                          command: ".uno:InsertBookmark")
                bigButton("Cross-reference", systemImage: "arrow.triangle.branch", help: "Cross-reference",
                          command: ".uno:InsertField:F")
            }
            group {
                toolButton(systemName: "textformat.123", help: "Field", uno: ".uno:InsertField")
            }
            bigButton("Update All", systemImage: "arrow.triangle.2.circlepath", help: "Update All Fields/Indexes",
                      command: ".uno:UpdateAll")
        }
    }

    // MARK: - Review

    private var reviewCommands: some View {
        HStack(spacing: 10) {
            group {
                bigButton("Word Count", systemImage: "textformat.123", help: "Word Count",
                          command: ".uno:WordCountDialog")
                bigButton("Thesaurus", systemImage: "book", help: "Thesaurus", command: ".uno:ThesaurusDialog")
                menuButton("Language", systemImage: "globe", help: "Set Language", options: [
                    ("English (US)", ".uno:LanguageStatus"), ("English (UK)", ".uno:LanguageStatus"),
                    ("None (Do Not Check)", ".uno:LanguageStatus"), ("More…", ".uno:LanguageStatus")
                ])
            }
            group {
                menuButton("Spelling", systemImage: "textformat.abc.dottedunderline", help: "Spelling", options: [
                    ("Spelling Options…", ".uno:SpellingAndGrammarDialog"),
                    ("Auto Spell Check", ".uno:SpellOnline")
                ])
            }
            group {
                toolButton(systemName: "text.bubble", help: "Comment", uno: ".uno:InsertAnnotation")
                uiToggleButton("Show Comments", systemImage: "bubble.left.and.bubble.right", help: "Show Comments",
                                key: "showComments", command: ".uno:ShowAnnotations")
                uiToggleButton("Resolved", systemImage: "checkmark.bubble", help: "Resolved Comments",
                                key: "showResolvedComments", command: ".uno:ShowResolvedAnnotations")
            }
            group {
                menuButton("Tracking", systemImage: "pencil.and.outline", help: "Track Changes", options: [
                    ("Record Changes", ".uno:TrackChanges"), ("Show Changes", ".uno:ShowTrackedChanges"),
                    ("Accept All", ".uno:AcceptAllTrackedChanges"), ("Reject All", ".uno:RejectAllTrackedChanges")
                ])
            }
            bigButton("Compare", systemImage: "arrow.left.arrow.right.square", help: "Compare Documents",
                      command: ".uno:CompareDocuments")
            bigButton("Accessibility", systemImage: "figure.roll", help: "Accessibility Check",
                      command: ".uno:AccessibilityCheck")
        }
    }

    // MARK: - Format

    private var formatCommands: some View {
        HStack(spacing: 10) {
            group {
                bigButton("Character", systemImage: "character", help: "Character…", command: ".uno:FontDialog")
                menuButton("Paragraph Style", systemImage: "paragraphsign", help: "Paragraph Style", options: [
                    ("Default", "style:Default Paragraph Style"), ("Text Body", "style:Text Body"),
                    ("Heading 1", "style:Heading 1"), ("Heading 2", "style:Heading 2"),
                    ("Title", "style:Title"), ("Subtitle", "style:Subtitle")
                ])
                bigButton("Paragraph", systemImage: "paragraph", help: "Paragraph…",
                          command: ".uno:ParagraphDialog")
                bigButton("Style List", systemImage: "list.bullet.rectangle", help: "Styles (F11)",
                          command: ".uno:DesignerDialog")
            }
            group {
                menuButton("Lists/Bullets", systemImage: "list.bullet", help: "Lists & Bullets", options: [
                    ("Bullets", ".uno:DefaultBullet"), ("Numbering", ".uno:DefaultNumbering"),
                    ("No List", ".uno:RemoveBullets")
                ])
                bigButton("Page Style", systemImage: "doc.plaintext", help: "Page Style", command: ".uno:PageDialog")
            }
            group {
                bigButton("Columns", systemImage: "rectangle.split.3x1", help: "Columns", command: ".uno:FormatColumns")
                bigButton("Sections", systemImage: "square.stack.3d.up", help: "Sections",
                          command: ".uno:EditRegion")
                bigButton("Line", systemImage: "line.diagonal", help: "Line…", command: ".uno:LineDialog")
            }
            group {
                bigButton("Position & Size", systemImage: "move.3d", help: "Position and Size (F4)",
                          command: ".uno:TransformDialog")
                bigButton("Heading Numbering", systemImage: "list.number", help: "Chapter Numbering",
                          command: ".uno:ChapterNumberingDialog")
            }
            group {
                bigButton("Name", systemImage: "tag", help: "Name…", command: ".uno:RenameObject")
                bigButton("Description", systemImage: "text.alignleft", help: "Description…",
                          command: ".uno:ObjectTitleDescription")
            }
            bigButton("Theme", systemImage: "paintpalette", help: "Theme", command: ".uno:ThemeDialog")
        }
    }

    // MARK: - Form
    // Content-control commands vary across LO versions — best-effort IDs.

    private var formCommands: some View {
        HStack(spacing: 10) {
            group {
                bigButton("Rich Text", systemImage: "textformat", help: "Rich Text Content Control",
                          command: ".uno:InsertContentControl")
                bigButton("Checkbox", systemImage: "checkmark.square", help: "Checkbox Content Control",
                          command: ".uno:InsertCheckboxContentControl")
                bigButton("Dropdown", systemImage: "chevron.down.square", help: "Dropdown List Content Control",
                          command: ".uno:InsertDropdownContentControl")
                bigButton("Picture", systemImage: "photo", help: "Picture Content Control",
                          command: ".uno:InsertGraphic")
                bigButton("Date", systemImage: "calendar", help: "Date Content Control",
                          command: ".uno:InsertDateContentControl")
            }
            bigButton("Properties", systemImage: "slider.horizontal.3", help: "Content Control Properties",
                      command: ".uno:ContentControlProperties")
        }
    }

    // MARK: - View

    private var viewCommands: some View {
        HStack(spacing: 10) {
            group {
                uiToggleButton("Formatting Marks", systemImage: "paragraphsign", help: "Formatting Marks",
                                key: "formattingMarks", command: ".uno:FormattingMarks")
                uiToggleButton("Boundaries", systemImage: "square.dashed", help: "Text Boundaries",
                                key: "boundaries", command: ".uno:TextBoundaries")
                menuButton("Zoom", systemImage: "loupe", help: "Zoom", options: [
                    ("50%", "zoom:50"), ("75%", "zoom:75"), ("100%", "zoom:100"),
                    ("125%", "zoom:125"), ("150%", "zoom:150"), ("200%", "zoom:200")
                ])
            }
            group {
                uiToggleButton("Compact View", systemImage: "rectangle.compress.vertical", help: "Compact View",
                                key: "compactView")
                uiToggleButton("Multi Page", systemImage: "rectangle.grid.2x2", help: "Multi Page View",
                                key: "multiPageView")
                uiToggleButton("Collapse Tabs", systemImage: "chevron.up.chevron.down", help: "Collapse Tabs",
                                key: "collapseTabs")
            }
            group {
                bigButton("Navigator", systemImage: "sidebar.left", help: "Navigator (F5)", command: ".uno:Navigator")
                uiCheckboxRow("Ruler", key: "ruler")
                uiCheckboxRow("Status Bar", key: "statusBar")
            }
            group {
                bigButton("Sidebar", systemImage: "sidebar.right", help: "Toggle Sidebar", command: "__sidebar__")
                uiToggleButton("AI Assistant", systemImage: "sparkles", help: "AI Assistant", key: "aiAssistant")
            }
            group {
                uiToggleButton("Dark Mode", systemImage: "moon", help: "Dark Mode", key: "darkMode")
                uiToggleButton("Invert Background", systemImage: "circle.righthalf.filled",
                                help: "Invert Background", key: "invertBackground")
            }
        }
    }

    // MARK: - Help

    private var helpCommands: some View {
        HStack(spacing: 10) {
            group {
                bigButton("Online Help", systemImage: "questionmark.circle", help: "Online Help",
                          command: ".uno:HelpIndex")
                bigButton("Shortcuts", systemImage: "keyboard", help: "Keyboard Shortcuts",
                          command: ".uno:HelpIndex")
                bigButton("Forum", systemImage: "bubble.left.and.bubble.right", help: "Community Forum",
                          command: ".uno:HelpIndex")
                bigButton("Report Issue", systemImage: "exclamationmark.triangle", help: "Report an Issue",
                          command: ".uno:HelpIndex")
                bigButton("Latest Updates", systemImage: "arrow.down.circle", help: "Latest Updates",
                          command: ".uno:HelpIndex")
            }
            group {
                bigButton("Screen Reading", systemImage: "person.wave.2", help: "Screen Reading",
                          command: ".uno:AccessibilityCheck")
                bigButton("Accessibility", systemImage: "figure.roll", help: "Accessibility Check",
                          command: ".uno:AccessibilityCheck")
            }
            bigButton("About", systemImage: "info.circle", help: "About", command: ".uno:About")
        }
    }

    // MARK: - Shared chrome

    private var sidebarButton: some View {
        Button(action: onToggleSidebar) {
            Image(systemName: "sidebar.right")
                .font(.system(size: 14))
                .frame(width: 28, height: 24)
                .background(
                    stateManager.isSidebarVisible
                        ? Color(NSColor.selectedControlColor).opacity(0.45)
                        : Color.clear
                )
                .cornerRadius(4)
        }
        .buttonStyle(.borderless)
        .help("Toggle Sidebar")
    }

    // MARK: - Building blocks

    private func group<Content: View>(@ViewBuilder content: () -> Content) -> some View {
        HStack(spacing: 4) {
            content()
        }
        .padding(.trailing, 6)
        .overlay(alignment: .trailing) {
            Divider().frame(height: 30)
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

    private func styleChip(_ title: String, command: String) -> some View {
        Button(title) { onCommand(command) }
            .buttonStyle(.bordered)
            .font(.system(size: 11))
    }

    /// Large icon-over-label ribbon button (matches the notebookbar's big
    /// single-fire buttons: Page Break, Watermark, Word Count, …).
    private func bigButton(_ title: String, systemImage: String, help: String, command: String) -> some View {
        Button(action: {
            if command == "__sidebar__" {
                onToggleSidebar()
            } else {
                onCommand(command)
            }
        }) {
            VStack(spacing: 2) {
                Image(systemName: systemImage).font(.system(size: 15))
                Text(title).font(.system(size: 9)).lineLimit(1)
            }
            .frame(width: 58, height: 38)
        }
        .buttonStyle(.borderless)
        .help(help)
    }

    /// Same visual shape as `bigButton`, but tracks a local (non-UNO) native
    /// toggle in StateManager.uiToggles, optionally also firing a best-effort
    /// UNO/COOL command.
    private func uiToggleButton(_ title: String, systemImage: String, help: String,
                                 key: String, command: String? = nil) -> some View {
        let checked = stateManager.isUIToggled(key)
        return Button(action: {
            stateManager.toggleUI(key)
            if let command { onCommand(command) }
        }) {
            VStack(spacing: 2) {
                Image(systemName: systemImage).font(.system(size: 15))
                Text(title).font(.system(size: 9)).lineLimit(1)
            }
            .frame(width: 58, height: 38)
            .background(checked ? Color(NSColor.selectedControlColor).opacity(0.45) : Color.clear)
            .cornerRadius(4)
        }
        .buttonStyle(.borderless)
        .help(help)
    }

    /// Checkbox + label row (Ruler, Status Bar in the View tab).
    private func uiCheckboxRow(_ title: String, key: String) -> some View {
        let checked = stateManager.isUIToggled(key)
        return Button(action: { stateManager.toggleUI(key) }) {
            HStack(spacing: 4) {
                Image(systemName: checked ? "checkmark.square.fill" : "square")
                    .foregroundColor(checked ? .accentColor : .secondary)
                Text(title).font(.system(size: 11))
            }
        }
        .buttonStyle(.plain)
    }

    /// Dropdown ribbon button: icon + label, opens a Menu of (label, command) options.
    private func menuButton(_ title: String, systemImage: String, help: String,
                             options: [(String, String)]) -> some View {
        Menu {
            ForEach(options, id: \.0) { (label, command) in
                Button(label) { onCommand(command) }
            }
        } label: {
            VStack(spacing: 2) {
                Image(systemName: systemImage).font(.system(size: 15))
                Text(title).font(.system(size: 9)).lineLimit(1)
            }
            .frame(width: 58, height: 38)
        }
        .menuStyle(.borderlessButton)
        .help(help)
    }

    /// Font family picker; shows the live CharFontName state when known.
    private func fontNamePicker() -> some View {
        let current = stateManager.state(forUnoShortName: "CharFontName") ?? "Font"
        let fonts = ["Liberation Sans", "Liberation Serif", "Noto Sans", "Arial", "Calibri",
                     "Times New Roman", "Courier New"]
        return Menu {
            ForEach(fonts, id: \.self) { name in
                Button(name) { onCommand("font:" + name) }
            }
        } label: {
            Text(current)
                .font(.system(size: 11))
                .lineLimit(1)
                .frame(width: 110, alignment: .leading)
        }
        .menuStyle(.borderlessButton)
        .frame(width: 120)
        .help("Font Name")
    }

    /// Font size picker; shows the live FontHeight state when known.
    private func fontSizePicker() -> some View {
        let current = stateManager.state(forUnoShortName: "FontHeight") ?? "–"
        let sizes = ["8", "9", "10", "10.5", "11", "12", "14", "16", "18", "20", "24", "28", "36", "48", "72"]
        return Menu {
            ForEach(sizes, id: \.self) { size in
                Button(size) { onCommand("fontsize:" + size) }
            }
        } label: {
            Text(current)
                .font(.system(size: 11))
                .frame(width: 30, alignment: .leading)
        }
        .menuStyle(.borderlessButton)
        .frame(width: 40)
        .help("Font Size")
    }

    /// Preset color palette for font/highlight color. Sends 6-digit hex via
    /// `onCommand(prefix + hex)` (routed through DocumentCommandBridge's
    /// "fontcolor:"/"highlight:" handlers).
    private func colorMenu(systemImage: String, help: String, prefix: String) -> some View {
        let palette: [(String, String)] = [
            ("Black", "000000"), ("Dark Gray", "666666"), ("Gray", "999999"),
            ("Red", "E53935"), ("Orange", "FB8C00"), ("Yellow", "FDD835"),
            ("Green", "43A047"), ("Teal", "00897B"), ("Blue", "1E88E5"),
            ("Purple", "8E24AA"), ("White", "FFFFFF")
        ]
        return Menu {
            ForEach(palette, id: \.0) { (name, hex) in
                Button(name) { onCommand(prefix + hex) }
            }
        } label: {
            Image(systemName: systemImage)
                .font(.system(size: 14))
                .frame(width: 28, height: 24)
        }
        .menuStyle(.borderlessButton)
        .help(help)
    }
}

#Preview {
    SwiftUIToolbar(
        onCommand: { print($0) },
        onToggleSidebar: {},
        stateManager: StateManager()
    )
    .frame(width: 900, height: 72)
}
