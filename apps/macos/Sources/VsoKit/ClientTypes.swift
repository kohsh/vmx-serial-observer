// Swift value types for the client sources and clients, converted from
// AppCore's C++ types.

import CVsoAppCore

/// The serial source: VSO devices on USB serial ports.
public struct SerialSourceStatus: Equatable, Sendable {
    public enum State: Sendable { case off, waitingForDevice, serving }
    public var state: State = .off
    /// `serial://auto@<baud>` or `serial://<port>@<baud>`.
    public var endpoint: String = ""
}

/// The TCP source: wire clients on the network.
public struct TcpSourceStatus: Equatable, Sendable {
    public enum State: Sendable { case off, listening, error }
    public var state: State = .off
    /// `tcp://<host>:<port>` once listening.
    public var endpoint: String = ""
    /// Why listening failed.
    public var error: String = ""
}

/// One connected (or connecting) client.
public struct ClientInfo: Identifiable, Equatable, Sendable {
    public enum Kind: Sendable { case serial, tcp }
    public enum State: Sendable { case waitingForLink, linkUp, connected }

    public var id: UInt64
    public var kind: Kind
    public var state: State
    public var endpoint: String
    /// The USB device, for an auto-detected serial port.
    public var deviceDescription: String
    public var epoch: UInt32
    /// Why the last session or link ended.
    public var lastReason: String
}

// MARK: - Conversions

extension SerialSourceStatus {
    init(_ s: vso.host_service.SerialSourceStatus) {
        state =
            switch s.state {
            case .WaitingForDevice: .waitingForDevice
            case .Serving: .serving
            default: .off
            }
        endpoint = swiftString(s.endpoint)
    }
}

extension TcpSourceStatus {
    init(_ s: vso.host_service.TcpSourceStatus) {
        state =
            switch s.state {
            case .Listening: .listening
            case .Error: .error
            default: .off
            }
        endpoint = swiftString(s.endpoint)
        error = swiftString(s.error)
    }
}

extension ClientInfo {
    init(_ c: vso.host_service.ClientStatus) {
        self.init(
            id: c.id, kind: c.kind == .Tcp ? .tcp : .serial,
            state: c.state == .Connected ? .connected : (c.state == .LinkUp ? .linkUp : .waitingForLink),
            endpoint: swiftString(c.endpoint),
            deviceDescription: swiftString(c.deviceDescription), epoch: c.epoch,
            lastReason: swiftString(c.lastReason))
    }
}
