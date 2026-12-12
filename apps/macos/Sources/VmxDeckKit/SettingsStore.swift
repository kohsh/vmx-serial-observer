// Keeps the app's HostSettings in UserDefaults.

import Foundation
import Observation

/// The app's stored settings. Every change is saved at once.
@MainActor
@Observable
public final class SettingsStore {
    public static let key = "hostSettings"

    public var settings: HostSettings {
        didSet { if settings != oldValue { save() } }
    }

    @ObservationIgnored private let defaults: UserDefaults

    public init(defaults: UserDefaults = .standard) {
        self.defaults = defaults
        if let data = defaults.data(forKey: Self.key),
            let stored = try? JSONDecoder().decode(HostSettings.self, from: data)
        {
            settings = stored
        } else {
            settings = HostSettings()
        }
    }

    private func save() {
        if let data = try? JSONEncoder().encode(settings) {
            defaults.set(data, forKey: Self.key)
        }
    }
}
