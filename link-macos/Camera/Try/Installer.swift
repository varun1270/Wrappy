import Foundation
import SystemExtensions

/// Ask macOS to add the camera, or to remove it. The user has to allow it once in System Settings.
final class CameraInstaller: NSObject, ObservableObject, OSSystemExtensionRequestDelegate {
    enum State: Equatable { case idle, asking, waitingForUser, installed, removed, needsRestart, failed(String) }

    @Published private(set) var state = State.idle
    private let identifier: String
    private var removing = false

    init(identifier: String) { self.identifier = identifier }

    func install() {
        removing = false
        submit(.activationRequest(forExtensionWithIdentifier: identifier, queue: .main))
    }

    func remove() {
        removing = true
        submit(.deactivationRequest(forExtensionWithIdentifier: identifier, queue: .main))
    }

    private func submit(_ request: OSSystemExtensionRequest) {
        state = .asking
        request.delegate = self
        OSSystemExtensionManager.shared.submitRequest(request)
    }

    func request(_ request: OSSystemExtensionRequest, actionForReplacingExtension existing: OSSystemExtensionProperties,
                 withExtension replacement: OSSystemExtensionProperties) -> OSSystemExtensionRequest.ReplacementAction {
        .replace
    }

    func requestNeedsUserApproval(_ request: OSSystemExtensionRequest) { state = .waitingForUser }

    func request(_ request: OSSystemExtensionRequest, didFinishWithResult result: OSSystemExtensionRequest.Result) {
        state = result == .willCompleteAfterReboot ? .needsRestart : removing ? .removed : .installed
    }

    func request(_ request: OSSystemExtensionRequest, didFailWithError error: Error) {
        let error = error as NSError
        state = .failed("\(error.localizedDescription) (\(error.domain) \(error.code))")
    }
}
