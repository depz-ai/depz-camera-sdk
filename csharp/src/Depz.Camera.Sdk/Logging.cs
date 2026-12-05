// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Concurrent;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Threading;
using AOT;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>The level of a log record (DEPZ_LOG_*, the values of Python's logging). Any
    /// other value is passed through as it is.</summary>
    public enum LogLevel
    {
        /// <summary>Detail for a developer.</summary>
        Debug = NativeMethods.DEPZ_LOG_DEBUG,
        /// <summary>What happens.</summary>
        Info = NativeMethods.DEPZ_LOG_INFO,
        /// <summary>Something went wrong and was handled.</summary>
        Warning = NativeMethods.DEPZ_LOG_WARNING,
        /// <summary>Something failed.</summary>
        Error = NativeMethods.DEPZ_LOG_ERROR,
    }

    /// <summary>One context's log handler, as the library sees it: depz_config_t.log is a static
    /// trampoline and log_user this sink's id, never a pointer into managed memory. The
    /// library may log on its own threads as long as the native context lives (what uses it
    /// keeps it), also after the managed handle is gone: a record whose sink is gone is
    /// dropped, never a call through a freed handle.</summary>
    internal sealed class LogSink : IDisposable
    {
        private static readonly ConcurrentDictionary<long, Action<LogLevel, string, string>> Live =
            new ConcurrentDictionary<long, Action<LogLevel, string, string>>();
        private static long _next;
        // the sink lives as long as the context handle it was made for
        private static readonly ConditionalWeakTable<depz_context_handle, LogSink> OfContext =
            new ConditionalWeakTable<depz_context_handle, LogSink>();

        internal readonly long Id;

        internal LogSink(Action<LogLevel, string, string> handler)
        {
            Id = Interlocked.Increment(ref _next);
            Live[Id] = handler;
        }

        internal void Attach(depz_context_handle ctx) => OfContext.Add(ctx, this);

        public void Dispose()
        {
            Live.TryRemove(Id, out _);
            GC.SuppressFinalize(this);
        }

        ~LogSink() { Live.TryRemove(Id, out _); }

        private static unsafe void Deliver(void* user, int level, byte* logger, byte* msg)
        {
            try
            {
                if (!Live.TryGetValue((long)user, out var handler)) return;
                // the strings are valid only during the call: read now
                handler((LogLevel)level, Utf8.Read(logger), Utf8.Read(msg));
            }
            catch
            {
                // nothing is thrown into the library
            }
        }

#if NET5_0_OR_GREATER
        [UnmanagedCallersOnly(CallConvs = new[] { typeof(CallConvCdecl) })]
        private static unsafe void OnLog(void* user, int level, byte* logger, byte* msg) => Deliver(user, level, logger, msg);

        internal static readonly unsafe IntPtr Trampoline =
            (IntPtr)(delegate* unmanaged[Cdecl]<void*, int, byte*, byte*, void>)&OnLog;
#else
        private static readonly unsafe NativeMethods.depz_log_fn Fn = OnLog;
        internal static readonly IntPtr Trampoline = Marshal.GetFunctionPointerForDelegate(Fn);

        [MonoPInvokeCallback(typeof(NativeMethods.depz_log_fn))]
        private static unsafe void OnLog(void* user, int level, byte* logger, byte* msg) => Deliver(user, level, logger, msg);
#endif
    }
}
