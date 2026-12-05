// SPDX-License-Identifier: Apache-2.0
// PlayMode smoke: a recording plays while the player loop runs, and gives depth through the
// classical model (sgbm, no download). The recording: DEPZ_UNITY_TEST_RECORDING, else
// DepzTestData/recording.mkv in the project (run_unity.py prepare puts the repository's
// packages/depz-camera-sdk-pure-python/tests/fixtures/sample_stereo.mkv there; the tests run
// with the project as the current folder). The native SDK gives depth from a disparity model
// (n/6c): a frame with disparity but no depth fails the test.
using System;
using System.Collections;
using System.Diagnostics;
using NUnit.Framework;
using UnityEngine.TestTools;

namespace Depz.Camera.Sdk.Unity.Tests
{
    public sealed class ReplayTests
    {
        private static string Recording()
        {
            var path = Environment.GetEnvironmentVariable("DEPZ_UNITY_TEST_RECORDING");
            if (string.IsNullOrEmpty(path)) path = System.IO.Path.GetFullPath("DepzTestData/recording.mkv");
            if (!System.IO.File.Exists(path)) Assert.Ignore("no recording: set DEPZ_UNITY_TEST_RECORDING");
            return path;
        }

        [UnityTest]
        public IEnumerator ARecordingPlaysToItsEndInPlayMode()
        {
            var path = Recording();
            Assert.That(DepzNativeLibraries.IsLoaded, "loaded before the first scene");
            var frames = 0;
            using (var source = new MkvSource(path, ReplayMode.EveryFrame, pacePlayback: false))
            {
                var info = source.Open();
                Assert.That(info.IsStereo);
                var clock = Stopwatch.StartNew();
                while (!source.AtEof && clock.Elapsed < TimeSpan.FromSeconds(60))
                {
                    using (var frame = source.Grab(TimeSpan.FromMilliseconds(100)))
                        if (frame != null) frames++;
                    yield return null;   // the player loop goes on between frames
                }
                Assert.That(source.AtEof, "the end of the recording in 60 s");
            }
            Assert.That(frames, Is.GreaterThan(0));
        }

        [UnityTest]
        public IEnumerator ARecordingGivesDepthFramesInPlayMode()
        {
            var path = Recording();
            var inference = DepzInference.BuildInference("sgbm", "360x640");
            int depthFrames = 0, disparityOnly = 0;
            using (inference)
            using (var pipeline = new Pipeline(new MkvSource(path, ReplayMode.EveryFrame, pacePlayback: false),
                       new Stage[] { new DepthStage(inference) },
                       new PipelineConfig { Streams = Streams.Depth | Streams.Disparity, OutputDropPolicy = DropPolicy.Block }))
            {
                pipeline.Start();
                var clock = Stopwatch.StartNew();
                while (depthFrames < 3 && disparityOnly < 3 && clock.Elapsed < TimeSpan.FromSeconds(60))
                {
                    using (var packet = pipeline.Get(TimeSpan.FromMilliseconds(100)))
                    {
                        if (packet == null && pipeline.Source.AtEof) break;
                        var depth = packet?.Depth;
                        if (depth == null && packet?.Disparity != null) disparityOnly++;
                        if (depth != null)
                        {
                            Assert.That(depth.Format, Is.EqualTo(PixelFormat.F32));
                            Assert.That(depth.Width * depth.Height, Is.GreaterThan(0));
                            depthFrames++;
                        }
                    }
                    yield return null;
                }
                pipeline.Stop();
            }
            Assert.That(disparityOnly, Is.EqualTo(0), "frames with disparity but no depth");
            Assert.That(depthFrames, Is.GreaterThanOrEqualTo(1), "no depth frame from " + path);
        }
    }
}
