/*
 * Copyright the Collabora Online contributors.
 *
 * SPDX-License-Identifier: MPL-2.0
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/.
 */

import Cocoa
import WebKit

/// The structure we expect in the COMMANDSTATECHANGED payload.
struct CommandStateChange: Decodable {
    let commandName: String
    let state: String
}

/// The structure we expect in the COMMANDRESULT payload.
struct CommandResult: Decodable {
    let commandName: String
    let success: Bool?
    let wasModified: Bool?
}

/// Window controller that manages the document window & menus
class WindowController: NSWindowController, NSMenuItemValidation {

    /// Track menu states here, to be able to show the state in the menu
    var commandState: [String: String] = [:]

    private var formatMenuInstalled = false

    override func windowDidLoad() {
        super.windowDidLoad()
        installFormatMenuIfNeeded()
    }

    /// Remember the new command state value as provided by JS.
    func handleCommandStateChange(_ stateChange: CommandStateChange) {
        // extract the command name from the ".uno:CommandName" form
        let unoCommmandName = stateChange.commandName
        guard let colon = unoCommmandName.firstIndex(of: ":") else { return }
        let commandName = unoCommmandName[unoCommmandName.index(after: colon)...]

        // store it
        commandState[String(commandName)] = stateChange.state
    }

    private var viewController: ViewController? {
        contentViewController as? ViewController
    }

    private func installFormatMenuIfNeeded() {
        guard !formatMenuInstalled else { return }
        formatMenuInstalled = true

        guard let mainMenu = NSApp.mainMenu else { return }

        // Point View > Show Sidebar at the native toggle (COOL sidebar).
        if let viewMenu = mainMenu.items.first(where: { $0.title == "View" })?.submenu,
           let sidebarItem = viewMenu.items.first(where: { $0.title == "Show Sidebar" }) {
            sidebarItem.action = #selector(toggleSidebar(_:))
            sidebarItem.target = nil
            // Avoid stealing Cmd+S from Save.
            sidebarItem.keyEquivalent = ""
        }

        // Avoid duplicating if another window already added Format.
        if mainMenu.items.contains(where: { $0.title == "Format" }) {
            return
        }

        let formatMenu = NSMenu(title: "Format")
        let formatItem = NSMenuItem(title: "Format", action: nil, keyEquivalent: "")
        formatItem.submenu = formatMenu

        let items: [(String, Selector?, String)] = [
            ("Bold", #selector(menuBold(_:)), "b"),
            ("Italic", #selector(menuItalic(_:)), "i"),
            ("Underline", #selector(menuUnderline(_:)), "u"),
            ("", nil, ""),
            ("Align Left", #selector(menuAlignLeft(_:)), ""),
            ("Align Center", #selector(menuAlignCenter(_:)), ""),
            ("Align Right", #selector(menuAlignRight(_:)), ""),
            ("Justify", #selector(menuAlignJustify(_:)), ""),
        ]

        for (title, action, key) in items {
            if title.isEmpty {
                formatMenu.addItem(.separator())
                continue
            }
            let item = NSMenuItem(title: title, action: action, keyEquivalent: key)
            if !key.isEmpty {
                item.keyEquivalentModifierMask = [.command]
            }
            item.target = nil // first responder chain → ViewController / WindowController
            formatMenu.addItem(item)
        }

        // Insert before Window menu when possible.
        if let windowIndex = mainMenu.items.firstIndex(where: { $0.title == "Window" }) {
            mainMenu.insertItem(formatItem, at: windowIndex)
        } else {
            mainMenu.addItem(formatItem)
        }
    }

    private func sendUno(_ command: String) {
        viewController?.dispatchUNOCommand(command)
    }

    @objc func menuBold(_ sender: Any?) { sendUno(".uno:Bold") }
    @objc func menuItalic(_ sender: Any?) { sendUno(".uno:Italic") }
    @objc func menuUnderline(_ sender: Any?) { sendUno(".uno:Underline") }
    @objc func menuAlignLeft(_ sender: Any?) { sendUno(".uno:AlignLeft") }
    @objc func menuAlignCenter(_ sender: Any?) { sendUno(".uno:AlignHorizontalCenter") }
    @objc func menuAlignRight(_ sender: Any?) { sendUno(".uno:AlignRight") }
    @objc func menuAlignJustify(_ sender: Any?) { sendUno(".uno:AlignBlock") }

    @objc func undo(_ sender: Any?) { sendUno(".uno:Undo") }
    @objc func redo(_ sender: Any?) { sendUno(".uno:Redo") }

    @objc func toggleSidebar(_ sender: Any?) {
        viewController?.commandBridge.toggleSidebar()
    }

    func validateMenuItem(_ menuItem: NSMenuItem) -> Bool {
        let action = menuItem.action
        let mapping: [Selector: (String, Bool)] = [
            #selector(menuBold(_:)): ("Bold", true),
            #selector(menuItalic(_:)): ("Italic", true),
            #selector(menuUnderline(_:)): ("Underline", true),
            #selector(menuAlignLeft(_:)): ("AlignLeft", true),
            #selector(menuAlignCenter(_:)): ("AlignHorizontalCenter", true),
            #selector(menuAlignRight(_:)): ("AlignRight", true),
            #selector(menuAlignJustify(_:)): ("AlignBlock", true),
            #selector(undo(_:)): ("Undo", false),
            #selector(redo(_:)): ("Redo", false),
        ]

        if let action, let (name, showsState) = mapping[action] {
            let state = commandState[name]
            if showsState {
                menuItem.state = (state == "true") ? .on : .off
            }
            return state != "disabled"
        }

        if action == #selector(toggleSidebar(_:)) {
            return true
        }

        return true
    }
}

/**
 * Extend the WKWebView so that we can set the state of Cut/Copy/Paste in the macOS menu too.
 */
extension WKWebView: @retroactive NSMenuItemValidation {

    public func validateMenuItem(_ menuItem: NSMenuItem) -> Bool {
        guard let commandState = (window?.windowController as? WindowController)?.commandState else {
            return true
        }

        if menuItem.action == #selector(NSText.cut(_:)) {
            return commandState["Cut"] != "disabled"
        }
        else if menuItem.action == #selector(NSText.copy(_:)) {
            return commandState["Copy"] != "disabled"
        }
        else if menuItem.action == #selector(NSText.paste(_:)) {
            return commandState["Paste"] != "disabled"
        }

        return true
    }
}
