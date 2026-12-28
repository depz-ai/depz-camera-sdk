// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>The log records (Settings.Log, contracts/sdk/log_events.json): the contract's
    /// replay scenario as the native ctest abi.recording runs it, level filtering, silence
    /// without a handler, and a handler that throws.</summary>
    public class LoggingTests : IDisposable
    {
        static readonly Settings NoStore = new Settings { CorrectionStore = false, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false };

        public void Dispose() => DepzSdk.Configure(NoStore);

        static readonly JsonDocument Contract =
            JsonDocument.Parse(File.ReadAllText(Repo.Contracts("sdk", "log_events.json")));

        static HashSet<(string, int)> ScenarioRecords(string name) =>
            Contract.RootElement.GetProperty("scenarios").EnumerateArray()
                .Single(s => s.GetProperty("name").GetString() == name)
                .GetProperty("records").EnumerateArray()
                .Select(r => (r[0].GetString()!, r[1].GetInt32())).ToHashSet();

        static HashSet<string> ContractLoggers() =>
            Contract.RootElement.GetProperty("events").EnumerateArray()
                .Select(e => e.GetProperty("logger").GetString()!).ToHashSet();

        /// <summary>The contract's replay scenario: tiny_stereo.mkv in every-frame mode,
        /// unpaced; a pipeline with no stages; start, three frames, stop.</summary>
        static void RunReplayScenario(Settings settings)
        {
            DepzSdk.Configure(settings);
            var clip = Repo.Contracts("recording", "tiny_stereo.mkv");
            using var pipeline = new Pipeline(new MkvSource(clip, ReplayMode.EveryFrame, pacePlayback: false),
                Array.Empty<Stage>(), new PipelineConfig { Streams = Streams.Raw, MaxOutputQueue = 1, OutputDropPolicy = DropPolicy.Block });
            pipeline.Start();
            var n = 0;
            foreach (var p in pipeline.Frames())
            {
                p.Dispose();
                if (++n == 3) break;
            }
            Assert.Equal(3, n);
            pipeline.Stop();
        }

        static (Settings, ConcurrentQueue<(LogLevel Level, string Logger, string Message)>) Collecting(LogLevel level)
        {
            var got = new ConcurrentQueue<(LogLevel, string, string)>();
            return (NoStore with { LogLevel = level, Log = (l, logger, msg) => got.Enqueue((l, logger, msg)) }, got);
        }

        [Fact]
        public void The_replay_scenario_gives_the_contracts_records()
        {
            var (settings, got) = Collecting(LogLevel.Debug);
            RunReplayScenario(settings);
            var records = got.ToArray();
            var want = ScenarioRecords("replay");
            var seen = records.Where(r => r.Level >= LogLevel.Info).Select(r => (r.Logger, (int)r.Level)).ToHashSet();
            Assert.True(want.SetEquals(seen), $"want {string.Join(", ", want)}; got {string.Join(", ", seen)}");
            var loggers = ContractLoggers();
            Assert.All(records, r => Assert.Contains(r.Logger, loggers));
            Assert.All(records, r => Assert.False(string.IsNullOrWhiteSpace(r.Message)));
        }

        [Fact]
        public void LogLevel_filters_the_records()
        {
            var (settings, got) = Collecting(LogLevel.Warning);
            RunReplayScenario(settings);
            // the scenario logs at info only: nothing reaches a handler at warning
            Assert.True(ScenarioRecords("replay").All(r => r.Item2 < (int)LogLevel.Warning));
            Assert.Empty(got);
        }

        [Fact]
        public void Without_a_handler_the_sdk_is_silent_and_an_earlier_handler_hears_nothing()
        {
            var (loud, got) = Collecting(LogLevel.Debug);
            RunReplayScenario(loud);
            Assert.NotEmpty(got);
            var before = got.Count;
            RunReplayScenario(NoStore with { LogLevel = LogLevel.Debug, Log = null });
            Assert.Equal(before, got.Count);
        }

        [Fact]
        public void A_handler_that_throws_breaks_nothing()
        {
            var calls = 0;
            RunReplayScenario(NoStore with
            {
                LogLevel = LogLevel.Debug,
                Log = (l, logger, msg) => { System.Threading.Interlocked.Increment(ref calls); throw new InvalidOperationException("a broken handler"); },
            });
            Assert.True(calls > 0);
            // and the SDK goes on logging to the next handler
            var (settings, got) = Collecting(LogLevel.Info);
            RunReplayScenario(settings);
            Assert.NotEmpty(got);
        }
    }
}
