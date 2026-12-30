#pragma once

#include "liquid-glass.h"

namespace lume_materials {

// Frosted controls and panels share one optical material and desktop scene.
constexpr char kFrostedGlassPixelShader[] = R"(
Texture2D desktopTexture : register(t0);
SamplerState linearClamp : register(s0);
cbuffer GlassConstants : register(b0) {
  float2 surfaceOrigin;
  float2 surfaceSize;
  float2 outputOrigin;
  float2 outputSize;
  float2 lensOrigin;
  float2 lensSize;
  float4 effect;
  float2 sampleBoundsMin;
  float2 sampleBoundsMax;
  float4 interaction;
  float4 motion;
  float4 readability;
  float4 optical;
};

float2 clampSampleUv(float2 uv) {
  float2 minimum = (sampleBoundsMin - outputOrigin) / outputSize;
  float2 maximum = (sampleBoundsMax - outputOrigin) / outputSize;
  return clamp(uv, minimum, maximum);
}

float2 sampleUv(float2 samplePoint) {
  return clampSampleUv((samplePoint - outputOrigin) / outputSize);
}

float3 knownColor(float2 samplePoint, float3 fallback) {
  float4 tap = desktopTexture.SampleLevel(linearClamp, sampleUv(samplePoint), 0);
  return lerp(fallback, tap.rgb / max(tap.a, 0.0001), saturate(tap.a));
}

// The wallpaper's colour around a point: a coarse mip level of the scene, read
// over a 5 x 5 grid drawn part of the way towards the pane's middle, so a widget takes
// one colour and a long Dock still follows what lies behind it. Every distance
// is in screen pixels. The scene texture follows the lens, so its size and
// origin change while a Dock magnifies; a level or reach taken from that size
// made the colour jump on every such change.
float3 ambientColor(float2 samplePoint, float3 fallback) {
  float dpi = max(effect.w, 0.5);
  float level = log2(40.0 * dpi);
  float2 middle = samplePoint
      + clamp(lensOrigin + lensSize * 0.5 - samplePoint, -200.0 * dpi, 200.0 * dpi) * 0.6;
  static const float ambientWeights[5] = {1.0, 2.0, 2.0, 2.0, 1.0};
  float4 sum = 0.0;
  [unroll] for (int y = 0; y < 5; ++y) {
    [unroll] for (int x = 0; x < 5; ++x) {
      float2 tap = middle + float2(x - 2, y - 2) * 80.0 * dpi;
      sum += desktopTexture.SampleLevel(linearClamp, sampleUv(tap), level)
          * ambientWeights[x] * ambientWeights[y];
    }
  }
  if (sum.a < 0.0001) return fallback;
  return sum.rgb / sum.a;
}

// The colour of 磨砂玻璃: the blurred backdrop pulled towards the wallpaper's
// own colour, a little richer and lighter, never so light that white text is
// lost. frost: colour pick-up, blur, brightness, each 0..1.
float3 frostTone(float3 soft, float3 ambient, float3 frost) {
  static const float3 lumaWeights = float3(0.299, 0.587, 0.114);
  float3 color = lerp(soft, ambient, frost.x * 0.85);
  float luma = dot(color, lumaWeights);
  color = max(luma + (color - luma) * (1.0 + 0.45 * frost.x), 0.0);
  color = lerp(color, float3(1.0, 1.0, 1.0), 0.14) * lerp(0.62, 1.18, frost.z);
  float ceiling = lerp(0.46, 0.82, frost.z);
  return color * min(1.0, ceiling / max(dot(color, lumaWeights), 0.001));
}

float roundedDistance(float2 p, float2 halfSize, float radius) {
  float2 q = abs(p) - halfSize + radius;
  return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
}
float islandDistance(float2 p,float2 size,float shoulder,float radius) {
  float bounds=max(max(-p.x,p.x-size.x),max(-p.y,p.y-size.y));
  if(p.y<shoulder)
    return max(bounds,shoulder-length(float2(min(p.x,size.x-p.x),p.y-shoulder)));
  if(p.y>size.y-radius) {
    if(p.x<shoulder+radius)return max(bounds,length(p-float2(shoulder+radius,size.y-radius))-radius);
    if(p.x>size.x-shoulder-radius)return max(bounds,length(p-float2(size.x-shoulder-radius,size.y-radius))-radius);
  }
  return max(bounds,max(shoulder-p.x,p.x-size.x+shoulder));
}
float islandMorphDistance(float2 p,float2 size,float shoulder,float radius,float capsuleRadius,float mix) {
  return lerp(roundedDistance(p-size*.5,size*.5,capsuleRadius),islandDistance(p,size,shoulder,radius),mix);
}
float islandCoverage(float2 p,float2 size,float shoulder,float radius,float capsuleRadius,float mix,float distance) {
  if(abs(distance)>=.708)return distance<0?1:0;
  float coverage=0;
  [unroll]for(int y=0;y<8;++y)[unroll]for(int x=0;x<8;++x)
    coverage+=islandMorphDistance(p+(float2(x,y)+.5)/8-.5,size,shoulder,radius,capsuleRadius,mix)<=0?1:0;
  return coverage/64;
}
float roundedPixelCoverage(float2 p, float2 halfSize, float radius, float distance) {
  // Actual coverage of one physical pixel, matching the shared liquid pane.
  // Work is limited to the boundary; no supersized offscreen surface.
  [branch] if (abs(distance) >= 0.708) return distance < 0.0 ? 1.0 : 0.0;
  float coverage = 0.0;
  [unroll] for (int y = 0; y < 8; ++y) {
    [unroll] for (int x = 0; x < 8; ++x) {
      float2 offset = (float2(x, y) + 0.5) / 8.0 - 0.5;
      coverage += roundedDistance(p + offset, halfSize, radius) <= 0.0 ? 1.0 : 0.0;
    }
  }
  return coverage / 64.0;
}

float annularPixelCoverage(float2 p, float innerRadius, float outerRadius, float distance) {
  [branch] if (abs(distance) >= 0.708) return distance < 0.0 ? 1.0 : 0.0;
  float coverage = 0.0;
  [unroll] for (int y = 0; y < 8; ++y) {
    [unroll] for (int x = 0; x < 8; ++x) {
      float2 offset = (float2(x, y) + 0.5) / 8.0 - 0.5;
      float radial = length(p + offset);
      coverage += radial >= innerRadius && radial <= outerRadius ? 1.0 : 0.0;
    }
  }
  return coverage / 64.0;
}
float4 main(float4 position : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET {
  float2 screenPoint = surfaceOrigin + uv * surfaceSize;
  float2 p = screenPoint - lensOrigin - lensSize * 0.5;
  float dpi = max(effect.w, 0.5);
  bool pane = effect.x < 0.0;
  // Panel dimensions must not stretch the control's contiguous blur kernel.
  float scale = effect.z < 0.0 ? dpi
      : dpi * clamp(min(lensSize.x, lensSize.y) / (36.0 * dpi), 0.75, 1.5);
  float radius = min(lensSize.x, lensSize.y) * 0.5;
  float radial = length(p);
  float inside = radius - radial;
  float shadowDistance = length(p - float2(0.5, 1.4) * scale) - radius;
  float2 direction = p / max(radial, 0.001);
  // Negative effect.z carries a panel corner radius; circles retain their exact path.
  if (effect.z < 0.0) {
    float2 halfSize = lensSize * 0.5;
    float cornerRadius = min(-effect.z, radius);
    inside = -roundedDistance(p, halfSize, cornerRadius);
    shadowDistance = roundedDistance(p - float2(0.5, 1.4) * scale, halfSize, cornerRadius);
    float2 q = abs(p) - halfSize + cornerRadius;
    float2 corner = max(q, 0.0);
    float cornerLength = length(corner);
    direction = cornerLength > 0.001 ? sign(p) * corner / cornerLength
        : q.x > q.y ? float2(sign(p.x), 0.0) : float2(0.0, sign(p.y));
  }
  float mask = roundedPixelCoverage(p, effect.z < 0.0 ? lensSize * 0.5 : float2(radius, radius),
      effect.z < 0.0 ? min(-effect.z, radius) : radius, -inside);
  if(optical.y<-.5) {
    float2 islandPoint=p+lensSize*.5;
    float shoulder=min(10*dpi,lensSize.y*.25),bottomRadius=min(28*dpi,lensSize.y*.25);
    float mix=saturate(-optical.y-1),capsuleRadius=min(-effect.z,radius);
    float distance=islandMorphDistance(islandPoint,lensSize,shoulder,bottomRadius,capsuleRadius,mix);
    inside=-distance;
    mask=islandCoverage(islandPoint,lensSize,shoulder,bottomRadius,capsuleRadius,mix,distance);
  }
  if (optical.x > 0.0) {
    float outerRadius = radius - 8.0 * dpi;
    inside = min(outerRadius - radial, radial - optical.x);
    if (radial < optical.x - 0.708) return float4(0, 0, 0, 0);
    mask = annularPixelCoverage(p, optical.x, outerRadius, -inside);
    direction = p / max(radial, 0.001) * (radial < (outerRadius + optical.x) * 0.5 ? -1.0 : 1.0);
  }
  float shadow = exp(-max(shadowDistance, 0.0) / (1.9 * scale)) * 0.17
      * smoothstep(-0.65, 0.8, p.y / radius) * (1.0 - mask);
  if(optical.y<-.5)shadow=0;
  if (optical.x > 0.0) shadow = 0.0;
  if (mask <= 0.0) return float4(0, 0, 0, shadow);
  float edge = 1.0 - smoothstep(0.0, 6.5 * scale, inside);
  float2 samplePoint = pane ? screenPoint : screenPoint + direction * edge * 2.8 * scale;
  // Contiguous bilinear Gaussian taps prevent fine desktop detail from
  // aliasing into separate bands while the small lens moves.
  float4 sum = 0.0;
  // The Dock and launchpad (profile 3) blur much more broadly, like a macOS
  // dock: only soft colour fields of the wallpaper remain.
  bool dockPane = pane && optical.y >= 2.5;
  float spread = dockPane ? 3.0 : 1.0;
  // motion carries the three controls of 磨砂玻璃 (pick-up, blur, brightness)
  // and 1; all zero for the overlays of a liquid glass, which keep the
  // earlier frost.
  bool tinted = motion.w > 0.5;
  if (tinted) spread = max(spread, lerp(1.0, 6.0, motion.y));
  static const float weights[9] = {0.0474670, 0.0894924, 0.1388139, 0.1771513, 0.0941508,
      0.1771513, 0.1388139, 0.0894924, 0.0474670};
  static const float offsets[9] = {-7.408452, -5.432513, -3.456897, -1.481490, 0.0,
      1.481490, 3.456897, 5.432513, 7.408452};
  // At spread 1 the taps lie about 2 px apart. Spread wider, read a mip level
  // that far down, so each tap already averages its gap instead of picking
  // single pixels of fine detail (which showed as grain).
  float level = dockPane || tinted ? log2(max(spread * scale * 1.98, 1.0)) : 0.0;
  [unroll] for (int y = 0; y < 9; ++y) {
    [unroll] for (int x = 0; x < 9; ++x) {
      float2 tap = samplePoint + float2(offsets[x], offsets[y]) * scale * spread;
      sum += desktopTexture.SampleLevel(linearClamp, sampleUv(tap), level) * weights[x] * weights[y];
    }
  }
  if (sum.a < 0.0001) return float4(0, 0, 0, 0);
  float3 soft = sum.rgb / sum.a;
  if (tinted) soft = frostTone(soft, ambientColor(screenPoint, soft), motion.xyz);
  if (pane) {
    // Two frost families:
    //  - profiles 0-2 (desktop widgets, calendar editors, their inner panels and
    //    the launchpad) scale the blurred backdrop, so the pane keeps the
    //    wallpaper's hue instead of turning neutral grey.
    //  - profile 3 is the Dock: wider kernel, slight lift, brighter rim.
    // Profile 4 is reserved (see glass-scene.h SetBackdropScale).
    float paneBorder = 1.0 - smoothstep(0.0, 1.25 * dpi, inside);
    float3 color;
    [branch] if (optical.y >= 2.5) {
      color = tinted ? soft * 0.92 : soft * 0.486 + 0.045;
      float sheen = (1.0 - smoothstep(0.0, 14.0 * dpi, p.y + lensSize.y * 0.5)) * 0.05;
      color += sheen;
      color = lerp(color, float3(1.0, 1.0, 1.0), paneBorder * 0.28);
      float dockAlpha = mask * saturate(sum.a);
      return float4(saturate(color) * dockAlpha, dockAlpha + shadow * (1.0 - dockAlpha));
    } else {
      // Scale the backdrop, never add to it: an additive lift compresses the
      // channel differences and turns a blue wallpaper into neutral grey.
      color = tinted ? soft : soft * 0.58;
    }
    // 磨砂玻璃: a touch lighter towards the top, and a thin bright rim that is
    // strongest along the top edge.
    float topness = saturate(0.5 - p.y / max(lensSize.y, 1.0));
    if (tinted) color *= 0.97 + 0.06 * topness;
    color = lerp(color, float3(1.0, 1.0, 1.0), paneBorder * (tinted ? 0.20 + 0.16 * topness : 0.10));
    float alpha = mask * saturate(sum.a);
    return float4(saturate(color) * alpha, alpha + shadow * (1.0 - alpha));
  }
  // Profile 3 (Dock, launchpad): no colour fringe or lower shade band at the rim.
  float softEdge = step(2.5, optical.y);
  float2 dispersion = direction * (0.65 * scale * edge) * (1.0 - 0.85 * softEdge);
  float3 refracted = float3(knownColor(samplePoint + dispersion, soft).r,
      knownColor(samplePoint, soft).g, knownColor(samplePoint - dispersion, soft).b);
  float3 color = lerp(soft, refracted, edge * 0.32 * (1.0 - 0.6 * softEdge) * (tinted ? 0.0 : 1.0));
  // Overlay panels (widget inner cards, calendar editors, the launchpad's
  // search field) sit one step lighter than their pane. A small white mix keeps
  // the hue; a flat grey base would desaturate them the same way.
  color = lerp(color, float3(1.0, 1.0, 1.0), 0.08);
  float key = pow(saturate(dot(direction, normalize(float2(-0.55, -0.83)))), 2.0);
  float fill = pow(saturate(dot(direction, normalize(float2(0.65, 0.76)))), 5.0);
  float inset = max(inside, 0.0) / scale;
  float rim = exp(-pow((inset - 0.75) / 0.55, 2.0));
  float halo = exp(-pow(inset / 2.8, 2.0));
  float lower = saturate(dot(direction, normalize(float2(0.45, 0.9))));
  color *= 1.0 - lower * exp(-pow((inset - 2.4) / 1.5, 2.0)) * 0.15 * (1.0 - 0.7 * softEdge);
  float environmentLight = dot(soft, float3(0.299, 0.587, 0.114));
  color += (rim * (0.025 + key * 0.52 + fill * 0.25) + halo * key * 0.08)
      * (0.75 + environmentLight * 0.5);
  float alpha = mask * saturate(sum.a);
  return float4(saturate(color) * alpha, alpha + shadow * (1.0 - alpha));
}
)";

inline constexpr MaterialDefinition kFrostedGlassMaterial = {
  "frosted-glass",
  kLiquidGlassVertexShader,
  kFrostedGlassPixelShader,
};

}  // namespace lume_materials
