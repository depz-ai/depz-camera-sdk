// SPDX-License-Identifier: Apache-2.0
//
// A value behind a lock. (The standard library's Mutex needs iOS 18; the SDK runs on iOS 17.) The SDK's own and its
// optional packages', not for programs.
import Foundation

@_spi(DepzModule) public final class Locked<Value>: @unchecked Sendable {
    private let lock = NSLock()
    private var value: Value

    public init(_ value: Value) { self.value = value }

    public func withLock<R, E: Error>(_ body: (inout Value) throws(E) -> R) throws(E) -> R {
        lock.lock()
        defer { lock.unlock() }
        return try body(&value)
    }
}
