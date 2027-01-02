// SPDX-License-Identifier: Apache-2.0
// PlayMode: a recording goes through SLAM while the player loop runs. The recording is the one of com.depz.camera-sdk's
// tests: DEPZ_UNITY_TEST_RECORDING, else DepzTestData/recording.mkv in the project.
using System;
using System.Collections;
using System.Threading.Tasks;
using NUnit.Framework;
using UnityEngine;
using UnityEngine.TestTools;

namespace Depz.Camera.Sdk.Slam.Unity.Tests
{
    public sealed class SlamReplayTests
    {
        [UnityTest]
        public IEnumerator ARecordingGivesAPathInPlayMode()
        {
            var path = Environment.GetEnvironmentVariable("DEPZ_UNITY_TEST_RECORDING");
            if (string.IsNullOrEmpty(path)) path = System.IO.Path.GetFullPath("DepzTestData/recording.mkv");
            if (!System.IO.File.Exists(path)) Assert.Ignore("no recording: set DEPZ_UNITY_TEST_RECORDING");
            Assert.That(DepzSlamLibrary.IsLoaded, "loaded before the first scene");
            using (var source = new MkvSource(path, ReplayMode.EveryFrame))
            using (var slam = new SlamSession(source))
            {
                source.Open();
                var work = Task.Run(() =>
                {
                    for (var n = 0; n < 30; n++)
                        using (var frame = source.Grab(TimeSpan.FromSeconds(10)))
                        {
                            if (frame == null) return n;
                            slam.Feed(frame);
                        }
                    return 30;
                });
                while (!work.IsCompleted) yield return null;
                slam.Stop();
                Assert.That(slam.Error, Is.Null);
                Assert.That(work.Result, Is.GreaterThan(0));
                Assert.That(slam.Status().PathCount, Is.EqualTo(work.Result));
                var pose = DepzSlamPose.ToUnity(slam.Path().Pose(0));
                Assert.That(pose.position.magnitude, Is.LessThan(0.01f), "the world begins at the first frame");
                Assert.That(Quaternion.Angle(pose.rotation, Quaternion.identity), Is.LessThan(0.1f));
            }
        }
    }
}
