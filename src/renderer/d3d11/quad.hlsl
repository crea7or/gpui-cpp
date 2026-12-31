cbuffer Quad : register(b0) {
    float4 bounds;
    float4 color;
    float2 viewport;
    float radius;
    float opacity;
    float4 tile;
    float4 border;
    float4 bottomColor;
    float4 corners;
    float borderStyle;
    float4 widths; // top, right, bottom, left
};
Texture2D label : register(t0);

struct Vertex {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

Vertex vs(uint index : SV_VertexID) {
    Vertex v;
    v.uv = float2(index & 1, index >> 1);
    float2 p = bounds.xy + v.uv * bounds.zw;
    v.position = float4(p / viewport * float2(2, -2) + float2(-1, 1), 0, 1);
    return v;
}

float4 ps(Vertex v) : SV_Target {
    float r = v.uv.y < .5 ? (v.uv.x < .5 ? corners.x : corners.y)
                          : (v.uv.x < .5 ? corners.w : corners.z);
    if (border.w < 0) r = radius;
    float2 d = abs((v.uv - 0.5) * bounds.zw) - bounds.zw * 0.5 + r;
    float distance = length(max(d, 0)) + min(max(d.x, d.y), 0) - r;
    float coverage = saturate(0.5 - distance) * opacity;
    if (borderStyle < 0) {
        float2 q = abs((v.uv - .5) * bounds.zw - tile.xy) - bounds.zw * .5 + r;
        float innerDistance = length(max(q, 0)) + min(max(q.x, q.y), 0) - r + tile.w;
        float shade = smoothstep(-tile.z, tile.z, innerDistance);
        return float4(color.rgb, 1) * (coverage * shade);
    }
    if (border.w < 0) {
        float blur = -border.w;
        float shadow = 1 - smoothstep(-2 * blur, 0, distance);
        return float4(color.rgb, 1) * (shadow * opacity);
    }
    // Interpolated UVs can straddle an integer texel at fractional DPI.
    // SV_Position gives the same pixel center on every D3D11 rasterizer.
    float2 local = v.position.xy - bounds.xy;
    float2 pixel = floor(local);
    float4 glyph = 0;
    if (tile.z < 0)
        glyph = label.Load(int3(min(floor(saturate(local / bounds.zw) * float2(-tile.z,tile.w)), float2(-tile.z,tile.w)-1), 0));
    else if (all(pixel < tile.zw))
        glyph = label.Load(int3(tile.xy + pixel, 0));
    float4 fill = lerp(color, bottomColor, v.uv.y);
    fill.rgb *= fill.a;
    float thickness = d.x > d.y ? (v.uv.x < 0.5 ? widths.w : widths.y)
                                : (v.uv.y < 0.5 ? widths.x : widths.z);
    if (thickness > 0) {
        float amount = saturate(distance + thickness + 0.5);
        if (borderStyle > 0) {
            float along = d.x > d.y ? local.y : local.x;
            float period = max(1, thickness) * (borderStyle == 1 ? 6 : 2);
            amount *= 1 - step(.5, frac(along / period));
        }
        // Borders are opaque, also around a transparent or translucent fill.
        fill = lerp(fill, float4(border.rgb, 1), amount);
    }
    return (glyph + fill * (1 - glyph.a)) * coverage;
}
