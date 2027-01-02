#version 450

layout(set = 2, binding = 0) uniform sampler2D sceneDepth;
layout(set = 2, binding = 1) uniform sampler2D sceneLight;
layout(set = 3, binding = 0, std140) uniform Fog {
    vec4 projection; // width, height, inverse horizontal and vertical projection
    vec4 depth;      // far-limit depth, numerator, fog start, density
    vec4 camera;     // world position, cloud frequency
    vec4 orientation; // sin(yaw), cos(yaw), sin(pitch), cos(pitch)
    vec4 noise;      // cloud contrast, drift offset, grain strength, brightness
    vec4 grain;      // frame seed, native pixel size, near mist strength
    vec4 mode;       // live game, capture, or preview
} fog;
layout(location = 0) out vec4 layer;

float hash(vec2 point) {
    vec3 p = fract(point.xyx * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

float cloud(vec2 point) {
    vec2 cell = floor(point);
    vec2 blend = fract(point);
    blend = blend * blend * (3.0 - 2.0 * blend);
    return mix(mix(hash(cell), hash(cell + vec2(1, 0)), blend.x),
               mix(hash(cell + vec2(0, 1)), hash(cell + 1.0), blend.x), blend.y);
}

float bank(vec3 point, vec2 wind) {
    vec2 p = (point.xz + vec2(0.56, -0.38) * point.y) * fog.camera.w + wind;
    p += vec2(0.8, -0.6) * cloud(p * 0.73 + vec2(2.4, 7.1));
    float shape = 0.76 * cloud(p) + 0.24 * cloud(p * 2.03 + vec2(9.1, 6.4));
    return smoothstep(0.16, 0.84, shape);
}

void main() {
    vec2 uv = gl_FragCoord.xy / fog.projection.xy;
    bool preview = fog.mode.x == 2.0;
    bool capture = fog.mode.x == 1.0;
    vec4 sample0 = capture ? texture(sceneDepth, uv) : texelFetch(sceneDepth, ivec2(gl_FragCoord.xy), 0);
    bool background = preview ? sample0.a < 0.0 : sample0.r >= 0.999999;
    float hit = preview ? abs(sample0.a) : min(110.0, fog.depth.y / max(fog.depth.x - sample0.r, 0.000001));
    if (capture) {
        // FP16 has enough precision for linear distance, even at the far end.
        layer = vec4(texture(sceneLight, uv).rgb, background ? -hit : hit);
        return;
    }
    vec2 plane = (uv * vec2(2, -2) + vec2(-1, 1)) * fog.projection.zw;
    float sy = fog.orientation.x, cy = fog.orientation.y;
    float sp = fog.orientation.z, cp = fog.orientation.w;
    vec3 right = vec3(cy, 0, -sy);
    // Invert the stereo projection shift used by the room's vertex shaders.
    vec3 origin = fog.camera.xyz - fog.mode.y * right;
    vec3 ray = vec3(sy * cp, -sp, cy * cp) + (plane.x + fog.mode.y / 12.0) * right
             + plane.y * vec3(sy * sp, cp, cy * sp);

    // The nearby layer drifts in front of the room. Distance fog builds from
    // its own start point and follows the geometry behind it.
    float nearPath = min(hit, 22.0) * fog.grain.w;
    float farPath = 35.0 * (1.0 - exp(-max(hit - fog.depth.z, 0.0) / 35.0));
    // Preserve some negative space outside rooms that clear to black.
    if (background) farPath *= 0.58;
    float nearBank = 0.5, farBank = 0.5;
    if (fog.noise.x > 0.0 && fog.depth.w > 0.0) {
        vec2 wind = fog.noise.y * vec2(-0.83, 0.43);
        nearBank = bank(origin + ray * min(hit * 0.76, 16.0), wind);
        farBank = bank(origin + ray * min(fog.depth.z + farPath * 0.67, hit),
                       wind * 0.57 + vec2(16.2, 4.7));
    }
    float nearCloud = (nearBank - 0.5) * fog.noise.x;
    float farCloud = (farBank - 0.5) * fog.noise.x;
    float opticalDepth = fog.depth.w * (nearPath * (1.0 + 1.85 * nearCloud)
                                       + farPath * (1.0 + 1.55 * farCloud));
    float opacity = min(0.98, 1.0 - exp(-opticalDepth));

    // Scatter the room's actual light color. A soft sample around each pixel
    // makes warm light bleed into the neighboring haze.
    vec2 offset = vec2(0.025, 0.044);
    vec3 light = texture(sceneLight, uv).rgb * 0.42;
    light += 0.145 * (texture(sceneLight, uv + vec2(offset.x, 0)).rgb
                    + texture(sceneLight, uv - vec2(offset.x, 0)).rgb
                    + texture(sceneLight, uv + vec2(0, offset.y)).rgb
                    + texture(sceneLight, uv - vec2(0, offset.y)).rgb);
    light = max(light, vec3(0));
    vec3 scatter = 0.76 * light / (vec3(0.56) + light);
    float brightest = max(light.r, max(light.g, light.b));
    float darkest = min(light.r, min(light.g, light.b));
    vec3 tint = mix(vec3(0.97, 0.98, 1.0), light / max(brightest, 0.001),
                   0.64 * smoothstep(0.07, 0.63, brightest - darkest));
    float clouds = mix(nearCloud, farCloud, farPath / (nearPath + farPath + 0.001));
    float value = fog.noise.w * (0.45 + 1.20 * smoothstep(-0.31, 0.27, clouds));

    // Stable grain size across render scales. Keep it visible in nearer shadows too.
    vec2 pixel = floor(uv * fog.grain.yz);
    float grain = (hash(pixel + fog.grain.x * vec2(2.73, 7.17)) - 0.5) * fog.noise.z;
    float grainOpacity = abs(grain) * 0.34;
    float alpha = opacity + (1.0 - opacity) * grainOpacity;
    vec3 color = (tint * max(0.0, value + grain * 0.34) + scatter) * opacity;
    color += vec3(max(grain, 0.0) * 0.11 * (1.0 - opacity));
    // Show the relit world in the settings pane without the game's HUD and
    // its final display filters. The gameplay pass blends into its HDR target.
    layer = preview ? vec4(clamp(sample0.rgb * (1.0 - alpha) + color, 0.0, 1.0), 1.0)
                    : vec4(color, alpha);
}
