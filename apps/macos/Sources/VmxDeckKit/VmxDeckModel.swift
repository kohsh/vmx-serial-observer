// The observable model the app's views read: AppCore's mixer and client
// state, kept current on the main actor.

import CVmxDeckAppCore
import Foundation
import Observation
import Synchronization

/// AppCore, owned off the main actor so it can be torn down from `deinit`.
private final class CoreHandle: @unchecked Sendable {
    // AppCore is internally synchronized; the handle only owns it.
    var core: vmxdeck.app_core.AppCore
    let relay = WakeRelay()

    init(_ core: vmxdeck.app_core.AppCore) {
        self.core = core
        self.core.setWakeHandler(
            { pContext in
                guard let pContext else { return }
                Unmanaged<WakeRelay>.fromOpaque(pContext).takeUnretainedValue().fire()
            },
            Unmanaged.passUnretained(relay).toOpaque())
    }

    deinit {
        // After this returns no wake can run, so the relay may go.
        core.setWakeHandler(nil, nil)
        core.stop()
    }
}

/// Carries AppCore's background-thread wakes to the main actor, at most one
/// hop in flight at a time.
private final class WakeRelay: @unchecked Sendable {
    private let bPending = Atomic<Bool>(false)
    // Read and written only on the main actor.
    nonisolated(unsafe) weak var model: VmxDeckModel?

    func fire() {
        guard bPending.compareExchange(expected: false, desired: true, ordering: .acquiringAndReleasing).exchanged
        else { return }
        Task { @MainActor in
            self.bPending.store(false, ordering: .releasing)
            self.model?.refresh()
        }
    }
}

/// The app's view of the mixer and the client sources.
@MainActor
@Observable
public final class VmxDeckModel {
    /// Output devices, default first.
    public private(set) var devices: [MixerDevice] = []
    /// App sessions, sorted by device, then name.
    public private(set) var sessions: [MixerSession] = []
    /// Latest peak (0 to 1) per device and session; see `peakKey`.
    public private(set) var peaks: [String: Float] = [:]
    public private(set) var serial = SerialSourceStatus()
    public private(set) var tcp = TcpSourceStatus()
    /// The web mixer source.
    public private(set) var web = WebSourceStatus()
    public private(set) var clients: [ClientInfo] = []
    public private(set) var settings = HostSettings()
    public private(set) var isRunning = false
    /// The last failure, for showing to the user; empty if none.
    public private(set) var lastError = ""

    @ObservationIgnored private let handle: CoreHandle?
    @ObservationIgnored private var peakTimer: Timer?

    /// A model on the system mixer, or the synthetic mock mixer for
    /// previews, demos and tests.
    public init(mockMixer: Bool = false) {
        let core = vmxdeck.app_core.AppCore.create(mockMixer)
        if core.isValid() {
            handle = CoreHandle(core)
            handle?.relay.model = self
        } else {
            handle = nil
            lastError = swiftString(vmxdeck.app_core.AppCore.lastCreateError())
        }
    }

    /// False if the mixer could not be created (see `lastError`).
    public var isAvailable: Bool { handle != nil }

    // MARK: Lifecycle

    /// Starts the mixer and the client sources in `settings`.
    @discardableResult
    public func start(_ settings: HostSettings) -> Bool {
        guard let handle else { return false }
        self.settings = settings
        let bOk = handle.core.start(settings.cxx)
        isRunning = handle.core.isRunning()
        refresh()
        return bOk
    }

    /// Stops the client sources and the mixer.
    public func stop() {
        guard let handle else { return }
        setPeaksActive(false)
        handle.core.stop()
        isRunning = false
        refresh()
    }

    /// Applies new settings, restarting only the sources that changed.
    @discardableResult
    public func apply(_ settings: HostSettings) -> Bool {
        guard let handle else { return false }
        self.settings = settings
        let bOk = handle.core.applySettings(settings.cxx)
        refresh()
        return bOk
    }

    // MARK: Mixer commands

    public func setVolume(_ volume: Float, device: MixerDevice) throws(MixerCommandError) {
        try check(handle?.core.setDeviceVolume(vmxDeckString(device.id), volume))
    }

    public func setMuted(_ bMuted: Bool, device: MixerDevice) throws(MixerCommandError) {
        try check(handle?.core.setDeviceMute(vmxDeckString(device.id), bMuted))
    }

    public func setVolume(_ volume: Float, session: MixerSession) throws(MixerCommandError) {
        try check(
            handle?.core.setSessionVolume(vmxDeckString(session.deviceId), vmxDeckString(session.sessionId), volume))
    }

    public func setMuted(_ bMuted: Bool, session: MixerSession) throws(MixerCommandError) {
        try check(
            handle?.core.setSessionMute(vmxDeckString(session.deviceId), vmxDeckString(session.sessionId), bMuted))
    }

    /// The sessions playing on a device.
    public func sessions(on device: MixerDevice) -> [MixerSession] {
        sessions.filter { $0.deviceId == device.id }
    }

    // MARK: Peaks

    /// Samples peaks at display rate while the mixer is on screen. Off
    /// otherwise, so the app costs nothing when its panel is closed.
    public func setPeaksActive(_ bActive: Bool) {
        guard let handle else { return }
        if bActive == (peakTimer != nil) { return }
        if bActive {
            handle.core.setPeakPeriodMs(33)
            let timer = Timer(timeInterval: 1.0 / 30.0, repeats: true) { [weak self] _ in
                MainActor.assumeIsolated { self?.pollPeaks() }
            }
            RunLoop.main.add(timer, forMode: .common)
            peakTimer = timer
        } else {
            peakTimer?.invalidate()
            peakTimer = nil
            handle.core.setPeakPeriodMs(0)
            peaks = [:]
        }
    }

    /// Takes the peaks sampled since the last call. Public for tests; the
    /// peak timer calls it while peaks are active.
    public func pollPeaks() {
        guard let handle else { return }
        let batch = handle.core.takePeaks()
        if batch.size() == 0 { return }
        var next = peaks
        for i in 0..<batch.size() {
            let p = batch[i]
            let key =
                p.target == .Device
                ? peakKey(deviceId: swiftString(p.deviceId))
                : peakKey(deviceId: swiftString(p.deviceId), sessionId: swiftString(p.sessionId))
            next[key] = p.level
        }
        peaks = next
    }

    // MARK: Refresh

    /// Re-reads whatever changed. Runs after each wake; public for tests.
    public func refresh() {
        guard let handle else { return }
        // The events only say that something changed; the snapshots are
        // small, so re-read them rather than replaying each event.
        if handle.core.takeMixerEvents().size() > 0 || devices.isEmpty {
            readMixer(handle.core.mixerSnapshot())
        }
        if handle.core.takeClientEvents().size() > 0 || !isRunning {
            readClients(handle.core.clientSnapshot())
        }
        isRunning = handle.core.isRunning()
        lastError = swiftString(handle.core.lastError())
    }

    private func readMixer(_ snapshot: vmxdeck.local_mixer.LocalMixerSnapshot) {
        var nextDevices: [MixerDevice] = []
        for i in 0..<snapshot.devices.size() { nextDevices.append(MixerDevice(snapshot.devices[i])) }
        nextDevices.sort { ($0.isDefault ? 0 : 1, $0.name) < ($1.isDefault ? 0 : 1, $1.name) }
        var nextSessions: [MixerSession] = []
        for i in 0..<snapshot.sessions.size() { nextSessions.append(MixerSession(snapshot.sessions[i])) }
        nextSessions.sort {
            ($0.deviceId, $0.isSystemSounds ? 1 : 0, $0.name.lowercased())
                < ($1.deviceId, $1.isSystemSounds ? 1 : 0, $1.name.lowercased())
        }
        if nextDevices != devices { devices = nextDevices }
        if nextSessions != sessions { sessions = nextSessions }
    }

    private func readClients(_ snapshot: vmxdeck.host_service.ClientHostSnapshot) {
        let nextSerial = SerialSourceStatus(snapshot.serial)
        let nextTcp = TcpSourceStatus(snapshot.tcp)
        let nextWeb = WebSourceStatus(snapshot.web)
        var nextClients: [ClientInfo] = []
        for i in 0..<snapshot.clients.size() { nextClients.append(ClientInfo(snapshot.clients[i])) }
        if nextSerial != serial { serial = nextSerial }
        if nextTcp != tcp { tcp = nextTcp }
        if nextWeb != web { web = nextWeb }
        if nextClients != clients { clients = nextClients }
    }

    private func check(_ status: vmxdeck.local_mixer.LocalCommandStatus?) throws(MixerCommandError) {
        guard let status else { throw .backendFailed }
        if let error = MixerCommandError(status) { throw error }
    }
}
