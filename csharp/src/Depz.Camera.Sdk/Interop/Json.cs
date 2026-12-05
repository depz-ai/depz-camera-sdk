// SPDX-License-Identifier: Apache-2.0
// A small strict JSON reader and writer: the details of an error, a recording's camera
// record, a stage's info. No dependency (Unity has no System.Text.Json by default).
// Objects are Dictionary<string, object?>, arrays List<object?>, numbers long or double.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Globalization;
using System.Text;

namespace Depz.Camera.Sdk.Interop
{
    internal static class Json
    {
        public static object? Parse(string text)
        {
            var i = 0;
            var v = Value(text, ref i);
            Ws(text, ref i);
            if (i != text.Length) throw new FormatException($"JSON: trailing text at {i}");
            return v;
        }

        /// <summary>Details as the binding keeps them: a JSON object; anything else is
        /// kept under "details" (as the reference's _from_native).</summary>
        public static Dictionary<string, object?> ParseDetails(string text)
        {
            if (string.IsNullOrEmpty(text)) return new Dictionary<string, object?>();
            try
            {
                if (Parse(text) is Dictionary<string, object?> d) return d;
                return new Dictionary<string, object?> { ["details"] = Parse(text) };
            }
            catch (FormatException)
            {
                return new Dictionary<string, object?> { ["details"] = text };
            }
        }

        static void Ws(string s, ref int i)
        {
            while (i < s.Length && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i++;
        }

        static object? Value(string s, ref int i)
        {
            Ws(s, ref i);
            if (i >= s.Length) throw new FormatException("JSON: unexpected end");
            switch (s[i])
            {
                case '{':
                {
                    i++;
                    var d = new Dictionary<string, object?>();
                    Ws(s, ref i);
                    if (i < s.Length && s[i] == '}') { i++; return d; }
                    while (true)
                    {
                        Ws(s, ref i);
                        if (i >= s.Length || s[i] != '"') throw new FormatException($"JSON: key expected at {i}");
                        var k = Str(s, ref i);
                        Ws(s, ref i);
                        Expect(s, ref i, ':');
                        d[k] = Value(s, ref i);
                        Ws(s, ref i);
                        if (i < s.Length && s[i] == ',') { i++; continue; }
                        Expect(s, ref i, '}');
                        return d;
                    }
                }
                case '[':
                {
                    i++;
                    var l = new List<object?>();
                    Ws(s, ref i);
                    if (i < s.Length && s[i] == ']') { i++; return l; }
                    while (true)
                    {
                        l.Add(Value(s, ref i));
                        Ws(s, ref i);
                        if (i < s.Length && s[i] == ',') { i++; continue; }
                        Expect(s, ref i, ']');
                        return l;
                    }
                }
                case '"':
                    return Str(s, ref i);
                case 't': Word(s, ref i, "true"); return true;
                case 'f': Word(s, ref i, "false"); return false;
                case 'n': Word(s, ref i, "null"); return null;
                default:
                    return Num(s, ref i);
            }
        }

        static void Expect(string s, ref int i, char c)
        {
            if (i >= s.Length || s[i] != c) throw new FormatException($"JSON: '{c}' expected at {i}");
            i++;
        }

        static void Word(string s, ref int i, string w)
        {
            if (string.CompareOrdinal(s, i, w, 0, w.Length) != 0) throw new FormatException($"JSON: bad literal at {i}");
            i += w.Length;
        }

        static object Num(string s, ref int i)
        {
            var start = i;
            if (i < s.Length && s[i] == '-') i++;
            var isFloat = false;
            while (i < s.Length && "0123456789.eE+-".IndexOf(s[i]) >= 0)
            {
                if (s[i] == '.' || s[i] == 'e' || s[i] == 'E') isFloat = true;
                i++;
            }
            var t = s.Substring(start, i - start);
            if (t.Length == 0 || t == "-") throw new FormatException($"JSON: value expected at {start}");
            if (!isFloat && long.TryParse(t, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var l)) return l;
            return double.Parse(t, NumberStyles.Float, CultureInfo.InvariantCulture);
        }

        static string Str(string s, ref int i)
        {
            i++;
            var sb = new StringBuilder();
            while (true)
            {
                if (i >= s.Length) throw new FormatException("JSON: unterminated string");
                var c = s[i++];
                if (c == '"') return sb.ToString();
                if (c != '\\') { sb.Append(c); continue; }
                var e = s[i++];
                switch (e)
                {
                    case '"': sb.Append('"'); break;
                    case '\\': sb.Append('\\'); break;
                    case '/': sb.Append('/'); break;
                    case 'b': sb.Append('\b'); break;
                    case 'f': sb.Append('\f'); break;
                    case 'n': sb.Append('\n'); break;
                    case 'r': sb.Append('\r'); break;
                    case 't': sb.Append('\t'); break;
                    case 'u':
                        sb.Append((char)int.Parse(s.Substring(i, 4), NumberStyles.HexNumber, CultureInfo.InvariantCulture));
                        i += 4;
                        break;
                    default: throw new FormatException($"JSON: bad escape at {i}");
                }
            }
        }

        public static string Write(object? v)
        {
            var sb = new StringBuilder();
            WriteValue(sb, v);
            return sb.ToString();
        }

        static void WriteValue(StringBuilder sb, object? v)
        {
            switch (v)
            {
                case null: sb.Append("null"); break;
                case bool b: sb.Append(b ? "true" : "false"); break;
                case string s: WriteString(sb, s); break;
                case double d:
                    if (double.IsNaN(d) || double.IsInfinity(d)) sb.Append("null");
                    else sb.Append(d.ToString("R", CultureInfo.InvariantCulture));
                    break;
                case float f: WriteValue(sb, (double)f); break;
                case int or long or short or byte or uint or ulong or ushort or sbyte:
                    sb.Append(Convert.ToString(v, CultureInfo.InvariantCulture)); break;
                case IDictionary<string, object?> d:
                {
                    sb.Append('{');
                    var first = true;
                    foreach (var kv in d)
                    {
                        if (!first) sb.Append(',');
                        first = false;
                        WriteString(sb, kv.Key);
                        sb.Append(':');
                        WriteValue(sb, kv.Value);
                    }
                    sb.Append('}');
                    break;
                }
                case IReadOnlyDictionary<string, object?> rd:
                    WriteValue(sb, new Dictionary<string, object?>(ToDict(rd)));
                    break;
                case IEnumerable e:
                {
                    sb.Append('[');
                    var first = true;
                    foreach (var x in e)
                    {
                        if (!first) sb.Append(',');
                        first = false;
                        WriteValue(sb, x);
                    }
                    sb.Append(']');
                    break;
                }
                default: WriteString(sb, Convert.ToString(v, CultureInfo.InvariantCulture) ?? ""); break;
            }
        }

        static IDictionary<string, object?> ToDict(IReadOnlyDictionary<string, object?> rd)
        {
            var d = new Dictionary<string, object?>();
            foreach (var kv in rd) d[kv.Key] = kv.Value;
            return d;
        }

        static void WriteString(StringBuilder sb, string s)
        {
            sb.Append('"');
            foreach (var c in s)
            {
                switch (c)
                {
                    case '"': sb.Append("\\\""); break;
                    case '\\': sb.Append("\\\\"); break;
                    case '\n': sb.Append("\\n"); break;
                    case '\r': sb.Append("\\r"); break;
                    case '\t': sb.Append("\\t"); break;
                    default:
                        if (c < 0x20) sb.Append("\\u").Append(((int)c).ToString("x4", CultureInfo.InvariantCulture));
                        else sb.Append(c);
                        break;
                }
            }
            sb.Append('"');
        }
    }
}
