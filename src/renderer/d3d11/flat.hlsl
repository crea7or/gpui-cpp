#include "quad.hlsl"

// Pixel-aligned rectangular fills and labels have no partial edge coverage.
// Avoid the rounded border, gradient and shadow math on the software device.
float4 flat_quad(Vertex v) : SV_Target {
    float4 fill = float4(color.rgb * color.a, color.a);
    float2 pixel = floor(v.position.xy - bounds.xy);
    [branch] if (all(pixel < tile.zw)) {
        float4 glyph = label.Load(int3(tile.xy + pixel, 0));
        fill = glyph + fill * (1 - glyph.a);
    }
    return fill * opacity;
}
