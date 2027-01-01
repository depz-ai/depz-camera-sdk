<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from scripts/docs/first-start.md and Examples/. Do not edit. -->
# Swift SDK: the first start

The first start with a model takes longer than every later one: the model is downloaded, its engine is made, the
camera opens. With TensorRT the engine is built once per model, size and GPU, which takes minutes. Nothing of it
is silent.

## In a terminal

Nothing to do: on macOS and Linux the SDK shows one line by itself when a step takes longer than a second.

```
depz: downloading the model: 12 of 40 MB, 8.1 MB/s, 0:04 left
```

It is shown only where standard error is a terminal, so a service or a pipe gets nothing. `DEPZ_PROGRESS`, or
`Settings(progress:)`, changes it:

| Value | Shown |
|---|---|
| `auto` | the line, in a terminal |
| `off` | nothing |
| `plain` | lines of their own, one every 10 seconds, also into a file |
| `json` | one JSON document a line, for a program that watches this one |

On an iPhone and iPad the SDK never prints anything.

## Your own display

`setProgress` gives the SDK one function for the whole program. It gets a `ProgressEvent`: the step, which of how many
files, the bytes, the speed, the time left, and how long the step has run. It is called on the thread of the call it
is about, at least once a second. A number that is not known is `nil`.

```swift
/// One line for a person: what the start is at.
func line(_ e: ProgressEvent) -> String {
    func mb(_ bytes: Int64) -> String { String(format: "%.1f", Double(bytes) / 1e6) }
    let time = "\(Int(e.elapsed)) s"
    switch e.step {
    case .camera: return "opening the camera \(e.name)"
    case .download where e.detail == .checking: return "\(e.name): checking"
    case .download:
        guard let done = e.done, let total = e.total else { return "\(e.name): connecting" }
        return "\(e.name): \(mb(done)) of \(mb(total)) MB"
    case .prepare where e.detail == .building: return "\(e.name): building, once, \(time)"
    case .prepare: return "\(e.name): preparing the model, \(time)"
    case .picture: return "waiting for the first picture, \(time)"
    case .engines: return "engine files: \(e.name)"
    case .unknown: return e.name   // a later library's
    }
}
try setProgress { e in
    let end = e.state == .end || e.state == .stopped ? "\n" : ""
    FileHandle.standardError.write(Data("\r\(line(e).padding(toLength: 70, withPad: " ", startingAt: 0))\(end)".utf8))
    return interrupted == 0   // false cancels: the call throws aborted
}
```

```swift
try prepareModel(model, variant, engine: engine)   // ahead of the start: an installer, a first screen
let inference = try buildInference(model, variant, engine: engine)
let pipeline = try Pipeline(source: source, stages: [DepthStage(inference)])
try pipeline.start()
let frame = try pipeline.get(timeout: .seconds(60))
```

`downloadModel`, `buildInference`, `prepareModel`, `installEngines` and `Pipeline.start` also take a `progress:`
function for one call; it is then told instead. The wait for the first picture is told to `setProgress`'s function only.
`setProgress(nil)` puts the default back: the terminal's line, nothing on an iPhone and iPad. To show nothing, set `DEPZ_PROGRESS=off`
or `Settings(progress: .off)`.

## Preparing ahead

`prepareModel(_:_:)` downloads the model, makes its engine once and releases it. Call it from an installer or an app's first
screen, and the next start takes its short way. It installs no engine pack: when one is missing, its error names
`installEngines`.

## What is missing on this computer

`check()` looks at the engines, the cameras and their permissions, the model folder and the disk, and names
the one command that repairs each. It writes nothing and opens no camera's stream.

```swift
for c in try check().checks where !c.fix.isEmpty {
    print(c.message, c.fix)
}
```

## Cancelling

Return `false` and the call throws `aborted`. What was downloaded stays and is gone on from the next time; nothing half
made is ever used. For Ctrl+C:

```swift
nonisolated(unsafe) var interrupted: sig_atomic_t = 0
// Ctrl+C: the handler only notes it, the next event (within a second) cancels the call
signal(SIGINT) { _ in interrupted = 1 }
```

Without it Ctrl+C ends the program at once, which is safe too.

## In an app on a Mac, an iPhone or an iPad

These calls block: run them off the main actor, and hand each event to it.

```swift
import DepzCameraSdk
import SwiftUI

@MainActor @Observable final class FirstScreen {
    var text = ""
    var share: Double?
    var ready = false
    private var work: Task<Void, Never>?

    func prepare() {
        work = Task.detached {
            do throws(DepzError) {
                try prepareModel("lite-any-stereo", "v2-s-320x192") { event in
                    DispatchQueue.main.async { self.show(event) }   // in order
                    return !Task.isCancelled             // cancel() ends the call
                }
                await self.finish("")
            } catch {
                await self.finish(error.code == .aborted ? "Cancelled" : error.message)
            }
        }
    }

    func cancel() { work?.cancel() }

    private func show(_ e: ProgressEvent) {
        text = e.step == .download ? "Downloading the model" : "Preparing the model"
        if let done = e.done, let total = e.total, total > 0 { share = Double(done) / Double(total) } else { share = nil }
    }

    private func finish(_ problem: String) {
        text = problem
        share = nil
        ready = problem.isEmpty
    }
}
```

`share` is for a `ProgressView(value:)`; without a value show one that only turns.
