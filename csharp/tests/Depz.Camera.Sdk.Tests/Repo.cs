// SPDX-License-Identifier: Apache-2.0
using System;
using System.IO;
using Xunit;

// The settings are process-wide (DepzSdk.Configure): one test at a time.
[assembly: CollectionBehavior(DisableTestParallelization = true)]

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>Where the tests find the repository's contracts and fixtures: DEPZ_REPO, or
    /// the first folder above the tests that holds contracts/errors.json.</summary>
    internal static class Repo
    {
        public static readonly string Root = Find();

        static string Find()
        {
            var env = Environment.GetEnvironmentVariable("DEPZ_REPO");
            if (!string.IsNullOrEmpty(env)) return Path.GetFullPath(env);
            var d = new DirectoryInfo(AppContext.BaseDirectory);
            while (d != null && !File.Exists(Path.Combine(d.FullName, "contracts", "errors.json"))) d = d.Parent;
            if (d == null) throw new InvalidOperationException("the repository was not found: set DEPZ_REPO");
            return d.FullName;
        }

        public static string Path_(params string[] parts) => Path.Combine(Root, Path.Combine(parts));

        public static string Contracts(params string[] parts) => Path.Combine(Root, "contracts", Path.Combine(parts));

        public static string SampleMkv =>
            Path_("packages", "depz-camera-sdk-pure-python", "tests", "fixtures", "sample_stereo.mkv");

        public static string TempDir()
        {
            var d = Path.Combine(Path.GetTempPath(), "depz-csharp-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(d);
            return d;
        }
    }

    /// <summary>What the native SDK does not do yet (DEPZ_E_NOT_IMPLEMENTED, with the C
    /// function in its details): the test is skipped and names that function, so the skip
    /// goes away by itself when the native SDK has it. Only NOT_IMPLEMENTED is skipped; any
    /// other failure fails the test.</summary>
    internal static class NativeGap
    {
        public static T Need<T>(Func<T> call)
        {
            try { return call(); }
            catch (DepzException e) when (e.Code == ErrorCode.NotImplemented)
            {
                throw new SkipException(Reason(e));
            }
        }

        public static void Need(Action call) => Need(() => { call(); return 0; });

        public static string Reason(DepzException e) =>
            "native SDK: " + (e.Details.TryGetValue("function", out var f) ? f : e.Message) + " not implemented yet";
    }
}
