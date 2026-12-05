// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>The generated layer against the C ABI as the C compiler sees it, and the
    /// error codes against contracts/errors.json.</summary>
    public class AbiTests
    {
        static IEnumerable<Type> Structs() =>
            typeof(NativeMethods).Assembly.GetTypes().Where(t => t.Namespace == "Depz.Camera.Sdk.Native" && t.IsValueType && !t.IsEnum
                                                                 && t.Name.StartsWith("depz_") && !t.IsNested);

        /// <summary>Every struct's size and every field's offset equal the C compiler's
        /// (AbiProbe.g.c, compiled and run by tools/run_tests.sh: DEPZ_ABI_PROBE_JSON).</summary>
        [SkippableFact]
        public void Every_struct_has_the_C_layout()
        {
            var probe = Environment.GetEnvironmentVariable("DEPZ_ABI_PROBE_JSON");
            Skip.If(string.IsNullOrEmpty(probe), "DEPZ_ABI_PROBE_JSON not set: no C compiler run on this host");
            var c = (Dictionary<string, object?>)Json.Parse(File.ReadAllText(probe!))!;
            var structs = Structs().ToList();
            Assert.Equal(c.Keys.OrderBy(k => k, StringComparer.Ordinal), structs.Select(s => s.Name).OrderBy(k => k, StringComparer.Ordinal));
            foreach (var t in structs)
            {
                var want = (Dictionary<string, object?>)c[t.Name]!;
                Assert.True((long)want["size"]! == Marshal.SizeOf(t), $"{t.Name}: size {Marshal.SizeOf(t)}, C {want["size"]}");
                var fields = (Dictionary<string, object?>)want["fields"]!;
                var mine = t.GetFields(BindingFlags.Public | BindingFlags.Instance);
                Assert.Equal(fields.Count, mine.Length);
                foreach (var f in mine)
                {
                    var name = f.Name;
                    Assert.True(fields.ContainsKey(name), $"{t.Name}.{name}: not in C");
                    var off = Marshal.OffsetOf(t, name).ToInt64();
                    Assert.True((long)fields[name]! == off, $"{t.Name}.{name}: offset {off}, C {fields[name]}");
                }
            }
        }

        [Fact]
        public void Every_struct_starts_with_struct_size()
        {
            foreach (var t in Structs())
                Assert.Equal("struct_size", t.GetFields(BindingFlags.Public | BindingFlags.Instance)[0].Name);
        }

        [Fact]
        public void The_codes_are_the_contracts()
        {
            var doc = (Dictionary<string, object?>)Json.Parse(File.ReadAllText(Repo.Contracts("errors.json")))!;
            var codes = ((List<object?>)doc["codes"]!).Cast<Dictionary<string, object?>>().ToList();
            Assert.Equal(codes.Count, Enum.GetValues(typeof(ErrorCode)).Length);
            foreach (var c in codes)
            {
                Assert.True(ErrorCodeExtensions.TryParse((string)c["code"]!, out var code));
                Assert.Equal((long)c["value"]!, (long)(int)code);
                Assert.Equal((string)c["meaning"]!, code.Meaning());
            }
        }

        [Fact]
        public unsafe void The_library_names_each_code_as_the_contract()
        {
            foreach (ErrorCode code in Enum.GetValues(typeof(ErrorCode)))
                Assert.Equal(code.Value(), Utf8.Read(NativeMethods.depz_status_name((int)code)));
            Assert.Equal("ok", Utf8.Read(NativeMethods.depz_status_name(0)));
        }

        [Fact]
        public void The_library_version_is_the_pep440_release_version_and_the_host_clock_runs()
        {
            // contracts/sdk/c_api.md section 3: the version pattern every test of depz_version uses
            var text = File.ReadAllText(Repo.Contracts("sdk", "c_api.md"));
            var m = System.Text.RegularExpressions.Regex.Match(text, @"\(the version pattern\):\s*`([^`]+)`");
            Assert.True(m.Success, "c_api.md names no version pattern");
            Assert.Matches(m.Groups[1].Value, DepzSdk.Version);
            var a = DepzSdk.HostClockNs();
            var b = DepzSdk.HostClockNs();
            Assert.True(a > 0 && b >= a);
        }

        [Fact]
        public unsafe void The_init_functions_are_the_headers_defaults()
        {
            depz_pipeline_config_t p;
            NativeMethods.depz_pipeline_config_init(&p);
            Assert.Equal((uint)sizeof(depz_pipeline_config_t), p.struct_size);
            Assert.Equal(0u, p.streams);   // depth with stages, rectified without
            Assert.Equal(NativeMethods.DEPZ_DROP_SOURCE_DEFAULT, p.output_drop_policy);   // the source's
            Assert.Equal(4, p.max_output_queue);
            Assert.Equal(10.0, p.no_frames_after_s);
            Assert.True(p.recalibration == null && p.roi == null);
            depz_config_t c;
            NativeMethods.depz_config_init(&c);
            Assert.Equal((uint)NativeMethods.DEPZ_API_VERSION, c.api_version);
            Assert.Equal(NativeMethods.DEPZ_LOG_WARNING, c.log_level);
            // the library accepts what the C# init makes
            Assert.Equal(NativeMethods.DEPZ_OK, NativeMethods.depz_context_create(&c, out var ctx));
            ctx.Dispose();
        }

        [Fact]
        public unsafe void An_api_version_above_the_librarys_is_refused()
        {
            depz_config_t c;
            NativeMethods.depz_config_init(&c);
            c.api_version = NativeMethods.DEPZ_API_VERSION + 1;
            var st = NativeMethods.depz_context_create(&c, out var ctx);
            ctx.Dispose();
            Assert.Equal((int)ErrorCode.UnsupportedVersion, st);
        }
    }
}
