// Makes every app icon from gui/res/chiaking.svg, twice: in gui for final releases, and in gui/beta with a BETA
// badge, which builds use while CMakeLists.txt gives the version a tag. Needs macOS:
//     swift scripts/macos/make-icons.swift
// The macOS icon is the same icon, sized to Apple's icon template.
import AppKit

let lime = NSColor(srgbRed: 0.68, green: 0.78, blue: 0.04, alpha: 1)
let ink = NSColor(srgbRed: 0.055, green: 0.075, blue: 0.10, alpha: 1)

func fail(_ message: String) -> Never {
    FileHandle.standardError.write(Data((message + "\n").utf8))
    exit(1)
}

func load(_ path: String) -> NSImage {
    guard let image = NSImage(contentsOfFile: path) else { fail("Could not read \(path); run this from the repository's root") }
    return image
}

func bitmap(_ pixels: Int, draw: (CGFloat) -> Void) -> NSBitmapImageRep {
    guard let result = NSBitmapImageRep(
        bitmapDataPlanes: nil, pixelsWide: pixels, pixelsHigh: pixels, bitsPerSample: 8, samplesPerPixel: 4,
        hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0
    ) else { fail("Could not make a \(pixels) pixel image") }
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: result)
    NSGraphicsContext.current?.imageInterpolation = .high
    draw(CGFloat(pixels))
    NSGraphicsContext.restoreGraphicsState()
    return result
}

func png(_ image: NSBitmapImageRep) -> Data {
    guard let data = image.representation(using: .png, properties: [:]) else { fail("Could not encode an image") }
    return data
}

func write(_ data: Data, _ path: String) {
    do { try data.write(to: URL(fileURLWithPath: path)) } catch { fail("\(error)") }
    print(path)
}

// The badge across the bottom edge of the icon's tile, as `body` places it. Too small to read below 64 pixels,
// where it is left out; it is moved up where the image leaves too little room below the tile.
func badge(_ label: String, body: NSRect, pixels: Int) {
    guard !label.isEmpty, pixels >= 64 else { return }
    let unit = body.width / 824
    let text = NSAttributedString(string: label, attributes: [
        .font: NSFont.systemFont(ofSize: 92 * unit, weight: .heavy), .foregroundColor: ink, .kern: 6 * unit,
    ])
    let size = text.size()
    let middle = max(body.minY + 16 * unit, 82 * unit)
    let pill = NSRect(x: body.midX - (size.width + 100 * unit) / 2, y: middle - 68 * unit,
                      width: size.width + 100 * unit, height: 136 * unit)
    ink.setFill()
    NSBezierPath(roundedRect: pill.insetBy(dx: -14 * unit, dy: -14 * unit),
                 xRadius: pill.height / 2 + 14 * unit, yRadius: pill.height / 2 + 14 * unit).fill()
    lime.setFill()
    NSBezierPath(roundedRect: pill, xRadius: pill.height / 2, yRadius: pill.height / 2).fill()
    text.draw(at: NSPoint(x: pill.midX - size.width / 2, y: pill.midY - size.height / 2))
}

// The simple icon, whose tile is 104 of its 128 units, drawn with the tile in `body`
let simple = load("gui/res/chiaking.svg")
func drawSimple(in body: NSRect) {
    let scale = body.width / 104
    simple.draw(in: NSRect(x: body.minX - 12 * scale, y: body.minY - 12 * scale, width: 128 * scale, height: 128 * scale))
}

// The simple icon. `margin` is how much of its 12 unit border is kept, of 128 units.
func simpleIcon(_ pixels: Int, margin: CGFloat, label: String) -> NSBitmapImageRep {
    bitmap(pixels) { canvas in
        let scale = canvas / (104 + 2 * margin)
        let body = NSRect(x: margin * scale, y: margin * scale, width: 104 * scale, height: 104 * scale)
        drawSimple(in: body)
        badge(label, body: body, pixels: pixels)
    }
}

// The simple icon in the space the macOS icon template gives the body
func macIcon(_ pixels: Int, label: String) -> NSBitmapImageRep {
    bitmap(pixels) { canvas in
        let unit = canvas / 1024
        let body = NSRect(x: 100 * unit, y: 100 * unit, width: 824 * unit, height: 824 * unit)
        drawSimple(in: body)
        badge(label, body: body, pixels: pixels)
    }
}

// An .ico with a bitmap for each small size, which every Windows tool reads, and a PNG for the largest
func ico(_ sizes: [Int], label: String) -> Data {
    func le<T: FixedWidthInteger>(_ value: T) -> Data { withUnsafeBytes(of: value.littleEndian) { Data($0) } }
    var directory = le(UInt16(0)) + le(UInt16(1)) + le(UInt16(sizes.count))
    var images = Data()
    for size in sizes {
        let image = simpleIcon(size, margin: 4, label: label)
        var data = Data()
        if size >= 256 {
            data = png(image)
        } else {
            data += le(UInt32(40)) + le(Int32(size)) + le(Int32(size * 2)) + le(UInt16(1)) + le(UInt16(32))
            data += Data(count: 24)
            for y in (0 ..< size).reversed() {
                for x in 0 ..< size {
                    let colour = image.colorAt(x: x, y: y)!
                    data += [colour.blueComponent, colour.greenComponent, colour.redComponent, colour.alphaComponent]
                        .map { UInt8(($0 * 255).rounded()) }
                }
            }
            data += Data(count: (size + 31) / 32 * 4 * size)
        }
        directory += [UInt8(size % 256), UInt8(size % 256), 0, 0] + le(UInt16(1)) + le(UInt16(32))
        directory += le(UInt32(data.count)) + le(UInt32(6 + 16 * sizes.count + images.count))
        images += data
    }
    return directory + images
}

// The Steam library's picture stays the same for betas
write(png(simpleIcon(184, margin: 4, label: "")), "gui/res/steam_icon.png")

func icons(in folder: String, label: String) throws {
    try FileManager.default.createDirectory(atPath: folder, withIntermediateDirectories: true)
    write(png(simpleIcon(512, margin: 12, label: label)), "\(folder)/chiaking.png")
    write(ico([16, 20, 24, 32, 40, 48, 64, 128, 256], label: label), "\(folder)/chiaking.ico")

    let iconset = FileManager.default.temporaryDirectory.appendingPathComponent("chiaking-\(getpid()).iconset")
    try FileManager.default.createDirectory(at: iconset, withIntermediateDirectories: true)
    for points in [16, 32, 128, 256, 512] {
        for scale in [1, 2] {
            let name = "icon_\(points)x\(points)\(scale == 2 ? "@2x" : "").png"
            try png(macIcon(points * scale, label: label)).write(to: iconset.appendingPathComponent(name))
        }
    }
    let iconutil = Process()
    iconutil.executableURL = URL(fileURLWithPath: "/usr/bin/iconutil")
    iconutil.arguments = ["-c", "icns", iconset.path, "-o", "\(folder)/chiaking.icns"]
    try iconutil.run()
    iconutil.waitUntilExit()
    try FileManager.default.removeItem(at: iconset)
    guard iconutil.terminationStatus == 0 else { fail("iconutil failed") }
    print("\(folder)/chiaking.icns")
}

try icons(in: "gui", label: "")
try icons(in: "gui/beta", label: "BETA")

// The scalable icon with the badge, in the icon's own units, for the systems that take it over the PNG
do {
    let source = try String(contentsOfFile: "gui/res/chiaking.svg", encoding: .utf8)
    guard let end = source.range(of: "</svg>", options: .backwards) else { fail("gui/res/chiaking.svg has no end") }
    let badge = """
      <g>
        <rect x="39.2" y="103.6" width="49.6" height="20.8" rx="10.4" fill="#0e131a"/>
        <rect x="41" y="105.4" width="46" height="17.2" rx="8.6" fill="#aec70a"/>
        <text x="64" y="118.1" text-anchor="middle" font-family="-apple-system, 'Segoe UI', 'Helvetica Neue', Arial, sans-serif"
              font-size="11.6" font-weight="900" letter-spacing="0.75" fill="#0e131a">BETA</text>
      </g>

    """
    write(Data((source[..<end.lowerBound] + badge + source[end.lowerBound...]).utf8), "gui/beta/chiaking.svg")
}
