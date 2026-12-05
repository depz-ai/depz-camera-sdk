// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Text;
using Depz.Camera.Sdk.Interop;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>contracts/sdk/bindings/csharp_map.json maps the C# public surface name by name
    /// to the reference's (contracts/sdk/public_surface.json): every public C# type and member
    /// is in the map, every name the map gives exists on both sides, and a C#-only name says why
        /// (a C#-only type need not list its members; those it lists are checked).</summary>
    public class PublicSurfaceTests
    {
        static readonly string[] RecordMembers = { "Equals", "GetHashCode", "ToString", "PrintMembers", "<Clone>$", "Deconstruct", "EqualityContract" };

        static Dictionary<string, object?> Map() =>
            (Dictionary<string, object?>)Json.Parse(File.ReadAllText(Repo.Contracts("sdk", "bindings", "csharp_map.json")))!;

        static Dictionary<string, object?> Surface() =>
            (Dictionary<string, object?>)Json.Parse(File.ReadAllText(Repo.Contracts("sdk", "public_surface.json")))!;

        /// <summary>The public types of the binding and, per type, its public member names.</summary>
        internal static SortedDictionary<string, SortedSet<string>> CSharpSurface()
        {
            var result = new SortedDictionary<string, SortedSet<string>>(StringComparer.Ordinal);
            foreach (var t in typeof(DepzSdk).Assembly.GetExportedTypes())
            {
                var names = new SortedSet<string>(StringComparer.Ordinal);
                if (t.IsEnum)
                    foreach (var n in Enum.GetNames(t)) names.Add(n);
                else if (!typeof(Delegate).IsAssignableFrom(t))
                {
                    const BindingFlags flags = BindingFlags.Public | BindingFlags.Instance | BindingFlags.Static | BindingFlags.DeclaredOnly;
                    foreach (var m in t.GetMembers(flags))
                    {
                        if (m is ConstructorInfo || m is Type) continue;
                        if (m is MethodInfo mi && (mi.IsSpecialName || mi.GetCustomAttribute<CompilerGeneratedAttribute>() != null)) continue;
                        if (RecordMembers.Contains(m.Name)) continue;
                        if (m is MethodInfo vm && vm.GetBaseDefinition() != vm) continue;   // an override: the base declares it
                        if (m is PropertyInfo pi && (pi.GetMethod?.GetBaseDefinition() ?? pi.GetMethod) != pi.GetMethod) continue;
                        names.Add(m.Name);
                    }
                }
                result[t.Name] = names;
            }
            return result;
        }

        static string UpperSnake(string pascal)
        {
            var sb = new StringBuilder();
            for (var i = 0; i < pascal.Length; i++)
            {
                if (i > 0 && char.IsUpper(pascal[i]) && (char.IsLower(pascal[i - 1]) || char.IsDigit(pascal[i - 1]))) sb.Append('_');
                sb.Append(char.ToUpperInvariant(pascal[i]));
            }
            return sb.ToString();
        }

        [Fact]
        public void Every_public_CSharp_name_is_in_the_map_and_every_mapped_name_exists()
        {
            var map = (Dictionary<string, object?>)Map()["types"]!;
            var surface = Surface();
            var modules = (Dictionary<string, object?>)surface["modules"]!;
            var classes = (Dictionary<string, object?>)surface["classes"]!;
            var cs = CSharpSurface();
            // DEPZ_CSHARP_SURFACE_OUT: also write the C# surface there (for writing the map)
            var dump = Environment.GetEnvironmentVariable("DEPZ_CSHARP_SURFACE_OUT");
            if (!string.IsNullOrEmpty(dump))
                File.WriteAllText(dump, Json.Write(cs.ToDictionary(kv => kv.Key, kv => (object?)kv.Value.Cast<object?>().ToList())));
            var problems = new List<string>();

            foreach (var t in cs.Keys.Where(k => !map.ContainsKey(k))) problems.Add($"{t}: a public type not in the map");
            foreach (var t in map.Keys.Where(k => !cs.ContainsKey(k))) problems.Add($"{t}: in the map, not a public type");

            foreach (var kv in map)
            {
                if (!cs.TryGetValue(kv.Key, out var members)) continue;
                var entry = (Dictionary<string, object?>)kv.Value!;
                var py = entry.GetValueOrDefault("python") as string;
                string? pyClass = null;
                if (py == null)
                {
                    if (string.IsNullOrWhiteSpace(entry.GetValueOrDefault("why") as string)) problems.Add($"{kv.Key}: python null without why");
                }
                else
                {
                    var dot = py.LastIndexOf('.');
                    var (mod, name) = (py.Substring(0, dot), py.Substring(dot + 1));
                    if (!modules.TryGetValue(mod, out var all) || !((List<object?>)all!).Contains(name))
                        problems.Add($"{kv.Key}: {py} is not in public_surface.json");
                    pyClass = name;
                }
                var pyMembers = pyClass != null && classes.TryGetValue(pyClass, out var pm) ? ((List<object?>)pm!).Cast<string>().ToHashSet() : null;
                var mapped = entry.GetValueOrDefault("members") as Dictionary<string, object?> ?? new Dictionary<string, object?>();
                var upperSnake = entry.GetValueOrDefault("enum_members") as string == "UPPER_SNAKE";

                foreach (var m in members)
                {
                    if (mapped.TryGetValue(m, out var target))
                    {
                        if (target is string s)
                        {
                            // a member of the class, or a module-level name (module.name)
                            if (s.Contains('.'))
                            {
                                var d = s.LastIndexOf('.');
                                if (!modules.TryGetValue(s.Substring(0, d), out var all) || !((List<object?>)all!).Contains(s.Substring(d + 1)))
                                    problems.Add($"{kv.Key}.{m}: {s} is not in public_surface.json");
                            }
                            else if (pyMembers != null && !pyMembers.Contains(s))
                                problems.Add($"{kv.Key}.{m}: {pyClass}.{s} is not in public_surface.json");
                        }
                        else if (target is Dictionary<string, object?> f && f.ContainsKey("python_field"))
                        {
                            // an instance field public_surface.json does not list (the reference's
                            // test_public_surface.py checks that the class has it)
                            if (pyClass == null || f["python_field"] is not string fn || fn.Length == 0 || fn != fn.ToLowerInvariant())
                                problems.Add($"{kv.Key}.{m}: python_field needs a Python class and a snake_case name");
                        }
                        else if (target is Dictionary<string, object?> o)
                        {
                            if (o.GetValueOrDefault("python") != null || string.IsNullOrWhiteSpace(o.GetValueOrDefault("why") as string))
                                problems.Add($"{kv.Key}.{m}: a C#-only member needs python null and a why");
                        }
                        else problems.Add($"{kv.Key}.{m}: a member maps to a name or to {{python: null, why}}");
                    }
                    else if (upperSnake && pyMembers != null && pyMembers.Contains(UpperSnake(m))) { }
                    else if (py == null) { }   // a C#-only type: its why covers its members
                    else problems.Add($"{kv.Key}.{m}: a public member not in the map");
                }
                foreach (var m in mapped.Keys.Where(k => !members.Contains(k)))
                    problems.Add($"{kv.Key}.{m}: in the map, not a public member");
            }
            Assert.True(problems.Count == 0, string.Join("\n", problems));
        }
    }
}
