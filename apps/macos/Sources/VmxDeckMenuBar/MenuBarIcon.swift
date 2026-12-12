// The menu bar icon: mixer faders, with a status dot while a VMX Deck device or a
// network client is connected.

import AppKit

enum MenuBarIcon {
    /// The faders symbol, drawn at the size of other menu bar icons.
    private static let symbolName = "slider.vertical.3"
    private static let pointSize: CGFloat = 15

    /// The status dot's diameter, and the clear ring cut around it so it
    /// stands apart from the faders.
    private static let dotDiameter: CGFloat = 5.5
    private static let ringWidth: CGFloat = 1.5

    /// A template image (macOS tints it for light and dark menu bars).
    static func image(connected: Bool) -> NSImage {
        let config = NSImage.SymbolConfiguration(pointSize: pointSize, weight: .regular)
        guard
            let symbol = NSImage(systemSymbolName: symbolName, accessibilityDescription: "VMX Deck")?
                .withSymbolConfiguration(config)
        else {
            return NSImage()
        }
        guard connected else {
            symbol.isTemplate = true
            return symbol
        }

        // Room for the dot at the top right, like a badge: there it overlaps
        // only the right fader's line, not its knob.
        let overhang = dotDiameter * 0.8
        let size = NSSize(width: symbol.size.width + overhang, height: symbol.size.height)
        let image = NSImage(size: size, flipped: false) { _ in
            symbol.draw(in: NSRect(origin: .zero, size: symbol.size))
            let dot = NSRect(
                x: size.width - dotDiameter, y: size.height - dotDiameter,
                width: dotDiameter, height: dotDiameter)
            if let context = NSGraphicsContext.current {
                context.compositingOperation = .destinationOut
                NSBezierPath(ovalIn: dot.insetBy(dx: -ringWidth, dy: -ringWidth)).fill()
                context.compositingOperation = .sourceOver
            }
            NSColor.black.setFill()
            NSBezierPath(ovalIn: dot).fill()
            return true
        }
        image.isTemplate = true
        image.accessibilityDescription = "VMX Deck, connected"
        return image
    }
}
