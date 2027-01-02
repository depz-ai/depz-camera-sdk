// SPDX-License-Identifier: Apache-2.0
using System;
using System.Threading;
using UnityEngine;

namespace Depz.Camera.Sdk.Unity
{
    /// <summary>Progress events of the SDK on Unity's main thread, where scripts may touch the scene.</summary>
    public static class DepzUnityProgress
    {
        private static SynchronizationContext _main;

        /// <summary>A progress function for DownloadModel, BuildInference, PrepareModel, InstallEngines, Pipeline.Start or
        /// DepzSdk.SetProgress. Make the call on another thread (it blocks): show then runs on the main thread, in
        /// the player loop, in order; the call does not wait for it, so an event may still arrive after the call has returned.
        /// cancel ends the call (DepzException, ErrorCode.Aborted), within a second in a download.</summary>
        public static ProgressCallback OnMainThread(Action<ProgressEvent> show, CancellationToken cancel = default) =>
            DepzProgress.On(_main ?? throw new InvalidOperationException("Unity's main thread is not known yet: call this after the scripts are loaded"),
                show, cancel);

        /// <summary>Runs what on the main thread, in the player loop.</summary>
        internal static void Post(Action what) => _main.Post(_ => what(), null);

        // again at every start of play mode: the Editor may keep the scripts loaded between two
#if UNITY_EDITOR
        [UnityEditor.InitializeOnLoadMethod]
#endif
        [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.SubsystemRegistration)]
        private static void TakeMainThread() => _main = SynchronizationContext.Current ?? _main;
    }
}
