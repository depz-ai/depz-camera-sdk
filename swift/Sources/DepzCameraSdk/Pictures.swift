// SPDX-License-Identifier: Apache-2.0
//
// A frame's image as Apple's systems show it.
#if canImport(CoreVideo) && canImport(Accelerate)
import Accelerate
import CoreGraphics
import CoreVideo

extension ImageView {
    /// The image for a Metal texture or a display layer, copied: BGRA (32BGRA) for a colour image, one 32-bit
    /// float a pixel (OneComponent32Float) for disparity and depth. nil for a point cloud, or without memory.
    public func pixelBuffer() -> CVPixelBuffer? {
        let type: OSType
        switch format {
        case .bgr8: type = kCVPixelFormatType_32BGRA
        case .f32: type = kCVPixelFormatType_OneComponent32Float
        default: return nil
        }
        let attributes = [kCVPixelBufferIOSurfacePropertiesKey: [:] as CFDictionary,
                          kCVPixelBufferMetalCompatibilityKey: true] as CFDictionary
        var made: CVPixelBuffer?
        guard CVPixelBufferCreate(nil, Int(width), Int(height), type, attributes, &made) == kCVReturnSuccess,
              let buffer = made, CVPixelBufferLockBaseAddress(buffer, []) == kCVReturnSuccess else { return nil }
        defer { CVPixelBufferUnlockBaseAddress(buffer, []) }
        guard let base = CVPixelBufferGetBaseAddress(buffer),
              copy(to: base, rowBytes: CVPixelBufferGetBytesPerRow(buffer)) else { return nil }
        return buffer
    }

    /// A colour image as a CGImage, copied; nil for any other.
    public func cgImage() -> CGImage? {
        guard format == .bgr8 else { return nil }
        let info = CGBitmapInfo.byteOrder32Little.rawValue | CGImageAlphaInfo.noneSkipFirst.rawValue
        guard let context = CGContext(data: nil, width: Int(width), height: Int(height), bitsPerComponent: 8, bytesPerRow: 0,
                                      space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: info),
              let base = context.data, copy(to: base, rowBytes: context.bytesPerRow) else { return nil }
        return context.makeImage()
    }

    /// The rows into memory of the image's size: BGR with a fourth byte (255), floats as they are.
    private func copy(to base: UnsafeMutableRawPointer, rowBytes: Int) -> Bool {
        withUnsafeBytes { (source: UnsafeRawBufferPointer) -> Bool in
            guard let from = source.baseAddress else { return false }
            if format == .bgr8 {
                var src = vImage_Buffer(data: UnsafeMutableRawPointer(mutating: from), height: vImagePixelCount(height),
                                        width: vImagePixelCount(width), rowBytes: Int(strideBytes))
                var dst = vImage_Buffer(data: base, height: vImagePixelCount(height), width: vImagePixelCount(width),
                                        rowBytes: rowBytes)
                // (the order of the three stays: BGR becomes BGRA)
                return vImageConvert_RGB888toRGBA8888(&src, nil, 255, &dst, false, vImage_Flags(kvImageDoNotTile)) == kvImageNoError
            }
            for y in 0..<Int(height) {
                memcpy(base + y * rowBytes, from + y * Int(strideBytes), Int(width) * format.bytesPerPixel)
            }
            return true
        }
    }
}
#endif
