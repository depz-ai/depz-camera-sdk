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
}
