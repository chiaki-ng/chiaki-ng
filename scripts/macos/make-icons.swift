// Makes every app icon from gui/res/chiaking.svg. Needs macOS:
//     swift scripts/macos/make-icons.swift [label]
// The label, such as beta, is drawn on the macOS icon; leave it out for a final release.
// The macOS icon is the same icon, sized to Apple's icon template.
import AppKit

let label = CommandLine.arguments.count > 1 ? CommandLine.arguments[1].uppercased() : ""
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

// The simple icon. `margin` is how much of its 12 unit border is kept, of 128 units.
let simple = load("gui/res/chiaking.svg")
func simpleIcon(_ pixels: Int, margin: CGFloat) -> NSBitmapImageRep {
    bitmap(pixels) { canvas in
        let scale = canvas / (104 + 2 * margin)
        let offset = -(12 - margin) * scale
        simple.draw(in: NSRect(x: offset, y: offset, width: 128 * scale, height: 128 * scale))
    }
}

// The simple icon in the space the macOS icon template gives the body, with the label on a badge across its
// bottom edge where it can be read
func macIcon(_ pixels: Int) -> NSBitmapImageRep {
    bitmap(pixels) { canvas in
        let unit = canvas / 1024
        let scale = 824 * unit / 104
        simple.draw(in: NSRect(x: (100 - 12 * 824 / 104) * unit, y: (100 - 12 * 824 / 104) * unit,
                               width: 128 * scale, height: 128 * scale))
        // Too small to read at the smallest sizes
        guard !label.isEmpty, pixels >= 64 else { return }
        let text = NSAttributedString(string: label, attributes: [
            .font: NSFont.systemFont(ofSize: 92 * unit, weight: .heavy), .foregroundColor: ink, .kern: 6 * unit,
        ])
        let size = text.size()
        let pill = NSRect(x: (canvas - size.width - 100 * unit) / 2, y: 48 * unit,
                          width: size.width + 100 * unit, height: 136 * unit)
        let edge = NSBezierPath(roundedRect: pill.insetBy(dx: -14 * unit, dy: -14 * unit),
                                xRadius: pill.height / 2 + 14 * unit, yRadius: pill.height / 2 + 14 * unit)
        ink.setFill()
        edge.fill()
        lime.setFill()
        NSBezierPath(roundedRect: pill, xRadius: pill.height / 2, yRadius: pill.height / 2).fill()
        text.draw(at: NSPoint(x: pill.midX - size.width / 2, y: pill.midY - size.height / 2))
    }
}

// An .ico with a bitmap for each small size, which every Windows tool reads, and a PNG for the largest
func ico(_ sizes: [Int]) -> Data {
    func le<T: FixedWidthInteger>(_ value: T) -> Data { withUnsafeBytes(of: value.littleEndian) { Data($0) } }
    var directory = le(UInt16(0)) + le(UInt16(1)) + le(UInt16(sizes.count))
    var images = Data()
    for size in sizes {
        let image = simpleIcon(size, margin: 4)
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

write(png(simpleIcon(512, margin: 12)), "gui/chiaking.png")
write(png(simpleIcon(184, margin: 4)), "gui/res/steam_icon.png")
write(ico([16, 20, 24, 32, 40, 48, 64, 128, 256]), "gui/chiaking.ico")

let iconset = FileManager.default.temporaryDirectory.appendingPathComponent("chiaking-\(getpid()).iconset")
try FileManager.default.createDirectory(at: iconset, withIntermediateDirectories: true)
for points in [16, 32, 128, 256, 512] {
    for scale in [1, 2] {
        let name = "icon_\(points)x\(points)\(scale == 2 ? "@2x" : "").png"
        try png(macIcon(points * scale)).write(to: iconset.appendingPathComponent(name))
    }
}
let iconutil = Process()
iconutil.executableURL = URL(fileURLWithPath: "/usr/bin/iconutil")
iconutil.arguments = ["-c", "icns", iconset.path, "-o", "gui/chiaking.icns"]
try iconutil.run()
iconutil.waitUntilExit()
try FileManager.default.removeItem(at: iconset)
guard iconutil.terminationStatus == 0 else { fail("iconutil failed") }
print("gui/chiaking.icns")
