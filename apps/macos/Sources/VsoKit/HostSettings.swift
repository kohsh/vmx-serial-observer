// The settings the app keeps and applies to AppCore.

import CVsoAppCore

/// Which client sources run, and where. Codable so the app can store it.
public struct HostSettings: Codable, Equatable, Sendable {
    /// Serve VSO devices over USB serial.
    public var serialEnabled = true
    /// A fixed serial port; empty auto-detects VSO devices.
    public var serialPort = ""
    /// Serve wire clients over TCP (network clients).
    public var tcpEnabled = false
    /// The TCP bind address.
    public var tcpBindHost = "127.0.0.1"
    /// The TCP port.
    public var tcpPort: UInt16 = 9000
    /// How many TCP clients may be connected at once.
    public var maxTcpClients: UInt32 = 8

    public init() {}

    var cxx: vso.app_core.AppSettings {
        var s = vso.app_core.AppSettings()
        s.bSerialEnabled = serialEnabled
        s.serialPort = vsoString(serialPort)
        s.bTcpEnabled = tcpEnabled
        s.tcpBindHost = vsoString(tcpBindHost)
        s.tcpPort = tcpPort
        s.maxTcpClients = maxTcpClients
        return s
    }
}
