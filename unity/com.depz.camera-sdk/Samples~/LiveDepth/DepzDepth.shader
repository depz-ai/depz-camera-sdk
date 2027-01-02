// SPDX-License-Identifier: Apache-2.0
// Depth in metres (DepzPlayer.Depth, one float a pixel) as grey: white at _Near, black at _Far and where there is none.
Shader "DEPZ/Depth"
{
    Properties
    {
        _MainTex ("Depth, metres", 2D) = "black" {}
        _Near ("Nearest, metres", Float) = 0.3
        _Far ("Farthest, metres", Float) = 5
    }
    SubShader
    {
        Cull Off ZWrite Off ZTest Always
        Pass
        {
            CGPROGRAM
            #pragma vertex vert_img
            #pragma fragment frag
            #include "UnityCG.cginc"

            sampler2D_float _MainTex;
            float _Near, _Far;

            fixed4 frag(v2f_img i) : SV_Target
            {
                float m = tex2D(_MainTex, i.uv).r;
                float g = m > 0 ? 1 - saturate((m - _Near) / max(0.01, _Far - _Near)) : 0;
                return fixed4(g, g, g, 1);
            }
            ENDCG
        }
    }
}
