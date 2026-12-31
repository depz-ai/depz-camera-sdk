// SPDX-License-Identifier: Apache-2.0
// How the three libraries are found. The package carries each library under its SONAME
// (libdepz.so.1, libdepz.1.dylib, depz.dll) in runtimes/<rid>/native/, beside its engine
// plugins (depz-engines/). On .NET 5+ a resolver maps the DllImport names (depz,
// depz_inference, depz_depth) to those files, libdepz first; each library finds the others
// beside it (RUNPATH $ORIGIN, @loader_path). On Mono / Unity (netstandard2.1) the runtime's
// own probing applies: see the package README (Unity).
#if NET5_0_OR_GREATER
using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace Depz.Camera.Sdk.Interop
{
    internal static class NativeLoader
    {
        private static readonly object Lock = new object();
        private static readonly Dictionary<string, IntPtr> Loaded = new Dictionary<string, IntPtr>();

#pragma warning disable CA2255 // the resolver must be in place before the first P/Invoke
        [ModuleInitializer]
#pragma warning restore CA2255
        internal static void Init() => NativeLibrary.SetDllImportResolver(typeof(NativeLoader).Assembly, Resolve);

        /// <summary>The resolver of this assembly, and of the optional SLAM one (depz_slam).</summary>
        internal static IntPtr Resolve(string name, Assembly asm, DllImportSearchPath? path)
        {
            if (name != "depz" && name != "depz_inference" && name != "depz_depth" && name != "depz_slam") return IntPtr.Zero;
            lock (Lock)
            {
                if (name != "depz") Load("depz", asm, path);
                return Load(name, asm, path);
            }
        }

        private static IntPtr Load(string name, Assembly asm, DllImportSearchPath? path)
        {
            if (Loaded.TryGetValue(name, out var h)) return h;
            foreach (var dir in Directories())
                foreach (var file in FileNames(name))
                {
                    var full = Path.Combine(dir, file);
                    if (!File.Exists(full)) continue;
                    if (NativeLibrary.TryLoad(full, out h)) return Loaded[name] = h;
                    // a copy that is there and does not load ends the search: the next folders and the
                    // runtime's probing are not tried (they would hide the cause behind DllNotFoundException);
                    // a second try gives the loader's own message, and the handle when it loads after all
                    try { return Loaded[name] = NativeLibrary.Load(full); }
                    catch (Exception e) { throw LoadFailure(name, full, e.Message); }
                }
            foreach (var file in FileNames(name))
                if (NativeLibrary.TryLoad(file, asm, path, out h))
                    return Loaded[name] = h;
            return IntPtr.Zero;   // the runtime's own probing, then DllNotFoundException
        }

        /// <summary>The library is there but does not load: a library it needs is missing, its
        /// initialisation failed (Windows: 0x8007007E, 0x8007045A) or the file itself is bad. On Windows
        /// the Microsoft Visual C++ runtime is told as the cause only when it is one (VcRuntime: its files
        /// missing, or an msvcp140 older than 14.40 in the process); else the loader's own cause. A
        /// DepzException (unavailable) instead of the runtime's DllNotFoundException.</summary>
        internal static DepzException LoadFailure(string name, string path, string cause) =>
            LoadFailure(name, path, cause,
                RuntimeInformation.IsOSPlatform(OSPlatform.Windows) ? VcRuntime.Probe(Path.GetDirectoryName(path)) : null);

        internal static DepzException LoadFailure(string name, string path, string cause, VcRuntime? vc)
        {
            var details = new Dictionary<string, object?>
            {
                ["library"] = path, ["reason"] = "native_load_failed", ["cause"] = cause,
            };
            vc?.AddTo(details);
            var why = vc != null ? vc.Why(cause) : cause + "; a library it needs is missing (ldd / otool -L on it names it)";
            return new DepzException(ErrorCode.Unavailable,
                $"the DEPZ native library '{name}' ({path}) cannot be loaded: {why}", details);
        }

        private static IEnumerable<string> FileNames(string name)
        {
            if (RuntimeInformation.IsOSPlatform(OSPlatform.Windows)) return new[] { name + ".dll" };
            var abi = name == "depz_slam" ? "0" : "1";   // the SONAME's number: SLAM may still change
            if (RuntimeInformation.IsOSPlatform(OSPlatform.OSX)) return new[] { "lib" + name + "." + abi + ".dylib", "lib" + name + ".dylib" };
            return new[] { "lib" + name + ".so." + abi, "lib" + name + ".so" };
        }

        private static IEnumerable<string> Directories()
        {
            var rid = RuntimeInformation.RuntimeIdentifier;   // linux-x64, win-x64, osx-arm64, ...
            var arch = RuntimeInformation.ProcessArchitecture.ToString().ToLowerInvariant();
            var os = RuntimeInformation.IsOSPlatform(OSPlatform.Windows) ? "win"
                : RuntimeInformation.IsOSPlatform(OSPlatform.OSX) ? "osx" : "linux";
            var portable = os + "-" + arch;
            var roots = new List<string>();
            if (AppContext.GetData("NATIVE_DLL_SEARCH_DIRECTORIES") is string dirs)
                roots.AddRange(dirs.Split(new[] { Path.PathSeparator }, StringSplitOptions.RemoveEmptyEntries));
            var b = AppContext.BaseDirectory;
            roots.Add(b);
            roots.Add(Path.Combine(b, "runtimes", rid, "native"));
            roots.Add(Path.Combine(b, "runtimes", portable, "native"));
            return roots;
        }
    }
}
#endif
