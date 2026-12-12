// The VMX Deck menu bar app: a mixer panel in the menu bar, plus a settings
// window. It runs the host for VMX Deck devices (serial) and, when enabled,
// network clients (TCP).

import AppKit
import SwiftUI
import VmxDeckKit

@main
struct VmxDeckMenuBarApp: App {
    @State private var app = AppState()

    init() {
        if let path = LaunchOptions.value(after: "--snapshot") {
            PanelSnapshot.write(to: path)
            exit(0)
        }
        if let path = LaunchOptions.value(after: "--snapshot-settings") {
            PanelSnapshot.write(to: path, settingsWindow: true)
            exit(0)
        }
    }

    var body: some Scene {
        MenuBarExtra {
            MixerPanel()
                .environment(app.model)
                .environment(app.store)
        } label: {
            Image(nsImage: MenuBarIcon.image(
                connected: app.model.clients.contains { $0.state == .connected }))
                .accessibilityLabel("VMX Deck")
        }
        .menuBarExtraStyle(.window)

        Settings {
            SettingsView()
                .environment(app.model)
                .environment(app.store)
        }
    }
}

/// The model and the stored settings, started together.
@MainActor
@Observable
final class AppState {
    let model: VmxDeckModel
    let store: SettingsStore

    init() {
        model = VmxDeckModel(mockMixer: LaunchOptions.mockMixer)
        store = SettingsStore()
        model.start(store.settings)
        // Apply every settings change as it is made.
        observeSettings()
    }

    private func observeSettings() {
        withObservationTracking {
            _ = store.settings
        } onChange: { [weak self] in
            Task { @MainActor in
                guard let self else { return }
                self.model.apply(self.store.settings)
                self.observeSettings()
            }
        }
    }
}

/// Command-line options, for demos and tests.
enum LaunchOptions {
    /// `--mock-mixer`: a synthetic mixer instead of the system's.
    static var mockMixer: Bool { CommandLine.arguments.contains("--mock-mixer") }

    /// The argument after `option`, e.g. `--snapshot <png>` (render the
    /// panel on the mock mixer and exit).
    static func value(after option: String) -> String? {
        let args = CommandLine.arguments
        guard let i = args.firstIndex(of: option), i + 1 < args.count else { return nil }
        return args[i + 1]
    }
}
