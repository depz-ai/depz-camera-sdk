// SPDX-License-Identifier: Apache-2.0
using System;
using System.Runtime.InteropServices;
using System.Threading;
using AOT;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>What a start or an install is at (contracts/sdk/progress.json: the words and the rules). A number without
    /// a name here is a later library's (Enum.IsDefined is false); so for ProgressState and ProgressDetail.</summary>
    public enum ProgressStep
    {
        /// <summary>Pipeline.Start opens the source; Name: the camera's serial.</summary>
        Camera = 0,
        /// <summary>A model's files; Name: the file.</summary>
        Download = 1,
        /// <summary>The model on its engine; Name: the engine's slug.</summary>
        Prepare = 2,
        /// <summary>Waiting for a pipeline's first picture.</summary>
        Picture = 3,
        /// <summary>An engine pack's files; Name: the component.</summary>
        Engines = 4,
    }

    /// <summary>Where a step is.</summary>
    public enum ProgressState
    {
        /// <summary>It begins.</summary>
        Begin = 0,
        /// <summary>It goes on: told at least once a second.</summary>
        Going = 1,
        /// <summary>It did what it is for.</summary>
        End = 2,
        /// <summary>It did not: the call says why, or goes on with another engine.</summary>
        Stopped = 3,
    }

    /// <summary>What a step is doing when that is not its plain work.</summary>
    public enum ProgressDetail
    {
        /// <summary>Its plain work.</summary>
        None = 0,
        /// <summary>Another program downloads or installs the same.</summary>
        WaitingForOther = 1,
        /// <summary>The size and the hash of what is there.</summary>
        Checking = 2,
        /// <summary>An archive is unpacked.</summary>
        Unpacking = 3,
        /// <summary>TensorRT makes the model's plan: minutes, once per model, size and GPU.</summary>
        Building = 4,
        /// <summary>The engine's first run.</summary>
        Warmup = 5,
        /// <summary>One eye of the camera sent no picture: its stream is started again.</summary>
        StartingAgain = 6,
    }

    /// <summary>One event of what takes time (depz_progress_event_t). A number that is not known is null; none is a
    /// guess: SecondsLeft is what is left of the bytes at the speed of the last seconds.</summary>
    public sealed record ProgressEvent
    {
        /// <summary>What the call is at.</summary>
        public ProgressStep Step { get; init; }
        /// <summary>Where that is.</summary>
        public ProgressState State { get; init; }
        /// <summary>What it is doing.</summary>
        public ProgressDetail Detail { get; init; }
        /// <summary>The file, the engine, the component or the camera's serial; "" when there is none.</summary>
        public string Name { get; init; } = "";
        /// <summary>Which of <see cref="Items"/> files, from 1.</summary>
        public int Item { get; init; } = 1;
        /// <summary>How many files.</summary>
        public int Items { get; init; } = 1;
        /// <summary>Bytes of this file so far.</summary>
        public long? Done { get; init; }
        /// <summary>Bytes of this file.</summary>
        public long? Total { get; init; }
        /// <summary>Over the last 5 seconds.</summary>
        public double? BytesPerS { get; init; }
        /// <summary>Only while bytes arrive.</summary>
        public double? SecondsLeft { get; init; }
        /// <summary>How long no byte has come, while some are awaited.</summary>
        public double? QuietS { get; init; }
        /// <summary>Since the step began.</summary>
        public double ElapsedS { get; init; }
        /// <summary>How long the same preparation took on this machine before.</summary>
        public double? EarlierS { get; init; }
        /// <summary><see cref="EarlierS"/> is another model's on this engine.</summary>
        public bool EarlierOtherModel { get; init; }

        internal static unsafe ProgressEvent Of(depz_progress_event_t* e)
        {
            static double? Known(double v) => v < 0 ? (double?)null : v;
            return new ProgressEvent
            {
                Step = (ProgressStep)e->step,
                State = (ProgressState)e->state,
                Detail = (ProgressDetail)e->detail,
                Name = Utf8.Read(e->name),
                Item = e->item,
                Items = e->items,
                Done = e->done < 0 ? (long?)null : e->done,
                Total = e->total < 0 ? (long?)null : e->total,
                BytesPerS = Known(e->bytes_per_s),
                SecondsLeft = Known(e->seconds_left),
                QuietS = Known(e->quiet_s),
                ElapsedS = e->elapsed_s,
                EarlierS = Known(e->earlier_s),
                EarlierOtherModel = e->earlier_other_model != 0,
            };
        }
    }

    /// <summary>Progress of a blocking call, on its thread: return false to cancel it (ErrorCode.Aborted). An exception
    /// cancels too, and the call throws it; at a step's last event (ProgressState.End, Stopped) there is nothing to cancel:
    /// it is told to Settings.Log alone, and the call keeps its result.</summary>
    public delegate bool ProgressCallback(ProgressEvent e);

    /// <summary>How the SDK's own progress line is shown (Settings.Progress, DEPZ_PROGRESS).</summary>
    public enum ProgressMode
    {
        /// <summary>One line of a terminal; nothing where there is none.</summary>
        Auto = 0,
        /// <summary>Nothing.</summary>
        Off = 1,
        /// <summary>Lines of their own, one every 10 seconds.</summary>
        Plain = 2,
        /// <summary>One JSON document a line.</summary>
        Json = 3,
    }

    /// <summary>Progress for a program with a window.</summary>
    public static class DepzProgress
    {
        /// <summary>A progress function that hands every event to the thread of context (a window's, Unity's main
        /// thread: SynchronizationContext.Current there), in order, without waiting for it; cancel ends the call
        /// (ErrorCode.Aborted). The SDK's calls block: make them on another thread (Task.Run), or show runs inside the
        /// call and the window cannot draw. An event may still arrive after the call has returned. In Unity:
        /// Depz.Camera.Sdk.Unity.DepzUnityProgress.OnMainThread.</summary>
        public static ProgressCallback On(SynchronizationContext context, Action<ProgressEvent> show, CancellationToken cancel = default)
        {
            if (context == null) throw new ArgumentNullException(nameof(context));
            if (show == null) throw new ArgumentNullException(nameof(show));
            return e =>
            {
                if (ReferenceEquals(SynchronizationContext.Current, context)) show(e);
                else context.Post(_ => show(e), null);
                return !cancel.IsCancellationRequested;
            };
        }
    }

    /// <summary>Runs a blocking call with a progress callback (a GCHandle of the delegate for
    /// the call's duration; the native function pointer is a static one), and the program's own function
    /// (DepzSdk.SetProgress) for the calls without one.</summary>
    internal static unsafe class Progress
    {
        internal delegate int Call(IntPtr fn, void* user);

        private static readonly NativeMethods.depz_progress_event_fn Fn = OnProgress;
        private static readonly IntPtr FnPtr = Marshal.GetFunctionPointerForDelegate(Fn);
        private static readonly NativeMethods.depz_progress_event_fn ProgramFn = OnProgram;
        private static readonly IntPtr ProgramPtr = Marshal.GetFunctionPointerForDelegate(ProgramFn);

        /// <summary>The program's function; null: the platform's default.</summary>
        internal static volatile ProgressCallback? Program;

        /// <summary>What the program's function threw in the call this thread is in.</summary>
        [ThreadStatic] private static Exception? _thrown;

        /// <summary>progress null: the context's function is told.</summary>
        public static void Run(ProgressCallback? progress, Call call)
        {
            if (progress == null)
            {
                Status.Check(Told(call(IntPtr.Zero, null)));
                return;
            }
            var box = new Box(progress);
            var user = UserPtr.Alloc(box);
            try
            {
                Status.Check(Ended(call(FnPtr, user), box.Error));
            }
            finally { UserPtr.Free(user); }
        }

        /// <summary>Run for an engine install, which has no context: without progress it is given what a context
        /// has.</summary>
        public static void RunInstall(ProgressCallback? progress, Call call)
        {
            if (progress != null) { Run(progress, call); return; }
            depz_context_handle? ctx = null;
            try { ctx = DepzSdk.Context(); }
            catch (DepzException) { }   // settings that cannot be read do not stop an install
            var (fn, user) = ctx != null ? Listener(ctx, DepzSdk.CurrentSettings) : (Program != null ? ProgramPtr : IntPtr.Zero, IntPtr.Zero);
            Status.Check(Told(call(fn, (void*)user)));
            GC.KeepAlive(ctx);
        }

        /// <summary>The status of a call that may have told the program's function: what that threw is thrown
        /// here.</summary>
        public static int Told(int status)
        {
            var thrown = _thrown;
            _thrown = null;
            return Ended(status, thrown);
        }

        private static int Ended(int status, Exception? thrown)
        {
            if (thrown == null) return status;
            if (status == NativeMethods.DEPZ_E_ABORTED) throw thrown;
            LogLate(thrown);   // the call ended otherwise: its own result counts
            return status;
        }

        private static void LogLate(Exception e)
        {
            var s = DepzSdk.CurrentSettings;
            if (s.Log == null || s.LogLevel > LogLevel.Warning) return;
            try { s.Log(LogLevel.Warning, "depz_camera_sdk.progress", $"the progress function threw, the call goes on: {e}"); }
            catch { }   // as the library's own lines
        }

        /// <summary>At a step's last event the library takes no cancel, and the call may have its result.</summary>
        private static bool Last(depz_progress_event_t* e) =>
            e->state == NativeMethods.DEPZ_PROGRESS_END || e->state == NativeMethods.DEPZ_PROGRESS_STOPPED;

        /// <summary>Gives a context the function that is in force: the program's, else the platform's default.</summary>
        public static void Listen(depz_context_handle ctx, Settings s)
        {
            var (fn, user) = Listener(ctx, s);
            Status.Check(NativeMethods.depz_context_set_progress(ctx, fn, (void*)user));
        }

        private static (IntPtr Fn, IntPtr User) Listener(depz_context_handle ctx, Settings s) =>
            Program != null ? (ProgramPtr, IntPtr.Zero) : (Printer(s), ctx.DangerousGetHandle());

#if NET5_0_OR_GREATER
        private static IntPtr _printer;

        /// <summary>The library's own depz_progress_print: depz_context_set_progress knows it by its address, and
        /// takes nobody where nothing would be shown.</summary>
        private static IntPtr Printer(Settings s)
        {
            if (_printer != IntPtr.Zero) return _printer;
            var asm = typeof(NativeLoader).Assembly;
            var lib = NativeLoader.Resolve("depz", asm, null);
            if (lib == IntPtr.Zero && !NativeLibrary.TryLoad("depz", asm, null, out lib)) return IntPtr.Zero;
            return _printer = NativeLibrary.GetExport(lib, "depz_progress_print");
        }
#else
        private static readonly NativeMethods.depz_progress_event_fn PrintFn = OnPrint;
        private static readonly IntPtr PrintPtr = Marshal.GetFunctionPointerForDelegate(PrintFn);
        /// <summary>A game or its editor: a window, no line in the terminal it was started from.</summary>
        private static readonly bool InUnity = Type.GetType("UnityEngine.Application, UnityEngine.CoreModule", false) != null;

        // no way to the export's address here: through managed code, and only where something is shown
        private static IntPtr Printer(Settings s) =>
            s.Progress == ProgressMode.Off || (s.Progress == ProgressMode.Auto && (InUnity || Console.IsErrorRedirected))
                ? IntPtr.Zero : PrintPtr;

        [MonoPInvokeCallback(typeof(NativeMethods.depz_progress_event_fn))]
        private static int OnPrint(void* user, depz_progress_event_t* e) => NativeMethods.depz_progress_print(user, e);
#endif

        private sealed class Box
        {
            public readonly ProgressCallback Callback;
            public Exception? Error;
            public Box(ProgressCallback cb) { Callback = cb; }
        }

        [MonoPInvokeCallback(typeof(NativeMethods.depz_progress_event_fn))]
        private static int OnProgress(void* user, depz_progress_event_t* e)
        {
            var box = UserPtr.Get<Box>(user);
            try { return box.Callback(ProgressEvent.Of(e)) ? 0 : 1; }
            catch (Exception ex)
            {
                if (Last(e)) { LogLate(ex); return 0; }
                box.Error = ex;   // rethrown by Run on the caller's thread
                return 1;
            }
        }

        [MonoPInvokeCallback(typeof(NativeMethods.depz_progress_event_fn))]
        private static int OnProgram(void* user, depz_progress_event_t* e)
        {
            try { return Program is { } f && !f(ProgressEvent.Of(e)) ? 1 : 0; }
            catch (Exception ex)
            {
                if (Last(e)) { LogLate(ex); return 0; }
                _thrown = ex;   // rethrown by Told: the events of a call come on its thread
                return 1;
            }
        }
    }
}
