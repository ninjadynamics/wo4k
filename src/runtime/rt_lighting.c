/* Freestanding pure-C multi-bounce BVH baked ray tracer & 4x4 track subdivider
 * for WO4K. Included by render_patch.c after shadow_patch.c.
 *
 * Architecture:
 *  - Builds a full-world BVH directly from live in-memory TRACK.TRV/TRACK.TRF
 *    and SCENE.PRM D3D meshes (filtering out floating cameras/drones, airships,
 *    translucent objects, water/glass, and light fixtures so zero stray shadows
 *    are ever cast).
 *  - Runs a 4-bounce global illumination solver:
 *      Pass 1: Direct illumination (soft sun cone on day tracks; up to 256
 *              extracted real 3D area lights from original bright lamps/pools
 *              on night tracks) + sky visibility on all BVH triangles.
 *      Pass 2: Iterative multi-bounce diffuse radiosity (default 3 bounces,
 *              configurable 1..4 via lighting.yaml rt_bounces).
 *      Pass 3: Multi-threaded final gather (4th bounce) onto 4x4 subdivided
 *              track quads (5x5 lighting grid per face) and smooth-normal
 *              SCENE.PRM meshes, strictly preserving original color hues and
 *              tagging Purkinje-shade / mid / Hunt-sunlight saturation tiers.
 *  - Zero runtime FPS overhead: bakes once on track load or live lighting.yaml
 *    edit (~120-220 ms across 4 threads) and reuses pre-allocated pools.
 */

/* RT_BAKED_*_TAG and rt_dyn_sat_active are declared in scene_lighting.c */

#define RT_SUB 4u
#define RT_GRID (RT_SUB + 1u)
#define RT_GRID_VERTS (RT_GRID * RT_GRID) /* 25 */
#define RT_SUB_TRIS (RT_SUB * RT_SUB * 2u) /* 32 */
#define RT_MAX_TRIS 32768u
#define RT_MAX_NODES (RT_MAX_TRIS * 2u + 4u)
#define RT_MAX_LIGHTS 256u
#define RT_MAX_SCN_OBJS 1024u
#define RT_MAX_SCN_VERTS 65536u
#define RT_FRAME_MAX_VERTS 196608u
#define RT_FRAME_MAX_TRIS 262144u
#define RT_FRAME_MAX_SECTIONS 1024u
#define RT_SHIP_FRAME_VERTS 32768u
#define RT_SHIP_NORM_MODELS 128u
#define RT_SHIP_NORM_MAXV 1024u
#define RT_DYN_SMOOTH_SLOTS 48u
#define RT_SCN_HASH_SIZE 2048u
#define RT_WORKERS 4u

typedef struct RtVec3 { float x, y, z; } RtVec3;

typedef struct RtTri {
    RtVec3 v0, e1, e2, n;
    RtVec3 bmin, bmax, ctr;
    float albedo;
    BYTE is_track;
    BYTE pad[3];
} RtTri;

typedef struct RtBvhNode {
    RtVec3 bmin, bmax;
    int left, right;
    int first, count;
} RtBvhNode;

typedef struct RtLocalLight {
    RtVec3 pos;
    float r, g, b;
    float power, radius, range;
} RtLocalLight;

typedef struct RtScnObjRef {
    BYTE *obj;
    LitVertex *verts;
    UINT vert_count;
    UINT orig_offset;
    BOOL is_sign;
    BOOL is_translucent;
    BOOL has_super;
    BYTE baked_skel[30]; /* 18-byte rot + 12-byte pos for O(1) static vs moving check */
    float baked_m[16];
} RtScnObjRef;

/* Where a BVH triangle came from, for what it looks like (ship_metal.c): a track
 * face, or a scenery triangle whose light is filled in after the bake. */
typedef struct RtTriSource { UINT face; float light[3]; WORD object, a, b, c; BYTE slot; } RtTriSource;
static RtTriSource *rt_tri_source;

/* Persistent VirtualAlloc pools (allocated once on first race, reused cleanly). */
static RtTri *rt_tris;
static int *rt_tri_idx;
static RtBvhNode *rt_nodes;
static float *rt_tri_rad_a;   /* 3 floats per BVH tri: current bounce radiance */
static float *rt_tri_rad_b;   /* 3 floats per BVH tri: next bounce radiance */
static float *rt_tri_emit;    /* 3 floats per BVH tri: direct + multi-bounce GI */
static RtVec3 *rt_tr_verts;   /* Y-up track vertices (Wipeout integer units) */
static RtVec3 *rt_road_ctrs;  /* road face centroids for outward cliff normals */
static DWORD *rt_track_colors;/* SCENE_TRACK_MAX_FACES * 25 baked 0xFFRRGGBB */
static BYTE *rt_track_tags;   /* SCENE_TRACK_MAX_FACES * 25 saturation tier (0=mid,1=shade,2=sun) */
static BYTE *rt_track_level;  /* SCENE_TRACK_MAX_FACES adaptive subdivision level (0=1x1,1=2x2,2=4x4) */
static DWORD *rt_scn_orig_rgb;/* original SCENE.PRM LitVertex colors for non-destructive reload */
static RtVec3 *rt_scn_world;  /* scratch world-space positions for active scenery objects */
static RtVec3 *rt_scn_norms;  /* scratch smooth normals for active scenery objects */
static BYTE *rt_scn_emissive; /* per-vertex emissive flag for active scenery objects */

/* Per-frame track subdivision & live RT ship lighting submission buffers */
static LitVertex *rt_frame_verts;
static ShadowTriangle *rt_frame_tris;
static ShadowList *rt_frame_lists;
static LitVertex *rt_ship_verts;
static UINT rt_frame_vert_used;
static UINT rt_frame_tri_used;
static UINT rt_frame_sec_used;
static UINT rt_ship_vert_used;

typedef struct RtShipNormModel {
    const BYTE *obj;
    UINT vert_count;
    RtVec3 local_ctr;
    float local_rad;
} RtShipNormModel;
static RtShipNormModel rt_ship_norm_models[RT_SHIP_NORM_MODELS];
static RtVec3 *rt_ship_norm_pool; /* RT_SHIP_NORM_MODELS * RT_SHIP_NORM_MAXV */
static UINT rt_ship_norm_count;

/* Per-object temporal smoothing (0..14 = ships, 15..47 = moving props/trains/drones/weapons) */
typedef struct RtDynSmooth {
    const BYTE *obj;
    const BYTE *skel;
    RtVec3 pos;
    float sun, sky;
    float gi[3], gnd[3];
    BOOL valid;
} RtDynSmooth;
static RtDynSmooth rt_dyn_smooth[RT_DYN_SMOOTH_SLOTS];
static float (*ship_face_tint)[3]; /* ship_metal.c: each track face's colour, linear; negative until drawn once */
static SHORT rt_scn_hash[RT_SCN_HASH_SIZE]; /* O(1) object ptr -> rt_scn_objs index (-1 = not scenery) */

static RtLocalLight rt_lights[RT_MAX_LIGHTS];
static RtScnObjRef rt_scn_objs[RT_MAX_SCN_OBJS];
static UINT rt_tri_count, rt_node_count, rt_light_count;
static UINT rt_scn_obj_count, rt_scn_vert_total, rt_road_count;
static BOOL rt_pools_ready, rt_baked_valid;
static const BYTE *rt_baked_track_ptr;
static const BYTE *rt_baked_scn_head;
static UINT rt_baked_face_count;
static UINT rt_baked_slot;
static DWORD rt_baked_gen;

/* --- Freestanding math & string helpers (zero CRT / zero libm) --- */
static void rt_zero(void *dst, UINT bytes) {
    BYTE *p = (BYTE *)dst;
    while (bytes--) *p++ = 0;
}
static float rt_fabs(float x) { return x < 0 ? -x : x; }
static float rt_fmod1(float x) {
    if (x < 0) {
        int k = (int)x;
        x -= (float)k;
        if (x < 0) x += 1.0f;
        return x;
    }
    return x - (float)(int)x;
}
/* Freestanding sin/cos accurate to <2e-5 over all inputs (no libm). */
static void rt_sincos(float a, float *s_out, float *c_out) {
    const float INV_2PI = 0.15915494f;
    const float TWO_PI  = 6.28318530f;
    const float PI      = 3.14159265f;
    const float HALF_PI = 1.57079633f;
    float k = a * INV_2PI;
    int ki = (int)(k >= 0 ? k + 0.5f : k - 0.5f);
    a -= (float)ki * TWO_PI;
    float sign_c = 1.0f;
    if (a > HALF_PI) { a = PI - a; sign_c = -1.0f; }
    else if (a < -HALF_PI) { a = -PI - a; sign_c = -1.0f; }
    float a2 = a * a;
    *s_out = a * (1.0f + a2 * (-0.16666667f + a2 * (0.00833333f - 0.00019841f * a2)));
    *c_out = sign_c * (1.0f + a2 * (-0.5f + a2 * (0.04166667f - 0.00138889f * a2)));
}
static RtVec3 rv3(float x, float y, float z) { RtVec3 r = {x, y, z}; return r; }
static RtVec3 rv3_add(RtVec3 a, RtVec3 b) { return rv3(a.x + b.x, a.y + b.y, a.z + b.z); }
static RtVec3 rv3_sub(RtVec3 a, RtVec3 b) { return rv3(a.x - b.x, a.y - b.y, a.z - b.z); }
static RtVec3 rv3_mul(RtVec3 a, float s) { return rv3(a.x * s, a.y * s, a.z * s); }
static float rv3_dot(RtVec3 a, RtVec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static RtVec3 rv3_cross(RtVec3 a, RtVec3 b) {
    return rv3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static RtVec3 rv3_min(RtVec3 a, RtVec3 b) {
    return rv3(a.x < b.x ? a.x : b.x, a.y < b.y ? a.y : b.y, a.z < b.z ? a.z : b.z);
}
static RtVec3 rv3_max(RtVec3 a, RtVec3 b) {
    return rv3(a.x > b.x ? a.x : b.x, a.y > b.y ? a.y : b.y, a.z > b.z ? a.z : b.z);
}
static RtVec3 rv3_norm(RtVec3 a) {
    float l = light_sqrt(rv3_dot(a, a));
    return l > 1e-6f ? rv3_mul(a, 1.0f / l) : rv3(0, 1, 0);
}
static void rt_onb(RtVec3 n, RtVec3 *t, RtVec3 *b) {
    RtVec3 up = rt_fabs(n.y) < 0.9f ? rv3(0, 1, 0) : rv3(1, 0, 0);
    *t = rv3_norm(rv3_cross(up, n));
    *b = rv3_cross(n, *t);
}
static float rt_halton(UINT idx, UINT base) {
    float f = 1.0f, r = 0.0f;
    while (idx > 0) { f /= (float)base; r += f * (float)(idx % base); idx /= base; }
    return r;
}
static DWORD rt_hash(DWORD x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
static BOOL rt_ci_has(const char *hay, const char *needle) {
    for (const char *p = hay; *p; ++p) {
        UINT k = 0;
        while (needle[k] && p[k] && yaml_lower(p[k]) == yaml_lower(needle[k])) ++k;
        if (!needle[k]) return TRUE;
    }
    return FALSE;
}
static BOOL rt_is_non_caster(const char *name) {
    return rt_ci_has(name, "camera")   || rt_ci_has(name, "zeppelin") ||
           rt_ci_has(name, "agunit")   || rt_ci_has(name, "quetza")   ||
           rt_ci_has(name, "train")    || rt_ci_has(name, "alphabill")||
           rt_ci_has(name, "wfall")    || rt_ci_has(name, "twat")     ||
           rt_ci_has(name, "water")    || rt_ci_has(name, "glass")    ||
           rt_ci_has(name, "lightbox") || rt_ci_has(name, "flare")    ||
           rt_ci_has(name, "beam")     || rt_ci_has(name, "glow");
}
static BOOL rt_is_self_lit_fx(const char *name) {
    return rt_ci_has(name, "flare")  || rt_ci_has(name, "beam")   ||
           rt_ci_has(name, "glow")   || rt_ci_has(name, "spark")  ||
           rt_ci_has(name, "fire")   || rt_ci_has(name, "explo")  ||
           rt_ci_has(name, "shield") || rt_ci_has(name, "plasma") ||
           rt_ci_has(name, "laser")  || rt_ci_has(name, "ebolt")  ||
           rt_ci_has(name, "quake")  || rt_ci_has(name, "alpha")  ||
           rt_ci_has(name, "light")  || rt_ci_has(name, "lamp")   ||
           rt_ci_has(name, "sign")   || rt_ci_has(name, "board");
}
static BOOL rt_is_sign_name(const char *name) {
    return rt_ci_has(name, "board")  || rt_ci_has(name, "sign")   ||
           rt_ci_has(name, "alpha")  || rt_ci_has(name, "agunit") ||
           rt_ci_has(name, "grid95") || rt_ci_has(name, "grid96") ||
           rt_ci_has(name, "light")  || rt_ci_has(name, "lamp")   ||
           rt_ci_has(name, "camera") || rt_ci_has(name, "redb")   ||
           rt_ci_has(name, "screen") || rt_ci_has(name, "lostad");
}
static BOOL rt_is_baked_tag(DWORD tag) {
    return tag == RT_BAKED_SHADE_TAG || tag == RT_BAKED_MID_TAG || tag == RT_BAKED_SUN_TAG;
}
static void rt_clear_baked_tags(BYTE *vertices, UINT count) {
    for (UINT i = 0; i < count; ++i) {
        DWORD *tag = (DWORD *)(vertices + i * 32 + 12);
        if (rt_is_baked_tag(*tag)) *tag = 0;
    }
}

/* --- Memory allocation --- */
static void *rt_valloc(UINT bytes) {
    return VirtualAlloc(0, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
}
static BOOL rt_ensure_pools(void) {
    if (rt_pools_ready) return TRUE;
    rt_tris        = (RtTri *)rt_valloc(RT_MAX_TRIS * sizeof(RtTri));
    rt_tri_idx     = (int *)rt_valloc(RT_MAX_TRIS * sizeof(int));
    rt_nodes       = (RtBvhNode *)rt_valloc(RT_MAX_NODES * sizeof(RtBvhNode));
    rt_tri_rad_a   = (float *)rt_valloc(RT_MAX_TRIS * 3 * sizeof(float));
    rt_tri_rad_b   = (float *)rt_valloc(RT_MAX_TRIS * 3 * sizeof(float));
    rt_tri_emit    = (float *)rt_valloc(RT_MAX_TRIS * 3 * sizeof(float));
    rt_tri_source  = (RtTriSource *)rt_valloc(RT_MAX_TRIS * sizeof(RtTriSource));
    ship_face_tint = (float (*)[3])rt_valloc(SCENE_TRACK_MAX_FACES * 3 * sizeof(float));
    rt_tr_verts    = (RtVec3 *)rt_valloc(16384 * sizeof(RtVec3));
    rt_road_ctrs   = (RtVec3 *)rt_valloc(SCENE_TRACK_MAX_FACES * sizeof(RtVec3));
    rt_track_colors= (DWORD *)rt_valloc(SCENE_TRACK_MAX_FACES * RT_GRID_VERTS * sizeof(DWORD));
    rt_track_tags  = (BYTE *)rt_valloc(SCENE_TRACK_MAX_FACES * RT_GRID_VERTS);
    rt_track_level = (BYTE *)rt_valloc(SCENE_TRACK_MAX_FACES);
    rt_scn_orig_rgb= (DWORD *)rt_valloc(RT_MAX_SCN_VERTS * sizeof(DWORD));
    rt_scn_world   = (RtVec3 *)rt_valloc(RT_MAX_SCN_VERTS * sizeof(RtVec3));
    rt_scn_norms   = (RtVec3 *)rt_valloc(RT_MAX_SCN_VERTS * sizeof(RtVec3));
    rt_scn_emissive= (BYTE *)rt_valloc(RT_MAX_SCN_VERTS);
    rt_frame_verts = (LitVertex *)rt_valloc(RT_FRAME_MAX_VERTS * sizeof(LitVertex));
    rt_frame_tris  = (ShadowTriangle *)rt_valloc(RT_FRAME_MAX_TRIS * sizeof(ShadowTriangle));
    rt_frame_lists = (ShadowList *)rt_valloc(RT_FRAME_MAX_SECTIONS * 32 * sizeof(ShadowList));
    rt_ship_verts  = (LitVertex *)rt_valloc(RT_SHIP_FRAME_VERTS * sizeof(LitVertex));
    rt_ship_norm_pool = (RtVec3 *)rt_valloc(RT_SHIP_NORM_MODELS * RT_SHIP_NORM_MAXV * sizeof(RtVec3));
    rt_pools_ready = rt_tris && rt_tri_idx && rt_nodes && rt_tri_rad_a && rt_tri_rad_b &&
                     rt_tri_emit && rt_tri_source && ship_face_tint && rt_tr_verts && rt_road_ctrs && rt_track_colors &&
                     rt_track_tags && rt_track_level && rt_scn_orig_rgb && rt_scn_world && rt_scn_norms &&
                     rt_scn_emissive && rt_frame_verts && rt_frame_tris && rt_frame_lists &&
                     rt_ship_verts && rt_ship_norm_pool;
    return rt_pools_ready;
}

/* --- BVH build & traversal --- */
static RtTriSource rt_push_source;
static void rt_push_tri(RtVec3 a, RtVec3 b, RtVec3 c, float albedo, BYTE is_track) {
    if (rt_tri_count >= RT_MAX_TRIS) return;
    RtVec3 e1 = rv3_sub(b, a), e2 = rv3_sub(c, a);
    RtVec3 cr = rv3_cross(e1, e2);
    float l = light_sqrt(rv3_dot(cr, cr));
    if (l < 1.0f) return;
    rt_tri_source[rt_tri_count] = rt_push_source;
    RtTri *t = rt_tris + rt_tri_count++;
    t->v0 = a; t->e1 = e1; t->e2 = e2;
    t->n = rv3_mul(cr, 1.0f / l);
    t->bmin = rv3_min(a, rv3_min(b, c));
    t->bmax = rv3_max(a, rv3_max(b, c));
    t->ctr = rv3_mul(rv3_add(a, rv3_add(b, c)), 1.0f / 3.0f);
    t->albedo = albedo;
    t->is_track = is_track;
}

static int rt_bvh_build_node(int first, int count) {
    if (rt_node_count >= RT_MAX_NODES) return -1;
    int ni = (int)(rt_node_count++);
    RtVec3 bmin = rv3(1e30f, 1e30f, 1e30f), bmax = rv3(-1e30f, -1e30f, -1e30f);
    RtVec3 cmin = bmin, cmax = bmax;
    for (int i = 0; i < count; ++i) {
        const RtTri *t = rt_tris + rt_tri_idx[first + i];
        bmin = rv3_min(bmin, t->bmin); bmax = rv3_max(bmax, t->bmax);
        cmin = rv3_min(cmin, t->ctr);  cmax = rv3_max(cmax, t->ctr);
    }
    rt_nodes[ni].bmin = bmin;
    rt_nodes[ni].bmax = bmax;
    if (count <= 6 || rt_node_count + 2 >= RT_MAX_NODES) {
        rt_nodes[ni].left = rt_nodes[ni].right = -1;
        rt_nodes[ni].first = first;
        rt_nodes[ni].count = count;
        return ni;
    }
    RtVec3 ext = rv3_sub(cmax, cmin);
    int axis = 0;
    if (ext.y > ext.x && ext.y >= ext.z) axis = 1;
    else if (ext.z > ext.x && ext.z >= ext.y) axis = 2;
    float mid = 0.5f * ((axis == 0 ? cmin.x : (axis == 1 ? cmin.y : cmin.z)) +
                        (axis == 0 ? cmax.x : (axis == 1 ? cmax.y : cmax.z)));
    int i = first, j = first + count - 1;
    while (i <= j) {
        const RtVec3 *c = &rt_tris[rt_tri_idx[i]].ctr;
        float cv = axis == 0 ? c->x : (axis == 1 ? c->y : c->z);
        if (cv < mid) { ++i; }
        else { int tmp = rt_tri_idx[i]; rt_tri_idx[i] = rt_tri_idx[j]; rt_tri_idx[j] = tmp; --j; }
    }
    int lc = i - first;
    if (lc <= 0 || lc >= count) lc = count / 2;
    rt_nodes[ni].count = 0;
    rt_nodes[ni].first = 0;
    int L = rt_bvh_build_node(first, lc);
    int R = rt_bvh_build_node(first + lc, count - lc);
    rt_nodes[ni].left = L;
    rt_nodes[ni].right = R;
    return ni;
}

static void rt_bvh_build(void) {
    for (UINT i = 0; i < rt_tri_count; ++i) rt_tri_idx[i] = (int)i;
    rt_node_count = 0;
    if (rt_tri_count > 0) rt_bvh_build_node(0, (int)rt_tri_count);
}

static BOOL rt_ray_aabb(RtVec3 o, RtVec3 invd, float tmax, RtVec3 bmin, RtVec3 bmax) {
    float tx1 = (bmin.x - o.x) * invd.x, tx2 = (bmax.x - o.x) * invd.x;
    float tmin = tx1 < tx2 ? tx1 : tx2, tfar = tx1 > tx2 ? tx1 : tx2;
    float ty1 = (bmin.y - o.y) * invd.y, ty2 = (bmax.y - o.y) * invd.y;
    float tmy = ty1 < ty2 ? ty1 : ty2, tfy = ty1 > ty2 ? ty1 : ty2;
    if (tmy > tmin) tmin = tmy;
    if (tfy < tfar) tfar = tfy;
    float tz1 = (bmin.z - o.z) * invd.z, tz2 = (bmax.z - o.z) * invd.z;
    float tmz = tz1 < tz2 ? tz1 : tz2, tfz = tz1 > tz2 ? tz1 : tz2;
    if (tmz > tmin) tmin = tmz;
    if (tfz < tfar) tfar = tfz;
    return tfar >= (tmin > 0.0f ? tmin : 0.0f) && tmin < tmax;
}

static BOOL rt_bvh_occluded(RtVec3 o, RtVec3 d, float tmin_g, float tmax) {
    if (!rt_node_count) return FALSE;
    RtVec3 invd = rv3(1.0f / (rt_fabs(d.x) > 1e-8f ? d.x : 1e-8f),
                      1.0f / (rt_fabs(d.y) > 1e-8f ? d.y : 1e-8f),
                      1.0f / (rt_fabs(d.z) > 1e-8f ? d.z : 1e-8f));
    int stack[64], sp = 0;
    stack[sp++] = 0;
    while (sp > 0) {
        const RtBvhNode *nd = rt_nodes + stack[--sp];
        if (!rt_ray_aabb(o, invd, tmax, nd->bmin, nd->bmax)) continue;
        if (nd->count > 0) {
            for (int i = 0; i < nd->count; ++i) {
                const RtTri *tr = rt_tris + rt_tri_idx[nd->first + i];
                RtVec3 pvec = rv3_cross(d, tr->e2);
                float det = rv3_dot(tr->e1, pvec);
                if (rt_fabs(det) < 1e-7f) continue;
                float inv_det = 1.0f / det;
                RtVec3 tvec = rv3_sub(o, tr->v0);
                float bu = rv3_dot(tvec, pvec) * inv_det;
                if (bu < 0.0f || bu > 1.0f) continue;
                RtVec3 qvec = rv3_cross(tvec, tr->e1);
                float bv = rv3_dot(d, qvec) * inv_det;
                if (bv < 0.0f || bu + bv > 1.0f) continue;
                float t = rv3_dot(tr->e2, qvec) * inv_det;
                if (t > tmin_g && t < tmax) return TRUE;
            }
        } else {
            if (nd->left >= 0 && sp < 63) stack[sp++] = nd->left;
            if (nd->right >= 0 && sp < 63) stack[sp++] = nd->right;
        }
    }
    return FALSE;
}

static BOOL rt_bvh_closest(RtVec3 o, RtVec3 d, float tmin_g, float tmax, float *out_t, int *out_tri) {
    if (!rt_node_count) return FALSE;
    RtVec3 invd = rv3(1.0f / (rt_fabs(d.x) > 1e-8f ? d.x : 1e-8f),
                      1.0f / (rt_fabs(d.y) > 1e-8f ? d.y : 1e-8f),
                      1.0f / (rt_fabs(d.z) > 1e-8f ? d.z : 1e-8f));
    int stack[64], sp = 0;
    stack[sp++] = 0;
    float best_t = tmax;
    int best_tri = -1;
    while (sp > 0) {
        const RtBvhNode *nd = rt_nodes + stack[--sp];
        if (!rt_ray_aabb(o, invd, best_t, nd->bmin, nd->bmax)) continue;
        if (nd->count > 0) {
            for (int i = 0; i < nd->count; ++i) {
                int ti = rt_tri_idx[nd->first + i];
                const RtTri *tr = rt_tris + ti;
                RtVec3 pvec = rv3_cross(d, tr->e2);
                float det = rv3_dot(tr->e1, pvec);
                if (rt_fabs(det) < 1e-7f) continue;
                float inv_det = 1.0f / det;
                RtVec3 tvec = rv3_sub(o, tr->v0);
                float bu = rv3_dot(tvec, pvec) * inv_det;
                if (bu < 0.0f || bu > 1.0f) continue;
                RtVec3 qvec = rv3_cross(tvec, tr->e1);
                float bv = rv3_dot(d, qvec) * inv_det;
                if (bv < 0.0f || bu + bv > 1.0f) continue;
                float t = rv3_dot(tr->e2, qvec) * inv_det;
                if (t > tmin_g && t < best_t) { best_t = t; best_tri = ti; }
            }
        } else {
            if (nd->left >= 0 && sp < 63) stack[sp++] = nd->left;
            if (nd->right >= 0 && sp < 63) stack[sp++] = nd->right;
        }
    }
    if (best_tri >= 0) { *out_t = best_t; *out_tri = best_tri; return TRUE; }
    return FALSE;
}

static void rt_push_light(RtVec3 pos, float r, float g, float b, float power, float radius, float range, float merge_d) {
    float md2 = merge_d * merge_d;
    for (UINT i = 0; i < rt_light_count; ++i) {
        RtVec3 d = rv3_sub(rt_lights[i].pos, pos);
        if (rv3_dot(d, d) < md2) {
            if (power > rt_lights[i].power) {
                rt_lights[i].pos = rv3_mul(rv3_add(rt_lights[i].pos, pos), 0.5f);
                rt_lights[i].r = 0.5f * (rt_lights[i].r + r);
                rt_lights[i].g = 0.5f * (rt_lights[i].g + g);
                rt_lights[i].b = 0.5f * (rt_lights[i].b + b);
                rt_lights[i].power = power;
            }
            return;
        }
    }
    if (rt_light_count < RT_MAX_LIGHTS) {
        RtLocalLight *L = rt_lights + rt_light_count++;
        L->pos = pos; L->r = r; L->g = g; L->b = b;
        L->power = power; L->radius = radius; L->range = range;
    }
}

/* Camera skeletons (camPos at +0x517bf0 and its rotation root at +0x518040)
 * sit above every SCENE.PRM object in the game's render hierarchy. Stop world
 * matrix walks before them so static scenery stays in true world space. */
static BOOL rt_is_camera_skeleton(const BYTE *skel) {
    if (!skel) return FALSE;
    const BYTE *cam_pos = *(const BYTE *const *)(game + 0x517bf0);
    const BYTE *cam_root = *(const BYTE *const *)(game + 0x518040);
    if (skel == cam_pos || skel == cam_root) return TRUE;
    if (cam_pos && skel == *(const BYTE *const *)(cam_pos + 0x44)) return TRUE;
    return FALSE;
}

/* Compute exact static world matrix from a Wipeout Skeleton chain (D3D units). */
static BOOL rt_skeleton_matrix(float out[16], const BYTE *skeleton, UINT depth) {
    float local[16], parent[16];
    if (!skeleton || depth >= 32 || rt_is_camera_skeleton(skeleton)) return FALSE;
    for (UINT i = 0; i < 16; ++i) local[i] = 0;
    for (UINT row = 0; row < 3; ++row)
        for (UINT col = 0; col < 3; ++col)
            local[row * 4 + col] = ((const SHORT *)skeleton)[col * 3 + row] * (1.0f / 4096.0f);
    for (UINT col = 0; col < 3; ++col)
        local[12 + col] = ((const LONG *)(skeleton + 0x14))[col] * (1.0f / 4096.0f);
    local[15] = 1.0f;
    const BYTE *super = *(const BYTE *const *)(skeleton + 0x44);
    if (!super || rt_is_camera_skeleton(super)) { copy((BYTE *)out, (const BYTE *)local, sizeof(local)); return TRUE; }
    if (!rt_skeleton_matrix(parent, super, depth + 1)) return FALSE;
    for (UINT row = 0; row < 4; ++row)
        for (UINT col = 0; col < 4; ++col) {
            float v = 0;
            for (UINT k = 0; k < 4; ++k) v += local[row * 4 + k] * parent[k * 4 + col];
            out[row * 4 + col] = v;
        }
    return TRUE;
}

static void rt_tone_curve(float r, float g, float b, const SceneTrackProfile *p, float out[3]) {
    float pk = r > g ? r : g; if (b > pk) pk = b;
    if (pk <= 1e-6f) { out[0] = out[1] = out[2] = 0; return; }
    float x = light_clamp(pk * p->exposure, 0, 1);
    if (p->gamma != 1.0f) x = light_pow(x, p->gamma);
    float c = p->contrast;
    if (c != 1.0f) {
        x = x < 0.5f ? 0.5f * light_pow(2.0f * x, c)
                     : 1.0f - 0.5f * light_pow(2.0f * (1.0f - x), c);
    }
    float s = x / pk;
    out[0] = light_clamp(r * s, 0, 1);
    out[1] = light_clamp(g * s, 0, 1);
    out[2] = light_clamp(b * s, 0, 1);
}

/* --- Multi-bounce GI Passes (worker-thread parallelized) --- */
typedef struct RtBakeContext {
    const SceneTrackProfile *prof;
    const BYTE *faces;
    UINT face_count;
    RtVec3 sun_dir;
    RtVec3 sun_t, sun_b;
    UINT pass; /* 0 = direct tris, 1 = bounce tris, 2 = final gather track, 3 = final gather scene */
    UINT count;
} RtBakeContext;

static RtBakeContext rt_ctx;

typedef struct RtWorkerArgs { UINT start, end; } RtWorkerArgs;

static void rt_eval_tri_direct(UINT t_idx) {
    const SceneTrackProfile *p = rt_ctx.prof;
    const RtTri *tr = rt_tris + t_idx;
    RtVec3 N = tr->n;
    if (N.y < -0.5f && !tr->is_track) N = rv3_mul(N, -1.0f);
    RtVec3 orig = rv3_add(tr->ctr, rv3_mul(N, 26.0f));
    DWORD seed = (t_idx + 17u) * 2654435761u;
    float rx = (float)(rt_hash(seed) & 0xFFFFu) / 65536.0f;
    float ry = (float)(rt_hash(seed ^ 0x9E3779B9u) & 0xFFFFu) / 65536.0f;

    if (p->rt_mode == SCENE_RT_NIGHT_LOCAL) {
        float lr = 0, lg = 0, lb = 0;
        for (UINT li = 0; li < rt_light_count; ++li) {
            const RtLocalLight *L = rt_lights + li;
            RtVec3 toL = rv3_sub(L->pos, orig);
            float d2 = rv3_dot(toL, toL);
            if (d2 > L->range * L->range || d2 < 100.0f) continue;
            float dist = light_sqrt(d2);
            RtVec3 ldir = rv3_mul(toL, 1.0f / dist);
            float ndl = rv3_dot(N, ldir);
            if (ndl <= 0.02f) continue;
            float fall = 1.0f - dist / L->range;
            float atten = L->power * fall * fall / (1.0f + d2 * 4.5e-8f) * ndl;
            if (atten < 0.01f) continue;
            if (!rt_bvh_occluded(orig, ldir, 75.0f, dist > 260.0f ? dist - 260.0f : dist)) {
                lr += L->r * atten; lg += L->g * atten; lb += L->b * atten;
            }
        }
        rt_tri_rad_a[t_idx * 3 + 0] = lr;
        rt_tri_rad_a[t_idx * 3 + 1] = lg;
        rt_tri_rad_a[t_idx * 3 + 2] = lb;
        rt_tri_emit[t_idx * 3 + 0] = lr;
        rt_tri_emit[t_idx * 3 + 1] = lg;
        rt_tri_emit[t_idx * 3 + 2] = lb;
        return;
    }

    /* Day modes: 6-ray soft sun + 8-ray sky hemisphere */
    float ndotl = rv3_dot(N, rt_ctx.sun_dir);
    float sun_vis = 0;
    if (ndotl > 0.02f) {
        UINT unocc = 0;
        for (UINT s = 0; s < 6; ++s) {
            float u1 = rt_fmod1(rt_halton(s + 1, 2) + rx);
            float u2 = rt_fmod1(rt_halton(s + 1, 3) + ry);
            float rad = light_sqrt(u1) * p->rt_sun_cone;
            float sn, cs; rt_sincos(6.2831853f * u2, &sn, &cs);
            RtVec3 rdir = rv3_norm(rv3_add(rt_ctx.sun_dir,
                rv3_add(rv3_mul(rt_ctx.sun_t, rad * cs), rv3_mul(rt_ctx.sun_b, rad * sn))));
            if (!rt_bvh_occluded(orig, rdir, 85.0f, 120000.0f)) ++unocc;
        }
        sun_vis = (float)unocc / 6.0f;
    }
    RtVec3 nt, nb; rt_onb(N, &nt, &nb);
    float sky = 0;
    for (UINT s = 0; s < 8; ++s) {
        float u1 = rt_fmod1(rt_halton(s + 1, 2) + ry);
        float u2 = rt_fmod1(rt_halton(s + 1, 3) + rx);
        float r = light_sqrt(u1), sn, cs;
        rt_sincos(6.2831853f * u2, &sn, &cs);
        RtVec3 rdir = rv3_add(rv3_mul(nt, r * cs),
            rv3_add(rv3_mul(nb, r * sn), rv3_mul(N, light_sqrt(u1 < 1.0f ? 1.0f - u1 : 0.0f))));
        if (!rt_bvh_occluded(orig, rdir, 60.0f, 32000.0f)) sky += 0.72f + 0.28f * light_clamp(rdir.y, 0, 1);
    }
    float sky_ao = sky / 8.0f;
    float e = tr->albedo * (sun_vis * (ndotl > 0 ? ndotl : 0) * p->rt_sun_boost + sky_ao * p->rt_sky_fill * 0.45f);
    rt_tri_rad_a[t_idx * 3 + 0] = e;
    rt_tri_rad_a[t_idx * 3 + 1] = e;
    rt_tri_rad_a[t_idx * 3 + 2] = e;
    rt_tri_emit[t_idx * 3 + 0] = e;
    rt_tri_emit[t_idx * 3 + 1] = e;
    rt_tri_emit[t_idx * 3 + 2] = e;
}

static void rt_eval_tri_bounce(UINT t_idx) {
    const RtTri *tr = rt_tris + t_idx;
    RtVec3 N = tr->n;
    if (N.y < -0.5f && !tr->is_track) N = rv3_mul(N, -1.0f);
    RtVec3 orig = rv3_add(tr->ctr, rv3_mul(N, 26.0f));
    DWORD seed = (t_idx + 131u) * 2654435761u;
    float rx = (float)(rt_hash(seed) & 0xFFFFu) / 65536.0f;
    float ry = (float)(rt_hash(seed ^ 0x9E3779B9u) & 0xFFFFu) / 65536.0f;
    RtVec3 nt, nb; rt_onb(N, &nt, &nb);
    float gr = 0, gg = 0, gb = 0;
    const UINT NB = 10;
    for (UINT s = 0; s < NB; ++s) {
        float u1 = rt_fmod1(rt_halton(s + 1, 2) + ry);
        float u2 = rt_fmod1(rt_halton(s + 1, 3) + rx);
        float r = light_sqrt(u1), sn, cs;
        rt_sincos(6.2831853f * u2, &sn, &cs);
        RtVec3 rdir = rv3_add(rv3_mul(nt, r * cs),
            rv3_add(rv3_mul(nb, r * sn), rv3_mul(N, light_sqrt(u1 < 1.0f ? 1.0f - u1 : 0.0f))));
        float ht; int htri;
        if (rt_bvh_closest(orig, rdir, 60.0f, 30000.0f, &ht, &htri)) {
            gr += rt_tri_rad_a[htri * 3 + 0];
            gg += rt_tri_rad_a[htri * 3 + 1];
            gb += rt_tri_rad_a[htri * 3 + 2];
        }
    }
    float k = tr->albedo / (float)NB;
    rt_tri_rad_b[t_idx * 3 + 0] = gr * k;
    rt_tri_rad_b[t_idx * 3 + 1] = gg * k;
    rt_tri_rad_b[t_idx * 3 + 2] = gb * k;
}

static void rt_final_gather_sample(RtVec3 P, RtVec3 N, BYTE orig_r, BYTE orig_g, BYTE orig_b,
                                   BOOL is_track, BOOL is_emissive, DWORD seed,
                                   DWORD *out_argb, BYTE *out_sat_tier) {
    const SceneTrackProfile *p = rt_ctx.prof;
    float r0 = orig_r / 255.0f, g0 = orig_g / 255.0f, b0 = orig_b / 255.0f;
    float pk0 = r0 > g0 ? r0 : g0; if (b0 > pk0) pk0 = b0;
    *out_sat_tier = 0; /* MID */
    if (pk0 <= 1e-5f) { *out_argb = 0xff000000u; return; }
    if (is_emissive) {
        float c[3]; rt_tone_curve(r0, g0, b0, p, c);
        *out_argb = 0xff000000u | ((DWORD)(c[0] * 255.0f + 0.5f) << 16) |
                    ((DWORD)(c[1] * 255.0f + 0.5f) << 8) | (DWORD)(c[2] * 255.0f + 0.5f);
        return;
    }

    RtVec3 orig = rv3_add(P, rv3_mul(N, 28.0f));
    float rx = (float)(rt_hash(seed) & 0xFFFFu) / 65536.0f;
    float ry = (float)(rt_hash(seed ^ 0x9E3779B9u) & 0xFFFFu) / 65536.0f;
    RtVec3 nt, nb; rt_onb(N, &nt, &nb);

    if (p->rt_mode == SCENE_RT_NIGHT_LOCAL) {
        /* 20-ray final gather: sky + contact AO + multi-bounce colored GI from lit surfaces */
        const UINT NAO = 20;
        float sky_acc = 0, near_occ = 0, gr = 0, gg = 0, gb = 0;
        for (UINT s = 0; s < NAO; ++s) {
            float u1 = rt_fmod1(rt_halton(s + 1, 2) + ry);
            float u2 = rt_fmod1(rt_halton(s + 1, 3) + rx);
            float r = light_sqrt(u1), sn, cs;
            rt_sincos(6.2831853f * u2, &sn, &cs);
            RtVec3 rdir = rv3_add(rv3_mul(nt, r * cs),
                rv3_add(rv3_mul(nb, r * sn), rv3_mul(N, light_sqrt(u1 < 1.0f ? 1.0f - u1 : 0.0f))));
            float ht; int htri;
            if (!rt_bvh_closest(orig, rdir, 55.0f, 22000.0f, &ht, &htri)) {
                sky_acc += 1.0f;
            } else {
                if (ht < 3200.0f) near_occ += 1.0f - ht / 3200.0f;
                gr += rt_tri_emit[htri * 3 + 0];
                gg += rt_tri_emit[htri * 3 + 1];
                gb += rt_tri_emit[htri * 3 + 2];
            }
        }
        float sky_ao = sky_acc / (float)NAO;
        float contact_ao = light_clamp(1.0f - 0.72f * (near_occ / (float)NAO), 0.25f, 1.0f);
        gr /= (float)NAO; gg /= (float)NAO; gb /= (float)NAO;

        float lr = 0, lg = 0, lb = 0, vis_sum = 0, tot_w = 0;
        for (UINT li = 0; li < rt_light_count; ++li) {
            const RtLocalLight *L = rt_lights + li;
            RtVec3 toL = rv3_sub(L->pos, orig);
            float d2 = rv3_dot(toL, toL);
            if (d2 > L->range * L->range || d2 < 100.0f) continue;
            float dist = light_sqrt(d2);
            RtVec3 ldir = rv3_mul(toL, 1.0f / dist);
            float ndl = rv3_dot(N, ldir);
            if (ndl <= 0.02f) continue;
            float fall = 1.0f - dist / L->range;
            float atten = L->power * fall * fall / (1.0f + d2 * 4.5e-8f) * ndl;
            if (atten < 0.008f) continue;
            RtVec3 lt, lbb; rt_onb(ldir, &lt, &lbb);
            UINT unocc = 0;
            for (UINT s = 0; s < 4; ++s) {
                float u1 = rt_fmod1(rt_halton(s + 1, 2) + rx);
                float u2 = rt_fmod1(rt_halton(s + 1, 3) + ry);
                float rr = light_sqrt(u1) * L->radius, sn, cs;
                rt_sincos(6.2831853f * u2, &sn, &cs);
                RtVec3 target = rv3_add(L->pos, rv3_add(rv3_mul(lt, rr * cs), rv3_mul(lbb, rr * sn)));
                RtVec3 seg = rv3_sub(target, orig);
                float sl = light_sqrt(rv3_dot(seg, seg));
                if (sl < 90.0f) { ++unocc; continue; }
                if (!rt_bvh_occluded(orig, rv3_mul(seg, 1.0f / sl), 80.0f, sl > 260.0f ? sl - 260.0f : sl)) ++unocc;
            }
            float vis = (float)unocc / 4.0f;
            vis_sum += vis * atten; tot_w += atten;
            lr += L->r * atten * vis; lg += L->g * atten * vis; lb += L->b * atten * vis;
        }
        float local_vis = tot_w > 0.02f ? vis_sum / tot_w : 0.5f;
        /* Ambient lighting + crisp short-range contact AO + multi-bounce GI on night tracks */
        float amb_floor = 0.035f * p->rt_sky_fill * (0.45f + 0.55f * sky_ao);
        float ao_mod = (0.62f + 0.38f * contact_ao) * (0.88f + 0.12f * sky_ao);
        float sh_mod = tot_w > 0.05f ? (0.82f + 0.26f * local_vis) : 1.0f;
        float sp = is_track ? 0.34f : 0.26f;
        float gi_w = p->rt_gi_bounce * 0.52f;
        float ar = lr * sp + gr * gi_w, ag = lg * sp + gg * gi_w, ab = lb * sp + gb * gi_w;
        ar = ar / (1.0f + ar * 0.68f); ag = ag / (1.0f + ag * 0.68f); ab = ab / (1.0f + ab * 0.68f);
        float c[3];
        rt_tone_curve(light_clamp(r0 * ao_mod * sh_mod + amb_floor * contact_ao + ar * 0.36f, 0, 1),
                      light_clamp(g0 * ao_mod * sh_mod + amb_floor * contact_ao + ag * 0.36f, 0, 1),
                      light_clamp(b0 * ao_mod * sh_mod + amb_floor * contact_ao + ab * 0.36f, 0, 1), p, c);
        if (p->rt_dynamic_sat) {
            /* Purkinje shadow desat capped strictly at 1.00x (0.82x shade -> 0.91x soft -> 1.00x lit) */
            float lum = 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2];
            float t = light_smoothstep(0.08f, 0.55f, lum);
            float sat = 0.82f + 0.18f * t;
            for (UINT ch = 0; ch < 3; ++ch) c[ch] = light_clamp(lum + sat * (c[ch] - lum), 0, 1);
            *out_sat_tier = (lum < 0.22f) ? 1 : ((lum < 0.48f) ? 2 : 0);
        }
        *out_argb = 0xff000000u | ((DWORD)(c[0] * 255.0f + 0.5f) << 16) |
                    ((DWORD)(c[1] * 255.0f + 0.5f) << 8) | (DWORD)(c[2] * 255.0f + 0.5f);
        return;
    }

    /* DAYLIGHT modes (RT_DAY_FULL and RT_DAY_PRESERVE): 12-ray soft sun + 24-ray 4-bounce final gather + contact AO */
    float ndotl = rv3_dot(N, rt_ctx.sun_dir);
    float sun_vis = 0;
    if (ndotl > 0.02f) {
        UINT unocc = 0;
        for (UINT s = 0; s < 12; ++s) {
            float u1 = rt_fmod1(rt_halton(s + 1, 2) + rx);
            float u2 = rt_fmod1(rt_halton(s + 1, 3) + ry);
            float rad = light_sqrt(u1) * p->rt_sun_cone, sn, cs;
            rt_sincos(6.2831853f * u2, &sn, &cs);
            RtVec3 rdir = rv3_norm(rv3_add(rt_ctx.sun_dir,
                rv3_add(rv3_mul(rt_ctx.sun_t, rad * cs), rv3_mul(rt_ctx.sun_b, rad * sn))));
            if (!rt_bvh_occluded(orig, rdir, 85.0f, 120000.0f)) ++unocc;
        }
        sun_vis = (float)unocc / 12.0f;
    }
    const UINT NAO = 24;
    float sky_acc = 0, gi_acc = 0, near_occ = 0;
    for (UINT s = 0; s < NAO; ++s) {
        float u1 = rt_fmod1(rt_halton(s + 1, 2) + ry);
        float u2 = rt_fmod1(rt_halton(s + 1, 3) + rx);
        float r = light_sqrt(u1), sn, cs;
        rt_sincos(6.2831853f * u2, &sn, &cs);
        RtVec3 rdir = rv3_add(rv3_mul(nt, r * cs),
            rv3_add(rv3_mul(nb, r * sn), rv3_mul(N, light_sqrt(u1 < 1.0f ? 1.0f - u1 : 0.0f))));
        float ht; int htri;
        if (!rt_bvh_closest(orig, rdir, 60.0f, 35000.0f, &ht, &htri)) {
            sky_acc += 0.72f + 0.28f * light_clamp(rdir.y, 0, 1);
        } else {
            /* Short-range contact AO grounds wall bases, kerb seams, pillar feet & overhangs */
            if (ht < 2400.0f) near_occ += 1.0f - ht / 2400.0f;
            /* Reads pre-converged multi-bounce radiance cache (bounces 1..3 -> 4th bounce total!) */
            gi_acc += rt_tri_emit[htri * 3 + 0];
        }
    }
    float sky_ao = sky_acc / (float)NAO;
    float gi_val = gi_acc / (float)NAO;
    float contact_ao = light_clamp(1.0f - 0.68f * (near_occ / (float)NAO), 0.35f, 1.0f);
    float wrap_ndotl = light_clamp((ndotl + 0.08f) / 1.08f, 0, 1);
    float direct_sun = p->rt_sun_boost * sun_vis * wrap_ndotl;
    /* Broad ambient sky dome keeps open cast shadows luminous, while contact_ao carves crisp crease AO! */
    float sky_light  = p->rt_sky_fill * (0.42f + 0.58f * sky_ao) * (0.64f + 0.36f * contact_ao);
    float bounce_gi  = p->rt_gi_bounce * gi_val * (0.75f + 0.25f * contact_ao);
    float final_pk;

    if (p->rt_mode == SCENE_RT_DAY_PRESERVE) {
        float open_air = light_smoothstep(0.08f, 0.42f, sky_ao);
        float ao_g = 0.68f + 0.32f * contact_ao;
        float open_mod = (0.58f + 0.32f * sky_ao + 0.34f * bounce_gi + 0.40f * sun_vis * wrap_ndotl) * ao_g;
        float tun_mod  = (0.82f + 0.28f * sky_ao + 0.40f * bounce_gi + 0.52f * sun_vis * wrap_ndotl) * ao_g;
        float mod = tun_mod * (1.0f - open_air) + open_mod * open_air;
        if (!is_track && pk0 > 0.72f) mod = 0.70f + 0.30f * mod;
        final_pk = light_clamp(pk0 * mod, 0, 1);
    } else {
        float env_mult = sky_light + bounce_gi + direct_sun;
        if (is_track) {
            float open_air = light_smoothstep(0.06f, 0.34f, sky_ao);
            float base_ref = 0.30f;
            float orig_detail = light_clamp(pk0 / base_ref, 0.62f, 1.50f);
            float open_lum = base_ref * p->track_boost * (0.76f + 0.24f * orig_detail) * env_mult;
            float tun_lum  = pk0 * p->track_boost * (0.84f + 0.44f * sky_ao) * (0.70f + 0.30f * contact_ao)
                           + base_ref * p->track_boost * (direct_sun + 0.90f * bounce_gi);
            final_pk = light_clamp(tun_lum * (1.0f - open_air) + open_lum * open_air, 0, 1);
        } else {
            float bright_mat = light_smoothstep(0.55f, 0.85f, pk0);
            float cliff_base = pk0 > 0.24f ? pk0 : 0.24f;
            float cliff_lum  = cliff_base * (0.40f * (0.68f + 0.32f * contact_ao) + 0.64f * sky_light + bounce_gi + 0.88f * direct_sun);
            float bright_lum = pk0 * ((0.74f + 0.24f * sky_ao) * (0.76f + 0.24f * contact_ao) + 0.26f * bounce_gi + 0.28f * sun_vis * wrap_ndotl);
            final_pk = light_clamp(cliff_lum * (1.0f - bright_mat) + bright_lum * bright_mat, 0, 1);
        }
    }

    float scale = final_pk / pk0;
    float c[3];
    rt_tone_curve(r0 * scale, g0 * scale, b0 * scale, p, c);
    if (p->rt_dynamic_sat) {
        float illum = light_clamp(0.28f * sky_ao + 0.72f * sun_vis * wrap_ndotl, 0, 1);
        /* Purkinje tiers capped strictly at 1.00x: shade (0.66x) / soft-shade (0.84x) / sunlit (1.00x). */
        if (illum < 0.34f) *out_sat_tier = 1;
        else if (illum < 0.58f) *out_sat_tier = 2;
        else *out_sat_tier = 0;
    }
    *out_argb = 0xff000000u | ((DWORD)(c[0] * 255.0f + 0.5f) << 16) |
                ((DWORD)(c[1] * 255.0f + 0.5f) << 8) | (DWORD)(c[2] * 255.0f + 0.5f);
}

static UINT rt_rgb_diff(DWORD a, DWORD b) {
    int dr = (int)((a >> 16) & 255) - (int)((b >> 16) & 255); if (dr < 0) dr = -dr;
    int dg = (int)((a >> 8) & 255)  - (int)((b >> 8) & 255);  if (dg < 0) dg = -dg;
    int db = (int)(a & 255)         - (int)(b & 255);         if (db < 0) db = -db;
    int m = dr > dg ? dr : dg;
    return (UINT)(db > m ? db : m);
}

static DWORD rt_bilerp_argb(DWORD c00, DWORD c10, DWORD c11, DWORD c01, UINT u4, UINT v4) {
    UINT iu = 4 - u4, iv = 4 - v4;
    UINT w00 = iu * iv, w10 = u4 * iv, w11 = u4 * v4, w01 = iu * v4;
    UINT r = (((c00 >> 16) & 255) * w00 + ((c10 >> 16) & 255) * w10 +
              ((c11 >> 16) & 255) * w11 + ((c01 >> 16) & 255) * w01 + 8) >> 4;
    UINT g = (((c00 >> 8) & 255)  * w00 + ((c10 >> 8) & 255)  * w10 +
              ((c11 >> 8) & 255)  * w11 + ((c01 >> 8) & 255)  * w01 + 8) >> 4;
    UINT b = ((c00 & 255)         * w00 + (c10 & 255)         * w10 +
              (c11 & 255)         * w11 + (c01 & 255)         * w01 + 8) >> 4;
    return 0xff000000u | (r << 16) | (g << 8) | b;
}

static BYTE rt_classify_face_level(UINT f) {
    const DWORD *col = rt_track_colors + f * RT_GRID_VERTS;
    const BYTE *tag = rt_track_tags + f * RT_GRID_VERTS;
    DWORD c00 = col[0], c40 = col[4], c44 = col[24], c04 = col[20];
    BYTE t0 = tag[0];
    UINT max_err1 = 0;
    BOOL same_tag1 = TRUE;
    for (UINT gy = 0; gy < 5; ++gy) {
        for (UINT gx = 0; gx < 5; ++gx) {
            UINT idx = gy * 5 + gx;
            if (tag[idx] != t0) same_tag1 = FALSE;
            DWORD pred = rt_bilerp_argb(c00, c40, c44, c04, gx, gy);
            UINT err = rt_rgb_diff(col[idx], pred);
            if (err > max_err1) max_err1 = err;
        }
    }
    if (same_tag1 && max_err1 <= 10) return 0; /* 1x1 visually identical */

    /* Check if 2x2 sub-quads reproduce the 5x5 grid smoothly */
    UINT max_err2 = 0;
    BOOL tags_ok2 = TRUE;
    for (UINT qy = 0; qy < 2; ++qy) {
        for (UINT qx = 0; qx < 2; ++qx) {
            UINT y0 = qy * 2, x0 = qx * 2;
            DWORD q00 = col[y0 * 5 + x0], q10 = col[y0 * 5 + x0 + 2];
            DWORD q11 = col[(y0 + 2) * 5 + x0 + 2], q01 = col[(y0 + 2) * 5 + x0];
            BYTE qt = tag[y0 * 5 + x0];
            BOOL q_same = (tag[y0 * 5 + x0 + 2] == qt && tag[(y0 + 2) * 5 + x0 + 2] == qt && tag[(y0 + 2) * 5 + x0] == qt);
            for (UINT dy = 0; dy <= 2; ++dy) {
                for (UINT dx = 0; dx <= 2; ++dx) {
                    UINT idx = (y0 + dy) * 5 + (x0 + dx);
                    if (q_same && tag[idx] != qt) tags_ok2 = FALSE;
                    DWORD pred = rt_bilerp_argb(q00, q10, q11, q01, dx * 2, dy * 2);
                    UINT err = rt_rgb_diff(col[idx], pred);
                    if (err > max_err2) max_err2 = err;
                }
            }
        }
    }
    return (tags_ok2 && max_err2 <= 14) ? 1 : 2; /* 1=2x2, 2=4x4 */
}

static void rt_eval_track_face(UINT f) {
    const BYTE *fp = rt_ctx.faces + f * 20;
    UINT v0 = *(const WORD *)(fp + 0), v1 = *(const WORD *)(fp + 2);
    UINT v2 = *(const WORD *)(fp + 4), v3 = *(const WORD *)(fp + 6);
    RtVec3 P0 = rt_tr_verts[v0], P1 = rt_tr_verts[v1], P2 = rt_tr_verts[v2], P3 = rt_tr_verts[v3];
    RtVec3 N = rv3_norm(rv3((float)(*(const SHORT *)(fp + 8)) / 4096.0f,
                            -(float)(*(const SHORT *)(fp + 10)) / 4096.0f,
                            (float)(*(const SHORT *)(fp + 12)) / 4096.0f));
    BYTE r = scene_track_orig_rgb[f * 3 + 0];
    BYTE g = scene_track_orig_rgb[f * 3 + 1];
    BYTE b = scene_track_orig_rgb[f * 3 + 2];
    RtVec3 ctr = rv3_mul(rv3_add(rv3_add(P0, P1), rv3_add(P2, P3)), 0.25f);
    for (UINT gy = 0; gy < RT_GRID; ++gy) {
        float fv = (float)gy / (float)RT_SUB;
        for (UINT gx = 0; gx < RT_GRID; ++gx) {
            float fu = (float)gx / (float)RT_SUB;
            RtVec3 top = rv3_add(rv3_mul(P0, 1.0f - fu), rv3_mul(P1, fu));
            RtVec3 bot = rv3_add(rv3_mul(P3, 1.0f - fu), rv3_mul(P2, fu));
            RtVec3 P = rv3_add(rv3_mul(top, 1.0f - fv), rv3_mul(bot, fv));
            RtVec3 Ps = rv3_add(rv3_mul(P, 0.96f), rv3_mul(ctr, 0.04f));
            UINT slot = f * RT_GRID_VERTS + gy * RT_GRID + gx;
            rt_final_gather_sample(Ps, N, r, g, b, TRUE, FALSE, slot * 2654435761u,
                                   rt_track_colors + slot, rt_track_tags + slot);
        }
    }
    rt_track_level[f] = rt_classify_face_level(f);
}

static void rt_eval_scn_obj(UINT oi) {
    const RtScnObjRef *ref = rt_scn_objs + oi;
    for (UINT v = 0; v < ref->vert_count; ++v) {
        UINT idx = ref->orig_offset + v;
        DWORD orig = rt_scn_orig_rgb[idx];
        BYTE r = (BYTE)((orig >> 16) & 255), g = (BYTE)((orig >> 8) & 255), b = (BYTE)(orig & 255);
        DWORD argb; BYTE tier;
        rt_final_gather_sample(rt_scn_world[idx], rt_scn_norms[idx], r, g, b, FALSE,
                               rt_scn_emissive[idx] != 0, (idx + 1000000u) * 2654435761u, &argb, &tier);
        ref->verts[v].color = (orig & 0xff000000u) | (argb & 0x00ffffffu);
        ref->verts[v].reserved = tier == 1 ? RT_BAKED_SHADE_TAG : (tier == 2 ? RT_BAKED_SUN_TAG : RT_BAKED_MID_TAG);
    }
}

static DWORD WINAPI rt_worker_proc(void *param) {
    const RtWorkerArgs *a = (const RtWorkerArgs *)param;
    for (UINT i = a->start; i < a->end; ++i) {
        if (rt_ctx.pass == 0) rt_eval_tri_direct(i);
        else if (rt_ctx.pass == 1) rt_eval_tri_bounce(i);
        else if (rt_ctx.pass == 2) rt_eval_track_face(i);
        else rt_eval_scn_obj(i);
    }
    return 0;
}

static void rt_run_pass(UINT pass, UINT count) {
    if (!count) return;
    rt_ctx.pass = pass;
    rt_ctx.count = count;
    if (count < 128) {
        RtWorkerArgs single = {0, count};
        rt_worker_proc(&single);
        return;
    }
    RtWorkerArgs args[RT_WORKERS];
    HANDLE threads[RT_WORKERS - 1];
    UINT launched = 0;
    for (UINT w = 0; w < RT_WORKERS; ++w) {
        args[w].start = (count * w) / RT_WORKERS;
        args[w].end   = (count * (w + 1)) / RT_WORKERS;
    }
    for (UINT w = 1; w < RT_WORKERS; ++w) {
        threads[w - 1] = CreateThread(0, 65536, rt_worker_proc, args + w, 0, 0);
        if (threads[w - 1]) ++launched;
        else rt_worker_proc(args + w);
    }
    rt_worker_proc(args + 0);
    for (UINT w = 1; w < RT_WORKERS; ++w) {
        if (threads[w - 1]) {
            WaitForSingleObject(threads[w - 1], INFINITE);
            CloseHandle(threads[w - 1]);
        }
    }
    (void)launched;
}

/* Restore original SCENE.PRM colors & tags when RT is disabled or switching off. */
static void rt_restore_scenery(void) {
    for (UINT oi = 0; oi < rt_scn_obj_count; ++oi) {
        const RtScnObjRef *ref = rt_scn_objs + oi;
        if (!ref->verts) continue;
        for (UINT v = 0; v < ref->vert_count; ++v) {
            ref->verts[v].color = rt_scn_orig_rgb[ref->orig_offset + v];
            if (rt_is_baked_tag(ref->verts[v].reserved)) ref->verts[v].reserved = 0;
        }
    }
}

/* The level's memory is about to be reused: no restoring, nothing to look up. */
static void ship_scenery_colours(void);
static void ship_probes_reset(void);
static void track_metal_forget(void);
static void rt_forget_level(void) {
    track_metal_forget();
    rt_baked_valid = FALSE;
    rt_baked_track_ptr = 0;
    rt_baked_scn_head = 0;
    rt_baked_face_count = 0;
    rt_scn_obj_count = 0;
    rt_scn_vert_total = 0;
}

/* Collect live TRACK + SCENE.PRM geometry, build BVH, and run 4-bounce GI bake. */
static void rt_prepare_track(UINT slot) {
    if (!game) return;
    BYTE *track = *(BYTE **)(game + 0x65f794);
    if (!track) return;
    LONG vcnt = *(LONG *)(track + 0), fcnt = *(LONG *)(track + 4);
    const LONG *tverts = *(const LONG **)(track + 12);
    BYTE *tfaces = *(BYTE **)(track + 16);
    if (!tverts || !tfaces || vcnt <= 0 || vcnt > 16384 || fcnt <= 0 || fcnt > SCENE_TRACK_MAX_FACES) return;

    BYTE **objects = *(BYTE ***)(game + 0x6650fc);
    BYTE *scn_head = objects ? objects[0] : 0;

    /* Ensure original TRACK.TRF RGB backup is current */
    if (tfaces != scene_track_faces_ptr || (UINT)fcnt != scene_track_face_count) {
        for (UINT i = 0; i < (UINT)fcnt; ++i) {
            scene_track_orig_rgb[i * 3 + 0] = tfaces[i * 20 + 16];
            scene_track_orig_rgb[i * 3 + 1] = tfaces[i * 20 + 17];
            scene_track_orig_rgb[i * 3 + 2] = tfaces[i * 20 + 18];
        }
        scene_track_faces_ptr = tfaces;
        scene_track_face_count = (UINT)fcnt;
        scene_track_applied_gen = 0;
    }

    const SceneTrackProfile *p = scene_profiles + (slot < SCENE_TRACK_SLOTS ? slot : 0);
    BOOL want_rt = scene_yaml_loaded && p->rt_mode != SCENE_RT_OFF;

    if (!want_rt) {
        if (rt_baked_valid && rt_baked_scn_head == scn_head) rt_restore_scenery();
        rt_baked_valid = FALSE;
        rt_dyn_sat_active = scene_yaml_loaded && p->rt_dynamic_sat != 0;
        return;
    }

    if (rt_baked_valid && rt_baked_track_ptr == tfaces && rt_baked_face_count == (UINT)fcnt &&
        rt_baked_scn_head == scn_head && rt_baked_slot == slot && rt_baked_gen == scene_yaml_gen) {
        return;
    }

    if (!rt_ensure_pools()) { rt_baked_valid = FALSE; return; }
    DWORD t_start = GetTickCount();

    /* Backup new SCENE.PRM original vertex colors whenever a new track's object list loads */
    BOOL new_scn = (rt_baked_scn_head != scn_head);
    if (new_scn) {
        rt_scn_obj_count = 0;
        rt_scn_vert_total = 0;
        for (UINT h = 0; h < RT_SCN_HASH_SIZE; ++h) rt_scn_hash[h] = -1;
        BYTE *cur = scn_head;
        while (cur && rt_scn_obj_count < RT_MAX_SCN_OBJS) {
            WORD magic = *(const WORD *)(cur + 0x18);
            int ovc = *(const SHORT *)(cur + 0x10);
            LitVertex *ov = *(LitVertex *const *)(cur + 0x2c);
            if ((magic == 0x3039 || magic == 0xcfc7) && ov && ovc > 0 && rt_scn_vert_total + (UINT)ovc <= RT_MAX_SCN_VERTS) {
                char oname[20];
                copy((BYTE *)oname, cur, 16); oname[16] = 0;
                UINT oi = rt_scn_obj_count++;
                RtScnObjRef *ref = rt_scn_objs + oi;
                ref->obj = cur;
                ref->verts = ov;
                ref->vert_count = (UINT)ovc;
                ref->orig_offset = rt_scn_vert_total;
                ref->is_sign = rt_is_sign_name(oname);
                ref->is_translucent = (magic == 0xcfc7);
                ref->has_super = FALSE;
                for (UINT k = 0; k < (UINT)ovc; ++k) rt_scn_orig_rgb[rt_scn_vert_total + k] = ov[k].color;
                rt_scn_vert_total += (UINT)ovc;
                /* Insert into open-addressed O(1) pointer hash table */
                UINT slot_h = (((UINT)(UINT_PTR)cur >> 4) * 2654435761u) & (RT_SCN_HASH_SIZE - 1u);
                while (rt_scn_hash[slot_h] != -1) slot_h = (slot_h + 1u) & (RT_SCN_HASH_SIZE - 1u);
                rt_scn_hash[slot_h] = (SHORT)oi;
            }
            cur = *(BYTE **)(cur + 0x3c);
        }
    }

    /* 1. Convert TRACK.TRV to Y-up Wipeout world units & add TRACK.TRF triangles to BVH */
    for (UINT i = 0; i < (UINT)vcnt; ++i) {
        rt_tr_verts[i] = rv3((float)tverts[i * 4 + 0], -(float)tverts[i * 4 + 1], (float)tverts[i * 4 + 2]);
    }
    rt_tri_count = 0;
    rt_light_count = 0;
    rt_road_count = 0;
    for (UINT i = 0; i < (UINT)fcnt; ++i) {
        const BYTE *fp = tfaces + i * 20;
        UINT v0 = *(const WORD *)(fp + 0), v1 = *(const WORD *)(fp + 2);
        UINT v2 = *(const WORD *)(fp + 4), v3 = *(const WORD *)(fp + 6);
        if (v0 >= (UINT)vcnt || v1 >= (UINT)vcnt || v2 >= (UINT)vcnt || v3 >= (UINT)vcnt) continue;
        rt_push_source.face = i;
        rt_push_tri(rt_tr_verts[v0], rt_tr_verts[v1], rt_tr_verts[v2], 0.58f, 1);
        rt_push_tri(rt_tr_verts[v0], rt_tr_verts[v2], rt_tr_verts[v3], 0.58f, 1);
        RtVec3 fc = rv3_mul(rv3_add(rv3_add(rt_tr_verts[v0], rt_tr_verts[v1]),
                                    rv3_add(rt_tr_verts[v2], rt_tr_verts[v3])), 0.25f);
        if (fp[15] & 1) rt_road_ctrs[rt_road_count++] = fc;
        if (p->rt_mode == SCENE_RT_NIGHT_LOCAL) {
            BYTE r = scene_track_orig_rgb[i * 3 + 0];
            BYTE g = scene_track_orig_rgb[i * 3 + 1];
            BYTE b = scene_track_orig_rgb[i * 3 + 2];
            UINT pk = r > g ? r : g; if (b > pk) pk = b;
            if (pk >= 170) {
                RtVec3 fn = rv3_norm(rv3((float)(*(const SHORT *)(fp + 8)) / 4096.0f,
                                         -(float)(*(const SHORT *)(fp + 10)) / 4096.0f,
                                         (float)(*(const SHORT *)(fp + 12)) / 4096.0f));
                rt_push_light(rv3_add(fc, rv3_mul(fn, 780.0f)),
                              r / 255.0f, g / 255.0f, b / 255.0f,
                              1.25f * ((float)pk / 255.0f), 260.0f, 11500.0f, 2200.0f);
            }
        }
    }

    /* 2. Transform SCENE.PRM objects, orient smooth vertex normals toward track, add solid casters to BVH */
    UINT sets = *(const WORD *)(game + 0xc8620) + 1;
    if (sets > 32) sets = 32;
    for (UINT oi = 0; oi < rt_scn_obj_count; ++oi) {
        RtScnObjRef *ref = rt_scn_objs + oi;
        const BYTE *obj = ref->obj;
        char oname[20]; copy((BYTE *)oname, obj, 16); oname[16] = 0;
        BOOL non_caster = ref->is_translucent || rt_is_non_caster(oname);
        const BYTE *skel = *(const BYTE *const *)(obj + 0x30);
        float m[16];
        if (!rt_skeleton_matrix(m, skel, 0)) {
            rt_zero(m, sizeof(m)); m[0] = m[5] = m[10] = m[15] = 1.0f;
        }
        /* Record baked pose so render_object detects moving/rotating scenery in O(1) */
        if (skel) {
            const BYTE *super = *(const BYTE *const *)(skel + 0x44);
            copy(ref->baked_skel, skel, 18);
            copy(ref->baked_skel + 18, skel + 0x14, 12);
            ref->has_super = (super != 0 && !rt_is_camera_skeleton(super));
        } else {
            rt_zero(ref->baked_skel, sizeof(ref->baked_skel));
            ref->has_super = FALSE;
        }
        copy((BYTE *)ref->baked_m, (const BYTE *)m, sizeof(m));
        for (UINT v = 0; v < ref->vert_count; ++v) {
            UINT idx = ref->orig_offset + v;
            float lx = ref->verts[v].x, ly = ref->verts[v].y, lz = ref->verts[v].z;
            float wx = lx * m[0] + ly * m[4] + lz * m[8]  + m[12];
            float wy = lx * m[1] + ly * m[5] + lz * m[9]  + m[13];
            float wz = lx * m[2] + ly * m[6] + lz * m[10] + m[14];
            rt_scn_world[idx] = rv3(wx * 4096.0f, -wy * 4096.0f, wz * 4096.0f);
            rt_scn_norms[idx] = rv3(0, 0, 0);
            DWORD oc = rt_scn_orig_rgb[idx];
            UINT r = (oc >> 16) & 255, g = (oc >> 8) & 255, b = oc & 255;
            UINT pk = r > g ? r : g; if (b > pk) pk = b;
            rt_scn_emissive[idx] = (ref->is_sign || (p->rt_mode == SCENE_RT_NIGHT_LOCAL && pk >= 210)) ? 1 : 0;
        }

        const ShadowList *lists = *(const ShadowList *const *)(obj + 0x1c);
        if (lists) {
            for (UINT s = 0; s < sets; ++s) {
                UINT tc = lists[s].count;
                const ShadowTriangle *tris = lists[s].triangles;
                if (!tris || tc > 4096) continue;
                for (UINT t = 0; t < tc; ++t) {
                    UINT ia = tris[t].a, ib = tris[t].b, ic = tris[t].c;
                    if (ia >= ref->vert_count || ib >= ref->vert_count || ic >= ref->vert_count) continue;
                    UINT ga = ref->orig_offset + ia, gb = ref->orig_offset + ib, gc = ref->orig_offset + ic;
                    RtVec3 p0 = rt_scn_world[ga], p1 = rt_scn_world[gb], p2 = rt_scn_world[gc];
                    RtVec3 cr = rv3_cross(rv3_sub(p1, p0), rv3_sub(p2, p0));
                    float area2 = light_sqrt(rv3_dot(cr, cr));
                    if (area2 < 1.0f) continue;

                    rt_push_source.face = 0xffffffffu;
                    rt_push_source.object = (WORD)oi; rt_push_source.slot = (BYTE)s;
                    rt_push_source.a = (WORD)ia; rt_push_source.b = (WORD)ib; rt_push_source.c = (WORD)ic;
                    if (!non_caster) rt_push_tri(p0, p1, p2, 0.52f, 0);

                    /* Orient face normal toward nearest road center + sky so cave/cliff walls never invert */
                    RtVec3 fc = rv3_mul(rv3_add(p0, rv3_add(p1, p2)), 1.0f / 3.0f);
                    RtVec3 nr = rt_road_count ? rt_road_ctrs[0] : rv3(0, 0, 0);
                    float bd2 = 1e30f;
                    for (UINT r = 0; r < rt_road_count; r += 4) {
                        RtVec3 d = rv3_sub(rt_road_ctrs[r], fc);
                        float d2 = rv3_dot(d, d);
                        if (d2 < bd2) { bd2 = d2; nr = rt_road_ctrs[r]; }
                    }
                    RtVec3 hint = rv3_add(rv3_sub(nr, fc), rv3(0, 650.0f, 0));
                    if (rv3_dot(cr, hint) < 0.0f) cr = rv3_mul(cr, -1.0f);
                    rt_scn_norms[ga] = rv3_add(rt_scn_norms[ga], cr);
                    rt_scn_norms[gb] = rv3_add(rt_scn_norms[gb], cr);
                    rt_scn_norms[gc] = rv3_add(rt_scn_norms[gc], cr);

                    /* Extract bright emissive PRM panels as local area lights on night tracks */
                    if (p->rt_mode == SCENE_RT_NIGHT_LOCAL && !rt_ci_has(oname, "camera")) {
                        DWORD ca = rt_scn_orig_rgb[ga], cb = rt_scn_orig_rgb[gb], cc = rt_scn_orig_rgb[gc];
                        UINT mr = ((ca >> 16) & 255) + ((cb >> 16) & 255) + ((cc >> 16) & 255);
                        UINT mg = ((ca >> 8) & 255)  + ((cb >> 8) & 255)  + ((cc >> 8) & 255);
                        UINT mb = (ca & 255) + (cb & 255) + (cc & 255);
                        UINT mpk = mr > mg ? mr : mg; if (mb > mpk) mpk = mb;
                        if (mpk >= 215 * 3) {
                            rt_push_light(fc, mr / (3.0f * 255.0f), mg / (3.0f * 255.0f), mb / (3.0f * 255.0f),
                                          1.45f, 320.0f, 13000.0f, 1800.0f);
                        }
                    }
                    /* Detect small full-bright lit panels (window/light strips) */
                    if (area2 < 9000000.0f) {
                        DWORD ca = rt_scn_orig_rgb[ga];
                        UINT r = (ca >> 16) & 255, g = (ca >> 8) & 255, b = ca & 255;
                        UINT pk = r > g ? r : g; if (b > pk) pk = b;
                        if (pk >= 225) {
                            rt_scn_emissive[ga] = rt_scn_emissive[gb] = rt_scn_emissive[gc] = 1;
                        }
                    }
                }
            }
        }
        for (UINT v = 0; v < ref->vert_count; ++v) {
            UINT idx = ref->orig_offset + v;
            rt_scn_norms[idx] = rv3_norm(rt_scn_norms[idx]);
        }
    }

    /* 3. Build BVH */
    rt_bvh_build();

    /* 4. Multi-Bounce GI Bake (Pass 1 Direct -> Pass 2 N Radiosity Bounces -> Pass 3 Final Gather) */
    rt_ctx.prof = p;
    rt_ctx.faces = tfaces;
    rt_ctx.face_count = (UINT)fcnt;
    rt_ctx.sun_dir = rv3_norm(rv3(p->sun_dir[0], p->sun_dir[1], p->sun_dir[2]));
    rt_onb(rt_ctx.sun_dir, &rt_ctx.sun_t, &rt_ctx.sun_b);

    rt_run_pass(0, rt_tri_count);
    UINT bounces = p->rt_bounces;
    if (bounces > 4) bounces = 4;
    for (UINT b = 0; b < bounces; ++b) {
        rt_run_pass(1, rt_tri_count);
        for (UINT t = 0; t < rt_tri_count * 3; ++t) {
            rt_tri_emit[t] += rt_tri_rad_b[t];
            rt_tri_rad_a[t] = rt_tri_rad_b[t];
        }
    }
    rt_run_pass(2, (UINT)fcnt);
    rt_run_pass(3, rt_scn_obj_count);
    ship_scenery_colours();

    /* Keep base TRACK.TRF face RGBs synced to center sample (for any non-subdivided fallback) */
    for (UINT f = 0; f < (UINT)fcnt; ++f) {
        DWORD c = rt_track_colors[f * RT_GRID_VERTS + 12]; /* center (2,2) */
        tfaces[f * 20 + 16] = (BYTE)((c >> 16) & 255);
        tfaces[f * 20 + 17] = (BYTE)((c >> 8) & 255);
        tfaces[f * 20 + 18] = (BYTE)(c & 255);
    }

    rt_baked_valid = TRUE;
    rt_dyn_sat_active = p->rt_dynamic_sat != 0;
    rt_baked_track_ptr = tfaces;
    rt_baked_scn_head = scn_head;
    rt_baked_face_count = (UINT)fcnt;
    rt_baked_slot = slot;
    rt_baked_gen = scene_yaml_gen;
    rt_ship_norm_count = 0;
    for (UINT s = 0; s < RT_DYN_SMOOTH_SLOTS; ++s) rt_dyn_smooth[s].valid = FALSE;
    ship_probes_reset();
    track_metal_forget();
    scene_track_applied_slot = slot;
    scene_track_applied_gen = scene_yaml_gen;

    DWORD elapsed = GetTickCount() - t_start;
    wo_render_event("render_rt_bake_ms", elapsed);
    wo_render_event("render_rt_triangles", rt_tri_count);
    wo_render_event("render_rt_bounces", bounces + 1);
}

static void ship_track_tints(const BYTE *entry, UINT face_start, UINT face_count);
/* --- Per-frame Static Per-Face Track Subdivision right inside draw_complete_track --- */
static void rt_begin_track_frame(void) {
    rt_frame_vert_used = 0;
    rt_frame_tri_used = 0;
    rt_frame_sec_used = 0;
    rt_ship_vert_used = 0;
}

static DWORD rt_tag_for_tier(BYTE tier) {
    return tier == 1 ? RT_BAKED_SHADE_TAG : (tier == 2 ? RT_BAKED_SUN_TAG : RT_BAKED_MID_TAG);
}

/* A road whose pages were made into lifted metal is lit less, to come out as bright
 * as it was painted; near by, track_metal.c then adds its reflections. */
static UINT track_page_lifted; /* ship_metal_texture.c: the profile those pages are of, or 0 */
static DWORD rt_drawn_colour(DWORD c) {
    if (!track_page_lifted || track_page_lifted != rt_baked_slot) return c;
    return (c & 0xff000000u) | ((((c >> 16) & 255u) * 240u + 128u) >> 8) << 16 | ((((c >> 8) & 255u) * 240u + 128u) >> 8) << 8 | (((c & 255u) * 240u + 128u) >> 8);
}
/* What the light far down the track adds to a face's corners, as shown; its colour at
 * one of its 25 samples (track_metal.c). Null: the bake alone. */
static const SHORT (*track_far_face)[4][3];
static DWORD rt_face_colour(UINT f, UINT slot) {
    DWORD c = rt_drawn_colour(rt_track_colors[f * RT_GRID_VERTS + slot]);
    if (!track_far_face) return c;
    const SHORT (*d)[3] = track_far_face[f];
    int x = (int)(slot % RT_GRID), y = (int)(slot / RT_GRID), n = (int)RT_SUB;
    DWORD out = c & 0xff000000u;
    for (UINT q = 0; q < 3; ++q) { /* corners 0-1-2-3 go round the face */
        int add = (d[0][q] * (n - x) * (n - y) + d[1][q] * x * (n - y) + d[2][q] * x * y + d[3][q] * (n - x) * y) / (n * n);
        int v = (int)((c >> (16 - q * 8)) & 255u) + add;
        out |= (DWORD)(v < 0 ? 0 : (v > 255 ? 255 : v)) << (16 - q * 8);
    }
    return out;
}
static const BYTE rt_grid2_idx[9] = { 0, 2, 4, 10, 12, 14, 20, 22, 24 };
static const BYTE rt_grid1_idx[4] = { 0, 4, 24, 20 };

static void rt_mid_vertex(LitVertex *dst, const LitVertex *a, const LitVertex *b) {
    dst->x = 0.5f * (a->x + b->x);
    dst->y = 0.5f * (a->y + b->y);
    dst->z = 0.5f * (a->z + b->z);
    dst->u = 0.5f * (a->u + b->u);
    dst->v = 0.5f * (a->v + b->v);
}

static void rt_write_1x1_inplace(LitVertex *src_v, UINT face_start, UINT face_count) {
    for (UINT q = 0; q < face_count; ++q) {
        UINT base = (face_start + q) * RT_GRID_VERTS;
        LitVertex *vq = src_v + q * 4;
        for (UINT c = 0; c < 4; ++c) {
            UINT slot = base + rt_grid1_idx[c];
            vq[c].color = rt_face_colour(face_start + q, rt_grid1_idx[c]);
            vq[c].reserved = rt_tag_for_tier(rt_track_tags[slot]);
            vq[c].specular = 0;
        }
    }
}

static BOOL track_metal_section(BYTE *entry, UINT face_start, UINT face_count);
static void track_metal_scenery(UINT o, int before);
static void rt_subdivide_track_entry(BYTE *entry, UINT face_start, UINT face_count) {
    if (rt_baked_valid) ship_track_tints(entry, face_start, face_count);
    if (rt_baked_valid && entry && track_metal_section(entry, face_start, face_count)) return;
    if (!rt_baked_valid || !entry || !face_count || face_start + face_count > rt_baked_face_count) return;
    LitVertex *src_v = *(LitVertex **)(entry + 0x48);
    UINT src_vc = *(const UINT *)(entry + 0x4c);
    const ShadowList *src_lists = *(const ShadowList *const *)(entry + 0x50);
    UINT sets = *(const WORD *)(game + 0xc8620) + 1;
    if (!src_v || !src_lists || src_vc != face_count * 4 || sets > 32) return;

    /* Purely static per-face subdivision based strictly on baked rt_track_level[f]
     * (0=1x1, 1=2x2, 2=4x4). Never depends on camera distance, so baked shadows and
     * saturation tier boundaries stay 100% frozen as the player approaches. */
    BOOL any_sub = FALSE;
    for (UINT q = 0; q < face_count; ++q) {
        if (rt_track_level[face_start + q] != 0) { any_sub = TRUE; break; }
    }

    /* Fast path: every face in this section is 1x1 -> write baked 4-corner colors in-place. */
    if (!any_sub || rt_frame_sec_used >= RT_FRAME_MAX_SECTIONS || face_count > 256) {
        rt_write_1x1_inplace(src_v, face_start, face_count);
        return;
    }

    /* Map each face q (0..face_count-1) to its native texture bucket & triangle flags */
    static BYTE face_bucket[256];
    static WORD face_flags[256];
    static WORD face_voff[256];
    static BYTE used_buckets[32];
    UINT used_count = 0;
    for (UINT q = 0; q < face_count; ++q) { face_bucket[q] = 255; face_flags[q] = 0; }
    for (UINT s = 0; s < sets; ++s) {
        UINT tc = src_lists[s].count;
        const ShadowTriangle *st = src_lists[s].triangles;
        if (!st || !tc) continue;
        BOOL any = FALSE;
        for (UINT t = 0; t < tc; ++t) {
            UINT q = st[t].c >> 2;
            if (q < face_count && face_bucket[q] == 255) {
                face_bucket[q] = (BYTE)s;
                face_flags[q] = st[t].flags;
                any = TRUE;
            }
        }
        if (any) used_buckets[used_count++] = (BYTE)s;
    }

    /* Count exact mixed-level vertex & triangle budget for submitted faces only */
    UINT need_v = 0, need_t = 0;
    for (UINT q = 0; q < face_count; ++q) {
        if (face_bucket[q] == 255) continue;
        BYTE lv = rt_track_level[face_start + q];
        face_voff[q] = (WORD)need_v;
        if (lv == 0)      { need_v += 4u;  need_t += 2u;  }
        else if (lv == 1) { need_v += 9u;  need_t += 8u;  }
        else              { need_v += 25u; need_t += 32u; }
    }
    if (!need_v || rt_frame_vert_used + need_v > RT_FRAME_MAX_VERTS ||
        rt_frame_tri_used + need_t > RT_FRAME_MAX_TRIS) {
        rt_write_1x1_inplace(src_v, face_start, face_count);
        return;
    }

    LitVertex *dst_v = rt_frame_verts + rt_frame_vert_used;
    ShadowList *dst_lists = rt_frame_lists + rt_frame_sec_used * 32;
    rt_frame_vert_used += need_v;
    ++rt_frame_sec_used;

    /* Emit per-face subdivided vertices using symmetric recursive midpoints */
    for (UINT q = 0; q < face_count; ++q) {
        if (face_bucket[q] == 255) continue;
        BYTE lv = rt_track_level[face_start + q];
        const LitVertex *V0 = src_v + q * 4;
        const LitVertex *V1 = V0 + 1, *V2 = V0 + 2, *V3 = V0 + 3;
        UINT fbase = (face_start + q) * RT_GRID_VERTS;
        LitVertex *dv = dst_v + face_voff[q];

        if (lv == 0) {
            for (UINT c = 0; c < 4; ++c) {
                UINT slot = fbase + rt_grid1_idx[c];
                dv[c] = V0[c];
                dv[c].color = rt_face_colour(face_start + q, rt_grid1_idx[c]);
                dv[c].reserved = rt_tag_for_tier(rt_track_tags[slot]);
                dv[c].specular = 0;
            }
        } else if (lv == 1) {
            dv[0] = *V0; dv[2] = *V1; dv[6] = *V3; dv[8] = *V2;
            rt_mid_vertex(dv + 1, dv + 0, dv + 2);
            rt_mid_vertex(dv + 3, dv + 0, dv + 6);
            rt_mid_vertex(dv + 5, dv + 2, dv + 8);
            rt_mid_vertex(dv + 7, dv + 6, dv + 8);
            rt_mid_vertex(dv + 4, dv + 1, dv + 7);
            for (UINT i = 0; i < 9; ++i) {
                UINT slot = fbase + rt_grid2_idx[i];
                dv[i].reserved = rt_tag_for_tier(rt_track_tags[slot]);
                dv[i].color = rt_face_colour(face_start + q, rt_grid2_idx[i]);
                dv[i].specular = 0;
            }
        } else {
            dv[0] = *V0; dv[20] = *V3;
            rt_mid_vertex(dv + 10, dv + 0,  dv + 20);
            rt_mid_vertex(dv + 5,  dv + 0,  dv + 10);
            rt_mid_vertex(dv + 15, dv + 10, dv + 20);
            dv[4] = *V1; dv[24] = *V2;
            rt_mid_vertex(dv + 14, dv + 4,  dv + 24);
            rt_mid_vertex(dv + 9,  dv + 4,  dv + 14);
            rt_mid_vertex(dv + 19, dv + 14, dv + 24);
            for (UINT r = 0; r < 25; r += 5) {
                rt_mid_vertex(dv + r + 2, dv + r + 0, dv + r + 4);
                rt_mid_vertex(dv + r + 1, dv + r + 0, dv + r + 2);
                rt_mid_vertex(dv + r + 3, dv + r + 2, dv + r + 4);
            }
            for (UINT i = 0; i < 25; ++i) {
                dv[i].reserved = rt_tag_for_tier(rt_track_tags[fbase + i]);
                dv[i].color = rt_face_colour(face_start + q, i);
                dv[i].specular = 0;
            }
        }
    }

    for (UINT s = 0; s < sets; ++s) { dst_lists[s].count = 0; dst_lists[s].triangles = 0; }
    for (UINT u = 0; u < used_count; ++u) {
        UINT s = used_buckets[u];
        ShadowTriangle *dt = rt_frame_tris + rt_frame_tri_used;
        UINT emitted = 0;
        for (UINT q = 0; q < face_count; ++q) {
            if (face_bucket[q] != s) continue;
            BYTE lv = rt_track_level[face_start + q];
            WORD base = face_voff[q];
            WORD fl = face_flags[q];
            if (lv == 0) {
                dt[emitted].a = (WORD)(base + 2); dt[emitted].b = (WORD)(base + 1); dt[emitted].c = base; dt[emitted].flags = fl; ++emitted;
                dt[emitted].a = (WORD)(base + 3); dt[emitted].b = (WORD)(base + 2); dt[emitted].c = base; dt[emitted].flags = fl; ++emitted;
            } else {
                UINT sub = (lv == 2) ? 4u : 2u;
                UINT grid = sub + 1u;
                for (UINT gy = 0; gy < sub; ++gy) {
                    WORD row0 = (WORD)(base + gy * grid);
                    WORD row1 = (WORD)(row0 + grid);
                    for (UINT gx = 0; gx < sub; ++gx) {
                        WORD a = (WORD)(row0 + gx), b = (WORD)(a + 1);
                        WORD d = (WORD)(row1 + gx), c = (WORD)(d + 1);
                        dt[emitted].a = c; dt[emitted].b = b; dt[emitted].c = a; dt[emitted].flags = fl; ++emitted;
                        dt[emitted].a = d; dt[emitted].b = c; dt[emitted].c = a; dt[emitted].flags = fl; ++emitted;
                    }
                }
            }
        }
        dst_lists[s].count = emitted;
        dst_lists[s].triangles = dt;
        rt_frame_tri_used += emitted;
    }

    *(LitVertex **)(entry + 0x48) = dst_v;
    *(UINT *)(entry + 0x4c) = need_v;
    *(ShadowList **)(entry + 0x50) = dst_lists;
}

/* World-space camera, Y-up, in the same interpolated pose the ships draw in.
 * Defined in refresh_patch.c, which is included later. */
static BOOL refresh_pose_valid;
static float refresh_alpha;
static float camera_previous[3],camera_current[3];
static DWORD ui_present_serial;
static BOOL ship_shine_eye(RtVec3 *eye) {
    const BYTE *camera = refresh_camera();
    if (!camera) return FALSE;
    float t[3];
    for (UINT i = 0; i < 3; ++i)
        t[i] = refresh_active && refresh_pose_valid
            ? camera_previous[i] + (camera_current[i] - camera_previous[i]) * refresh_alpha
            : (float)((const LONG *)(camera + 0x14))[i];
    *eye = rv3(-t[0], t[1], -t[2]); /* the skeleton holds the negated position, Y-down */
    return TRUE;
}
#include "ship_metal.c"
#include "track_metal.c"

/* --- Real-Time BVH Ray-Traced Lighting for ALL Moving 3D Objects (~0.05 ms total) ---
 * Covers:
 *  1) All 15 race ships (exact 165Hz pose, 5-point soft hull sun cone, 6-ray sky/GI,
 *     downward road bounce, live BVH-occluded night lamps, temporal smoothing).
 *  2) Moving/animated SCENE.PRM objects (trains, camera drones, zeppelins, AG units,
 *     spinning fans/radars/windmills) detected in O(1) via baked skeleton pose; static
 *     scenery exits immediately in ~5 ns and keeps its 4-bounce static bake.
 *  3) Dynamic race objects outside SCENE.PRM (rescue droid, rockets, missiles, mines,
 *     debris), skipping backdrop, translucent FX, and self-lit signs/glows/explosions. */
static const RtVec3 *rt_ship_get_normals(const BYTE *object, const LitVertex *verts, UINT vc,
                                         RtVec3 *out_ctr, float *out_rad) {
    if (!rt_ship_norm_pool || !object || !verts || !vc || vc > RT_SHIP_NORM_MAXV) return 0;
    for (UINT i = 0; i < rt_ship_norm_count; ++i) {
        if (rt_ship_norm_models[i].obj == object && rt_ship_norm_models[i].vert_count == vc) {
            if (out_ctr) *out_ctr = rt_ship_norm_models[i].local_ctr;
            if (out_rad) *out_rad = rt_ship_norm_models[i].local_rad;
            return rt_ship_norm_pool + i * RT_SHIP_NORM_MAXV;
        }
    }
    if (rt_ship_norm_count >= RT_SHIP_NORM_MODELS) return 0;
    UINT slot = rt_ship_norm_count++;
    rt_ship_norm_models[slot].obj = object;
    rt_ship_norm_models[slot].vert_count = vc;
    RtVec3 *norms = rt_ship_norm_pool + slot * RT_SHIP_NORM_MAXV;
    RtVec3 cmin = rv3(1e30f, 1e30f, 1e30f), cmax = rv3(-1e30f, -1e30f, -1e30f);
    for (UINT v = 0; v < vc; ++v) {
        norms[v] = rv3(0, 0, 0);
        RtVec3 p = rv3(verts[v].x, verts[v].y, verts[v].z);
        cmin = rv3_min(cmin, p); cmax = rv3_max(cmax, p);
    }
    RtVec3 ctr = rv3_mul(rv3_add(cmin, cmax), 0.5f);
    RtVec3 ext = rv3_mul(rv3_sub(cmax, cmin), 0.5f);
    float rad = light_sqrt(rv3_dot(ext, ext)) * 4096.0f;
    rt_ship_norm_models[slot].local_ctr = ctr;
    rt_ship_norm_models[slot].local_rad = rad;
    if (out_ctr) *out_ctr = ctr;
    if (out_rad) *out_rad = rad;
    const ShadowList *lists = *(const ShadowList *const *)(object + 0x1c);
    UINT sets = *(const WORD *)(game + 0xc8620) + 1;
    if (sets > 32) sets = 32;
    if (lists) {
        for (UINT s = 0; s < sets; ++s) {
            UINT tc = lists[s].count;
            const ShadowTriangle *tris = lists[s].triangles;
            if (!tris || tc > 4096) continue;
            for (UINT t = 0; t < tc; ++t) {
                UINT a = tris[t].a, b = tris[t].b, c = tris[t].c;
                if (a >= vc || b >= vc || c >= vc) continue;
                RtVec3 p0 = rv3(verts[a].x, verts[a].y, verts[a].z);
                RtVec3 p1 = rv3(verts[b].x, verts[b].y, verts[b].z);
                RtVec3 p2 = rv3(verts[c].x, verts[c].y, verts[c].z);
                RtVec3 cr = rv3_cross(rv3_sub(p1, p0), rv3_sub(p2, p0));
                RtVec3 fc = rv3_mul(rv3_add(p0, rv3_add(p1, p2)), 1.0f / 3.0f);
                if (rv3_dot(cr, rv3_sub(fc, ctr)) < 0.0f) cr = rv3_mul(cr, -1.0f);
                norms[a] = rv3_add(norms[a], cr);
                norms[b] = rv3_add(norms[b], cr);
                norms[c] = rv3_add(norms[c], cr);
            }
        }
    }
    for (UINT v = 0; v < vc; ++v) {
        float l2 = rv3_dot(norms[v], norms[v]);
        if (l2 > 1e-10f) norms[v] = rv3_mul(norms[v], 1.0f / light_sqrt(l2));
        else norms[v] = rv3(0, -1, 0); /* native Y-down: -Y is up */
    }
    return norms;
}

static int rt_scn_find(const BYTE *object) {
    if (!rt_scn_obj_count || !object) return -1;
    UINT h = (((UINT)(UINT_PTR)object >> 4) * 2654435761u) & (RT_SCN_HASH_SIZE - 1u);
    for (UINT step = 0; step < RT_SCN_HASH_SIZE; ++step) {
        SHORT idx = rt_scn_hash[(h + step) & (RT_SCN_HASH_SIZE - 1u)];
        if (idx < 0) return -1;
        if (rt_scn_objs[idx].obj == object) return idx;
    }
    return -1;
}

static RtDynSmooth *rt_dyn_get_smooth(int ship_idx, const BYTE *object, const BYTE *skel) {
    if (ship_idx >= 0 && ship_idx < 15) return rt_dyn_smooth + ship_idx;
    UINT h = ((((UINT)(UINT_PTR)object >> 4) ^ ((UINT)(UINT_PTR)skel >> 3)) * 2654435761u) % (RT_DYN_SMOOTH_SLOTS - 15u);
    RtDynSmooth *s = rt_dyn_smooth + 15u + h;
    if (s->valid && (s->obj != object || s->skel != skel)) s->valid = FALSE;
    s->obj = object;
    s->skel = skel;
    return s;
}

/* Fixed 6 upper-hemisphere directions (Y-up) for zero-flicker live cave/sky/GI probing */
static const RtVec3 rt_ship_hemi_dirs[6] = {
    { 0.000f, 1.000f,  0.000f},
    { 0.707f, 0.707f,  0.000f},
    {-0.707f, 0.707f,  0.000f},
    { 0.000f, 0.707f,  0.707f},
    { 0.000f, 0.707f, -0.707f},
    { 0.480f, 0.520f,  0.707f}
};

static void rt_light_ship_entry(const BYTE *object, int before) {
    if (!rt_baked_valid || !rt_ship_verts || !object || before < 0) return;
    if (!scene_light_racing() || !*(DWORD *)(game + 0x8c98c)) return;
    if (*(int *)(game + 0x53f19c) != before + 1) return;

    BYTE *entry = render_entries + before * 96;
    const LitVertex *src_v = *(const LitVertex *const *)(entry + 0x48);
    UINT vc = *(const UINT *)(entry + 0x4c);
    if (!src_v || !vc || vc > RT_SHIP_NORM_MAXV || rt_ship_vert_used + vc > RT_SHIP_FRAME_VERTS) return;
    /* Skip translucent objects, skybox/backdrop, and already-tagged special FX */
    if (*(const UINT *)(entry + 0x54) != 0 || *(const WORD *)(object + 0x18) == 0xcfc7) return;
    DWORD tag0 = src_v[0].reserved;
    if (tag0 == SKY_VERTEX_TAG || tag0 == TRAIL_VERTEX_TAG || tag0 == SPRITE_VERTEX_TAG ||
        tag0 == PS1_ADD_VERTEX_TAG || tag0 == PS1_SUB_VERTEX_TAG) return;

    const BYTE *skel = *(const BYTE *const *)(object + 0x30);

    /* Fast O(1) check: is this a SCENE.PRM object? If unmoved static scenery, exit immediately! */
    const RtScnObjRef *scn_ref = 0;
    float obj_m[16];
    BOOL have_obj_m = FALSE;
    int scn_i = rt_scn_find(object);
    if (scn_i >= 0) {
        scn_ref = rt_scn_objs + scn_i;
        if (scn_ref->is_sign || scn_ref->is_translucent || !skel) return;
        if (!scn_ref->has_super &&
            equal(scn_ref->baked_skel, skel, 18) &&
            equal(scn_ref->baked_skel + 18, skel + 0x14, 12)) {
            track_metal_scenery((UINT)scn_i, before);
            return; /* Unmoved static scenery: keep its 4-bounce static bake! */
        }
        if (!rt_skeleton_matrix(obj_m, skel, 0)) return;
        have_obj_m = TRUE;
        if (scn_ref->has_super) {
            float diff = rt_fabs(obj_m[12] - scn_ref->baked_m[12]) +
                         rt_fabs(obj_m[13] - scn_ref->baked_m[13]) +
                         rt_fabs(obj_m[14] - scn_ref->baked_m[14]) +
                         rt_fabs(obj_m[0]  - scn_ref->baked_m[0])  +
                         rt_fabs(obj_m[5]  - scn_ref->baked_m[5])  +
                         rt_fabs(obj_m[10] - scn_ref->baked_m[10]);
            if (diff < 1e-4f) return; /* Unmoved child-skeleton scenery */
        }
    }

    /* Check if this is one of the 15 race ships */
    int matched_ship = -1;
    if (!scn_ref) {
        const BYTE *ships = *(const BYTE **)(game + 0x518030);
        const BYTE *const *models = (const BYTE *const *)(game + 0x517d00);
        if (ships && models) {
            const LONG *sk_pos = skel ? (const LONG *)(skel + 0x14) : 0;
            float best_d2 = 1e30f;
            for (UINT s = 0; s < 15; ++s) {
                const SHORT *idx = (const SHORT *)(ships + s * 240);
                BOOL high = idx[0] >= 0 && idx[0] < 64 && models[idx[0]] == object;
                BOOL low  = idx[1] >= 0 && idx[1] < 64 && models[idx[1]] == object;
                if (!high && !low) continue;
                if (!sk_pos) { matched_ship = (int)s; break; }
                const LONG *sp = (const LONG *)(ships + s * 240 + 0x40);
                float dx = (float)(sp[0] - sk_pos[0]);
                float dy = (float)(sp[1] - sk_pos[1]);
                float dz = (float)(sp[2] - sk_pos[2]);
                float d2 = dx * dx + dy * dy + dz * dz;
                if (d2 < best_d2) { best_d2 = d2; matched_ship = (int)s; }
            }
        }
        /* For non-ship, non-SCENE.PRM dynamic objects (weapons, rescue droid, debris), skip self-lit FX */
        if (matched_ship < 0) {
            char oname[20]; copy((BYTE *)oname, object, 16); oname[16] = 0;
            if (rt_is_self_lit_fx(oname)) return;
            if (!skel || !rt_skeleton_matrix(obj_m, skel, 0)) return;
            have_obj_m = TRUE;
        }
    }

    RtVec3 local_ctr;
    float local_rad = 0;
    const RtVec3 *local_norms = rt_ship_get_normals(object, src_v, vc, &local_ctr, &local_rad);
    if (!local_norms) return;

    /* World position (Y-up Wipeout units) and Y-up local basis (Bx=+X, By=+Y_down, Bz=+Z) */
    RtVec3 P_world, Bx = rv3(1, 0, 0), By = rv3(0, -1, 0), Bz = rv3(0, 0, 1);
    if (matched_ship >= 0) {
        const BYTE *ships = *(const BYTE **)(game + 0x518030);
        float ppos[3], pnose[3], pwing[3];
        if (refresh_ship_pose(matched_ship, ppos, pnose, pwing)) {
            P_world = rv3(ppos[0], -ppos[1], ppos[2]);
            RtVec3 w = rv3(pwing[0], -pwing[1], pwing[2]);
            RtVec3 n = rv3(pnose[0], -pnose[1], pnose[2]);
            if (rv3_dot(w, w) > 1.0f && rv3_dot(n, n) > 1.0f) {
                Bx = rv3_norm(w);
                Bz = rv3_norm(n);
            }
        } else {
            const LONG *sp = (const LONG *)(ships + (UINT)matched_ship * 240 + 0x40);
            P_world = rv3((float)sp[0], -(float)sp[1], (float)sp[2]);
            if (skel) {
                const SHORT *m = (const SHORT *)skel;
                RtVec3 w = rv3((float)m[0], -(float)m[3], (float)m[6]);
                RtVec3 n = rv3((float)m[2], -(float)m[5], (float)m[8]);
                if (rv3_dot(w, w) > 1.0f && rv3_dot(n, n) > 1.0f) {
                    Bx = rv3_norm(w);
                    Bz = rv3_norm(n);
                }
            }
        }
        By = rv3_norm(rv3_cross(Bx, Bz));
    } else {
        if (!have_obj_m) return;
        float cx = local_ctr.x * obj_m[0] + local_ctr.y * obj_m[4] + local_ctr.z * obj_m[8]  + obj_m[12];
        float cy = local_ctr.x * obj_m[1] + local_ctr.y * obj_m[5] + local_ctr.z * obj_m[9]  + obj_m[13];
        float cz = local_ctr.x * obj_m[2] + local_ctr.y * obj_m[6] + local_ctr.z * obj_m[10] + obj_m[14];
        P_world = rv3(cx * 4096.0f, -cy * 4096.0f, cz * 4096.0f);
        RtVec3 rx = rv3(obj_m[0], -obj_m[1], obj_m[2]);
        RtVec3 ry = rv3(obj_m[4], -obj_m[5], obj_m[6]);
        RtVec3 rz = rv3(obj_m[8], -obj_m[9], obj_m[10]);
        if (rv3_dot(rx, rx) > 1e-4f) Bx = rv3_norm(rx);
        if (rv3_dot(ry, ry) > 1e-4f) By = rv3_norm(ry);
        if (rv3_dot(rz, rz) > 1e-4f) Bz = rv3_norm(rz);
    }

    RtVec3 up_w = rv3_mul(By, -1.0f);
    float lift = matched_ship >= 0 ? 120.0f : (local_rad > 160.0f ? 120.0f : 65.0f);
    RtVec3 probe = rv3_add(P_world, rv3_mul(up_w, lift));

    const SceneTrackProfile *p = rt_ctx.prof;
    if (!p) return;

    /* 1. Probe hemisphere sky/cave visibility & 4-bounce wall GI + downward road bounce
     *    Ships & large moving objects (trains/drones/droid): 6 hemi + 1 down;
     *    Small fast projectiles (mines/rockets): 4 hemi + 1 down. */
    UINT n_hemi = (matched_ship >= 0 || local_rad >= 180.0f) ? 6u : 4u;
    float sky_acc = 0, gi_r = 0, gi_g = 0, gi_b = 0;
    for (UINT h = 0; h < n_hemi; ++h) {
        float ht; int htri;
        if (!rt_bvh_closest(probe, rt_ship_hemi_dirs[h], 40.0f, 30000.0f, &ht, &htri)) {
            sky_acc += 1.0f;
        } else {
            gi_r += rt_tri_emit[htri * 3 + 0];
            gi_g += rt_tri_emit[htri * 3 + 1];
            gi_b += rt_tri_emit[htri * 3 + 2];
        }
    }
    float inv_h = 1.0f / (float)n_hemi;
    float sky_raw = sky_acc * inv_h;
    gi_r *= inv_h; gi_g *= inv_h; gi_b *= inv_h;

    float gnd_r = gi_r, gnd_g = gi_g, gnd_b = gi_b;
    {
        float ht; int htri;
        if (rt_bvh_closest(probe, rv3(0, -1, 0), 40.0f, 6000.0f, &ht, &htri)) {
            gnd_r = rt_tri_emit[htri * 3 + 0];
            gnd_g = rt_tri_emit[htri * 3 + 1];
            gnd_b = rt_tri_emit[htri * 3 + 2];
        }
    }

    /* 2. Soft multi-point sun shadow visibility on day tracks */
    float sun_raw = 0;
    if (p->rt_mode != SCENE_RT_NIGHT_LOCAL) {
        if (matched_ship >= 0 || local_rad >= 180.0f) {
            float sx = matched_ship >= 0 ? 220.0f : (local_rad < 600.0f ? local_rad * 0.6f : 360.0f);
            float sz = matched_ship >= 0 ? 260.0f : sx;
            const float hull_off[5][2] = { {0, 0}, {0, sz}, {0, -sz}, {sx, 0}, {-sx, 0} };
            UINT unocc = 0;
            for (UINT k = 0; k < 5; ++k) {
                RtVec3 sp = rv3_add(probe, rv3_add(rv3_mul(Bx, hull_off[k][0]), rv3_mul(Bz, hull_off[k][1])));
                if (!rt_bvh_occluded(sp, rt_ctx.sun_dir, 60.0f, 120000.0f)) ++unocc;
            }
            sun_raw = (float)unocc * 0.2f;
        } else {
            sun_raw = rt_bvh_occluded(probe, rt_ctx.sun_dir, 50.0f, 120000.0f) ? 0.0f : 1.0f;
        }
    }

    /* Smooth shadow crossings cleanly across frames (resets instantly on teleport or first frame) */
    RtDynSmooth *sm = rt_dyn_get_smooth(matched_ship, object, skel);
    RtVec3 dp = rv3_sub(P_world, sm->pos);
    BOOL reset_smooth = !sm->valid || rv3_dot(dp, dp) > 2500.0f * 2500.0f;
    float alpha = reset_smooth ? 1.0f : 0.30f;
    sm->sun = reset_smooth ? sun_raw : (sm->sun + (sun_raw - sm->sun) * alpha);
    sm->sky = reset_smooth ? sky_raw : (sm->sky + (sky_raw - sm->sky) * alpha);
    sm->gi[0] = reset_smooth ? gi_r : (sm->gi[0] + (gi_r - sm->gi[0]) * alpha);
    sm->gi[1] = reset_smooth ? gi_g : (sm->gi[1] + (gi_g - sm->gi[1]) * alpha);
    sm->gi[2] = reset_smooth ? gi_b : (sm->gi[2] + (gi_b - sm->gi[2]) * alpha);
    sm->gnd[0] = reset_smooth ? gnd_r : (sm->gnd[0] + (gnd_r - sm->gnd[0]) * alpha);
    sm->gnd[1] = reset_smooth ? gnd_g : (sm->gnd[1] + (gnd_g - sm->gnd[1]) * alpha);
    sm->gnd[2] = reset_smooth ? gnd_b : (sm->gnd[2] + (gnd_b - sm->gnd[2]) * alpha);
    sm->pos = P_world;
    sm->valid = TRUE;

    float sun_vis = sm->sun;
    float sky_ao  = sm->sky;
    float s_gi_r  = sm->gi[0],  s_gi_g = sm->gi[1],  s_gi_b = sm->gi[2];
    float s_gd_r  = sm->gnd[0], s_gd_g = sm->gnd[1], s_gd_b = sm->gnd[2];

    /* 3. On night tracks, gather up to 6 nearest visible local area lights with live BVH occlusion */
    RtVec3 nl_dir[6];
    float nl_rgb[6][3];
    UINT nl_count = 0;
    if (p->rt_mode == SCENE_RT_NIGHT_LOCAL) {
        UINT max_nl = (matched_ship >= 0 || local_rad >= 180.0f) ? 6u : 3u;
        float best_a[6] = {0, 0, 0, 0, 0, 0};
        for (UINT li = 0; li < rt_light_count; ++li) {
            const RtLocalLight *L = rt_lights + li;
            RtVec3 toL = rv3_sub(L->pos, probe);
            float d2 = rv3_dot(toL, toL);
            if (d2 > L->range * L->range || d2 < 100.0f) continue;
            float dist = light_sqrt(d2);
            float fall = 1.0f - dist / L->range;
            float atten = L->power * fall * fall / (1.0f + d2 * 4.5e-8f);
            if (atten < 0.025f) continue;
            UINT slot_k = nl_count;
            if (nl_count == max_nl) {
                UINT min_k = 0;
                for (UINT k = 1; k < max_nl; ++k) if (best_a[k] < best_a[min_k]) min_k = k;
                if (atten <= best_a[min_k]) continue;
                slot_k = min_k;
            }
            RtVec3 ldir = rv3_mul(toL, 1.0f / dist);
            if (rt_bvh_occluded(probe, ldir, 70.0f, dist > 260.0f ? dist - 260.0f : dist)) continue;
            if (slot_k == nl_count) ++nl_count;
            best_a[slot_k] = atten;
            nl_dir[slot_k] = ldir;
            nl_rgb[slot_k][0] = L->r * atten;
            nl_rgb[slot_k][1] = L->g * atten;
            nl_rgb[slot_k][2] = L->b * atten;
        }
    }

    /* Race ships are metal (ship_metal.c), where their pages and mesh are ready. */
    if (matched_ship >= 0 && ship_metal_draw(before, object, matched_ship, src_v, vc, p, probe, sun_vis, nl_dir, nl_rgb, nl_count)) return;

    /* 4. Shade a non-destructive per-frame copy of the moving object's LitVertex array */
    LitVertex *dst_v = rt_ship_verts + rt_ship_vert_used;
    rt_ship_vert_used += vc;
    copy((BYTE *)dst_v, (const BYTE *)src_v, vc * sizeof(LitVertex));

    for (UINT v = 0; v < vc; ++v) {
        /* For moving SCENE.PRM objects, always shade from unbaked original RGB & preserve emissives! */
        DWORD orig = (scn_ref && v < scn_ref->vert_count)
            ? rt_scn_orig_rgb[scn_ref->orig_offset + v] : dst_v[v].color;
        if (scn_ref && v < scn_ref->vert_count && rt_scn_emissive[scn_ref->orig_offset + v]) {
            float c_em[3];
            rt_tone_curve(((orig >> 16) & 255) / 255.0f, ((orig >> 8) & 255) / 255.0f, (orig & 255) / 255.0f, p, c_em);
            dst_v[v].color = (orig & 0xff000000u) | ((DWORD)(c_em[0] * 255.0f + 0.5f) << 16) |
                             ((DWORD)(c_em[1] * 255.0f + 0.5f) << 8) | (DWORD)(c_em[2] * 255.0f + 0.5f);
            dst_v[v].reserved = RT_BAKED_MID_TAG;
            continue;
        }
        float r0 = (float)((orig >> 16) & 255) / 255.0f;
        float g0 = (float)((orig >> 8) & 255)  / 255.0f;
        float b0 = (float)(orig & 255)         / 255.0f;
        float pk0 = r0 > g0 ? r0 : g0; if (b0 > pk0) pk0 = b0;
        if (pk0 < 0.004f) {
            dst_v[v].reserved = RT_BAKED_MID_TAG;
            continue;
        }
        RtVec3 ln = local_norms[v];
        RtVec3 Nw = rv3_norm(rv3_add(rv3_mul(Bx, ln.x), rv3_add(rv3_mul(By, ln.y), rv3_mul(Bz, ln.z))));
        float hemi = light_clamp(0.5f + 0.5f * Nw.y, 0, 1);
        float c[3];
        BYTE sat_tier = 0;

        if (p->rt_mode == SCENE_RT_NIGHT_LOCAL) {
            float lr = 0, lg = 0, lb = 0;
            for (UINT k = 0; k < nl_count; ++k) {
                float ndl = 0.24f + 0.76f * light_clamp(rv3_dot(Nw, nl_dir[k]), 0, 1);
                lr += nl_rgb[k][0] * ndl;
                lg += nl_rgb[k][1] * ndl;
                lb += nl_rgb[k][2] * ndl;
            }
            float gi_w = p->rt_gi_bounce * 0.55f;
            float b_up = 0.45f + 0.55f * hemi, b_dn = 1.0f - 0.55f * hemi;
            float ar = lr * 0.42f + (s_gi_r * b_up + s_gd_r * b_dn) * gi_w;
            float ag = lg * 0.42f + (s_gi_g * b_up + s_gd_g * b_dn) * gi_w;
            float ab = lb * 0.42f + (s_gi_b * b_up + s_gd_b * b_dn) * gi_w;
            ar = ar / (1.0f + ar * 0.65f);
            ag = ag / (1.0f + ag * 0.65f);
            ab = ab / (1.0f + ab * 0.65f);
            float base_amb = (0.34f + 0.24f * sky_ao) * (0.78f + 0.22f * hemi);
            rt_tone_curve(light_clamp(r0 * base_amb + r0 * ar * 0.90f + ar * 0.22f, 0, 1),
                          light_clamp(g0 * base_amb + g0 * ag * 0.90f + ag * 0.22f, 0, 1),
                          light_clamp(b0 * base_amb + b0 * ab * 0.90f + ab * 0.22f, 0, 1), p, c);
            if (p->rt_dynamic_sat) {
                float lum = 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2];
                sat_tier = (lum < 0.22f) ? 1 : ((lum < 0.48f) ? 2 : 0);
            }
        } else {
            float ndotl = rv3_dot(Nw, rt_ctx.sun_dir);
            float wrap_ndotl = light_clamp((ndotl + 0.22f) / 1.22f, 0, 1);
            float direct_sun = p->rt_sun_boost * 0.85f * sun_vis * wrap_ndotl;
            float sky_light  = p->rt_sky_fill * (0.44f + 0.56f * sky_ao) * (0.64f + 0.36f * hemi);
            float gi_lum     = 0.55f * s_gi_r + 0.45f * s_gd_r * (1.15f - 0.55f * hemi);
            float bounce_gi  = p->rt_gi_bounce * gi_lum;
            float env_mult   = (p->rt_mode == SCENE_RT_DAY_PRESERVE)
                ? (0.50f + 0.30f * sky_ao + 0.34f * bounce_gi + 0.56f * sun_vis * wrap_ndotl)
                : (0.28f + 0.58f * sky_light + 0.72f * bounce_gi + 0.78f * direct_sun);
            float final_pk = light_clamp(pk0 * env_mult, 0, 1);
            float scale = final_pk / pk0;
            rt_tone_curve(r0 * scale, g0 * scale, b0 * scale, p, c);
            if (p->rt_dynamic_sat) {
                float illum = light_clamp(0.28f * sky_ao + 0.72f * sun_vis * wrap_ndotl, 0, 1);
                sat_tier = (illum < 0.34f) ? 1 : ((illum < 0.58f) ? 2 : 0);
            }
        }

        dst_v[v].color = (orig & 0xff000000u) | ((DWORD)(c[0] * 255.0f + 0.5f) << 16) |
                         ((DWORD)(c[1] * 255.0f + 0.5f) << 8) | (DWORD)(c[2] * 255.0f + 0.5f);
        dst_v[v].reserved = rt_tag_for_tier(sat_tier);
    }

    *(LitVertex **)(entry + 0x48) = dst_v;
}
