// SPDX-License-Identifier: Apache-2.0
// Loads libdepz_slam after the SDK's libraries, before anything calls it.
//
// As DepzNativeLibraries does: libdepz_slam names libdepz by its SONAME, and on Linux GCC's OpenMP runtime too
// (libgomp-<hash>.so.1.0.0, a file name Unity does not take for a library: the package carries it as
// libdepz_gomp.so, the same bytes). Both are found among the loaded libraries, so they are loaded first.
using System;
using System.Runtime.InteropServices;
using Depz.Camera.Sdk.Unity;
using UnityEngine;

namespace Depz.Camera.Sdk.Slam.Unity
{
    /// <summary>SLAM's native library, loaded after the SDK's.</summary>
    public static class DepzSlamLibrary
    {
        private static readonly object Lock = new object();
        private static bool _loaded;

        [DllImport("depz_slam", CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        private static extern void depz_slam_session_release(IntPtr session);

#if UNITY_EDITOR_LINUX || (UNITY_STANDALONE_LINUX && !UNITY_EDITOR)
        [DllImport("depz_gomp", CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        private static extern int omp_get_max_threads();
#endif

        /// <summary>True once the library is loaded.</summary>
        public static bool IsLoaded
        {
            get { lock (Lock) return _loaded; }
        }

        /// <summary>Loads the SDK's libraries and SLAM's, once. InvalidOperationException: the two packages are of
        /// different versions; a library that is missing or does not load: DllNotFoundException; a web build, which has no
        /// SLAM: DepzException, ErrorCode.UnsupportedPlatform.</summary>
        public static void Load()
        {
            if (Application.platform == RuntimePlatform.WebGLPlayer) throw new DepzException(ErrorCode.UnsupportedPlatform, "SLAM does not run in a browser");
            lock (Lock)
            {
                if (_loaded) return;
                var sdk = typeof(DepzSdk).Assembly.GetName().Version;
                var slam = typeof(SlamSession).Assembly.GetName().Version;
                if (sdk != slam)
                    throw new InvalidOperationException($"com.depz.camera-sdk is {sdk}, com.depz.camera-sdk.slam is {slam}: install both of the same version");
                DepzNativeLibraries.Load();
#if UNITY_EDITOR_LINUX || (UNITY_STANDALONE_LINUX && !UNITY_EDITOR)
                omp_get_max_threads();
#endif
                depz_slam_session_release(IntPtr.Zero);   // releasing nothing: loads libdepz_slam
                _loaded = true;
            }
        }

#if UNITY_EDITOR || UNITY_STANDALONE || UNITY_ANDROID
#if UNITY_EDITOR
        [UnityEditor.InitializeOnLoadMethod]
#endif
        // after DepzNativeLibraries' own start, which sets Android's folders first
        [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.AfterAssembliesLoaded)]
        private static void LoadAtStart()
        {
            try
            {
                Load();
            }
            catch (Exception e) when (e is DllNotFoundException || e is EntryPointNotFoundException || e is BadImageFormatException || e is InvalidOperationException)
            {
                Debug.LogError("DEPZ camera SDK, SLAM: the native library did not load (" + e.GetType().Name + ": " + e.Message +
                               "). Supported: Windows x64, Linux x64, macOS on Apple Silicon (Editor and players), Android 12 on ARM64.");
            }
        }
#endif
    }
}
