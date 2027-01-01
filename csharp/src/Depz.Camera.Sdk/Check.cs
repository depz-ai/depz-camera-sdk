// SPDX-License-Identifier: Apache-2.0
using System.Collections.Generic;
using System.Linq;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>How one line of the self-check came out.</summary>
    public enum CheckStatus
    {
        /// <summary>It is in order.</summary>
        Ok = 0,
        /// <summary>A fact, neither good nor bad.</summary>
        Info = 1,
        /// <summary>Something does not work or may not; the rest does.</summary>
        Warn = 2,
        /// <summary>The SDK cannot do its work here until this is repaired.</summary>
        Fail = 3,
    }

    /// <summary>One line of the self-check. Id: what was looked at ("engines", "cameras", "camera_access",
    /// "model_cache", "disk", ...); Code: which case of it, for programs, "" when there is one only; Message: a
    /// sentence for people; Fix: the one command that repairs it, or what to do, "" when nothing is wrong.</summary>
    public sealed record CheckItem(string Id, CheckStatus Status, string Code, string Message, string Fix);

    /// <summary>What <see cref="DepzInference.Check"/> found. Checks: each thing it looked at; Json: the whole
    /// report, as `depz-camera check --json` prints it (schema depz.check/1): also the versions, the computer, the
    /// engines, the cameras and the model folder.</summary>
    public sealed record CheckReport(IReadOnlyList<CheckItem> Checks, string Json)
    {
        /// <summary>No check failed.</summary>
        public bool Ok => Checks.All(c => c.Status != CheckStatus.Fail);
    }

    public static partial class DepzInference
    {
        /// <summary>Looks at this computer (Python: check): what is installed for the SDK, what is missing and the
        /// one command that repairs it. Writes nothing, uses no network, opens no camera's stream. Blocks a few
        /// seconds at most. expectEngine: the engine this installation is for ("tensorrt", "cuda", "cpu", ...): not there
        /// is a failure; null: the board's own, else any. cameraScan false: the cameras are listed only.</summary>
        public static unsafe CheckReport Check(string? expectEngine = null, bool cameraScan = true)
        {
            var engine = expectEngine == null ? null : Utf8.Bytes(expectEngine);
            depz_check_report_handle report;
            fixed (byte* e = engine)
            {
                depz_check_options_t o = default;
                o.struct_size = (uint)sizeof(depz_check_options_t);
                o.expect_engine = e;
                o.camera_scan = cameraScan ? NativeMethods.DEPZ_SWITCH_ON : NativeMethods.DEPZ_SWITCH_OFF;
                Status.Check(NativeMethods.depz_check(Context(), &o, out report));
            }
            using (report)
            {
                nuint n;
                Status.Check(NativeMethods.depz_check_report_count(report, &n));
                var checks = new List<CheckItem>((int)n);
                for (nuint i = 0; i < n; i++)
                {
                    depz_check_item_t c = default;
                    c.struct_size = (uint)sizeof(depz_check_item_t);
                    Status.Check(NativeMethods.depz_check_report_at(report, i, &c));
                    checks.Add(new CheckItem(Utf8.Read(c.id), (CheckStatus)c.status, Utf8.Read(c.code), Utf8.Read(c.message), Utf8.Read(c.fix)));
                }
                return new CheckReport(checks, Status.Text((buf, cap, needed) => NativeMethods.depz_check_report_json(report, buf, cap, needed)));
            }
        }
    }
}
