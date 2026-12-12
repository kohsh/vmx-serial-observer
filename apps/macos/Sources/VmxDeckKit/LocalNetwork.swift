// The addresses this Mac has on the local network, to tell the user where
// to open the web mixer.

import Darwin

public enum LocalNetwork {
    /// This Mac's IPv4 addresses on its up, non-loopback interfaces,
    /// skipping link-local ones (169.254.x.x).
    public static func ipv4Addresses() -> [String] {
        var addresses: [String] = []
        var pList: UnsafeMutablePointer<ifaddrs>?
        guard getifaddrs(&pList) == 0, let pFirst = pList else { return [] }
        defer { freeifaddrs(pList) }
        for pEntry in sequence(first: pFirst, next: { $0.pointee.ifa_next }) {
            let entry = pEntry.pointee
            let flags = Int32(entry.ifa_flags)
            guard let pAddr = entry.ifa_addr, pAddr.pointee.sa_family == UInt8(AF_INET),
                (flags & IFF_UP) != 0, (flags & IFF_LOOPBACK) == 0
            else { continue }
            var host = [CChar](repeating: 0, count: Int(NI_MAXHOST))
            guard
                getnameinfo(
                    pAddr, socklen_t(pAddr.pointee.sa_len), &host, socklen_t(host.count), nil, 0,
                    NI_NUMERICHOST) == 0
            else { continue }
            let address = String(decoding: host.prefix { $0 != 0 }.map { UInt8(bitPattern: $0) }, as: UTF8.self)
            if !address.hasPrefix("169.254."), !addresses.contains(address) { addresses.append(address) }
        }
        return addresses
    }

    /// The URLs to open the web mixer at, for a listening endpoint such as
    /// `http://0.0.0.0:8080`: one per address when it listens on every
    /// interface, otherwise the endpoint itself.
    public static func webMixerURLs(endpoint: String, addresses: [String]) -> [String] {
        let prefix = "http://0.0.0.0:"
        guard endpoint.hasPrefix(prefix) else { return endpoint.isEmpty ? [] : [endpoint] }
        let port = endpoint.dropFirst(prefix.count)
        return addresses.map { "http://\($0):\(port)" }
    }
}
