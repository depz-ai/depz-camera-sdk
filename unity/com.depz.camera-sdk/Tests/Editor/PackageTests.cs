// SPDX-License-Identifier: Apache-2.0
// EditMode: the native libraries load in the Editor in their order, the binding reaches them,
// the plugins' import settings are what the package promises, the build steps are in place.
using System.IO;
using System.Linq;
using System.Xml.Linq;
using Depz.Camera.Sdk.Unity.Editor;
using NUnit.Framework;
using UnityEditor;

namespace Depz.Camera.Sdk.Unity.Tests
{
    public sealed class PackageTests
    {
        private const string Root = DepzEnginesBuildStep.PackageRoot;

        [Test]
        public void TheNativeLibrariesLoadAndTheBindingReachesThem()
        {
            var v = DepzNativeLibraries.Load();
            Assert.That(DepzNativeLibraries.IsLoaded);
            Assert.That(v, Is.Not.Empty);
            Assert.That(DepzSdk.Version, Is.EqualTo(v));   // the binding's own DllImport, the same library
        }

        [Test]
        public void ScanningForCamerasWorksWithoutACamera()
        {
            Assert.That(DepzSdk.ScanCameras(), Is.Not.Null);
        }

        [Test]
        public void ABadRecordingIsADepzExceptionWithItsCode()
        {
            var e = Assert.Throws<DepzException>(() =>
            {
                using (var src = new MkvSource(Path.Combine(Path.GetTempPath(), "depz-no-such-file.mkv"))) src.Open();
            });
            Assert.That(e.Code.Value(), Is.Not.Empty);
        }

        [TestCase(BuildTarget.StandaloneLinux64, "Plugins/Linux/x86_64", "libdepz", ".so")]
        [TestCase(BuildTarget.StandaloneWindows64, "Plugins/Windows/x86_64", "depz", ".dll")]
        [TestCase(BuildTarget.StandaloneOSX, "Plugins/macOS/arm64", "libdepz", ".dylib")]
        public void EachLibraryIsForItsEditorAndPlayerOnly(BuildTarget target, string folder, string stem, string ext)
        {
            if (!Directory.Exists(Path.Combine(Root, folder))) Assert.Ignore($"this package has no {folder}");
            Assert.That(DepzEnginesBuildStep.PluginsOf(target)?.Folder, Is.EqualTo(folder));
            foreach (var lib in new[] { "", "_inference", "_depth" })
            {
                var imp = (PluginImporter)AssetImporter.GetAtPath($"{Root}/{folder}/{stem}{lib}{ext}");
                Assert.That(imp, Is.Not.Null, $"{stem}{lib}{ext}");
                Assert.That(imp.isNativePlugin);
                Assert.That(imp.GetCompatibleWithPlatform(target), $"{stem}{lib}{ext} for {target}");
                Assert.That(imp.GetCompatibleWithEditor());
                foreach (var other in new[] { BuildTarget.StandaloneLinux64, BuildTarget.StandaloneWindows64, BuildTarget.StandaloneOSX, BuildTarget.Android })
                    if (other != target)
                        Assert.That(imp.GetCompatibleWithPlatform(other), Is.False, $"{stem}{lib}{ext} for {other}");
            }
            foreach (var engine in Directory.GetFiles(Path.Combine(Root, folder, "depz-engines"), "*" + ext, SearchOption.AllDirectories))
            {
                var imp = (PluginImporter)AssetImporter.GetAtPath(engine.Replace('\\', '/'));
                Assert.That(imp.GetCompatibleWithEditor(), Is.False, engine);
                Assert.That(imp.GetCompatibleWithPlatform(target), Is.False, engine);
            }
        }

        [Test]
        public void AndroidsLibrariesAndJavaAreForAndroidAlone()
        {
            const string folder = Root + "/Plugins/Android";
            if (!Directory.Exists(folder + "/arm64-v8a")) Assert.Ignore("this package has no Android libraries");
            var libraries = Directory.GetFiles(folder + "/arm64-v8a", "*.so").Select(p => p.Replace('\\', '/')).ToArray();
            Assert.That(libraries.Select(Path.GetFileName), Is.SupersetOf(new[] { "libdepz.so", "libdepz_inference.so", "libdepz_depth.so" }));
            foreach (var path in libraries.Append(folder + "/DepzUsb.java"))
            {
                var imp = (PluginImporter)AssetImporter.GetAtPath(path);
                Assert.That(imp, Is.Not.Null, path);
                Assert.That(imp.GetCompatibleWithPlatform(BuildTarget.Android), path);
                Assert.That(imp.GetCompatibleWithEditor(), Is.False, path);
                foreach (var other in new[] { BuildTarget.StandaloneLinux64, BuildTarget.StandaloneWindows64, BuildTarget.StandaloneOSX })
                    Assert.That(imp.GetCompatibleWithPlatform(other), Is.False, $"{path} for {other}");
                if (path.EndsWith(".so")) Assert.That(imp.GetPlatformData(BuildTarget.Android, "CPU"), Is.EqualTo("ARM64"), path);
            }
        }

#if UNITY_6000_0_OR_NEWER
        [TestCase(AndroidArchitecture.ARM64, 31, true, null)]
        [TestCase(AndroidArchitecture.ARM64, 30, true, "Minimum API Level")]
        [TestCase(AndroidArchitecture.ARMv7, 31, true, "ARM64")]
        [TestCase(AndroidArchitecture.ARM64 | AndroidArchitecture.ARMv7, 31, true, "ARM64")]
        [TestCase(AndroidArchitecture.ARM64, 31, false, "no Android libraries")]
        public void AnAndroidBuildThatCannotRunIsStopped(AndroidArchitecture architectures, int minSdk, bool libraries, string says)
        {
            var problem = DepzAndroidBuildStep.Problem(architectures, minSdk, libraries);
            if (says == null) Assert.That(problem, Is.Null);
            else Assert.That(problem, Does.Contain(says));
        }
#endif

        [Test]
        public void TheAndroidProjectGetsWhatACameraNeedsOnce()
        {
            var root = Path.Combine(Path.GetTempPath(), "depz-gradle-" + System.Guid.NewGuid().ToString("N"));
            var library = Path.Combine(root, "unityLibrary");
            var manifest = Path.Combine(library, "src", "main", "AndroidManifest.xml");
            Directory.CreateDirectory(Path.GetDirectoryName(manifest));
            Directory.CreateDirectory(Path.Combine(root, "launcher"));
            File.WriteAllText(Path.Combine(library, "build.gradle"), "android { }\n");
            File.WriteAllText(Path.Combine(root, "launcher", "build.gradle"), "android { }\n");
            File.WriteAllText(Path.Combine(library, "proguard-unity.txt"), "-keep class x\n");
            File.WriteAllText(manifest, "<manifest xmlns:android=\"http://schemas.android.com/apk/res/android\">" +
                "<uses-permission android:name=\"android.permission.CAMERA\" /><application /></manifest>");
            new DepzAndroidBuildStep().OnPostGenerateGradleAndroidProject(library);
            new DepzAndroidBuildStep().OnPostGenerateGradleAndroidProject(library);   // the next build on the same files
            foreach (var module in new[] { library, Path.Combine(root, "launcher") })
            {
                var gradle = File.ReadAllText(Path.Combine(module, "build.gradle"));
                Assert.That(gradle, Does.StartWith("android { }"));
                Assert.That(gradle.Split(new[] { "useLegacyPackaging = true" }, System.StringSplitOptions.None).Length, Is.EqualTo(2));
            }
            Assert.That(File.ReadAllText(Path.Combine(library, "proguard-unity.txt")), Does.Contain("-keep class ai.depz.camera.unity.** { *; }"));
            var names = XDocument.Load(manifest).Root.Elements().Where(e => e.Name.LocalName != "application")
                .Select(e => (string)e.Attribute(XName.Get("name", "http://schemas.android.com/apk/res/android"))).ToArray();
            Assert.That(names, Is.EquivalentTo(new[] { "android.permission.CAMERA", "android.permission.INTERNET",
                                                       "android.hardware.usb.host", "android.hardware.camera" }));
            Directory.Delete(root, true);
        }

        [Test]
        public void OnAComputerThereIsNothingToAsk()
        {
            DepzAndroidCameras.Start();
            Assert.That(DepzAndroidCameras.Access, Is.EqualTo(DepzCameraAccess.Ready));
            DepzAndroidCameras.Stop();
        }

        [Test]
        public void TheBindingIsAManagedPluginOfEveryPlatform()
        {
            var imp = (PluginImporter)AssetImporter.GetAtPath(Root + "/Runtime/Depz.Camera.Sdk.dll");
            Assert.That(imp.isNativePlugin, Is.False);
            Assert.That(imp.GetCompatibleWithAnyPlatform());
        }

        [Test]
        public void TheLinkerKeepsTheBinding()
        {
            Assert.That(DepzLinkerProcessor.LinkXml, Does.Contain("<assembly fullname=\"Depz.Camera.Sdk\" preserve=\"all\"/>"));
        }

        [Test]
        public void CopyTreeKeepsSubfoldersAndLeavesMetaFilesOut()
        {
            var from = Path.Combine(Path.GetTempPath(), "depz-upm-from-" + System.Guid.NewGuid().ToString("N"));
            var to = Path.Combine(Path.GetTempPath(), "depz-upm-to-" + System.Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(Path.Combine(from, "mnn-3.6.2"));
            File.WriteAllText(Path.Combine(from, "a.so"), "a");
            File.WriteAllText(Path.Combine(from, "a.so.meta"), "m");
            File.WriteAllText(Path.Combine(from, "mnn-3.6.2", "libMNN.so"), "b");
            DepzEnginesBuildStep.CopyTree(from, to);
            var got = Directory.GetFiles(to, "*", SearchOption.AllDirectories)
                .Select(p => p.Substring(to.Length + 1).Replace('\\', '/')).OrderBy(p => p).ToArray();
            Assert.That(got, Is.EqualTo(new[] { "a.so", "mnn-3.6.2/libMNN.so" }));
        }
    }
}
