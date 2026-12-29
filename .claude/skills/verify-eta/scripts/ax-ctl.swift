// PID-targeted macOS Accessibility & Window inspection helper for verify-eta.
import ApplicationServices
import AppKit
import CoreGraphics
import Foundation

func jsonOut(_ obj: Any) {
    if let data = try? JSONSerialization.data(withJSONObject: obj, options: [.prettyPrinted, .sortedKeys]),
       let s = String(data: data, encoding: .utf8) {
        print(s)
    }
}

func fail(_ msg: String, code: Int32 = 1) -> Never {
    fputs("ax-ctl: \(msg)\n", stderr)
    exit(code)
}

func attr(_ el: AXUIElement, _ key: String) -> AnyObject? {
    var v: AnyObject?
    let err = AXUIElementCopyAttributeValue(el, key as CFString, &v)
    return err == .success ? v : nil
}

func strAttr(_ el: AXUIElement, _ key: String) -> String {
    if let s = attr(el, key) as? String { return s }
    if let n = attr(el, key) as? NSNumber { return n.stringValue }
    return ""
}

func boolAttr(_ el: AXUIElement, _ key: String) -> Bool {
    (attr(el, key) as? NSNumber)?.boolValue ?? false
}

func windowsForPid(_ pid: pid_t) -> [[String: Any]] {
    let list = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID) as? [[String: Any]] ?? []
    var out: [[String: Any]] = []
    for w in list {
        guard let owner = w[kCGWindowOwnerPID as String] as? Int, pid_t(owner) == pid else { continue }
        let layer = w[kCGWindowLayer as String] as? Int ?? 0
        let bounds = w[kCGWindowBounds as String] as? [String: Any] ?? [:]
        let width = (bounds["Width"] as? Double) ?? 0
        let height = (bounds["Height"] as? Double) ?? 0
        // layer 0: normal windows; layer 3: the floating Small Player (NSWindow.Level.floating)
        guard layer == 0 || layer == 3, width >= 50, height >= 50 else { continue }
        out.append([
            "id": w[kCGWindowNumber as String] as? Int ?? 0,
            "owner": w[kCGWindowOwnerName as String] as? String ?? "",
            "title": w[kCGWindowName as String] as? String ?? "",
            "layer": layer,
            "onscreen": (w[kCGWindowIsOnscreen as String] as? Bool) ?? true,
            "bounds": ["x": bounds["X"] ?? 0, "y": bounds["Y"] ?? 0, "width": width, "height": height]
        ])
    }
    return out
}

func walk(_ el: AXUIElement, depth: Int, maxDepth: Int, lines: inout [String]) {
    if depth > maxDepth { return }
    let role = strAttr(el, kAXRoleAttribute)
    let subrole = strAttr(el, kAXSubroleAttribute)
    let title = strAttr(el, kAXTitleAttribute)
    let desc = strAttr(el, kAXDescriptionAttribute)
    let val = strAttr(el, kAXValueAttribute)
    let ident = strAttr(el, kAXIdentifierAttribute)
    let placeholder = strAttr(el, "AXPlaceholderValue")
    let enabled = boolAttr(el, kAXEnabledAttribute)
    var parts = [role]
    if !subrole.isEmpty { parts.append("subrole=\(subrole)") }
    if !desc.isEmpty { parts.append("label=\"\(desc)\"") }
    if !title.isEmpty { parts.append("title=\"\(title)\"") }
    if !val.isEmpty {
        let short = val.count > 80 ? String(val.prefix(80)) + "..." : val
        parts.append("value=\"\(short)\"")
    }
    if !ident.isEmpty { parts.append("id=\"\(ident)\"") }
    if !placeholder.isEmpty { parts.append("placeholder=\"\(placeholder)\"") }
    if !enabled { parts.append("disabled") }
    let indent = String(repeating: "  ", count: depth)
    lines.append("\(indent)\(parts.joined(separator: " "))")
    if let children = attr(el, kAXChildrenAttribute) as? [AXUIElement] {
        for c in children { walk(c, depth: depth + 1, maxDepth: maxDepth, lines: &lines) }
    }
}

func isTextField(_ el: AXUIElement) -> Bool {
    let r = strAttr(el, kAXRoleAttribute)
    return r == "AXTextField" || r == "AXSearchField" || r == "AXTextArea" || r == "AXComboBox"
}

/// Every element whose accessibility label, title, or (for text fields) placeholder equals `label`.
func findElements(_ el: AXUIElement, label: String, role: String?, depth: Int = 0, into hits: inout [AXUIElement]) {
    if depth > 25 { return }
    let r = strAttr(el, kAXRoleAttribute)
    let d = strAttr(el, kAXDescriptionAttribute)
    let t = strAttr(el, kAXTitleAttribute)
    let p = isTextField(el) ? strAttr(el, "AXPlaceholderValue") : ""
    let roleMatch = (role == nil || role == "" || r == role)
    if roleMatch && (d == label || t == label || (!p.isEmpty && p == label)) {
        hits.append(el)
    }
    if let children = attr(el, kAXChildrenAttribute) as? [AXUIElement] {
        for c in children { findElements(c, label: label, role: role, depth: depth + 1, into: &hits) }
    }
}

/// First match in tree order (used by click).
func findElement(_ el: AXUIElement, label: String, role: String?, depth: Int = 0) -> AXUIElement? {
    var hits: [AXUIElement] = []
    findElements(el, label: label, role: role, into: &hits)
    return hits.first
}

/// Match for typing: a text field wins over a button that shares the label (the Search button vs the search field).
func findTypingTarget(_ wins: [AXUIElement], label: String) -> AXUIElement? {
    var hits: [AXUIElement] = []
    for w in wins { findElements(w, label: label, role: nil, into: &hits) }
    return hits.first(where: isTextField) ?? hits.first
}

func center(of el: AXUIElement) -> CGPoint? {
    guard let pv = attr(el, kAXPositionAttribute), let sv = attr(el, kAXSizeAttribute) else { return nil }
    var pos = CGPoint.zero, size = CGSize.zero
    guard AXValueGetValue(pv as! AXValue, .cgPoint, &pos), AXValueGetValue(sv as! AXValue, .cgSize, &size) else { return nil }
    return CGPoint(x: pos.x + size.width / 2, y: pos.y + size.height / 2)
}

func keyCode(for name: String) -> CGKeyCode? {
    switch name.lowercased() {
    case "a": return 0
    case "s": return 1
    case "d": return 2
    case "f": return 3
    case "h": return 4
    case "g": return 5
    case "z": return 6
    case "x": return 7
    case "c": return 8
    case "v": return 9
    case "b": return 11
    case "q": return 12
    case "w": return 13
    case "e": return 14
    case "r": return 15
    case "y": return 16
    case "t": return 17
    case "o": return 31
    case "u": return 32
    case "i": return 34
    case "p": return 35
    case "return", "enter": return 36
    case "l": return 37
    case "j": return 38
    case "k": return 40
    case "n": return 45
    case "m": return 46
    case "tab": return 48
    case "space": return 49
    case "escape", "esc": return 53
    case "left": return 123
    case "right": return 124
    case "down": return 125
    case "up": return 126
    default: return nil
    }
}

let args = CommandLine.arguments
guard args.count >= 2 else {
    fail("usage: ax-ctl perms | windows <pid> | tree <pid> | click <pid> <label> [role] [index] | double-click <pid> <label> [role] | hover <pid> [label] [role] | set-value <pid> <label> <value> | key <pid> <key> [cmd] [shift]", code: 2)
}

let cmd = args[1]
switch cmd {
case "perms":
    jsonOut([
        "accessibility": AXIsProcessTrusted(),
        "screen_recording": CGPreflightScreenCaptureAccess()
    ])
case "windows":
    guard args.count >= 3, let pid = Int32(args[2]) else { fail("windows requires <pid>", code: 2) }
    jsonOut(windowsForPid(pid))
case "tree":
    guard args.count >= 3, let pid = Int32(args[2]) else { fail("tree requires <pid>", code: 2) }
    guard AXIsProcessTrusted() else { fail("macOS Accessibility permission not granted (AXIsProcessTrusted=false). Grant Accessibility to your terminal in System Settings -> Privacy & Security -> Accessibility.", code: 3) }
    let app = AXUIElementCreateApplication(pid)
    guard let wins = attr(app, kAXWindowsAttribute) as? [AXUIElement], !wins.isEmpty else {
        fail("no AX windows found for pid \(pid)")
    }
    var lines: [String] = []
    for w in wins { walk(w, depth: 0, maxDepth: 16, lines: &lines) }
    print(lines.joined(separator: "\n"))
case "click":
    guard args.count >= 4, let pid = Int32(args[2]) else { fail("click requires <pid> <label> [role]", code: 2) }
    guard AXIsProcessTrusted() else { fail("macOS Accessibility permission not granted (AXIsProcessTrusted=false).", code: 3) }
    let label = args[3]
    let role = args.count >= 5 && !args[4].isEmpty ? args[4] : nil
    let index = args.count >= 6 ? (Int(args[5]) ?? 1) : 1
    guard index >= 1 else { fail("index must be 1 or greater", code: 2) }
    let app = AXUIElementCreateApplication(pid)
    guard let wins = attr(app, kAXWindowsAttribute) as? [AXUIElement] else { fail("no AX windows for pid \(pid)") }
    var hits: [AXUIElement] = []
    for w in wins { findElements(w, label: label, role: role, into: &hits) }
    guard hits.count >= index else { fail("element not found: label=\"\(label)\" role=\(role ?? "*") index=\(index) (matches: \(hits.count))") }
    let el = hits[index - 1]
    let err = AXUIElementPerformAction(el, kAXPressAction as CFString)
    guard err == .success else { fail("AXPress failed on \(label): \(err.rawValue)") }
    jsonOut(["ok": true, "action": "AXPress", "label": label, "role": strAttr(el, kAXRoleAttribute), "index": index, "matches": hits.count])
    exit(0)
case "set-value":
    guard args.count >= 5, let pid = Int32(args[2]) else { fail("set-value requires <pid> <label> <value>", code: 2) }
    guard AXIsProcessTrusted() else { fail("macOS Accessibility permission not granted (AXIsProcessTrusted=false).", code: 3) }
    let label = args[3], value = args[4]
    let app = AXUIElementCreateApplication(pid)
    guard let wins = attr(app, kAXWindowsAttribute) as? [AXUIElement] else { fail("no AX windows for pid \(pid)") }
    if let el = findTypingTarget(wins, label: label) {
        guard isTextField(el) else { fail("\"\(label)\" is a \(strAttr(el, kAXRoleAttribute)), not a text field; nothing typed") }
        AXUIElementSetAttributeValue(el, kAXFocusedAttribute as CFString, kCFBooleanTrue)
        let err = AXUIElementSetAttributeValue(el, kAXValueAttribute as CFString, value as CFTypeRef)
        guard err == .success else { fail("set AXValue failed on \(label): \(err.rawValue)") }
        usleep(300_000)
        let now = strAttr(el, kAXValueAttribute)
        // value_after can differ from value when the app rewrites the text (e.g. "color:" becomes a filter box and the field empties);
        // confirm the effect in the AX tree.
        jsonOut(["ok": err == .success, "action": "set-value", "label": label, "role": strAttr(el, kAXRoleAttribute), "value": value, "value_after": now])
        exit(0)
    }
    fail("element not found: label=\"\(label)\"")
case "double-click":
    guard args.count >= 4, let pid = Int32(args[2]) else { fail("double-click requires <pid> <label> [role]", code: 2) }
    guard AXIsProcessTrusted() else { fail("macOS Accessibility permission not granted (AXIsProcessTrusted=false).", code: 3) }
    let label = args[3]
    let role = args.count >= 5 ? args[4] : nil
    let app = AXUIElementCreateApplication(pid)
    guard let wins = attr(app, kAXWindowsAttribute) as? [AXUIElement] else { fail("no AX windows for pid \(pid)") }
    for w in wins {
        if let el = findElement(w, label: label, role: role) {
            guard let pt = center(of: el) else { fail("no position/size for \(label)") }
            if let ra = NSRunningApplication(processIdentifier: pid) { ra.activate(); usleep(250_000) }
            let src = CGEventSource(stateID: .hidSystemState)
            for n in 1...2 {
                for type in [CGEventType.leftMouseDown, CGEventType.leftMouseUp] {
                    guard let e = CGEvent(mouseEventSource: src, mouseType: type, mouseCursorPosition: pt, mouseButton: .left) else { fail("failed to create mouse CGEvent") }
                    e.setIntegerValueField(.mouseEventClickState, value: Int64(n))
                    e.post(tap: .cghidEventTap)
                    usleep(60_000)
                }
            }
            jsonOut(["ok": true, "action": "double-click", "label": label, "role": strAttr(el, kAXRoleAttribute), "at": ["x": pt.x, "y": pt.y]])
            exit(0)
        }
    }
    fail("element not found: label=\"\(label)\" role=\(role ?? "*")")
case "hover":
    // Move the pointer onto our window (no click), so hover-only controls such as the Small Player's "Only the Cover" appear.
    guard args.count >= 3, let pid = Int32(args[2]) else { fail("hover requires <pid> [label] [role]", code: 2) }
    guard AXIsProcessTrusted() else { fail("macOS Accessibility permission not granted (AXIsProcessTrusted=false).", code: 3) }
    let label = args.count >= 4 ? args[3] : ""
    let role = args.count >= 5 ? args[4] : nil
    let app = AXUIElementCreateApplication(pid)
    guard let wins = attr(app, kAXWindowsAttribute) as? [AXUIElement], !wins.isEmpty else { fail("no AX windows for pid \(pid)") }
    var target: AXUIElement? = nil
    if label.isEmpty {
        // Prefer the floating Small Player window when it is open.
        target = wins.first(where: { strAttr($0, kAXTitleAttribute) == "ETA Player" }) ?? wins.first
    } else {
        for w in wins { if let el = findElement(w, label: label, role: role) { target = el; break } }
    }
    guard let el = target, let pt = center(of: el) else { fail("hover target not found: label=\"\(label)\"") }
    guard let e = CGEvent(mouseEventSource: CGEventSource(stateID: .hidSystemState), mouseType: .mouseMoved, mouseCursorPosition: pt, mouseButton: .left) else { fail("failed to create mouse CGEvent") }
    e.post(tap: .cghidEventTap)
    usleep(600_000)
    jsonOut(["ok": true, "action": "hover", "label": label.isEmpty ? strAttr(el, kAXTitleAttribute) : label, "role": strAttr(el, kAXRoleAttribute), "at": ["x": pt.x, "y": pt.y]])
case "key":
    guard args.count >= 4, let pid = Int32(args[2]) else { fail("key requires <pid> <key> [cmd] [shift]", code: 2) }
    guard AXIsProcessTrusted() else { fail("macOS Accessibility permission not granted (AXIsProcessTrusted=false).", code: 3) }
    guard let code = keyCode(for: args[3]) else { fail("unsupported key: \(args[3])", code: 2) }
    let mods = Set(args.dropFirst(4).map { $0.lowercased() })
    var flags: CGEventFlags = []
    if mods.contains("cmd") { flags.insert(.maskCommand) }
    if mods.contains("shift") { flags.insert(.maskShift) }
    if let app = NSRunningApplication(processIdentifier: pid) {
        app.activate()
        usleep(150_000)
    }
    guard let down = CGEvent(keyboardEventSource: nil, virtualKey: code, keyDown: true),
          let up = CGEvent(keyboardEventSource: nil, virtualKey: code, keyDown: false) else {
        fail("failed to create CGEvent")
    }
    down.flags = flags
    up.flags = flags
    down.postToPid(pid)
    usleep(50_000)
    up.postToPid(pid)
    jsonOut(["ok": true, "action": "key", "key": args[3], "mods": Array(mods).sorted()])
default:
    fail("unknown command: \(cmd)", code: 2)
}
