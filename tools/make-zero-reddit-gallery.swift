#!/usr/bin/env swift
// Compose exact simulator captures without inventing or redrawing interface content.
import AppKit
import Foundation

let root = URL(fileURLWithPath: CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : FileManager.default.currentDirectoryPath)
let output = root.appendingPathComponent(CommandLine.arguments.count > 2 ? CommandLine.arguments[2] : "docs/sonix-zero/reddit")
let panels = [("home", "HOME"), ("sport", "SPORT"), ("flow", "FLOW / QUEUE"), ("lyrics", "FLOW / LYRICS"), ("appearance", "APPEARANCE")]
let width = 32 + panels.count * 512, height = 1024
func color(_ hex: UInt32) -> NSColor {
    NSColor(srgbRed: CGFloat((hex >> 16) & 255) / 255, green: CGFloat((hex >> 8) & 255) / 255, blue: CGFloat(hex & 255) / 255, alpha: 1)
}
for (variant, light) in [("dark-red", false), ("light-blue", true)] {
    guard let bitmap = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: width, pixelsHigh: height, bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0), let context = NSGraphicsContext(bitmapImageRep: bitmap) else { fatalError("Cannot create canvas") }
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = context
    color(light ? 0xEEEDE9 : 0x0B0B0B).setFill()
    NSRect(x: 0, y: 0, width: width, height: height).fill()
    func text(_ value: String, x: Int, top: Int, size: CGFloat, ink: UInt32, bold: Bool = false) {
        let font = NSFont.monospacedSystemFont(ofSize: size, weight: bold ? .semibold : .regular)
        (value as NSString).draw(at: NSPoint(x: CGFloat(x), y: CGFloat(height - top) - font.ascender), withAttributes: [.font: font, .foregroundColor: color(ink)])
    }
    let primary: UInt32 = light ? 0x191919 : 0xF2F2F2
    let secondary: UInt32 = light ? 0x64645F : 0x969696
    let accent: UInt32 = light ? 0x2165B5 : 0xE53935
    text("SONIX ZERO", x: 32, top: 28, size: 38, ink: primary, bold: true)
    text(light ? "LIGHT / BLUE" : "DARK / RED", x: 32, top: 80, size: 18, ink: accent, bold: true)
    text("HiBy R1  /  Nothing OS-inspired interface", x: 1090, top: 46, size: 20, ink: secondary)
    for (index, panel) in panels.enumerated() {
        let x = 32 + index * 512
        let imageURL = output.appendingPathComponent(variant).appendingPathComponent(panel.0 + ".png")
        guard let image = NSImage(contentsOf: imageURL) else { fatalError("Missing capture: \(imageURL.path)") }
        let frame = NSRect(x: x, y: height - 128 - 800, width: 480, height: 800)
        image.draw(in: frame, from: .zero, operation: .sourceOver, fraction: 1)
        color(light ? 0xCBCAC5 : 0x282828).setStroke()
        let border = NSBezierPath(rect: frame.insetBy(dx: -0.5, dy: -0.5)); border.lineWidth = 1; border.stroke()
        text(panel.1, x: x, top: 947, size: 17, ink: secondary)
    }
    text("SIMULATOR PREVIEW  /  DEMO DATA  /  480 × 800", x: 32, top: 991, size: 14, ink: secondary)
    NSGraphicsContext.restoreGraphicsState()
    guard let png = bitmap.representation(using: .png, properties: [:]) else { fatalError("PNG export failed") }
    try png.write(to: output.appendingPathComponent("sonix-zero-" + variant + ".png"))
}
