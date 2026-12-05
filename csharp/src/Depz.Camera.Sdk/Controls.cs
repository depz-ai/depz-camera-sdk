// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>Who a control belongs to.</summary>
    public enum ControlScope
    {
        /// <summary>The pipeline.</summary>
        Pipeline = NativeMethods.DEPZ_SCOPE_PIPELINE,
        /// <summary>The model.</summary>
        Inference = NativeMethods.DEPZ_SCOPE_INFERENCE,
        /// <summary>The calibration.</summary>
        Calibration = NativeMethods.DEPZ_SCOPE_CALIBRATION,
        /// <summary>The camera.</summary>
        Camera = NativeMethods.DEPZ_SCOPE_CAMERA,
        /// <summary>A filter, by its slug.</summary>
        Filter = NativeMethods.DEPZ_SCOPE_FILTER,
        /// <summary>Recalibration.</summary>
        Recalibration = NativeMethods.DEPZ_SCOPE_RECALIBRATION,
        /// <summary>A stage, by its name.</summary>
        Stage = NativeMethods.DEPZ_SCOPE_STAGE,
    }

    /// <summary>A control's value type.</summary>
    public enum ControlType
    {
        /// <summary>An integer.</summary>
        Int = NativeMethods.DEPZ_CONTROL_INT,
        /// <summary>A number.</summary>
        Float = NativeMethods.DEPZ_CONTROL_FLOAT,
        /// <summary>0 or 1.</summary>
        Bool = NativeMethods.DEPZ_CONTROL_BOOL,
        /// <summary>One of its members.</summary>
        Enum = NativeMethods.DEPZ_CONTROL_ENUM,
    }

    /// <summary>One member of an enum control.</summary>
    public sealed record EnumMember(double Value, string? ValueText, string Label);

    /// <summary>A control: data (Python: Control). A value is a number, or text for an enum
    /// whose members are words (<see cref="IsText"/>).</summary>
    public sealed record Control
    {
        /// <summary>The identifier within its owner.</summary>
        public string Name { get; init; } = "";
        /// <summary>A short noun (data).</summary>
        public string Label { get; init; } = "";
        /// <summary>"px", "m", "%"; "" unitless.</summary>
        public string Unit { get; init; } = "";
        /// <summary>The value type.</summary>
        public ControlType Type { get; init; } = ControlType.Float;
        /// <summary>An enum of words: ValueText and DefaultText hold the values.</summary>
        public bool IsText { get; init; }
        /// <summary>The lower bound; NaN: none.</summary>
        public double Min { get; init; } = double.NaN;
        /// <summary>The upper bound; NaN: none.</summary>
        public double Max { get; init; } = double.NaN;
        /// <summary>The step; NaN: none.</summary>
        public double Step { get; init; } = double.NaN;
        /// <summary>The value in force.</summary>
        public double Value { get; init; }
        /// <summary>The value in force of an enum of words.</summary>
        public string? ValueText { get; init; }
        /// <summary>The default.</summary>
        public double Default { get; init; }
        /// <summary>The default of an enum of words.</summary>
        public string? DefaultText { get; init; }
        /// <summary>The members of an enum control.</summary>
        public IReadOnlyList<EnumMember> EnumValues { get; init; } = Array.Empty<EnumMember>();
        /// <summary>It can be set.</summary>
        public bool Writable { get; init; } = true;

        internal static unsafe Control Of(depz_control_t c, IReadOnlyList<EnumMember> members) => new Control
        {
            Name = Utf8.Read(c.name, 48),
            Label = Utf8.Read(c.label, 64),
            Unit = Utf8.Read(c.unit, 8),
            Type = (ControlType)c.type,
            IsText = c.is_text != 0,
            Min = c.min,
            Max = c.max,
            Step = c.step,
            Value = c.value,
            ValueText = c.is_text != 0 ? Utf8.Read(c.value_text, 48) : null,
            Default = c.default_value,
            DefaultText = c.is_text != 0 ? Utf8.Read(c.default_text, 48) : null,
            EnumValues = members,
            Writable = c.writable != 0,
        };

        internal unsafe void To(depz_control_t* o)
        {
            Utf8.Write(Name, o->name, 48, "name");
            Utf8.Write(Label, o->label, 64, "label");
            Utf8.Write(Unit, o->unit, 8, "unit");
            o->type = (int)Type;
            o->is_text = IsText ? 1 : 0;
            o->min = Min;
            o->max = Max;
            o->step = Step;
            o->value = Value;
            Utf8.Write(ValueText ?? "", o->value_text, 48, "value_text");
            o->default_value = Default;
            Utf8.Write(DefaultText ?? "", o->default_text, 48, "default_text");
            o->enum_count = EnumValues.Count;
            o->writable = Writable ? 1 : 0;
        }
    }

    /// <summary>The controls of one scope of a pipeline (Python: ControlSet).</summary>
    public sealed class ControlSet
    {
        private readonly Pipeline _p;
        private readonly byte[]? _owner;

        internal ControlSet(Pipeline p, ControlScope scope, string? owner)
        {
            _p = p;
            Scope = scope;
            Owner = owner;
            _owner = Utf8.Bytes(owner);
        }

        /// <summary>The scope.</summary>
        public ControlScope Scope { get; }
        /// <summary>The stage's name or the filter's slug; null for the other scopes.</summary>
        public string? Owner { get; }

        /// <summary>Every control of the scope.</summary>
        public unsafe IReadOnlyList<Control> List()
        {
            nuint n;
            var result = new List<Control>();
            fixed (byte* o = _owner)
            {
                Status.Check(NativeMethods.depz_controls_count(_p.Native, (int)Scope, o, &n));
                for (nuint i = 0; i < n; i++)
                {
                    depz_control_t c;
                    c.struct_size = (uint)sizeof(depz_control_t);
                    Status.Check(NativeMethods.depz_controls_at(_p.Native, (int)Scope, o, i, &c));
                    result.Add(Control.Of(c, Members(o, c)));
                }
            }
            return result;
        }

        private unsafe IReadOnlyList<EnumMember> Members(byte* owner, depz_control_t c)
        {
            if (c.enum_count <= 0) return Array.Empty<EnumMember>();
            var list = new List<EnumMember>(c.enum_count);
            for (var i = 0; i < c.enum_count; i++)
            {
                depz_enum_member_t m;
                m.struct_size = (uint)sizeof(depz_enum_member_t);
                Status.Check(NativeMethods.depz_control_enum_member(_p.Native, (int)Scope, owner, c.name, (nuint)i, &m));
                list.Add(new EnumMember(m.value, c.is_text != 0 ? Utf8.Read(m.value_text, 48) : null, Utf8.Read(m.label, 64)));
            }
            return list;
        }

        /// <summary>One control.</summary>
        public unsafe Control Get(string name)
        {
            var nb = Utf8.Bytes(name);
            depz_control_t c;
            c.struct_size = (uint)sizeof(depz_control_t);
            fixed (byte* o = _owner)
            fixed (byte* pn = nb)
            {
                Status.Check(NativeMethods.depz_control_get(_p.Native, (int)Scope, o, pn, &c));
                return Control.Of(c, Members(o, c));
            }
        }

        /// <summary>Sets a number (int, float, bool 0/1, a numeric enum); the value is coerced: Get gives the value in force.</summary>
        public unsafe void Set(string name, double value)
        {
            var nb = Utf8.Bytes(name);
            fixed (byte* o = _owner)
            fixed (byte* pn = nb)
                Status.Check(NativeMethods.depz_control_set_number(_p.Native, (int)Scope, o, pn, value));
        }

        /// <summary>Sets an enum of words.</summary>
        public unsafe void Set(string name, string value)
        {
            var nb = Utf8.Bytes(name);
            var vb = Utf8.Bytes(value);
            fixed (byte* o = _owner)
            fixed (byte* pn = nb)
            fixed (byte* pv = vb)
                Status.Check(NativeMethods.depz_control_set_text(_p.Native, (int)Scope, o, pn, pv));
        }

        /// <summary>Sets several controls.</summary>
        public void SetMany(IReadOnlyDictionary<string, object> values)
        {
            foreach (var kv in values)
            {
                if (kv.Value is string s) Set(kv.Key, s);
                else if (kv.Value is bool b) Set(kv.Key, b ? 1.0 : 0.0);
                else Set(kv.Key, Convert.ToDouble(kv.Value, System.Globalization.CultureInfo.InvariantCulture));
            }
        }

        /// <summary>Every control of the scope back to its default: the names not applied;
        /// empty when all were (Python: reset() -> list[str]).</summary>
        public unsafe IReadOnlyList<string> Reset()
        {
            var owner = _owner;
            var text = Status.Text((b, c, n) =>
            {
                fixed (byte* o = owner) return NativeMethods.depz_controls_reset(_p.Native, (int)Scope, o, b, c, n);
            });
            var names = new List<string>();
            if (Json.Parse(text) is List<object?> items)
                foreach (var item in items)
                    if (item is string s) names.Add(s);
            return names;
        }
    }
}
