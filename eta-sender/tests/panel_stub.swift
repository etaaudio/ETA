// All that mac/App/EtaPanel.swift may ask of an app: make -C mac test-panel fails if the panel comes to need more.
import SwiftUI

@MainActor final class Player: ObservableObject {
    @Published var status: [String: Any] = [:]
    @Published var peers: [String: Any] = [:]
    @Published var interfaces: [String: Any] = [:]
    func run(_ cmd: String) {}
}
