// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using Depz.Camera.Sdk.Interop;

namespace Depz.Camera.Sdk
{
    /// <summary>The one exception of the SDK (Python: DepzError): a <see cref="ErrorCode"/>,
    /// a short English message for logs and details (a JSON object: what the code needs
    /// said, a serial, a path...). There are no subclasses: switch on <see cref="Code"/>.</summary>
    public sealed class DepzException : Exception
    {
        /// <summary>No message: the code's meaning (errors.json), as the reference.</summary>
        public DepzException(ErrorCode code, string? message = null, IDictionary<string, object?>? details = null)
            : base(string.IsNullOrEmpty(message) ? code.Meaning() : message)
        {
            Code = code;
            Details = details == null
                ? new Dictionary<string, object?>()
                : new Dictionary<string, object?>(details);
        }

        /// <summary>The stable code.</summary>
        public ErrorCode Code { get; }

        /// <summary>Strict JSON values: string, long, double, bool, null, lists and
        /// dictionaries of them.</summary>
        public IReadOnlyDictionary<string, object?> Details { get; }

        /// <summary>The details as JSON object text (what the C ABI keeps).</summary>
        public string DetailsJson => Json.Write(Details);

        /// <summary>The code a user callback's own exception (not a DepzException) is given where
        /// it crosses into the library; internal, as the reference's boundary mappings are (its
        /// public error_code() is gone: every public call raises only DepzException).</summary>
        internal static ErrorCode BoundaryCodeOf(Exception exception)
        {
            switch (exception)
            {
                case DepzException d: return d.Code;
                case TimeoutException _: return ErrorCode.Timeout;
                case OperationCanceledException _: return ErrorCode.Aborted;
                case FileNotFoundException _:
                case DirectoryNotFoundException _:
                case KeyNotFoundException _: return ErrorCode.NotFound;
                case IOException _: return ErrorCode.IoError;
                case ArgumentException _: return ErrorCode.InvalidArgument;
                case NotImplementedException _: return ErrorCode.NotImplemented;
                case ObjectDisposedException _: return ErrorCode.InvalidState;
                case InvalidOperationException _: return ErrorCode.InvalidState;
                default: return ErrorCode.Internal;
            }
        }

        /// <inheritdoc/>
        public override string ToString() =>
            $"DepzException({Code.Value()}, {Message}{(Details.Count > 0 ? ", " + DetailsJson : "")})";
    }
}
