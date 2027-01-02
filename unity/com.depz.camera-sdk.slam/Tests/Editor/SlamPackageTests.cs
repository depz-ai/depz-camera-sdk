// SPDX-License-Identifier: Apache-2.0
// EditMode: SLAM's library loads in the Editor, its import settings are what the package promises, and a pose is the
// same place and direction in Unity's axes.
using System;
using System.IO;
using NUnit.Framework;
using UnityEditor;
using UnityEngine;

namespace Depz.Camera.Sdk.Slam.Unity.Tests
{
    public sealed class SlamPackageTests
    {
        private const string Root = "Packages/com.depz.camera-sdk.slam";

        [Test]
        public void TheLibraryLoads()
        {
            DepzSlamLibrary.Load();
            Assert.That(DepzSlamLibrary.IsLoaded);
        }

        [TestCase(BuildTarget.StandaloneLinux64, "Plugins/Linux/x86_64/libdepz_slam.so")]
        [TestCase(BuildTarget.StandaloneLinux64, "Plugins/Linux/x86_64/libdepz_gomp.so")]
        [TestCase(BuildTarget.StandaloneWindows64, "Plugins/Windows/x86_64/depz_slam.dll")]
        [TestCase(BuildTarget.StandaloneOSX, "Plugins/macOS/arm64/libdepz_slam.dylib")]
        [TestCase(BuildTarget.Android, "Plugins/Android/arm64-v8a/libdepz_slam.so")]
        public void EachLibraryIsForItsEditorAndPlayerOnly(BuildTarget target, string file)
        {
            if (!File.Exists(Path.Combine(Root, file))) Assert.Ignore($"this package has no {file}");
            var imp = (PluginImporter)AssetImporter.GetAtPath($"{Root}/{file}");
            Assert.That(imp.isNativePlugin);
            Assert.That(imp.GetCompatibleWithEditor(), Is.EqualTo(target != BuildTarget.Android));
            foreach (var t in new[] { BuildTarget.StandaloneLinux64, BuildTarget.StandaloneWindows64, BuildTarget.StandaloneOSX, BuildTarget.Android })
                Assert.That(imp.GetCompatibleWithPlatform(t), Is.EqualTo(t == target), t.ToString());
        }

        [Test]
        public void APoseIsTheSamePlaceAndDirectionInUnitysAxes()
        {
            // the camera stands 1 m to the right, 2 m below and 3 m in front of the start, and looks to the right
            double[] cameraFromWorld = { 0, 0, -1, 3, 0, 1, 0, -2, 1, 0, 0, -1, 0, 0, 0, 1 };
            var pose = DepzSlamPose.ToUnity(cameraFromWorld);
            Near(pose.position, new Vector3(1, -2, 3));
            Near(pose.forward, Vector3.right);
            Near(pose.up, Vector3.up);
            // a point 5 m in front of the camera and 1 m above it, seen by both
            Near(pose.position + pose.rotation * new Vector3(0, 1, 5), DepzSlamPose.ToUnity(new System.Numerics.Vector3(6, 1, 3)));
            Assert.Throws<ArgumentException>(() => DepzSlamPose.ToUnity(new double[3]));
        }

        private static void Near(Vector3 a, Vector3 b) => Assert.That((a - b).magnitude, Is.LessThan(1e-5f), $"{a} and {b}");
    }
}
