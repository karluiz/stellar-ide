#version 450
#extension GL_GOOGLE_include_directive : require
#include "raven_effect.glsl"

// The opening (src/ui/splash.cpp): a fall into Gargantua, through its horizon into a lattice of
// threads of light, which goes flat into a grid as the interface arrives under it.
//   params.x  seconds since the fall began          params.y  how much the picture trembles
//   params.z  how far the interface has arrived      params.w  a clock that keeps running (the disc turns by it)
//   color     four numbers drawn for this fall: where it comes in from, how the disc leans and what
//             colour it is, the sky, and which way the lattice turns
//   color2.xy the pointer, 0..1 across the window: it steers the view
// The hole is the light's own path: each ray is bent step by step as gravity bends it, so the disc
// is seen over and under the hole at once.
// What the opening gives (splash.cpp), set from the look before anything is drawn.
vec2 uRes; float uT; float uClock; vec4 uSeed; vec2 uMouse; float uShake; float uLand;
const float FALL = 2.4;      // the fall ends at the horizon
const float TESS = 2.4;      // and the lattice begins there
const float FOLD = 3.7;      // the lattice folds flat
float hash(vec3 p){ p = fract(p*vec3(0.1031,0.1030,0.0973)); p += dot(p, p.yxz+33.33); return fract((p.x+p.y)*p.z); }
float hash2(vec2 p){ return hash(vec3(p, 7.3)); }
float noise(vec2 p){ vec2 i=floor(p), f=fract(p); f=f*f*(3.0-2.0*f);
  return mix(mix(hash2(i),hash2(i+vec2(1,0)),f.x), mix(hash2(i+vec2(0,1)),hash2(i+vec2(1,1)),f.x), f.y); }
mat2 rot(float a){ float c=cos(a), s=sin(a); return mat2(c,-s,s,c); }

vec3 stars(vec3 d){
  vec3 col = vec3(0.0);
  for(int k=0;k<2;k++){
    float sc = k==0 ? 42.0 : 90.0;
    vec3 q = d*sc + uSeed.z*50.0; vec3 id = floor(q); vec3 f = fract(q)-0.5;
    float h = hash(id);
    float s = smoothstep(0.32, 0.0, length(f + (vec3(hash(id+1.0),hash(id+2.0),hash(id+3.0))-0.5)*0.5));
    col += step(0.93, h) * s*s * mix(vec3(0.75,0.85,1.0), vec3(1.0,0.9,0.75), hash(id+5.0)) * (k==0 ? 1.4 : 0.7);
  }
  float band = noise(d.xz*3.0 + d.y*2.0 + uSeed.z*9.0);
  col += vec3(0.05,0.06,0.09) * smoothstep(0.45, 0.95, band) * smoothstep(0.6, 0.0, abs(d.y + 0.3*sin(d.x*2.0)));
  return col;
}

vec3 hole(vec2 uv){
  float x = clamp(uT/FALL, 0.0, 1.0);
  float camR = 1.3 + 17.0*(1.0 - pow(x, 1.7));   // a fall: slow at first, and the last of it is a plunge
  float yaw = uSeed.x*6.2831 + uT*0.22 + uMouse.x*0.7;
  float pitch = 0.05 + uSeed.y*0.26 + uMouse.y*0.3 + 0.10*x;
  vec3 ro = camR*vec3(cos(pitch)*sin(yaw), sin(pitch), cos(pitch)*cos(yaw));
  vec3 fw = normalize(-ro), rt = normalize(cross(vec3(0,1,0), fw)), up = cross(fw, rt);
  uv = rot((uSeed.w-0.5)*0.9 + x*0.5) * uv;
  vec3 v = normalize(fw*(1.3 - 0.62*x*x) + uv.x*rt + uv.y*up);   // (the view widens as the speed grows)
  vec3 p = ro;
  vec3 hv = cross(p, v); float h2 = dot(hv, hv);
  vec3 col = vec3(0.0); float left = 1.0; bool fell = false;
  vec3 warm = mix(vec3(1.0,0.62,0.28), vec3(0.62,0.78,1.0), smoothstep(0.72, 1.0, uSeed.w));
  for(int i=0;i<120;i++){
    float r2 = dot(p,p); float r = sqrt(r2);
    if(r2 < 1.0){ fell = true; break; }
    if(r2 > 1200.0) break;
    float dt = clamp(0.09*r, 0.025, 0.9);
    vec3 pn = p + v*dt;
    v += -1.5*h2*p/(r2*r2*r) * dt;
    if(p.y*pn.y < 0.0){
      vec3 c = mix(p, pn, p.y/(p.y-pn.y)); float rr = length(c.xz);
      if(rr > 2.6 && rr < 12.0){
        float u = (rr-2.6)/9.4;
        // (turned by its own orbit, faster near the hole, and read without an angle, which would leave a seam)
        vec2 o1 = rot(uClock*2.6/(rr*sqrt(rr)) + rr*0.9) * c.xz, o2 = rot(uClock*3.4/(rr*sqrt(rr)) - rr*1.7) * c.xz;
        float swirl = noise(o1*0.9 + rr*1.3)*0.5 + noise(vec2(rr*7.0, o2.x/rr*2.2) + 3.0)*0.28 + noise(vec2(rr*7.0 + 9.0, o2.y/rr*2.2))*0.22;
        vec3 tang = normalize(vec3(-c.z, 0.0, c.x));
        float dop = pow(1.0 + 0.62*dot(tang, normalize(v)), 3.0);
        float heat = pow(1.0-u, 2.2);
        vec3 dc = mix(warm*0.55, vec3(1.0,0.97,0.9), heat) * (0.35 + 1.5*heat) * (0.45 + swirl) * dop;
        float a = smoothstep(0.0, 0.06, u) * smoothstep(1.0, 0.55, u) * (0.55 + 0.45*swirl);
        col += left * dc * a; left *= 1.0 - a*0.92;
      }
    }
    p = pn;
  }
  if(!fell) col += left * stars(normalize(v));
  return col;
}

// One wall of the lattice: threads of light that run along it, each with its own brightness, broken
// into lengths that travel, and a shelf across them now and then. Drawn as lines, so it stays sharp.
vec3 wall(vec2 q, float dist, float id){
  float px = dist*1.4/uRes.y;
  vec3 amber = vec3(1.0,0.60,0.24), hot = vec3(1.0,0.93,0.80), teal = vec3(0.30,0.88,0.66);
  vec3 col = vec3(0.0);
  for(int k=0;k<2;k++){
    float n = k==0 ? 6.0 : 22.0;
    float row = floor(q.x*n);
    float h = hash(vec3(row, id, float(k)+4.0));
    float d = abs(fract(q.x*n)-0.5)/n;
    float w = (k==0 ? 0.0045 : 0.0016) + px;
    float line = 1.0 - smoothstep(w*0.5, w, d);
    float glow = exp(-d*d/(w*w*18.0));
    float flow = step(0.28, fract(q.y*(0.6+2.4*h) + h*13.0 - uClock*(0.25+0.9*h)));
    float on = step(k==0 ? 0.45 : 0.62, h);
    vec3 c = h > 0.9 ? teal : mix(amber, hot, pow(h, 3.0));
    col += c * on * (line*(0.2+0.8*flow) + 0.18*glow) * (k==0 ? 1.0 : 0.45) * (0.3 + 0.7*h) / (1.0 + px*260.0);
  }
  float sd = abs(fract(q.y*1.0)-0.5);
  col += hot * (1.0 - smoothstep(0.003+px, 0.006+px*2.0, sd)) * 0.3 / (1.0 + px*260.0);
  return col;
}

vec3 lattice(vec2 uv){
  float t = uT - TESS;
  float fold = smoothstep(FOLD, FOLD+0.7, uT);
  fold = fold*fold*(3.0-2.0*fold);
  float spin = (uSeed.x-0.5)*1.2 + t*0.32*(uSeed.y>0.5?1.0:-1.0);
  uv = rot(spin*(1.0-fold)) * uv;
  // Shot in at speed, slowing to a drift; then the view goes flat and the lattice is a grid.
  float z = 9.0*(1.0-exp(-2.2*t)) + 1.1*min(t, FOLD-TESS) + 0.25*fold;
  vec3 rd = normalize(vec3(uv*(1.0-fold)*1.15, 1.0));
  rd.xz = rot(uMouse.x*0.45*(1.0-fold)) * rd.xz; rd.yz = rot(-uMouse.y*0.35*(1.0-fold)) * rd.yz;
  vec3 ro = vec3(0.5, 0.5, z) + vec3(uv*2.6*fold, 0.0);
  vec3 col = vec3(0.0);
  vec3 sg = vec3(rd.x < 0.0 ? -1.0 : 1.0, rd.y < 0.0 ? -1.0 : 1.0, 1.0);
  vec3 inv = 1.0 / max(abs(rd), vec3(0.0004));
  for(int i=0;i<5;i++){
    float fi = float(i);
    // the walls to the side, then the floors and ceilings
    float kx = (sg.x > 0.0 ? floor(ro.x)+1.0+fi : ceil(ro.x)-1.0-fi);
    float tx = abs(kx-ro.x)*inv.x; vec3 p = ro + rd*tx;
    float open = step(0.42, hash(vec3(kx, floor(p.y), floor(p.z*0.5))));
    col += wall(vec2(p.y, p.z), tx, kx) * exp(-tx*0.42) * open * (1.0-fold) * 1.35;
    float ky = (sg.y > 0.0 ? floor(ro.y)+1.0+fi : ceil(ro.y)-1.0-fi);
    float ty = abs(ky-ro.y)*inv.y; p = ro + rd*ty;
    open = step(0.42, hash(vec3(floor(p.x), ky, floor(p.z*0.5)+7.0)));
    col += wall(vec2(p.x, p.z), ty, ky+31.0) * exp(-ty*0.42) * open * (1.0-fold) * 1.35;
  }
  // the frames ahead: what is left when the view goes flat
  for(int i=0;i<5;i++){
    float kz = floor(ro.z)+1.0+float(i);
    float tz = (kz-ro.z)*inv.z; vec3 p = ro + rd*tz;
    float px = tz*1.4/uRes.y;
    vec2 e = abs(fract(p.xy+0.5)-0.5);
    float d = min(e.x, e.y);
    float line = 1.0 - smoothstep(0.002+px, 0.005+px*2.0, d);
    col += mix(vec3(1.0,0.72,0.40), vec3(0.45,0.86,0.70), fold) * (line + 0.15*exp(-d*d*2500.0)) * exp(-tz*0.5) * mix(0.3, 0.55, fold);
  }
  return col;
}

vec4 raven_effect(RavenEffect fx){
  uRes = fx.size; uT = fx.params.x; uShake = fx.params.y; uLand = fx.params.z; uClock = fx.params.w;
  uSeed = fx.color; uMouse = fx.color2.xy*2.0 - 1.0;
  vec2 uv = (fx.pixel - 0.5*uRes) / uRes.y;
  uv.y = -uv.y;
  uv += uShake * (vec2(noise(vec2(uClock*31.0, 1.0)), noise(vec2(uClock*29.0, 9.0))) - 0.5);
  vec3 col = vec3(0.0);
  if(uT < FALL) col += hole(uv);
  if(uT >= TESS){
    // It opens from the point the fall ended on.
    float grow = (uT-TESS)*3.4;
    col += lattice(uv) * (1.0 - smoothstep(grow*grow, grow*grow+0.5, length(uv)));
    col += vec3(1.0,0.93,0.82) * exp(-dot(uv,uv)*60.0) * exp(-(uT-TESS)*7.0) * 3.0;
  }
  col = col/(1.0+col);                       // bright light rolls off, it does not clip
  col = pow(col, vec3(0.82));
  vec2 c = fx.uv - 0.5;
  col *= 1.0 - 0.5*dot(c,c);
  col += (hash2(fx.pixel + uClock*61.0) - 0.5) * 0.016;
  // As the interface arrives the dark between the lines lets it through, and the lines stay over it.
  float a = mix(1.0, clamp(max(col.r, max(col.g, col.b))*1.7, 0.0, 1.0), uLand);
  return vec4(max(col, 0.0), a);
}
