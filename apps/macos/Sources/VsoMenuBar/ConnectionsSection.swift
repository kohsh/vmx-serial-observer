// What the host serves: the serial and TCP sources and their clients.

import SwiftUI
import VsoKit

struct ConnectionsSection: View {
    @Environment(VsoModel.self) private var model

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text("Connections").font(.subheadline.weight(.semibold))
            sourceRow(
                symbol: "cable.connector", title: "VSO devices (USB)",
                status: serialStatus.text, color: serialStatus.color)
            sourceRow(
                symbol: "network", title: "Network clients",
                status: tcpStatus.text, color: tcpStatus.color)
            ForEach(model.clients) { client in
                HStack(spacing: 6) {
                    Image(systemName: client.kind == .serial ? "cable.connector" : "network")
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
            if model.tcp.state == .error, !model.tcp.error.isEmpty {
                Text(model.tcp.error)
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

    private var tcpStatus: (text: String, color: Color) {
        switch model.tcp.state {
        case .off: ("Off", .gray)
        case .listening:
            (model.tcp.endpoint.replacingOccurrences(of: "tcp://", with: ""), .green)
        case .error: ("Error", .red)
        }
    }

    private func clientTitle(_ client: ClientInfo) -> String {
        if !client.deviceDescription.isEmpty { return client.deviceDescription }
        return client.endpoint
            .replacingOccurrences(of: "serial://", with: "")
            .replacingOccurrences(of: "tcp://", with: "")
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
