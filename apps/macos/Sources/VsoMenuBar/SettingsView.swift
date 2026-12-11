// The settings window: launch at login, VSO devices, network clients.

import ServiceManagement
import SwiftUI
import VsoKit

struct SettingsView: View {
    @Environment(SettingsStore.self) private var store
    @Environment(VsoModel.self) private var model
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
                Toggle("Serve VSO devices over USB", isOn: $store.settings.serialEnabled)
                TextField("Serial port", text: $store.settings.serialPort, prompt: Text("Auto-detect"))
                    .disabled(!store.settings.serialEnabled)
            } header: {
                Text("VSO Devices")
            } footer: {
                Text("Leave the port empty to find VSO devices as they are plugged in.")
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
        }
        .formStyle(.grouped)
        .frame(width: 440)
        .fixedSize(horizontal: false, vertical: true)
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
