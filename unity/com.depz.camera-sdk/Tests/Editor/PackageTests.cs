// SPDX-License-Identifier: Apache-2.0
// EditMode: the native libraries load in the Editor in their order, the binding reaches them,
// the plugins' import settings are what the package promises, the build steps are in place.
using System.IO;
using System.Linq;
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
