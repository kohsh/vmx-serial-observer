// The panel the menu bar item opens: devices, app sessions, connections.

import SwiftUI
import VmxDeckKit

struct MixerPanel: View {
    @Environment(VmxDeckModel.self) private var model
    @Environment(\.openSettings) private var openSettings
    @State private var selectedDeviceId: String?

    private var device: MixerDevice? {
        model.devices.first { $0.id == selectedDeviceId } ?? model.devices.first
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            header
            if let device {
                DeviceRow(device: device, showsName: model.devices.count == 1)
                sessions(on: device)
            } else if !model.isAvailable {
                Label(model.lastError.isEmpty ? "The audio mixer is unavailable." : model.lastError,
                      systemImage: "exclamationmark.triangle")
                    .foregroundStyle(.secondary)
            } else {
                Text("No output devices").foregroundStyle(.secondary)
            }
            Divider()
            ConnectionsSection()
            Divider()
            footer
        }
        .padding(14)
        .frame(width: 340)
        .onAppear { model.setPeaksActive(true) }
        .onDisappear { model.setPeaksActive(false) }
    }

    private var header: some View {
        HStack {
            Text("VMX Deck").font(.headline)
            Spacer()
            if model.devices.count > 1 {
                Picker("Output", selection: Binding(
                    get: { device?.id ?? "" },
                    set: { selectedDeviceId = $0 }
                )) {
                    ForEach(model.devices) { d in
                        Text(d.isDefault ? "\(d.name) (Default)" : d.name).tag(d.id)
                    }
                }
                .labelsHidden()
                .pickerStyle(.menu)
                .fixedSize()
            }
        }
    }

    @ViewBuilder
    private func sessions(on device: MixerDevice) -> some View {
        let sessions = model.sessions(on: device)
        if sessions.contains(where: { $0.control == .pendingAuthorization }) {
            PermissionBanner()
        }
        if sessions.isEmpty {
            Text("No apps are playing on this device.")
                .font(.callout)
                .foregroundStyle(.secondary)
        } else {
            // As tall as the list, so every app shows without scrolling, until
            // the panel would run off the screen; past that it scrolls.
            ScrollView {
                VStack(spacing: 10) {
                    ForEach(sessions) { SessionRow(session: $0) }
                }
            }
            .scrollBounceBehavior(.basedOnSize)
            // A scroll view's ideal height is its content's: cap that, then
            // take it, so the list is min(content, cap) tall in one pass.
            .frame(maxHeight: Self.maxSessionListHeight)
            .fixedSize(horizontal: false, vertical: true)
        }
    }

    /// The tallest the session list may grow: the screen's usable height,
    /// less room for the rest of the panel (header, output device,
    /// connections, footer) and the menu bar's margins.
    private static var maxSessionListHeight: CGFloat {
        let screen = NSScreen.main?.visibleFrame.height ?? 800
        return max(160, screen - 320)
    }

    private var footer: some View {
        HStack {
            Button("Settings…") {
                // A menu bar app isn't brought forward on its own, so without
                // this the window opens behind the frontmost app's windows.
                NSApplication.shared.activate()
                openSettings()
            }
            Spacer()
            Button("Quit") { NSApplication.shared.terminate(nil) }
        }
        .buttonStyle(.borderless)
    }
}

/// Shown while macOS has not yet granted System Audio Recording.
struct PermissionBanner: View {
    var body: some View {
        HStack(alignment: .top, spacing: 8) {
            Image(systemName: "lock.shield").foregroundStyle(.orange)
            VStack(alignment: .leading, spacing: 4) {
                Text("To control apps, allow System Audio Recording.")
                    .font(.callout)
                Button("Open Privacy Settings") {
                    if let url = URL(string:
                        "x-apple.systempreferences:com.apple.preference.security?Privacy_AudioCapture")
                    {
                        NSWorkspace.shared.open(url)
                    }
                }
                .buttonStyle(.link)
                .font(.callout)
            }
        }
        .padding(8)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(.orange.opacity(0.1), in: .rect(cornerRadius: 8))
    }
}
