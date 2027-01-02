// SPDX-License-Identifier: Apache-2.0
using System;
using UnityEngine;

namespace Depz.Camera.Sdk.Slam.Unity
{
    /// <summary>SLAM's poses and points in Unity's axes. SLAM's world is right-handed, x right, y down, z forward;
    /// Unity's y goes up. Both are in metres.</summary>
    public static class DepzSlamPose
    {
        /// <summary>A pose of <see cref="SlamStatus.CameraFromWorld"/> or <see cref="SlamPath.Pose"/>: where the
        /// camera is in the world and how it is turned, for a Transform.</summary>
        public static Pose ToUnity(ReadOnlySpan<double> cameraFromWorld)
        {
            if (cameraFromWorld.Length != 16) throw new ArgumentException("a pose has 16 numbers", nameof(cameraFromWorld));
            var m = cameraFromWorld;
            // the camera's place is -R^T t, its axes in the world are R's rows; y is turned over in both
            var at = new Vector3((float)-(m[0] * m[3] + m[4] * m[7] + m[8] * m[11]),
                                 (float)(m[1] * m[3] + m[5] * m[7] + m[9] * m[11]),
                                 (float)-(m[2] * m[3] + m[6] * m[7] + m[10] * m[11]));
            var forward = new Vector3((float)m[8], (float)-m[9], (float)m[10]);
            var up = new Vector3((float)-m[4], (float)m[5], (float)-m[6]);
            return new Pose(at, Quaternion.LookRotation(forward, up));
        }

        /// <summary>A point of <see cref="SlamSession.MapPoints"/>.</summary>
        public static Vector3 ToUnity(System.Numerics.Vector3 point) => new Vector3(point.X, -point.Y, point.Z);
    }
}
