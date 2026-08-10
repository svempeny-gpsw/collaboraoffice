/*
 * Copyright the Collabora Online contributors.
 *
 * SPDX-License-Identifier: MPL-2.0
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/.
 */

import Foundation
import WebKit

/// Single path for native → engine client messages (UNO and raw COOL protocol).
///
/// UNO commands are written straight onto the FakeWebSocket fd via
/// `COWrapper.handleMessage`, matching what `app.socket.sendMessage('uno …')`
/// would do after `FakeWebSocket.send` → `postMobileMessage`. That avoids
/// speculative multi-fallback `evaluateJavaScript` and stays on the main
/// thread only for WebView-side helpers (chrome hide, sidebar toggle).
final class DocumentCommandBridge {
    weak var document: Document?
    weak var webView: WKWebView?
    weak var stateManager: StateManager?

    /// Normalize to `.uno:Command` form expected by the protocol.
    static func normalizeUno(_ command: String) -> String {
        if command.hasPrefix(".uno:") {
            return command
        }
        if command.hasPrefix("uno ") {
            return normalizeUno(String(command.dropFirst(4)))
        }
        return ".uno:" + command
    }

    /// Send a UNO command to the document engine.
    func sendUno(_ command: String) {
        // StyleApply helper: "style:Heading 1" → proper JSON payload.
        if command.hasPrefix("style:") {
            applyParagraphStyle(String(command.dropFirst("style:".count)))
            return
        }

        let uno = Self.normalizeUno(command)

        // Native-owned actions: do not forward to the engine as raw UNO.
        switch uno {
        case ".uno:Open":
            NSDocumentController.shared.openDocument(nil)
            return
        case ".uno:SaveAs":
            document?.saveAs(nil)
            return
        case ".uno:Print":
            if let document {
                document.printDocument(nil)
            }
            return
        default:
            break
        }

        guard let document else {
            COWrapper.LOG_ERR("DocumentCommandBridge.sendUno: no document")
            return
        }

        stateManager?.updateStatus("Executing: \(uno)")
        let message = "uno " + uno
        let send = { [weak self] in
            COWrapper.handleMessage(with: document, message: message)
            self?.stateManager?.updateStatus("Ready")
        }
        if Thread.isMainThread {
            send()
        } else {
            DispatchQueue.main.async(execute: send)
        }
    }

    /// Apply a paragraph style via `.uno:StyleApply` JSON args.
    func applyParagraphStyle(_ styleName: String, family: String = "ParagraphStyles") {
        let escapedStyle = styleName.replacingOccurrences(of: "\\", with: "\\\\")
            .replacingOccurrences(of: "\"", with: "\\\"")
        let escapedFamily = family.replacingOccurrences(of: "\\", with: "\\\\")
            .replacingOccurrences(of: "\"", with: "\\\"")
        let json = "{\"Style\":{\"type\":\"string\",\"value\":\"\(escapedStyle)\"}," +
            "\"FamilyName\":{\"type\":\"string\",\"value\":\"\(escapedFamily)\"}}"
        sendRawClientMessage("uno .uno:StyleApply " + json)
    }

    /// Forward an arbitrary client protocol message (tile, load, clientzoom, …).
    func sendRawClientMessage(_ msg: String) {
        guard let document else {
            COWrapper.LOG_ERR("DocumentCommandBridge.sendRawClientMessage: no document")
            return
        }
        let send = {
            COWrapper.handleMessage(with: document, message: msg)
        }
        if Thread.isMainThread {
            send()
        } else {
            DispatchQueue.main.async(execute: send)
        }
    }

    /// Evaluate JavaScript on the document WebView (main thread only).
    func evaluateJavaScript(_ script: String, completion: ((Any?, Error?) -> Void)? = nil) {
        let run = { [weak self] in
            guard let webView = self?.webView else {
                completion?(nil, nil)
                return
            }
            webView.evaluateJavaScript(script, completionHandler: completion)
        }
        if Thread.isMainThread {
            run()
        } else {
            DispatchQueue.main.async(execute: run)
        }
    }

    /// Hide COOL notebookbar / menubar / status bar / HTML sidebar so the WebView is canvas-first.
    func hideCoolChrome() {
        // Prefer engine hide so layout recalculates; CSS is the hard guarantee.
        sendRawClientMessage("uno .uno:SidebarHide")
        let script = """
        (function() {
          try {
            var ui = window.app && window.app.map && window.app.map.uiManager;
            if (ui) {
              if (typeof ui.removeNotebookbarUI === 'function') ui.removeNotebookbarUI();
              if (typeof ui.hideMenubar === 'function') ui.hideMenubar();
              if (typeof ui.hideStatusBar === 'function') ui.hideStatusBar(true);
            }
            var map = window.app && window.app.map;
            if (map && map.sidebar && typeof map.sidebar.closeSidebar === 'function') {
              map.sidebar.closeSidebar();
            }
            var hide = function(sel) {
              document.querySelectorAll(sel).forEach(function(el) {
                el.style.display = 'none';
              });
            };
            hide('#toolbar-up');
            hide('#toolbar-down');
            hide('.notebookbar-tabs-container');
            hide('.notebookbar');
            hide('#main-menu');
            hide('#document-header');
            hide('#sidebar-dock-wrapper');
            hide('#navigator-dock-wrapper');
            hide('#quickfind-dock-wrapper');
            var style = document.getElementById('coda-native-shell-css');
            if (!style) {
              style = document.createElement('style');
              style.id = 'coda-native-shell-css';
              style.textContent = [
                '#toolbar-up, #toolbar-down, .notebookbar, .notebookbar-tabs-container,',
                '#main-menu, #document-header, #menubar, .main-nav, #toolbar-wrapper',
                '{ display: none !important; }',
                '#sidebar-dock-wrapper, #navigator-dock-wrapper, #quickfind-dock-wrapper,',
                '#sidebar-panel, #navigator-panel, #quickfind-panel',
                '{ display: none !important; width: 0 !important; min-width: 0 !important; }'
              ].join(' ');
              document.documentElement.appendChild(style);
            }
            // Force document container to reclaim width after dock hide.
            var doc = document.getElementById('document-container');
            if (doc) { doc.style.marginRight = '0'; doc.style.width = '100%'; }
            if (window.app && window.app.map && typeof window.app.map.invalidateSize === 'function') {
              window.app.map.invalidateSize();
            }
          } catch (e) {
            console.warn('coda hideCoolChrome:', e);
          }
        })();
        """
        evaluateJavaScript(script)
    }

    /// Toggle the native Style sidebar (COOL HTML sidebar stays suppressed).
    func toggleSidebar() {
        stateManager?.toggleSidebarVisible()
        // Keep the HTML dock suppressed whenever we toggle.
        sendRawClientMessage("uno .uno:SidebarHide")
        evaluateJavaScript("""
        (function(){
          var w = document.getElementById('sidebar-dock-wrapper');
          if (w) { w.classList.remove('visible','coreBased'); w.style.display='none'; }
          if (window.app && window.app.map && window.app.map.sidebar &&
              typeof window.app.map.sidebar.closeSidebar === 'function') {
            window.app.map.sidebar.closeSidebar();
          }
          if (window.app && window.app.map && typeof window.app.map.invalidateSize === 'function') {
            window.app.map.invalidateSize();
          }
        })();
        """)
    }

    /// Best-effort zoom level from the map (fraction → percent).
    func refreshZoomFromWebView() {
        let script = """
        (function() {
          try {
            var map = window.app && window.app.map;
            if (!map || typeof map.getZoom !== 'function') return null;
            return Math.round(map.getZoom() * 100);
          } catch (e) { return null; }
        })();
        """
        evaluateJavaScript(script) { [weak self] result, _ in
            if let zoom = result as? Int {
                self?.stateManager?.setZoomPercent(zoom)
            } else if let zoom = result as? Double {
                self?.stateManager?.setZoomPercent(Int(zoom))
            }
        }
    }

    /// Best-effort document type string from the map (`text`, `spreadsheet`, …).
    func refreshDocTypeFromWebView() {
        let script = """
        (function() {
          try {
            var map = window.app && window.app.map;
            if (!map || typeof map.getDocType !== 'function') return null;
            return map.getDocType();
          } catch (e) { return null; }
        })();
        """
        evaluateJavaScript(script) { [weak self] result, _ in
            if let docType = result as? String {
                self?.stateManager?.setDocType(docType)
            }
        }
    }
}
