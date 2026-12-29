// What ax-ctl can't do. hand <pid> front: its window becomes the active one. hand <pid> wheel <degrees>: a click on the color wheel of the search, from the top
// clockwise. hand <pid> receiver: opens the receiver at the top right. SPDX-License-Identifier: MIT
import AppKit
import ApplicationServices

func get(_ e: AXUIElement, _ k: String) -> AnyObject? { var v: AnyObject?; return AXUIElementCopyAttributeValue(e, k as CFString, &v) == .success ? v : nil }
func find(_ e: AXUIElement, _ fits: (AXUIElement) -> Bool) -> AXUIElement? {
    if fits(e) { return e }
    for c in get(e, kAXChildrenAttribute) as? [AXUIElement] ?? [] { if let f = find(c, fits) { return f } }
    return nil
}
func label(_ e: AXUIElement) -> String { get(e, kAXDescriptionAttribute) as? String ?? "" }
func done(_ ok: Bool, _ says: String) -> Never { print(says, ok ? "ok" : "failed"); exit(ok ? 0 : 1) }

let app = AXUIElementCreateApplication(Int32(CommandLine.arguments[1])!), what = CommandLine.arguments[2]
if what == "front" {
    if get(app, kAXFrontmostAttribute) as? Bool == true { done(true, "in front already") }   // a raise would close the search
    if let w = get(app, kAXMainWindowAttribute) { AXUIElementPerformAction(w as! AXUIElement, kAXRaiseAction as CFString) }
    done(AXUIElementSetAttributeValue(app, kAXFrontmostAttribute as CFString, kCFBooleanTrue) == .success, "front")
}
if what == "receiver" {
    guard let e = find(app, { get($0, kAXRoleAttribute) as? String == "AXButton" && label($0).contains("Living Room") }) else { done(false, "receiver") }
    done(AXUIElementPerformAction(e, kAXPressAction as CFString) == .success, "receiver")
}
guard let e = find(app, { label($0) == "Cover color" }), let p = get(e, kAXPositionAttribute), let s = get(e, kAXSizeAttribute) else { done(false, "color wheel") }
var at = CGPoint.zero, size = CGSize.zero
AXValueGetValue(p as! AXValue, .cgPoint, &at); AXValueGetValue(s as! AXValue, .cgSize, &size)
let angle = Double(CommandLine.arguments[3])! * .pi / 180, r = size.width / 2 * 0.78
let to = CGPoint(x: at.x + size.width / 2 + sin(angle) * r, y: at.y + size.height / 2 - cos(angle) * r)
for t in [CGEventType.mouseMoved, .leftMouseDown, .leftMouseUp] { CGEvent(mouseEventSource: nil, mouseType: t, mouseCursorPosition: to, mouseButton: .left)?.post(tap: .cghidEventTap); usleep(200_000) }
done(true, "color wheel at \(at) \(size), clicked \(to)")
