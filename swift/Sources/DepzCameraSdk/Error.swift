// SPDX-License-Identifier: Apache-2.0
// The one error of the SDK (Python: DepzError): a code, a short English message for logs, and
// details (a JSON object). Every public call throws only it (typed throws).

import CDepz

/// The one error of the SDK: switch on ``code``.
public struct DepzError: Error, Sendable, Equatable, CustomStringConvertible {
    /// The stable code (contracts/errors.json).
    public let code: ErrorCode
    /// A short English line for logs; it may name the command or setting that fixes it, never a
    /// secret. A product's UI words its own text from the code and details. Given empty: the
    /// code's meaning.
    public let message: String
    /// What the code needs said (a serial, a path, ...); empty when nothing.
    public let details: [String: JSONValue]

    /// An error with a message (empty: the code's meaning, as the reference) and details.
    public init(_ code: ErrorCode, _ message: String = "", details: [String: JSONValue] = [:]) {
        self.code = code
        self.message = message.isEmpty ? code.meaning : message
        self.details = details
    }

    /// The details as JSON object text (what the C ABI keeps).
    public var detailsJSON: String { JSONValue.object(details).description }

    /// A short text for logs (what `print` shows).
    public var description: String {
        details.isEmpty ? "\(code.name): \(message)" : "\(code.name): \(message) \(detailsJSON)"
    }

    /// The error of a failed call: its code, message and details as depz_last_error gives them
    /// on this thread. A status errors.json has not becomes `internal` with details {status}.
    static func of(status: depz_status) -> DepzError {
        var e = depz_error_t()
        e.struct_size = UInt32(MemoryLayout<depz_error_t>.size)
        var message = ""
        if depz_last_error(&e) == depzOK, e.code == status {
            // depz_error_t's is cut to 255 bytes: the whole one when the library gives it
            message = (try? text({ depz_last_error_message($0, $1, $2) })) ?? fixedString(e.message)
        }
        var details: [String: JSONValue] = [:]
        if let t = try? text({ depz_last_error_details($0, $1, $2) }), !t.isEmpty {
            switch try? JSONValue.parse(t) {
            case .object(let o)?: details = o
            default: details["details"] = .string(t)   // depz_error_set: not an object, kept as text
            }
        }
        guard let code = ErrorCode(rawValue: status) else {
            details["status"] = .int(Int64(status))
            return DepzError(.internal, message, details: details)
        }
        return DepzError(code, nameInstallCall(message, details), details: details)
    }
}

/// DEPZ_OK (enum depz_status_code imports as its own type; ErrorCode's raw values are the other
/// statuses, checked against the headers by the generator).
let depzOK: depz_status = 0

/// Nothing for DEPZ_OK, else the thread's last error.
@inline(__always)
func check(_ status: depz_status) throws(DepzError) {
    if status != depzOK { throw DepzError.of(status: status) }
}

/// A text result by the C ABI's buffer rule (buf, cap, needed): asks for the size, then reads.
func text(_ call: (UnsafeMutablePointer<CChar>?, Int, UnsafeMutablePointer<Int>) -> depz_status) throws(DepzError) -> String {
    var needed = 0
    let first = call(nil, 0, &needed)
    if first != depzOK && first != ErrorCode.invalidArgument.rawValue { try check(first) }
    if needed == 0 {
        try check(first)
        return ""
    }
    for _ in 0..<4 {
        let cap = needed
        var buf = [CChar](repeating: 0, count: cap)
        let st = buf.withUnsafeMutableBufferPointer { call($0.baseAddress, cap, &needed) }
        if st == depzOK {
            let bytes = buf.prefix { $0 != 0 }.map { UInt8(bitPattern: $0) }
            guard let s = utf8Text(bytes) else {
                throw DepzError(.invalidData, "a text of the library is not UTF-8")
            }
            return s
        }
        if st != ErrorCode.invalidArgument.rawValue || needed <= cap { try check(st) }
    }
    throw DepzError(.internal, "a text result keeps growing")
}

/// A fixed char array of a struct (a tuple of CChar, NUL-terminated within it) as a String.
func fixedString<T>(_ tuple: T) -> String {
    withUnsafeBytes(of: tuple) { raw in
        let bytes = raw.prefix { $0 != 0 }
        return String(decoding: bytes, as: UTF8.self)
    }
}

/// A static C string of the library.
func staticString(_ p: UnsafePointer<CChar>?) -> String {
    guard let p else { return "" }
    return String(cString: p)
}

/// Runs body with a NUL-terminated copy of s; a NUL inside is invalid_argument.
func withCString<R>(_ s: String, _ what: String, _ body: (UnsafePointer<CChar>) throws(DepzError) -> R) throws(DepzError) -> R {
    if s.utf8.contains(0) {
        throw DepzError(.invalidArgument, "\(what) holds a NUL character", details: ["argument": .string(what)])
    }
    var bytes = Array(s.utf8CString)
    return try bytes.withUnsafeMutableBufferPointer { (b) throws(DepzError) -> R in try body(b.baseAddress!) }
}

/// The same for an optional string (nil: NULL).
func withOptionalCString<R>(_ s: String?, _ what: String,
                            _ body: (UnsafePointer<CChar>?) throws(DepzError) -> R) throws(DepzError) -> R {
    guard let s else { return try body(nil) }
    return try withCString(s, what) { (p) throws(DepzError) -> R in try body(p) }
}

/// A timeout as the C ABI's milliseconds (nil: -1, no limit).
func timeoutMs(_ t: Duration?) -> Int32 {
    guard let t else { return -1 }
    let (s, atto) = t.components
    if t < .zero { return 0 }
    if s > Int64(Int32.max) { return Int32.max }
    let ms = s * 1000 + atto / 1_000_000_000_000_000
    return Int32(clamping: ms)
}

/// Owned NUL-terminated copies of strings for a struct the library reads during one call.
final class CStrings {
    private var held: [UnsafeMutablePointer<CChar>] = []

    func add(_ s: String, _ what: String) throws(DepzError) -> UnsafePointer<CChar> {
        if s.utf8.contains(0) {
            throw DepzError(.invalidArgument, "\(what) holds a NUL character", details: ["argument": .string(what)])
        }
        let bytes = s.utf8CString
        let p = UnsafeMutablePointer<CChar>.allocate(capacity: bytes.count)
        bytes.withUnsafeBufferPointer { p.initialize(from: $0.baseAddress!, count: bytes.count) }
        held.append(p)
        return UnsafePointer(p)
    }

    deinit {
        for p in held { p.deallocate() }
    }
}
