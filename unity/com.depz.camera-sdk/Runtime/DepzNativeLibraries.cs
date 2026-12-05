// SPDX-License-Identifier: Apache-2.0
// Loads the three native libraries in their dependency order before anything else calls them.
//
// Unity finds a plugin by lib<name>.so / lib<name>.dylib / <name>.dll, so the package carries
// libdepz.so (the NuGet package's libdepz.so.1, the same bytes). libdepz_inference and
// libdepz_depth name libdepz by its SONAME (libdepz.so.1, @rpath/libdepz.1.dylib): the
// dynamic loader takes the already loaded libdepz for it, but cannot find it on disk under that
// name. So libdepz is loaded first, then libdepz_inference, then libdepz_depth; Load() calls
// one harmless function of each. It runs by itself when the player starts (before the first
// scene) and when the Editor loads the scripts; call it yourself only to see its error early.
using System;
using System.Runtime.InteropServices;
using UnityEngine;

namespace Depz.Camera.Sdk.Unity
{
    /// <summary>The DEPZ native libraries, loaded in their dependency order.</summary>
    public static class DepzNativeLibraries
    {
        private static readonly object Lock = new object();
        private static string _version;

        [DllImport("depz", CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        private static extern IntPtr depz_version();

        [DllImport("depz_inference", CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        private static extern void depz_engine_list_release(IntPtr list);

        [DllImport("depz_depth", CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        private static extern int depz_pipeline_clear_roi(IntPtr pipeline);

        /// <summary>True once the three libraries are loaded.</summary>
        public static bool IsLoaded
        {
            get { lock (Lock) return _version != null; }
        }

        /// <summary>Loads libdepz, libdepz_inference and libdepz_depth, in that order, once;
        /// the native SDK's version. A library that is missing or does not load:
        /// DllNotFoundException (or EntryPointNotFoundException for a wrong library).</summary>
        public static string Load()
        {
            lock (Lock)
            {
                if (_version != null) return _version;
                var v = Marshal.PtrToStringAnsi(depz_version()) ?? "";
                depz_engine_list_release(IntPtr.Zero);   // releasing nothing: loads libdepz_inference
                depz_pipeline_clear_roi(IntPtr.Zero);    // no pipeline: an invalid-argument status, loads libdepz_depth
                _version = v;
                return v;
            }
        }

#if UNITY_EDITOR || UNITY_STANDALONE
#if UNITY_EDITOR
        [UnityEditor.InitializeOnLoadMethod]
#endif
        [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.SubsystemRegistration)]
        private static void LoadAtStart()
        {
            try
            {
                Load();
            }
            catch (Exception e) when (e is DllNotFoundException || e is EntryPointNotFoundException || e is BadImageFormatException)
            {
                Debug.LogError("DEPZ camera SDK: the native libraries did not load (" + e.GetType().Name + ": " + e.Message +
                               "). Supported: Windows x64, Linux x64, macOS on Apple Silicon; Editor and standalone players.");
            }
        }
#endif
    }
}
