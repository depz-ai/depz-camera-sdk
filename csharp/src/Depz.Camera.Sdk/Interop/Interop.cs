// SPDX-License-Identifier: Apache-2.0
// The plumbing between the idiomatic layer and NativeMethods (generated): UTF-8 strings,
// status checks, the text-buffer rule, the callbacks' exception mapping and GC handles.
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
using Depz.Camera.Sdk.Native;

namespace AOT
{
    /// <summary>Marks a static method that native code calls through a function pointer.
    /// IL2CPP (Unity) recognises it by its name, <c>AOT.MonoPInvokeCallbackAttribute</c>,
    /// and generates the reverse P/Invoke stub for it ahead of time.</summary>
    [AttributeUsage(AttributeTargets.Method)]
    internal sealed class MonoPInvokeCallbackAttribute : Attribute
    {
        public MonoPInvokeCallbackAttribute(Type delegateType) { DelegateType = delegateType; }
        public Type DelegateType { get; }
    }
}

namespace Depz.Camera.Sdk.Interop
{
    internal static unsafe class Utf8
    {
        /// <summary>A NUL-terminated UTF-8 copy of s (null for null).</summary>
        public static byte[]? Bytes(string? s)
        {
            if (s == null) return null;
            var n = Encoding.UTF8.GetByteCount(s);
            var b = new byte[n + 1];
            Encoding.UTF8.GetBytes(s, 0, s.Length, b, 0);
            return b;
        }

        public static string Read(byte* p)
        {
            if (p == null) return "";
            var n = 0;
            while (p[n] != 0) n++;
            return Encoding.UTF8.GetString(p, n);
        }

        /// <summary>A fixed char array of a struct (NUL-terminated within cap).</summary>
        public static string Read(byte* p, int cap)
        {
            var n = 0;
            while (n < cap && p[n] != 0) n++;
            return Encoding.UTF8.GetString(p, n);
        }

        /// <summary>Writes s whole into a fixed char array of cap bytes (with the NUL); a
        /// longer s is <see cref="ErrorCode.InvalidData"/> naming the field, never cut (the
        /// C ABI's rule: a cut serial or name would name something else).</summary>
        public static void Write(string s, byte* dst, int cap, string field)
        {
            var bytes = Encoding.UTF8.GetBytes(s);
            if (bytes.Length >= cap)
                throw new Depz.Camera.Sdk.DepzException(Depz.Camera.Sdk.ErrorCode.InvalidData, field + " does not fit its field",
                    new Dictionary<string, object?> { ["field"] = field, ["size"] = (long)cap, ["value_size"] = (long)(bytes.Length + 1) });
            for (var i = 0; i < bytes.Length; i++) dst[i] = bytes[i];
            dst[bytes.Length] = 0;
        }

        /// <summary>The buffer rule of the C ABI (buf, cap, needed): a callback writes text.</summary>
        public static int WriteBuffer(string s, byte* buf, nuint cap, nuint* needed)
        {
            var bytes = Encoding.UTF8.GetBytes(s);
            if (needed != null) *needed = (nuint)(bytes.Length + 1);
            if (buf == null || cap < (nuint)(bytes.Length + 1)) return NativeMethods.DEPZ_E_INVALID_ARGUMENT;
            for (var i = 0; i < bytes.Length; i++) buf[i] = bytes[i];
            buf[bytes.Length] = 0;
            return NativeMethods.DEPZ_OK;
        }
    }

    internal unsafe delegate int TextCall(byte* buf, nuint cap, nuint* needed);

    internal static unsafe class Status
    {
        /// <summary>Throws the DepzException of a failed call (its code, message and details
        /// as depz_last_error gives them on this thread).</summary>
        public static void Check(int status)
        {
            if (status != NativeMethods.DEPZ_OK) throw Failure(status);
        }

        public static DepzException Failure(int status)
        {
            depz_error_t e;
            e.struct_size = (uint)sizeof(depz_error_t);
            var message = "";
            if (NativeMethods.depz_last_error(&e) == NativeMethods.DEPZ_OK && e.code == status)
                message = LastMessage() ?? Utf8.Read(e.message, 256);  // whole, else the cut one
            var details = LastDetails();
            if (!ErrorCodeExtensions.IsKnown(status))
            {
                details["status"] = (long)status;
                return new DepzException(ErrorCode.Internal, message, details);
            }
            return new DepzException((ErrorCode)status, DepzInference.NameInstallCall(message, details), details);
        }

        /// <summary>The last error's message whole (depz_last_error_message; depz_error_t's is cut
        /// to 255 bytes); null when the library does not give it.</summary>
        static string? LastMessage()
        {
            nuint needed = 0;
            NativeMethods.depz_last_error_message(null, 0, &needed);
            if (needed == 0) return null;
            var buf = new byte[(int)needed];
            fixed (byte* p = buf)
            {
                if (NativeMethods.depz_last_error_message(p, needed, &needed) != NativeMethods.DEPZ_OK) return null;
                return Utf8.Read(p);
            }
        }

        static Dictionary<string, object?> LastDetails()
        {
            nuint needed = 0;
            NativeMethods.depz_last_error_details(null, 0, &needed);
            if (needed == 0) return new Dictionary<string, object?>();
            var buf = new byte[(int)needed];
            fixed (byte* p = buf)
            {
                if (NativeMethods.depz_last_error_details(p, needed, &needed) != NativeMethods.DEPZ_OK)
                    return new Dictionary<string, object?>();
                return Json.ParseDetails(Utf8.Read(p));
            }
        }

        /// <summary>A text result by the buffer rule: asks for the size, then reads.</summary>
        public static string Text(TextCall call)
        {
            nuint needed = 0;
            var st = call(null, 0, &needed);
            if (st != NativeMethods.DEPZ_OK && st != NativeMethods.DEPZ_E_INVALID_ARGUMENT) Check(st);
            if (needed == 0) Check(st);
            for (var attempt = 0; attempt < 4; attempt++)
            {
                var buf = new byte[(int)needed];
                fixed (byte* p = buf)
                {
                    var cap = needed;
                    st = call(p, cap, &needed);
                    if (st == NativeMethods.DEPZ_OK) return Utf8.Read(p);
                    if (st != NativeMethods.DEPZ_E_INVALID_ARGUMENT || needed <= cap) Check(st);
                }
            }
            throw new DepzException(ErrorCode.Internal, "text result keeps growing");
        }

        /// <summary>The count a callback without a status gives: the library reads the thread's error
        /// after it, so one that a call of the SDK left and the program dealt with itself is cleared.</summary>
        public static unsafe nuint Counted(int n)
        {
            NativeMethods.depz_error_set(NativeMethods.DEPZ_OK, null, null);
            return (nuint)n;
        }

        /// <summary>How a callback reports an exception to the library: depz_error_set with
        /// the exception's code, message and details; the status it returns.</summary>
        public static int FromException(Exception ex)
        {
            ErrorCode code;
            string message;
            string details;
            if (ex is DepzException d)
            {
                code = d.Code;
                message = d.Message;
                details = Json.Write(d.Details);
            }
            else
            {
                code = DepzException.BoundaryCodeOf(ex);
                message = ex.GetType().Name + ": " + ex.Message;
                details = Json.Write(new Dictionary<string, object?> { ["exception"] = ex.GetType().FullName });
            }
            Keep((int)code, message, ex);
            var m = Utf8.Bytes(message);
            var j = Utf8.Bytes(details);
            fixed (byte* pm = m)
            fixed (byte* pj = j)
                NativeMethods.depz_error_set((int)code, pm, pj);
            return (int)code;
        }

        // The exceptions the program's own callbacks raised, by the (code, message) the library was
        // told (the Python client's _extensions.raised): ErrorInfo.Detail is the one a pipeline's
        // last_error names. The newest few only.
        private static readonly object RaisedLock = new object();
        private static readonly LinkedList<(int Code, string Message, Exception Ex)> Raised =
            new LinkedList<(int, string, Exception)>();

        private static void Keep(int code, string message, Exception ex)
        {
            lock (RaisedLock)
            {
                Raised.AddFirst((code, message, ex));
                while (Raised.Count > 64) Raised.RemoveLast();
            }
        }

        /// <summary>The exception a program's callback raised that the library reported as (code,
        /// message): its message as given, or with the library's "Type: " in front; null when no
        /// callback of this process raised it. A message depz_error_t cut (its field takes 255 bytes) is
        /// compared as far as it goes.</summary>
        public static Exception? RaisedFor(int code, string message)
        {
            // cut at a whole character: up to 3 bytes short of the 255
            var cut = System.Text.Encoding.UTF8.GetByteCount(message) >= 252;
            var type = message.IndexOf(": ", StringComparison.Ordinal);
            lock (RaisedLock)
            {
                foreach (var r in Raised)
                {
                    if (r.Code != code) continue;
                    if (r.Message == message || message.EndsWith(": " + r.Message, StringComparison.Ordinal)) return r.Ex;
                    if (cut && (r.Message.StartsWith(message, StringComparison.Ordinal)
                                || type >= 0 && r.Message.StartsWith(message.Substring(type + 2), StringComparison.Ordinal)))
                        return r.Ex;
                }
            }
            return null;
        }

        public static int Timeout(TimeSpan? timeout)
        {
            if (timeout == null) return -1;
            var ms = timeout.Value.TotalMilliseconds;
            if (double.IsNaN(ms) || ms < 0)
                throw new ArgumentOutOfRangeException(nameof(timeout), "timeout must be >= 0 or null");
            return ms >= int.MaxValue ? int.MaxValue : (int)Math.Ceiling(ms);
        }
    }

    /// <summary>The user pointer of a callback: a GCHandle of the managed object. The
    /// object stays reachable until the library calls the release callback.</summary>
    internal static unsafe class UserPtr
    {
        public static void* Alloc(object o) => (void*)GCHandle.ToIntPtr(GCHandle.Alloc(o));

        public static T Get<T>(void* user) where T : class => (T)GCHandle.FromIntPtr((IntPtr)user).Target!;

        public static void Free(void* user)
        {
            if (user != null) GCHandle.FromIntPtr((IntPtr)user).Free();
        }
    }

    /// <summary>A SafeHandle's pointer for the duration of a using block (AddRef / Release).</summary>
    internal readonly struct HandleUse : IDisposable
    {
        private readonly SafeHandle _h;
        public readonly IntPtr Pointer;

        public HandleUse(SafeHandle h)
        {
            if (h.IsClosed || h.IsInvalid) throw new ObjectDisposedException(h.GetType().Name);
            var ok = false;
            h.DangerousAddRef(ref ok);
            _h = h;
            Pointer = h.DangerousGetHandle();
        }

        public void Dispose() => _h.DangerousRelease();
    }
}
