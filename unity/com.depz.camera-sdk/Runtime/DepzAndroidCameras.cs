// SPDX-License-Identifier: Apache-2.0
// The cameras on Android. An Android app may not list USB cameras by itself: the user allows each
// one, the app opens it and hands it to the SDK. This class does that, so that DepzSdk.ScanCameras,
// DepzSdk.FindCamera and CameraSource work as on a computer. The USB side is Plugins/Android/DepzUsb.java.
using System;
using System.Collections.Generic;
using UnityEngine;

namespace Depz.Camera.Sdk.Unity
{
    /// <summary>Whether the app has a camera (<see cref="DepzAndroidCameras.Access"/>).</summary>
    public enum DepzCameraAccess
    {
        /// <summary><see cref="DepzAndroidCameras.Start"/> was not called.</summary>
        Stopped,
        /// <summary>No DEPZ camera is plugged in.</summary>
        NoCamera,
        /// <summary>The user is being asked.</summary>
        Asking,
        /// <summary>The user did not give the app the CAMERA permission, without which Android gives it no USB camera.</summary>
        CameraPermissionRefused,
        /// <summary>The user did not let the app use this USB camera.</summary>
        UsbPermissionRefused,
        /// <summary>A camera is there, and the SDK has it. On a computer always: the system lists the cameras.</summary>
        Ready,
    }

    /// <summary>Asks the user for the camera on Android and hands it to the SDK. On a computer there is
    /// nothing to ask: every call does nothing and <see cref="Access"/> is Ready, so one script serves
    /// both. Call it on Unity's main thread; <see cref="Changed"/> comes there too.</summary>
    public static class DepzAndroidCameras
    {
        /// <summary><see cref="Access"/> changed, or a camera came or went.</summary>
        public static event Action Changed;

#if UNITY_ANDROID && !UNITY_EDITOR
        private const string CameraPermission = "android.permission.CAMERA";

        private static readonly Dictionary<string, string> Serials = new Dictionary<string, string>();   // node -> serial
        private static readonly HashSet<string> Refused = new HashSet<string>();
        private static readonly HashSet<string> Asking = new HashSet<string>();
        private static AndroidJavaObject _usb;
        private static Hears _hears;
        private static bool _cameraAsked;

        /// <summary>Whether the app has a camera now.</summary>
        public static DepzCameraAccess Access { get; private set; } = DepzCameraAccess.Stopped;

        /// <summary>Begins: asks for the cameras that are plugged in and for every one that comes. Called
        /// again, it asks anew for what the user refused (a button "Allow the camera").</summary>
        public static void Start()
        {
            if (_usb == null)
            {
                _hears = new Hears();
                using (var player = new AndroidJavaClass("com.unity3d.player.UnityPlayer"))
                using (var activity = player.GetStatic<AndroidJavaObject>("currentActivity"))
                    _usb = new AndroidJavaObject("ai.depz.camera.unity.DepzUsb", activity, _hears);
                Application.focusChanged += OnFocus;
            }
            _cameraAsked = false;
            Look(true);
        }

        /// <summary>Ends, and takes the cameras back from the SDK. What is open on one runs on.</summary>
        public static void Stop()
        {
            if (_usb == null) return;
            Application.focusChanged -= OnFocus;
            _usb.Call("stop");
            _usb.Dispose();
            _usb = null;
            _hears = null;
            foreach (var serial in Serials.Values) DepzSdk.RemoveUsbDevice(serial);
            Serials.Clear();
            Refused.Clear();
            Asking.Clear();
            Tell();
        }

        // an answer to Android's question, whoever asked it, gives the window its focus back
        private static void OnFocus(bool focused)
        {
            if (focused) Look(false);
        }

        private static void Look(bool again)
        {
            if (_usb.Call<bool>("attached") && !CameraAllowed)
            {
                if (!_cameraAsked)
                {
                    _cameraAsked = true;
                    Access = DepzCameraAccess.Asking;
                    UnityEngine.Android.Permission.RequestUserPermission(CameraPermission);
                    Changed?.Invoke();
                    return;
                }
            }
            else _usb.Call("look", again);
            Tell();
        }

        private static bool CameraAllowed => UnityEngine.Android.Permission.HasUserAuthorizedPermission(CameraPermission);

        private static void Tell()
        {
            Access = _usb == null ? DepzCameraAccess.Stopped
                : Serials.Count > 0 ? DepzCameraAccess.Ready
                : !_usb.Call<bool>("attached") ? DepzCameraAccess.NoCamera
                : !CameraAllowed ? DepzCameraAccess.CameraPermissionRefused
                : Asking.Count > 0 ? DepzCameraAccess.Asking
                : Refused.Count > 0 ? DepzCameraAccess.UsbPermissionRefused
                : DepzCameraAccess.NoCamera;
            Changed?.Invoke();
        }

        // DepzUsb.Listener: called on Android's main thread, which is not Unity's
        private sealed class Hears : AndroidJavaProxy
        {
            public Hears() : base("ai.depz.camera.unity.DepzUsb$Listener") { }

#pragma warning disable IDE1006   // the names are Java's
            public void changed() => OnMain(() =>
            {
                _cameraAsked = false;   // a camera plugged in is a new reason to ask
                Look(false);
            });

            public void asking(string node) => OnMain(() =>
            {
                Asking.Add(node);
                Refused.Remove(node);
                Tell();
            });

            public void refused(string node) => OnMain(() =>
            {
                Asking.Remove(node);
                Refused.Add(node);
                Tell();
            });

            public void opened(string node, int fd)
            {
                string serial = null, problem = null;
                try { serial = DepzSdk.AddUsbDevice(fd).Serial; }   // here: the descriptor is open during this call only
                catch (Exception e) { problem = e.Message; }        // none may pass into Java
                OnMain(() =>
                {
                    Asking.Remove(node);
                    Refused.Remove(node);
                    if (serial != null) Serials[node] = serial;
                    else Debug.LogWarning("DEPZ camera SDK: the camera at " + node + " is not used: " + problem);
                    Tell();
                });
            }

            public void gone(string node) => OnMain(() =>
            {
                Asking.Remove(node);
                Refused.Remove(node);
                if (Serials.TryGetValue(node, out var serial))
                {
                    Serials.Remove(node);
                    if (!Serials.ContainsValue(serial)) DepzSdk.RemoveUsbDevice(serial);   // else it came back at another node
                }
                Tell();
            });
#pragma warning restore IDE1006

            private void OnMain(Action what) => DepzUnityProgress.Post(() =>
            {
                if (ReferenceEquals(this, _hears)) what();   // not after Stop
            });
        }
#else
        /// <summary>Whether the app has a camera now.</summary>
        public static DepzCameraAccess Access => DepzCameraAccess.Ready;

        /// <summary>Begins: asks for the cameras that are plugged in and for every one that comes. Called
        /// again, it asks anew for what the user refused (a button "Allow the camera").</summary>
        public static void Start() => Changed?.Invoke();

        /// <summary>Ends, and takes the cameras back from the SDK. What is open on one runs on.</summary>
        public static void Stop() { }
#endif
    }
}
