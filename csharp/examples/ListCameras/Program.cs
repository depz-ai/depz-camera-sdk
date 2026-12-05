// SPDX-License-Identifier: Apache-2.0
// Lists the attached DEPZ cameras: each one's serial, name, state and, when it is usable,
// its family and capture modes.
using System;
using Depz.Camera.Sdk;

Console.WriteLine($"DEPZ SDK {DepzSdk.Version}");
var cameras = DepzSdk.ScanCameras();
if (cameras.Count == 0) Console.WriteLine("no DEPZ camera attached");
foreach (var c in cameras)
{
    Console.WriteLine($"{c.Serial} {c.Name}: {c.State}{(c.Code is { } code ? $" ({code.Value()}: {c.Message})" : "")}");
    if (c.Camera is { } cam)
        using (cam)
            foreach (var m in cam.Modes)
                Console.WriteLine($"  {m.Slug}{(m.IsDefault ? " (default)" : "")}");
}
Console.WriteLine($"cameras: {cameras.Count}");
return 0;
