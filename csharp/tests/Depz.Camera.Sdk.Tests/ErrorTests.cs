// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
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
