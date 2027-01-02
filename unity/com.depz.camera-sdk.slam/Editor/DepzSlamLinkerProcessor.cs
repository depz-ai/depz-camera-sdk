// SPDX-License-Identifier: Apache-2.0
// Keeps SLAM's two assemblies whole under managed code stripping, as DepzLinkerProcessor of com.depz.camera-sdk does
// for its own: Unity does not read a link.xml inside a package.
using System.IO;
using UnityEditor.Build;
using UnityEditor.Build.Reporting;
using UnityEditor.UnityLinker;

namespace Depz.Camera.Sdk.Slam.Unity.Editor
{
    /// <summary>Preserves Depz.Camera.Sdk.Slam and Depz.Camera.Sdk.Slam.Unity from the managed linker.</summary>
    public sealed class DepzSlamLinkerProcessor : IUnityLinkerProcessor
    {
        /// <summary>What the linker is given.</summary>
        public const string LinkXml =
            "<linker>\n" +
            "  <assembly fullname=\"Depz.Camera.Sdk.Slam\" preserve=\"all\"/>\n" +
            "  <assembly fullname=\"Depz.Camera.Sdk.Slam.Unity\" preserve=\"all\"/>\n" +
            "</linker>\n";

        /// <inheritdoc/>
        public int callbackOrder => 0;

        /// <inheritdoc/>
        public string GenerateAdditionalLinkXmlFile(BuildReport report, UnityLinkerBuildPipelineData data)
        {
            var path = Path.Combine(data.inputDirectory, "depz-camera-sdk-slam-link.xml");
            File.WriteAllText(path, LinkXml);
            return path;
        }

        /// <summary>Nothing to do (older Unity versions have it in the interface).</summary>
        public void OnBeforeRun(BuildReport report, UnityLinkerBuildPipelineData data) { }

        /// <summary>Nothing to do.</summary>
        public void OnAfterRun(BuildReport report, UnityLinkerBuildPipelineData data) { }
    }
}
