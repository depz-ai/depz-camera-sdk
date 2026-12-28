// SPDX-License-Identifier: Apache-2.0
using System;
using System.IO;
using System.Linq;
using System.Text.Json;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>Pipeline.Info's model, model label, variant and engine (depz_pipeline_info: the depth stage's)
    /// against the reference's PipelineInfo (contracts/sdk/pipeline_info_vectors.json, written by
    /// tools/native/make_pipeline_info_vectors.py from the reference SDK): on the committed recording
    /// without stages and with a depth stage on a classical model, before start and after the
    /// first frame. The reference's engine None is "" here; its PipelineInfo has no variant (the
    /// variant is the one the model was built with, the case's).</summary>
    public class PipelineInfoTests
    {
        static readonly Settings NoStore = new Settings { CorrectionStore = false, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false };

        public PipelineInfoTests() { DepzSdk.Configure(NoStore); }

        static void Matches(PipelineInfo got, JsonElement want, string variant, string where)
        {
            Assert.True(want.GetProperty("model").GetString() == got.Model, $"{where}: model {got.Model}");
            var engine = want.GetProperty("engine");
            Assert.True((engine.ValueKind == JsonValueKind.Null ? "" : engine.GetString()) == got.Engine,
                $"{where}: engine {got.Engine}");
            Assert.True(variant == got.Variant, $"{where}: variant {got.Variant}");
            Assert.True(want.GetProperty("model_label").GetString() == got.ModelLabel, $"{where}: model_label {got.ModelLabel}");
            var input = want.GetProperty("input_size");
            Assert.True((input[0].GetInt32(), input[1].GetInt32()) == got.InputSize, $"{where}: input_size {got.InputSize}");
            var ceiling = want.GetProperty("max_disparity_px");
            Assert.True((ceiling.ValueKind == JsonValueKind.Null ? null : ceiling.GetDouble()) == got.MaxDisparityPx,
                $"{where}: max_disparity_px {got.MaxDisparityPx}");
            Assert.True(want.GetProperty("disparity_offset_verified").GetBoolean() == got.DisparityOffsetVerified,
                $"{where}: disparity_offset_verified {got.DisparityOffsetVerified}");
            Assert.True(want.GetProperty("canvas_fit_mode").GetString() == got.CanvasFitMode, $"{where}: canvas_fit_mode {got.CanvasFitMode}");
            var filters = want.GetProperty("filters").EnumerateArray()
                .Select(f => new FilterInfo(f.GetProperty("slug").GetString()!, f.GetProperty("label").GetString()!,
                    f.GetProperty("operates_on").GetString()!)).ToList();
            Assert.True(filters.SequenceEqual(got.Filters),
                $"{where}: filters {string.Join(", ", got.Filters)}, the reference's {string.Join(", ", filters)}");
            var layout = want.GetProperty("canvas_layout");
            if (layout.ValueKind == JsonValueKind.Null)
            {
                Assert.True(got.CanvasLayout == null, $"{where}: a canvas layout before the first frame");
            }
            else
            {
                var l = got.CanvasLayout ?? throw new Xunit.Sdk.XunitException($"{where}: no canvas layout");
                foreach (var (key, value) in new (string, double)[]
                         {
                             ("scale", l.Scale), ("valid_w", l.ValidW), ("valid_h", l.ValidH), ("pad_x", l.PadX), ("pad_y", l.PadY),
                             ("eye_w", l.EyeW), ("eye_h", l.EyeH), ("frame_x", l.FrameX), ("frame_y", l.FrameY),
                             ("frame_w", l.FrameW), ("frame_h", l.FrameH), ("right_shift_px", l.RightShiftPx),
                         })
                    Assert.True(layout.GetProperty(key).GetDouble() == value, $"{where}: canvas_layout.{key} {value}");
                Assert.True(layout.GetProperty("eye").GetString() == (l.Eye == Eye.Right ? "right" : "left"), $"{where}: canvas_layout.eye {l.Eye}");
                // the canvas is the model's input (or, without a model, the canvas the pipeline made)
                Assert.True((l.CanvasHeight, l.CanvasWidth) == got.InputSize, $"{where}: canvas {l.CanvasWidth}x{l.CanvasHeight}");
                Assert.False(l.IsView, $"{where}: a pinhole recording's layout is a view");
            }
        }

        [Fact]
        public void The_model_its_variant_and_engine_are_the_references()
        {
            using var doc = JsonDocument.Parse(File.ReadAllText(Repo.Contracts("sdk", "pipeline_info_vectors.json")));
            var recording = Repo.Path_(doc.RootElement.GetProperty("recording").GetString()!.Split('/'));
            var cases = doc.RootElement.GetProperty("cases").EnumerateArray().ToList();
            Assert.Contains(cases, c => c.GetProperty("model").ValueKind != JsonValueKind.Null);
            foreach (var c in cases)
            {
                var name = c.GetProperty("name").GetString()!;
                var model = c.GetProperty("model");
                Stage[] stages = Array.Empty<Stage>();
                var variant = "";
                if (model.ValueKind != JsonValueKind.Null)
                {
                    variant = model[1].GetString()!;
                    stages = new Stage[] { new DepthStage(DepzInference.BuildInference(model[0].GetString()!, variant)) };
                }
                using var pipe = new Pipeline(new MkvSource(recording, ReplayMode.EveryFrame, loop: false, pacePlayback: false), stages);
                Matches(pipe.Info, c.GetProperty("before_start"), variant, $"{name}.before_start");
                pipe.Start();
                using (var first = pipe.Get(TimeSpan.FromSeconds(30)))
                    Assert.True(first != null, $"{name}: no frame from the recording");
                Matches(pipe.Info, c.GetProperty("after_first_frame"), variant, $"{name}.after_first_frame");
                pipe.Stop();
            }
        }

        /// <summary>A program's own model on an engine "fake", with its class's label or none.</summary>
        sealed class OwnModel : DepthInferenceBase
        {
            readonly string? _label;
            public OwnModel(string? label) { _label = label; }
            public override string Slug => "own-stereo";
            public override string Engine => "fake";
            public override string? Label => _label;
            public override void Infer(ImageView left, ImageView? right, Span<float> output, int outputStride) { }
        }

        [Fact]
        public void An_own_models_label_is_the_references()
        {
            // the reference: a NeuralInferenceBase on the engine "fake" is "<SLUG> on fake"
            // (InferenceBase.label's rule); a class that overrides label gives its own
            foreach (var (label, want) in new[] { ((string?)null, "own-stereo on fake"), ("My stereo (v2)", "My stereo (v2)") })
            {
                using var inf = new OwnModel(label).Build();
                using var pipe = new Pipeline(new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, loop: false, pacePlayback: false),
                    new Stage[] { new DepthStage(inf) });
                Assert.Equal(want, pipe.Info.ModelLabel);
                Assert.Equal("fake", pipe.Info.Engine);
                Assert.Equal("own-stereo", pipe.Info.Model);
            }
        }
    }
}
