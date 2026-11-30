#version 450
/* Passes over the finished 3D scene, using its depth. See MC3-UPGRADE.md. c.w picks the pass. */
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o;
layout(std140, set = 0, binding = 0) uniform U {
    mat4 inv;            /* screen and depth to world */
    mat4 fwd;            /* and back */
    vec4 a, b, c, d, e, f;
    vec4 spheres[48];
};
layout(set = 0, binding = 1) uniform sampler2D tex;
layout(set = 0, binding = 2) uniform sampler2D depth;
layout(set = 0, binding = 3) uniform sampler2D frame;
layout(set = 0, binding = 4) uniform sampler2D envmap;
vec3 world_at(vec2 uv, float z) {
    vec4 p = inv * vec4(uv * 2.0 - 1.0, z, 1.0);
    return p.xyz / p.w;
}
void main() {
    int mode = int(c.w);
    vec2 uv = v_uv * c.xy;                     /* c.xy: the visible part of the target */
    if (mode == 0) {
        /* A live reflection image, in the layout of the game's own: its two axes are two light directions. a, b: those
           directions in view space. d: projection scale x, y, then screen mapping. e: screen offset and size. */
        vec4 st = texture(tex, v_uv);
        float x = v_uv.x * 2.0 - 1.0, y = v_uv.y * 2.0 - 1.0;
        vec3 l2 = normalize(cross(a.xyz, b.xyz));
        if (l2.z < 0.0) l2 = -l2;
        vec3 n = normalize(x * a.xyz + y * b.xyz + sqrt(max(1.0 - x * x - y * y, 0.0)) * l2);
        vec3 r = reflect(vec3(0.0, 0.0, -1.0), n);
        float w = 0.0;
        vec3 live = vec3(0.0);
        /* MC3 draws the city again from another camera. Here only what's in view exists, and from a chase camera most of the
           car faces away from it: what lies behind is taken from the same view, folded forward, a little fainter. */
        float behind = r.z > 0.0 ? 0.75 : 1.0;
        vec3 rf = vec3(r.x, r.y, -abs(r.z));
        if (rf.z < -0.05) {
            vec2 s = vec2(d.x * rf.x, d.y * rf.y) / -rf.z * 0.75;
            vec2 q = (s * e.xy + e.zw);
            q = clamp(q, vec2(0.0), vec2(1.0));
            vec2 edge = min(q, 1.0 - q);
            w = smoothstep(0.0, 0.1, min(edge.x, edge.y)) * smoothstep(0.05, 0.25, -rf.z) * behind;
            if (w > 0.0) {
                vec2 fq = q * c.xy;
                float dz = texture(depth, fq).r;
                w *= 1.0 - smoothstep(d.z * 0.5, d.z, dz);     /* keep the car and other near things out: depth is reversed */
                vec2 px = f.xy * 2.0;
                live = (texture(frame, fq).rgb + texture(frame, fq + px).rgb + texture(frame, fq - px).rgb
                      + texture(frame, fq + vec2(px.x, -px.y)).rgb + texture(frame, fq + vec2(-px.x, px.y)).rgb) * 0.2;
            }
        }
        o = vec4(mix(st.rgb, live, w * b.w), st.a);
        return;
    }
    if (mode == 11) {
        /* The same image from MC3's way of doing it: the city drawn again from the car, facing the camera. fwd takes the view's directions to
           that camera's, d.w is its projection scale. What it can't see comes from the frame where the frame has it, else from its nearest edge. */
        float a0 = texture(tex, v_uv).a;
        float x = v_uv.x * 2.0 - 1.0, y = v_uv.y * 2.0 - 1.0;
        vec3 l2 = normalize(cross(a.xyz, b.xyz));
        if (l2.z < 0.0) l2 = -l2;
        vec3 n = normalize(x * a.xyz + y * b.xyz + sqrt(max(1.0 - x * x - y * y, 0.0)) * l2);
        vec3 r = reflect(vec3(0.0, 0.0, -1.0), n);
        vec3 re = mat3(fwd) * r;
        vec2 s = re.xy / max(-re.z, 0.05) * d.w;
        vec3 col = texture(envmap, clamp(vec2(s.x, -s.y) * 0.5 + 0.5, vec2(0.0), vec2(1.0))).rgb;
        if (r.z < -0.05) {
            vec2 q = vec2(d.x * r.x, d.y * r.y) / -r.z * e.xy + e.zw;
            vec2 edge = min(q, 1.0 - q);
            float w = smoothstep(0.0, 0.1, min(edge.x, edge.y)) * smoothstep(0.05, 0.25, -r.z);
            if (w > 0.0) {
                vec2 fq = q * c.xy;
                w *= 1.0 - smoothstep(d.z * 0.5, d.z, texture(depth, fq).r);
                col = mix(col, texture(frame, fq).rgb, w);
            }
        }
        o = vec4(col, a0);
        return;
    }
    if (mode == 9) { o = vec4(texture(tex, v_uv).rgb, 1.0); return; }
    if (mode == 12) {
        /* speed blur, its half-size copy of the frame with MC3's mask in alpha: a.w diamond (nitro), else from depth, linear in
           1 / distance from a.x (1 / 129 m, fully blurred) to a.y (1 / 358 m, sharp); the sky sharp. b: the camera */
        float m;
        if (a.w > 0.5) { vec2 q = abs(v_uv * 2.0 - 1.0); m = min(1.0, q.x + q.y); }
        else {
            float z = texture(depth, uv).r;
            if (z <= d.z) m = 0.0;
            else { float dd = max(length(world_at(uv / f.zw, z) - b.xyz), 0.001); m = clamp((1.0 / dd - a.y) / (a.x - a.y), 0.0, 1.0); }
        }
        o = vec4(texture(frame, uv).rgb, m);
        return;
    }
    if (mode == 13) {
        /* the iterations, in MC3's order: for each, the copy pushed in, then out, from the centre e.xy by (i + 1) x e.z; each sample
           weighs mask x its alpha (spheres[i]), is dropped under 1/255, and blends over the ones before as MC3's alpha blend would */
        vec4 acc = vec4(0.0);
        for (int i = 0; i < 5; i++) for (int k = 0; k < 2; k++) {
            float ai = spheres[i][k];
            if (ai <= 0.0) continue;
            float z = 1.0 + (k == 0 ? -1.0 : 1.0) * float(i + 1) * e.z;
            vec4 sa = texture(tex, e.xy + (v_uv - e.xy) / z);
            float s = sa.a * ai;
            if (s < 1.0 / 255.0) continue;
            vec3 col = min(vec3(1.0), 2.0 * sa.rgb * e.w);
            acc = vec4(col * s + acc.rgb * (1.0 - s), s * s + acc.a * (1.0 - s));
        }
        o = acc;
        return;
    }
    if (mode == 14) {
        vec4 bb = texture(tex, v_uv);
        float al = min(1.0, 4.0 * bb.a);
        if (al < 1.0 / 255.0) discard;
        o = vec4(bb.rgb, al);
        return;
    }
    if (mode == 10) {
        /* Sun mask: is the sky showing at this part of the sun's square? e: its centre and half size, in the camera's uv. Off screen counts as hidden, as in MC3. */
        vec2 q = e.xy + (v_uv * 2.0 - 1.0) * e.zw;
        vec2 t = q * f.zw;
        float m = 0.0;
        if (t.x >= 0.0 && t.y >= 0.0 && t.x <= c.x && t.y <= c.y && texture(depth, t).r <= d.z) m = 1.0;
        o = vec4(m, m, m, 1.0);
        return;
    }
    if (mode == 11) {
        /* The sun: a wide glow through the soft mask, a.rgb, and a disc a.w as wide, b.rgb, depth tested. Added to the frame. */
        vec2 q = (v_uv * c.xy / f.zw - e.xy) / e.zw;
        float rr = length(q);
        vec3 col = vec3(0.0);
        if (rr < 1.0) {
            float g = 1.0 - rr; g *= g;
            col += a.rgb * g * texture(tex, q * 0.5 + 0.5).r;
        }
        float r2 = rr / a.w;
        if (r2 < 1.0 && texture(depth, v_uv * c.xy).r <= d.z) { float g = 1.0 - r2; col += b.rgb * g * g; }
        o = vec4(col, 1.0);
        return;
    }
    if (mode == 5) {
        /* Anti-aliasing: blend across edges found by contrast, along the edge's run. Our own, after the common luma method. */
        vec3 m = texture(tex, uv).rgb;
        const vec3 W = vec3(0.299, 0.587, 0.114);
        vec2 px = f.xy;
        float lm = dot(m, W), ln = dot(texture(tex, uv + vec2(0.0, -px.y)).rgb, W), ls = dot(texture(tex, uv + vec2(0.0, px.y)).rgb, W);
        float le = dot(texture(tex, uv + vec2(px.x, 0.0)).rgb, W), lw = dot(texture(tex, uv + vec2(-px.x, 0.0)).rgb, W);
        float mx = max(lm, max(ln, max(ls, max(le, lw)))), mn = min(lm, min(ln, min(ls, min(le, lw))));
        if (mx - mn < max(0.10, mx * 0.25)) { o = vec4(m, 1.0); return; }      /* only real edges: lower than this blurs texture detail */
        bool horz = abs(ln + ls - 2.0 * lm) >= abs(le + lw - 2.0 * lm);
        vec2 step_ = horz ? vec2(0.0, px.y) : vec2(px.x, 0.0), along = horz ? vec2(px.x, 0.0) : vec2(0.0, px.y);
        float l1 = horz ? ln : lw, l2 = horz ? ls : le;
        bool neg = abs(l1 - lm) >= abs(l2 - lm);
        float edge = neg ? l1 : l2;
        vec2 e0 = uv + (neg ? -step_ : step_) * 0.5;
        float target = (lm + edge) * 0.5, thr = abs(edge - lm) * 0.25;
        float dn = 8.0, dp = 8.0;
        for (int i = 1; i <= 8; i++) if (abs(dot(texture(tex, e0 - along * float(i)).rgb, W) - target) > thr) { dn = float(i); break; }
        for (int i = 1; i <= 8; i++) if (abs(dot(texture(tex, e0 + along * float(i)).rgb, W) - target) > thr) { dp = float(i); break; }
        float off = 0.5 - min(dn, dp) / (dn + dp);
        o = vec4(texture(tex, uv + (neg ? -step_ : step_) * off).rgb, 1.0);
        return;
    }
    float z = texture(depth, uv).r;
    if (mode == 7) {
        /* Ambient occlusion onto the frame, keeping its edges by depth */
        float sum = 0.0, wt = 0.0;
        vec2 hp = vec2(textureSize(tex, 0).x > 0 ? 1.0 / float(textureSize(tex, 0).x) : 0.0, 1.0 / float(textureSize(tex, 0).y)) * c.xy;
        float lz = 1.0 / max(z, 1e-6);
        const vec2 T[5] = vec2[5](vec2(0.0), vec2(1.0, 0.0), vec2(-1.0, 0.0), vec2(0.0, 1.0), vec2(0.0, -1.0));
        for (int i = 0; i < 5; i++) {
            vec2 q = uv + T[i] * hp;
            float zq = 1.0 / max(texture(depth, q).r, 1e-6);
            float w_ = exp(-abs(zq - lz) / (lz * 0.08 + 0.0001));
            sum += texture(tex, v_uv + T[i] * hp / c.xy).r * w_; wt += w_;
        }
        float ao = wt > 0.0 ? sum / wt : 1.0;
        o = vec4(vec3(z <= d.z ? 1.0 : ao), 1.0);
        return;
    }
    if (mode == 6) {
        /* Ambient occlusion, half size: samples around each point, in world units, against the depth. a.x radius, a.y strength */
        if (z <= d.z) { o = vec4(1.0); return; }
        vec3 p = world_at(uv / f.zw, z);
        vec3 nrm = normalize(cross(dFdx(p), dFdy(p)));
        vec3 toc = b.xyz - p;
        if (dot(nrm, toc) < 0.0) nrm = -nrm;
        float n01 = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) * 6.2831853;
        float dist = length(toc), rad = a.x * clamp(dist * 0.08, 0.6, 3.0);
        vec3 t1 = normalize(cross(nrm, abs(nrm.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0))), t2 = cross(nrm, t1);
        float occ = 0.0;
        const int N = 10;
        for (int i = 0; i < N; i++) {
            float fi = (float(i) + 0.5) / float(N), ang = n01 + float(i) * 2.399963;
            float r2 = sqrt(fi) * rad;
            vec3 dir = t1 * cos(ang) * r2 + t2 * sin(ang) * r2 + nrm * (0.15 + 0.6 * (1.0 - fi)) * rad;
            vec3 q = p + dir;
            vec4 cq = fwd * vec4(q, 1.0);
            if (cq.w <= 0.0) continue;
            vec3 sq = cq.xyz / cq.w;
            vec2 su = sq.xy * 0.5 + 0.5;
            float sz = texture(depth, su * f.zw).r;
            if (sz > sq.z && sz > d.z) {
                vec3 wq = world_at(su, sz);
                vec3 dd = wq - p;
                float l = length(dd);
                if (l < rad * 1.4) occ += clamp(dot(dd, nrm) / max(l, 0.01) - 0.1, 0.0, 1.0);
            }
        }
        o = vec4(vec3(clamp(1.0 - a.y * occ / float(N), 0.0, 1.0)), 1.0);
        return;
    }
    if (mode == 4) {
        /* Sky flash. a.rgb the flash colour, a.w a slight lift everywhere else */
        vec3 sky = z <= d.z ? a.rgb : a.rgb * a.w;
        if (z <= d.z && e.z > 0.0) {
            /* A bolt: e.x where it strikes, e.y its seed, e.z its brightness. Our own drawing: Remix ships no bolt art. */
            float y = v_uv.y, xb = e.x;
            float amp = 0.11, fr = 7.0;
            for (int i = 0; i < 5; i++) {
                float t = y * fr + e.y * (float(i) + 1.0);
                float k = floor(t), g = fract(t);
                float h0 = fract(sin(k * 12.9898 + e.y) * 43758.5453), h1 = fract(sin((k + 1.0) * 12.9898 + e.y) * 43758.5453);
                xb += (mix(h0, h1, g) - 0.5) * amp;
                amp *= 0.55; fr *= 2.1;
            }
            float dx = abs(v_uv.x - xb);
            float core = exp(-dx * 900.0) + 0.35 * exp(-dx * 120.0);
            sky += vec3(0.8, 0.85, 1.0) * core * e.z;
        }
        o = vec4(sky, 1.0);
        return;
    }
    if (z <= d.z && mode != 3 && mode != 16) { o = vec4(mode == 8 ? 1.0 : 0.0); return; }
    vec3 p = world_at(v_uv * c.xy / f.zw, z);
    vec3 nrm = normalize(cross(dFdx(p), dFdy(p)));
    if (mode == 1) {
        /* Road reflections. a.y strength, b.xyz camera. Added to what's there. */
        if (nrm.y < 0.0) nrm = -nrm;
        float flat_ = smoothstep(0.86, 0.97, nrm.y) * step(p.y, b.y - 0.3);
        /* near the car's own height, allowing for hills ahead: grass banks and roofs stay dry */
        flat_ *= 1.0 - smoothstep(1.0, 2.5, abs(p.y - a.x) - 0.05 * length(p.xz - b.xz));
        if (flat_ <= 0.0) { o = vec4(0.0); return; }
        vec3 v = normalize(p - b.xyz);
        vec3 r = reflect(v, vec3(0.0, 1.0, 0.0));
        float fres = 0.2 + 0.8 * pow(1.0 - max(-v.y, 0.0), 4.0);
        float t = 0.6;
        vec3 got = vec3(0.0);
        float hit = 0.0;
        for (int i = 0; i < 22; i++) {
            vec3 q = p + r * t;
            vec4 cq = fwd * vec4(q, 1.0);
            if (cq.w <= 0.0) break;
            vec3 s = cq.xyz / cq.w;
            vec2 su = s.xy * 0.5 + 0.5;
            if (su.x < 0.0 || su.x > 1.0 || su.y < 0.0 || su.y > 1.0) break;
            vec2 tu = su * f.zw;
            float sz = texture(depth, tu).r;
            if (sz > s.z && sz > d.z) {
                vec3 wq = world_at(su, sz);
                if (distance(wq, q) < t * 0.35 + 0.6) {
                    /* a soft streak up and down, as on a real wet road */
                    vec2 px = vec2(0.0, f.y * (1.0 + t * 0.12));
                    got = (texture(tex, tu).rgb * 2.0 + texture(tex, tu + px).rgb + texture(tex, tu - px).rgb
                         + texture(tex, tu + px * 2.5).rgb + texture(tex, tu - px * 2.5).rgb) / 6.0;
                    vec2 edge = min(su, 1.0 - su);
                    hit = smoothstep(0.0, 0.08, min(edge.x, edge.y)) * (1.0 - smoothstep(60.0, 140.0, t));
                }
                break;
            }
            t *= 1.22;
        }
        o = vec4(got * hit * flat_ * fres * a.y, 1.0);
        return;
    }
    if (mode == 8) {
        /* Car shadows on the real ground. spheres: two vec4 per car: centre x, ground y, centre z, half length; axis x, axis z, half width, 0.
           Soft past the car's outline, tight under it. a.x darkness. Multiplies what's there. */
        float shade = 1.0;
        int n = int(b.w);
        for (int i = 0; i < n; i++) {
            vec4 c0 = spheres[i * 2], c1 = spheres[i * 2 + 1];
            float h = p.y - c0.y;
            if (h > 0.9 || h < -1.2) continue;
            vec2 r = p.xz - c0.xz;
            vec2 ax = c1.xy, ay = vec2(-ax.y, ax.x);
            vec2 q = abs(vec2(dot(r, ay), dot(r, ax))) - vec2(c1.z, c0.w);
            float sd = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
            float soft = 1.0 - smoothstep(-0.25, 0.55, sd);
            float core = 1.0 - smoothstep(-0.55, 0.05, sd);
            float k = (soft * 0.55 + core * 0.45) * (1.0 - smoothstep(0.15, 0.9, abs(h)));
            shade *= 1.0 - a.x * k;
        }
        o = vec4(vec3(shade), 1.0);
        return;
    }
    if (mode == 15) {
        /* MC3's headlights [MC3: mcSpotlight 0x3c430, 0x3c610]: two elliptical cones from the car, drawn 8 times, each layer
           sideways x sharpness^k and lengthwise x falloff^k; a surface gets spheres[3].w a volume, doubled.
           a.xyz cone origin. spheres[0..2] its right, up and axis (axis pitched down). b: tan of the half angles, cone 1 x, y,
           cone 2 x, y. e: lengths 1 and 2, sharpness, falloff. spheres[3] the tint. c.z: 0 the scene gain min(1, 4a) for blend dst * (1 + src), 1 tint x a. */
        vec3 q = p - a.xyz;
        vec3 l = vec3(dot(q, spheres[0].xyz), dot(q, spheres[1].xyz), dot(q, spheres[2].xyz));
        float n = 0.0;
        if (l.z > 0.0) {
            float sk = 1.0, fk = 1.0;
            for (int k = 0; k < 8; k++) {
                sk *= e.z; fk *= e.w;
                vec2 r1 = l.xy / (l.z * b.xy * sk), r2 = l.xy / (l.z * b.zw * sk);
                if (l.z <= e.x * fk && dot(r1, r1) <= 1.0) n += 1.0;
                if (l.z <= e.y * fk && dot(r2, r2) <= 1.0) n += 1.0;
            }
        }
        float lit = min(1.0, 2.0 * n * spheres[3].w);
        o = c.z < 0.5 ? vec4(vec3(min(1.0, spheres[4].x * lit)), 1.0) : vec4(spheres[3].xyz * lit, 1.0);   /* spheres[4].x: scene gain, 4, 2 on high beam */
        return;
    }
    if (mode == 2) {
        /* Headlights. a.xyz lamp, a.w strength. b.xyz direction, b.w range. Scales what's there (blend dst * (1 + src)). */
        vec3 v = p - a.xyz;
        float dist = length(v);
        v /= max(dist, 0.001);
        float cone = smoothstep(0.86, 0.975, dot(v, b.xyz));
        float att = 1.0 / (1.0 + dist * dist * 0.012);
        att *= 1.0 - smoothstep(b.w * 0.6, b.w, dist);
        if (nrm.y * -v.y < 0.0 && abs(nrm.y) > 0.7) nrm = -nrm;
        float nl = max(dot(nrm, -v), 0.0);
        float along = smoothstep(1.0, 3.0, dist);
        o = vec4(vec3(clamp(a.w * cone * att * (0.25 + 0.75 * sqrt(nl)) * along, 0.0, 1.0)), 1.0);
        return;
    }
    if (mode == 16) {
        /* Mist strips, as MC3's local fog patches [MC3: 0x32580, 0x32820; work/mc3/spec_mist.md]: a strip on the ground from x0,z0 to x1,z1 (camera
           relative), half width w, mist from 1 m below its base to 12 m above. Per strip, 3 vec4: (x0, z0, base y, w), (x1, z1, k per metre, far),
           (colour, near; negative for an additive strip). MC3's distance rule on each of 4 samples along the ray's stretch inside: none nearer than
           near, rising to far, full to 450 m, gone by 500 m. c.z: 0 the blended strips (blend over), 1 the additive ones. b.w: strip count. */
        /* the sky has depth 0 (reversed), where p divides by zero: its view direction comes from the near plane instead */
        vec3 rd = normalize(z <= d.z ? world_at(v_uv * c.xy / f.zw, 1.0) : p); float tmax = z <= d.z ? 1500.0 : length(p);
        int n = int(b.w);
        float trans = 1.0, asum = 0.0; vec3 csum = vec3(0.0);
        for (int i = 0; i < n; i++) {
            vec4 A = spheres[i * 3], B = spheres[i * 3 + 1], C = spheres[i * 3 + 2];
            if ((C.w < 0.0) != (c.z > 0.5)) continue;
            vec2 ax = B.xy - A.xy; float L = max(length(ax), 0.001); vec2 ua = ax / L, na = vec2(-ua.y, ua.x);
            vec3 o3 = vec3(dot(-A.xy, ua), dot(-A.xy, na), -A.z), d3 = vec3(dot(rd.xz, ua), dot(rd.xz, na), rd.y);
            vec3 lo = vec3(0.0, -A.w, -1.0), hi = vec3(L, A.w, 12.0);
            vec3 inv = 1.0 / (abs(d3) + 1e-6) * sign(d3 + 1e-9);
            vec3 t0 = (lo - o3) * inv, t1 = (hi - o3) * inv;
            vec3 tn3 = min(t0, t1), tf3 = max(t0, t1);
            float tn = max(max(tn3.x, tn3.y), max(tn3.z, 0.0)), tf = min(min(tf3.x, tf3.y), min(tf3.z, tmax));
            if (tf <= tn) continue;
            float near = abs(C.w), far = B.w, sum = 0.0;
            for (int j = 0; j < 4; j++) {
                float t = mix(tn, tf, (float(j) + 0.5) / 4.0);
                vec3 q = o3 + d3 * t;
                float soft = (1.0 - smoothstep(0.55, 1.0, abs(q.y) / A.w)) * (1.0 - smoothstep(0.45, 1.0, (q.z + 1.0) / 13.0))
                           * smoothstep(0.0, 0.12, min(q.x, L - q.x) / L);
                float fd = t <= near ? 0.0 : t < far ? (t - near) / max(far - near, 0.001) : t < 450.0 ? 1.0 : t < 500.0 ? 1.0 - (t - 450.0) / 50.0 : 0.0;
                sum += soft * fd;
            }
            float a = 1.0 - exp(-B.z * sum * (tf - tn) / 4.0);
            trans *= 1.0 - a; asum += a; csum += C.rgb * a;
        }
        if (c.z < 0.5) for (int i = 0; i < int(b.z); i++) {
            /* plumes (spheres[42 + i]: camera-relative base; w the type: under 100 LA steam, 100+ Tokyo steam, 200+ a smoker). The ray's closest
               pass by the plume's axis is taken, with a slow upward ripple. a.w: seconds.
               LA steam, MC2's numbers: 0.21 m wide at the grate to 1.32 m at 2.3 m, grey 0.383, alpha 0.127.
               Tokyo steam, MC3's t_prop_steam_01x: 0.41 to 1.27 m over 3.3 m, white x ambient (spheres[47].rgb), alpha 0.227.
               Smoker, MC2's smokestack: rising 9.1 m/s, gaining 3.61 m/s^2, so age t(h) = (-9.1 + sqrt(82.81 + 7.218 h)) / 3.609; axis drifts
               (0.2 t, 5.3 t); radius 4.2 + 3.18 t; alpha 0.498 (1 - t / 6.2); grey 0.109 + 0.0057 t; to 126 m. */
            vec4 V = spheres[42 + i];
            int kind = V.w >= 200.0 ? 2 : V.w >= 100.0 ? 1 : 0;
            vec2 dxz = rd.xz; float dd = dot(dxz, dxz);
            if (kind == 2) {
                /* first pass at the stack's axis, then once more at the drifted axis for that height */
                vec2 ax = V.xz; float t = 0.0, h = 0.0, ag = 0.0;
                for (int k = 0; k < 2; k++) {
                    t = clamp(dd > 1e-6 ? dot(ax, dxz) / dd : 0.0, 0.0, tmax);
                    h = rd.y * t - V.y;
                    ag = h > 0.0 ? (-9.1 + sqrt(82.81 + 7.218 * h)) / 3.609 : 0.0;
                    ax = V.xz + vec2(0.2, 5.3) * ag;
                }
                if (h < 0.0 || h > 126.0) continue;
                vec2 q2 = rd.xz * t;
                float R = 4.2 + 3.18 * ag, r = length(q2 - ax);
                float den = (1.0 - smoothstep(0.3 * R, R, r)) * smoothstep(0.0, 1.5, h) * clamp(1.0 - ag / 6.2, 0.0, 1.0)
                          * (1.0 - smoothstep(0.7, 1.0, h / 126.0));
                float rip = 0.7 + 0.3 * sin(h * 0.21 - a.w * 1.9 + V.w) * sin(r * 0.6 + a.w * 0.5 + V.w * 2.3);
                float s = clamp(0.498 * 1.2 * den * rip, 0.0, 0.6);
                trans *= 1.0 - s; asum += s; csum += vec3(0.109 + 0.0057 * ag) * s;
                continue;
            }
            float t = clamp(dd > 1e-6 ? dot(V.xz, dxz) / dd : 0.0, 0.0, tmax);
            vec3 q = rd * t; float h = q.y - V.y;
            float hR = kind == 1 ? 3.3 : 2.3, top = kind == 1 ? 3.7 : 2.8;
            if (h < 0.0 || h > top) continue;
            float R = kind == 1 ? mix(0.41, 1.27, clamp(h / hR, 0.0, 1.0)) : mix(0.21, 1.32, clamp(h / hR, 0.0, 1.0)), r = length(q.xz - V.xz);
            float den = (1.0 - smoothstep(0.35 * R, R, r)) * (1.0 - smoothstep(0.25, 1.0, h / top));
            float rip = 0.65 + 0.35 * sin(h * 3.1 - a.w * 2.6 + V.w * 1.7) * sin(r * 5.0 + a.w * 1.1 + V.w);
            float s = clamp((kind == 1 ? 0.55 * 0.227 / 0.127 : 0.55) * den * rip, 0.0, 0.6);
            trans *= 1.0 - s; asum += s; csum += (kind == 1 ? spheres[47].rgb : vec3(0.383, 0.387, 0.383)) * s;
        }
        if (c.z > 0.5) { o = vec4(csum, 1.0); return; }
        o = vec4(asum > 0.0 ? csum / asum : vec3(0.0), 1.0 - trans);
        return;
    }
    /* mode 3: patches of mist: optical depth through each sphere along the ray to the surface. a.rgb colour, a.w density */
    vec3 ro = b.xyz, rd = p - ro;
    float tmax = length(rd);
    rd /= max(tmax, 0.001);
    if (z <= d.z) tmax = 1500.0;
    float sum = 0.0;
    int n = int(b.w);
    for (int i = 0; i < n; i++) {
        vec3 oc = spheres[i].xyz - ro;
        float rad = spheres[i].w, tc = dot(oc, rd);
        float h2 = dot(oc, oc) - tc * tc, r2 = rad * rad;
        if (h2 >= r2) continue;
        float hw = sqrt(r2 - h2);
        float t0 = max(tc - hw, 0.0), t1 = min(tc + hw, tmax);
        if (t1 <= t0) continue;
        float centre = 1.0 - h2 / r2;           /* thin at the edge, so no hard outline */
        sum += (t1 - t0) * centre * centre;
    }
    float al = 1.0 - exp(-sum * a.w);
    o = vec4(a.rgb, al);
}
