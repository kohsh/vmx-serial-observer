// `--snapshot <png>` and `--snapshot-settings <png>`: render the mixer
// panel or the settings window on the mock mixer into a PNG, for checking
// the UI and for the docs.

import AppKit
import SwiftUI
import VmxDeckKit

@MainActor
enum PanelSnapshot {
    static func write(to path: String, settingsWindow: Bool = false) {
        let model = VmxDeckModel(mockMixer: true)
        var settings = HostSettings()
        settings.serialEnabled = false // never touch a real device
        settings.tcpEnabled = true
        settings.tcpPort = 0
        settings.webEnabled = true
        settings.webBindHost = HostSettings.loopback
        settings.webPort = 0
        model.start(settings)
        model.setPeaksActive(true)
        // Let the mock mixer announce itself and animate a few peaks.
        RunLoop.main.run(until: Date().addingTimeInterval(0.5))
        model.refresh()
        model.pollPeaks()

        let store = SettingsStore(defaults: UserDefaults(suiteName: "vmxdeck.snapshot")!)
        store.settings = settings
        let content: AnyView = settingsWindow ? AnyView(SettingsView()) : AnyView(MixerPanel())
        let view = content
            .environment(model)
            .environment(store)
            .background(Color(nsColor: .windowBackgroundColor))
        let host = NSHostingView(rootView: view)
        host.frame = CGRect(origin: .zero, size: host.fittingSize)
        let window = NSWindow(contentRect: host.frame, styleMask: [.borderless], backing: .buffered, defer: false)
        window.contentView = host
        host.layoutSubtreeIfNeeded()

        guard let rep = host.bitmapImageRepForCachingDisplay(in: host.bounds) else { return }
        host.cacheDisplay(in: host.bounds, to: rep)
        try? rep.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: path))
        model.stop()
    }
}
