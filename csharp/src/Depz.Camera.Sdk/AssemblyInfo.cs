// SPDX-License-Identifier: Apache-2.0
using System.Runtime.CompilerServices;

[assembly: InternalsVisibleTo("Depz.Camera.Sdk.Tests")]
// the optional SLAM package (slam/), always of the same version, and its tests
[assembly: InternalsVisibleTo("Depz.Camera.Sdk.Slam")]
[assembly: InternalsVisibleTo("Depz.Camera.Sdk.Slam.Tests")]
