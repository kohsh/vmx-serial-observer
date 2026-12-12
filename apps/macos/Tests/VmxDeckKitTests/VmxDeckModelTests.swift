// Tests for VmxDeckModel on AppCore's synthetic mock mixer.

import Foundation
import Testing

@testable import VmxDeckKit

/// Polls `done` on the main actor until it holds or 3 s pass.
@MainActor
func eventually(_ done: () -> Bool) async -> Bool {
    for _ in 0..<300 {
        if done() { return true }
        try? await Task.sleep(for: .milliseconds(10))
    }
    return done()
}

/// TCP on an ephemeral loopback port, no serial.
func tcpOnly() -> HostSettings {
    var settings = HostSettings()
    settings.serialEnabled = false
    settings.tcpEnabled = true
    settings.tcpPort = 0
    return settings
}

@MainActor
@Suite("VmxDeckModel on the mock mixer", .serialized)
struct VmxDeckModelTests {
    @Test func readsTheMixerAndControlsIt() async throws {
        let model = VmxDeckModel(mockMixer: true)
        #expect(model.isAvailable)
        #expect(model.start(tcpOnly()))
        #expect(model.isRunning)
        #expect(await eventually { !model.devices.isEmpty && !model.sessions.isEmpty })

        let device = try #require(model.devices.first)
        #expect(device.isDefault, "the default device sorts first")
        try model.setVolume(0.25, device: device)
        #expect(await eventually { model.devices.first { $0.id == device.id }.map { abs($0.volume - 0.25) < 0.01 } ?? false })

        try model.setMuted(true, device: device)
        #expect(await eventually { model.devices.first { $0.id == device.id }?.isMuted ?? false })

        let session = try #require(model.sessions.first { $0.isControllable })
        try model.setVolume(0.5, session: session)
        #expect(await eventually { model.sessions.first { $0.id == session.id }.map { abs($0.volume - 0.5) < 0.01 } ?? false })
        #expect(!model.sessions(on: device).isEmpty || session.deviceId != device.id)

        model.stop()
        #expect(!model.isRunning)
    }

    @Test func reportsUnknownTargets() async throws {
        let model = VmxDeckModel(mockMixer: true)
        model.start(tcpOnly())
        #expect(await eventually { !model.devices.isEmpty })
        var gone = try #require(model.devices.first)
        gone.id = "no-such-device"
        #expect(throws: MixerCommandError.unknownTarget) { try model.setVolume(0.5, device: gone) }
    }

    @Test func samplesPeaksOnlyWhileActive() async throws {
        let model = VmxDeckModel(mockMixer: true)
        model.start(tcpOnly())
        #expect(await eventually { !model.devices.isEmpty })
        #expect(model.peaks.isEmpty)
        model.setPeaksActive(true)
        #expect(await eventually { !model.peaks.isEmpty }, "the mock mixer's peaks animate")
        let device = try #require(model.devices.first)
        #expect(await eventually { model.peaks[peakKey(deviceId: device.id)] != nil })
        model.setPeaksActive(false)
        #expect(model.peaks.isEmpty)
    }

    @Test func reportsTheClientSources() async throws {
        let model = VmxDeckModel(mockMixer: true)
        model.start(tcpOnly())
        #expect(await eventually { model.tcp.state == .listening })
        #expect(model.tcp.endpoint.hasPrefix("tcp://127.0.0.1:"))
        #expect(model.serial.state == .off)

        // A raw TCP connection shows up as a client.
        let port = try #require(UInt16(model.tcp.endpoint.split(separator: ":").last ?? ""))
        let socket = try connectLoopback(port: port)
        defer { close(socket) }
        #expect(await eventually { model.clients.contains { $0.kind == .tcp } })

        // Turning network clients off stops the source and drops the client.
        var settings = model.settings
        settings.tcpEnabled = false
        #expect(model.apply(settings))
        #expect(await eventually { model.tcp.state == .off && model.clients.isEmpty })

        // A bad bind address is reported.
        settings.tcpEnabled = true
        settings.tcpBindHost = "not-an-address"
        #expect(!model.apply(settings))
        #expect(model.tcp.state == .error)
        #expect(model.lastError.contains("not-an-address"))
    }
}

@MainActor @Suite struct WebMixerTests {
    @Test func servesTheWebMixerWhenAsked() async throws {
        #expect(!HostSettings().webEnabled, "off by default")
        #expect(HostSettings().webBindHost == HostSettings.allInterfaces)
        let model = VmxDeckModel(mockMixer: true)
        var settings = tcpOnly()
        settings.webEnabled = true
        settings.webBindHost = HostSettings.loopback
        settings.webPort = 0
        model.start(settings)
        #expect(await eventually { model.web.state == .listening })
        #expect(model.web.endpoint.hasPrefix("http://127.0.0.1:"))

        // A browser's WebSocket upgrade shows up as a web client.
        let port = try #require(UInt16(model.web.endpoint.split(separator: ":").last ?? ""))
        let socket = try connectLoopback(port: port)
        defer { close(socket) }
        let upgrade =
            "GET /ws HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
            + "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n"
        _ = upgrade.withCString { send(socket, $0, strlen($0), 0) }
        #expect(await eventually { model.clients.contains { $0.kind == .web } })

        settings.webEnabled = false
        #expect(model.apply(settings))
        #expect(await eventually { model.web.state == .off && model.clients.isEmpty })
        model.stop()
    }

    @Test func listsTheURLsToOpen() {
        #expect(
            LocalNetwork.webMixerURLs(endpoint: "http://0.0.0.0:8080", addresses: ["192.168.1.20", "10.0.0.5"])
                == ["http://192.168.1.20:8080", "http://10.0.0.5:8080"])
        #expect(
            LocalNetwork.webMixerURLs(endpoint: "http://127.0.0.1:8181", addresses: ["192.168.1.20"])
                == ["http://127.0.0.1:8181"])
        #expect(LocalNetwork.webMixerURLs(endpoint: "", addresses: ["192.168.1.20"]).isEmpty)
        #expect(!LocalNetwork.ipv4Addresses().contains("127.0.0.1"))
    }
}

/// A blocking loopback TCP connection, for the client test.
func connectLoopback(port: UInt16) throws -> Int32 {
    let fd = socket(AF_INET, SOCK_STREAM, 0)
    var addr = sockaddr_in()
    addr.sin_family = sa_family_t(AF_INET)
    addr.sin_port = port.bigEndian
    addr.sin_addr.s_addr = inet_addr("127.0.0.1")
    let rc = withUnsafePointer(to: &addr) {
        $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
            connect(fd, $0, socklen_t(MemoryLayout<sockaddr_in>.size))
        }
    }
    if rc != 0 {
        close(fd)
        throw POSIXError(.ECONNREFUSED)
    }
    return fd
}
