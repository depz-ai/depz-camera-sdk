// SPDX-License-Identifier: Apache-2.0
// What an Android build needs beyond the libraries (Plugins/Android/arm64-v8a/):
//  - the libraries as files on the phone. libdepz_inference looks for its engines beside itself; Unity
//    leaves the libraries packed in the APK, where there is no such folder;
//  - one libc++_shared.so, when another plugin or Unity's own native build brings it too;
//  - the manifest's entries for a USB camera;
//  - the Java class kept when the project lets R8 remove what it thinks unused.
// It is written into the Gradle project Unity generated, after the project's own templates.
using System.IO;
using System.Linq;
using System.Xml.Linq;
using UnityEditor;
using UnityEditor.Android;
using UnityEditor.Build;
using UnityEditor.Build.Reporting;

namespace Depz.Camera.Sdk.Unity.Editor
{
    /// <summary>Checks an Android build's settings and completes its Gradle project.</summary>
    public sealed class DepzAndroidBuildStep : IPreprocessBuildWithReport, IPostGenerateGradleAndroidProject
    {
        /// <summary>The oldest Android the libraries load on: 12.</summary>
        public const int MinSdk = 31;

        private const string Mark = "// DEPZ camera SDK";
        private static readonly XNamespace Android = "http://schemas.android.com/apk/res/android";

        /// <inheritdoc/>
        public int callbackOrder => 1000;   // after the steps of others, which may write the same files anew

        /// <inheritdoc/>
        public void OnPreprocessBuild(BuildReport report)
        {
            if (report.summary.platform != BuildTarget.Android) return;
            var problem = Problem(PlayerSettings.Android.targetArchitectures, (int)PlayerSettings.Android.minSdkVersion,
                Directory.Exists(Path.GetFullPath(DepzEnginesBuildStep.PackageRoot + "/Plugins/Android/arm64-v8a")));
            if (problem != null) throw new BuildFailedException("DEPZ camera SDK: " + problem);
        }

        /// <summary>Why the package cannot be in an Android build with these settings; null: it can.</summary>
        public static string Problem(AndroidArchitecture architectures, int minSdk, bool libraries)
        {
#if !UNITY_6000_0_OR_NEWER
            return "Android needs Unity 6 or newer.";
#else
            if (!libraries) return "this package has no Android libraries.";
            if (architectures != AndroidArchitecture.ARM64)
                return "Android is supported on ARM64 alone. Set Project Settings > Player > Android > Scripting Backend to " +
                       "IL2CPP and Target Architectures to ARM64.";
            if (minSdk < MinSdk)
                return $"Android 12 is the oldest supported. Set Project Settings > Player > Android > Minimum API Level to {MinSdk} or higher.";
            return null;
#endif
        }

        /// <inheritdoc/>
        public void OnPostGenerateGradleAndroidProject(string path)   // .../unityLibrary
        {
            foreach (var module in new[] { path, Path.Combine(path, "..", "launcher") })
                AppendOnce(Path.Combine(module, "build.gradle"),
                    "android {\n    packaging {\n        jniLibs {\n            useLegacyPackaging = true\n" +
                    "            pickFirsts += ['**/libc++_shared.so']\n        }\n    }\n}\n", Mark);
            AppendOnce(Path.Combine(path, "proguard-unity.txt"), "-keep class ai.depz.camera.unity.** { *; }\n", "# DEPZ camera SDK");
            var manifest = Path.Combine(path, "src", "main", "AndroidManifest.xml");
            var doc = XDocument.Load(manifest);
            if (Complete(doc)) doc.Save(manifest);
        }

        /// <summary>Adds what a USB camera and the GPU need to an app's manifest; whether anything was missing.</summary>
        public static bool Complete(XDocument manifest)
        {
            bool Add(string element, string name, bool optional, XElement to = null)
            {
                to = to ?? manifest.Root;
                if (to.Elements(element).Any(e => (string)e.Attribute(Android + "name") == name)) return false;
                var e = new XElement(element, new XAttribute(Android + "name", name));
                if (optional) e.Add(new XAttribute(Android + "required", "false"));   // a phone without it may install the app
                to.Add(e);
                return true;
            }
            var added = Add("uses-permission", "android.permission.CAMERA", false);    // Android asks for it before any USB camera
            added |= Add("uses-permission", "android.permission.INTERNET", false);     // models, a camera's calibration
            added |= Add("uses-feature", "android.hardware.usb.host", true);
            added |= Add("uses-feature", "android.hardware.camera", true);             // the permission alone would demand one
            // Android gives an app the phone's own libraries only by name; litert-gpu opens the first OpenCL there is
            var application = manifest.Root.Element("application");
            if (application == null) manifest.Root.Add(application = new XElement("application"));
            foreach (var library in new[] { "libOpenCL.so", "libOpenCL-pixel.so", "libOpenCL-car.so", "libGLES_mali.so", "libvndksupport.so" })
                added |= Add("uses-native-library", library, true, application);
            return added;
        }

        // Unity may keep the files of the build before: once is enough
        private static void AppendOnce(string file, string text, string mark)
        {
            var had = File.ReadAllText(file);
            if (!had.Contains(mark)) File.WriteAllText(file, had.TrimEnd() + "\n\n" + mark + "\n" + text);
        }
    }
}
