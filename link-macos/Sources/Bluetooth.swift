import CoreBluetooth
import Foundation
import OSLog
import Security

/// Ask a phone for its hotspot by Bluetooth, when it can not be reached by the network.
///
/// The phone gives a number, used once, which this Mac signs with its key: the phone knows its certificate since
/// the pairing (see Bluetooth.java). Nothing has to be paired in the settings of Bluetooth.
class Bluetooth: NSObject, CBCentralManagerDelegate, CBPeripheralDelegate {
    /// The answer tells if the user has to tap a notification of the phone.
    typealias Handler = (Result<Bool, Error>) -> Void

    // the same as in Bluetooth.java
    private static let service = CBUUID(string: "b3d1c7a0-52f4-4c8e-9d06-7a1e5f0c4b01")
    private static let number = CBUUID(string: "b3d1c7a0-52f4-4c8e-9d06-7a1e5f0c4b02")
    private static let request = CBUUID(string: "b3d1c7a0-52f4-4c8e-9d06-7a1e5f0c4b03")
    private static let answer = CBUUID(string: "b3d1c7a0-52f4-4c8e-9d06-7a1e5f0c4b04")
    private static let timeout = 25.0
    private static let logger = Logger(subsystem: "com.wrappy.link", category: "bluetooth")

    private struct Question {
        let on: Bool, phone: String, identity: MacIdentity, handler: Handler
    }

    private var central: CBCentralManager? // only once it is needed: macOS then asks to allow it
    private var question: Question?
    private var found: [CBPeripheral] = [] // the first one is being asked
    private var refused = false
    private var limit: DispatchWorkItem?, turn: DispatchWorkItem?

    /// Everything is on the main queue. The handler is not called if it is cancelled, or replaced by another question.
    func ask(_ on: Bool, phone: String, identity: MacIdentity, _ handler: @escaping Handler) {
        cancel()
        question = Question(on: on, phone: phone, identity: identity, handler: handler)
        if let central {
            centralManagerDidUpdateState(central)
        } else {
            central = CBCentralManager(delegate: self, queue: .main)
        }
    }

    func cancel() {
        question = nil
        limit?.cancel()
        turn?.cancel()
        limit = nil
        if let central, central.state == .poweredOn {
            central.stopScan()
            found.forEach { central.cancelPeripheralConnection($0) }
        }
        found = []
        refused = false
    }

    /// What is written to the phone: the request, the size of the signature, the signature and the certificate.
    static func sign(_ on: Bool, number: Data, phone: String, identity: MacIdentity) throws -> Data {
        var key: SecKey?, certificate: SecCertificate?
        SecIdentityCopyPrivateKey(identity.identity, &key)
        SecIdentityCopyCertificate(identity.identity, &certificate)
        let text = "WRAPPYHOTSPOT:1:\(hex(number)):\(phone):\(identity.fingerprint):\(on ? "on" : "off")"
        guard let key, let certificate,
              let signature = SecKeyCreateSignature(key, .ecdsaSignatureMessageX962SHA256, Data(text.utf8) as CFData, nil) as Data?
        else { throw LinkError("The key of this Mac could not be used") }
        return Data([on ? 1 : 0, UInt8(signature.count)]) + signature + (SecCertificateCopyData(certificate) as Data)
    }

    private func finish(_ result: Result<Bool, Error>) {
        let handler = question?.handler
        cancel()
        handler?(result)
    }

    private func fail(_ text: String) {
        Self.logger.notice("\(text, privacy: .public)")
        finish(.failure(LinkError(text)))
    }

    // MARK: Search

    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        Self.logger.notice("State \(central.state.rawValue), allowed \(CBCentralManager.authorization.rawValue)")
        guard question != nil else { return }
        switch central.state {
        case .poweredOn:
            guard limit == nil else { return }
            central.scanForPeripherals(withServices: [Self.service])
            let limit = DispatchWorkItem { [weak self] in
                guard let self else { return }
                self.fail(self.refused ? "The phone refused. Check that this Mac is still paired in Wrappy Link on the phone."
                          : "The phone was not found by Bluetooth. Bring it closer, and check that its Bluetooth is on and allowed in Wrappy Link on the phone.")
            }
            self.limit = limit
            DispatchQueue.main.asyncAfter(deadline: .now() + Self.timeout, execute: limit)
        case .poweredOff:
            fail("Turn on the Bluetooth of this Mac: it is used to reach the phone without a Wi-Fi.")
        case .unauthorized where CBCentralManager.authorization != .notDetermined:
            fail("Allow Wrappy Link in System Settings, Privacy & Security, Bluetooth: it is used to reach the phone without a Wi-Fi.")
        case .unsupported:
            fail("This Mac has no Bluetooth")
        default: break // not ready, or the user is being asked
        }
    }

    func centralManager(_ central: CBCentralManager, didDiscover peripheral: CBPeripheral,
                        advertisementData: [String: Any], rssi: NSNumber) {
        guard question != nil, !found.contains(peripheral) else { return }
        found.append(peripheral)
        Self.logger.notice("A phone was found, \(rssi.intValue) dBm")
        if found.count == 1 { connect(peripheral) }
    }

    private func connect(_ peripheral: CBPeripheral) {
        peripheral.delegate = self
        central?.connect(peripheral)
        let turn = DispatchWorkItem { [weak self] in self?.next(peripheral) }
        self.turn = turn
        DispatchQueue.main.asyncAfter(deadline: .now() + 8, execute: turn)
    }

    /// It is not this phone, or it does not answer: it is asked again if it is still there after the others.
    private func next(_ peripheral: CBPeripheral) {
        guard question != nil, found.first == peripheral else { return }
        turn?.cancel()
        found.removeFirst()
        Self.logger.notice("This phone did not accept the request")
        central?.cancelPeripheralConnection(peripheral)
        if let first = found.first { return connect(first) }
        DispatchQueue.main.asyncAfter(deadline: .now() + 1) { [weak self] in
            guard let self, self.question != nil, self.found.isEmpty else { return }
            self.central?.scanForPeripherals(withServices: [Self.service]) // tell the same ones again
        }
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect peripheral: CBPeripheral, error: Error?) {
        next(peripheral)
    }

    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral peripheral: CBPeripheral, error: Error?) {
        next(peripheral)
    }

    // MARK: Request

    func centralManager(_ central: CBCentralManager, didConnect peripheral: CBPeripheral) {
        peripheral.discoverServices([Self.service])
    }

    private func characteristic(_ peripheral: CBPeripheral, _ id: CBUUID) -> CBCharacteristic? {
        peripheral.services?.first { $0.uuid == Self.service }?.characteristics?.first { $0.uuid == id }
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverServices error: Error?) {
        guard let service = peripheral.services?.first(where: { $0.uuid == Self.service }) else { return next(peripheral) }
        peripheral.discoverCharacteristics([Self.number, Self.request, Self.answer], for: service)
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?) {
        guard let number = characteristic(peripheral, Self.number) else { return next(peripheral) }
        peripheral.readValue(for: number)
    }

    func peripheral(_ peripheral: CBPeripheral, didUpdateValueFor characteristic: CBCharacteristic, error: Error?) {
        guard let question, found.first == peripheral else { return }
        if characteristic.uuid == Self.answer {
            return finish(.success(characteristic.value?.first == 1)) // it was accepted, even if there is no answer
        }
        guard error == nil, let number = characteristic.value, number.count == 16,
              let request = self.characteristic(peripheral, Self.request) else { return next(peripheral) }
        do {
            let data = try Self.sign(question.on, number: number, phone: question.phone, identity: question.identity)
            peripheral.writeValue(data, for: request, type: .withResponse)
        } catch {
            finish(.failure(error))
        }
    }

    func peripheral(_ peripheral: CBPeripheral, didWriteValueFor characteristic: CBCharacteristic, error: Error?) {
        guard question != nil, found.first == peripheral else { return }
        Self.logger.notice("Answer to the request: \(error?.localizedDescription ?? "accepted", privacy: .public)")
        if error != nil {
            refused = true // or it is the phone of somebody else
            return next(peripheral)
        }
        guard let answer = self.characteristic(peripheral, Self.answer) else { return finish(.success(false)) }
        peripheral.readValue(for: answer)
    }
}
