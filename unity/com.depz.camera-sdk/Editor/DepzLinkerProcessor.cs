// SPDX-License-Identifier: Apache-2.0
// Keeps the binding whole under managed code stripping (IL2CPP, and Mono with stripping on).
//
// The native code reaches the binding's callbacks only through function pointers, which the
// linker cannot see; Unity does not read a link.xml inside a package, so this step hands the
// linker one (Depz.Camera.Sdk and the package's own assembly, preserve="all").
using System.IO;
using UnityEditor.Build;
using UnityEditor.Build.Reporting;
using UnityEditor.UnityLinker;

namespace Depz.Camera.Sdk.Unity.Editor
{
    /// <summary>Preserves Depz.Camera.Sdk and Depz.Camera.Sdk.Unity from the managed linker.</summary>
    public sealed class DepzLinkerProcessor : IUnityLinkerProcessor
    {
        /// <summary>What the linker is given.</summary>
        public const string LinkXml =
            "<linker>\n" +
            "  <assembly fullname=\"Depz.Camera.Sdk\" preserve=\"all\"/>\n" +
            "  <assembly fullname=\"Depz.Camera.Sdk.Unity\" preserve=\"all\"/>\n" +
            "</linker>\n";

        /// <inheritdoc/>
        public int callbackOrder => 0;

        /// <inheritdoc/>
        public string GenerateAdditionalLinkXmlFile(BuildReport report, UnityLinkerBuildPipelineData data)
        {
            var path = Path.Combine(data.inputDirectory, "depz-camera-sdk-link.xml");
            File.WriteAllText(path, LinkXml);
            return path;
        }

        // Older Unity versions have these in the interface too (obsolete there, gone in Unity 6):
        // plain methods satisfy the one and are harmless to the other.
        /// <summary>Nothing to do.</summary>
        public void OnBeforeRun(BuildReport report, UnityLinkerBuildPipelineData data) { }

        /// <summary>Nothing to do.</summary>
        public void OnAfterRun(BuildReport report, UnityLinkerBuildPipelineData data) { }
    }
}
