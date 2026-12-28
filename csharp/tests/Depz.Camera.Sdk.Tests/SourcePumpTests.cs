// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>A source's pump through the C# binding (Python: FrameSource.add_fanout / remove_fanout,
    /// get_pump_stats, decode_to_bgr / decode_to_gray, active_calibration; C: depz_source_add_fanout,
    /// _remove_fanout, _decode_bgr, _decode_gray, _active_calibration), as the Swift binding's
    /// SourcesTests: a realtime recording fans its frames out and decodes their bytes; an every-frame
    /// one registers a fan-out it never calls.</summary>
    public class SourcePumpTests
    {
        static ErrorCode? CodeOf(Action call)
        {
            try { call(); return null; }
            catch (DepzException e) { return e.Code; }
        }

        /// <summary>Damage only a decode finds: the grab gives the frame's bytes, its picture is null
        /// however often it is asked, the other frames have theirs.</summary>
        [Fact]
        public void A_damaged_frame_has_its_bytes_and_no_picture()
        {
            var payloads = new List<byte[]>();
            using (var src = new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, loop: false, pacePlayback: false))
            {
                src.Open();
                for (var k = 0; k < 4; k++)
                    using (var f = src.Grab(TimeSpan.FromSeconds(10))!) payloads.Add(f.Payload.ToArray());
            }
            var data = System.IO.File.ReadAllBytes(Repo.SampleMkv);
            var at = data.AsSpan().IndexOf(payloads[2]);
            Assert.True(at > 0);
            data.AsSpan(at + 2, 300).Clear();   // its tables: whole by its marks, no decoder reads it
            var file = System.IO.Path.Combine(System.IO.Path.GetTempPath(), $"depz-undecodable-{Guid.NewGuid():N}.mkv");
            System.IO.File.WriteAllBytes(file, data);
            try
            {
                using var src = new MkvSource(file, ReplayMode.EveryFrame, loop: false, pacePlayback: false);
                src.Open();
                for (var k = 0; k < 4; k++)
                {
                    using var f = src.Grab(TimeSpan.FromSeconds(10))!;
                    Assert.Equal(k, f.SourceFrameIdx);
                    Assert.Equal(payloads[k].Length, f.Payload.Length);
                    for (var again = 0; again < 2; again++) Assert.Equal(k == 2, f.Image == null);
                    using var bgr = src.DecodeToBgr(f);
                    Assert.Equal(k == 2, bgr == null);
                }
            }
            finally { System.IO.File.Delete(file); }
        }

        [Fact]
        public void A_realtime_recording_counts_fans_out_and_decodes_its_bytes()
        {
            using var src = new MkvSource(Repo.SampleMkv, ReplayMode.Realtime, loop: true, pacePlayback: false);
            Assert.True(src.IsSeekable && src.IsPausable && !src.IsLive);
            var seen = new List<RawFrame>();
            var calls = 0;
            Action<RawFrame> cb = f => { lock (seen) { calls++; if (seen.Count < 8) seen.Add(f); else f.Dispose(); } };
            Assert.True(src.AddFanout(cb));
            var info = src.Open();
            Assert.False(info.FrameRecordsActive);
            Assert.False(src.IsMono);
            Assert.Equal(new SourceStats(), src.Stats());
            Assert.NotNull(src.T0MonotonicNs);
            Assert.NotNull(src.T0UtcNs);
            using (var cal = src.ActiveCalibration) Assert.True(cal?.IsStereo == true);
            var until = Stopwatch.StartNew();
            while (until.Elapsed < TimeSpan.FromSeconds(20))
            {
                lock (seen) if (seen.Count >= 3) break;
                src.Grab(TimeSpan.FromSeconds(1))?.Dispose();
            }
            src.RemoveFanout(cb);
            src.RemoveFanout(cb);   // taken off already: nothing
            List<RawFrame> fanned;
            lock (seen) fanned = seen.ToList();
            int after;
            lock (seen) after = calls;
            Assert.True(fanned.Count >= 3, $"{fanned.Count} frames fanned out");
            // taken off: not called again
            for (var k = 0; k < 3; k++) src.Grab(TimeSpan.FromSeconds(1))?.Dispose();
            lock (seen) Assert.Equal(after, calls);
            var (grabbed, _) = src.GetPumpStats();
            Assert.True(grabbed >= 1);
            // a fanned-out frame has its bytes and timing, no picture; its bytes decode as the source's
            var f = fanned[0];
            Assert.Null(f.Image);
            Assert.False(f.Payload.IsEmpty);
            var bgr = src.DecodeToBgr(f) ?? throw new InvalidOperationException("the payload did not decode");
            Assert.Equal((PixelFormat.Bgr8, info.Width, info.Height), (bgr.Format, bgr.Width, bgr.Height));
            var gray = src.DecodeToGray(f, reduce: 2) ?? throw new InvalidOperationException("no gray");
            Assert.Equal(gray.Width * gray.Height, gray.Pixels.Length);
            Assert.InRange(gray.Width, info.Width / 2, info.Width / 2 + 1);
            Assert.Null(src.DecodeToBgr(new byte[] { 1, 2, 3 }));   // bytes that do not decode
            Assert.Null(src.DecodeToGray(new byte[] { 1, 2, 3 }));
            Assert.Equal(ErrorCode.InvalidArgument, CodeOf(() => src.DecodeToGray(f, reduce: 3)));
            foreach (var x in fanned) x.Dispose();
            src.Close();
        }

        [Fact]
        public void An_every_frame_recording_fans_nothing_out()
        {
            using var src = new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, pacePlayback: false);
            var calls = 0;
            Action<RawFrame> cb = f => { calls++; f.Dispose(); };
            Assert.False(src.AddFanout(cb));
            src.Open();
            src.Grab(TimeSpan.FromSeconds(10))?.Dispose();
            Assert.Equal(0, calls);
            src.RemoveFanout(cb);
            Assert.Equal((1L, 0L), src.GetPumpStats());
            src.Close();
        }

        [Fact]
        public void A_fan_out_takes_itself_off_from_inside_its_call()
        {
            using var src = new MkvSource(Repo.SampleMkv, ReplayMode.Realtime, loop: true, pacePlayback: false);
            var calls = 0;
            Action<RawFrame>? cb = null;
            cb = f => { f.Dispose(); if (System.Threading.Interlocked.Increment(ref calls) == 1) src.RemoveFanout(cb!); };
            Assert.True(src.AddFanout(cb));
            src.Open();
            var until = Stopwatch.StartNew();
            while (System.Threading.Volatile.Read(ref calls) == 0 && until.Elapsed < TimeSpan.FromSeconds(20))
                src.Grab(TimeSpan.FromSeconds(1))?.Dispose();
            for (var k = 0; k < 5; k++) src.Grab(TimeSpan.FromSeconds(1))?.Dispose();
            Assert.Equal(1, System.Threading.Volatile.Read(ref calls));
            src.Close();
        }

        [Fact]
        public void A_disposed_source_calls_no_fan_out_while_its_pipeline_runs_on()
        {
            var src = new MkvSource(Repo.SampleMkv, ReplayMode.Realtime, loop: true, pacePlayback: false);
            var calls = 0;
            Assert.True(src.AddFanout(f => { f.Dispose(); System.Threading.Interlocked.Increment(ref calls); }));
            using var pipe = new Pipeline(src, config: new PipelineConfig { Streams = Streams.Raw });
            pipe.Start();
            pipe.Get(TimeSpan.FromSeconds(20))?.Dispose();
            Assert.True(System.Threading.Volatile.Read(ref calls) > 0);
            src.Dispose();
            var after = System.Threading.Volatile.Read(ref calls);
            GC.Collect();
            for (var k = 0; k < 5; k++) pipe.Get(TimeSpan.FromSeconds(1))?.Dispose();
            Assert.Equal(after, System.Threading.Volatile.Read(ref calls));
        }
    }
}
