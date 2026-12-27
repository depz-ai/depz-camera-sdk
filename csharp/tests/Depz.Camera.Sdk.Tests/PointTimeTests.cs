// SPDX-License-Identifier: Apache-2.0
using System;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>The time of a point of a picture (contracts/point-time/README.md), by each recording's eye layout.</summary>
    public class PointTimeTests
    {
        static FramePacket[] Packets(string clip, int n)
        {
            using var pipe = new Pipeline(
                new MkvSource(Repo.Contracts("recording", clip + ".mkv"), ReplayMode.EveryFrame, loop: false, pacePlayback: false),
                Array.Empty<Stage>(),
                new PipelineConfig { Streams = Streams.Raw | Streams.Rectified, OutputDropPolicy = DropPolicy.Block });
            pipe.Start();
            var packets = new FramePacket[n];
            for (var i = 0; i < n; i++) packets[i] = pipe.Get(TimeSpan.FromSeconds(20))!;
            return packets;
        }

        [Theory]
        [InlineData("tiny_stereo", 0, 0)]
        [InlineData("tiny_varius_v", 90, -90)]
        [InlineData("tiny_varius_v_f3", -90, -90)]
        public void A_point_has_the_time_of_its_sensor_row(string clip, int turnLeft, int turnRight)
        {
            using var f = Packets(clip, 1)[0];
            var t = f.Timing!;
            foreach (var eye in new[] { Eye.Left, Eye.Right })
            {
                var turn = eye == Eye.Left ? turnLeft : turnRight;
                var im = (eye == Eye.Left ? f.Left : f.Right)!;
                const double x = 5, y = 9;
                var place = turn == 0 ? (y + 0.5) / im.Height : turn == 90 ? (x + 0.5) / im.Width : 1 - (x + 0.5) / im.Width;
                var one = f.PointTimeNs(x, y, Picture.Raw, eye);
                Assert.True(one.Valid);
                Assert.InRange(one.StartNs - t.ExposureStartNs - (place * t.Rows - 0.5) * t.RowTimeNs, -1.0, 1.0);
                Assert.Equal(one.StartNs + t.ExposureNs / 2, one.MiddleNs);
                Assert.Equal(one.StartNs + t.ExposureNs, one.EndNs);
                Assert.Equal(t.TimestampUncertaintyNs + t.ExposureUncertaintyNs / 2, one.UncertaintyNs);
                var offsets = f.PointTimeOffsetsNs(Picture.Raw, eye);
                Assert.Equal((im.Width, im.Height, PixelFormat.F32), (offsets.Width, offsets.Height, offsets.Format));
                Assert.InRange(offsets.Row<float>(9)[5] - (double)(one.StartNs - t.ExposureStartNs), -4.0, 4.0);
            }
        }

        [Fact]
        public void A_point_outside_has_no_time_and_the_others_keep_theirs()
        {
            using var f = Packets("tiny_stereo", 1)[0];
            var many = f.PointTimeNs(new[] { 5, -1, double.NaN, 5 }, new[] { 9, 5, 5, 1e9 }, Picture.Raw);
            Assert.Equal(4, many.Count);
            Assert.True(many.Valid(0));
            Assert.Equal(f.PointTimeNs(5, 9, Picture.Raw).MiddleNs, many.MiddleNs[0]);
            for (var i = 1; i < 4; i++)
            {
                Assert.False(many.Valid(i));
                Assert.Equal((PointTime.NoTimeNs, PointTime.NoTimeNs), (many.MiddleNs[i], many.EndNs[i]));
            }
            Assert.False(f.PointTimeNs(-3, 5, Picture.Raw).Valid);
            Assert.Equal(0, f.PointTimeNs(Array.Empty<double>(), Array.Empty<double>(), Picture.Raw).Count);
        }

        [Fact]
        public void The_rectified_and_the_depth_picture_have_offsets_of_their_size()
        {
            using var f = Packets("tiny_stereo", 1)[0];
            var rectified = f.PointTimeOffsetsNs(Picture.Rectified);
            Assert.Equal((f.RectifiedLeft!.Width, f.RectifiedLeft.Height), (rectified.Width, rectified.Height));
            Assert.Equal(rectified.ToArray(), f.PointTimeOffsetsNs(Picture.Depth).ToArray());   // the maps are the left eye's
            int x = rectified.Width / 2, y = rectified.Height / 2;
            var one = f.PointTimeNs(x, y, Picture.Rectified);
            Assert.InRange(rectified.Row<float>(y)[x] - (double)(one.StartNs - f.Timing!.ExposureStartNs), -4.0, 4.0);
        }

        [Fact]
        public void What_is_refused()
        {
            using var f = Packets("tiny_stereo", 1)[0];
            static ErrorCode Code(Action a) => Assert.Throws<DepzException>(a).Code;
            Assert.Equal(ErrorCode.InvalidArgument, Code(() => f.PointTimeNs(1, 1, 0)));
            Assert.Equal(ErrorCode.InvalidArgument, Code(() => f.PointTimeOffsetsNs((Picture)4)));
            Assert.Equal(ErrorCode.InvalidArgument, Code(() => f.PointTimeNs(new double[2], new double[1], Picture.Raw)));
            Assert.Equal(ErrorCode.InvalidState, Code(() => f.PointTimeNs(1, 1, Picture.Depth, Eye.Right)));   // no disparity
        }
    }
}
