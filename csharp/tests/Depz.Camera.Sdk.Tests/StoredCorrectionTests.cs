// SPDX-License-Identifier: Apache-2.0
using System;
using System.IO;
using System.Text.Json;
using System.Text.Json.Nodes;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>A camera's stored correction without a pipeline (DepzSdk.CameraCalibration,
    /// StoredCorrection, ClearCorrection; Python: camera_calibration, stored_correction,
    /// clear_correction) against the reference's vectors (contracts/recalibration/
    /// stored_correction_vectors.json), on the native SDK's stand-in camera (TESTS ONLY): its storage
    /// controls ("ptz"), its base record and what its flash holds ("storage") from the vectors. Run by
    /// tools/run_tests.sh in a process of its own started with DEPZ_TEST_STAND_IN_CAMERA naming a file
    /// this class rewrites per case (.NET hands the native library only the environment the process
    /// started with; the stand-in reads the file at every listing and keeps its controls per file text).
    /// The stand-in's correction store never has a web copy, and the calibration site is off: nothing
    /// reaches a site.</summary>
    [Trait("Category", "StoredCorrection")]
    [Collection("StoredCorrection")]
    public class StoredCorrectionTests
    {
        const string Serial = "VRX6L1PSJ4";   // the vectors' camera
        static readonly JsonNode V =
            JsonNode.Parse(File.ReadAllText(Repo.Contracts("recalibration", "stored_correction_vectors.json")))!;

        static string StandInFile
        {
            get
            {
                var f = Environment.GetEnvironmentVariable("DEPZ_TEST_STAND_IN_CAMERA");
                Assert.False(string.IsNullOrEmpty(f),
                    "run by tools/run_tests.sh's stored-correction step (DEPZ_TEST_STAND_IN_CAMERA set at the process start)");
                return f!;
            }
        }

        static JsonNode Case(string name)
        {
            foreach (var c in V["cases"]!.AsArray())
                if ((string)c!["name"]! == name) return c;
            throw new InvalidOperationException(name);
        }

        /// <summary>The stand-in as the case says; tag: what makes the text (and so its control
        /// memory) the test's own.</summary>
        static void StandIn(string tag, bool record = true, JsonNode? storage = null)
        {
            var doc = new JsonObject
            {
                ["calibration"] = V["calibration"]!.DeepClone(),
                ["serial"] = Serial,
                ["ptz"] = true,
                // the capture's clock name fits its 32-byte field (depz_source_info_t.clock_domain)
                ["clock_domain"] = "sc_" + tag + "_" + Guid.NewGuid().ToString("N").Substring(0, 12),
            };
            if (record) doc["base_record"] = V["base_record"]!.DeepClone();
            if (storage != null) doc["storage"] = storage.DeepClone();
            File.WriteAllText(StandInFile, doc.ToJsonString());
        }

        public StoredCorrectionTests()
        {
            DepzSdk.Configure(new Settings { CorrectionStore = true, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false });
        }

        static bool SameJson(JsonNode? a, JsonNode? b, double tol)
        {
            if (a is JsonValue va && b is JsonValue vb)
            {
                if (va.GetValueKind() == JsonValueKind.Number && vb.GetValueKind() == JsonValueKind.Number)
                    return Math.Abs(va.GetValue<double>() - vb.GetValue<double>()) <= tol;
                return va.ToJsonString() == vb.ToJsonString();
            }
            if (a is JsonObject oa && b is JsonObject ob)
            {
                if (oa.Count != ob.Count) return false;
                foreach (var kv in oa)
                    if (!ob.ContainsKey(kv.Key) || !SameJson(kv.Value, ob[kv.Key], tol)) return false;
                return true;
            }
            if (a is JsonArray aa && b is JsonArray ab)
            {
                if (aa.Count != ab.Count) return false;
                for (int i = 0; i < aa.Count; i++)
                    if (!SameJson(aa[i], ab[i], tol)) return false;
                return true;
            }
            return a == null && b == null;
        }

        static JsonNode Json(Calibration c) { using (c) return JsonNode.Parse(c.ToJson())!; }

        [Fact]
        public void A_stored_correction_is_read_put_in_force_and_cleared_as_the_reference_does()
        {
            var one = Case("one_stored");
            var tol = (double)V["tolerance"]!;
            StandIn("one", storage: one["controls"]);
            var stored = DepzSdk.StoredCorrection(Serial);
            Assert.NotNull(stored);
            var want = one["stored"]!.AsArray();
            Assert.Equal(new[] { (double)want[0]!, (double)want[1]!, (double)want[2]!, (double)want[3]! }, stored!.AsArray());
            // the default is corrected
            Assert.True(SameJson(Json(DepzSdk.CameraCalibration(Serial)), one["corrected_calibration"], tol));
            Assert.True(SameJson(Json(DepzSdk.CameraCalibration()), one["corrected_calibration"], tol));
            var baseJson = Json(DepzSdk.CameraCalibration(Serial, corrected: false));
            Assert.False(SameJson(baseJson, one["corrected_calibration"], tol));
            using (var info = DepzSdk.FindCamera(Serial)) Assert.True(SameJson(Json(info.BaseCalibration), baseJson, 0.0));

            DepzSdk.ClearCorrection(Serial);
            Assert.Null(DepzSdk.StoredCorrection(Serial));
            Assert.True(SameJson(Json(DepzSdk.CameraCalibration(Serial)), baseJson, 0.0));
            DepzSdk.ClearCorrection();   // holds none: cleared all the same
            Assert.Null(DepzSdk.StoredCorrection());
        }

        [Fact]
        public void A_camera_whose_storage_was_never_written_has_none_and_its_base_calibration()
        {
            StandIn("never");
            Assert.Null(DepzSdk.StoredCorrection(Serial));
            Assert.True(SameJson(Json(DepzSdk.CameraCalibration(Serial)),
                Json(DepzSdk.CameraCalibration(Serial, corrected: false)), 0.0));
        }

        [Fact]
        public void A_camera_without_a_correction_store_has_none_and_nothing_to_clear()
        {
            StandIn("no-record", record: false);
            Assert.Null(DepzSdk.StoredCorrection(Serial));
            var e = Assert.Throws<DepzException>(() => DepzSdk.ClearCorrection(Serial));
            Assert.Equal(ErrorCode.Unavailable, e.Code);
            Assert.Equal("no_store", e.Details["reason"]);
        }

        [Fact]
        public void A_camera_not_attached_is_camera_not_found()
        {
            StandIn("absent");
            Assert.Equal(ErrorCode.CameraNotFound,
                Assert.Throws<DepzException>(() => DepzSdk.StoredCorrection("RRX6L1PSJ4")).Code);
            Assert.Equal(ErrorCode.CameraNotFound,
                Assert.Throws<DepzException>(() => DepzSdk.CameraCalibration("RRX6L1PSJ4")).Code);
            Assert.Equal(ErrorCode.CameraNotFound,
                Assert.Throws<DepzException>(() => DepzSdk.ClearCorrection("RRX6L1PSJ4")).Code);
        }
    }

    [CollectionDefinition("StoredCorrection", DisableParallelization = true)]
    public class StoredCorrectionCollection { }
}
