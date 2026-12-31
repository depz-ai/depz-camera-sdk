// SPDX-License-Identifier: Apache-2.0
// Follows a camera, or runs a recording through SLAM, and saves the map.
//
//   Walk [recording.mkv | -] [save.map] [go-on-in.map]      "-" or nothing: the attached camera, until Enter
using System;
using System.Threading;
using System.Threading.Tasks;
using Depz.Camera.Sdk;
using Depz.Camera.Sdk.Slam;

static void Tell(SlamSession slam)
{
    var s = slam.Status();
    var m = s.CameraFromWorld;
    double At(int k) => -(m[k] * m[3] + m[4 + k] * m[7] + m[8 + k] * m[11]);   // the camera in the world
    Console.WriteLine(FormattableString.Invariant(
        $"{s.State,-9} x {At(0),7:F2}  y {At(1),7:F2}  z {At(2),7:F2} m   {s.PathCount} poses, {s.MapPointsCount} map points, {s.FramesSkipped} frames skipped"));
}

string? Argument(int k) => args.Length > k && args[k] != "-" ? args[k] : null;
try
{
    var recording = Argument(0);
    using FrameSource source = recording != null
        ? new MkvSource(recording, ReplayMode.EveryFrame)
        : new CameraSource(DepzSdk.FindCamera());
    using var slam = new SlamSession(source, mapPath: Argument(2));
    source.Open();
    if (recording != null)
    {
        while (source.Grab() is { } raw)
            using (raw) slam.Feed(raw);
    }
    else
    {
        var enter = Task.Run(Console.ReadLine);
        while (!enter.IsCompleted && slam.Status().State != SlamState.Failed)
        {
            Thread.Sleep(500);
            Tell(slam);
        }
    }
    slam.Stop();
    if (slam.Error is { } error) throw error;
    Tell(slam);
    if (Argument(1) is { } map) slam.SaveMap(map);
    return 0;
}
catch (DepzException e)
{
    Console.Error.WriteLine($"{e.Code.Value()}: {e.Message}");
    return 1;
}
