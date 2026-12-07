// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>What the maps a filter is given are (Python: FilterContext): the columns of scene the
    /// model saw left of the map's first column (a pixel in column x whose disparity is larger than x
    /// + LeftRoomPx had its match outside the picture), and the range of disparities the model can
    /// give for them (the floor is the pipeline's disparity offset; the ceiling null when the model
    /// declares none).</summary>
    public sealed record FilterContext(int LeftRoomPx = 0, double DisparityFloorPx = 0, double? DisparityCeilingPx = null);

    /// <summary>One of the standard filters of a depth stage's chain, standalone (Python:
    /// depz_camera_sdk_depth.filters.Filter; C: depz_filter_*): it works in place on a map of its
    /// domain (<see cref="OperatesOn"/>); a dropped value becomes 0 (a point: 0, 0, 0). Made with its
    /// controls at their defaults (enabled false). The filters of a pipeline's depth stage are other
    /// objects: their controls are the pipeline's scope ControlScope.Filter with the filter's slug.
    /// Not for two threads at a time.</summary>
    public sealed class Filter : IDisposable
    {
        private readonly depz_filter_handle _h;

        /// <summary>The filter of this slug (<see cref="Slugs"/>: "reliability", "speckle", "zclip",
        /// "edge", "temporal_ema", "bbox", "stat_outlier"); another slug: DepzException(NotFound),
        /// details {"filter": slug}.</summary>
        public unsafe Filter(string slug)
        {
            var s = Utf8.Bytes(slug ?? throw new ArgumentNullException(nameof(slug)));
            depz_filter_handle h;
            fixed (byte* ps = s) Status.Check(NativeMethods.depz_filter_create(DepzSdk.Context(), ps, out h));
            _h = h;
            var info = Info();
            Slug = info.TryGetValue("slug", out var sl) && sl is string a ? a : slug;
            Label = info.TryGetValue("label", out var lb) && lb is string b ? b : Slug;
            OperatesOn = info.TryGetValue("operates_on", out var op) && op is string c ? c : "";
        }

        /// <summary>The slugs of the standard chain, in its order.</summary>
        public static unsafe IReadOnlyList<string> Slugs()
        {
            var t = Status.Text((b, c, n) => NativeMethods.depz_filter_slugs(b, c, n));
            var list = new List<string>();
            foreach (var v in (List<object?>)Json.Parse(t)!) list.Add((string)v!);
            return list;
        }

        /// <summary>Its slug (Python: SLUG).</summary>
        public string Slug { get; }

        /// <summary>Its display name (Python: LABEL).</summary>
        public string Label { get; }

        /// <summary>What its map holds: "disparity" (h x w px, before depth), "depth" (h x w m) or
        /// "point_cloud" (h x w points of 3 floats, m; organized). Python: OPERATES_ON.</summary>
        public string OperatesOn { get; }

        /// <summary>{"slug", "label", "operates_on", "controls": [{"name", "type", "label", "unit",
        /// "min", "max", "step", "default", "value"}]}.</summary>
        public unsafe IReadOnlyDictionary<string, object?> Info()
        {
            using var use = new HandleUse(_h);
            var t = Status.Text((b, c, n) => NativeMethods.depz_filter_info(_h, b, c, n));
            return (Dictionary<string, object?>)Json.Parse(t)!;
        }

        /// <summary>Says what the maps it gets are (<see cref="FilterContext"/>; new FilterContext():
        /// no room, floor 0, no ceiling). Python: set_context.</summary>
        public unsafe void SetContext(FilterContext context)
        {
            if (context == null) throw new ArgumentNullException(nameof(context));
            var c = new depz_filter_context_t
            {
                struct_size = (uint)sizeof(depz_filter_context_t),
                left_room_px = context.LeftRoomPx,
                disparity_floor_px = context.DisparityFloorPx,
                disparity_ceiling_px = context.DisparityCeilingPx ?? double.NaN,
            };
            Status.Check(NativeMethods.depz_filter_set_context(_h, &c));
        }

        /// <summary>Runs the filter on data in place: height rows of width values (a point cloud:
        /// width points of 3 floats), strideFloats floats apart (0: rows packed; the floats between
        /// two rows are left as they are). A disabled filter leaves the data as it is. A buffer too
        /// small for the rows, a stride shorter than a row: DepzException(InvalidArgument). Python:
        /// apply.</summary>
        public unsafe void Apply(Span<float> data, int width, int height, int strideFloats = 0)
        {
            var row = (long)width * (OperatesOn == "point_cloud" ? 3 : 1);
            var stride = strideFloats == 0 ? row : strideFloats;
            if (width < 0 || height < 0 || stride < row || (height > 0 && data.Length < (height - 1) * stride + row))
                throw new DepzException(ErrorCode.InvalidArgument,
                    $"{data.Length} floats for {height} rows of {row}, {stride} apart",
                    new Dictionary<string, object?> { ["width"] = width, ["height"] = height, ["stride"] = stride });
            fixed (float* p = data) Status.Check(NativeMethods.depz_filter_apply(_h, p, width, height, stride * 4));
        }

        /// <summary>Forgets what the filter keeps between frames (a new scene, a new size). Python: reset.</summary>
        public void Reset() => Status.Check(NativeMethods.depz_filter_reset(_h));

        /// <summary>Its controls with the values in force: the rows of the depth stage's scope
        /// "filter:&lt;slug&gt;". Python: controls.</summary>
        public unsafe IReadOnlyList<Control> Controls()
        {
            int n;
            Status.Check(NativeMethods.depz_filter_controls_count(_h, &n));
            var list = new List<Control>(n);
            for (var i = 0; i < n; i++)
            {
                depz_control_t c;
                c.struct_size = (uint)sizeof(depz_control_t);
                Status.Check(NativeMethods.depz_filter_controls_at(_h, i, &c));
                list.Add(Control.Of(c, Array.Empty<EnumMember>()));
            }
            return list;
        }

        /// <summary>One control's value in force (a bool: 0 / 1); an unknown name:
        /// DepzException(NotFound). Python: control_get.</summary>
        public unsafe double ControlGet(string name)
        {
            var nb = Utf8.Bytes(name ?? throw new ArgumentNullException(nameof(name)));
            depz_control_t c;
            c.struct_size = (uint)sizeof(depz_control_t);
            fixed (byte* pn = nb) Status.Check(NativeMethods.depz_filter_control_get(_h, pn, &c));
            return c.value;
        }

        /// <summary>Sets a control, coerced as the depth stage's (clamped to [min, max], snapped to
        /// the step, an int rounded, the filter's own rules such as zclip's max kept above min);
        /// returns the value stored (Python: control_set). A value the coercion refuses (NaN to an
        /// int): DepzException(InvalidArgument), the value in force kept; an unknown name:
        /// DepzException(NotFound).</summary>
        public unsafe double ControlSet(string name, double value)
        {
            var nb = Utf8.Bytes(name ?? throw new ArgumentNullException(nameof(name)));
            fixed (byte* pn = nb) Status.Check(NativeMethods.depz_filter_control_set_number(_h, pn, value));
            return ControlGet(name);
        }

        /// <summary>A bool control set (as <see cref="ControlSet(string, double)"/> with 1 / 0).</summary>
        public double ControlSet(string name, bool value) => ControlSet(name, value ? 1.0 : 0.0);

        /// <summary>Every control's value in force, by name (Python: controls_to_dict).</summary>
        public IReadOnlyDictionary<string, double> ControlsToDict()
        {
            var d = new Dictionary<string, double>();
            foreach (var c in Controls()) d[c.Name] = c.Value;
            return d;
        }

        /// <summary>Releases the native filter.</summary>
        public void Dispose() => _h.Dispose();
    }
}
