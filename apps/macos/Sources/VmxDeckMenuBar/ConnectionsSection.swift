// What the host serves: the serial, TCP and web sources and their clients.

import SwiftUI
import VmxDeckKit

struct ConnectionsSection: View {
    @Environment(VmxDeckModel.self) private var model

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text("Connections").font(.subheadline.weight(.semibold))
            sourceRow(
                symbol: "cable.connector", title: "VMX Deck devices (USB)",
                status: serialStatus.text, color: serialStatus.color)
            sourceRow(
                symbol: "network", title: "Network clients",
                status: networkStatus(model.tcp, scheme: "tcp://").text,
                color: networkStatus(model.tcp, scheme: "tcp://").color)
            sourceRow(
                symbol: "safari", title: "Web mixer",
                status: networkStatus(model.web, scheme: "http://").text,
                color: networkStatus(model.web, scheme: "http://").color)
            ForEach(model.clients) { client in
                HStack(spacing: 6) {
                    Image(systemName: symbol(for: client.kind))
                        .foregroundStyle(.secondary)
                        .frame(width: 16)
                    Text(clientTitle(client)).lineLimit(1).truncationMode(.middle)
                    Spacer()
                    StatusDot(color: clientColor(client))
                    Text(clientState(client)).foregroundStyle(.secondary)
                }
                .font(.caption)
                .padding(.leading, 22)
            }
            ForEach([model.tcp, model.web].filter { $0.state == .error && !$0.error.isEmpty }, id: \.error) {
                source in
                Text(source.error)
                    .font(.caption)
                    .foregroundStyle(.red)
                    .fixedSize(horizontal: false, vertical: true)
            }
        }
    }

    private func sourceRow(symbol: String, title: String, status: String, color: Color) -> some View {
        HStack(spacing: 6) {
            Image(systemName: symbol).foregroundStyle(.secondary).frame(width: 16)
            Text(title)
            Spacer()
            StatusDot(color: color)
            Text(status).foregroundStyle(.secondary)
        }
        .font(.callout)
    }

    private var serialStatus: (text: String, color: Color) {
        switch model.serial.state {
        case .off: ("Off", .gray)
        case .waitingForDevice: ("Waiting for a device", .orange)
        case .serving: ("Connected", .green)
        }
    }

    private func networkStatus(_ source: TcpSourceStatus, scheme: String) -> (text: String, color: Color) {
        switch source.state {
        case .off: ("Off", .gray)
        case .listening:
            (source.endpoint.replacingOccurrences(of: scheme, with: ""), .green)
        case .error: ("Error", .red)
        }
    }

    private func symbol(for kind: ClientInfo.Kind) -> String {
        switch kind {
        case .serial: "cable.connector"
        case .tcp: "network"
        case .web: "safari"
        }
    }

    private func clientTitle(_ client: ClientInfo) -> String {
        if !client.deviceDescription.isEmpty { return client.deviceDescription }
        return client.endpoint
            .replacingOccurrences(of: "serial://", with: "")
            .replacingOccurrences(of: "tcp://", with: "")
            .replacingOccurrences(of: "ws://", with: "")
    }

    private func clientState(_ client: ClientInfo) -> String {
        switch client.state {
        case .waitingForLink: "Waiting"
        case .linkUp: "Linking"
        case .connected: "Connected"
        }
    }

    private func clientColor(_ client: ClientInfo) -> Color {
        switch client.state {
        case .waitingForLink: .gray
        case .linkUp: .orange
        case .connected: .green
        }
    }
}

struct StatusDot: View {
    let color: Color
    var body: some View {
        Circle().fill(color).frame(width: 7, height: 7).accessibilityHidden(true)
    }
}
