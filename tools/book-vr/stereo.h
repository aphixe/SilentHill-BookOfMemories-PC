#pragma once

inline constexpr char stereoShader[] = R"hlsl(
Texture2D<float4> eyeImage : register(t0);
Texture2D<float4> menuImage : register(t1);
Texture2D<float4> hostOverlay : register(t2);
cbuffer Options : register(b0) {
    uint showMenu, eyeWidth, eyeHeight, overlayFlags;
};

float4 vertex(uint id : SV_VertexID) : SV_Position {
    return float4(id == 2 ? 3 : -1, id == 1 ? -3 : 1, 0, 1);
}

float4 fragment(float4 position : SV_Position) : SV_Target {
    int2 at = int2(position.xy);
    int2 panel = at - int2(((int)eyeWidth - 560) / 2, 38);
    if (showMenu && all(panel >= 0) && all(panel < int2(560, showMenu == 2 ? 258 : 44)))
        return float4(menuImage.Load(int3(panel, 0)).rgb, 1);
    float3 color = eyeImage.Load(int3(at, 0)).rgb;
    if (overlayFlags & 1) {
        float4 ui = hostOverlay.Load(int3(at, 0));
        if (ui.a > 0) {
            float3 rgb = saturate(ui.rgb / ui.a);
            bool uiLinear = (overlayFlags & 2) != 0;
            bool eyeLinear = (overlayFlags & 4) != 0;
            if (uiLinear && !eyeLinear)
                rgb = lerp(rgb * 12.92, 1.055 * pow(rgb, 1.0 / 2.4) - 0.055, step(0.0031308, rgb));
            if (!uiLinear && eyeLinear)
                rgb = lerp(rgb / 12.92, pow((rgb + 0.055) / 1.055, 2.4), step(0.04045, rgb));
            color = lerp(color, rgb, ui.a);
        }
    }
    return float4(color, 1);
}
)hlsl";
