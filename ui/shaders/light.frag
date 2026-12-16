#version 450
#extension GL_GOOGLE_include_directive : require
#include "raven_effect.glsl"

// The working screen's light (src/ui/living_light.cpp). A wide, faint glow takes fewer steps than a
// screen has, so it breaks into rings; a grain finer than one step, different at every pixel, hides them.
//   color2.r  0: a halo around a rounded rectangle, params = its x, y, width, height as
//                fractions of the effect's size;
//             1: a light that starts at the left edge and dies to the right, params.x = how far it has come
//   color2.g  the height of the whole effect in logical units, over 2048 (a colour holds 0 to 1 only)
//   color.a   its strength

float grain(vec2 p) { return fract(52.9829189 * fract(dot(floor(p), vec2(0.06711056, 0.00583715)))); }

vec4 raven_effect(RavenEffect fx) {
    float light;
    if (fx.color2.r < 0.5) {
        float unit = fx.size.y / max(fx.color2.g * 2048.0, 1.0);   // pixels in a logical unit
        vec2 half_size = fx.params.zw * 0.5 * fx.size, centre = fx.params.xy * fx.size + half_size;
        vec2 q = abs(fx.pixel - centre) - half_size + 14.0 * unit;
        float d = max(0.0, length(max(q, 0.0)) - 14.0 * unit) / unit;
        light = 0.46 * exp(-d * d / 2600.0) + 0.54 * exp(-d / 105.0);
        // It leans upward, toward the conversation, and is gone before the edges of the chat.
        vec2 edge = min(fx.uv, 1.0 - fx.uv);
        light *= smoothstep(0.0, 0.07, edge.x) * smoothstep(0.0, 0.10, fx.uv.y);
    } else {
        float reach = max(fx.params.x, 0.001), x = fx.uv.x / reach;
        light = x >= 1.0 ? 0.0 : pow(1.0 - x, 1.5);
    }
    float a = fx.color.a * light;
    if (a <= 0.0004) return vec4(0.0);
    a += (grain(fx.screen) - 0.5) * 2.2 / 255.0;
    return vec4(fx.color.rgb, clamp(a, 0.0, 1.0));
}
