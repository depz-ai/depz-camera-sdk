// SPDX-License-Identifier: Apache-2.0
// Puts the engine plugins beside the player's depz_inference.
//
// libdepz_inference loads its engine plugins from depz-engines/ beside itself, and only from
// there. Unity copies a player's native plugins into one flat folder, so the package imports
// the engine plugins with every platform off and this step copies the platform's
// depz-engines/ folder, as it is, next to the depz_inference the build put in the player.
using System;
using System.IO;
using System.Linq;
using UnityEditor;
using UnityEditor.Build;
using UnityEditor.Build.Reporting;

namespace Depz.Camera.Sdk.Unity.Editor
{
    /// <summary>Copies the platform's depz-engines/ next to depz_inference in a standalone player.</summary>
    public sealed class DepzEnginesBuildStep : IPostprocessBuildWithReport
    {
        /// <summary>The package's root as Unity names it.</summary>
        public const string PackageRoot = "Packages/com.depz.camera-sdk";

        /// <inheritdoc/>
        public int callbackOrder => 0;

        /// <summary>The package folder of a target's plugins and the file name of its
        /// depz_inference; null for a target the package has no libraries for.</summary>
        public static (string Folder, string Inference)? PluginsOf(BuildTarget target)
        {
            switch (target)
            {
                case BuildTarget.StandaloneLinux64: return ("Plugins/Linux/x86_64", "libdepz_inference.so");
                case BuildTarget.StandaloneWindows64: return ("Plugins/Windows/x86_64", "depz_inference.dll");
                case BuildTarget.StandaloneOSX: return ("Plugins/macOS/arm64", "libdepz_inference.dylib");
                default: return null;
            }
        }

        /// <inheritdoc/>
        public void OnPostprocessBuild(BuildReport report)
        {
            var of = PluginsOf(report.summary.platform);
            if (of == null) return;
            var engines = Path.GetFullPath(Path.Combine(PackageRoot, of.Value.Folder, "depz-engines"));
            if (!Directory.Exists(engines)) return;   // a package without engine plugins for the target
            var output = report.summary.outputPath;
            // the .app on macOS, else the player's own <name>_Data: another player may lie beside it
            var data = Path.Combine(Path.GetDirectoryName(output), Path.GetFileNameWithoutExtension(output) + "_Data");
            var root = Directory.Exists(output) ? output : Directory.Exists(data) ? data : Path.GetDirectoryName(output);
            var found = Directory.GetFiles(root, of.Value.Inference, SearchOption.AllDirectories)
                .Where(p => !p.Replace('\\', '/').Contains("/depz-engines/")).ToArray();
            if (found.Length != 1)
                throw new BuildFailedException($"DEPZ camera SDK: {found.Length} copies of {of.Value.Inference} in {root}, " +
                                               "one expected (the engine plugins go beside it)");
            CopyTree(engines, Path.Combine(Path.GetDirectoryName(found[0]), "depz-engines"));
        }

        /// <summary>Copies a folder's files, not their .meta, keeping its sub-folders.</summary>
        public static void CopyTree(string from, string to)
        {
            Directory.CreateDirectory(to);
            foreach (var f in Directory.GetFiles(from))
                if (!f.EndsWith(".meta", StringComparison.Ordinal))
                    File.Copy(f, Path.Combine(to, Path.GetFileName(f)), true);
            foreach (var d in Directory.GetDirectories(from))
                CopyTree(d, Path.Combine(to, Path.GetFileName(d)));
        }
    }
}
