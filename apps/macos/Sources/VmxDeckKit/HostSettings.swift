// The settings the app keeps and applies to AppCore.

import CVmxDeckAppCore

/// Which client sources run, and where. Codable so the app can store it.
public struct HostSettings: Codable, Equatable, Sendable {
    /// Serve VMX Deck devices over USB serial.
    public var serialEnabled = true
    /// A fixed serial port; empty auto-detects VMX Deck devices.
    public var serialPort = ""
    /// Serve wire clients over TCP (network clients).
    public var tcpEnabled = false
    /// The TCP bind address.
    public var tcpBindHost = "127.0.0.1"
    /// The TCP port.
    public var tcpPort: UInt16 = 9000
    /// How many TCP clients (and browsers) may be connected at once.
    public var maxTcpClients: UInt32 = 8
    /// Serve the web mixer page to phones and tablets.
    public var webEnabled = false
    /// The web mixer's bind address: the local network by default.
    public var webBindHost = "0.0.0.0"
    /// The web mixer's port.
    public var webPort: UInt16 = 8080

    public init() {}

    /// The bind address that serves the local network.
    public static let allInterfaces = "0.0.0.0"
    /// The bind address that serves this Mac only.
    public static let loopback = "127.0.0.1"

    // Decodes what an older or newer version stored, keeping defaults for
    // anything missing.
    public init(from decoder: any Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        serialEnabled = try c.decodeIfPresent(Bool.self, forKey: .serialEnabled) ?? serialEnabled
        serialPort = try c.decodeIfPresent(String.self, forKey: .serialPort) ?? serialPort
        tcpEnabled = try c.decodeIfPresent(Bool.self, forKey: .tcpEnabled) ?? tcpEnabled
        tcpBindHost = try c.decodeIfPresent(String.self, forKey: .tcpBindHost) ?? tcpBindHost
        tcpPort = try c.decodeIfPresent(UInt16.self, forKey: .tcpPort) ?? tcpPort
        maxTcpClients = try c.decodeIfPresent(UInt32.self, forKey: .maxTcpClients) ?? maxTcpClients
        webEnabled = try c.decodeIfPresent(Bool.self, forKey: .webEnabled) ?? webEnabled
        webBindHost = try c.decodeIfPresent(String.self, forKey: .webBindHost) ?? webBindHost
        webPort = try c.decodeIfPresent(UInt16.self, forKey: .webPort) ?? webPort
    }

    var cxx: vmxdeck.app_core.AppSettings {
        var s = vmxdeck.app_core.AppSettings()
        s.bSerialEnabled = serialEnabled
        s.serialPort = vmxDeckString(serialPort)
        s.bTcpEnabled = tcpEnabled
        s.tcpBindHost = vmxDeckString(tcpBindHost)
        s.tcpPort = tcpPort
        s.maxTcpClients = maxTcpClients
        s.bWebEnabled = webEnabled
        s.webBindHost = vmxDeckString(webBindHost)
        s.webPort = webPort
        return s
    }
}
