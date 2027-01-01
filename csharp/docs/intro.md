<!-- SPDX-License-Identifier: Apache-2.0 -->
# C# / Unity SDK

`Depz.Camera.Sdk` is the DEPZ camera SDK for .NET and Unity: the C# binding over the native
SDK's C libraries (`libdepz`, `libdepz_inference`, `libdepz_depth`). It turns a DEPZ stereo or
mono camera, or an MKV recording of one, into frame-numbered packets of raw and rectified eyes,
disparity, metric depth and a point cloud. The package carries the native libraries for each
platform: nothing else to install. Its names follow the Python SDK's, one by one.

| | |
|---|---|
| Frameworks | `netstandard2.1` (Unity 2021.3 or newer, Mono) and `net8.0` (trimmable, NativeAOT-compatible) |
| Platforms | linux-x64, linux-arm64, win-x64, win-arm64 (Windows 11 on ARM64, since 0.4.0), osx-arm64 (macOS 15 Sequoia or newer, Apple Silicon: a preview) |
| Licence | the package is under the DEPZ Camera Software License Agreement (`licenses/EULA`): its native libraries carry closed parts and work with DEPZ cameras. The C# sources are Apache-2.0 |

## Install

```bash
dotnet add package Depz.Camera.Sdk
```

Without access to nuget.org: download `Depz.Camera.Sdk.<version>.nupkg` from the GitHub
Release, put it in a folder and add that folder as a package source
(`dotnet nuget add source <folder>`).

**Unity**: the package `com.depz.camera-sdk` (Unity 2021.3 or newer, Mono and IL2CPP; the
Editor and players on Windows x64, Linux x64 and macOS on Apple Silicon; not Android or iOS), by git URL
`https://github.com/depz-ai/depz-camera-sdk.git?path=unity/com.depz.camera-sdk#v<version>` or
from the release's `com.depz.camera-sdk-<version>.tgz`. It is the same assembly as this
package's `netstandard2.1` build, with the same native libraries: the [guide](guide.md#unity).

## Next

- [Guide](guide.md): a first program, errors and lifetimes, your own stages and models, logs,
  Unity, IL2CPP and NativeAOT.
- [API reference](api.md): every public type and member with its documentation.
- Each camera family: its models, capture modes and controls (the links at the top of the
  API reference).
