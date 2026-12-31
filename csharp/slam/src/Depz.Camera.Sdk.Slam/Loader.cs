// SPDX-License-Identifier: Apache-2.0
#if NET5_0_OR_GREATER
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using Depz.Camera.Sdk.Interop;

namespace Depz.Camera.Sdk.Slam
{
    /// <summary>libdepz_slam is found where the SDK's libraries are (NativeLoader.cs).</summary>
    internal static class Loader
    {
#pragma warning disable CA2255 // the resolver must be in place before the first P/Invoke
        [ModuleInitializer]
#pragma warning restore CA2255
        internal static void Init() => NativeLibrary.SetDllImportResolver(typeof(Loader).Assembly, NativeLoader.Resolve);
    }
}
#endif
