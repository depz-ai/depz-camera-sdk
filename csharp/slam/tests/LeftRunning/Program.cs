// SPDX-License-Identifier: Apache-2.0
// Ends with a source open and a SLAM session running on it (SlamTests).
using System;
using System.Threading;
using Depz.Camera.Sdk;
using Depz.Camera.Sdk.Slam;

var source = new MkvSource(args[0], ReplayMode.Realtime, loop: true);
source.Open();
var slam = new SlamSession(source);
while (slam.Status().FramesTaken < 2) Thread.Sleep(10);
Console.WriteLine("end");
