// SPDX-License-Identifier: Apache-2.0
using System;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>What a .NET program sets in its own environment after start reaches the SDK
    /// (Environment.SetEnvironmentVariable writes the process's block; on Windows the C
    /// runtime's copy, which the SDK read before n/win-getenv, does not see it). Windows only:
    /// on Linux and macOS .NET keeps the change in its own copy and never calls setenv, so no
    /// native library sees it (a .NET property, not the SDK's).</summary>
    public class SettingsEnvTests
    {
        static readonly string[] Names = { "DEPZ_RECALIBRATION", "DEPZ_CORRECTION_STORE", "DEPZ_CALIBRATION_WEB", "DEPZ_CALIBRATION_WEB_URL" };

        [SkippableFact]
        public void A_variable_set_in_the_process_reaches_FromEnv()
        {
            Skip.IfNot(OperatingSystem.IsWindows(), "on Linux and macOS .NET does not pass its environment changes to native code");
            var before = Array.ConvertAll(Names, Environment.GetEnvironmentVariable);
            try
            {
                var web = "http://localhost:8080/z\u00fcrich/\u65e5\u672c"; // beyond the ANSI code page: UTF-8
                Environment.SetEnvironmentVariable("DEPZ_RECALIBRATION", " Manual ");
                Environment.SetEnvironmentVariable("DEPZ_CORRECTION_STORE", "off");
                Environment.SetEnvironmentVariable("DEPZ_CALIBRATION_WEB", "off");
                Environment.SetEnvironmentVariable("DEPZ_CALIBRATION_WEB_URL", web);
                var s = Settings.FromEnv();
                Assert.Equal(RecalibrationMode.Manual, s.Recalibration);
                Assert.False(s.CorrectionStore);
                Assert.False(s.CalibrationWeb);
                Assert.Equal(web, s.CalibrationWebUrl);

                // removed in the process: gone for the SDK too
                foreach (var n in Names) Environment.SetEnvironmentVariable(n, null);
                var d = Settings.FromEnv();
                Assert.Null(d.Recalibration);
                Assert.True(d.CorrectionStore);
                Assert.True(d.CalibrationWeb);
                Assert.Equal(Settings.DefaultCalibrationWebUrl, d.CalibrationWebUrl);
            }
            finally
            {
                for (var i = 0; i < Names.Length; i++) Environment.SetEnvironmentVariable(Names[i], before[i]);
            }
        }
    }
}
