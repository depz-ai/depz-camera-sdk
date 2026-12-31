// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>golden_compare (contracts/golden/README.md, "The tolerance metric"): how the conformance
    /// suite's golden.run (ConformanceTests, every case of contracts/golden/manifest.json) judges an array.</summary>
    internal static class GoldenCompare
    {
        static double D(object? o) => Convert.ToDouble(o, CultureInfo.InvariantCulture);

        /// <summary>golden_compare (contracts/golden/README.md, "The tolerance metric");
        /// null when it passes, else why not.</summary>
        internal static string? Compare(string stage, Npz.Array r, Npz.Array c, Dictionary<string, object?> tol)
        {
            if (r.Dtype != c.Dtype || !r.Shape.SequenceEqual(c.Shape))
                return $"dtype/shape {c.Dtype} {string.Join("x", c.Shape)} != {r.Dtype} {string.Join("x", r.Shape)}";
            var rv = r.Values();
            var cv = c.Values();
            var ch = r.Shape.Length == 3 ? r.Shape[2] : 1;
            var n = rv.Length / ch;
            for (var i = 0; i < rv.Length; i++)
            {
                var nanOk = stage == "disparity";
                if ((double.IsNaN(rv[i]) && !nanOk) || (double.IsNaN(cv[i]) && !nanOk) || double.IsInfinity(rv[i]) || double.IsInfinity(cv[i]))
                    return $"non-finite value at {i}";
            }
            bool Valid(double[] v, int p) => stage switch
            {
                "disparity" => !double.IsNaN(v[p]) && v[p] > 0.1,
                "depth" => !double.IsNaN(v[p]) && v[p] > 0,
                "cloud" => v[p * 3 + 2] > 0,
                _ => true,
            };
            var maskR = new bool[n];
            var maskC = new bool[n];
            int inter = 0, union = 0;
            for (var p = 0; p < n; p++)
            {
                maskR[p] = Valid(rv, p);
                maskC[p] = Valid(cv, p);
                if (maskR[p] && maskC[p]) inter++;
                if (maskR[p] || maskC[p]) union++;
            }
            if (tol.TryGetValue("valid_iou", out var iouT))
            {
                var iou = union == 0 ? 1.0 : (double)inter / union;
                if (iou < D(iouT)) return $"valid_iou {iou:F4} < {D(iouT)}";
            }
            var maxAbs = tol.TryGetValue("max_abs", out var ma) ? D(ma) : double.NaN;
            var maxRel = tol.TryGetValue("max_rel", out var mr) ? D(mr) : double.NaN;
            int compared = 0, bad = 0;
            for (var p = 0; p < n; p++)
            {
                if (!(maskR[p] && maskC[p])) continue;
                compared++;
                var worst = 0.0;
                for (var k = 0; k < ch; k++)
                {
                    var a = rv[p * ch + k];
                    var b = cv[p * ch + k];
                    var d = double.IsNaN(maxRel) ? Math.Abs(b - a) : Math.Abs(b - a) / Math.Abs(a);
                    worst = Math.Max(worst, d);
                }
                if (worst > (double.IsNaN(maxRel) ? maxAbs : maxRel)) bad++;
            }
            var frac = compared == 0 ? 0.0 : (double)bad / compared;
            return frac <= D(tol["bad_fraction"]) ? null : $"bad_fraction {frac:F5} > {D(tol["bad_fraction"])} ({bad} of {compared})";
        }
    }

    /// <summary>NumPy .npz (a zip of .npy, format 1.0, little-endian, C order).</summary>
    internal static class Npz
    {
        internal sealed class Array
        {
            public Array(string dtype, int[] shape, byte[] bytes) { Dtype = dtype; Shape = shape; Bytes = bytes; }
            public string Dtype { get; }
            public int[] Shape { get; }
            public byte[] Bytes { get; }

            public double[] Values()
            {
                if (Dtype == "u1") return Bytes.Select(b => (double)b).ToArray();
                if (Dtype == "f4")
                {
                    var v = new double[Bytes.Length / 4];
                    for (var i = 0; i < v.Length; i++) v[i] = BitConverter.ToSingle(Bytes, i * 4);
                    return v;
                }
                throw new NotSupportedException(Dtype);
            }
        }

        public static Dictionary<string, Array> Read(string path)
        {
            var result = new Dictionary<string, Array>();
            using var zip = ZipFile.OpenRead(path);
            foreach (var e in zip.Entries)
            {
                using var s = e.Open();
                using var ms = new MemoryStream();
                s.CopyTo(ms);
                var b = ms.ToArray();
                if (b[0] != 0x93 || Encoding.ASCII.GetString(b, 1, 5) != "NUMPY") throw new InvalidDataException(e.FullName);
                int hlen, start;
                if (b[6] == 1) { hlen = BitConverter.ToUInt16(b, 8); start = 10; }
                else { hlen = (int)BitConverter.ToUInt32(b, 8); start = 12; }
                var header = Encoding.ASCII.GetString(b, start, hlen);
                var descr = Regex.Match(header, @"'descr':\s*'([<|>])(\w+)'");
                if (descr.Groups[1].Value == ">") throw new NotSupportedException("big-endian");
                if (header.Contains("'fortran_order': True")) throw new NotSupportedException("fortran order");
                var shape = Regex.Match(header, @"'shape':\s*\(([^)]*)\)").Groups[1].Value
                    .Split(new[] { ',' }, StringSplitOptions.RemoveEmptyEntries).Select(x => int.Parse(x.Trim(), CultureInfo.InvariantCulture)).ToArray();
                var data = new byte[b.Length - start - hlen];
                Buffer.BlockCopy(b, start + hlen, data, 0, data.Length);
                result[e.FullName.EndsWith(".npy") ? e.FullName.Substring(0, e.FullName.Length - 4) : e.FullName] =
                    new Array(descr.Groups[2].Value, shape, data);
            }
            return result;
        }
    }
}
