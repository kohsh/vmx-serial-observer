// Tests for SettingsStore and HostSettings decoding.

import Foundation
import Testing

@testable import VmxDeckKit

@MainActor
@Suite("SettingsStore")
struct SettingsStoreTests {
    private func scratchDefaults() -> UserDefaults {
        let name = "vmxdeck.tests.\(UUID().uuidString)"
        let defaults = UserDefaults(suiteName: name)!
        defaults.removePersistentDomain(forName: name)
        return defaults
    }

    @Test func startsWithTheDefaults() {
        let store = SettingsStore(defaults: scratchDefaults())
        #expect(store.settings == HostSettings())
        #expect(store.settings.serialEnabled)
        #expect(!store.settings.tcpEnabled, "network clients are off until turned on")
    }

    @Test func savesEveryChange() {
        let defaults = scratchDefaults()
        let store = SettingsStore(defaults: defaults)
        store.settings.tcpEnabled = true
        store.settings.tcpBindHost = HostSettings.allInterfaces
        store.settings.serialPort = "/dev/cu.usbmodem1"

        let reloaded = SettingsStore(defaults: defaults)
        #expect(reloaded.settings.tcpEnabled)
        #expect(reloaded.settings.tcpBindHost == "0.0.0.0")
        #expect(reloaded.settings.serialPort == "/dev/cu.usbmodem1")
    }

    @Test func keepsDefaultsForMissingKeys() throws {
        let partial = Data(#"{"tcpEnabled": true, "futureSetting": 3}"#.utf8)
        let settings = try JSONDecoder().decode(HostSettings.self, from: partial)
        #expect(settings.tcpEnabled)
        #expect(settings.tcpPort == 9000)
        #expect(settings.serialEnabled)
        #expect(!settings.webEnabled, "older settings keep the web mixer off")
        #expect(settings.webPort == 8080)
    }

    @Test func ignoresUnreadableData() {
        let defaults = scratchDefaults()
        defaults.set(Data("not json".utf8), forKey: SettingsStore.key)
        #expect(SettingsStore(defaults: defaults).settings == HostSettings())
    }
}
