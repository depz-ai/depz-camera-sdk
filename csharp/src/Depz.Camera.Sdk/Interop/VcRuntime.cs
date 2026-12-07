// SPDX-License-Identifier: Apache-2.0
// What of the Microsoft Visual C++ runtime a Windows process has when a DEPZ library is there and
// does not load (the Java port's VcRuntime, the same detail keys): the version of the msvcp140 it
// uses (the one already in the process, else the first the loader finds) and the runtime's files
// no folder of the search has. The runtime is blamed only when it is the cause: files missing, or
// an msvcp140 older than 14.40 in use; otherwise the loader's own cause is told (a damaged or
// wrong-architecture library).
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;

namespace Depz.Camera.Sdk.Interop
{
    internal sealed class VcRuntime
    {
        /// <summary>The runtime's files a process of <paramref name="arch"/> ("x64", "arm64", ...) needs:
        /// vcruntime140_1.dll (the x64 FH4 exception handler) only on x64. vc_redist.arm64 has no ARM64 one
        /// (only the x64 file, for emulated x64 processes) and an ARM64 depz.dll never imports it.</summary>
        internal static IReadOnlyList<string> FilesFor(string arch)
        {
            var files = new List<string> { "msvcp140.dll", "msvcp140_1.dll", "concrt140.dll", "vcruntime140.dll" };
            if (arch == "x64") files.Add("vcruntime140_1.dll");
            return files;
        }

        /// <summary>The msvcp140 in use ("14.36.32532.0"), null when not known.</summary>
        internal string? Msvcp140 { get; }
        /// <summary>The runtime's files found in no folder of the search.</summary>
        internal IReadOnlyList<string> Missing { get; }
        /// <summary>The process's architecture: "arm64" names vc_redist.arm64, anything else vc_redist.x64.</summary>
        internal string Arch { get; }

        internal VcRuntime(string? msvcp140, IReadOnlyList<string> missing, string arch)
        {
            Msvcp140 = string.IsNullOrEmpty(msvcp140) ? null : msvcp140;
            Missing = missing;
            Arch = arch;
        }

        internal string Redist => Arch == "arm64" ? "vc_redist.arm64" : "vc_redist.x64";
        internal string RedistUrl => $"https://aka.ms/vs/17/release/{Redist}.exe";

        /// <summary>The msvcp140 in use is older than 14.40 (false when its version is not known).</summary>
        internal bool Old
        {
            get
            {
                if (Msvcp140 == null) return false;
                var p = Msvcp140.Split('.');
                if (!int.TryParse(p[0], out var major)) return false;
                var minor = 0;
                if (p.Length > 1 && !int.TryParse(p[1], out minor)) return false;
                return major < 14 || (major == 14 && minor < 40);
            }
        }

        /// <summary>Why the library does not load and what to do; <paramref name="cause"/> is the
        /// loader's own message, told when the runtime is not the cause.</summary>
        internal string Why(string cause)
        {
            if (Missing.Count > 0)
            {
                var files = string.Join(", ", Missing);
                return Old
                    ? $"the Microsoft Visual C++ runtime 14.40+ is needed: {files} not found, and an older msvcp140 " +
                      $"({Msvcp140}) is loaded first in this process (an app-local copy next to the program, or a host that " +
                      $"ships one); install {Redist} ({RedistUrl}) and remove or update the older copy"
                    : $"the Microsoft Visual C++ runtime 14.40+ is needed: {files} not found; install {Redist} ({RedistUrl})";
            }
            if (Old)
                return $"the Microsoft Visual C++ runtime 14.40+ is needed, and an older msvcp140 ({Msvcp140}) is loaded " +
                       "first in this process (an app-local copy next to the program, or a host that ships one, such as " +
                       $"Oracle JDK 22); remove or update that copy ({Redist}: {RedistUrl})";
            return cause + " (the Visual C++ runtime is in place" + (Msvcp140 != null ? $", msvcp140 {Msvcp140}" : "") +
                   "; the library itself may be damaged or for another architecture)";
        }

        /// <summary>The details it adds to the DepzException: msvcp140_version (when known) and vc_runtime_missing.</summary>
        internal void AddTo(IDictionary<string, object?> details)
        {
            if (Msvcp140 != null) details["msvcp140_version"] = Msvcp140;
            details["vc_runtime_missing"] = Missing.ToList();
        }

        /// <summary>This process's runtime, for a library in <paramref name="libraryDir"/> (Windows only; what
        /// cannot be read stays unknown).</summary>
        internal static VcRuntime Probe(string? libraryDir)
        {
            var arch = RuntimeInformation.ProcessArchitecture.ToString().ToLowerInvariant();
            var search = new List<string>();
            if (!string.IsNullOrEmpty(libraryDir)) search.Add(libraryDir!);
            search.Add(AppContext.BaseDirectory);
            var root = Environment.GetEnvironmentVariable("SystemRoot");
            search.Add(Path.Combine(string.IsNullOrEmpty(root) ? @"C:\Windows" : root!, "System32"));
            foreach (var d in (Environment.GetEnvironmentVariable("PATH") ?? "").Split(';'))
                if (!string.IsNullOrWhiteSpace(d)) search.Add(d.Trim());
            var missing = new List<string>();
            string? firstMsvcp = null;
            foreach (var f in FilesFor(arch))
            {
                string? found = null;
                foreach (var d in search)
                {
                    try
                    {
                        var p = Path.Combine(d, f);
                        if (File.Exists(p)) { found = p; break; }
                    }
                    catch (ArgumentException) { }   // a PATH entry that is no path
                }
                if (found == null) missing.Add(f);
                else if (f == "msvcp140.dll") firstMsvcp = found;
            }
            string? version = null;
            try { version = FileVersionOf(LoadedPath("msvcp140.dll") ?? firstMsvcp); }
            catch (Exception) { }   // the version stays unknown
            return new VcRuntime(version, missing, arch);
        }

        static string? FileVersionOf(string? file)
        {
            if (file == null) return null;
            var v = FileVersionInfo.GetVersionInfo(file);
            return v.FileMajorPart == 0 && v.FileMinorPart == 0
                ? null
                : $"{v.FileMajorPart}.{v.FileMinorPart}.{v.FileBuildPart}.{v.FilePrivatePart}";
        }

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
        static extern IntPtr GetModuleHandleW(string name);

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
        static extern int GetModuleFileNameW(IntPtr module, StringBuilder name, int size);

        /// <summary>The file of a module already in the process, if it is.</summary>
        static string? LoadedPath(string module)
        {
            var h = GetModuleHandleW(module);
            if (h == IntPtr.Zero) return null;
            var b = new StringBuilder(32768);
            var n = GetModuleFileNameW(h, b, b.Capacity);
            return n <= 0 || n >= b.Capacity ? null : b.ToString(0, n);
        }
    }
}
