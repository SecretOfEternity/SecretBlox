// SecretBlox Vulkan layer: shared declarations for all compute passes (the same maths as the Windows version)
#version 450
layout(local_size_x = 8, local_size_y = 8) in;
layout(set = 0, binding = 0) uniform sampler2D t0;
layout(set = 0, binding = 1) uniform sampler2D t1;
layout(set = 0, binding = 2) uniform sampler2D t2;
layout(set = 0, binding = 3) uniform sampler2D t3;
layout(push_constant) uniform PC {
    vec2 srcSize; vec2 dstSize;
    float amount; float maxLen; float lambda; float seed;
    float level; float bgr; float pad0; float pad1;
} pc;
ivec2 Pix() { return ivec2(gl_GlobalInvocationID.xy); }
bool Outside(ivec2 p) { return p.x >= int(pc.dstSize.x) || p.y >= int(pc.dstSize.y); }
float LoadL(sampler2D t, ivec2 p) { return texelFetch(t, clamp(p, ivec2(0), ivec2(pc.srcSize) - 1), 0).r; }
vec2 LoadM(ivec2 p) { return texelFetch(t0, clamp(p, ivec2(0), ivec2(pc.srcSize) - 1), 0).xy; }
float Sad5(float c[25], ivec2 p, ivec2 d) {
    float s = 0.0;
    for (int j = 0; j < 25; j++) s += abs(c[j] - LoadL(t1, p + ivec2(j % 5 - 2, j / 5 - 2) - d));
    return s;
}
// luma between texels (bilinear by hand: 32-bit float images need not be filterable)
float LoadLF(sampler2D t, vec2 q) {
    vec2 f = floor(q), a = q - f;
    ivec2 i = ivec2(f);
    return mix(mix(LoadL(t, i), LoadL(t, i + ivec2(1, 0)), a.x), mix(LoadL(t, i + ivec2(0, 1)), LoadL(t, i + ivec2(1, 1)), a.x), a.y);
}
float Sad3F(float c[9], ivec2 p, vec2 d) {
    float s = 0.0;
    for (int j = 0; j < 9; j++) s += abs(c[j] - LoadLF(t1, vec2(p + ivec2(j % 3 - 1, j / 3 - 1)) - d));
    return s;
}
float Sad3(float c[9], ivec2 p, ivec2 d) {
    float s = 0.0;
    for (int j = 0; j < 9; j++) s += abs(c[j] - LoadL(t1, p + ivec2(j % 3 - 1, j / 3 - 1) - d));
    return s;
}
ivec2 PredictedAt(ivec2 q) {
    ivec2 sz = textureSize(t2, 0);
    q = clamp(q, ivec2(0), sz - 1);
    return ivec2(round(texelFetch(t2, q, 0).xy * 2.0));
}
ivec2 Predicted(ivec2 p) { return PredictedAt(p / 2); }
// The camera's overall motion carried down the pyramid in .zw of the motion textures (full-size pixels, already
// scaled by its confidence), at this level's size. Penalties are measured from it, so repetitive textures and flat
// areas follow the camera; zero when there is no clear overall motion (then penalties are measured from pred).
vec2 GlobalHere(ivec2 p) {
    ivec2 sz = textureSize(t2, 0);
    return texelFetch(t2, clamp(p / 2, ivec2(0), sz - 1), 0).zw / (4.0 * pc.level);
}
ivec2 Temporal(ivec2 p) {
    ivec2 sz = textureSize(t3, 0);
    ivec2 q = clamp(ivec2((vec2(p) + 0.5) * pc.level), ivec2(0), sz - 1);
    return ivec2(round(texelFetch(t3, q, 0).xy / pc.level));
}
float Contrast(float c[25], int n) {
    float m = 0.0;
    for (int j = 0; j < n; j++) m += c[j];
    m /= float(n);
    float s = 0.0;
    for (int k = 0; k < n; k++) s += abs(c[k] - m);
    return s / float(n);
}
