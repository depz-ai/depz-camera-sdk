// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>A recording's seek by frame index (depz_source_replay_seek_frame) and its capture size
    /// (Python: MkvSource.capture_size: null unless the camera's eyes are turned), on the sample
    /// recording.</summary>
    public class SourceSeekFrameTests
    {
        [Fact]
        public void A_recording_seeks_to_a_frame_by_its_index()
        {
            using var src = new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, pacePlayback: false);
            Assert.Null(src.CaptureSize);   // a Varius: its eyes are not turned
            src.Open();
            try
            {
                Assert.Null(src.CaptureSize);
                var pts = new List<long>();
                for (var i = 0; i < 6; i++)
                {
                    using var f = src.Grab(TimeSpan.FromSeconds(10)) ?? throw new InvalidOperationException($"frame {i}");
                    pts.Add(f.PtsUs);
                }
                // paused: a seek hands out exactly the one frame it lands on
                src.Pause();
                foreach (var k in new[] { 3, 0, 5, 1 })
                {
                    src.SeekFrame(k);
                    Assert.False(src.AtEof);
                    using var f = src.Grab(TimeSpan.FromSeconds(10)) ?? throw new InvalidOperationException($"after the seek to {k}");
                    Assert.Equal(pts[k], f.PtsUs);
                }
                Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => src.SeekFrame(-1)).Code);
            }
            finally { src.Close(); }
        }
    }
}
