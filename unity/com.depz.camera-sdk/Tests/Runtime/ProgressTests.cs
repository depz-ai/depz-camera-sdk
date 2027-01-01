// SPDX-License-Identifier: Apache-2.0
// The progress events on Unity's main thread: a pipeline built and started on another thread tells a script what it
// does while the player loop runs, and a cancel ends it. No download (sgbm); a recording (ReplayTests says where).
using System;
using System.Collections;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;
using NUnit.Framework;
using UnityEngine;
using UnityEngine.TestTools;

namespace Depz.Camera.Sdk.Unity.Tests
{
    public sealed class ProgressTests
    {
        private static void StartOnce(ProgressCallback progress)
        {
            using (var inference = DepzInference.BuildInference("sgbm", "360x640", progress: progress))
            using (var pipeline = new Pipeline(new MkvSource(ReplayTests.Recording(), ReplayMode.EveryFrame, pacePlayback: false),
                       new Stage[] { new DepthStage(inference) }))
            {
                pipeline.Start(progress: progress);
                pipeline.Stop();
            }
        }

        [UnityTest]
        public IEnumerator EventsOfACallOnAnotherThreadArriveOnTheMainThread()
        {
            ReplayTests.Recording();
            var main = Thread.CurrentThread.ManagedThreadId;
            var events = new List<ProgressEvent>();
            var threads = new HashSet<int>();
            var names = new HashSet<string>();
            var o = new GameObject("progress");
            var progress = DepzUnityProgress.OnMainThread(e =>
            {
                threads.Add(Thread.CurrentThread.ManagedThreadId);
                names.Add(o.name);   // throws on any other thread
                events.Add(e);
            });
            var work = Task.Run(() => StartOnce(progress));
            while (!work.IsCompleted) yield return null;
            yield return null;   // the last events, posted just before the end
            yield return null;
            UnityEngine.Object.Destroy(o);
            Assert.That(work.Exception, Is.Null);
            Assert.That(events, Is.Not.Empty);
            Assert.That(events[0].State, Is.EqualTo(ProgressState.Begin));
            Assert.That(events[events.Count - 1].State, Is.EqualTo(ProgressState.End));
            Assert.That(threads, Is.EquivalentTo(new[] { main }));
            Assert.That(names, Is.EquivalentTo(new[] { "progress" }));
        }

        [UnityTest]
        public IEnumerator ACancelEndsTheCall()
        {
            ReplayTests.Recording();
            using (var cancel = new CancellationTokenSource())
            {
                cancel.Cancel();
                var progress = DepzUnityProgress.OnMainThread(_ => { }, cancel.Token);
                var work = Task.Run(() => StartOnce(progress));
                while (!work.IsCompleted) yield return null;
                Assert.That((work.Exception?.InnerException as DepzException)?.Code, Is.EqualTo(ErrorCode.Aborted));
            }
        }
    }
}
