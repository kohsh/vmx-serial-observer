// Swift value types for the mixer model, converted from AppCore's C++ types.

import CVmxDeckAppCore

/// An output device.
public struct MixerDevice: Identifiable, Equatable, Sendable {
    public enum State: Sendable { case active, disabled, notPresent, unplugged, unknown }

    public var id: String
    public var name: String
    public var iconPath: String
    public var state: State
    public var isDefault: Bool
    public var volume: Float
    public var isMuted: Bool
}

/// An app's audio session on a device.
public struct MixerSession: Identifiable, Equatable, Sendable {
    public enum State: Sendable { case active, inactive, expired, unknown }
    /// Whether the app may change the session.
    public enum Control: Sendable {
        case full
        /// Waiting for System Audio Recording permission.
        case pendingAuthorization
        case unsupported
    }

    /// `deviceId` and `sessionId` together; unique across devices.
    public var id: String { deviceId + "\u{1F}" + sessionId }
    public var deviceId: String
    public var sessionId: String
    public var processId: UInt32
    public var name: String
    public var iconPath: String
    public var state: State
    public var control: Control
    public var isSystemSounds: Bool
    public var volume: Float
    public var isMuted: Bool

    /// True once the OS lets the app change this session.
    public var isControllable: Bool { control == .full }
}

/// Why a volume or mute command did not apply.
public enum MixerCommandError: Error, Equatable, Sendable {
    case unknownTarget, notControllable, invalidValue, backendFailed
}

/// The key `VmxDeckModel.peaks` uses for a device.
public func peakKey(deviceId: String) -> String { "d\u{1F}" + deviceId }

/// The key `VmxDeckModel.peaks` uses for a session.
public func peakKey(deviceId: String, sessionId: String) -> String {
    "s\u{1F}" + deviceId + "\u{1F}" + sessionId
}

// MARK: - Conversions

func swiftString(_ s: std.string) -> String { String(cString: vmxDeckCStr(s)) }

extension MixerDevice {
    init(_ d: vmxdeck.local_mixer.LocalDevice) {
        let state: State =
            switch d.state {
            case .Active: .active
            case .Disabled: .disabled
            case .NotPresent: .notPresent
            case .Unplugged: .unplugged
            default: .unknown
            }
        self.init(
            id: swiftString(d.id), name: swiftString(d.name),
            iconPath: swiftString(d.iconPath), state: state,
            isDefault: d.bIsDefault, volume: d.volume, isMuted: d.bIsMuted)
    }
}

extension MixerSession {
    init(_ s: vmxdeck.local_mixer.LocalSession) {
        let state: State =
            switch s.state {
            case .Active: .active
            case .Inactive: .inactive
            case .Expired: .expired
            default: .unknown
            }
        self.init(
            deviceId: swiftString(s.deviceId), sessionId: swiftString(s.id),
            processId: s.processId, name: swiftString(s.name),
            iconPath: swiftString(s.iconPath), state: state,
            control: s.controlCapability == .Full
                ? .full
                : (s.controlCapability == .PendingAuthorization
                    ? .pendingAuthorization : .unsupported),
            isSystemSounds: s.bIsSystemSounds, volume: s.volume, isMuted: s.bIsMuted)
    }
}

extension MixerCommandError {
    /// Nil for `Ok`.
    init?(_ status: vmxdeck.local_mixer.LocalCommandStatus) {
        switch status {
        case .Ok: return nil
        case .UnknownTarget: self = .unknownTarget
        case .NotControllable: self = .notControllable
        case .InvalidValue: self = .invalidValue
        default: self = .backendFailed
        }
    }
}
