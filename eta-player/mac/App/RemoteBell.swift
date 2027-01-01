// Wakes the iPhone remote when the music changes. iOS puts the app to sleep in the background, and Bluetooth LE may wake it.
// The bell carries no news, only a count: the phone then asks over its own encrypted connection. SPDX-License-Identifier: MIT
import CoreBluetooth

final class RemoteBell: NSObject, CBPeripheralManagerDelegate {
    private(set) var listening: Set<UUID> = []
    var changed: () -> Void = {}
    private var m: CBPeripheralManager?, id: UUID?, count: UInt8 = 0, late = false
    private let bell = CBMutableCharacteristic(type: CBUUID(nsuuid: Link.bell), properties: .notify, value: nil, permissions: .readable)

    func start(_ id: UUID) { if m == nil { self.id = id; m = CBPeripheralManager(delegate: self, queue: .main) } }   // macOS asks once for Bluetooth. It rings on while the network is tried again
    func stop() {
        guard let m else { return }
        if m.state == .poweredOn { m.stopAdvertising(); m.removeAllServices() }
        self.m = nil; listening = []
    }
    func ring() {
        guard let m, !listening.isEmpty else { return }
        count &+= 1
        late = !m.updateValue(Data([count]), for: bell, onSubscribedCentrals: nil)
    }

    func peripheralManagerDidUpdateState(_ m: CBPeripheralManager) {
        listening = []; changed()
        guard m === self.m, m.state == .poweredOn, let id else { return }
        let s = CBMutableService(type: CBUUID(nsuuid: id), primary: true)
        s.characteristics = [bell]
        m.removeAllServices(); m.add(s)
        m.startAdvertising([CBAdvertisementDataServiceUUIDsKey: [s.uuid]])
    }
    func peripheralManager(_ m: CBPeripheralManager, central: CBCentral, didSubscribeTo c: CBCharacteristic) { listening.insert(central.identifier); changed() }
    func peripheralManager(_ m: CBPeripheralManager, central: CBCentral, didUnsubscribeFrom c: CBCharacteristic) { listening.remove(central.identifier); changed() }
    func peripheralManagerIsReady(toUpdateSubscribers m: CBPeripheralManager) { if late { ring() } }
}
