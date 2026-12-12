// One row per device or app session: icon, name, volume, mute and peak.

import AppKit
import SwiftUI
import VmxDeckKit

struct DeviceRow: View {
    @Environment(VmxDeckModel.self) private var model
    let device: MixerDevice
    /// False when the panel's device picker already names it.
    var showsName = true

    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            if showsName {
                Label(device.name, systemImage: "hifispeaker")
                    .font(.subheadline.weight(.semibold))
                    .lineLimit(1)
            }
            VolumeControl(
                volume: device.volume,
                isMuted: device.isMuted,
                peak: model.peaks[peakKey(deviceId: device.id)] ?? 0,
                isEnabled: true,
                setVolume: { try? model.setVolume($0, device: device) },
                setMuted: { try? model.setMuted($0, device: device) })
        }
    }
}

struct SessionRow: View {
    @Environment(VmxDeckModel.self) private var model
    let session: MixerSession

    var body: some View {
        HStack(spacing: 10) {
            AppIcon(session: session).frame(width: 24, height: 24)
            VStack(alignment: .leading, spacing: 2) {
                Text(session.name.isEmpty ? "Unknown App" : session.name)
                    .font(.callout)
                    .lineLimit(1)
                VolumeControl(
                    volume: session.volume,
                    isMuted: session.isMuted,
                    peak: model.peaks[peakKey(deviceId: session.deviceId, sessionId: session.sessionId)] ?? 0,
                    isEnabled: session.isControllable,
                    setVolume: { try? model.setVolume($0, session: session) },
                    setMuted: { try? model.setMuted($0, session: session) })
            }
        }
        .help(session.isControllable ? "" : "This app's volume can't be changed yet.")
    }
}

/// A mute button, a volume slider with the peak drawn under it, and the
/// volume in percent.
struct VolumeControl: View {
    let volume: Float
    let isMuted: Bool
    let peak: Float
    let isEnabled: Bool
    let setVolume: (Float) -> Void
    let setMuted: (Bool) -> Void

    /// The slider's value while it is dragged, so echoes from the mixer
    /// do not make it jump.
    @State private var dragValue: Float?

    var body: some View {
        HStack(spacing: 8) {
            Button {
                setMuted(!isMuted)
            } label: {
                Image(systemName: isMuted ? "speaker.slash.fill" : speakerSymbol)
                    .frame(width: 18)
                    .foregroundStyle(isMuted ? .red : .primary)
            }
            .buttonStyle(.borderless)
            .accessibilityLabel(isMuted ? "Unmute" : "Mute")

            VStack(spacing: 2) {
                Slider(
                    value: Binding(
                        get: { dragValue ?? volume },
                        set: { value in
                            dragValue = value
                            setVolume(value)
                        }),
                    in: 0...1,
                    onEditingChanged: { bEditing in if !bEditing { dragValue = nil } })
                    .controlSize(.small)
                PeakMeter(level: isMuted ? 0 : peak)
            }

            Text("\(Int(((dragValue ?? volume) * 100).rounded()))%")
                .font(.caption.monospacedDigit())
                .foregroundStyle(.secondary)
                .frame(width: 34, alignment: .trailing)
        }
        .disabled(!isEnabled)
    }

    private var speakerSymbol: String {
        switch dragValue ?? volume {
        case ..<0.01: "speaker.fill"
        case ..<0.34: "speaker.wave.1.fill"
        case ..<0.67: "speaker.wave.2.fill"
        default: "speaker.wave.3.fill"
        }
    }
}

/// A thin bar showing the current peak level.
struct PeakMeter: View {
    let level: Float

    var body: some View {
        GeometryReader { geo in
            ZStack(alignment: .leading) {
                Capsule().fill(.quaternary)
                Capsule()
                    .fill(level > 0.9 ? Color.orange : Color.accentColor)
                    .frame(width: geo.size.width * CGFloat(min(max(level, 0), 1)))
                    .animation(.linear(duration: 0.08), value: level)
            }
        }
        .frame(height: 3)
        .accessibilityHidden(true)
    }
}

/// The app's icon: from its running process, else its icon file.
struct AppIcon: View {
    let session: MixerSession

    var body: some View {
        if let image = Self.image(for: session) {
            Image(nsImage: image).resizable().interpolation(.high)
        } else {
            Image(systemName: session.isSystemSounds ? "bell.fill" : "app.dashed")
                .resizable()
                .scaledToFit()
                .foregroundStyle(.secondary)
                .padding(3)
        }
    }

    static func image(for session: MixerSession) -> NSImage? {
        if session.processId != 0,
            let app = NSRunningApplication(processIdentifier: pid_t(session.processId)),
            let icon = app.icon
        {
            return icon
        }
        if !session.iconPath.isEmpty, FileManager.default.fileExists(atPath: session.iconPath) {
            return NSImage(contentsOfFile: session.iconPath)
                ?? NSWorkspace.shared.icon(forFile: session.iconPath)
        }
        return nil
    }
}
