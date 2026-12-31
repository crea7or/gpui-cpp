// Matches BatchItem. Adjacent instances share one scissor and up to two atlas pages.
struct Item {
    float4 bounds;
    float4 color;
    float4 tile;
    float radius;
    float opacity;
    uint page;
    uint padding;
};
cbuffer Batch : register(b0) {
    float2 viewport;
    Item items[128];
};
Texture2D firstPage : register(t0);
Texture2D secondPage : register(t1);

struct Vertex {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation float4 bounds : TEXCOORD1;
    nointerpolation float4 color : COLOR0;
    nointerpolation float4 tile : TEXCOORD2;
    nointerpolation float2 style : TEXCOORD3;
    nointerpolation uint page : TEXCOORD4;
};

Vertex vs(uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
    Item item = items[instance];
    Vertex v;
    v.uv = float2(vertex & 1, vertex >> 1);
    float2 p = item.bounds.xy + v.uv * item.bounds.zw;
    v.position = float4(p / viewport * float2(2, -2) + float2(-1, 1), 0, 1);
    v.bounds = item.bounds;
    v.color = float4(item.color.rgb * item.color.a, item.color.a);
    v.tile = item.tile;
    v.style = float2(item.radius, item.opacity);
    v.page = item.page;
    return v;
}

float4 ps(Vertex v) : SV_Target {
    float2 pixel = floor(v.position.xy - v.bounds.xy);
    float4 glyph = 0;
    [branch] if (v.tile.z > 0 && all(pixel < v.tile.zw)) {
        int3 texel = int3(v.tile.xy + pixel, 0);
        glyph = v.page == 0 ? firstPage.Load(texel) : secondPage.Load(texel);
    }
    float r = v.style.x;
    float2 d = abs((v.uv - 0.5) * v.bounds.zw) - v.bounds.zw * 0.5 + r;
    float distance = length(max(d, 0)) + min(max(d.x, d.y), 0) - r;
    float coverage = saturate(0.5 - distance) * v.style.y;
    return (glyph + v.color * (1 - glyph.a)) * coverage;
}
