// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Text.Json;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>What a recording says about itself through the C# binding (Python: MkvSource.duration_us,
    /// fps_measured, fps_target, clock_domain, fourcc, t0_monotonic_ns, t0_utc_ns, is_seekable,
    /// is_pausable; SourceInfo.clock_domain) against contracts/recording/vectors.json's "reader" of every
    /// file, before and after Open.</summary>
    public class RecordingReaderTests
    {
        [Fact]
        public void Every_recording_of_the_vectors_reads_as_the_reference()
        {
            using var doc = JsonDocument.Parse(File.ReadAllText(Repo.Contracts("recording", "vectors.json")));
            var bad = new List<string>();
            var n = 0;
            foreach (var f in doc.RootElement.GetProperty("files").EnumerateArray())
            {
                var file = f.GetProperty("file").GetString()!;
                var r = f.GetProperty("reader");
                using var src = new MkvSource(Repo.Contracts("recording", file), ReplayMode.EveryFrame, pacePlayback: false);
                // before Open: the index is not read yet
                if (!src.IsSeekable || !src.IsPausable) bad.Add($"{file}: not seekable or pausable");
                if (src.DurationUs != null) bad.Add($"{file}: a duration before Open ({src.DurationUs})");
                if (src.FpsMeasured != null) bad.Add($"{file}: a measured rate before Open ({src.FpsMeasured})");
                var info = src.Open();
                var si = r.GetProperty("source_info");
                if (info.ClockDomain != si.GetProperty("clock_domain").GetString()) bad.Add($"{file}: clock domain {info.ClockDomain}");
                if (src.ClockDomain != info.ClockDomain) bad.Add($"{file}: MkvSource.ClockDomain {src.ClockDomain}");
                if (src.Fourcc != r.GetProperty("fourcc").GetString() || info.Fourcc != src.Fourcc) bad.Add($"{file}: fourcc {src.Fourcc}");
                if (info.FrameRecordsActive) bad.Add($"{file}: a recording with frame records active");
                if (src.IsMono != r.GetProperty("is_mono").GetBoolean()) bad.Add($"{file}: mono {src.IsMono}");
                if (src.FrameCount != r.GetProperty("frame_count").GetInt64()) bad.Add($"{file}: frame count {src.FrameCount}");
                if (src.DurationUs != r.GetProperty("duration_us").GetInt64()) bad.Add($"{file}: duration {src.DurationUs}");
                var fps = r.GetProperty("fps_measured").GetDouble();
                if (src.FpsMeasured is not double m || Math.Abs(m - fps) > 1e-9 * fps) bad.Add($"{file}: measured rate {src.FpsMeasured}, the reference's {fps}");
                if (src.FpsTarget != r.GetProperty("fps_target").GetDouble()) bad.Add($"{file}: target rate {src.FpsTarget}");
                if (src.T0MonotonicNs != r.GetProperty("t0_monotonic_ns").GetInt64()) bad.Add($"{file}: t0 monotonic {src.T0MonotonicNs}");
                if (src.T0UtcNs != r.GetProperty("t0_utc_ns").GetInt64()) bad.Add($"{file}: t0 utc {src.T0UtcNs}");
                src.Close();
                n++;
            }
            Assert.True(bad.Count == 0, string.Join("\n", bad));
            Assert.Equal(3, n);
        }

        /// <summary>RawFrame.DeviceTime and FrameRecord of every frame of every recording of the vectors,
        /// as the reference reader gives them (Python: RawFrame.device_time, frame_record): tiny_stereo's
        /// device times (a PTS past 2^31 among them), tiny_mono's camera records (one frame without).</summary>
        [Fact]
        public void Every_frame_of_the_vectors_has_the_reference_readers_device_time_and_frame_record()
        {
            using var doc = JsonDocument.Parse(File.ReadAllText(Repo.Contracts("recording", "vectors.json")));
            var bad = new List<string>();
            int frames = 0, times = 0, records = 0;
            static long? Opt(JsonElement e, string k) => e.GetProperty(k).ValueKind == JsonValueKind.Null ? null : e.GetProperty(k).GetInt64();
            foreach (var f in doc.RootElement.GetProperty("files").EnumerateArray())
            {
                var file = f.GetProperty("file").GetString()!;
                using var src = new MkvSource(Repo.Contracts("recording", file), ReplayMode.EveryFrame, pacePlayback: false);
                src.Open();
                foreach (var want in f.GetProperty("reader").GetProperty("frames").EnumerateArray())
                {
                    using var got = src.Grab(TimeSpan.FromSeconds(10));
                    var idx = want.GetProperty("source_frame_idx").GetInt64();
                    if (got == null) { bad.Add($"{file}: no frame {idx}"); break; }
                    frames++;
                    var at = $"{file} frame {idx}";
                    if (got.SourceFrameIdx != idx) bad.Add($"{at}: source_frame_idx {got.SourceFrameIdx}");
                    var dt = want.GetProperty("device_time");
                    if (dt.ValueKind == JsonValueKind.Null)
                    {
                        if (got.DeviceTime != null) bad.Add($"{at}: a device time the reference has not ({got.DeviceTime})");
                    }
                    else
                    {
                        times++;
                        var w = new UvcFrameTime(dt.GetProperty("sequence").GetInt64(), dt.GetProperty("buffer_ns").GetInt64(),
                            dt.GetProperty("headers").GetInt64(), dt.GetProperty("complete").GetBoolean(), Opt(dt, "pts"),
                            Opt(dt, "first_data_stc"), Opt(dt, "eof_stc"), Opt(dt, "sync_stc"), Opt(dt, "sync_host_ns"));
                        if (got.DeviceTime != w) bad.Add($"{at}: device time {got.DeviceTime}, the reference's {w}");
                    }
                    var fr = want.GetProperty("frame_record");
                    if (fr.ValueKind == JsonValueKind.Null)
                    {
                        if (got.FrameRecord != null) bad.Add($"{at}: a frame record the reference has not ({got.FrameRecord})");
                    }
                    else
                    {
                        records++;
                        var w = new CameraFrameRecord(fr.GetProperty("frame").GetInt64(), fr.GetProperty("counter").GetInt64(),
                            fr.GetProperty("exposure_lines").GetInt64(), fr.GetProperty("frame_length_lines").GetInt64());
                        if (got.FrameRecord != w) bad.Add($"{at}: frame record {got.FrameRecord}, the reference's {w}");
                    }
                }
                src.Close();
            }
            Assert.True(bad.Count == 0, string.Join("\n", bad));
            Assert.Equal((12, 6, 2), (frames, times, records));
        }

        [Fact]
        public void A_programs_own_source_gives_its_clock_and_format()
        {
            using var src = new Own();
            var info = src.Open();
            Assert.Equal("windows_qpc", info.ClockDomain);
            Assert.Equal("YUYV", info.Fourcc);   // the library upper-cases it
            Assert.False(info.FrameRecordsActive);
            Assert.False(src.IsSeekable);
            Assert.False(src.IsPausable);
            Assert.Null(src.DurationUs);
            src.Close();
            using var plain = new Plain();
            var p = plain.Open();
            Assert.Equal("unknown", p.ClockDomain);
            Assert.Equal("", p.Fourcc);
            plain.Close();
        }

        sealed class Own : CustomFrameSource
        {
            protected override SourceInfo OpenSource() =>
                new SourceInfo("own", "", 128, 48, 30.0, false) { ClockDomain = "windows_qpc", Fourcc = "yuyv" };

            protected override SourceImage? GrabImage(TimeSpan? timeout) => null;
        }

        sealed class Plain : CustomFrameSource
        {
            protected override SourceInfo OpenSource() => new SourceInfo("plain", "", 128, 48, 30.0, false);

            protected override SourceImage? GrabImage(TimeSpan? timeout) => null;
        }
    }
}
