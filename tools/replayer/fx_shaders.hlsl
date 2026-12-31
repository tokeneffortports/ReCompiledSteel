// The impact effect of move mods (2026-12-31, docs/moves.md: impact, closeup):
// a pass over the finished picture, only run while one plays. ps_mask marks
// the robots from the scene's depth, ps_main draws the picture again with a
// close-up, bent space, cracks, ink-drawing frames and black lightning.
// Build: tools/replayer/build_present_shaders.sh (DXC -> present_spv.h).
struct VSOut {
  float4 pos : SV_Position;
  float2 uv : TEXCOORD0;
};
Texture2D src : register(t0);          // the picture
Texture2D aux : register(t1);          // ps_mask: depth, ps_main: ps_mask's output
SamplerState smp : register(s2);
struct Push {
  float2 size;                         // pixels of the frame area
  float2 at;                           // where the blow lands, 0..1
  float2 centre;                       // close-up: the middle of what is shown
  float zoom;                          // 1 = none
  float time;                          // seconds since the blow
  float ink;                           // 0..1
  float style;                         // 0 black on white, 1 white on black, 2 black on the colour
  float bolts, warp, cracks, gloom;    // 0..1 each
  float seed;                          // changes several times a second
  float r, g, b;                       // the glow around the black
  float aspect;                        // width / height
  float near_z, far_z, tan_y;          // the game's camera
  float has_mask;
  float eyes;                          // close-up: how much the eyes glow
  float2 face;                         // and where the face is
};
[[vk::push_constant]] Push pc;

VSOut vs_main(uint id : SV_VertexID) {
  VSOut o;
  o.uv = float2((id << 1) & 2, id & 2);
  o.pos = float4(o.uv * 2.0 - 1.0, 0.0, 1.0);
  return o;
}

float Hash(float n) { return frac(sin(n * 127.1 + 3.7) * 43758.5453); }
float Hash2(float2 p) { return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453); }
// straight lines between random heights: jagged, not wavy
float Jag(float x) { return lerp(Hash(floor(x)), Hash(floor(x) + 1.0), frac(x)) * 2.0 - 1.0; }
float Noise(float2 p) {
  const float2 i = floor(p), f = frac(p), u = f * f * (3.0 - 2.0 * f);
  return lerp(lerp(Hash2(i), Hash2(i + float2(1, 0)), u.x), lerp(Hash2(i + float2(0, 1)), Hash2(i + float2(1, 1)), u.x), u.y);
}
float Luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }

float LinearZ(int2 p) {
  const float d = aux.Load(int3(clamp(p, int2(0, 0), int2(pc.size) - 1), 0)).r;
  return pc.near_z * pc.far_z / (pc.far_z - d * (pc.far_z - pc.near_z));
}
float3 View(int2 p) {
  const float z = LinearZ(p);
  const float2 ndc = (float2(p) + 0.5) / pc.size * 2.0 - 1.0;
  return float3(ndc.x * z * pc.tan_y * pc.aspect, -ndc.y * z * pc.tan_y, z);
}

// 1 on whatever stands as near as the blow, 0 on the ground and behind it.
float4 ps_mask(VSOut i) : SV_Target {
  const int2 p = int2(i.pos.xy), c = int2(pc.at * pc.size), s = int2(pc.size.y * 0.04, 0);
  const float z0 = min(min(LinearZ(c), min(LinearZ(c + s), LinearZ(c - s))), min(LinearZ(c + s.yx), LinearZ(c - s.yx)));
  const float3 P = View(p);
  if (P.z > z0 * 1.55) return 0.0;
  const float3 N = normalize(cross(View(p + int2(0, 2)) - P, View(p + int2(2, 0)) - P) + 1e-6);
  return abs(N.y) > 0.93 && i.uv.y > 0.55 ? 0.0 : 1.0;
}

float3 Picture(float2 uv) { return src.SampleLevel(smp, uv, 0).rgb; }

// One jagged arc from the blow: x = how much black core, y = how much glow.
float2 Bolt(float2 d, float angle, float start, float reach, float n) {
  const float2 dir = float2(cos(angle), sin(angle));
  const float t = dot(d, dir) - start, q = dot(d, float2(-dir.y, dir.x));
  if (t < 0.0 || t > reach) return 0.0;
  const float k = t / reach;
  const float bend = (Jag(t * 11.0 + n * 7.0) * 0.055 + Jag(t * 31.0 + n * 13.0) * 0.022) * smoothstep(0.0, 0.15, t + start * 0.2);
  const float dist = abs(q - bend);
  const float width = 0.0095 * (1.0 - k * 0.85);
  return float2(1.0 - smoothstep(width * 0.75, width, dist),
                (exp(-max(dist - width, 0.0) * 170.0) + 0.35 * exp(-max(dist - width, 0.0) * 34.0)) * (1.0 - k * k));
}

float4 ps_main(VSOut i) : SV_Target {
  const float3 glow = float3(pc.r, pc.g, pc.b);
  const float2 at = (pc.at - pc.centre) * pc.zoom + 0.5;
  const float2 shape = float2(pc.aspect, 1.0);
  const float2 d = (i.uv - at) * shape;
  const float r = max(length(d), 1e-4), a = atan2(d.y, d.x);
  float2 move = 0.0;
  // Space bends: a swirl at the blow and a ring that runs outwards.
  const float swirl = pc.warp * 1.9 * exp(-r * r * 26.0);
  const float cs = cos(swirl), sn = sin(swirl);
  move += float2(d.x * cs - d.y * sn, d.x * sn + d.y * cs) - d;
  const float ring = (r - pc.time * 1.9) / 0.06;
  move -= d / r * exp(-ring * ring) * 0.055 * pc.warp;
  // ... and breaks: shards between spokes and broken circles, each a little off.
  float line_dark = 0.0, line_light = 0.0;
  const float broken = 0.16 + 0.62 * saturate(pc.time * 9.0);
  if (pc.cracks > 0.0 && r < broken) {
    const float kSpokes = 15.0;
    const float turn = a / 6.2831853 * kSpokes + Jag(r * 9.0 + 5.0) * 0.32 + 40.0;
    const float spoke = fmod(floor(turn), kSpokes), side = frac(turn);
    const float rise = log(r / 0.045) / 0.62 + Hash(spoke + 3.0) * 1.3 + (side - 0.5) * (Hash(spoke + 9.0) - 0.5) * 1.6;
    const float shard = floor(rise), rung = frac(rise);
    const float fade = pc.cracks * smoothstep(broken, broken * 0.55, r);
    move += (float2(Hash(spoke * 7.0 + shard), Hash(spoke * 3.0 + shard * 5.0 + 1.0)) - 0.5) * 0.05 * fade * smoothstep(0.02, 0.2, r);
    const float to_spoke = min(side, 1.0 - side) * 6.2831853 / kSpokes * r;
    const float to_rung = min(rung, 1.0 - rung) * 0.62 * r;
    const float has = step(0.45, Hash(spoke * 11.0 + floor(rise + 0.5)));
    const float gap = min(to_spoke, has > 0.0 ? to_rung : 1.0);
    line_dark = (1.0 - smoothstep(0.0012, 0.0045, gap)) * fade;
    line_light = (1.0 - smoothstep(0.0004, 0.0016, gap)) * fade;
  }
  const float2 uv = saturate(pc.centre + (i.uv + move / shape - 0.5) / pc.zoom);
  float3 c = Picture(uv);
  const float body = pc.has_mask > 0.0 ? aux.SampleLevel(smp, uv, 0).r : 0.0;

  if (pc.gloom > 0.0) {   // colour and light drain away, most of all behind the robots
    const float l = Luma(c);
    // what burns stays lit: sparks, lamps, eyes
    c = lerp(c, max(lerp(l * 0.30, c, 0.35) * lerp(0.20, 0.85, body), pow(saturate(c), 3.4)), pc.gloom);
    c += glow * 0.35 * pc.gloom * exp(-r * 5.0) * (0.6 + 0.4 * Noise(float2(a * 3.0, r * 9.0 - pc.time * 14.0)));
  }

  if (pc.zoom > 1.0) {   // the face: whatever has a strong colour there glows
    const float near_face = pc.eyes * exp(-pow(length((i.uv - (pc.face - pc.centre) * pc.zoom - 0.5) * shape) * 3.6 / pc.zoom * 2.0, 2.0));
    const float2 px = pc.zoom * 0.0022 / shape;
    float3 halo = 0.0;
    [unroll] for (int s = 0; s < 12; ++s) {
      const float3 v = Picture(uv + float2(cos(s * 0.5236), sin(s * 0.5236)) * px * (1.0 + (s % 3) * 1.6) / pc.zoom * 2.0);
      halo += v * smoothstep(0.30, 0.60, max(v.r, max(v.g, v.b)) - min(v.r, min(v.g, v.b)));
    }
    const float own = smoothstep(0.30, 0.60, max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b)));
    c += (halo / 12.0 * 2.2 + c * own * 1.4) * near_face;
  }

  if (pc.ink > 0.0) {
    // A drawing: the outline wobbles from one frame to the next.
    const float2 px = 1.0 / float2(720.0 * pc.aspect, 720.0);
    const float2 wob = uv + (float2(Noise(uv * shape * 60.0 + pc.seed * 31.0), Noise(uv * shape * 60.0 + pc.seed * 57.0 + 9.0)) - 0.5) * 7.0 * px;
    float l = 0.0;
    [unroll] for (int s = 0; s < 8; ++s) l += Luma(Picture(wob + float2(cos(s * 0.7854), sin(s * 0.7854)) * px * (s & 1 ? 3.6 : 1.8)));
    l /= 8.0;
    const float2 e = px * 2.2;
    const float gx = Luma(Picture(wob + float2(e.x, 0))) - Luma(Picture(wob - float2(e.x, 0)));
    const float gy = Luma(Picture(wob + float2(0, e.y))) - Luma(Picture(wob - float2(0, e.y)));
    const float edge = smoothstep(0.10, 0.22, abs(gx) + abs(gy));
    float m = body, rim = 0.0;
    if (pc.has_mask > 0.0) {
      m = 0.0;
      float lo = 1.0, hi = 0.0;
      [unroll] for (int s = 0; s < 8; ++s) {
        const float v = aux.SampleLevel(smp, wob + float2(cos(s * 0.7854), sin(s * 0.7854)) * px * 3.4, 0).r;
        m += v / 8.0; lo = min(lo, v); hi = max(hi, v);
      }
      m = smoothstep(0.4, 0.6, m);
      rim = smoothstep(0.35, 0.65, hi - lo);
    } else {
      m = 1.0 - smoothstep(0.30, 0.36, l);
    }
    // speed lines towards the blow, thick and thin like brush strokes
    const float n = a * 34.0 + pc.seed * 17.0;
    const float stroke = Hash(floor(n)), across = abs(frac(n) - 0.5) * 2.0;
    const float from = 0.24 + 0.55 * Hash(floor(n) + 71.0);
    const float width = saturate((r - from) * 1.9) * (0.55 + 0.45 * Noise(float2(floor(n), r * 26.0)));
    const float lines = stroke > 0.42 ? step(across, width) : 0.0;
    const float shine = smoothstep(0.50, 0.56, l);
    float3 ink;
    if (pc.style < 0.5) {
      const float dark = max(m * (1.0 - shine), (1.0 - m) * lines);
      ink = lerp(float3(1, 1, 1), 0.0, max(dark, rim));
    } else if (pc.style < 1.5) {
      ink = lerp(glow * lines * 0.85, float3(1, 1, 1) * max(shine, edge * 0.9), m);
      ink = lerp(ink, float3(1, 1, 1), rim);
    } else {
      ink = lerp(lerp(glow, glow * 0.25, lines), glow * 1.0 * shine + edge * shine, m);
      ink = lerp(ink, 0.0, rim);
    }
    c = lerp(c, ink, pc.ink);
  }

  c = lerp(c, 0.0, line_dark * 0.75);
  c = lerp(c, glow * 0.6 + 0.4, line_light);

  if (pc.bolts > 0.0) {
    float core = 0.0, light = 0.0;
    [unroll] for (int k = 0; k < 9; ++k) {
      const float n = k * 5.0 + pc.seed * 91.0;
      const float angle = (k + Hash(n) * 0.9) * 0.6981317;
      const float reach = (0.28 + 0.62 * Hash(n + 1.0)) * (0.35 + 0.65 * pc.bolts);
      float2 b = Bolt(d, angle, 0.0, reach, n);
      core = max(core, b.x); light = max(light, b.y);
      if ((k % 2) == 0) {   // a fork
        const float from = reach * 0.35;
        const float2 o = float2(cos(angle), sin(angle)) * from +
                         float2(-sin(angle), cos(angle)) * (Jag(from * 11.0 + n * 7.0) * 0.055 + Jag(from * 31.0 + n * 13.0) * 0.022);
        b = Bolt(d - o, angle + (Hash(n + 2.0) - 0.5) * 1.8, 0.0, reach * 0.5, n + 3.0);
        core = max(core, b.x); light = max(light, b.y);
      }
    }
    const float show = saturate(pc.bolts * 1.6);
    c = lerp(c, glow, saturate(light) * show);
    c += glow * light * show * 0.35;
    // the blow itself: a black star in a burning ring
    const float star = 0.035 + 0.03 * Jag(a * 5.0 + pc.seed * 40.0);
    c = lerp(c, lerp(glow, float3(1, 0.9, 0.85), exp(-abs(r - star) * 60.0)), exp(-max(r - star, 0.0) * 26.0) * show);
    core = max(core, 1.0 - smoothstep(star * 0.8, star, r));
    c = lerp(c, 0.0, core * show);
  }
  return float4(saturate(c), 1.0);
}
