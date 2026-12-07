// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>The one error model (the reference's test_error_details / test_contracts, the
    /// binding's errors tests): a DepzException with the code, the message and the details
    /// of the C ABI, both ways across it.</summary>
    public class ErrorTests
    {
        [Fact]
        public void A_native_library_that_does_not_load_is_unavailable_and_names_the_cause()
        {
            // a file that is not a library stands for one whose dependency is missing (F-win-07/08)
            var dir = Directory.CreateTempSubdirectory("depz-csharp-load").FullName;
            var path = Path.Combine(dir, OperatingSystem.IsWindows() ? "depz.dll" : "libdepz.so.1");
            File.WriteAllText(path, "not a library");
            try
            {
                var e = NativeLoader.LoadFailure("depz", path, "the loader's message");
                Assert.Equal(ErrorCode.Unavailable, e.Code);
                Assert.Contains($"'depz' ({path}) cannot be loaded", e.Message);
                Assert.Equal("native_load_failed", e.Details["reason"]);
                Assert.Equal(path, e.Details["library"]);
                Assert.True(e.Details.ContainsKey("cause"));
                if (OperatingSystem.IsWindows()) Assert.True(e.Details.ContainsKey("vc_runtime_missing"));
            }
            finally { Directory.Delete(dir, true); }
        }

        /// <summary>Which cause a load failure names (VcRuntime, the Java port's keys), on every OS: the
        /// runtime only when it is one (files missing, or an msvcp140 older than 14.40 in use), the
        /// loader's own cause otherwise; the arm64 redistributable on arm64.</summary>
        [Theory]
        [InlineData("14.36.32532.0", "", "x64", "older msvcp140 (14.36.32532.0)", "vc_redist.x64")]
        [InlineData("14.36.32532.0", "concrt140.dll", "x64", "concrt140.dll not found, and an older msvcp140", "vc_redist.x64")]
        [InlineData("14.44.35211.0", "msvcp140_1.dll,concrt140.dll", "x64", "msvcp140_1.dll, concrt140.dll not found; install vc_redist.x64", "vc_redist.x64")]
        [InlineData(null, "msvcp140.dll", "arm64", "msvcp140.dll not found; install vc_redist.arm64", "vc_redist.arm64.exe")]
        [InlineData("14.44.35211.0", "", "x64", "LOADER CAUSE (the Visual C++ runtime is in place, msvcp140 14.44.35211.0", null)]
        [InlineData(null, "", "arm64", "LOADER CAUSE (the Visual C++ runtime is in place;", null)]
        [InlineData("bad", "", "x64", "LOADER CAUSE", null)]
        public void A_load_failure_names_the_runtime_only_when_it_is_the_cause(
            string? version, string missing, string arch, string says, string? redist)
        {
            var m = missing.Length == 0 ? Array.Empty<string>() : missing.Split(',');
            var e = NativeLoader.LoadFailure("depz", @"C:\app\depz.dll", "LOADER CAUSE", new VcRuntime(version, m, arch));
            Assert.Equal(ErrorCode.Unavailable, e.Code);
            Assert.Contains(says, e.Message);
            if (redist != null) Assert.Contains(redist, e.Message);
            else Assert.DoesNotContain("vc_redist", e.Message);
            if (arch == "arm64") Assert.DoesNotContain("vc_redist.x64", e.Message);
            Assert.Equal(m, (List<string>)e.Details["vc_runtime_missing"]!);
            Assert.Equal(version != null, e.Details.ContainsKey("msvcp140_version"));
            Assert.Equal("LOADER CAUSE", e.Details["cause"]);
        }

        /// <summary>vcruntime140_1.dll (x64's FH4 handler) is looked for on x64 only: vc_redist.arm64 has no
        /// ARM64 one, so an arm64 process would be told it is missing for ever.</summary>
        [Fact]
        public void The_runtime_files_looked_for_follow_the_architecture()
        {
            var x64 = VcRuntime.FilesFor("x64");
            Assert.Contains("vcruntime140_1.dll", x64);
            Assert.Contains("msvcp140.dll", x64);
            var arm64 = VcRuntime.FilesFor("arm64");
            Assert.DoesNotContain("vcruntime140_1.dll", arm64);
            Assert.Equal(new[] { "msvcp140.dll", "msvcp140_1.dll", "concrt140.dll", "vcruntime140.dll" }, arm64);
            Assert.Equal(arm64.Concat(new[] { "vcruntime140_1.dll" }), x64);
        }

        [Fact]
        public void No_message_is_the_codes_meaning()
        {
            var e = new DepzException(ErrorCode.CameraBusy);
            Assert.Equal(ErrorCode.CameraBusy.Meaning(), e.Message);
            Assert.Empty(e.Details);
            Assert.Equal("camera_busy", e.Code.Value());
            Assert.Equal(7, (int)e.Code);
        }

        [Fact]
        public void A_callbacks_own_exception_gets_a_code_by_its_type()
        {
            Assert.Equal(ErrorCode.Timeout, DepzException.BoundaryCodeOf(new TimeoutException()));
            Assert.Equal(ErrorCode.NotFound, DepzException.BoundaryCodeOf(new FileNotFoundException()));
            Assert.Equal(ErrorCode.NotFound, DepzException.BoundaryCodeOf(new KeyNotFoundException()));
            Assert.Equal(ErrorCode.IoError, DepzException.BoundaryCodeOf(new IOException()));
            Assert.Equal(ErrorCode.InvalidArgument, DepzException.BoundaryCodeOf(new ArgumentException()));
            Assert.Equal(ErrorCode.Internal, DepzException.BoundaryCodeOf(new Exception()));
            Assert.Equal(ErrorCode.UsbBandwidth, DepzException.BoundaryCodeOf(new DepzException(ErrorCode.UsbBandwidth)));
        }

        [Fact]
        public void A_native_failure_is_a_DepzException_with_its_code_message_and_details()
        {
            var e = Assert.Throws<DepzException>(() =>
            {
                using var src = new MkvSource(Path.Combine(Repo.TempDir(), "missing.mkv"));
                src.Open();
            });
            Assert.Equal(ErrorCode.NotFound, e.Code);
            Assert.NotEqual("", e.Message);
            Assert.EndsWith("missing.mkv", (string)e.Details["path"]!);
        }

        [Theory]
        [InlineData(3, ErrorCode.RecordingNeedsMigration)]
        [InlineData(4, ErrorCode.RecordingUnsupported)]
        [InlineData(5, ErrorCode.RecordingUnsupported)]
        public void Old_schemas_are_refused_with_their_code(int schema, ErrorCode code)
        {
            using var src = new MkvSource(Repo.Contracts("recording", $"tiny_schema{schema}.mkv"));
            var e = Assert.Throws<DepzException>(() => src.Open());
            Assert.Equal(code, e.Code);
            Assert.Equal((long)schema, e.Details["schema"]);
        }

        [Fact]
        public unsafe void Details_that_are_not_an_object_are_kept_under_details()
        {
            var m = Utf8.Bytes("bad");
            var d = Utf8.Bytes("[1, 2]");
            fixed (byte* pm = m) fixed (byte* pd = d)
                NativeMethods.depz_error_set((int)ErrorCode.IoError, pm, pd);
            var e = Status.Failure((int)ErrorCode.IoError);
            Assert.Equal(ErrorCode.IoError, e.Code);
            Assert.Equal("bad", e.Message);
            // depz.h, depz_error_set: details that are not a JSON object are kept as their text
            Assert.Equal("[1, 2]", e.Details["details"]);
        }

        [Fact]
        public unsafe void A_message_longer_than_the_record_comes_whole()
        {
            // depz_error_t.message holds 255 bytes; depz_last_error_message gives the rest
            var whole = new string('x', 300) + " \u00d7 copy /a/long/cache/path/models from another computer";
            var m = Utf8.Bytes(whole);
            fixed (byte* pm = m)
                NativeMethods.depz_error_set((int)ErrorCode.DownloadFailed, pm, null);
            var e = Status.Failure((int)ErrorCode.DownloadFailed);
            Assert.Equal(whole, e.Message);
            Assert.EndsWith("copy /a/long/cache/path/models from another computer", e.Message);
        }

        [Fact]
        public void A_status_the_contract_does_not_know_is_internal_with_the_status()
        {
            var e = Status.Failure(9999);
            Assert.Equal(ErrorCode.Internal, e.Code);
            Assert.Equal(9999L, e.Details["status"]);
        }

        sealed class Failing : CustomFrameSource
        {
            private readonly Exception _ex;
            public Failing(Exception ex) { _ex = ex; }
            protected override SourceInfo OpenSource() => throw _ex;
            protected override SourceImage? GrabImage(TimeSpan? timeout) => null;
        }

        [Fact]
        public void A_DepzException_in_a_callback_crosses_the_library_whole()
        {
            var details = new Dictionary<string, object?> { ["serial"] = "RRX6L1PSJ4", ["tries"] = 3L, ["ok"] = false };
            using var src = new Failing(new DepzException(ErrorCode.CameraBusy, "held by another program", details));
            var e = Assert.Throws<DepzException>(() => src.Open());
            Assert.Equal(ErrorCode.CameraBusy, e.Code);
            Assert.Equal("held by another program", e.Message);
            Assert.Equal("RRX6L1PSJ4", e.Details["serial"]);
            Assert.Equal(3L, e.Details["tries"]);
            Assert.Equal(false, e.Details["ok"]);
        }

        [Fact]
        public void Another_exception_in_a_callback_gets_its_code_and_type()
        {
            using var src = new Failing(new ArgumentException("no such eye"));
            var e = Assert.Throws<DepzException>(() => src.Open());
            Assert.Equal(ErrorCode.InvalidArgument, e.Code);
            Assert.Contains("no such eye", e.Message);
            Assert.Equal(typeof(ArgumentException).FullName, e.Details["exception"]);
        }

        [Fact]
        public void Details_are_strict_json()
        {
            var e = new DepzException(ErrorCode.Internal, "x",
                new Dictionary<string, object?> { ["nan"] = double.NaN, ["s"] = "a\"b\n", ["l"] = new List<object?> { 1L, null } });
            Assert.Equal("{\"nan\":null,\"s\":\"a\\\"b\\n\",\"l\":[1,null]}", e.DetailsJson);
            Assert.IsType<Dictionary<string, object?>>(Json.Parse(e.DetailsJson));
        }
    }
}
