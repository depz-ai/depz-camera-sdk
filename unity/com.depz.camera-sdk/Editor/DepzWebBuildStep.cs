// SPDX-License-Identifier: Apache-2.0
// Puts the DEPZ web SDK beside a web build's page: DepzCameraSdk/, from the package's Web~/, which Unity does not import.
// Plugins/WebGL/DepzWeb.jslib loads it from there when a script first uses DepzPlayer.
using System.IO;
using UnityEditor;
using UnityEditor.Build;
using UnityEditor.Build.Reporting;

namespace Depz.Camera.Sdk.Unity.Editor
{
    /// <summary>Copies the web SDK's files into a web build.</summary>
    public sealed class DepzWebBuildStep : IPostprocessBuildWithReport
    {
        /// <summary>The folder beside the build's index.html.</summary>
        public const string Folder = "DepzCameraSdk";

        /// <inheritdoc/>
        public int callbackOrder => 0;

        /// <inheritdoc/>
        public void OnPostprocessBuild(BuildReport report)
        {
            if (report.summary.platform != BuildTarget.WebGL) return;
            var from = Path.GetFullPath(Path.Combine(DepzEnginesBuildStep.PackageRoot, "Web~"));
            if (!Directory.Exists(from)) throw new BuildFailedException("DEPZ camera SDK: this package has no web part (Web~)");
            var to = Path.Combine(report.summary.outputPath, Folder);
            if (Directory.Exists(to)) Directory.Delete(to, true);   // an older version's files have other names
            DepzEnginesBuildStep.CopyTree(from, to);
        }
    }
}
