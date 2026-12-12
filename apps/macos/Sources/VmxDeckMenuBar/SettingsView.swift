// The settings window: launch at login, VMX Deck devices, network clients, the
// web mixer.

import ServiceManagement
import SwiftUI
import VmxDeckKit

struct SettingsView: View {
    @Environment(SettingsStore.self) private var store
    @Environment(VmxDeckModel.self) private var model
    @State private var launchAtLogin = SMAppService.mainApp.status == .enabled
    @State private var launchError = ""

    var body: some View {
        @Bindable var store = store
        Form {
            Section {
                Toggle("Launch at login", isOn: $launchAtLogin)
                    .onChange(of: launchAtLogin) { _, bOn in setLaunchAtLogin(bOn) }
                if !launchError.isEmpty {
                    Text(launchError).font(.caption).foregroundStyle(.red)
                }
            }

            Section {
                Toggle("Serve VMX Deck devices over USB", isOn: $store.settings.serialEnabled)
                TextField("Serial port", text: $store.settings.serialPort, prompt: Text("Auto-detect"))
                    .disabled(!store.settings.serialEnabled)
            } header: {
                Text("VMX Deck Devices")
            } footer: {
                Text("Leave the port empty to find VMX Deck devices as they are plugged in.")
                    .font(.caption).foregroundStyle(.secondary)
            }

            Section {
                Toggle("Allow network clients", isOn: $store.settings.tcpEnabled)
                Group {
                    Picker("Reachable from", selection: $store.settings.tcpBindHost) {
                        Text("This Mac only").tag(HostSettings.loopback)
                        Text("Local network").tag(HostSettings.allInterfaces)
                    }
                    TextField("Port", value: $store.settings.tcpPort, format: .number.grouping(.never))
                    Stepper(
                        "Up to \(store.settings.maxTcpClients) clients",
                        value: $store.settings.maxTcpClients, in: 1...32)
                }
                .disabled(!store.settings.tcpEnabled)
                if model.tcp.state == .error, !model.tcp.error.isEmpty {
                    Text(model.tcp.error).font(.caption).foregroundStyle(.red)
                }
            } header: {
                Text("Network Clients")
            } footer: {
                Text("Network clients are not authenticated: allow them only on networks you trust.")
                    .font(.caption).foregroundStyle(.secondary)
            }

            Section {
                Toggle("Serve the web mixer", isOn: $store.settings.webEnabled)
                Group {
                    Picker("Reachable from", selection: $store.settings.webBindHost) {
                        Text("This Mac only").tag(HostSettings.loopback)
                        Text("Local network").tag(HostSettings.allInterfaces)
                    }
                    TextField("Port", value: $store.settings.webPort, format: .number.grouping(.never))
                }
                .disabled(!store.settings.webEnabled)
                if model.web.state == .error, !model.web.error.isEmpty {
                    Text(model.web.error).font(.caption).foregroundStyle(.red)
                }
                ForEach(webURLs, id: \.self) { url in
                    if let link = URL(string: url) {
                        Link(url, destination: link).font(.callout)
                    }
                }
            } header: {
                Text("Web Mixer")
            } footer: {
                Text(
                    "A touch mixer page for a phone or tablet on the same Wi-Fi. Anyone who can reach it can change volumes."
                )
                .font(.caption).foregroundStyle(.secondary)
            }
        }
        .formStyle(.grouped)
        .frame(width: 440)
        .fixedSize(horizontal: false, vertical: true)
    }

    private var webURLs: [String] {
        guard model.web.state == .listening else { return [] }
        return LocalNetwork.webMixerURLs(endpoint: model.web.endpoint, addresses: LocalNetwork.ipv4Addresses())
    }

    private func setLaunchAtLogin(_ bOn: Bool) {
        do {
            if bOn {
                try SMAppService.mainApp.register()
            } else {
                try SMAppService.mainApp.unregister()
            }
            launchError = ""
        } catch {
            launchError = error.localizedDescription
            launchAtLogin = SMAppService.mainApp.status == .enabled
        }
    }
}
