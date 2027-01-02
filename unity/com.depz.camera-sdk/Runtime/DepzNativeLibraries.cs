// SPDX-License-Identifier: Apache-2.0
// Loads the three native libraries in their dependency order before anything else calls them.
//
// Unity finds a plugin by lib<name>.so / lib<name>.dylib / <name>.dll, so the package carries
// libdepz.so (the NuGet package's libdepz.so.1, the same bytes). libdepz_inference and
// libdepz_depth name libdepz by its SONAME (libdepz.so.1, @rpath/libdepz.1.dylib): the
// dynamic loader takes the already loaded libdepz for it, but cannot find it on disk under that
// name. So libdepz is loaded first, then libdepz_inference, then libdepz_depth; Load() calls
// one harmless function of each. On Android the names carry no number and the order comes by itself;
// there the SDK's data and cache folders are set first. It runs by itself when the player starts (before the first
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
        /// DllNotFoundException (or EntryPointNotFoundException for a wrong library). In a web build there are none:
        /// DepzException, ErrorCode.UnsupportedPlatform.</summary>
        public static string Load()
        {
            if (Application.platform == RuntimePlatform.WebGLPlayer) throw new DepzException(ErrorCode.UnsupportedPlatform, "the native SDK does not run in a browser: use DepzPlayer");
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

#if UNITY_ANDROID && !UNITY_EDITOR
        [DllImport("libc", ExactSpelling = true)]
        private static extern int setenv(string name, string value, int overwrite);

        // An Android app has no home folder. Linux's variables for the two roots are set instead, before the
        // libraries load: so they hold for every Settings that names no folder, whenever it is configured.
        // The app's internal storage, not Application.persistentDataPath and temporaryCachePath: those are on
        // the shared storage, which knows no file locks, and the SDK locks a model's file while it loads it.
        private static void Folders()
        {
            using (var player = new AndroidJavaClass("com.unity3d.player.UnityPlayer"))
            using (var activity = player.GetStatic<AndroidJavaObject>("currentActivity"))
            {
                setenv("XDG_DATA_HOME", Folder(activity, "getFilesDir"), 0);
                setenv("XDG_CACHE_HOME", Folder(activity, "getCacheDir"), 0);
            }
        }

        private static string Folder(AndroidJavaObject activity, string get)
        {
            using (var file = activity.Call<AndroidJavaObject>(get)) return file.Call<string>("getAbsolutePath");
        }
#else
        private static void Folders() { }
#endif

#if UNITY_EDITOR || UNITY_STANDALONE || UNITY_ANDROID
#if UNITY_EDITOR
        [UnityEditor.InitializeOnLoadMethod]
#endif
        [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.SubsystemRegistration)]
        private static void LoadAtStart()
        {
            Folders();
            try
            {
                Load();
            }
            catch (Exception e) when (e is DllNotFoundException || e is EntryPointNotFoundException || e is BadImageFormatException)
            {
                Debug.LogError("DEPZ camera SDK: the native libraries did not load (" + e.GetType().Name + ": " + e.Message +
                               "). Supported: Windows x64, Linux x64, macOS on Apple Silicon (Editor and players), Android 12 on ARM64.");
            }
        }
#endif
    }
}
