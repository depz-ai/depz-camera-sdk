// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text.Json;
using Depz.Camera.Sdk.Interop;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>Mono mode through the C# binding (mono-040): the camera catalog's lookups and the
    /// calibration's controls against the reference's vectors (contracts/calibration/api_vectors.json),
    /// the model catalog's depth_output and the default model of one eye, the pipeline's
    /// mono_eye_applies and depth_scale_kind, the depth-scale fit's refusals, and a one-eye recording
    /// written by a pipeline (contracts/recording/vectors.json "rerecorded").</summary>
    public class MonoTests
    {
        public MonoTests()
        {
            DepzSdk.Configure(new Settings { CorrectionStore = false, CalibrationWeb = "", Recalibration = RecalibrationMode.Off });
        }

        static JsonElement Doc(params string[] parts) => JsonDocument.Parse(File.ReadAllText(Repo.Contracts(parts))).RootElement;

        static bool Near(double got, double want, double tol) => Math.Abs(got - want) <= tol * Math.Max(1.0, Math.Abs(want));

        // ---- the camera catalog --------------------------------------------------------------

        [Fact]
        public void Every_camera_model_lookup_is_the_references()
        {
            var cm = Doc("calibration", "api_vectors.json").GetProperty("camera_models");
            var models = cm.GetProperty("models");
            var lookups = cm.GetProperty("lookups").EnumerateArray().ToList();
            Assert.True(lookups.Count > 0);
            var monoSeen = 0;
            foreach (var l in lookups)
            {
                var by = l.GetProperty("by").GetString()!;
                var key = l.GetProperty("key").GetString()!;
                var got = by switch
                {
                    "serial" => CameraModel.OfSerial(key),
                    "pid" => CameraModel.OfPid(key),
                    "sku" => CameraModel.OfSku(key),
                    _ => throw new InvalidOperationException($"a lookup by {by}"),
                };
                var id = l.GetProperty("id");
                if (id.ValueKind == JsonValueKind.Null)
                {
                    Assert.True(got == null, $"{by} {key}: {got?.Id}, the reference none");
                    continue;
                }
                Assert.True(got != null, $"{by} {key}: none, the reference {id.GetString()}");
                var want = models.GetProperty(id.GetString()!);
                var where = $"{by} {key}";
                Assert.Equal(want.GetProperty("id").GetString(), got!.Id);
                Assert.Equal(want.GetProperty("sku").GetString(), got.Sku);
                Assert.Equal(want.GetProperty("former_skus").EnumerateArray().Select(e => e.GetString()!), got.FormerSkus);
                Assert.Equal(want.GetProperty("serial_prefix").GetString(), got.SerialPrefix);
                Assert.Equal(want.GetProperty("camera_family").GetString(), got.CameraFamily);
                Assert.Equal(want.GetProperty("firmware_image").GetString(), got.FirmwareImage);
                Assert.Equal(want.GetProperty("usb_pid").GetString(), got.UsbPid);
                var turns = want.GetProperty("eye_rotations_deg").EnumerateArray().Select(e => e.GetInt32()).ToArray();
                Assert.Equal((turns[0], turns[1]), got.EyeRotationsDeg);
                Assert.True(want.GetProperty("eyes_swapped").GetBoolean() == got.EyesSwapped, $"{where}: eyes_swapped {got.EyesSwapped}");
                Assert.True(want.GetProperty("mono").GetBoolean() == got.Mono, $"{where}: mono {got.Mono}");
                Assert.Equal(want.GetProperty("lens_class").GetString(), got.LensClass);
                var b = want.GetProperty("baseline_m");
                if (b.ValueKind == JsonValueKind.Null) Assert.True(got.BaselineM == null, $"{where}: baseline {got.BaselineM}");
                else Assert.True(got.BaselineM is { } gb && Near(gb, b.GetDouble(), 1e-12), $"{where}: baseline {got.BaselineM}");
                Assert.Equal(want.GetProperty("name").GetString(), got.Name);
                Assert.Equal(want.GetProperty("short_name").GetString(), got.ShortName);
                // ToDict: the reference's keys in its order, each the field checked above
                var dict = got.ToDict();
                Assert.Equal(want.EnumerateObject().Select(e => e.Name), dict.Keys);
                Assert.Equal(got.FormerSkus, (IEnumerable<string>)dict["former_skus"]!);
                Assert.Equal(new[] { got.EyeRotationsDeg.Left, got.EyeRotationsDeg.Right }, (IEnumerable<int>)dict["eye_rotations_deg"]!);
                Assert.Equal(new object?[] { got.Id, got.Sku, got.SerialPrefix, got.CameraFamily, got.FirmwareImage, got.UsbPid,
                        got.EyesSwapped, got.Mono, got.LensClass, got.BaselineM, got.Name, got.ShortName },
                    new[] { "id", "sku", "serial_prefix", "camera_family", "firmware_image", "usb_pid", "eyes_swapped", "mono",
                        "lens_class", "baseline_m", "name", "short_name" }.Select(k => dict[k]));
                if (got.Mono) monoSeen++;
            }
            Assert.True(monoSeen > 0, "no mono camera model (an Odin) among the lookups");
        }

        [Fact]
        public void A_mono_model_has_no_baseline_and_an_odin_is_mono()
        {
            var cm = Doc("calibration", "api_vectors.json").GetProperty("camera_models").GetProperty("models");
            var odins = cm.EnumerateObject().Where(m => m.Value.GetProperty("camera_family").GetString() == "odin").ToList();
            Assert.NotEmpty(odins);
            foreach (var o in odins)
            {
                var m = CameraModel.OfSku(o.Value.GetProperty("sku").GetString()!)!;
                Assert.True(m.Mono);
                Assert.Null(m.BaselineM);
                var bySerial = CameraModel.OfSerial(m.SerialPrefix + "AB12CD34");
                Assert.Equal(m.Id, bySerial?.Id);
                Assert.True(bySerial!.Mono);
            }
            Assert.Null(CameraModel.OfSerial("not-a-serial"));
        }

        // ---- the calibration's controls ------------------------------------------------------

        static string TypeName(ControlType t) => t switch
        {
            ControlType.Int => "int", ControlType.Float => "float", ControlType.Bool => "bool", _ => "enum",
        };

        static void SameValue(Control c, JsonElement want, string where, double tol)
        {
            if (want.ValueKind == JsonValueKind.String) Assert.True(c.ValueText == want.GetString(), $"{where}: {c.ValueText}");
            else Assert.True(Near(c.Value, want.GetDouble(), tol), $"{where}: {c.Value}, the reference {want.GetDouble()}");
        }

        static void SameBound(double got, JsonElement want, string where)
        {
            if (want.ValueKind == JsonValueKind.Null) Assert.True(double.IsNaN(got), $"{where}: {got}, the reference none");
            else Assert.True(Near(got, want.GetDouble(), 1e-12), $"{where}: {got}, the reference {want.GetDouble()}");
        }

        [Fact]
        public void The_calibrations_controls_and_their_sets_are_the_references()
        {
            var v = Doc("calibration", "api_vectors.json");
            var tol = v.GetProperty("tolerance").GetDouble();
            var wires = Doc("calibration", "sdk_json_vectors.json").GetProperty("cases").EnumerateArray()
                .ToDictionary(c => c.GetProperty("case").GetString()!, c => c.GetProperty("wire").GetRawText());
            var wordSets = 0;
            foreach (var cv in v.GetProperty("calibrations").EnumerateArray())
            {
                var name = cv.GetProperty("case").GetString()!;
                using var cal = Calibration.FromJson(wires[name]);
                var wantControls = cv.GetProperty("controls").EnumerateArray().ToList();
                var controls = cal.Controls();
                Assert.Equal(wantControls.Select(w => w.GetProperty("name").GetString()!), controls.Select(c => c.Name));
                foreach (var (w, c) in wantControls.Zip(controls, (w, c) => (w, c)))
                {
                    var where = $"{name} {c.Name}";
                    Assert.True(w.GetProperty("type").GetString() == TypeName(c.Type), $"{where}: type {c.Type}");
                    Assert.Equal(w.GetProperty("label").GetString(), c.Label);
                    Assert.Equal(w.GetProperty("unit").GetString(), c.Unit);
                    SameBound(c.Min, w.GetProperty("min"), where + " min");
                    SameBound(c.Max, w.GetProperty("max"), where + " max");
                    SameBound(c.Step, w.GetProperty("step"), where + " step");
                    SameValue(c, w.GetProperty("value"), where + " value", tol);
                    var def = w.GetProperty("default");
                    if (def.ValueKind == JsonValueKind.String) Assert.Equal(def.GetString(), c.DefaultText);
                    else Assert.True(Near(c.Default, def.GetDouble(), tol), $"{where}: default {c.Default}");
                    var members = w.GetProperty("enum_values").EnumerateArray().ToList();
                    Assert.Equal(members.Count, c.EnumValues.Count);
                    foreach (var (wm, m) in members.Zip(c.EnumValues, (wm, m) => (wm, m)))
                        if (wm.ValueKind == JsonValueKind.String) Assert.Equal(wm.GetString(), m.ValueText);
                        else Assert.True(Near(m.Value, wm.GetDouble(), tol), $"{where}: member {m.Value}");
                }
                foreach (var set in cv.GetProperty("control_sets").EnumerateArray())
                {
                    var cname = set.GetProperty("name").GetString()!;
                    var value = set.GetProperty("value");
                    var where = $"{name} control_set {cname} = {value.GetRawText()}";
                    Func<Calibration> call = value.ValueKind == JsonValueKind.String
                        ? () => cal.WithControl(cname, value.GetString()!)
                        : () => cal.WithControl(cname, value.GetDouble());
                    if (set.TryGetProperty("refused", out var refused))
                    {
                        var e = Assert.Throws<DepzException>(() => { call().Dispose(); });
                        Assert.True(refused.GetString() == e.Code.Value(), $"{where}: {e.Code.Value()}, the reference {refused.GetString()}");
                        continue;
                    }
                    using var next = call();
                    var ctl = next.Controls().Single(c => c.Name == cname);
                    SameValue(ctl, set.GetProperty("coerced"), where + " coerced", tol);
                    Assert.True(Near(next.FocalNativePx, set.GetProperty("focal_native_px").GetDouble(), tol), $"{where}: focal {next.FocalNativePx}");
                    Assert.True(Near(next.BaselineM, set.GetProperty("baseline_m").GetDouble(), tol), $"{where}: baseline {next.BaselineM}");
                    if (value.ValueKind == JsonValueKind.String) wordSets++;
                    // a value: the calibration it was made from keeps its own
                    SameValue(cal.Controls().Single(c => c.Name == cname),
                        wantControls.Single(w => w.GetProperty("name").GetString() == cname).GetProperty("value"), where + " (the original)", tol);
                }
            }
            Assert.True(wordSets > 0, "no set of an enum of words among the vectors");
        }

        // ---- the model catalog ---------------------------------------------------------------

        [Fact]
        public void Each_models_depth_output_and_the_default_of_one_eye_are_the_catalogs()
        {
            var families = Doc("models.json").GetProperty("families").EnumerateArray().ToList();
            var models = DepzInference.ListModels().ToDictionary(m => m.Slug);
            string? monoDefault = null, monoVariant = null;
            foreach (var f in families)
            {
                var slug = f.GetProperty("slug").GetString()!;
                Assert.True(models.ContainsKey(slug), $"{slug}: not in ListModels");
                Assert.True(f.GetProperty("depth_output").GetString() == models[slug].DepthOutput, $"{slug}: {models[slug].DepthOutput}");
                var df = f.TryGetProperty("default_for", out var dfe) && dfe.ValueKind == JsonValueKind.String ? dfe.GetString() : null;
                var dv = df != null ? f.GetProperty("default_variant").GetString() : null;
                Assert.True((df, dv) == (models[slug].DefaultFor, models[slug].DefaultVariant),
                    $"{slug}: default_for {models[slug].DefaultFor} / {models[slug].DefaultVariant}, the catalog's {df} / {dv}");
                if (f.GetProperty("default_for").ValueKind == JsonValueKind.String && f.GetProperty("default_for").GetString() == "mono")
                {
                    monoDefault = slug;
                    monoVariant = f.GetProperty("default_variant").GetString();
                }
            }
            Assert.Contains(models.Values, m => m.DepthOutput == "relative_inverse");
            Assert.All(models.Values.Where(m => !m.Mono), m => Assert.Equal("metric", m.DepthOutput));
            Assert.NotNull(monoDefault);
            Assert.Equal((monoDefault!, monoVariant!), DepzInference.DefaultModel(mono: true));
            Assert.Equal((monoDefault!, monoVariant!), DepzInference.DefaultModel("onnx-cpu", mono: true));   // whatever the engine
            Assert.True(models[monoDefault!].Mono);
        }

        // ---- the pipeline: mono_eye_applies, depth_scale_kind, the scale fit's refusals -------

        sealed class OwnModel : DepthInferenceBase
        {
            readonly bool _mono;
            public OwnModel(bool mono) { _mono = mono; }
            public override string Slug => _mono ? "csharp-own-mono" : "csharp-own-stereo";
            public override bool Mono => _mono;
            public override bool OutputsDepth => _mono;
            // the clips' eye (as the native parity's own model): a model of a fixed input gets a canvas
            public override (int Width, int Height)? InputSize => (64, 36);
            public override void Infer(ImageView left, ImageView? right, Span<float> output, int outputStride)
            {
                for (var y = 0; y < left.Height; y++) output.Slice(y * outputStride, left.Width).Fill(2.0f);
            }
        }

        static string Clip(string name) => Repo.Contracts("recording", name);

        static PipelineInfo InfoAfterAFrame(string clip, Stage? stage, Eye? eye = null)
        {
            using var pipe = new Pipeline(new MkvSource(clip, ReplayMode.EveryFrame, pacePlayback: false),
                stage == null ? null : new[] { stage },
                new PipelineConfig { MonoEye = eye, OutputDropPolicy = DropPolicy.Block, NoFramesAfterS = null });
            pipe.Start();
            using (var first = pipe.Get(TimeSpan.FromSeconds(30))) Assert.NotNull(first);
            var info = pipe.Info;
            pipe.Stop();
            return info;
        }

        [Fact]
        public void Mono_eye_applies_to_a_monocular_model_on_a_stereo_source_only()
        {
            using var mono = new OwnModel(true).Build();
            Assert.True(InfoAfterAFrame(Clip("tiny_stereo.mkv"), new DepthStage(mono), Eye.Right).MonoEyeApplies);
            Assert.False(InfoAfterAFrame(Clip("tiny_mono.mkv"), new DepthStage(mono)).MonoEyeApplies);
            Assert.False(InfoAfterAFrame(Clip("tiny_stereo.mkv"), null).MonoEyeApplies);
            using var stereo = new OwnModel(false).Build();
            Assert.False(InfoAfterAFrame(Clip("tiny_stereo.mkv"), new DepthStage(stereo)).MonoEyeApplies);
        }

        [Fact]
        public void An_own_model_and_no_depth_stage_deliver_metric_depth()
        {
            using var mono = new OwnModel(true).Build();
            Assert.Equal("metric", InfoAfterAFrame(Clip("tiny_mono.mkv"), new DepthStage(mono)).DepthScaleKind);
            Assert.Equal("metric", InfoAfterAFrame(Clip("tiny_stereo.mkv"), null).DepthScaleKind);
        }

        [Fact]
        public void The_scale_fit_refuses_a_stereo_model_and_a_model_without_the_scale_controls()
        {
            var pts = new[] { (1.0, 1.0, 2.0), (3.0, 2.0, 4.0) };
            using var stereo = new OwnModel(false).Build();
            using var s = new DepthStage(stereo);
            var e = Assert.Throws<DepzException>(() => s.FitDepthScale(pts));
            Assert.Equal(ErrorCode.InvalidArgument, e.Code);
            Assert.Equal("stereo_model", e.Details["reason"]);
            e = Assert.Throws<DepzException>(() => s.ResetDepthScale());
            Assert.Equal(ErrorCode.InvalidArgument, e.Code);
            Assert.Equal("stereo_model", e.Details["reason"]);
            using var mono = new OwnModel(true).Build();
            using var m = new DepthStage(mono);
            Assert.Equal(ErrorCode.Unavailable, Assert.Throws<DepzException>(() => m.FitDepthScale(pts)).Code);
            Assert.Equal(ErrorCode.Unavailable, Assert.Throws<DepzException>(() => m.ResetDepthScale()).Code);
            Assert.Throws<ArgumentNullException>(() => m.FitDepthScale(null!));
        }

        /// <summary>The fit on a relative model (Depth Anything V2 S on onnx-cpu; skipped where the
        /// model or the engine is not here): paused and sought back, two points of the result's depth map given
        /// distances (twice their depth now: the fit halves depth_scale and depth_offset); the run's
        /// depth becomes user_scaled and the inference's controls are the fit's
        /// (the fit's numbers: the native parity's scale-fit family over scale_fit_vectors.json); the
        /// reset gives the defaults and "relative" back.</summary>
        [SkippableFact]
        public void A_fit_on_a_relative_model_sets_the_scale_that_gives_the_distances()
        {
            const string slug = "depth-anything-v2-small", variant = "518x518", engine = "onnx-cpu";
            Skip.IfNot(DepzInference.DescribeEngines().Any(e => e.Slug == engine && e.Available), $"no {engine} here");
            bool cached;
            try { cached = DepzInference.IsModelCached(slug, variant, engine); }
            catch (DepzException) { cached = false; }
            Skip.IfNot(cached, $"{slug}/{variant} is not in the cache");
            using var model = DepzInference.BuildInference(slug, variant, engine);
            using var stage = new DepthStage(model);
            using var pipe = new Pipeline(new MkvSource(Clip("tiny_mono.mkv"), ReplayMode.EveryFrame, loop: true, pacePlayback: false),
                new Stage[] { stage }, new PipelineConfig { Streams = Streams.Depth, MaxOutputQueue = 1, OutputDropPolicy = DropPolicy.Block, NoFramesAfterS = null });
            pipe.Start();
            Assert.Equal("relative", pipe.Info.DepthScaleKind);
            // Paused, drained and sought back to the first packet's frame (a paused seek hands out the
            // one frame it lands on), the stage's last result is that frame's, the one a fit reads (the
            // worker runs ahead of the queue: without it the fit would read a later frame of the clip,
            // which may be flat; the native parity's way). No depth filter is on by default, so the
            // packet's depth is the model's.
            var pts = new List<(double, double, double)>();
            long k;
            using (var head = pipe.Get(TimeSpan.FromSeconds(60)))
            {
                Assert.NotNull(head);
                k = head!.SourceFrameIdx ?? throw new InvalidOperationException("a replay's packet without its frame index");
            }
            pipe.Replay.Pause();
            for (FramePacket? next; (next = pipe.Get(TimeSpan.FromSeconds(3))) != null;) next.Dispose();
            pipe.Replay.Seek(frame: k);
            var p = pipe.Get(TimeSpan.FromSeconds(60));
            Assert.NotNull(p);
            Assert.Equal(k, p!.SourceFrameIdx);
            using (var more = pipe.Get(TimeSpan.FromSeconds(1))) Assert.Null(more);   // paused: no other frame
            using (p)
            {
                var d = p!.Depth!;
                (int X, int Y)? first = null;
                for (var y = 0; y < d.Height && pts.Count < 2; y += 3)
                    for (var x = 0; x < d.Width && pts.Count < 2; x += 3)
                    {
                        var v = d.Row<float>(y)[x];
                        // twice it within max_range (20 m): depth = 1 / (s * raw + o) doubles with s / 2, o / 2
                        if (!(v > 0f) || float.IsInfinity(v) || v > 9f) continue;
                        if (first == null) { first = (x, y); pts.Add((x, y, 2.0 * v)); }
                        else if (Math.Abs(v - d.Row<float>(first.Value.Y)[first.Value.X]) > 0.05f * v) pts.Add((x, y, 2.0 * v));
                    }
                Assert.True(pts.Count == 2, "no two points of different depth in the frame sought");
            }
            var controls = pipe.Controls(ControlScope.Inference);
            var scale0 = controls.Get("depth_scale").Value;
            var offset0 = controls.Get("depth_offset").Value;
            var fitted = stage.FitDepthScale(pts);
            Assert.True(Near(fitted["depth_scale"], scale0 / 2, 1e-3), $"depth_scale {fitted["depth_scale"]}, {scale0 / 2} expected");
            Assert.True(Math.Abs(fitted["depth_offset"] - offset0 / 2) <= 1e-3 * Math.Max(1.0, Math.Abs(scale0)),
                $"depth_offset {fitted["depth_offset"]}, {offset0 / 2} expected");
            Assert.Equal(new[] { "depth_offset", "depth_scale" }, fitted.Keys.OrderBy(k => k, StringComparer.Ordinal));
            Assert.Equal("user_scaled", pipe.Info.DepthScaleKind);
            Assert.True(Near(controls.Get("depth_scale").Value, fitted["depth_scale"], 1e-9), "depth_scale set");
            Assert.True(Near(controls.Get("depth_offset").Value, fitted["depth_offset"], 1e-9), "depth_offset set");
            var reset = stage.ResetDepthScale();
            Assert.Equal("relative", pipe.Info.DepthScaleKind);
            Assert.Equal(controls.Get("depth_scale").Default, reset["depth_scale"]);
            Assert.Equal(controls.Get("depth_offset").Default, reset["depth_offset"]);
            pipe.Stop();
        }

        // ---- a one-eye recording written by a pipeline ----------------------------------------

        static string Sha256(ReadOnlySpan<byte> b)
        {
            using var sha = SHA256.Create();
            return BitConverter.ToString(sha.ComputeHash(b.ToArray())).Replace("-", "").ToLowerInvariant();
        }

        /// <summary>The vectors' rerecorded (the native parity's recording family does the same over
        /// the C ABI): the committed file replayed every frame, unpaced, through a pipeline without
        /// stages or with a monocular model on the right eye of a stereo source, recorded from its
        /// first frame to its end; the new file read back.</summary>
        [Fact]
        public void A_recording_written_by_a_pipeline_is_the_references()
        {
            var cases = Doc("recording", "vectors.json").GetProperty("rerecorded").EnumerateArray().ToList();
            Assert.NotEmpty(cases);
            foreach (var t in cases)
            {
                var name = t.GetProperty("file").GetString()!;
                var withModel = t.GetProperty("stages").GetString() != "none";
                var w = t.GetProperty("written");
                var dir = Repo.TempDir();
                try
                {
                    var outPath = Path.Combine(dir, "rerecorded-" + name);
                    using (var model = withModel ? new OwnModel(true).Build() : null)
                    {
                        var src = new MkvSource(Clip(name), ReplayMode.EveryFrame, pacePlayback: false);
                        using var pipe = new Pipeline(src, model == null ? null : new Stage[] { new DepthStage(model) },
                            new PipelineConfig
                            {
                                Streams = Streams.Rectified | (withModel ? Streams.Depth : Streams.None),
                                OutputDropPolicy = DropPolicy.Block, NoFramesAfterS = null,
                                MonoEye = withModel ? Eye.Right : null,
                                Recalibration = new RecalibrationConfig { Mode = RecalibrationMode.Off, Persist = false, WebCopy = false },
                            });
                        pipe.Start();
                        pipe.Replay.Pause();
                        while (pipe.Get(TimeSpan.FromMilliseconds(300)) is { } inFlight) inFlight.Dispose();
                        Assert.True(pipe.Replay.IsPaused);
                        pipe.Recording.Start(outPath);
                        pipe.Replay.Seek(frame: 0);   // the pipeline's seek: the end it may have seen is gone
                        pipe.Replay.Resume();
                        foreach (var p in pipe.Frames()) p.Dispose();
                        var result = pipe.Recording.Stop();
                        Assert.True(result.Error == null, $"{name}: {result.Error}");
                    }
                    using var back = new MkvSource(outPath, ReplayMode.EveryFrame, pacePlayback: false);
                    var info = back.Open();
                    var frames = new List<(long, string)>();
                    IReadOnlyDictionary<string, object?>? pipeline = null;
                    while (back.Grab(TimeSpan.FromSeconds(1)) is { } f)
                        using (f)
                        {
                            frames.Add((f.SourceFrameIdx ?? -1, Sha256(f.Payload)));
                            pipeline ??= back.RecordedPipeline;
                        }
                    Assert.True(w.GetProperty("is_mono").GetBoolean() == back.IsMono, $"{name}: is_mono {back.IsMono}");
                    Assert.Equal(w.GetProperty("width").GetInt32(), info.Width);
                    Assert.Equal(w.GetProperty("height").GetInt32(), info.Height);
                    Assert.Equal(w.GetProperty("camera_serial").GetString(), info.Serial);
                    using (var cal = back.BaseCalibration)
                    {
                        Assert.NotNull(cal);
                        Assert.Equal(w.GetProperty("base_calibration_is_stereo").GetBoolean(), cal!.IsStereo);
                        var size = w.GetProperty("base_calibration_image_size");
                        Assert.Equal((size[0].GetInt32(), size[1].GetInt32()), (cal.ImageWidth, cal.ImageHeight));
                    }
                    var wantPipeline = w.GetProperty("pipeline").EnumerateObject().ToDictionary(p => p.Name, p => (object?)p.Value.GetString());
                    Assert.Equal(wantPipeline.OrderBy(kv => kv.Key), (pipeline ?? new Dictionary<string, object?>()).OrderBy(kv => kv.Key));
                    Assert.Equal(w.GetProperty("tracks").EnumerateArray().Select(e => e.GetString()!),
                        back.RecordingTracks().Keys.OrderBy(k => k, StringComparer.Ordinal));
                    Assert.Equal(w.GetProperty("frames").EnumerateArray()
                            .Select(e => (e.GetProperty("source_frame_idx").GetInt64(), e.GetProperty("payload_sha256").GetString()!)),
                        frames);
                    back.Close();
                }
                finally { Directory.Delete(dir, true); }
            }
        }

        [Fact]
        public void A_recording_before_open_and_a_source_that_is_no_recording_hold_no_settings()
        {
            using (var src = new MkvSource(Clip("tiny_mono.mkv"), ReplayMode.EveryFrame, pacePlayback: false))
            {
                Assert.Empty(src.RecordedPipeline);   // before Open: nothing read yet
                Assert.Empty(src.RecordedCameraControls);
            }
            using var own = new NoFrames();
            Assert.Empty(own.RecordedPipeline);
            Assert.Empty(own.RecordedCameraControls);
        }

        sealed class NoFrames : CustomFrameSource
        {
            protected override SourceInfo OpenSource() => new SourceInfo("none", "", 64, 36, 30.0, true);
            protected override SourceImage? GrabImage(TimeSpan? timeout) => null;
        }

        /// <summary>The recorded camera controls and pipeline settings at the replay's position, as the
        /// native abi_recording checks them on tiny_stereo.mkv: the first packets from Open, frame 3
        /// the second ones, a seek back the first again.</summary>
        [Fact]
        public void A_recordings_camera_controls_and_pipeline_settings_follow_its_position()
        {
            static Dictionary<string, object?> Controls(long exposure) => new()
            {
                ["exposure_time_absolute"] = exposure, ["gain"] = 16L, ["white_balance_automatic"] = true,
            };
            static void Same(IReadOnlyDictionary<string, object?> want, IReadOnlyDictionary<string, object?> got, string where)
            {
                Assert.True(want.Count == got.Count && want.All(kv => got.TryGetValue(kv.Key, out var g) && Equals(kv.Value, g)),
                    $"{where}: {Json.Write(got)}");
            }
            using var src = new MkvSource(Clip("tiny_stereo.mkv"), ReplayMode.EveryFrame, pacePlayback: false);
            Assert.Empty(src.RecordedCameraControls);
            src.Open();
            Same(Controls(156), src.RecordedCameraControls, "open");
            Same(new Dictionary<string, object?> { ["mono_eye"] = "left" }, src.RecordedPipeline, "open");
            for (var i = 0; i < 4; i++)
            {
                using (var f = src.Grab(TimeSpan.FromSeconds(5))) Assert.NotNull(f);
                Same(Controls(i < 3 ? 156 : 312), src.RecordedCameraControls, $"frame {i}");
                Same(new Dictionary<string, object?> { ["mono_eye"] = i < 3 ? "left" : "right" }, src.RecordedPipeline, $"frame {i}");
            }
            src.SeekRelativeUs(0);
            Same(Controls(156), src.RecordedCameraControls, "seek 0");
            Same(new Dictionary<string, object?> { ["mono_eye"] = "left" }, src.RecordedPipeline, "seek 0");
            src.Close();
        }

        // ---- the stage geometry's pixels per radian --------------------------------------------

        sealed class GeometrySeen : Stage
        {
            public StageGeometry? Seen;
            public override string Name => "geometry";
            public override void Prepare(StageGeometry geometry) => Seen = geometry;
            public override void Process(StageFrame frame) { }
        }

        /// <summary>What the stage callback reads: px_per_rad_x / _y of a view window without a projection matrix
        /// (no Fx, Fy), and NaN from an older library whose struct ends before them.</summary>
        [Fact]
        public unsafe void The_stage_geometry_carries_the_pixels_per_radian_of_the_library()
        {
            using var stage = new GeometrySeen();
            var user = Interop.UserPtr.Alloc(stage);
            try
            {
                var g = new Native.depz_stage_geometry_t
                {
                    struct_size = (uint)sizeof(Native.depz_stage_geometry_t), canvas_width = 640, canvas_height = 320,
                    fx = double.NaN, fy = double.NaN, cx = double.NaN, cy = double.NaN, px_per_rad_x = 101.5, px_per_rad_y = 99.25,
                };
                Assert.Equal(0, Stage.Callbacks.OnPrepare(user, &g));
                Assert.Equal((101.5, 99.25), (stage.Seen!.PxPerRadX, stage.Seen.PxPerRadY));
                Assert.False(stage.Seen.HasIntrinsics);
                g.struct_size = (uint)((byte*)&g.px_per_rad_x - (byte*)&g);   // an older library's struct
                Assert.Equal(0, Stage.Callbacks.OnPrepare(user, &g));
                Assert.True(double.IsNaN(stage.Seen!.PxPerRadX) && double.IsNaN(stage.Seen.PxPerRadY));
                Assert.Equal(640, stage.Seen.CanvasWidth);
            }
            finally { Interop.UserPtr.Free(user); }
        }

        /// <summary>On a pinhole canvas (tiny_stereo.mkv's calibration) a stage gets Fx, Fy and no
        /// pixels per radian (the native abi_recording's check).</summary>
        [Fact]
        public void A_pinhole_canvas_has_no_pixels_per_radian()
        {
            using var stage = new GeometrySeen();
            using (var pipe = new Pipeline(new MkvSource(Clip("tiny_stereo.mkv"), ReplayMode.EveryFrame, pacePlayback: false),
                       new Stage[] { stage }))
            {
                pipe.Start();
                using (var p = pipe.Get(TimeSpan.FromSeconds(10))) Assert.NotNull(p);
                pipe.Stop();
            }
            var g = stage.Seen!;
            Assert.NotNull(g);
            Assert.True(g.HasIntrinsics, $"fx {g.Fx}");
            Assert.True(double.IsNaN(g.PxPerRadX) && double.IsNaN(g.PxPerRadY), $"{g.PxPerRadX} {g.PxPerRadY}");
        }

        // ---- a live camera's base calibration --------------------------------------------------

        /// <summary>SetBaseCalibration on a camera (skipped without one; the owner's cameras are never
        /// opened): a calibration of one eye (another lens model on a mono camera) is the source's and the pipeline's built on
        /// it, null the camera's own again; on an open source: InvalidState.</summary>
        [SkippableFact]
        public void A_camera_sources_base_calibration_is_the_one_given()
        {
            var never = new[] { "RN8P7C9IN2", "CUF0JU4F9C" };
            var status = DepzSdk.ScanCameras().FirstOrDefault(c => c.Camera != null
                && !never.Any(n => string.Equals(n, c.Serial, StringComparison.OrdinalIgnoreCase)));
            Skip.If(status == null, "no camera here");
            var camera = status!.Camera!;
            var wires = Doc("calibration", "sdk_json_vectors.json").GetProperty("cases").EnumerateArray()
                .ToDictionary(c => c.GetProperty("case").GetString()!, c => c.GetProperty("wire").GetRawText());
            using var own = camera.BaseCalibration;
            // a stereo camera: a mono calibration (its source becomes mono); a mono camera: a mono one of
            // another lens model (the source stays mono)
            using var given = Calibration.FromJson(wires[own.IsStereo || own.LensModel == LensModel.Kb4 ? "opencv5_mono" : "kb4_mono"]);
            using var src = new CameraSource(camera);
            using (var pipe = new Pipeline(src, Array.Empty<Stage>(), new PipelineConfig { Streams = Streams.Raw }))
            {
                // built, not started: the pipeline reads the source's base as it is now
                src.SetBaseCalibration(given);
                using (var c = pipe.ActiveCalibration) Assert.Equal((given.IsStereo, given.LensModel), (c.IsStereo, c.LensModel));
                src.SetBaseCalibration(null);
                using (var c = pipe.ActiveCalibration)
                {
                    Assert.Equal((own.IsStereo, own.LensModel), (c.IsStereo, c.LensModel));
                    Assert.Equal(own.BaselineM, c.BaselineM, 9);
                }
            }
            src.Open();
            try
            {
                var e = Assert.Throws<DepzException>(() => src.SetBaseCalibration(given));
                Assert.Equal(ErrorCode.InvalidState, e.Code);
            }
            finally { src.Close(); }
        }
    }
}
