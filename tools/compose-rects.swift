// Copy axis-aligned rectangles from one PNG onto another (same dimensions).
//
// Usage: compose-rects.swift BASE OVER OUT x0 y0 x1 y1 [x0 y0 x1 y1 ...]
//
// Used by tools/assemble-campaign-content.py to put MegaMod's 4x starbase menu
// buttons onto Project 6014's starbase art: the buttons are painted into the
// art (they are not drawn by code), and p6014's own ones are sized for its
// smaller label font.

import Foundation
import CoreGraphics
import ImageIO

struct Image {
    var width: Int
    var height: Int
    var pixels: [UInt8]
}

func load(_ path: String) -> Image? {
    guard let src = CGImageSourceCreateWithURL(URL(fileURLWithPath: path) as CFURL, nil),
          let img = CGImageSourceCreateImageAtIndex(src, 0, nil) else { return nil }
    let w = img.width, h = img.height
    var data = [UInt8](repeating: 0, count: w * h * 4)
    let cs = CGColorSpaceCreateDeviceRGB()
    guard let ctx = CGContext(data: &data, width: w, height: h,
                              bitsPerComponent: 8, bytesPerRow: w * 4,
                              space: cs,
                              bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)
    else { return nil }
    ctx.draw(img, in: CGRect(x: 0, y: 0, width: w, height: h))
    return Image(width: w, height: h, pixels: data)
}

func save(_ img: Image, _ path: String) -> Bool {
    let cs = CGColorSpaceCreateDeviceRGB()
    guard let provider = CGDataProvider(data: Data(img.pixels) as CFData),
          let cg = CGImage(width: img.width, height: img.height,
                           bitsPerComponent: 8, bitsPerPixel: 32,
                           bytesPerRow: img.width * 4, space: cs,
                           bitmapInfo: CGBitmapInfo(
                               rawValue: CGImageAlphaInfo.premultipliedLast.rawValue),
                           provider: provider, decode: nil,
                           shouldInterpolate: false,
                           intent: .defaultIntent) else { return false }
    guard let dest = CGImageDestinationCreateWithURL(
            URL(fileURLWithPath: path) as CFURL, "public.png" as CFString, 1, nil)
    else { return false }
    CGImageDestinationAddImage(dest, cg, nil)
    return CGImageDestinationFinalize(dest)
}

let args = CommandLine.arguments
guard args.count >= 8, (args.count - 4) % 4 == 0 else {
    FileHandle.standardError.write(
        "usage: compose-rects BASE OVER OUT x0 y0 x1 y1 [...]\n".data(using: .utf8)!)
    exit(2)
}
guard var base = load(args[1]), let over = load(args[2]) else {
    FileHandle.standardError.write("cannot read input\n".data(using: .utf8)!)
    exit(1)
}
guard base.width == over.width, base.height == over.height else {
    FileHandle.standardError.write("size mismatch\n".data(using: .utf8)!)
    exit(1)
}

var i = 4
while i + 3 < args.count {
    guard let x0 = Int(args[i]), let y0 = Int(args[i + 1]),
          let x1 = Int(args[i + 2]), let y1 = Int(args[i + 3]) else { exit(2) }
    for y in max(0, y0)...min(base.height - 1, y1) {
        for x in max(0, x0)...min(base.width - 1, x1) {
            let o = (y * base.width + x) * 4
            for c in 0..<4 { base.pixels[o + c] = over.pixels[o + c] }
        }
    }
    i += 4
}

if !save(base, args[3]) { exit(1) }
