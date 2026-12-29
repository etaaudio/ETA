// Two things ax-ctl can't do: wheel <pid> <color> turns the color wheel of the search there; wheel <pid> --receiver opens the receiver. SPDX-License-Identifier: MIT
import AppKit
import ApplicationServices

func get(_ e: AXUIElement, _ k: String) -> AnyObject? { var v: AnyObject?; return AXUIElementCopyAttributeValue(e, k as CFString, &v) == .success ? v : nil }
func find(_ e: AXUIElement, _ fits: (AXUIElement) -> Bool) -> AXUIElement? {
    if fits(e) { return e }
    for c in get(e, kAXChildrenAttribute) as? [AXUIElement] ?? [] { if let f = find(c, fits) { return f } }
    return nil
}
let app = AXUIElementCreateApplication(Int32(CommandLine.arguments[1])!), what = CommandLine.arguments[2]
if what == "--receiver" {
    guard let e = find(app, { get($0, kAXHelpAttribute) as? String == "Shows the receiver's settings" || (get($0, kAXDescriptionAttribute) as? String ?? "").contains("Living Room") && get($0, kAXRoleAttribute) as? String == "AXButton" }) else { print("no receiver"); exit(1) }
    exit(AXUIElementPerformAction(e, kAXPressAction as CFString) == .success ? 0 : 1)
}
guard let e = find(app, { get($0, kAXDescriptionAttribute) as? String == "Cover color" }) else { print("no color wheel"); exit(1) }
for _ in 0..<9 where !((get(e, kAXValueAttribute) as? String ?? "").hasPrefix(what)) { AXUIElementPerformAction(e, kAXIncrementAction as CFString); usleep(500_000) }
print(get(e, kAXValueAttribute) as? String ?? "")
exit((get(e, kAXValueAttribute) as? String ?? "").hasPrefix(what) ? 0 : 1)
