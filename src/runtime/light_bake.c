/* The light of a level, from what gives it. The artists painted a colour on every corner,
 * and those said where it is bright and not why: a lamp on a wall was a picture of one, and
 * a ceiling nobody had painted stayed black whatever hung under it. Here what they painted
 * is evidence and nothing more. manifests/lights.txt lists what shines on each track: the
 * lamps in its pictures, its lit boards and neon, plain faces that are lamps, the sky, and
 * the sun or the moon. Where the road is painted as lit and none of those lights it, a lamp
 * is hung over it, as strong and of the colour that makes up the difference. Then all of it
 * is traced: straight from each source with soft shadows, through what is cut out of the
 * pictures, and round the corners by way of what it falls on, in that one's own colour. */
#define LB_SOURCES 160u
#define LB_LIGHTS 6000u
#define LB_HERE 160u          /* that a face may be lit by */
#define LB_LAMP 1.75f         /* and a lamp itself this bright, as shown */
#define LB_WHITE 3.2f         /* light without end is shown this bright, in linear light */
#define LB_FAR 60000.0f
typedef struct LbSource { BYTE sheet, kind, number, how, lo, own, keeps; float power, rgb[3]; char name[16]; } LbSource; /* how: 0 lamp, 1 the whole picture, 2 no picture, 3 lit windows, 4 no light: a picture with some drawn on it, shown no brighter than that */
typedef struct LbTrack { float sky[3], horizon[3], sun[3], fill[3], hang, flood, bounce, lift, follow, raise, paint, least, pale, halo, deep, reach, neon, form, tint, key, hung, within, dim, indoors, cone, outside, shade[3], edge[3], spark, middle, round, photo, darker, lighter; BOOL listed; } LbTrack;
typedef struct LbLight { RtVec3 at, n; float rgb[3], size, omni, weight; BYTE hung, keeps; } LbLight; /* hung: 1 over the road; 2 before a wall */
static LbSource lb_source[LB_SOURCES];
static LbTrack lb_track[SCENE_TRACK_SLOTS];
static UINT lb_sources, lb_lights, lb_hung; /* the hung ones come last */
static BOOL lb_read, lb_holed, lb_anew; /* lb_anew: what is kept is not looked at */
static LbLight *lb_light;
static BYTE *lb_page[SHIP_SLOTS];      /* as the game has them, 256 by 256 */
static int *lb_tri_face;               /* a triangle's patch, or -1 */
static BYTE *lb_tri_turn;              /* 1: the other half of it; 2: has holes */
static float (*lb_tri_albedo)[3], (*lb_tri_dir)[3], (*lb_tri_ind)[3], (*lb_tri_was)[3];
static float *lb_dir;                  /* three to a texel: what comes straight */
static const LbTrack *lb_now;
static float lb_gain[MAT_RECTS]; /* how much the brighter a picture is shown; 0, not known yet */
static float lb_sky[3], lb_horizon[3], lb_sun[3];
static struct { UINT hemi, lamp, sun, tri; } lb_rays;
static float lb_linear[256];

/* --- What shines --- */
static UINT lb_word(const char *t, UINT *at, UINT end, char *out, UINT most) {
    UINT n = 0;
    while (*at < end && (t[*at] == ' ' || t[*at] == '\t' || t[*at] == '\r')) ++*at;
    while (*at < end && t[*at] != ' ' && t[*at] != '\t' && t[*at] != '\r' && t[*at] != '#') { if (n + 1 < most) out[n++] = t[*at]; ++*at; }
    if (*at < end && t[*at] == '#') *at = end;
    out[n] = 0;
    return n;
}
static BOOL lb_number(const char *t, UINT *at, UINT end, float *out) {
    char w[24];
    UINT keep = *at, i = 0;
    if (!lb_word(t, at, end, w, sizeof(w)) || ((w[0] < '0' || w[0] > '9') && w[0] != '.')) { *at = keep; return FALSE; }
    float v = 0, part = 1;
    while (w[i] >= '0' && w[i] <= '9') v = v * 10.0f + (float)(w[i++] - '0');
    if (w[i] == '.') for (++i; w[i] >= '0' && w[i] <= '9'; ++i) { part *= 0.1f; v += part * (float)(w[i] - '0'); }
    *out = v;
    return TRUE;
}
static BOOL lb_is(const char *a, const char *b) { while (*a && *a == *b) { ++a; ++b; } return *a == *b; }
static void lb_parse(const char *t, UINT length) {
    UINT at = 0, sheet = 0;
    lb_sources = 0;
    for (UINT i = 0; i < SCENE_TRACK_SLOTS; ++i) { rt_zero(lb_track + i, sizeof(LbTrack)); lb_track[i].hang = lb_track[i].flood = lb_track[i].bounce = 1.0f; lb_track[i].key = lb_track[i].hung = 1.0f; lb_track[i].dim = 0.30f; lb_track[i].indoors = 1.0f; lb_track[i].lift = 1.3f; lb_track[i].paint = 0.5f; lb_track[i].halo = lb_track[i].deep = 1.0f; }
    while (at < length) {
        UINT end = at;
        while (end < length && t[end] != '\n') ++end;
        char w[24];
        UINT i = at;
        if (t[at] == '[') {
            sheet = 0;
            for (i = at + 1; i < end && t[i] != ']'; ++i) if (t[i] >= '0' && t[i] <= '9') sheet = sheet * 10 + (UINT)(t[i] - '0');
            if (sheet < SCENE_TRACK_SLOTS) lb_track[sheet].listed = TRUE;
        } else if (sheet && sheet < SCENE_TRACK_SLOTS && lb_word(t, &i, end, w, sizeof(w))) {
            LbTrack *k = lb_track + sheet;
            float *three = lb_is(w, "sky") ? k->sky : (lb_is(w, "horizon") ? k->horizon : (lb_is(w, "sun") || lb_is(w, "moon") ? k->sun : (lb_is(w, "fill") ? k->fill : (lb_is(w, "shade") ? k->shade : (lb_is(w, "edge") ? k->edge : 0)))));
            if (three) for (UINT q = 0; q < 3; ++q) lb_number(t, &i, end, three + q);
            else if (lb_is(w, "hang")) lb_number(t, &i, end, &k->hang);
            else if (lb_is(w, "darker")) lb_number(t, &i, end, &k->darker);
            else if (lb_is(w, "lighter")) lb_number(t, &i, end, &k->lighter);
            else if (lb_is(w, "flood")) lb_number(t, &i, end, &k->flood);
            else if (lb_is(w, "lift")) lb_number(t, &i, end, &k->lift);
            else if (lb_is(w, "least")) lb_number(t, &i, end, &k->least);
            else if (lb_is(w, "paint")) lb_number(t, &i, end, &k->paint);
            else if (lb_is(w, "raise")) lb_number(t, &i, end, &k->raise);
            else if (lb_is(w, "follow")) lb_number(t, &i, end, &k->follow);
            else if (lb_is(w, "pale")) lb_number(t, &i, end, &k->pale);
            else if (lb_is(w, "halo")) lb_number(t, &i, end, &k->halo);
            else if (lb_is(w, "neon")) lb_number(t, &i, end, &k->neon);
            else if (lb_is(w, "reach")) lb_number(t, &i, end, &k->reach);
            else if (lb_is(w, "deep")) lb_number(t, &i, end, &k->deep);
            else if (lb_is(w, "bounce")) lb_number(t, &i, end, &k->bounce);
            else if (lb_is(w, "form")) lb_number(t, &i, end, &k->form);
            else if (lb_is(w, "tint")) lb_number(t, &i, end, &k->tint);
            else if (lb_is(w, "key")) lb_number(t, &i, end, &k->key);
            else if (lb_is(w, "hung")) lb_number(t, &i, end, &k->hung);
            else if (lb_is(w, "within")) lb_number(t, &i, end, &k->within);
            else if (lb_is(w, "dim")) lb_number(t, &i, end, &k->dim);
            else if (lb_is(w, "indoors")) lb_number(t, &i, end, &k->indoors);
            else if (lb_is(w, "cone")) lb_number(t, &i, end, &k->cone);
            else if (lb_is(w, "outside")) lb_number(t, &i, end, &k->outside);
            else if (lb_is(w, "spark")) lb_number(t, &i, end, &k->spark);
            else if (lb_is(w, "middle")) lb_number(t, &i, end, &k->middle);
            else if (lb_is(w, "round")) lb_number(t, &i, end, &k->round);
            else if (lb_is(w, "photo")) lb_number(t, &i, end, &k->photo);
            else {
                UINT how = lb_is(w, "lamp") ? 0u : (lb_is(w, "glow") ? 1u : (lb_is(w, "plain") ? 2u : (lb_is(w, "panes") ? 3u : (lb_is(w, "painted") ? 4u : 5u))));
                if (how < 5 && lb_sources < LB_SOURCES) {
                    LbSource *s = lb_source + lb_sources;
                    rt_zero(s, sizeof(*s));
                    s->sheet = (BYTE)sheet; s->how = (BYTE)how;
                    if (lb_word(t, &i, end, s->name, sizeof(s->name))) {
                        float lo = how == 2 ? 120.0f : 190.0f;
                        if (how != 2) {
                            s->kind = (BYTE)s->name[0];
                            UINT n = 0;
                            for (const char *c = s->name + 1; *c >= '0' && *c <= '9'; ++c) n = n * 10 + (UINT)(*c - '0');
                            s->number = (BYTE)n;
                        }
                        if (lb_number(t, &i, end, &s->power)) {
                            if (how != 1) lb_number(t, &i, end, &lo);
                            s->lo = (BYTE)light_clamp(lo, 0, 255);
                            if (lb_number(t, &i, end, s->rgb)) { s->own = 1; lb_number(t, &i, end, s->rgb + 1); lb_number(t, &i, end, s->rgb + 2); s->keeps = lb_word(t, &i, end, w, sizeof(w)) && lb_is(w, "keeps"); }
                            ++lb_sources;
                        }
                    }
                }
            }
        }
        at = end + 1;
    }
}
static void lb_load_file(const WCHAR *path) {
    lb_read = TRUE;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size;
    DWORD got = 0;
    if (GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart < 1024 * 1024) {
        char *t = (char *)rt_valloc((UINT)size.QuadPart + 1u);
        if (t && ReadFile(f, t, (DWORD)size.QuadPart, &got, 0)) lb_parse(t, got);
        if (t) VirtualFree(t, 0, MEM_RELEASE);
    }
    CloseHandle(f);
    wo_render_event("light_sources", lb_sources);
}
/* Beside lighting.yaml. */
static BOOL lb_beside(const WCHAR *name, WCHAR *path) {
    UINT n = 0, cut = 0;
    for (; scene_yaml_path[n] && n + 32 < MAX_PATH; ++n) { path[n] = scene_yaml_path[n]; if (path[n] == L'\\' || path[n] == L'/') cut = n + 1; }
    if (!n) return FALSE;
    for (n = cut; (path[n] = *name++); ++n) {}
    return TRUE;
}
static void lb_load(void) {
    WCHAR path[MAX_PATH];
    if (!lb_read && lb_beside(L"lights.txt", path)) lb_load_file(path);
}
/* --- The pictures --- */
static const float *lb_texel(UINT slot, float u, float v, const BYTE **bgra) {
    if (slot >= SHIP_SLOTS || !lb_page[slot]) return 0;
    UINT x = (UINT)(light_clamp(u, 0, 0.9999f) * 256.0f), y = (UINT)(light_clamp(v, 0, 0.9999f) * 256.0f);
    *bgra = lb_page[slot] + (y * 256u + x) * 4u;
    return lb_linear;
}
/* Is its picture grass: solid all over, and plainly green? */
static BOOL lb_green(const LmFace *f) {
    float sum[3] = {0, 0, 0};
    UINT n = 0;
    for (UINT i = 0; i < 4; ++i) for (UINT j = 0; i + j < 4; ++j) {
        float a = ((float)i + 0.33f) / 4.0f, b = ((float)j + 0.33f) / 4.0f, w[3] = {1.0f - a - b, a, b}, u = 0, v = 0;
        for (UINT k = 0; k < 3; ++k) { const LitVertex *p = rt_scn_objs[f->object].verts + f->v[k]; u += p->u * w[k]; v += p->v * w[k]; }
        const BYTE *c;
        if (!lb_texel(f->slot, u, v, &c)) return FALSE;
        if (!c[3]) return FALSE;
        sum[0] += c[2]; sum[1] += c[1]; sum[2] += c[0]; ++n;
    }
    return n && sum[1] > 40.0f * (float)n && sum[1] > 1.15f * sum[0] && sum[1] > 1.25f * sum[2];
}
static const MatRect *lb_picture(UINT slot, float u, float v) {
    if (slot >= SHIP_SLOTS || !ship_page_source[slot].known) return 0;
    UINT sheet = track_page_slot(ship_page_source[slot].name), page = ship_page_source[slot].page;
    UINT x = (UINT)(light_clamp(u, 0, 0.9999f) * 256.0f), y = (UINT)(light_clamp(v, 0, 0.9999f) * 256.0f);
    for (UINT i = 0; i < mat_rects; ++i) {
        const MatRect *r = mat_rect + i;
        if (r->sheet == sheet && r->page == page && x >= r->x && x < (UINT)r->x + r->w && y >= r->y && y < (UINT)r->y + r->h) return r;
    }
    return 0;
}
/* A track face's corners on its page, as they go round it; FALSE if its tile is not listed. */
static UINT lb_sheet;
static UINT lb_slot_of(UINT page) { /* (the race's pages lie in their order; they need not) */
    for (UINT k = 0; k < SHIP_SLOTS; ++k) {
        UINT s = (page + k) % SHIP_SLOTS;
        if (ship_page_source[s].known && ship_page_source[s].page == page && track_page_slot(ship_page_source[s].name) == lb_sheet) return s;
    }
    return SHIP_SLOTS;
}
static BOOL lb_tile(const BYTE *face, UINT *slot, float (*uv)[2]) {
    for (UINT i = 0; i < mat_rects; ++i) {
        const MatRect *r = mat_rect + i;
        if (r->sheet != lb_sheet || r->kind != 'R' || r->number != face[14]) continue;
        *slot = lb_slot_of(r->page);
        if (*slot >= SHIP_SLOTS) return FALSE;
        for (UINT c = 0; c < 4; ++c) {
            float a = c == 0 || c == 3 ? 1.0f : 0.0f, b = c >= 2 ? 1.0f : 0.0f;
            if (face[15] & 4) a = 1.0f - a;
            uv[c][0] = ((float)r->x + 0.5f + a * ((float)r->w - 1.0f)) / 256.0f;
            uv[c][1] = ((float)r->y + 0.5f + b * ((float)r->h - 1.0f)) / 256.0f;
        }
        return TRUE;
    }
    return FALSE;
}
/* A triangle's corners on its page; FALSE if there is no picture on it. */
static BOOL lb_tri_uv(UINT t, UINT *slot, float (*uv)[2]) {
    const RtTriSource *s = rt_tri_source + t;
    if (s->face != 0xffffffffu) {
        float all[4][2];
        if (!lb_tile(rt_ctx.faces + s->face * 20, slot, all)) return FALSE;
        const UINT turn = lb_tri_turn[t] & 1u;
        for (UINT k = 0; k < 3; ++k) { UINT c = k == 0 ? 0 : k + turn; uv[k][0] = all[c][0]; uv[k][1] = all[c][1]; }
        return lb_page[*slot] != 0;
    }
    const LitVertex *v = rt_scn_objs[s->object].verts, *c[3] = {v + s->a, v + s->b, v + s->c};
    float wide = 0;
    *slot = s->slot;
    for (UINT k = 0; k < 3; ++k) {
        uv[k][0] = c[k]->u; uv[k][1] = c[k]->v;
        wide += rt_fabs(c[k]->u - c[0]->u) + rt_fabs(c[k]->v - c[0]->v);
    }
    return wide > 0.001f && *slot < SHIP_SLOTS && lb_page[*slot] && lb_picture(*slot, (uv[0][0] + uv[1][0] + uv[2][0]) / 3.0f, (uv[0][1] + uv[1][1] + uv[2][1]) / 3.0f);
}
/* --- Lamps --- */
static void lb_add(RtVec3 at, RtVec3 n, const float *rgb, float area, float omni, BYTE keeps) {
    float size = light_sqrt(area * 0.3183f);
    for (UINT i = 0; i < lb_lights; ++i) { /* two halves of one */
        LbLight *l = lb_light + i;
        RtVec3 d = rv3_sub(l->at, at);
        float near_by = 0.6f * (size + l->size) + 20.0f;
        if (near_by > 700.0f) near_by = 700.0f;
        if (size < 300.0f && near_by > 260.0f) near_by = 260.0f;
        if (l->hung || l->keeps != keeps || rv3_dot(l->n, n) < 0.90f || rv3_dot(d, d) > near_by * near_by) continue;
        float k = area / (area + l->weight);
        l->at = rv3_add(l->at, rv3_mul(d, -k));
        l->n = rv3_norm(rv3_add(rv3_mul(l->n, 1.0f - k), rv3_mul(n, k)));
        l->weight += area;
        l->size = light_sqrt(l->weight * 0.3183f);
        for (UINT q = 0; q < 3; ++q) l->rgb[q] += rgb[q];
        return;
    }
    if (lb_lights >= LB_LIGHTS) return;
    LbLight *l = lb_light + lb_lights++;
    rt_zero(l, sizeof(*l));
    l->at = at; l->n = n; l->size = size; l->omni = omni; l->weight = area; l->keeps = keeps;
    for (UINT q = 0; q < 3; ++q) l->rgb[q] = rgb[q];
}
/* What of a triangle is a lamp: looked at in small parts, and those that lie together are one. */
/* A lamp has the colour it and all round it is painted in, at its full strength; one that is
 * painted black is off. FALSE: where the paint is not followed lamps are as listed. */
static void lb_hue(const float *paint, float *hue) {
    float top = paint[0] > paint[1] ? paint[0] : paint[1], k;
    if (paint[2] > top) top = paint[2];
    k = light_smoothstep(0.008f, 0.10f, top) / (top > 0.01f ? top : 0.01f);
    for (UINT q = 0; q < 3; ++q) hue[q] = lb_now->follow > 0 ? paint[q] * k : 1.0f;
}
typedef struct LbPart { RtVec3 at; float rgb[3], area; } LbPart;
/* What gives light, for its glow (bloom.c): the triangles, and how much of one they are. */
#define LB_EMITS 6144u
typedef struct LbEmit { RtVec3 p[3], mid; float uv[3][2], size, level; BYTE slot; } LbEmit; /* slot: whose page of lamps; 255 none, all of it is one */
static LbEmit *lb_emit;
static UINT lb_emits;
static BOOL lb_noting;
static RtVec3 lb_road_below(RtVec3 p, RtVec3 *up) {
    UINT best_at = 0;
    float best = 1e30f;
    for (UINT i = 0; i < rt_ctx.face_count; i += 2) {
        const BYTE *f = rt_ctx.faces + i * 20;
        if (!(f[15] & 1)) continue;
        RtVec3 e = rv3_sub(rv3_mul(rv3_add(rt_tr_verts[((const WORD *)f)[0]], rt_tr_verts[((const WORD *)f)[2]]), 0.5f), p);
        float e2 = rv3_dot(e, e);
        if (e2 < best) { best = e2; best_at = i; }
    }
    const BYTE *f = rt_ctx.faces + best_at * 20;
    *up = rv3_norm(rv3((float)*(const SHORT *)(f + 8), -(float)*(const SHORT *)(f + 10), (float)*(const SHORT *)(f + 12)));
    if (up->y < 0) *up = rv3_mul(*up, -1.0f);
    return rv3_mul(rv3_add(rt_tr_verts[((const WORD *)f)[0]], rt_tr_verts[((const WORD *)f)[2]]), 0.5f);
}
static UiHdPage lb_lamp_page[SHIP_SLOTS]; /* a page's lamps: white, and all else black */
static DWORD lb_lamp_serial;
static BOOL lb_lamp_wanted[SHIP_SLOTS];
static void lb_note(const RtVec3 *p, const LbSource *s, float area, const float *hue, UINT slot, const float (*uv)[2]) {
    float top = hue[0] > hue[1] ? hue[0] : hue[1], most = 0;
    if (hue[2] > top) top = hue[2];
    if (lb_emits >= LB_EMITS || top <= 0.02f || area < 60.0f || s->how == 4) return;
    LbEmit *e = lb_emit + lb_emits++;
    e->mid = rv3_mul(rv3_add(p[0], rv3_add(p[1], p[2])), 1.0f / 3.0f);
    for (UINT k = 0; k < 3; ++k) { RtVec3 d = rv3_sub(p[k], e->mid); float far_off = rv3_dot(d, d); e->p[k] = p[k]; if (far_off > most) most = far_off; }
    e->size = light_sqrt(most);
    e->slot = s->how == 2 || slot >= SHIP_SLOTS ? 255 : (BYTE)slot;
    for (UINT k = 0; k < 3; ++k) { e->uv[k][0] = uv[k][0]; e->uv[k][1] = uv[k][1]; }
    if (e->slot != 255) lb_lamp_wanted[slot] = TRUE;
    e->level = light_clamp(top, 0, 1) * (s->how == 1 ? (rt_ctx.prof->rt_screens > 0 ? 0.90f : 0.55f) : s->how == 3 ? 0.70f : 1.0f);
    if (rt_ctx.prof->rt_track_ice > 0) return; /* And where the road mirrors it (ice does not). */
    RtVec3 up, at = lb_road_below(e->mid, &up);
    float over = rv3_dot(rv3_sub(e->mid, at), up);
    if (lb_emits >= LB_EMITS || over < 40.0f || over > 2600.0f) return;
    LbEmit *r = lb_emit + lb_emits++;
    *r = *e;
    r->mid = rv3_sub(e->mid, rv3_mul(up, 2.0f * over));
    for (UINT k = 0; k < 3; ++k) r->p[k] = rv3_add(r->mid, rv3_mul(rv3_sub(rv3_sub(e->p[k], rv3_mul(up, 2.0f * rv3_dot(rv3_sub(e->p[k], at), up))), r->mid), 1.25f)); /* (a road is not a mirror) */
    r->level = e->level * 0.45f;
}
static void lb_triangle_lamps(const RtVec3 *p, RtVec3 n, const LbSource *s, UINT slot, const float (*uv)[2], const float *paint, const float *hue) {
    RtVec3 e1 = rv3_sub(p[1], p[0]), e2 = rv3_sub(p[2], p[0]), cr = rv3_cross(e1, e2);
    float area = 0.5f * light_sqrt(rv3_dot(cr, cr)), wide = s->how == 3 ? 1500.0f : (s->how == 1 ? 620.0f : 300.0f);
    if (lb_noting) { lb_note(p, s, area, hue, slot, uv); return; }
    if (area < 60.0f || s->how == 4) return;
    UINT m = (UINT)(light_sqrt(2.0f * area) / 26.0f) + 1u;
    if (m < 4) m = 4;
    if (m > 72) m = 72;
    LbPart part[32];
    UINT parts = 0;
    float each = area / (float)(m * m);
    for (UINT i = 0; i < m; ++i) for (UINT j = 0; j < 2u * (m - i) - 1u; ++j) {
        float b = ((float)(j >> 1) + (j & 1 ? 0.6667f : 0.3333f)) / (float)m, a = ((float)i + (j & 1 ? 0.6667f : 0.3333f)) / (float)m, rgb[3], lum = 1;
        if (s->how != 2) {
            const BYTE *c;
            if (!lb_texel(slot, uv[0][0] + (uv[1][0] - uv[0][0]) * a + (uv[2][0] - uv[0][0]) * b, uv[0][1] + (uv[1][1] - uv[0][1]) * a + (uv[2][1] - uv[0][1]) * b, &c)) return;
            BYTE top = c[0] > c[1] ? c[0] : c[1];
            if (c[2] > top) top = c[2];
            if (!c[3] || (s->how != 1 && top < s->lo)) continue;
            for (UINT q = 0; q < 3; ++q) rgb[q] = lb_linear[c[2 - q]];
            lum = 0.299f * rgb[0] + 0.587f * rgb[1] + 0.114f * rgb[2];
        } else for (UINT q = 0; q < 3; ++q) rgb[q] = paint[q] * paint[q];
        RtVec3 at = rv3_add(p[0], rv3_add(rv3_mul(e1, a), rv3_mul(e2, b)));
        UINT k = 0;
        for (; k < parts; ++k) {
            RtVec3 d = rv3_sub(part[k].at, at);
            if (rv3_dot(d, d) < wide * wide) break;
        }
        if (k == parts) {
            if (parts == 32) continue;
            rt_zero(part + k, sizeof(LbPart));
            part[parts++].at = at;
        }
        float w = each / (part[k].area + each);
        part[k].at = rv3_add(part[k].at, rv3_mul(rv3_sub(at, part[k].at), w));
        part[k].area += each;
        for (UINT q = 0; q < 3; ++q) part[k].rgb[q] += (s->own ? s->rgb[q] * lum : rgb[q]) * each;
    }
    for (UINT k = 0; k < parts; ++k) {
        float size = light_sqrt(part[k].area * 0.3183f), off = size < 40.0f ? 40.0f : (size > 150.0f ? 150.0f : size);
        for (UINT q = 0; q < 3; ++q) part[k].rgb[q] *= s->power * 0.3183f * hue[q];
        lb_add(rv3_add(part[k].at, rv3_mul(n, off)), n, part[k].rgb, part[k].area, s->how == 1 || s->how == 3 ? 0.05f : 0.50f, s->keeps);
    }
}
static const LbSource *lb_source_of(const MatRect *r) {
    if (r) for (UINT i = 0; i < lb_sources; ++i) {
        const LbSource *s = lb_source + i;
        if (s->sheet == r->sheet && s->how != 2 && s->kind == r->kind && s->number == r->number) return s;
    }
    return 0;
}
static const LbSource *lb_source_plain(const char *name) {
    for (UINT i = 0; i < lb_sources; ++i) {
        const LbSource *s = lb_source + i;
        if (s->sheet != lb_sheet || s->how != 2) continue;
        UINT k = 0;
        while (s->name[k] && yaml_lower(s->name[k]) == yaml_lower(name[k])) ++k;
        if (!s->name[k] || s->name[0] == '*') return s;
    }
    return 0;
}
/* Corners that are their own light: those of faces without a picture that are listed. What
 * is merely painted bright is lit like the rest. */
static void lb_own_light(UINT sets) {
    for (UINT oi = 0; oi < rt_scn_obj_count; ++oi) {
        const RtScnObjRef *ref = rt_scn_objs + oi;
        const ShadowList *lists = *(const ShadowList *const *)(ref->obj + 0x1c);
        char name[20];
        copy((BYTE *)name, ref->obj, 16); name[16] = 0;
        for (UINT v = 0; v < ref->vert_count; ++v) rt_scn_emissive[ref->orig_offset + v] = 0;
        const LbSource *plain = lb_source_plain(name);
        if (!lists || !plain) continue;
        for (UINT k = 0; k < sets; ++k) for (UINT t = 0; t < lists[k].count && lists[k].triangles && lists[k].count <= 4096; ++t) {
            const ShadowTriangle *q = lists[k].triangles + t;
            const WORD id[3] = {q->a, q->b, q->c};
            UINT top = 0;
            for (UINT j = 0; j < 3; ++j) {
                if (id[j] >= ref->vert_count) { top = 0; break; }
                DWORD x = rt_scn_orig_rgb[ref->orig_offset + id[j]];
                for (UINT b = 0; b < 24; b += 8) if ((x >> b & 255) > top) top = x >> b & 255;
            }
            if (top < plain->lo || lb_picture(k, ref->verts[id[0]].u, ref->verts[id[0]].v)) continue; /* (a bar has a picture: lb_is_plain) */
            for (UINT j = 0; j < 3; ++j) rt_scn_emissive[ref->orig_offset + id[j]] = 1;
        }
    }
}
static RtVec3 lb_road_near(RtVec3 p) {
    RtVec3 at = p;
    float best = 1e30f;
    for (UINT r = 0; r < rt_road_count; r += 2) {
        RtVec3 e = rv3_sub(rt_road_ctrs[r], p);
        float e2 = rv3_dot(e, e);
        if (e2 < best) { best = e2; at = rt_road_ctrs[r]; }
    }
    return at;
}
static void lb_find_lamps(UINT sets) {
    if (!lb_noting) lb_lights = lb_hung = 0;
    for (UINT i = 0; i < rt_ctx.face_count; ++i) {
        const BYTE *f = rt_ctx.faces + i * 20;
        const WORD *v = (const WORD *)f;
        UINT slot;
        float uv[4][2];
        if (!lb_tile(f, &slot, uv)) continue;
        const LbSource *s = 0;
        for (UINT k = 0; k < lb_sources && !s; ++k) if (lb_source[k].sheet == lb_sheet && lb_source[k].how != 2 && lb_source[k].kind == 'R' && lb_source[k].number == f[14]) s = lb_source + k;
        if (!s) continue;
        RtVec3 n = rv3_norm(rv3((float)*(const SHORT *)(f + 8), -(float)*(const SHORT *)(f + 10), (float)*(const SHORT *)(f + 12)));
        for (UINT h = 0; h < 2; ++h) {
            RtVec3 p[3] = {rt_tr_verts[v[0]], rt_tr_verts[v[1 + h]], rt_tr_verts[v[2 + h]]};
            float w[3][2] = {{uv[0][0], uv[0][1]}, {uv[1 + h][0], uv[1 + h][1]}, {uv[2 + h][0], uv[2 + h][1]}}, white[3] = {1, 1, 1}, paint[3], hue[3];
            for (UINT q = 0; q < 3; ++q) paint[q] = (float)scene_track_orig_rgb[i * 3 + q] / 255.0f;
            lb_hue(paint, hue);
            if (s->keeps) hue[0] = hue[1] = hue[2] = 1.0f;
            lb_triangle_lamps(p, n, s, slot, (const float (*)[2])w, white, hue);
        }
    }
    for (UINT oi = 0; oi < rt_scn_obj_count; ++oi) {
        const RtScnObjRef *ref = rt_scn_objs + oi;
        const ShadowList *lists = *(const ShadowList *const *)(ref->obj + 0x1c);
        char name[20];
        copy((BYTE *)name, ref->obj, 16); name[16] = 0;
        if (!lists || ref->prop) continue;
        const LbSource *plain = lb_source_plain(name);
        for (UINT k = 0; k < sets; ++k) for (UINT t = 0; t < lists[k].count && lists[k].triangles && lists[k].count <= 4096; ++t) {
            const ShadowTriangle *q = lists[k].triangles + t;
            if (q->a >= ref->vert_count || q->b >= ref->vert_count || q->c >= ref->vert_count) continue;
            const LitVertex *c[3] = {ref->verts + q->a, ref->verts + q->b, ref->verts + q->c};
            float uv[3][2], wide = 0, paint[3] = {0, 0, 0}, top = 0;
            for (UINT j = 0; j < 3; ++j) {
                uv[j][0] = c[j]->u; uv[j][1] = c[j]->v;
                wide += rt_fabs(c[j]->u - c[0]->u) + rt_fabs(c[j]->v - c[0]->v);
                DWORD o = rt_scn_orig_rgb[ref->orig_offset + (UINT)(c[j] - ref->verts)];
                for (UINT x = 0; x < 3; ++x) paint[x] += (float)((o >> (16 - x * 8)) & 255) * (1.0f / 765.0f);
            }
            for (UINT x = 0; x < 3; ++x) if (paint[x] > top) top = paint[x];
            const MatRect *pic = lb_picture(k, (uv[0][0] + uv[1][0] + uv[2][0]) / 3.0f, (uv[0][1] + uv[1][1] + uv[2][1]) / 3.0f);
            if (pic && wide <= 0.001f) continue; /* a board's bar: its picture's light is the picture's to give */
            const LbSource *s = pic ? lb_source_of(pic) : (plain && top * 255.0f >= (float)plain->lo ? plain : 0);
            if (!s) continue;
            RtVec3 p[3] = {rt_scn_world[ref->orig_offset + q->a], rt_scn_world[ref->orig_offset + q->b], rt_scn_world[ref->orig_offset + q->c]};
            RtVec3 n = rv3_norm(rv3_cross(rv3_sub(p[1], p[0]), rv3_sub(p[2], p[0]))), mid = rv3_mul(rv3_add(p[0], rv3_add(p[1], p[2])), 1.0f / 3.0f);
            if (rv3_dot(n, rv3_add(rv3_sub(lb_road_near(mid), mid), rv3(0, 650.0f, 0))) < 0) n = rv3_mul(n, -1.0f);
            float hue[3] = {1, 1, 1};
            if (s->how != 2 && !s->keeps) lb_hue(paint, hue);
            lb_triangle_lamps(p, n, s, k, (const float (*)[2])uv, paint, hue);
        }
    }
}
#define LB_SKIP 0.5f /* of a ray's way: it begins off what it is of. (Ten units, as it was, are through the wall of a corner.) */
static float lb_scale_most(UINT k); /* (lb_fit) */
#define LB_COLOURED 1.5f /* so much more a coloured fixture gives in a photograph: a tunnel lit by its statues' eyes is lit by them */
/* --- Rays --- */
static void lb_weights(UINT t, RtVec3 p, float *w) { /* of its corners */
    const RtTri *tr = rt_tris + t;
    RtVec3 d = rv3_sub(p, tr->v0);
    float a = rv3_dot(tr->e1, tr->e1), b = rv3_dot(tr->e1, tr->e2), c = rv3_dot(tr->e2, tr->e2), x = rv3_dot(d, tr->e1), y = rv3_dot(d, tr->e2), det = a * c - b * b;
    if (det < 1e-6f) { w[0] = w[1] = w[2] = 1.0f / 3.0f; return; }
    w[1] = light_clamp((c * x - b * y) / det, 0, 1);
    w[2] = light_clamp((a * y - b * x) / det, 0, 1);
    w[0] = 1.0f - w[1] - w[2];
    if (w[0] < 0) { w[1] += 0.5f * w[0]; w[2] += 0.5f * w[0]; w[0] = 0; }
}
static BOOL lb_through(UINT t, RtVec3 p) { /* a hole, there? */
    UINT slot;
    float uv[3][2], w[3];
    const BYTE *c;
    if (!(lb_tri_turn[t] & 2u) || !lb_tri_uv(t, &slot, uv)) return FALSE;
    lb_weights(t, p, w);
    /* As much of it is there as its picture has between texels, not texel by texel: of the rays
     * through a leaf's edge, so many go by. Which ones, by where they meet it. */
    float u = (uv[0][0] * w[0] + uv[1][0] * w[1] + uv[2][0] * w[2]) * 256.0f - 0.5f, v = (uv[0][1] * w[0] + uv[1][1] * w[1] + uv[2][1] * w[2]) * 256.0f - 0.5f;
    float fu = u - (float)(int)u, fv = v - (float)(int)v, there = 0;
    if (u < 0) { u = 0; fu = 0; }
    if (v < 0) { v = 0; fv = 0; }
    for (UINT k = 0; k < 4; ++k) {
        float a = (k & 1 ? (float)((int)u + 1) : (float)(int)u) + 0.5f, b = (k & 2 ? (float)((int)v + 1) : (float)(int)v) + 0.5f;
        if (lb_texel(slot, a / 256.0f, b / 256.0f, &c) && c[3]) there += (k & 1 ? fu : 1.0f - fu) * (k & 2 ? fv : 1.0f - fv);
    }
    DWORD h = rt_hash((DWORD)(int)(p.x * 7.0f) * 73856093u ^ (DWORD)(int)(p.y * 7.0f) * 19349663u ^ (DWORD)(int)(p.z * 7.0f) * 83492791u);
    return there <= (float)(h & 0xffffu) / 65536.0f;
}
static BOOL lb_meets(RtVec3 o, RtVec3 d, float from, float to, float *t, int *tri) {
    float least = from;
    for (UINT k = 0; k < 48; ++k) { /* (through all of a tree's leaves) */
        if (!rt_bvh_closest(o, d, least, to, t, tri)) return FALSE;
        if (!lb_holed || !lb_through((UINT)*tri, rv3_add(o, rv3_mul(d, *t)))) return TRUE;
        least = *t + 4.0f;
    }
    return TRUE; /* (so many leaves: none gets through) */
}
static BOOL lb_blocked(RtVec3 o, RtVec3 d, float from, float to) {
    float t; int tri;
    if (to <= from || !rt_bvh_occluded(o, d, from, to)) return FALSE;
    return !lb_holed || lb_meets(o, d, from, to, &t, &tri);
}
static float lb_seq(UINT i, float of, float from) { float x = from + (float)i * of; return x - (float)(int)x; }
#define LB_U(i, from) lb_seq(i, 0.7548776662f, from)
#define LB_V(i, from) lb_seq(i, 0.5698402910f, from)
/* Of the lamps, those that can matter to what lies within `r` of a place. */
typedef struct LbHere { WORD id[LB_HERE]; float most[LB_HERE]; UINT n; } LbHere;
static void lb_here(RtVec3 mid, float r, float least, LbHere *h) {
    h->n = 0;
    for (UINT i = 0; i < lb_lights; ++i) {
        const LbLight *l = lb_light + i;
        RtVec3 d = rv3_sub(l->at, mid);
        float dist = light_sqrt(rv3_dot(d, d)) - r, top = l->rgb[0] > l->rgb[1] ? l->rgb[0] : l->rgb[1];
        if (l->rgb[2] > top) top = l->rgb[2];
        if (dist < 0) dist = 0;
        float most = top / (dist * dist + l->size * l->size);
        if (most < least) continue;
        if (l->omni < 0.5f && dist > 0 && rv3_dot(rv3_sub(mid, l->at), l->n) < -r) most *= l->omni; /* behind it */
        if (most < least) continue;
        UINT at = h->n < LB_HERE ? h->n++ : LB_HERE;
        if (at == LB_HERE) {
            UINT low = 0;
            for (UINT k = 1; k < LB_HERE; ++k) if (h->most[k] < h->most[low]) low = k;
            if (h->most[low] >= most) continue;
            at = low;
        }
        h->id[at] = (WORD)i; h->most[at] = most;
    }
}
static float lb_geometry(const LbLight *l, RtVec3 p, RtVec3 n, RtVec3 *to, float *dist) {
    *to = rv3_sub(l->at, p);
    float d2 = rv3_dot(*to, *to);
    *dist = light_sqrt(d2);
    if (*dist < 1.0f) return 0;
    float facing = rv3_dot(n, *to) / *dist, away = -rv3_dot(l->n, *to) / *dist, lobe;
    facing = (facing + 0.06f) / 1.06f;
    if (facing <= 0) return 0;
    if (away < 0) away = 0;
    lobe = l->omni + (1.0f - l->omni) * away;
    return facing * lobe / (d2 + l->size * l->size);
}
static float lb_reach; /* a lamp is worth no more beyond it; 0, as far as it shines */
static float lb_reached(const LbLight *l, float dist) {
    float k = dist * lb_reach;
    if (!lb_reach || l->hung) return 1.0f;
    k = 1.0f / (1.0f + k * k);
    return k * k;
}
/* Straight from the lamps and the sun. `n` as it is shaded, `flat` as it is. */
/* Where the sun's rays of a texel begin: over a round thing, where it bulges (lm_bulge). */
static RtVec3 lb_over(const LmFace *f, UINT x, UINT y, RtVec3 p, RtVec3 n) {
    if (!f->round || f->lift[0] + f->lift[1] + f->lift[2] + f->lift[3] <= 0) return p;
    float w[4], lift = 0;
    lm_weights(f, x, y, w);
    for (UINT k = 0; k < f->corners; ++k) lift += f->lift[k] * w[k];
    return rv3_add(p, rv3_mul(n, lift));
}
/* Between the pieces of a cave's rock are cracks no wider than a few units, and the sun came in
 * through them in spots. Indoors it has come through something wider, or not at all. */
#define LB_CRACK 30.0f
static BOOL lb_sun_comes(RtVec3 p, RtVec3 n, RtVec3 d) {
    if (lb_blocked(p, d, LB_SKIP, 120000.0f)) return FALSE;
    RtVec3 o = rv3_sub(n, rv3_mul(d, rv3_dot(n, d))), c;
    float l = light_sqrt(rv3_dot(o, o));
    if (l < 0.05f) o = rt_ctx.sun_t; else o = rv3_mul(o, 1.0f / l); /* (away from what it falls on) */
    c = rv3_mul(rv3_cross(d, o), LB_CRACK);
    return !lb_blocked(rv3_add(p, rv3_mul(o, LB_CRACK)), d, LB_SKIP, 120000.0f) &&
           (!lb_blocked(rv3_add(p, c), d, LB_SKIP, 120000.0f) || !lb_blocked(rv3_sub(p, c), d, LB_SKIP, 120000.0f));
}
static void lb_straight(RtVec3 p, RtVec3 over, RtVec3 n, RtVec3 flat, BOOL inside, const LbHere *h, UINT lamp_rays, UINT sun_rays, float ju, float jv, float *out) {
    out[0] = out[1] = out[2] = 0;
    for (UINT k = 0; k < h->n; ++k) {
        const LbLight *l = lb_light + h->id[k];
        RtVec3 to;
        float dist, g = lb_geometry(l, p, n, &to, &dist), top = l->rgb[0] > l->rgb[1] ? l->rgb[0] : l->rgb[1];
        if (l->rgb[2] > top) top = l->rgb[2];
        g *= lb_reached(l, dist);
        if (g * top < 0.0012f || rv3_dot(flat, to) <= 0) continue;
        UINT rays = g * top < 0.02f ? (lamp_rays + 2u) / 3u : lamp_rays, seen = 0;
        RtVec3 a, b;
        rt_onb(l->omni > 0.5f ? rv3_mul(to, 1.0f / dist) : l->n, &a, &b);
        float spread = l->omni > 0.5f ? 260.0f : l->size * 0.8f;
        for (UINT r = 0; r < rays; ++r) {
            float s, c, rad = light_sqrt(LB_U(r, ju)) * spread;
            rt_sincos(6.2831853f * LB_V(r, jv + (float)k * 0.381966f), &s, &c);
            RtVec3 e = rv3_sub(rv3_add(l->at, rv3_add(rv3_mul(a, rad * c), rv3_mul(b, rad * s))), p);
            float el = light_sqrt(rv3_dot(e, e));
            if (el < 20.0f || !lb_blocked(p, rv3_mul(e, 1.0f / el), LB_SKIP, el - 12.0f)) ++seen;
        }
        if (seen) for (UINT q = 0; q < 3; ++q) out[q] += l->rgb[q] * g * (float)seen / (float)rays;
    }
    float turned = rv3_dot(n, rt_ctx.sun_dir);
    if (turned > 0 && rv3_dot(flat, rt_ctx.sun_dir) > -0.05f && lb_sun[0] + lb_sun[1] + lb_sun[2] > 0) {
        UINT seen = 0, sent = 0;
        float cone = lb_now->cone > 0 ? lb_now->cone : rt_ctx.prof->rt_sun_cone * 0.55f;
        for (UINT r = 0; r < sun_rays; ++r) {
            float s, c, rad = light_sqrt(LB_U(r, ju)) * cone;
            rt_sincos(6.2831853f * LB_V(r, jv), &s, &c);
            RtVec3 d = rv3_norm(rv3_add(rt_ctx.sun_dir, rv3_add(rv3_mul(rt_ctx.sun_t, rad * c), rv3_mul(rt_ctx.sun_b, rad * s))));
            ++sent;
            if (inside ? lb_sun_comes(over, n, d) : !lb_blocked(over, d, LB_SKIP, 120000.0f)) ++seen;
            if (r == 3 && (seen == 0 || seen == 4)) break;
        }
        for (UINT q = 0; q < 3; ++q) out[q] += lb_sun[q] * turned * (float)seen / (float)sent;
    }
}
static void lb_sky_at(RtVec3 d, float *rgb) {
    float up = light_clamp(d.y, 0, 1), k = light_smoothstep(0.02f, 0.62f, up), low = d.y < 0 ? 0.55f : 1.0f;
    for (UINT q = 0; q < 3; ++q) rgb[q] = (lb_horizon[q] + (lb_sky[q] - lb_horizon[q]) * k) * low;
}
/* Where a triangle's place is on its patch. */
static const float *lb_patch_texel(UINT t, RtVec3 p) {
    const LmFace *f = lm_faces + lb_tri_face[t];
    const RtTriSource *src = rt_tri_source + t;
    float w[3], s = 0, u = 0;
    lb_weights(t, p, w);
    for (UINT k = 0; k < 3; ++k) {
        UINT corner = 0;
        if (src->face != 0xffffffffu) { /* round the face: 0 1 3 2 of the patch's */
            static const BYTE round[4] = {0, 1, 3, 2};
            corner = round[k == 0 ? 0 : k + (lb_tri_turn[t] & 1u)];
        } else {
            WORD v = k == 0 ? src->a : (k == 1 ? src->b : src->c);
            while (corner < 3 && f->v[corner] != v) ++corner;
        }
        s += w[k] * (float)(corner & 1); u += w[k] * (float)(corner >> 1);
    }
    UINT x = (UINT)(light_clamp(s, 0, 1) * (float)(f->w - 1u) + 0.5f), y = (UINT)(light_clamp(u, 0, 1) * (float)(f->h - 1u) + 0.5f);
    return lb_dir + ((UINT)f->at + y * f->w + x) * 3u;
}
/* What a triangle sends back towards where a ray came from. */
static void lb_sends(UINT t, RtVec3 p, RtVec3 d, BOOL fine, float *out) {
    const float *a = lb_tri_albedo[t], *straight = lb_tri_dir[t], *ind = lb_tri_ind[t];
    float back = 1.0f;
    if (lb_tri_face[t] >= 0) {
        if (rv3_dot(d, lm_faces[lb_tri_face[t]].n) > 0) back = 0.30f;
        else if (fine && lb_dir) straight = lb_patch_texel(t, p);
    }
    for (UINT q = 0; q < 3; ++q) out[q] = a[q] * (straight[q] + ind[q]) * back;
}
static void lb_gather(RtVec3 p, RtVec3 n, RtVec3 flat, UINT rays, float ju, float jv, BOOL fine, float *out) {
    RtVec3 a, b;
    float sum[3] = {0, 0, 0};
    rt_onb(n, &a, &b);
    for (UINT r = 0; r < rays; ++r) {
        float u = LB_U(r, ju), s, c, rad = light_sqrt(u), rgb[3] = {0, 0, 0}, t;
        int tri;
        rt_sincos(6.2831853f * LB_V(r, jv), &s, &c);
        RtVec3 d = rv3_add(rv3_add(rv3_mul(a, rad * c), rv3_mul(b, rad * s)), rv3_mul(n, light_sqrt(1.0f - u)));
        if (rv3_dot(d, flat) < 0.01f) d = rv3_add(d, rv3_mul(flat, -2.0f * rv3_dot(d, flat) + 0.02f));
        if (lb_meets(p, d, LB_SKIP, LB_FAR, &t, &tri)) lb_sends((UINT)tri, rv3_add(p, rv3_mul(d, t)), d, fine, rgb);
        else lb_sky_at(d, rgb);
        for (UINT q = 0; q < 3; ++q) sum[q] += rgb[q];
    }
    for (UINT q = 0; q < 3; ++q) out[q] = sum[q] / (float)rays + lb_now->fill[q];
}
/* --- The triangles --- */
static void lb_tri_prepare(UINT t, void *arg) {
    (void)arg;
    float uv[3][2], sum[3] = {0, 0, 0};
    UINT slot, n = 0, holes = 0;
    if (lb_tri_uv(t, &slot, uv)) {
        for (UINT i = 0; i < 12; ++i) for (UINT j = 0; j + i < 12; ++j) {
            float a = ((float)i + 0.33f) / 12.0f, b = ((float)j + 0.33f) / 12.0f;
            const BYTE *c;
            if (!lb_texel(slot, uv[0][0] + (uv[1][0] - uv[0][0]) * a + (uv[2][0] - uv[0][0]) * b, uv[0][1] + (uv[1][1] - uv[0][1]) * a + (uv[2][1] - uv[0][1]) * b, &c)) continue;
            if (!c[3]) { ++holes; continue; }
            for (UINT q = 0; q < 3; ++q) sum[q] += lb_linear[c[2 - q]];
            ++n;
        }
        if (holes > 1) lb_tri_turn[t] |= 2u;
        for (UINT q = 0; q < 3; ++q) sum[q] = n ? sum[q] / (float)n : 0.05f;
    } else { /* what it is painted is what it is */
        const RtTriSource *s = rt_tri_source + t;
        const float k = 1.0f / 3.0f;
        if (s->face == 0xffffffffu) {
            UINT o = rt_scn_objs[s->object].orig_offset;
            for (UINT q = 0; q < 3; ++q)
                sum[q] = k * (lb_linear[(rt_scn_orig_rgb[o + s->a] >> (16 - q * 8)) & 255] + lb_linear[(rt_scn_orig_rgb[o + s->b] >> (16 - q * 8)) & 255] + lb_linear[(rt_scn_orig_rgb[o + s->c] >> (16 - q * 8)) & 255]);
        } else sum[0] = sum[1] = sum[2] = 0.1f;
    }
    float own = 2.2f; /* the pictures are darker than what they show would be */
    if (lb_now->photo > 0 && lb_tri_face[t] >= 0) own -= 0.8f * light_clamp(lb_now->photo, 0, 1) * lm_faces[lb_tri_face[t]].open; /* out of doors, as much as rock and wood send back, or shade is as light as what is in the sun */
    for (UINT q = 0; q < 3; ++q) lb_tri_albedo[t][q] = light_clamp(sum[q] * own, 0, 0.85f) * lb_now->bounce;
}
static RtVec3 lb_tri_normal(UINT t) {
    if (lb_tri_face[t] >= 0) return lm_faces[lb_tri_face[t]].n;
    RtVec3 n = rt_tris[t].n;
    if (rt_tri_source[t].face != 0xffffffffu) {
        const BYTE *fp = rt_ctx.faces + rt_tri_source[t].face * 20;
        return rv3_norm(rv3((float)*(const SHORT *)(fp + 8), -(float)*(const SHORT *)(fp + 10), (float)*(const SHORT *)(fp + 12)));
    }
    RtVec3 vn = rt_scn_norms[rt_scn_objs[rt_tri_source[t].object].orig_offset + rt_tri_source[t].a];
    return rv3_dot(n, vn) < 0 ? rv3_mul(n, -1.0f) : n;
}
static RtVec3 lb_tri_point(UINT t, UINT k) {
    static const float w[4][2] = {{0.333f, 0.333f}, {0.16f, 0.16f}, {0.66f, 0.16f}, {0.16f, 0.66f}};
    return rv3_add(rt_tris[t].v0, rv3_add(rv3_mul(rt_tris[t].e1, w[k][0]), rv3_mul(rt_tris[t].e2, w[k][1])));
}
static void lb_tri_straight(UINT t, void *arg) {
    (void)arg;
    RtVec3 n = lb_tri_normal(t);
    LbHere h;
    float r = light_sqrt(rv3_dot(rt_tris[t].e1, rt_tris[t].e1)), r2 = light_sqrt(rv3_dot(rt_tris[t].e2, rt_tris[t].e2)), sum[3] = {0, 0, 0};
    lb_here(rt_tris[t].ctr, r > r2 ? r : r2, 0.003f, &h);
    for (UINT k = 0; k < 4; ++k) {
        float got[3];
        RtVec3 off = rv3_add(lb_tri_point(t, k), rv3_mul(n, 14.0f));
        lb_straight(off, off, n, n, FALSE, &h, 2, 4, 0.13f + 0.25f * (float)k, 0.41f + 0.25f * (float)k, got);
        for (UINT q = 0; q < 3; ++q) sum[q] += 0.25f * got[q];
    }
    for (UINT q = 0; q < 3; ++q) lb_tri_dir[t][q] = sum[q];
}
static void lb_tri_gather(UINT t, void *arg) {
    (void)arg;
    RtVec3 n = lb_tri_normal(t);
    float sum[3] = {0, 0, 0};
    for (UINT k = 0; k < 4; ++k) {
        float got[3];
        lb_gather(rv3_add(lb_tri_point(t, k), rv3_mul(n, 14.0f)), n, n, lb_rays.tri, (float)(rt_hash(t * 4u + k) & 1023u) / 1024.0f, (float)(rt_hash(t * 4u + k + 77777u) & 1023u) / 1024.0f, FALSE, got);
        for (UINT q = 0; q < 3; ++q) sum[q] += 0.25f * got[q];
    }
    for (UINT q = 0; q < 3; ++q) lb_tri_was[t][q] = sum[q];
}
static void lb_rounds(UINT rounds) {
    for (UINT t = 0; t < rt_tri_count; ++t) for (UINT q = 0; q < 3; ++q) lb_tri_ind[t][q] = 0;
    for (UINT r = 0; r < rounds; ++r) {
        work_run(lb_tri_gather, 0, rt_tri_count, 16);
        for (UINT t = 0; t < rt_tri_count; ++t) for (UINT q = 0; q < 3; ++q) lb_tri_ind[t][q] = lb_tri_was[t][q];
    }
}
/* --- The lamps nobody drew --- */
#define LB_HUNG_HERE 12u
#define LB_OWN_HERE 14u
typedef struct LbGoal { RtVec3 p, n; float want[3], fixed[3], got[3], weight, open, g[LB_HUNG_HERE + LB_OWN_HERE]; WORD id[LB_HUNG_HERE + LB_OWN_HERE]; BYTE hung, own, use, road, away, lamps; UINT tri; float area; } LbGoal;
static LbGoal *lb_goal;
static float *lb_least; /* how far one may be dimmed */
static float *lb_scale; /* what a lamp that is there has to give, of what is listed for it */
static UINT lb_first, lb_flood; /* of the hung ones; of those that stand before walls */
#define LB_GAMMA 2.4f
#define LB_DARKEST 0.085f
static BOOL lb_by_day(void) { return lb_now->sun[0] + lb_now->sun[1] + lb_now->sun[2] > 1.5f; }
static float lb_unfilm(float c) { c = light_clamp(c, 0, 0.92f * LB_WHITE); return LB_WHITE * c / (LB_WHITE - c); }
static void lb_goal_fixed(UINT i, void *arg) { /* what comes from the sky and the sun */
    (void)arg;
    LbGoal *g = lb_goal + i;
    UINT open = 0;
    static const LbHere none;
    if (!g->use) return;
    lb_straight(g->p, g->p, g->n, g->n, FALSE, &none, 1, 6, 0.37f, 0.71f, g->fixed);
    for (UINT k = 0; k < 24; ++k) {
        RtVec3 a, b;
        float u = LB_U(k, 0.5f), s, c, rad = light_sqrt(u), rgb[3];
        rt_onb(g->n, &a, &b);
        rt_sincos(6.2831853f * LB_V(k, 0.5f), &s, &c);
        RtVec3 d = rv3_add(rv3_add(rv3_mul(a, rad * c), rv3_mul(b, rad * s)), rv3_mul(g->n, light_sqrt(1.0f - u)));
        if (lb_blocked(g->p, d, 5.0f, LB_FAR)) continue;
        ++open;
        lb_sky_at(d, rgb);
        for (UINT q = 0; q < 3; ++q) g->fixed[q] += rgb[q] / 24.0f;
    }
    g->open = (float)open / 24.0f;
}
static float lb_top(const float *c) { float t = c[0] > c[1] ? c[0] : c[1]; return c[2] > t ? c[2] : t; }
static void lb_goal_lamps(UINT i, void *arg) {
    (void)arg;
    LbGoal *g = lb_goal + i;
    g->hung = g->own = 0;
    if (!g->use) return;
    float worth[LB_HUNG_HERE + LB_OWN_HERE];
    for (UINT k = 0; k < lb_lights; ++k) {
        const LbLight *l = lb_light + k;
        RtVec3 to = rv3_sub(l->at, g->p), a, b;
        if (rv3_dot(to, to) > 12000.0f * 12000.0f || (g->away && k >= lb_first && k < lb_flood)) continue;
        float dist, v = lb_geometry(l, g->p, g->n, &to, &dist), seen = 0, w = v * (k >= lb_first ? l->size * l->size : lb_top(l->rgb));
        if (w < 0.004f) continue;
        rt_onb(rv3_mul(to, 1.0f / dist), &a, &b);
        float wide = k >= lb_first ? 150.0f : l->size * 0.5f;
        for (UINT r = 0; r < 4; ++r) {
            RtVec3 e = rv3_sub(rv3_add(l->at, rv3_add(rv3_mul(a, r & 1 ? wide : -wide), rv3_mul(b, r & 2 ? wide : -wide))), g->p);
            float el = light_sqrt(rv3_dot(e, e));
            if (el < 20.0f || !lb_blocked(g->p, rv3_mul(e, 1.0f / el), 6.0f, el - 12.0f)) seen += 0.25f;
        }
        v *= seen; w *= seen;
        if (v <= 0) continue;
        UINT from = k >= lb_first ? LB_OWN_HERE : 0, most = k >= lb_first ? LB_HUNG_HERE : LB_OWN_HERE, at;
        BYTE *n = k >= lb_first ? &g->hung : &g->own;
        if (*n < most) at = from + (*n)++;
        else {
            at = from;
            for (UINT x = from + 1; x < from + most; ++x) if (worth[x] < worth[at]) at = x;
            if (worth[at] >= w) continue;
        }
        g->g[at] = v; g->id[at] = (WORD)k; worth[at] = w;
    }
}
static void lb_hang(void) {
    lb_hung = 0;
    for (UINT r = 0; r < rt_road_count && lb_lights < LB_LIGHTS; ++r) {
        /* Over the middle of the road, and under whatever is over that. */
        RtVec3 c = rt_road_ctrs[r], sum = rv3(0, 0, 0);
        float n = 0, t, up = 1500.0f;
        int hit;
        for (UINT k = r > 4 ? r - 4 : 0; k < rt_road_count && k <= r + 4; ++k) {
            RtVec3 d = rv3_sub(rt_road_ctrs[k], c);
            if (rv3_dot(d, d) > 1100.0f * 1100.0f) continue;
            sum = rv3_add(sum, rt_road_ctrs[k]); n += 1.0f;
        }
        c = rv3_mul(sum, 1.0f / n);
        if (lb_meets(rv3_add(c, rv3(0, 120.0f, 0)), rv3(0, 1, 0), 5.0f, 5000.0f, &t, &hit) && (t + 120.0f) * 0.74f < up) up = (t + 120.0f) * 0.74f;
        if (up < 200.0f) continue;
        float apart = light_clamp(1.6f * up, 1000.0f, 2400.0f);
        RtVec3 at = rv3_add(c, rv3(0, up, 0));
        UINT i = lb_lights - lb_hung;
        for (; i < lb_lights; ++i) {
            RtVec3 d = rv3_sub(lb_light[i].at, at);
            if (rv3_dot(d, d) < apart * apart) break;
        }
        if (i < lb_lights) continue;
        LbLight *l = lb_light + lb_lights++;
        rt_zero(l, sizeof(*l));
        l->at = at; l->n = rv3(0, -1, 0); l->size = 0.75f * up + 120.0f; l->omni = 0.72f; l->hung = 1; l->weight = up;
        ++lb_hung;
    }
}
/* What a colour was painted for: as shown, and near to grey it is taken as grey, for only a
 * strong colour is a light's. */
static float lb_want(const float *paint, float *want) {
    float c[3], lum = 0;
    rt_tone_curve(paint[0], paint[1], paint[2], rt_ctx.prof, c);
    float top = lb_top(c), low = c[0] < c[1] ? c[0] : c[1];
    if (c[2] < low) low = c[2];
    float sat = top > 1e-4f ? (top - low) / top : 0, keep = lb_now->follow > 0 ? 1.0f : 0.35f + 0.65f * light_smoothstep(0.18f, 0.55f, sat), y = 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2];
    for (UINT q = 0; q < 3; ++q) {
        want[q] = lb_now->lift * lb_unfilm(light_pow(y + (c[q] - y) * keep, LB_GAMMA));
        lum += want[q] / 3.0f;
    }
    if (lum < lb_now->least && lb_now->follow > 0 && lum > 1e-5f) { /* the same, in its own colour */
        float k = lb_now->least / lum, own = light_smoothstep(0.002f, 0.02f, lb_top(paint));
        for (UINT q = 0; q < 3; ++q) want[q] += (want[q] * k * own + lb_now->least * 0.35f * (1.0f - own) - want[q]);
        lum = lb_now->least;
    }
    if (lum < LB_DARKEST && lb_now->follow <= 0) { /* no stretch of road is without any light */
        for (UINT q = 0; q < 3; ++q) want[q] += LB_DARKEST - lum;
        lum = LB_DARKEST;
    }
    return lum;
}
static void lb_balance(UINT n, UINT times, UINT begin) { /* `begin`: the first that has nothing yet */
    static float up[LB_LIGHTS][3], down[LB_LIGHTS][3];
    for (UINT it = 0; it < times; ++it) {
        for (UINT k = 0; k < lb_lights; ++k) for (UINT q = 0; q < 3; ++q) up[k][q] = down[k][q] = 0;
        for (UINT i = 0; i < n; ++i) {
            const LbGoal *g = lb_goal + i;
            if (!g->use) continue;
            for (UINT q = 0; q < 3; ++q) {
                float e = g->fixed[q] + g->got[q], b = g->want[q];
                for (UINT k = 0; k < g->own; ++k) e += g->g[k] * lb_light[g->id[k]].rgb[q] * lb_scale[g->id[k]];
                for (UINT k = LB_OWN_HERE; k < LB_OWN_HERE + g->hung; ++k) e += g->g[k] * lb_light[g->id[k]].rgb[q];
                for (UINT k = 0; k < g->own; ++k) { float w = g->weight * g->g[k] * lb_light[g->id[k]].rgb[q]; up[g->id[k]][0] += w * b; down[g->id[k]][0] += w * e; }
                for (UINT k = LB_OWN_HERE; k < LB_OWN_HERE + g->hung; ++k) { float w = g->weight * g->g[k]; up[g->id[k]][q] += w * b; down[g->id[k]][q] += w * e; }
            }
        }
        for (UINT k = 0; k < lb_first; ++k) if (down[k][0] > 1e-12f) lb_scale[k] = light_clamp(lb_scale[k] * light_clamp(up[k][0] / down[k][0], 0.7f, 1.3f), lb_least[k], lb_scale_most(k)); /* (a photograph has its fixtures light what they must alone) */
        for (UINT k = lb_first; k < lb_lights; ++k) for (UINT q = 0; q < 3; ++q) {
            LbLight *l = lb_light + k;
            if (k >= begin && it == 0) l->rgb[q] = down[k][q] > 1e-12f ? light_clamp(up[k][q] / down[k][q] - 0.8f, 0.02f, 4.0f) * 0.3f * l->size * l->size : 0; /* to begin with */
            else l->rgb[q] *= down[k][q] > 1e-12f ? light_clamp(up[k][q] / down[k][q], 0.25f, 4.0f) : 0;
        }
    }
}
/* Walls out of doors that are painted as lit, and that nothing of the road's lights, have
 * floodlights of their own before them. */
static void lb_floods(UINT n) {
    typedef struct Wall { RtVec3 at, n; float area; } Wall;
    static Wall wall[512];
    UINT walls = 0;
    lb_flood = lb_lights;
    for (UINT i = rt_ctx.face_count; i < n; ++i) {
        const LbGoal *g = lb_goal + i;
        float e[3], lack = 0;
        if (!g->use || g->lamps || g->area < 120000.0f || lb_by_day() || (!g->away && g->open < 0.10f)) continue;
        for (UINT q = 0; q < 3; ++q) {
            e[q] = g->fixed[q] + g->got[q];
            for (UINT k = 0; k < g->own; ++k) e[q] += g->g[k] * lb_light[g->id[k]].rgb[q] * lb_scale[g->id[k]];
            for (UINT k = LB_OWN_HERE; k < LB_OWN_HERE + g->hung; ++k) e[q] += g->g[k] * lb_light[g->id[k]].rgb[q];
            if (g->want[q] - e[q] > lack) lack = g->want[q] - e[q];
        }
        if (lack < 0.10f || lack < 0.45f * lb_top(g->want)) continue;
        UINT k = 0;
        for (; k < walls; ++k) {
            RtVec3 d = rv3_sub(wall[k].at, g->p);
            if (rv3_dot(d, d) < 2300.0f * 2300.0f && rv3_dot(rv3_norm(wall[k].n), g->n) > 0.55f) break;
        }
        if (k == walls) {
            if (walls == 512) continue;
            rt_zero(wall + k, sizeof(Wall));
            ++walls;
        }
        float w = g->area / (wall[k].area + g->area);
        wall[k].at = wall[k].area > 0 ? rv3_add(wall[k].at, rv3_mul(rv3_sub(g->p, wall[k].at), w)) : g->p;
        wall[k].n = rv3_add(wall[k].n, rv3_mul(g->n, g->area));
        wall[k].area += g->area;
    }
    for (UINT k = 0; k < walls && lb_lights < LB_LIGHTS; ++k) {
        RtVec3 d = rv3_norm(wall[k].n);
        float out = 1700.0f, t;
        int hit;
        if (wall[k].area < 300000.0f) continue;
        if (lb_meets(wall[k].at, d, 20.0f, 4000.0f, &t, &hit) && t * 0.6f < out) out = t * 0.6f;
        if (out < 250.0f) continue;
        LbLight *l = lb_light + lb_lights++;
        rt_zero(l, sizeof(*l));
        l->at = rv3_add(wall[k].at, rv3_mul(d, out)); l->n = rv3_mul(d, -1.0f); l->size = 0.75f * out + 500.0f; l->hung = 2; l->omni = 0.10f; l->weight = out;
    }
}
/* As strong as the road and what stands by it are painted to say, less what the rest gives. */
/* Of a cave's lamps, hung or drawn, those a lamp that is drawn leads to from one to the next
 * (`in`: they are indoors). A cave with none that is drawn has none. */
#define LB_CAVE_NEXT 5000.0f
static void lb_lamps_lit(const BYTE *in, BYTE *lit) {
    for (UINT k = 0; k < lb_lights; ++k) lit[k] = k < lb_first;
    for (BOOL more = TRUE; more;) {
        more = FALSE;
        for (UINT k = lb_first; k < lb_lights; ++k) for (UINT j = 0; j < lb_lights && !lit[k] && in[k]; ++j) {
            if (!lit[j] || (j >= lb_first && !in[j])) continue;
            RtVec3 d = rv3_sub(lb_light[j].at, lb_light[k].at);
            if (rv3_dot(d, d) < LB_CAVE_NEXT * LB_CAVE_NEXT) { lit[k] = 1; more = TRUE; }
        }
    }
}
/* Does the day come to there, from above or along the ground (a tunnel open at its side)? */
static BOOL lb_sees_day(RtVec3 at) {
    for (UINT r = 0; r < 32; ++r) {
        float y = r < 16 ? 0.15f + 0.80f * LB_U(r, 0.5f) : -0.05f + 0.35f * LB_U(r - 16u, 0.5f), s, c, out = light_sqrt(1.0f - y * y);
        rt_sincos(6.2831853f * LB_V(r & 15u, 0.5f), &s, &c);
        if (!lb_blocked(at, rv3(out * c, y, out * s), 10.0f, LB_FAR)) return TRUE;
    }
    return FALSE;
}
/* How far the fit may turn a drawn lamp up. In a photograph the fixtures light what they must
 * alone, and a coloured one (a statue's eyes) is the one a place was built to be lit by. */
static float lb_scale_most(UINT k) {
    if (lb_now->photo <= 0) return 1.5f;
    const float *c = lb_light[k].rgb;
    float top = lb_top(c) + 1e-6f, low = c[0] < c[1] ? c[0] : c[1];
    if (c[2] < low) low = c[2];
    return 4.0f + 60.0f * light_smoothstep(0.30f, 0.80f, 1.0f - low / top);
}
static void lb_fit(void) {
    UINT n = rt_ctx.face_count, most = n + lm_scene_faces;
    lb_first = lb_lights;
    lb_goal = (LbGoal *)rt_valloc(most * sizeof(LbGoal));
    lb_scale = (float *)rt_valloc(LB_LIGHTS * 2u * sizeof(float));
    lb_least = lb_scale + LB_LIGHTS;
    UINT *tri_of = (UINT *)rt_valloc(most * sizeof(UINT));
    if (lb_goal && lb_scale && tri_of) {
        for (UINT i = 0; i < most; ++i) tri_of[i] = 0xffffffffu;
        for (UINT i = 0; i < LB_LIGHTS; ++i) lb_scale[i] = 1.0f;
        for (UINT t = 0; t < rt_tri_count; ++t) {
            if (rt_tri_source[t].face < rt_ctx.face_count) tri_of[rt_tri_source[t].face] = t;
            else if (lb_tri_face[t] >= 0) tri_of[rt_ctx.face_count + (UINT)lb_tri_face[t]] = t;
        }
        for (UINT i = 0; i < n; ++i) {
            const BYTE *fp = rt_ctx.faces + i * 20;
            const WORD *v = (const WORD *)fp;
            LbGoal *g = lb_goal + i;
            float rgb[3];
            g->n = rv3_norm(rv3((float)*(const SHORT *)(fp + 8), -(float)*(const SHORT *)(fp + 10), (float)*(const SHORT *)(fp + 12)));
            g->p = rv3_add(rv3_mul(rv3_add(rv3_add(rt_tr_verts[v[0]], rt_tr_verts[v[1]]), rv3_add(rt_tr_verts[v[2]], rt_tr_verts[v[3]])), 0.25f), rv3_mul(g->n, 30.0f));
            for (UINT q = 0; q < 3; ++q) rgb[q] = (float)scene_track_orig_rgb[i * 3 + q] / 255.0f;
            g->road = fp[15] & 1;
            g->weight = (g->road ? 1.0f : 0.5f) / (0.10f + lb_want(rgb, g->want));
            g->tri = tri_of[i];
            g->use = !(fp[15] & 0x3a) && g->tri != 0xffffffffu;
        }
        for (UINT i = 0; i < lm_scene_faces; ++i) { /* what stands by it, where a lamp of the road's could light it */
            const LmFace *f = lm_faces + i;
            LbGoal *g = lb_goal + n;
            float rgb[3] = {0, 0, 0}, u = 0, v = 0;
            RtVec3 mid = f->corners == 4 ? rv3_mul(rv3_add(rv3_add(f->p[0], f->p[3]), rv3_add(f->p[1], f->p[2])), 0.25f)
                                         : rv3_mul(rv3_add(f->p[0], rv3_add(f->p[1], f->p[2])), 1.0f / 3.0f);
            RtVec3 d = rv3_sub(lb_road_near(mid), mid);
            float d2 = rv3_dot(d, d);
            if (f->rough < 60000.0f || d2 > 30000.0f * 30000.0f) continue;
            g->away = d2 > 5200.0f * 5200.0f;
            g->area = f->rough;
            for (UINT k = 0; k < f->corners; ++k) {
                const LitVertex *c = rt_scn_objs[f->object].verts + f->v[k];
                u += c->u / (float)f->corners; v += c->v / (float)f->corners;
                for (UINT q = 0; q < 3; ++q) rgb[q] += f->c[k][q] / (float)f->corners;
            }
            const MatRect *pic = lb_picture(f->slot, u, v);
            const LbSource *own = lb_source_of(pic);
            if (!pic || (own && own->how == 1)) continue;
            g->lamps = own != 0; /* its own light it */
            g->n = f->n;
            g->p = rv3_add(mid, rv3_mul(f->n, 30.0f));
            g->weight = 0.30f * light_clamp(f->rough / 400000.0f, 0.1f, 1.0f) / (0.10f + lb_want(rgb, g->want));
            g->tri = tri_of[rt_ctx.face_count + i];
            g->use = g->tri != 0xffffffffu;
            ++n;
        }
        /* By day the sky and the sun are as bright as makes the open road what it is painted. */
        work_run(lb_goal_fixed, 0, n, 8);
        if (lb_by_day()) {
            float want = 0, got = 0;
            for (UINT i = 0; i < n; ++i) {
                const LbGoal *g = lb_goal + i;
                if (!g->use || !g->road || g->open < 0.45f) continue;
                for (UINT q = 0; q < 3; ++q) { want += g->want[q]; got += g->fixed[q] * 1.22f; } /* and what comes back from round about */
            }
            float k = got > 0 ? light_clamp(want / got, 0.1f, 4.0f) : 1.0f;
            for (UINT q = 0; q < 3; ++q) { lb_sky[q] *= k; lb_horizon[q] *= k; lb_sun[q] *= k; }
            for (UINT i = 0; i < n; ++i) for (UINT q = 0; q < 3; ++q) lb_goal[i].fixed[q] *= k;
            wo_render_event("light_day", (DWORD)(k * 1000.0f));
        }
        lb_hang();
        if (lb_by_day() && lb_now->photo > 0) { lb_lights = lb_first; lb_hung = 0; } /* none hung: a photograph's light is the day's and the fixtures', and these are as strong as they must be without */
        lb_flood = lb_lights;
        work_run(lb_goal_lamps, 0, n, 8);
        /* Where the road is painted in one strong colour, that is the place's, and its white
         * lamps are weak; anywhere else they give what they are listed with. */
        for (UINT k = 0; k < lb_first; ++k) lb_least[k] = 1.0f;
        for (UINT i = 0; i < n; ++i) {
            const LbGoal *g = lb_goal + i;
            if (!g->use || !g->road) continue;
            float top = lb_top(g->want), low = g->want[0] < g->want[1] ? g->want[0] : g->want[1], sat;
            if (g->want[2] < low) low = g->want[2];
            sat = light_smoothstep(0.55f, 0.90f, top > 1e-4f ? 1.0f - low / top : 0);
            for (UINT k = 0; k < g->own; ++k) if (1.0f - 0.65f * sat < lb_least[g->id[k]]) lb_least[g->id[k]] = 1.0f - 0.65f * sat;
        }
        for (UINT round = 0; round < 4; ++round) {
            for (UINT i = 0; i < n; ++i) { /* the light that gets there by the way, with what they are now */
                LbGoal *g = lb_goal + i;
                if (!g->use) continue;
                for (UINT q = 0; q < 3; ++q) {
                    float sky = g->fixed[q] * g->open * 0.5f;
                    g->got[q] = round ? lb_tri_ind[g->tri][q] - (sky < lb_tri_ind[g->tri][q] ? sky : lb_tri_ind[g->tri][q]) : 0.15f * g->want[q];
                }
            }
            if (round == 2 && lb_now->flood > 0 && !(lb_by_day() && lb_now->photo > 0)) { lb_floods(n); work_run(lb_goal_lamps, 0, n, 8); lb_balance(n, 30, lb_flood); }
            lb_balance(n, round ? 12u : 30u, round == 0 ? lb_first : 0xffffffffu);
            if (round < 3) {
                float *keep = (float *)rt_valloc(LB_LIGHTS * 12u);
                for (UINT k = 0; keep && k < lb_first; ++k) for (UINT q = 0; q < 3; ++q) { keep[k * 3 + q] = lb_light[k].rgb[q]; lb_light[k].rgb[q] *= lb_scale[k]; }
                work_run(lb_tri_straight, 0, rt_tri_count, 16);
                lb_rounds(2);
                for (UINT k = 0; keep && k < lb_first; ++k) for (UINT q = 0; q < 3; ++q) lb_light[k].rgb[q] = keep[k * 3 + q];
                if (keep) VirtualFree(keep, 0, MEM_RELEASE);
            }
        }
        if (lb_now->photo > 0 && lb_first) { /* fixtures alike are alike: one strength for those of a colour and size, not each its own to make up for where it is */
            static BYTE kind[LB_LIGHTS];
            for (UINT k = 0; k < lb_first; ++k) {
                const LbLight *l = lb_light + k;
                float top = lb_top(l->rgb) + 1e-6f;
                UINT size = 0;
                for (float z = l->size; z > 60.0f && size < 7; z *= 0.5f) ++size;
                kind[k] = (BYTE)(((UINT)(l->rgb[0] / top * 3.99f) * 16u + (UINT)(l->rgb[1] / top * 3.99f) * 4u + (UINT)(l->rgb[2] / top * 3.99f)) * 8u + size); /* (wraps: only a key) */
            }
            static float mean[256], count[256];
            for (UINT i = 0; i < 256; ++i) mean[i] = count[i] = 0;
            for (UINT k = 0; k < lb_first; ++k) { mean[kind[k]] += lb_scale[k]; count[kind[k]] += 1.0f; }
            for (UINT k = 0; k < lb_first; ++k) lb_scale[k] = mean[kind[k]] / count[kind[k]];
            for (UINT k = 0; k < lb_first; ++k) lb_scale[k] *= 1.0f + LB_COLOURED * light_smoothstep(4.0f, 5.0f, lb_scale_most(k)); /* the place's own lights light it: they stand in for all that was hung there */
        }
        for (UINT k = 0; k < lb_first; ++k) for (UINT q = 0; q < 3; ++q) lb_light[k].rgb[q] *= lb_scale[k];
        /* Those that came to next to nothing go. */
        UINT to = lb_first;
        static BYTE rays[LB_LIGHTS], side[LB_LIGHTS], in[LB_LIGHTS], lit[LB_LIGHTS];
        if (lb_by_day()) for (UINT k = lb_first; k < lb_lights; ++k) {
            rays[k] = 0;
            for (UINT r = 0; r < 16; ++r) {
                float y = 0.15f + 0.80f * LB_U(r, 0.5f), s, c, side = light_sqrt(1.0f - y * y);
                rt_sincos(6.2831853f * LB_V(r, 0.5f), &s, &c);
                if (!lb_blocked(lb_light[k].at, rv3(side * c, y, side * s), 10.0f, LB_FAR)) ++rays[k];
            }
            side[k] = lb_now->photo > 0 && lb_sees_day(lb_light[k].at); /* (the floods, since) */
            in[k] = rays[k] + side[k] == 0;
        }
        if (lb_by_day() && lb_now->photo > 0) lb_lamps_lit(in, lit);
        for (UINT k = lb_first; k < lb_lights; ++k) {
            LbLight *l = lb_light + k;
            for (UINT q = 0; q < 3; ++q) l->rgb[q] *= k < lb_flood ? lb_now->hang : 0.75f * lb_now->flood;
            float least = 0.02f;
            if (lb_by_day()) { /* under the sky a lamp has the sun to show beside */
                UINT open = rays[k];
                if (open > 4) least = 0.45f * lb_top(lb_sun);
                if (lb_now->photo > 0) { /* none hung where the sun or the shade reaches, however it comes in; nor in a cave that has no lamp drawn */
                    float gone = 1.0f; /* none hung at all: the light is the fixtures' and the day's */
                    (void)lit;
                    for (UINT q = 0; q < 3; ++q) l->rgb[q] *= 1.0f - light_clamp(lb_now->photo, 0, 1) * gone;
                }
            }
            if (lb_top(l->rgb) / (l->size * l->size) < least) continue;
            if (to != k) copy((BYTE *)(lb_light + to), (const BYTE *)l, sizeof(*l));
            ++to;
        }
        lb_hung = to - lb_first;
        lb_lights = to;
    }
    if (tri_of) VirtualFree(tri_of, 0, MEM_RELEASE);
    if (lb_scale) VirtualFree(lb_scale, 0, MEM_RELEASE);
    if (lb_goal) VirtualFree(lb_goal, 0, MEM_RELEASE);
    lb_goal = 0; lb_scale = 0;
}
/* --- The patches --- */
static BOOL ground_normal(const LmFace *f, UINT x, UINT y, RtVec3 *n); /* ground.c */
static BOOL ground_texel(const LmFace *f, UINT x, UINT y, float *out);
static float ground_levelled(const LmFace *f, float a, float b);
static void ground_make(void);
static void ground_forget(void);
static void lb_texel_at(const LmFace *f, UINT x, UINT y, RtVec3 *p, RtVec3 *n, float *c) {
    float s = (float)x / (float)(f->w - 1u), t = (float)y / (float)(f->h - 1u);
    RtVec3 mid = f->corners == 4 ? rv3_mul(rv3_add(rv3_add(f->p[0], f->p[3]), rv3_add(f->p[1], f->p[2])), 0.25f)
                                 : rv3_mul(rv3_add(f->p[0], rv3_add(f->p[1], f->p[2])), 1.0f / 3.0f);
    if (f->object == 0xffff) {
        /* On the two halves the rays meet, and not between them: the road is bent. */
        RtVec3 at = s >= t ? rv3_add(f->p[0], rv3_add(rv3_mul(rv3_sub(f->p[1], f->p[0]), s), rv3_mul(rv3_sub(f->p[3], f->p[1]), t)))
                           : rv3_add(f->p[0], rv3_add(rv3_mul(rv3_sub(f->p[2], f->p[0]), t), rv3_mul(rv3_sub(f->p[3], f->p[2]), s)));
        RtVec3 in = s >= t ? rv3_mul(rv3_add(rv3_add(f->p[0], f->p[1]), f->p[3]), 1.0f / 3.0f) : rv3_mul(rv3_add(rv3_add(f->p[0], f->p[2]), f->p[3]), 1.0f / 3.0f);
        *n = rv3_norm(rv3_add(rv3_mul(rv3_add(rv3_mul(f->cn[0], 1.0f - s), rv3_mul(f->cn[1], s)), 1.0f - t), rv3_mul(rv3_add(rv3_mul(f->cn[2], 1.0f - s), rv3_mul(f->cn[3], s)), t)));
        *p = rv3_add(rv3_add(rv3_mul(at, 0.985f), rv3_mul(in, 0.015f)), rv3_mul(f->n, 12.0f));
        c[0] = c[1] = c[2] = 1;
        return;
    }
    lm_texel_at(f, x, y, p, n, c);
    ground_normal(f, x, y, n);
    *p = rv3_add(*p, rv3_mul(rv3_sub(mid, *p), 0.02f)); /* off the edges, and what stands at them */
    *p = rv3_add(*p, rv3_mul(f->n, 2.0f));
    if (f->round) { /* Of a round thing: from where that would be, over its flat faces, or a face that turns away from the sun a little would shade itself to its edges. Along an edge its two corners alone say how far, so both its faces are lit from the same place there. */
        RtVec3 off = rv3(0, 0, 0);
        float w[4];
        lm_weights(f, x, y, w);
        for (UINT k = 0; k < f->corners; ++k) {
            float below = rv3_dot(rv3_sub(*p, f->p[k]), f->cn[k]);
            if (below < 0) off = rv3_add(off, rv3_mul(f->cn[k], -below * w[k]));
        }
        float far_off = light_sqrt(rv3_dot(off, off));
        *p = rv3_add(*p, rv3_mul(off, far_off > 900.0f ? 900.0f / far_off : 1.0f));
    }
}
/* A texel's rays begin a little over it, and over a round thing further: in a corner, and under a
 * wall that leans, that is the wall's other side, in the sun. From the face itself they get no
 * further than half way to what stands before it. */
static RtVec3 lb_clear(RtVec3 from, RtVec3 to) {
    RtVec3 d = rv3_sub(to, from);
    float l = light_sqrt(rv3_dot(d, d)), t;
    int tri;
    if (l < 2.0f) return to;
    d = rv3_mul(d, 1.0f / l);
    return lb_meets(from, d, 0.25f, l + 4.0f, &t, &tri) ? rv3_add(from, rv3_mul(d, 0.5f * t)) : to;
}
static void lb_texel_from(const LmFace *f, UINT x, UINT y, RtVec3 *p, RtVec3 *n, float *c) {
    float w[4];
    RtVec3 at = rv3(0, 0, 0), mid = at;
    lb_texel_at(f, x, y, p, n, c);
    if (f->object == 0xffff) { *p = lb_clear(rv3_sub(*p, rv3_mul(f->n, 10.5f)), *p); return; }
    lm_weights(f, x, y, w);
    for (UINT k = 0; k < f->corners; ++k) { at = rv3_add(at, rv3_mul(f->p[k], w[k])); mid = rv3_add(mid, rv3_mul(f->p[k], 1.0f / (float)f->corners)); }
    *p = lb_clear(rv3_add(rv3_add(at, rv3_mul(rv3_sub(mid, at), 0.02f)), rv3_mul(f->n, 1.5f)), *p);
}
static void lb_face_here(const LmFace *f, LbHere *h, float least) {
    RtVec3 mid = f->corners == 4 ? rv3_mul(rv3_add(rv3_add(f->p[0], f->p[3]), rv3_add(f->p[1], f->p[2])), 0.25f)
                                 : rv3_mul(rv3_add(f->p[0], rv3_add(f->p[1], f->p[2])), 1.0f / 3.0f);
    float r = 0;
    for (UINT k = 0; k < f->corners; ++k) { RtVec3 d = rv3_sub(f->p[k], mid); float l = rv3_dot(d, d); if (l > r) r = l; }
    lb_here(mid, light_sqrt(r), least, h);
}
/* Where a texel's rays begin to turn: sixteen ways, evenly apart, over four by four texels, which
 * lm_ease brings together. The same for every face: what the rays are off by is off alike on both
 * sides of an edge then, and no edge of light is seen there. */
static void lb_jitter(UINT which, UINT x, UINT y, float *u, float *v) {
    static const BYTE order[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    UINT k = order[(x & 3u) + (y & 3u) * 4u];
    *u = ((float)k + 0.5f) / 16.0f; *v = lb_seq(k, 0.6180339887f, which ? 0.77f : 0.31f);
}
static void lb_face_straight(UINT i, void *arg) {
    (void)arg;
    const LmFace *f = lm_faces + i;
    LbHere h;
    lb_face_here(f, &h, 0.0012f);
    for (UINT y = 0; y < f->h; ++y) for (UINT x = 0; x < f->w; ++x) {
        RtVec3 p, n;
        float c[3], u, v;
        lb_texel_from(f, x, y, &p, &n, c);
        lb_jitter(0, x, y, &u, &v);
        lb_straight(p, lb_clear(p, lb_over(f, x, y, p, n)), n, f->round ? n : f->n, f->open < 0.30f && (f->object != 0xffff || lb_now->photo > 0), &h, lb_rays.lamp, lb_rays.sun, u, v, lb_dir + ((UINT)f->at + y * f->w + x) * 3u);
    }
    lm_ease(f, lb_dir + (UINT)f->at * 3u, 3, 0, 3, 1, 1);
}
/* A cave that has no lamps (`photo`): daylight from its mouths is all there is. 0 under the sky,
 * and where lamps are drawn. At its corners: what meets there has the same. */
static BYTE lb_vert_open[65536]; /* the road's corners: how open what meets at them is */
static void lb_road_corners(void) { /* told a few faces on: a piece of road is as open as the next, but for a little */
    static const BYTE round[4] = {0, 1, 3, 2};
    float *sum = (float *)rt_valloc(65536u * 2u * sizeof(float)), *now = (float *)rt_valloc(65536u * sizeof(float));
    for (UINT pass = 0; sum && now && pass < 4; ++pass) {
        for (UINT i = 0; i < 65536u * 2u; ++i) sum[i] = 0;
        for (UINT i = lm_scene_faces; i < lm_face_count; ++i) {
            const WORD *v = (const WORD *)(rt_ctx.faces + (UINT)lm_faces[i].v[0] * 20);
            float here = pass ? 0.25f * (now[v[0]] + now[v[1]] + now[v[2]] + now[v[3]]) : lm_faces[i].open;
            for (UINT k = 0; k < 4; ++k) { sum[(UINT)v[round[k]] * 2u] += here; sum[(UINT)v[round[k]] * 2u + 1u] += 1.0f; }
        }
        for (UINT i = 0; i < 65536u; ++i) now[i] = sum[i * 2 + 1] > 0 ? sum[i * 2] / sum[i * 2 + 1] : 0;
    }
    for (UINT i = 0; i < 65536u; ++i) lb_vert_open[i] = now ? (BYTE)(now[i] * 255.0f + 0.5f) : 0;
    if (sum) VirtualFree(sum, 0, MEM_RELEASE);
    if (now) VirtualFree(now, 0, MEM_RELEASE);
}
static void lb_open_at(const LmFace *f, const float *w, float *open) { /* how open to the sky a place of it is */
    static const BYTE round[4] = {0, 1, 3, 2};
    *open = 0;
    if (f->object != 0xffff) { for (UINT k = 0; k < f->corners; ++k) *open += f->opens[k] * w[k]; }
    else if (lb_now->photo <= 0) *open = f->open;
    else for (UINT k = 0; k < 4; ++k) *open += w[k] * (float)lb_vert_open[((const WORD *)(rt_ctx.faces + (UINT)f->v[0] * 20))[round[k]]] / 255.0f;
}
static float lb_cave_far(RtVec3 p) { /* from any lamp (those that nobody drew a lamp by are gone) */
    float near2 = 1e12f;
    for (UINT j = 0; j < lb_lights; ++j) { RtVec3 d = rv3_sub(lb_light[j].at, p); float d2 = rv3_dot(d, d); if (d2 < near2) near2 = d2; }
    return light_smoothstep(6000.0f, 9000.0f, light_sqrt(near2));
}
static float lb_drawn_far(RtVec3 p) { /* from any lamp somebody drew, not one hung over the road */
    float near2 = 1e12f;
    for (UINT j = 0; j < lb_lights; ++j) { if (lb_light[j].hung) continue; RtVec3 d = rv3_sub(lb_light[j].at, p); float d2 = rv3_dot(d, d); if (d2 < near2) near2 = d2; }
    return light_smoothstep(6000.0f, 9000.0f, light_sqrt(near2));
}
static float lb_cave(const LmFace *f, float *at) { /* the most at any; `at` each */
    static const BYTE round[4] = {0, 1, 3, 2};
    float most = 0;
    for (UINT k = 0; k < 4; ++k) at[k] = 0;
    if (lb_now->photo <= 0) return 0;
    for (UINT k = 0; k < f->corners; ++k) {
        float open = f->object != 0xffff ? f->opens[k] : (float)lb_vert_open[((const WORD *)(rt_ctx.faces + (UINT)f->v[0] * 20))[round[k]]] / 255.0f;
        at[k] = light_clamp(lb_now->photo, 0, 1) * (1.0f - light_smoothstep(0.02f, 0.30f, open));
        if (at[k] > 0) at[k] *= lb_cave_far(f->p[k]);
        if (at[k] > most) most = at[k];
    }
    return most;
}
#define LB_CAVE_RAYS 6u    /* what little light there is comes from little: so many times the rays */
#define LB_CAVE_EYE 0.68f  /* and whoever is in there sees the dark lighter than it is */
static void lb_face_gather(UINT i, void *arg) {
    (void)arg;
    const LmFace *f = lm_faces + i;
    float *out = lm_lit + (UINT)f->at * 3u;
    float caves[4];
    UINT rays = lb_rays.hemi * (lb_cave(f, caves) > 0.01f ? LB_CAVE_RAYS : 1u);
    for (UINT y = 0; y < f->h; ++y) for (UINT x = 0; x < f->w; ++x) {
        RtVec3 p, n;
        float c[3], u, v;
        lb_texel_from(f, x, y, &p, &n, c);
        lb_jitter(1, x, y, &u, &v);
        lb_gather(p, n, f->n, rays, u, v, TRUE, out + (y * f->w + x) * 3u);
    }
    lm_ease(f, out, 3, 0, 3, 1, 1);
    const float *d = lb_dir + (UINT)f->at * 3u;
    for (UINT k = 0; k < (UINT)f->w * f->h * 3u; ++k) out[k] += d[k];
}
static float lb_root(float x, float p) { return x <= 1.0f ? light_pow(x, p) : 1.0f / light_pow(1.0f / x, p); } /* (light_pow goes to 1) */
/* Light as it is shown: it bends towards white, its hue kept. */
static void lb_film(const float *e, float *c) {
    float top = e[0] > e[1] ? e[0] : e[1], k;
    if (e[2] > top) top = e[2];
    if (top <= 1e-6f) { c[0] = c[1] = c[2] = 0; return; }
    k = LB_WHITE / (top + LB_WHITE);
    for (UINT q = 0; q < 3; ++q) c[q] = lb_root(e[q] * k, 1.0f / LB_GAMMA);
}
/* What is drawn in its corners' colours alone: that is on a list no page goes with. A board's
 * bars (wo_billboards.c) are a texel of its picture over all of a face, and lit as the rest
 * of the picture is. */
static BOOL lb_is_plain(const LmFace *f) {
    if (f->object == 0xffff) return FALSE;
    const LitVertex *v = rt_scn_objs[f->object].verts;
    float u = 0, w = 0;
    for (UINT k = 0; k < f->corners; ++k) {
        u += v[f->v[k]].u / (float)f->corners; w += v[f->v[k]].v / (float)f->corners;
    }
    return f->slot >= SHIP_SLOTS || !lb_page[f->slot] || !lb_picture(f->slot, u, w);
}
/* The lamps in a face's picture are their own light, whatever falls on them: how much of a
 * texel is one. A patch is coarser than a picture, so a lamp has a halo on its wall. */
static const LbSource *lb_face_source(const LmFace *f, UINT *slot, float (*uv)[2]) {
    if (f->object == 0xffff) {
        const BYTE *fp = rt_ctx.faces + (UINT)f->v[0] * 20;
        float round[4][2];
        if (!lb_tile(fp, slot, round)) return 0;
        for (UINT k = 0; k < 4; ++k) { static const BYTE at[4] = {0, 1, 3, 2}; uv[k][0] = round[at[k]][0]; uv[k][1] = round[at[k]][1]; }
        for (UINT k = 0; k < lb_sources; ++k) if (lb_source[k].sheet == lb_sheet && lb_source[k].how != 2 && lb_source[k].kind == 'R' && lb_source[k].number == fp[14]) return lb_source + k;
        return 0;
    }
    const LitVertex *v = rt_scn_objs[f->object].verts;
    float u = 0, w = 0;
    *slot = f->slot;
    for (UINT k = 0; k < f->corners; ++k) {
        uv[k][0] = v[f->v[k]].u; uv[k][1] = v[f->v[k]].v;
        u += uv[k][0] / (float)f->corners; w += uv[k][1] / (float)f->corners;
    }
    return lb_source_of(lb_picture(f->slot, u, w));
}
static float lb_lamp_share(const LmFace *f, const LbSource *s, UINT slot, const float (*uv)[2], UINT x, UINT y) {
    UINT on = 0, all = 0;
    if (s->how == 1) return 1.0f;
    if (s->how == 4) return 0;
    for (UINT k = 0; k < 16; ++k) {
        float a = light_clamp(((float)x + ((float)(k & 3) - 1.5f) * 0.25f) / (float)(f->w - 1u), 0, 1), b = light_clamp(((float)y + ((float)(k >> 2) - 1.5f) * 0.25f) / (float)(f->h - 1u), 0, 1), w[4] = {0, 0, 0, 0}, u = 0, v = 0;
        if (f->corners == 4 && a + b > 1.0f) { w[1] = 1.0f - b; w[2] = 1.0f - a; w[3] = a + b - 1.0f; }
        else {
            if (a + b > 1.0f) { float over = 0.5f * (a + b - 1.0f); a -= over; b -= over; }
            w[0] = 1.0f - a - b; w[1] = a; w[2] = b;
        }
        for (UINT c = 0; c < f->corners; ++c) { u += uv[c][0] * w[c]; v += uv[c][1] * w[c]; }
        const BYTE *c;
        if (!lb_texel(slot, u, v, &c)) return 0;
        BYTE top = c[0] > c[1] ? c[0] : c[1];
        if (c[2] > top) top = c[2];
        ++all;
        if (c[3] && top >= s->lo) ++on;
    }
    return (float)on / (float)all;
}
/* A stretch painted in one strong colour keeps to it: what little comes in from elsewhere
 * would show as much, for a screen's dark tones are many. */
static void lb_place_colour(const LmFace *f, float s, float t, float *e) {
    BYTE rgb[3];
    float paint[3], want[3], top, low, keep, lum = 0, own = 0;
    if (!rt_paint) return;
    rt_paint_at(f->v[0], s, t, rgb);
    for (UINT q = 0; q < 3; ++q) paint[q] = (float)rgb[q] / 255.0f;
    lb_want(paint, want);
    top = lb_top(want); low = want[0] < want[1] ? want[0] : want[1];
    if (want[2] < low) low = want[2];
    if (top < 0.004f) return;
    keep = 0.65f * light_smoothstep(0.60f, 0.92f, 1.0f - low / top);
    if (keep <= 0) return;
    lum = 0.30f * e[0] + 0.45f * e[1] + 0.25f * e[2]; own = 0.30f * want[0] + 0.45f * want[1] + 0.25f * want[2];
    for (UINT q = 0; q < 3; ++q) e[q] += (want[q] / own * lum - e[q]) * keep;
}
/* The artists drew some pictures next to black and painted what wears them bright to make
 * up for it; lit like the rest it would be black beside a bright road, for no reason to be
 * seen. So a picture is shown the brighter, the darker it is. */
static float lb_picture_gain(UINT slot, float u, float v) {
    const MatRect *r = lb_picture(slot, u, v);
    if (!r || !lb_page[slot] || lb_source_of(r)) return 1.0f;
    float *keep = lb_gain + (r - mat_rect);
    if (*keep > 0) return *keep;
    float sum = 0, n = 0;
    for (UINT y = r->y; y < (UINT)r->y + r->h && y < 256; y += 2) for (UINT x = r->x; x < (UINT)r->x + r->w && x < 256; x += 2) {
        const BYTE *c = lb_page[slot] + (y * 256u + x) * 4u;
        if (!c[3]) continue;
        sum += 0.299f * lb_linear[c[2]] + 0.587f * lb_linear[c[1]] + 0.114f * lb_linear[c[0]]; n += 1.0f;
    }
    sum = n > 0 ? sum / n : 1.0f;
    return *keep = sum >= 0.13f ? 1.0f : light_clamp(1.0f / light_pow((sum < 0.002f ? 0.002f : sum) / 0.13f, 0.38f), 1.0f, 1.95f);
}
/* How bright a picture is of itself (as shown, 0..1): what the sun may make of it is less, the
 * brighter it is. */
static float lb_bright[MAT_RECTS]; /* 0, not known yet */
static float lb_picture_bright(const MatRect *r, UINT slot) {
    if (!r || slot >= SHIP_SLOTS || !lb_page[slot]) return 0.4f;
    float *keep = lb_bright + (r - mat_rect);
    if (*keep > 0) return *keep;
    UINT n = 0, all = 0, hist[16];
    for (UINT i = 0; i < 16; ++i) hist[i] = 0;
    for (UINT y = r->y; y < (UINT)r->y + r->h && y < 256; y += 2) for (UINT x = r->x; x < (UINT)r->x + r->w && x < 256; x += 2) {
        const BYTE *c = lb_page[slot] + (y * 256u + x) * 4u;
        if (!c[3]) continue;
        BYTE top = c[0] > c[1] ? c[0] : c[1];
        if (c[2] > top) top = c[2];
        ++hist[top >> 4]; ++all;
    }
    for (UINT i = 16; i-- > 0;) { n += hist[i]; if (n * 10u >= all) { *keep = ((float)i + 0.8f) / 16.0f; break; } } /* its brightest tenth */
    if (*keep <= 0) *keep = 0.4f;
    return *keep;
}
/* --- As it was painted --- What the artists laid over a level is its colours, and where it
 * is bright and where dark; they had a corner to say it with, and it came out dark and
 * muddled. Where that is followed a place has the colour it was painted. How bright it is
 * lies between what they painted (with the shadows, the corners' dark and the light about a
 * lamp as traced: of that only counts how it differs from itself, smoothed as far) and what
 * the light there is comes to. */
static float *lb_about, *lb_about_shared;
static void lb_patch_weights(const LmFace *f, float a, float b, float *w) { /* of its corners */
    w[0] = w[1] = w[2] = w[3] = 0;
    if (f->object == 0xffff) { w[0] = (1 - a) * (1 - b); w[1] = a * (1 - b); w[2] = (1 - a) * b; w[3] = a * b; return; }
    if (f->corners == 4 && a + b > 1.0f) { w[1] = 1.0f - b; w[2] = 1.0f - a; w[3] = a + b - 1.0f; return; }
    if (a + b > 1.0f) { float over = 0.5f * (a + b - 1.0f); a -= over; b -= over; }
    w[0] = 1.0f - a - b; w[1] = a; w[2] = b;
}
static float lb_lum(const float *e) { return 0.30f * e[0] + 0.45f * e[1] + 0.25f * e[2]; }
static void lb_corner_own(UINT i, void *arg) {
    (void)arg;
    const LmFace *f = lm_faces + i;
    const float *e = lm_lit + (UINT)f->at * 3u;
    float sum[4] = {0, 0, 0, 0}, all[4] = {1e-6f, 1e-6f, 1e-6f, 1e-6f}, w[4];
    for (UINT y = 0; y < f->h; ++y) for (UINT x = 0; x < f->w; ++x, e += 3) {
        float l = lb_lum(e);
        lb_patch_weights(f, (float)x / (float)(f->w - 1u), (float)y / (float)(f->h - 1u), w);
        for (UINT k = 0; k < 4; ++k) { sum[k] += w[k] * l; all[k] += w[k]; }
    }
    for (UINT k = 0; k < 4; ++k) lb_about[i * 4 + k] = sum[k] / all[k];
}
static void lb_corner_share(UINT i, void *arg) {
    (void)arg;
    const LmFace *f = lm_faces + i;
    for (UINT k = 0; k < f->corners; ++k) {
        float sum = 0, n = 0;
        for (int j = lm_head[lm_spot[i * 4u + k]]; j >= 0; j = lm_next[j]) {
            const LmFace *g = lm_faces + j / 4;
            if (!lm_same_place(g->p[j % 4], f->p[k]) || rv3_dot(g->n, f->n) < 0.45f) continue;
            sum += lb_about[j]; n += 1.0f;
        }
        lb_about_shared[i * 4 + k] = n > 0 ? sum / n : lb_about[i * 4 + k];
    }
}
static BOOL lb_corners_ready(void) {
    lb_about = (float *)rt_valloc(lm_face_count * 8u * sizeof(float));
    if (!lb_about) return FALSE;
    lb_about_shared = lb_about + lm_face_count * 4u;
    work_run(lb_corner_own, 0, lm_face_count, 8);
    if (!lm_meet()) return FALSE;
    work_run(lb_corner_share, 0, lm_face_count, 8);
    VirtualFree(lm_head, 0, MEM_RELEASE);
    return TRUE;
}
/* What a place is painted as, and what that is shown as. */
static void lb_painted(const LmFace *f, const float *w, float a, float b, float *paint, float *c) {
    if (f->object == 0xffff) {
        BYTE rgb[3] = {0, 0, 0};
        if (rt_paint) rt_paint_at(f->v[0], a, b, rgb);
        for (UINT q = 0; q < 3; ++q) paint[q] = (float)rgb[q] / 255.0f;
    } else for (UINT q = 0; q < 3; ++q) paint[q] = f->c[0][q] * w[0] + f->c[1][q] * w[1] + f->c[2][q] * w[2] + (f->corners == 4 ? f->c[3][q] * w[3] : 0);
    rt_tone_curve(paint[0], paint[1], paint[2], rt_ctx.prof, c);
}
static float lb_lift_shown; /* the track's lift, as shown */
static BOOL lb_any_keeps;
/* The painted light at its strength: what is dark comes up the most, what is black stays. */
static void lb_stronger(float *c) {
    float top = lb_top(c), m = 1.0f - light_clamp(top, 0, 1), k = lb_lift_shown * (1.0f + lb_now->raise * m * m);
    for (UINT q = 0; q < 3; ++q) c[q] *= k;
}
/* Deeper shade: the dark darker, and what is bright the brighter. */
static void lb_deeper(float *c) {
    float top = lb_top(c), k = top > 1e-4f ? lb_root(top / 0.95f, lb_now->deep - 1.0f) : 1.0f;
    k = light_clamp(k, 0.40f, 1.35f);
    for (UINT q = 0; q < 3; ++q) c[q] *= k;
}
static void lb_painted_as(const float *as, float *c) { /* a corner's, the same way */
    float vt = lb_top(as), ct = lb_top(c), bright = ct + (vt - ct) * lb_now->paint, own = lb_now->follow * light_smoothstep(0.015f, 0.10f, vt);
    for (UINT q = 0; q < 3; ++q) {
        float h = ct > 1e-4f ? c[q] / ct : 1.0f;
        if (vt > 1e-4f) h += (as[q] / vt - h) * own;
        h += (1.0f - h) * lb_now->pale;
        c[q] = h * bright;
    }
}
/* --- Form --- Of the light traced above only that counts, in a track that keeps to its paint,
 * which a place has and its neighbours have not: what lights one side of a tower and leaves
 * the other dark is in neither, and towers stood there as flat as they were painted. So there
 * is the light that shapes: the moon or the sun with its shadows, the open sky, the dark of
 * corners, the colours that what stands around sends over, and at night the lamps the road is
 * painted as lying under (scene_lightmap.c traces all of that, and did so before there was
 * this). It moves light about and adds none: over the track, under the sky and inside, what
 * it does comes to nothing. */
/* A patch of the light that is kept (below): its corners, and where it is. */
typedef struct LbPatch { int p[3]; SHORT d[3][3]; WORD x, y; BYTE w, h, corners, road; } LbPatch;
static const LbPatch *lb_patch_of(const LmFace *f, BYTE *turn);
static UINT lb_kept_wide, lb_kept_high;
static UINT lb_formed; /* 1: traced, in lm_work; 2: kept */
static BOOL lb_form_anew; /* to be traced, and kept */
static BYTE *lb_form_kept; /* as large as what is kept of the light, and laid out as that: how much, and the light's red and blue */
static float lb_form_mean[4]; /* the logarithm of it, under the sky and inside; and the road's */
static float lb_form_at(const LmFace *f, UINT x, UINT y, float *hue, float *inside) { /* against the same place in even light */
    const float *got = lm_work + ((UINT)f->at + y * f->w + x) * 8u;
    RtVec3 p, n;
    float c[3], own[3], s[3], open = lm_texel_at(f, x, y, &p, &n, c), base;
    rt_tone_curve(c[0], c[1], c[2], lm_profile, own);
    float key = open * lm_sun * got[4], fill = (open * lm_sky + (1.0f - open) * LM_INDOORS) * lm_ambient * got[3];
    for (UINT q = 0; q < 3; ++q) {
        float light = key * lm_sun_rgb[q] + got[5 + q] * lm_lamps + fill * (lm_sky_rgb[q] * open + 1.0f - open), o = own[q] * own[q] + 0.010f;
        own[q] = o;
        s[q] = o * light + got[q] * lm_bounce;
    }
    base = lb_lum(own);
    *inside = 1.0f - open;
    for (UINT q = 0; q < 3; ++q) hue[q] = s[q] / own[q]; /* of the light, not of what it falls on */
    float all = lb_lum(hue);
    for (UINT q = 0; q < 3; ++q) hue[q] = all > 1e-6f ? light_clamp(hue[q] / all, 0.35f, 1.9f) : 1.0f;
    return lb_lum(s) / base + 0.004f;
}
typedef struct LbFormSum { float log[2], weight[2]; } LbFormSum;
static float lb_ln(float x) { /* near enough, for means */
    union { float f; UINT u; } v;
    v.f = x > 1e-6f ? x : 1e-6f;
    float e = (float)(int)((v.u >> 23) & 255u) - 127.0f;
    v.u = (v.u & 0x7fffffu) | 0x3f800000u;
    return 0.6931472f * (e + (-2.15362f + v.f * (3.04788f + v.f * (-1.05187f + v.f * 0.158248f))));
}
static void lb_form_face(UINT i, void *arg) {
    LbFormSum *all = (LbFormSum *)arg + i;
    const LmFace *f = lm_faces + i;
    RtVec3 e1 = rv3_sub(f->p[1], f->p[0]), e2 = rv3_sub(f->p[2], f->p[0]);
    float area = light_sqrt(rv3_dot(rv3_cross(e1, e2), rv3_cross(e1, e2))) * (f->corners == 4 ? 1.0f : 0.5f), each = area * 1e-4f / (float)((UINT)f->w * f->h);
    all->log[0] = all->log[1] = all->weight[0] = all->weight[1] = 0;
    for (UINT y = 0; y < f->h; ++y) for (UINT x = 0; x < f->w; ++x) {
        float hue[3], inside, k = lb_ln(lb_form_at(f, x, y, hue, &inside));
        all->log[0] += k * each * (1.0f - inside); all->weight[0] += each * (1.0f - inside);
        all->log[1] += k * each * inside; all->weight[1] += each * inside;
    }
}
/* The road's patches have what they need for it only here. */
static void lb_road_open(UINT i, void *arg) { /* under the sky, or inside? */
    (void)arg;
    LmFace *f = lm_faces + lm_scene_faces + i;
    RtVec3 mid = rv3_add(rv3_mul(rv3_add(rv3_add(f->p[0], f->p[3]), rv3_add(f->p[1], f->p[2])), 0.25f), rv3_mul(f->n, 120.0f));
    UINT seen = 0;
    for (UINT k = 0; k < 16; ++k) {
        float y = 0.30f + 0.65f * rt_halton(k % RT_HALTON, 2), s, c, r = light_sqrt(1.0f - y * y);
        rt_sincos(6.2831853f * rt_halton(k % RT_HALTON, 3), &s, &c);
        if (!rt_bvh_occluded(mid, rv3(r * c, y, r * s), 60.0f, 40000.0f)) ++seen;
    }
    f->open = light_smoothstep(0.06f, 0.45f, (float)seen / 16.0f);
}
static void lb_form_road(UINT i, void *arg) {
    LmFace *f = lm_faces + lm_scene_faces + i;
    lb_road_open(i, arg);
    for (UINT k = 0; k < 4; ++k) {
        BYTE rgb[3] = {128, 128, 128};
        if (rt_paint) rt_paint_at(f->v[0], (float)(k & 1), (float)(k >> 1), rgb);
        for (UINT q = 0; q < 3; ++q) f->c[k][q] = (float)rgb[q] / 255.0f;
    }
}
/* Its corners, shared by the faces that meet there: there is no seam down the road. */
static void lb_form_corners(void) {
    typedef struct Corner { RtVec3 n; float open, all; } Corner;
    static const BYTE round[4] = {0, 1, 3, 2};
    Corner *at = (Corner *)rt_valloc(65536u * sizeof(Corner));
    for (UINT pass = 0; at && pass < 2; ++pass) for (UINT i = lm_scene_faces; i < lm_face_count; ++i) {
        LmFace *f = lm_faces + i;
        const WORD *v = (const WORD *)(rt_ctx.faces + (UINT)f->v[0] * 20);
        for (UINT k = 0; k < 4; ++k) {
            Corner *c = at + v[round[k]];
            if (!pass) { c->n = rv3_add(c->n, f->n); c->open += f->open; c->all += 1.0f; }
            else { f->cn[k] = rv3_dot(c->n, f->n) > 0.5f * c->all ? rv3_norm(c->n) : f->n; f->opens[k] = c->open / c->all; }
        }
    }
    if (at) VirtualFree(at, 0, MEM_RELEASE);
    else for (UINT i = lm_scene_faces; i < lm_face_count; ++i) for (UINT k = 0; k < 4; ++k) { lm_faces[i].cn[k] = lm_faces[i].n; lm_faces[i].opens[k] = lm_faces[i].open; }
}
static BOOL lb_form_make(const SceneTrackProfile *p) { /* (the road's corners are known) */
    BOOL night = p->rt_mode == SCENE_RT_NIGHT_LOCAL;
    static const float moon[3] = {0.94f, 1.00f, 1.10f}, dusk[3] = {0.92f, 0.98f, 1.12f}, day[3] = {1.05f, 1.00f, 0.92f};
    if (lb_now->form <= 0 || !rt_road_count || !lm_scene_faces) return FALSE;
    lm_work = (float *)rt_valloc(lm_texels * 8u * sizeof(float));
    LbFormSum *sums = (LbFormSum *)rt_valloc(lm_face_count * sizeof(LbFormSum));
    if (!lm_work || !sums) { if (sums) VirtualFree(sums, 0, MEM_RELEASE); return FALSE; }
    lm_ambient = night ? 0.22f : 0.34f;
    lm_day = 0;
    lm_lamps = 3.20f * lb_now->hung;
    lm_sky = 1.0f;
    lm_sun = (night ? 2.50f : 1.95f) * lb_now->key;
    lm_bounce = (night ? 3.40f : 1.4f) * p->rt_gi_bounce;
    for (UINT q = 0; q < 3; ++q) { lm_sun_rgb[q] = night ? moon[q] : day[q]; lm_sky_rgb[q] = dusk[q]; }
    for (UINT r = 0; r < LM_RAYS; ++r) {
        float u = ((float)r + 0.5f) / (float)LM_RAYS, s, c, rad = light_sqrt(u);
        rt_sincos(2.3999632f * (float)r, &s, &c);
        lm_halton[r] = rv3(rad * c, light_sqrt(1.0f - u), rad * s);
    }
    for (UINT t = 0; t < rt_tri_count; ++t) { /* pages are read once, by one */
        float rgb[3];
        if (rt_tri_source[t].face == 0xffffffffu) ship_page_colour(rt_tri_source[t].slot, 0, 0, rgb);
    }
    work_run(lm_send, 0, rt_tri_count, 64);
    lm_hang_lamps(night);
    work_run(lm_trace_face, 0, lm_face_count, 2);
    work_run(lm_fill_face, 0, lm_face_count, 8);
    work_run(lb_form_face, sums, lm_face_count, 16);
    float log[4] = {0, 0, 0, 0}, weight[4] = {1e-6f, 1e-6f, 1e-6f, 1e-6f};
    for (UINT i = 0; i < lm_face_count; ++i) for (UINT k = 0; k < 2; ++k) { log[i < lm_scene_faces ? k : k + 2] += sums[i].log[k]; weight[i < lm_scene_faces ? k : k + 2] += sums[i].weight[k]; }
    for (UINT k = 0; k < 4; ++k) lb_form_mean[k] = log[k] / weight[k];
    VirtualFree(sums, 0, MEM_RELEASE);
    return TRUE;
}
static float lb_exp(float x) { /* (e^x, near enough) */
    float y = 1.0f + x * (1.0f / 512.0f);
    if (y < 0) return 0;
    for (UINT k = 0; k < 9; ++k) y *= y;
    return y;
}
/* What is kept of it, at a texel: against its mean, and of what colour the light is. */
typedef struct LbFormPatch { const LbPatch *k; BYTE turn[4]; } LbFormPatch;
static float lb_form_read(const LmFace *f, const LbFormPatch *of, UINT x, UINT y, float *hue, float *inside) {
    const LbPatch *k = of->k;
    float a = (float)x / (float)(f->w - 1u), b = (float)y / (float)(f->h - 1u), w[4] = {0, 0, 0, 0}, s = 0, t = 0, got[3], open = 0;
    if (f->corners == 4 && a + b > 1.0f) { w[1] = 1.0f - b; w[2] = 1.0f - a; w[3] = a + b - 1.0f; }
    else {
        if (a + b > 1.0f) { float over = 0.5f * (a + b - 1.0f); a -= over; b -= over; }
        w[0] = 1.0f - a - b; w[1] = a; w[2] = b;
    }
    for (UINT c = 0; c < f->corners; ++c) { s += w[c] * (float)(of->turn[c] & 1); t += w[c] * (float)(of->turn[c] >> 1); open += w[c] * f->opens[c]; }
    s = light_clamp(s, 0, 1) * (float)(k->w - 1u); t = light_clamp(t, 0, 1) * (float)(k->h - 1u);
    UINT ix = (UINT)s, iy = (UINT)t;
    if (ix > k->w - 2u) ix = k->w - 2u;
    if (iy > k->h - 2u) iy = k->h - 2u;
    s -= (float)ix; t -= (float)iy;
    const BYTE *p = lb_form_kept + ((k->y + iy) * lb_kept_wide + k->x + ix) * 4u, *q = p + lb_kept_wide * 4u;
    for (UINT c = 0; c < 3; ++c) got[c] = ((float)p[c] * (1 - s) + (float)p[4 + c] * s) * (1 - t) + ((float)q[c] * (1 - s) + (float)q[4 + c] * s) * t;
    hue[0] = got[1] * (1.0f / 128.0f); hue[2] = got[0] * (1.0f / 128.0f);
    hue[1] = light_clamp((1.0f - 0.30f * hue[0] - 0.25f * hue[2]) * (1.0f / 0.45f), 0.35f, 1.9f);
    *inside = 1.0f - open;
    return (got[2] - 128.0f) * (1.0f / 40.0f);
}
/* What a texel is shown as, shaped. `much`: less of it, where a lamp's own light is. */
static void lb_shape(const LmFace *f, const LbFormPatch *of, UINT x, UINT y, float much, float *c) {
    BOOL road = f->object == 0xffff;
    float hue[3], inside, k;
    if (lb_formed == 2) k = lb_form_read(f, of, x, y, hue, &inside);
    else {
        const float *mean = lb_form_mean + (road ? 2 : 0);
        k = lb_ln(lb_form_at(f, x, y, hue, &inside)); /* (first: it says how far inside) */
        k -= mean[0] + (mean[1] - mean[0]) * inside;
    }
    /* As it is shown: the root of it. What is lit stays about as it was, and the shade is taken
     * from it: brightened by as much as that is darkened, a pale wall would be white. */
    much *= 1.0f + (lb_now->indoors - 1.0f) * inside;
    k = lb_exp(light_clamp(0.5f * k * lb_now->form * (1.0f + lb_now->within * inside) - (road ? 0 : lb_now->dim), -1.8f, 0.6f) * much);
    if (k > 1.0f) k = 1.0f + (k - 1.0f) / (1.0f + 6.0f * (k - 1.0f));
    float tint = light_clamp(lb_now->tint * much * (road ? 0.1f : 1.0f), 0, 1);
    for (UINT q = 0; q < 3; ++q) c[q] *= k * (1.0f + (hue[q] - 1.0f) * tint);
}
/* Out of doors, by a track's sun: the shade deeper, what the sun is on the brighter, as far as its
 * picture can be; a board is there to be read, and is lit for it. */
static void lb_outdoors(float *c, float open, float most, UINT board, float art) { /* board: 2, one of rusted plate; art: how much of its light is a lamp's */
    float top = lb_top(c), k, to, lit, edge, cold;
    if (top <= 1e-4f) return;
    /* Under cover the light is what came in from the sky and off shaded rock and snow: as cold as
     * the shade outside, however little sky is seen from there. */
    cold = 1.0f - light_clamp(art, 0, 1); /* the daylight's part of what is here: only it is of the sky's colour */
    if (open <= 0) {
        for (UINT q = 0; q < 3; ++q) if (lb_now->shade[q] > 0) c[q] *= 1.0f + (lb_now->shade[q] - 1.0f) * (1.0f - light_smoothstep(0.50f, 0.92f, top)) * cold * (board ? 0.25f : 1.0f);
        return;
    }
    k = light_clamp(light_pow(top > 0.92f ? 0.92f / top : top / 0.92f, lb_now->outside * open), 0.5f, 1.0f);
    to = top * (top > 0.92f ? 2.0f - k : k);
    if (board && to < (board == 2 ? 0.64f : 0.78f)) to += ((board == 2 ? 0.64f : 0.78f) - to) * 0.75f * open;
    if (to > most) to = top > most ? (top < to ? top : to) : most;
    if (to > most * 1.04f) to = most * 1.04f;
    lit = light_smoothstep(0.50f, 0.92f, top);
    if (lb_now->middle > 0 && !board) { /* what is in the sun and not white: a step brighter, and what is half in it */
        float room = light_clamp(most - 1.0f, 0, 1), half = light_smoothstep(0.40f, 0.62f, top) * (1.0f - light_smoothstep(0.80f, 1.02f, top));
        to *= 1.0f + lb_now->middle * open * (0.45f * lit * room + 0.22f * half);
        if (to > most) to = most;
    }
    edge = light_smoothstep(0.42f, 0.66f, top) * (1.0f - light_smoothstep(0.72f, 0.95f, top)) * open; /* where one goes over into the other */
    for (UINT q = 0; q < 3; ++q) {
        float tint = lb_now->shade[q] > 0 ? 1.0f + (lb_now->shade[q] - 1.0f) * (1.0f - lit) * cold : 1.0f;
        if (lb_now->edge[q] > 0) tint *= 1.0f + (lb_now->edge[q] - 1.0f) * edge;
        if (board) tint = 1.0f + (tint - 1.0f) * 0.25f;
        c[q] = (board ? (c[q] / top + (1.0f - c[q] / top) * 0.65f) * to : c[q] * to / top) * tint; /* (a board in its own colours) */
    }
    if (!board && (lb_now->darker > 0 || lb_now->lighter > 0)) { /* the shade so much the deeper, and what the sun is on so much the brighter, out of doors */
        float k = (1.0f - light_clamp(lb_now->darker, 0, 0.9f) * (1.0f - lit) * open) * (1.0f + light_clamp(lb_now->lighter, 0, 1) * lit * open);
        for (UINT q = 0; q < 3; ++q) c[q] *= k;
    }
}
/* A board has a clear coat (track_reflect.c), under which its colours are deep and full: a step
 * brighter than a wall is. `top`: how bright it is lit. */
static float lb_board_gain(const MatRect *picture, float top) {
    if (!picture || picture->what != MAT_BOARD || !rt_ctx.prof || rt_ctx.prof->rt_board_gloss <= 0 || top <= 0.05f) return 1.0f;
    float k = 0.90f / top;
    return 1.0f + (light_clamp(k, 0.90f, 1.28f) - 1.0f) * light_clamp(rt_ctx.prof->rt_board_gloss, 0, 1) * light_smoothstep(0.10f, 0.45f, top);
}
/* --- As a photograph has it (`photo`) --- What is in the sun and what is not are told apart
 * before a dark picture is helped, and the help leaves them apart: it stops short of where the
 * sun's side would be against the ceiling, and what still would goes over into it gently, as
 * film does. */
#define LB_PHOTO_HELP 1.75f
static void lb_shoulder(float *c, float most) {
    float top = lb_top(c), knee = 0.66f * most, to;
    if (top <= knee || top <= 1e-4f) return;
    to = (top - knee) / (most - knee);
    to = knee + (most - knee) * to / (1.0f + to);
    for (UINT q = 0; q < 3; ++q) c[q] *= to / top;
}
static void lb_photo(float *c, float shown, float most, float ph) { /* (`shown` not yet in it, but for what `ph` is short of 1) */
    float k = 1.0f + ((shown < LB_PHOTO_HELP ? shown : LB_PHOTO_HELP) - 1.0f) * ph, was[3];
    for (UINT q = 0; q < 3; ++q) { c[q] *= k; was[q] = c[q]; }
    lb_shoulder(c, most);
    for (UINT q = 0; q < 3; ++q) c[q] = was[q] + (c[q] - was[q]) * ph;
    float top = lb_top(c);
    if (top > most) for (UINT q = 0; q < 3; ++q) c[q] *= most / top;
}
/* Pads and charging stretches (pads.c) light what they face, which is little: a low ceiling. A
 * weapon pad's colour never stays, and lights nothing that does. */
#define LB_PADS 256u
#define LB_PAD_REACH 2600.0f
#define LB_PAD_LIGHT 0.5f /* as far as a wall in the sun is, its 8 */
typedef struct LbPad { RtVec3 at, n; float size2, flux; const float *rgb; } LbPad;
static LbPad lb_pad[LB_PADS];
static UINT lb_pads;
static void lb_pads_find(BOOL on) {
    static const float speed[3] = {0, 0.015f, 1.0f}, energy[3] = {0.70f, 0, 0};
    lb_pads = 0;
    for (UINT i = 0; on && i < rt_ctx.face_count && lb_pads < LB_PADS; ++i) {
        const BYTE *f = rt_ctx.faces + i * 20;
        const WORD *v = (const WORD *)f;
        if (!(f[15] & 1) || !(f[15] & 0x60)) continue;
        LbPad *p = lb_pad + lb_pads++;
        RtVec3 a = rv3_sub(rt_tr_verts[v[2]], rt_tr_verts[v[0]]), b = rv3_sub(rt_tr_verts[v[3]], rt_tr_verts[v[1]]), x = rv3_cross(a, b);
        float area = 0.5f * light_sqrt(rv3_dot(x, x));
        p->at = rv3_mul(rv3_add(rv3_add(rt_tr_verts[v[0]], rt_tr_verts[v[1]]), rv3_add(rt_tr_verts[v[2]], rt_tr_verts[v[3]])), 0.25f);
        p->n = rv3_norm(rv3((float)*(const SHORT *)(f + 8), -(float)*(const SHORT *)(f + 10), (float)*(const SHORT *)(f + 12)));
        p->size2 = area * 0.3183f; p->flux = 0.5f * LB_PAD_LIGHT * area * 0.3183f; /* (half of its picture is dark) */
        p->rgb = f[15] & 0x20 ? speed : energy;
    }
}
static void lb_pad_light(const LbPad *l, RtVec3 p, RtVec3 n, float *e) {
    RtVec3 to = rv3_sub(l->at, p);
    float d2 = rv3_dot(to, to), here = rv3_dot(n, to), there = -rv3_dot(l->n, to);
    if (here <= 0 || there <= 0 || d2 > LB_PAD_REACH * LB_PAD_REACH || d2 < 1.0f) return;
    float ahead = there * there / d2; /* straight ahead, and next to nothing to its sides */
    float k = l->flux * here * there * ahead * ahead / (d2 * (d2 + l->size2)) * (1.0f - d2 * (1.0f / (LB_PAD_REACH * LB_PAD_REACH)));
    for (UINT q = 0; q < 3; ++q) e[q] += l->rgb[q] * k;
}
/* A rock has no edge of light where two of its faces meet, however sharp the fold between them:
 * what nature made is rounded off there. Each corner's light goes over into that of all its
 * fellows', and the face comes back to its own towards its middle. */
static float *lb_seam_k;
static float *lb_corner_lit(const LmFace *f, UINT k) { return lm_lit + ((UINT)f->at + (k & 2 ? (f->h - 1u) * f->w : 0) + (k & 1 ? f->w - 1u : 0)) * 3u; }
/* Corners put right by hand: Sagarmatha's tunnel mouth, its faces folded so sharply that no
 * light of their own reads as rock; it is lit as one smooth thing, from corner to corner. */
static BOOL lb_by_hand(const LmFace *f) {
    if (f->object == 0xffff || lb_sheet != 2) return FALSE;
    static const char *const mouth[] = {"grid03_2", "grid40_2", "grid7_2"}; /* the mouth, its lip's inner wall, and what is under the lip */
    const char *name = (const char *)rt_scn_objs[f->object].obj;
    for (UINT m = 0; m < sizeof(mouth) / sizeof(mouth[0]); ++m) {
        UINT c = 0;
        while (mouth[m][c] && name[c] == mouth[m][c]) ++c;
        if (!mouth[m][c] && !name[c]) return TRUE;
    }
    return FALSE;
}
static void lb_seam_apply(UINT i, void *arg) {
    (void)arg;
    const LmFace *f = lm_faces + i;
    const float *k = lb_seam_k + i * 12u;
    if (lb_by_hand(f)) { /* (k: the corners' light itself, then) */
        float *lit = lm_lit + (UINT)f->at * 3u;
        for (UINT y = 0; y < f->h; ++y) for (UINT x = 0; x < f->w; ++x, lit += 3) {
            float w[4];
            lb_patch_weights(f, (float)x / (float)(f->w - 1u), (float)y / (float)(f->h - 1u), w);
            for (UINT q = 0; q < 3; ++q) { float v = 0; for (UINT c = 0; c < f->corners; ++c) v += k[c * 3 + q] * w[c]; lit[q] = v; }
        }
        return;
    }
    BOOL any = FALSE;
    for (UINT q = 0; q < 12; ++q) if (k[q] != 1.0f) any = TRUE;
    if (!any) return;
    float *lit = lm_lit + (UINT)f->at * 3u;
    for (UINT y = 0; y < f->h; ++y) for (UINT x = 0; x < f->w; ++x, lit += 3) {
        float w[4], m[3] = {1, 1, 1};
        lb_patch_weights(f, (float)x / (float)(f->w - 1u), (float)y / (float)(f->h - 1u), w);
        for (UINT c = 0; c < f->corners; ++c) { float s = w[c] * w[c] * (3.0f - 2.0f * w[c]); for (UINT q = 0; q < 3; ++q) m[q] += (k[c * 3 + q] - 1.0f) * s; }
        for (UINT q = 0; q < 3; ++q) lit[q] *= m[q];
    }
}
static void lb_round_seams(void) {
    if (lm_round <= 0 || !lm_meet()) return;
    lb_seam_k = (float *)rt_valloc(lm_face_count * 12u * sizeof(float));
    if (lb_seam_k) {
        for (UINT i = 0; i < lm_face_count; ++i) for (UINT k = 0; k < 4; ++k) {
            float *to = lb_seam_k + i * 12u + k * 3u, sum[3] = {0, 0, 0}, all = 0;
            const LmFace *f = lm_faces + i;
            to[0] = to[1] = to[2] = 1.0f;
            BOOL hand = lb_by_hand(f);
            if ((f->round != 1 && !hand) || k >= f->corners || lm_lit[(UINT)f->at * 3u] < 0) continue;
            for (int j = lm_head[lm_spot[i * 4u + k]]; j >= 0; j = lm_next[j]) {
                const LmFace *g = lm_faces + j / 4;
                float bend = hand && lb_by_hand(g) ? 1.0f : light_clamp((rv3_dot(g->n, f->n) + 0.60f) * 1.25f, 0, 1); /* (not the far side of a thin one) */
                if ((g->round != 1 && !(hand && lb_by_hand(g))) || bend <= 0 || lm_lit[(UINT)g->at * 3u] < 0) continue;
                const float *c = lb_corner_lit(g, (UINT)j % 4u);
                for (UINT q = 0; q < 3; ++q) sum[q] += c[q] * bend;
                all += bend;
            }
            if (all <= 0) continue;
            if (hand) { for (UINT q = 0; q < 3; ++q) to[q] = sum[q] / all; continue; }
            const float *own = lb_corner_lit(f, k);
            for (UINT q = 0; q < 3; ++q) to[q] = own[q] > 1e-4f ? light_clamp(sum[q] / all / own[q], 0.4f, 2.5f) : 1.0f;
        }
        work_run(lb_seam_apply, 0, lm_face_count, 16);
        VirtualFree(lb_seam_k, 0, MEM_RELEASE);
        lb_seam_k = 0;
    }
    VirtualFree(lm_head, 0, MEM_RELEASE);
}
static void lb_face_show(UINT i, void *arg) { /* the light of a patch, as shown */
    (void)arg;
    LmFace *f = lm_faces + i;
    UINT slot = 0;
    float uv[4][2];
    const LbSource *s = lb_face_source(f, &slot, uv);
    float shown = 1.0f, follow = lb_about ? lb_now->follow : 0;
    LbFormPatch form = {0, {0, 1, 2, 3}};
    if (lb_formed == 2) form.k = lb_patch_of(f, form.turn);
    LbHere here;
    here.n = 0;
    if (s && s->how == 0 && (f->object == 0xffff || follow > 0)) lb_face_here(f, &here, 0.02f);
    LbHere warm, lamps;
    warm.n = lamps.n = 0;
    float alone[4] = {0, 0, 0, 0};
    if (lb_now->outside > 0 && lb_lights) { lb_face_here(f, &lamps, 0.01f); if (lamps.n) for (UINT k = 0; k < f->corners; ++k) alone[k] = lb_drawn_far(f->p[k]); }
    if (follow > 0 && lb_any_keeps && !(f->object == 0xffff && (rt_ctx.faces[(UINT)f->v[0] * 20 + 15] & 1))) { /* the walls; the road stays as it is */
        lb_face_here(f, &warm, 0.01f);
        UINT to = 0;
        for (UINT k = 0; k < warm.n; ++k) if (lb_light[warm.id[k]].keeps) warm.id[to++] = warm.id[k];
        warm.n = to;
    }
    if (f->object != 0xffff && !s) {
        float u = 0, v = 0;
        for (UINT k = 0; k < f->corners; ++k) { u += uv[k][0] / (float)f->corners; v += uv[k][1] / (float)f->corners; }
        shown = lb_picture_gain(f->slot, u, v);
    }
    const MatRect *picture = 0;
    float most = 2.0f;
    if (lb_now->outside > 0 || rt_ctx.prof->rt_board_gloss > 0) {
        float u = 0, v = 0;
        UINT from = f->slot;
        if (f->object != 0xffff) { for (UINT k = 0; k < f->corners; ++k) { u += rt_scn_objs[f->object].verts[f->v[k]].u / (float)f->corners; v += rt_scn_objs[f->object].verts[f->v[k]].v / (float)f->corners; } }
        else { float tile[4][2]; if (lb_tile(rt_ctx.faces + (UINT)f->v[0] * 20, &from, tile)) for (UINT k = 0; k < 4; ++k) { u += tile[k][0] * 0.25f; v += tile[k][1] * 0.25f; } } /* (`uv` is the patch's, corner by corner) */
        picture = lb_picture(from, u, v);
        if (picture) most = light_clamp(1.06f / lb_picture_bright(picture, from), 1.0f, 2.0f);
    }
    UINT board = !picture ? 0 : picture->what == MAT_BOARD ? 1u : picture->what == MAT_RUST ? 2u : 0; /* (to be read) */
    float total[3] = {0, 0, 0}, *lit = lm_lit + (UINT)f->at * 3u, gain = rt_ctx.prof->rt_scene_light;
    BOOL plain = lb_is_plain(f);
    float caves[4], cave = lb_cave(f, caves);
    BYTE pad = f->object == 0xffff ? rt_ctx.faces[(UINT)f->v[0] * 20 + 15] : 0, near_pad[12];
    UINT near_pads = 0;
    pad = rt_ctx.prof->rt_screens > 0 && pad & 1 ? pad & 0x6a : 0;
    if (lb_pads && !pad) {
        RtVec3 mid = f->corners == 4 ? rv3_mul(rv3_add(rv3_add(f->p[0], f->p[3]), rv3_add(f->p[1], f->p[2])), 0.25f) : rv3_mul(rv3_add(f->p[0], rv3_add(f->p[1], f->p[2])), 1.0f / 3.0f);
        RtVec3 out = rv3_sub(f->p[0], mid), other = rv3_sub(f->p[2], mid);
        float r = light_sqrt(rv3_dot(out, out)), r2 = light_sqrt(rv3_dot(other, other));
        if (r2 > r) r = r2;
        for (UINT k = 0; k < lb_pads && near_pads < 12; ++k) { RtVec3 d = rv3_sub(lb_pad[k].at, mid); if (rv3_dot(d, d) < (LB_PAD_REACH + r) * (LB_PAD_REACH + r)) near_pad[near_pads++] = (BYTE)k; }
    }
    for (UINT q = 0; q < 3; ++q) f->most[q] = 0;
    for (UINT y = 0; y < f->h; ++y) for (UINT x = 0; x < f->w; ++x, lit += 3) {
        float c[3], e[3], a = (float)x / (float)(f->w - 1u), b = (float)y / (float)(f->h - 1u), near2 = 900.0f * 900.0f;
        float share = s ? lb_lamp_share(f, s, slot, (const float (*)[2])uv, x, y) : 0;
        float ground[5];
        if ((!s || f->round == LM_GROUND) && ground_texel(f, x, y, ground)) { shown = ground[3]; if (lb_now->outside > 0) most = ground[4]; }
        for (UINT q = 0; q < 3; ++q) e[q] = lit[q] * gain;
        if (s && s->how == 0 && here.n) { /* how far the lamp is */
            RtVec3 at, n;
            float unused[3];
            lb_texel_at(f, x, y, &at, &n, unused);
            for (UINT k = 0; k < here.n; ++k) {
                const LbLight *l = lb_light + here.id[k];
                RtVec3 d = rv3_sub(l->at, at);
                float d2 = rv3_dot(d, d);
                if (!l->hung && rv3_dot(l->n, f->n) > 0.9f && d2 < near2) near2 = d2;
            }
        }
        if (s && s->how != 0 && s->how != 4) for (UINT q = 0; q < 3; ++q) e[q] += share * light_clamp(s->power, 0.3f, 3.0f) * (s->own && s->how != 1 ? 0.5f + 0.5f * s->rgb[q] : 1.0f);
        if (f->object == 0xffff) lb_place_colour(f, a, b, e);
        lb_film(e, c);
        if (s && s->how == 0 && f->object == 0xffff) { /* what light it throws on its wall is drawn there already, and dies away before the picture's end */
            float top = lb_top(c), most = 0.46f + 0.54f / (1.0f + near2 * (1.0f / (430.0f * 430.0f)));
            if (top > most) for (UINT q = 0; q < 3; ++q) c[q] *= most / top;
        }
        if (s && s->how == 4 && lb_top(c) > s->power) { float k = s->power / lb_top(c); for (UINT q = 0; q < 3; ++q) c[q] *= k; }
        float ph = 0; /* a photograph's light: not the road's, nor of what is a light itself */
        if (lb_now->photo > 0 && f->object != 0xffff && !s) {
            float w[4], open = 0;
            lb_patch_weights(f, a, b, w);
            for (UINT k = 0; k < f->corners; ++k) open += f->opens[k] * w[k];
            ph = light_clamp(lb_now->photo, 0, 1) * light_smoothstep(0.04f, 0.35f, open);
        }
        for (UINT q = 0; q < 3; ++q) c[q] *= 1.0f + (shown - 1.0f) * (1.0f - ph);
        float core[3] = {1, 1, 1}, on = 1.0f, neon = 0;
        if (plain) {
            RtVec3 p, n;
            float own[3];
            lm_texel_at(f, x, y, &p, &n, own);
            for (UINT q = 0; q < 3; ++q) c[q] *= light_clamp(own[q] * 1.6f + 0.05f * ph, 0, 1); /* (no paint is so black that it shows nothing of the sky) */
        }
        if (follow > 0) {
            float w[4], paint[3], as[3], mean = 0.004f, rel, hue[3];
            const float *shared = lb_about_shared + i * 4u;
            lb_patch_weights(f, a, b, w);
            lb_painted(f, w, a, b, paint, as);
            lb_stronger(as);
            for (UINT k = 0; k < f->corners; ++k) mean += shared[k] * w[k];
            rel = (lb_lum(lit) + 0.004f) / mean;
            rel = light_clamp(lb_root(rel, 1.0f / LB_GAMMA), 0.50f, 1.55f);
            lb_hue(paint, hue);
            if (s && s->keeps) for (UINT q = 0; q < 3; ++q) hue[q] = s->rgb[q]; /* a lamp that is its own colour against the place's */
            /* About a lamp: bright, and soon over. */
            float wide = s && s->keeps ? 1.0f / (215.0f * 215.0f) : 1.0f / (190.0f * 190.0f * light_clamp(lb_now->halo, 0.1f, 2.5f));
            float halo = s && s->how == 0 ? lb_now->halo * 1.05f / ((1.0f + near2 * wide) * (1.0f + near2 * wide)) : 0;
            if (s && (s->how == 1 || s->how == 3)) halo = share * 0.40f * light_clamp(s->power, 0, 1.5f);
            on = lb_top(hue);
            float v[3], vt, ct = lb_top(c), bright;
            for (UINT q = 0; q < 3; ++q) v[q] = as[q] * rel;
            vt = lb_top(v);
            bright = ct + (vt - ct) * lb_now->paint;
            /* Of what is painted black there is no colour: the light's own. */
            float own = follow * light_smoothstep(0.015f, 0.10f, lb_top(as));
            float least = hue[0] < hue[1] ? hue[0] : hue[1];
            if (hue[2] < least) least = hue[2];
            neon = on > 1e-3f && !(s && s->keeps) ? lb_now->neon * light_smoothstep(0.20f, 0.50f, 1.0f - least / on) : 0;
            for (UINT q = 0; q < 3; ++q) {
                float h = ct > 1e-4f ? c[q] / ct : 1.0f;
                if (vt > 1e-4f) h += (v[q] / vt - h) * own;
                h += (1.0f - h) * lb_now->pale;
                c[q] = h * bright + (hue[q] < 1.0f ? hue[q] * lb_root(hue[q], 0.45f + 0.45f * neon) : hue[q]) * halo; /* the purer on the wall */
                core[q] = s && s->keeps ? 1.0f : hue[q] + (neon > 0 ? 0.18f : 0.40f) * (on - hue[q]) * share * share; /* its own colour, gone white with strength */
            }
            if (lb_now->deep != 1.0f && f->object != 0xffff) lb_deeper(c);
            if (neon > 0 && s && s->how == 0 && lb_top(c) > 1.12f) { float k = 1.0f + (1.12f / lb_top(c) - 1.0f) * neon; for (UINT q = 0; q < 3; ++q) c[q] *= k; } /* as bright as keeps its colour */
            if (warm.n) {
                RtVec3 at, n;
                float unused[3], sum[3] = {0, 0, 0};
                lb_texel_at(f, x, y, &at, &n, unused);
                for (UINT k = 0; k < warm.n; ++k) {
                    const LbLight *l = lb_light + warm.id[k];
                    RtVec3 to;
                    float dist, g = lb_geometry(l, at, n, &to, &dist);
                    for (UINT q = 0; q < 3; ++q) sum[q] += l->rgb[q] * g;
                }
                for (UINT q = 0; q < 3; ++q) c[q] = lb_root(lb_root(c[q], LB_GAMMA) + 0.40f * sum[q] / (1.0f + 1.8f * sum[q]), 1.0f / LB_GAMMA);
            }
        }
        if (lb_now->outside > 0) {
            float w[4], open = 0;
            lb_patch_weights(f, a, b, w);
            lb_open_at(f, w, &open);
            float art = 0;
            if (lamps.n && open < 0.6f) { /* of the light here, how much is the lamps' */
                RtVec3 at, n, to;
                float unused[3], sum = 0, dist, all = lb_top(e) + 1e-3f;
                lb_texel_at(f, x, y, &at, &n, unused);
                for (UINT k = 0; k < lamps.n; ++k) { const LbLight *l = lb_light + lamps.id[k]; float g = lb_geometry(l, at, n, &to, &dist) * lb_reached(l, dist); if (rv3_dot(f->n, to) > 0 && lb_top(l->rgb) * g * gain > 0.002f * all && (dist < 20.0f || !lb_blocked(at, rv3_mul(to, 1.0f / dist), LB_SKIP, dist - 12.0f))) sum += lb_top(l->rgb) * g; }
                art = sum * gain / all;
                art *= 1.0f - (alone[0] * w[0] + alone[1] * w[1] + alone[2] * w[2] + alone[3] * w[3]); /* a cave nobody drew a lamp in is the sky's alone: what is hung there (lb_hang) stands in for the light it was painted with */
            }
            lb_outdoors(c, open, most * (1.0f + 3.0f * ph), board, art);
            if (ph > 0) lb_photo(c, shown, most, ph);
            else if (lb_now->photo > 0 && f->object == 0xffff) lb_shoulder(c, 1.70f);
        }
        if (cave > 0 && !s) {
            float w[4], here = 0;
            lb_patch_weights(f, a, b, w);
            for (UINT q = 0; q < f->corners; ++q) here += caves[q] * w[q];
            float top = lb_top(c), k = top > 1e-4f && top < 1.0f ? 1.0f + (light_pow(top, LB_CAVE_EYE) / top - 1.0f) * light_clamp(here, 0, 1) : 1.0f;
            for (UINT q = 0; q < 3; ++q) c[q] *= k;
        }
        if (board && !(s && s->how == 1)) { float k = lb_board_gain(picture, lb_top(c)); for (UINT q = 0; q < 3; ++q) c[q] *= k; }
        if (lb_formed && (lb_formed == 1 || form.k) && !(s && (s->how == 1 || s->how == 2 || s->how == 3))) lb_shape(f, &form, x, y, (f->object == 0xffff ? 0.8f : 1.0f) * (1.0f - light_clamp(share * 2.0f, 0, 1)), c);
        if (s && s->how == 0) for (UINT q = 0; q < 3; ++q) { /* past what its picture is drawn as */
            float own = (LB_LAMP + (1.12f - LB_LAMP) * neon) * on * core[q] /* (a coloured one is as bright as keeps its colour) */ * (s->own ? 0.70f + 0.30f * s->rgb[q] : 1.0f);
            if (own > c[q]) c[q] += (own - c[q]) * (share > 0.6f ? 1.0f : share / 0.6f);
        }
        { float level = s ? 1.0f : ground_levelled(f, a, b); for (UINT q = 0; q < 3; ++q) c[q] *= level; }
        if (pad & 0x2a) { float l = 0.45f * lb_lum(c); c[0] = c[1] = c[2] = l; } /* a panel that is dark: its colour is its light */
        if (near_pads) {
            RtVec3 p, n;
            float own[3], sent[3] = {0, 0, 0};
            lb_texel_at(f, x, y, &p, &n, own);
            for (UINT k = 0; k < near_pads; ++k) lb_pad_light(lb_pad + near_pad[k], p, n, sent);
            if (sent[0] + sent[2] > 0.0005f) for (UINT q = 0; q < 3; ++q) c[q] = lb_root(lb_root(c[q], LB_GAMMA) + sent[q], 1.0f / LB_GAMMA);
        }
        for (UINT q = 0; q < 3; ++q) {
            lit[q] = c[q];
            total[q] += c[q];
            if (c[q] > f->most[q]) f->most[q] = c[q];
        }
    }
    f->shown = (0.299f * total[0] + 0.587f * total[1] + 0.114f * total[2]) / ((float)f->w * f->h);
    for (UINT q = 0; q < 3; ++q) {
        f->mean[q] = total[q] / ((float)f->w * f->h);
        if (f->mean[q] < 0.5f * f->most[q]) f->mean[q] = 0.5f * f->most[q];
        if (f->mean[q] < 1.0f / 255.0f) f->mean[q] = 1.0f / 255.0f;
    }
}
/* --- What has no patch: its corners --- */
static BYTE *lb_patched; /* a corner that a patch covers */
static UINT lm_sets;
static BYTE *lb_vertex_slot; /* the page a corner is drawn with */
static void lb_mark_patched(UINT sets) {
    if (!lb_patched) lb_patched = (BYTE *)rt_valloc(RT_MAX_SCN_VERTS);
    if (!lb_patched) return;
    for (UINT i = 0; i < rt_scn_vert_total; ++i) lb_patched[i] = 0;
    for (UINT i = 0; i < lm_scene_faces; ++i) for (UINT k = 0; k < lm_faces[i].corners; ++k) lb_patched[rt_scn_objs[lm_faces[i].object].orig_offset + lm_faces[i].v[k]] = 1;
    if (!lb_vertex_slot) lb_vertex_slot = (BYTE *)rt_valloc(RT_MAX_SCN_VERTS);
    if (!lb_vertex_slot) return;
    for (UINT i = 0; i < rt_scn_vert_total; ++i) lb_vertex_slot[i] = 255;
    for (UINT o = 0; o < rt_scn_obj_count; ++o) {
        const RtScnObjRef *ref = rt_scn_objs + o;
        const ShadowList *l = *(const ShadowList *const *)(ref->obj + 0x1c);
        for (UINT s = 0; l && s < sets; ++s) for (UINT k = 0; k < l[s].count && l[s].triangles && l[s].count <= 4096; ++k) {
            const ShadowTriangle *q = l[s].triangles + k;
            if (q->a < ref->vert_count && q->b < ref->vert_count && q->c < ref->vert_count) lb_vertex_slot[ref->orig_offset + q->a] = lb_vertex_slot[ref->orig_offset + q->b] = lb_vertex_slot[ref->orig_offset + q->c] = (BYTE)s;
        }
    }
}
/* A crown of leaves is no wall, lit or not as it faces the sun: the light goes in among them, a
 * part of it through each, and the further in the less there is. So it is asked round about a
 * corner how much of the sun gets there, whichever way its own card happens to stand. */
static float lb_leaf_open(RtVec3 p) {
    UINT seen = 0;
    for (UINT k = 0; k < 8; ++k) {
        float y = 0.35f + 0.60f * LB_U(k, 0.5f), s, c, side = light_sqrt(1.0f - y * y);
        rt_sincos(6.2831853f * LB_V(k, 0.5f), &s, &c);
        if (!lb_blocked(rv3_add(p, rv3(0, 200.0f, 0)), rv3(side * c, y, side * s), 200.0f, 40000.0f)) ++seen;
    }
    return light_smoothstep(0.10f, 0.45f, (float)seen / 8.0f);
}
static void lb_leaf(RtVec3 p, RtVec3 n, float u, float w, float *out) {
    static const float through[3] = {0.92f, 1.06f, 0.50f}; /* the sun's, through a leaf */
    UINT seen = 0;
    float up[3], ahead[3], behind[3];
    for (UINT r = 0; r < 24; ++r) {
        float y = 2.0f * LB_U(r, u) - 1.0f, s, c, side = light_sqrt(1.0f - y * y), far_off = 150.0f * light_pow(LB_U(r, w + 0.37f), 0.333f);
        rt_sincos(6.2831853f * LB_V(r, w), &s, &c);
        RtVec3 o = rv3_add(p, rv3_mul(rv3(side * c, y * 0.7f + 0.3f, side * s), far_off));
        if (!lb_blocked(o, rt_ctx.sun_dir, 45.0f, 120000.0f)) ++seen;
    }
    lb_gather(rv3_add(p, rv3(0, 24.0f, 0)), rv3(0, 1, 0), rv3(0, 1, 0), 32, u, w, FALSE, up);
    lb_gather(rv3_add(p, rv3_mul(n, 24.0f)), n, n, 24, u, w, FALSE, ahead);
    n = rv3_mul(n, -1.0f);
    lb_gather(rv3_add(p, rv3_mul(n, 24.0f)), n, n, 24, u, w, FALSE, behind);
    for (UINT q = 0; q < 3; ++q) out[q] = lb_sun[q] * (0.42f + 0.18f * through[q]) * (float)seen / 24.0f + 0.5f * up[q] + 0.25f * (ahead[q] + behind[q]);
}
/* Not every picture with holes is leaves: a fence's boards are lit from the side they are seen
 * from, and as what they stand on (lb_boards_stand). */
static BOOL lb_boards(UINT idx, const LitVertex *v) {
    const MatRect *r = lb_now->photo > 0 && lb_vertex_slot ? lb_picture(lb_vertex_slot[idx], v->u, v->v) : 0;
    const char *name = r ? materials[r->what].name : 0;
    return name && !(name[0] == 'f' && name[1] == 'o') && !lb_source_of(r);
}
static void lb_vertex(UINT oi, void *arg) {
    (void)arg;
    const RtScnObjRef *ref = rt_scn_objs + oi;
    char name[20];
    copy((BYTE *)name, ref->obj, 16); name[16] = 0;
    for (UINT v = 0; v < ref->vert_count; ++v) {
        UINT idx = ref->orig_offset + v;
        DWORD orig = rt_scn_orig_rgb[idx];
        if (lb_patched && lb_patched[idx]) { ref->verts[v].color = orig; continue; } /* (lm_build_verts) */
        float r = (float)((orig >> 16) & 255) / 255.0f, g = (float)((orig >> 8) & 255) / 255.0f, b = (float)(orig & 255) / 255.0f, c[3];
        BOOL own = ref->is_sign || ref->is_translucent || ref->prop || rt_is_non_caster(name) || rt_scn_emissive[idx];
        if (own) {
            rt_tone_curve(r, g, b, rt_ctx.prof, c);
            if (ref->is_sign && !ref->prop && rt_ctx.prof->rt_board_gloss > 0 && lb_vertex_slot && lb_vertex_slot[idx] < SHIP_SLOTS) {
                float k = lb_board_gain(lb_picture(lb_vertex_slot[idx], ref->verts[v].u, ref->verts[v].v), lb_top(c));
                for (UINT q = 0; q < 3; ++q) c[q] *= k;
            }
        }
        else {
            /* Leaves and lattices are thin: lit from either side. */
            float e[3] = {0, 0, 0}, u, w;
            LbHere h;
            lb_here(rt_scn_world[idx], 60.0f, 0.003f, &h);
            lb_jitter(0, idx, idx >> 2, &u, &w);
            BOOL boards = lb_boards(idx, ref->verts + v);
            UINT seen = boards && rv3_dot(rt_scn_norms[idx], rv3_sub(lb_road_near(rt_scn_world[idx]), rt_scn_world[idx])) < 0; /* (the side the road is on) */
            for (UINT side = 0; side < 2; ++side) {
                if (boards && side != seen) continue;
                RtVec3 n = rv3_mul(rt_scn_norms[idx], side ? -1.0f : 1.0f), p = rv3_add(rt_scn_world[idx], rv3_mul(n, 24.0f));
                float direct[3], ind[3];
                lb_straight(p, p, n, n, FALSE, &h, 4, 6, u, w, direct);
                lb_gather(p, n, n, 32, u, w, FALSE, ind);
                static const float through[3] = {0.92f, 1.06f, 0.50f}; /* the sun's, through a leaf */
                for (UINT q = 0; q < 3; ++q) {
                    float got = (direct[q] * (side && !boards && lb_now->outside > 0 ? through[q] : 1.0f) + ind[q]) * (side && !boards ? 0.85f : 1.0f) * rt_ctx.prof->rt_scene_light;
                    if (got > e[q]) e[q] = got;
                }
            }
            float ph = lb_now->photo > 0 ? light_clamp(lb_now->photo, 0, 1) * lb_leaf_open(rt_scn_world[idx]) : 0;
            if (ph > 0 && !boards) {
                float leaf[3];
                lb_leaf(rt_scn_world[idx], rt_scn_norms[idx], u, w, leaf);
                for (UINT q = 0; q < 3; ++q) e[q] += (leaf[q] * rt_ctx.prof->rt_scene_light - e[q]) * ph;
            }
            lb_film(e, c);
            if (lb_now->outside > 0) lb_outdoors(c, rt_bvh_occluded(rv3_add(rt_scn_world[idx], rv3(0, 60.0f, 0)), rv3(0, 1, 0), 30.0f, 30000.0f) ? 0.5f : 1.0f, 1.5f + 3.0f * ph, FALSE, 0);
            float gain = lb_picture_gain(lb_vertex_slot ? lb_vertex_slot[idx] : SHIP_SLOTS, ref->verts[v].u, ref->verts[v].v);
            for (UINT q = 0; q < 3; ++q) c[q] *= 1.0f + (gain - 1.0f) * (1.0f - ph);
            if (ph > 0) { if (!boards) for (UINT q = 0; q < 3; ++q) c[q] *= 1.0f - 0.30f * ph; lb_photo(c, gain, 1.0f, ph); } /* (a corner's colour goes no higher than 1) */
            if (lb_now->follow > 0) {
                float as[3];
                rt_tone_curve(r, g, b, rt_ctx.prof, as);
                lb_stronger(as);
                lb_painted_as(as, c);
            }
        }
        ref->verts[v].color = (orig & 0xff000000u) | (DWORD)(light_clamp(c[0], 0, 1) * 255.0f + 0.5f) << 16 | (DWORD)(light_clamp(c[1], 0, 1) * 255.0f + 0.5f) << 8 | (DWORD)(light_clamp(c[2], 0, 1) * 255.0f + 0.5f);
        ref->verts[v].reserved = RT_BAKED_MID_TAG;
    }
}
/* Boards with holes in their picture (the points of a fence) have no patch, only corners' colours:
 * where they stand on a wall that has one they have its, there, and what of them stands on none
 * has it from those of theirs that do. Else the wall ended in a band of another colour. */
/* A corner's colour goes no higher than full, and the wall they stand on does: what it is past
 * that is added through their picture. */
#define LB_PAST 512u      /* objects (24 left fences out: their tops stopped at full) */
#define LB_PAST_TRIS 16384u
typedef struct LbPast { UINT object, first, count; ShadowList list[32]; } LbPast;
static LbPast lb_past[LB_PAST];
static UINT lb_pasts, lb_past_tris;
static LitVertex *lb_past_verts;
static ShadowTriangle *lb_past_list;
static void lb_split(const float *c, DWORD *full, DWORD *past) { /* the two add up to it, as far as two do */
    *full = *past = 0;
    for (UINT q = 0; q < 3; ++q) {
        *full |= (DWORD)(light_clamp(c[q], 0, 1) * 255.0f + 0.5f) << (16 - q * 8);
        *past |= (DWORD)(light_clamp(c[q] - 1.0f, 0, 1) * 255.0f + 0.5f) << (16 - q * 8);
    }
}
static void lb_past_forget(void) { lb_pasts = lb_past_tris = 0; } /* (the memory stays: a frame on its way may be reading it) */
static void lb_past_add(UINT oi, float (*own)[4]) {
    const RtScnObjRef *ref = rt_scn_objs + oi;
    const ShadowList *l = *(const ShadowList *const *)(ref->obj + 0x1c);
    if (!l || lb_pasts >= LB_PAST) return;
    if (!lb_past_verts) {
        lb_past_verts = (LitVertex *)rt_valloc(LB_PAST_TRIS * (3u * sizeof(LitVertex) + sizeof(ShadowTriangle)));
        if (!lb_past_verts) return;
        lb_past_list = (ShadowTriangle *)(lb_past_verts + LB_PAST_TRIS * 3u);
    }
    LbPast *p = lb_past + lb_pasts;
    UINT from = lb_past_tris;
    p->object = oi; p->first = from * 3u;
    for (UINT s = 0; s < 32; ++s) { p->list[s].count = 0; p->list[s].triangles = lb_past_list + lb_past_tris; if (s < lm_sets) for (UINT k = 0; k < l[s].count && l[s].triangles && l[s].count <= 4096 && lb_past_tris < LB_PAST_TRIS; ++k) {
        const ShadowTriangle *t = l[s].triangles + k;
        WORD v[3] = {t->a, t->b, t->c};
        UINT at = lb_past_tris * 3u, bright = 0;
        if (v[0] >= ref->vert_count || v[1] >= ref->vert_count || v[2] >= ref->vert_count) continue;
        for (UINT a = 0; a < 3; ++a) { if (own[v[a]][3] <= 0) { bright = 0; break; } if (lb_top(own[v[a]]) > 1.004f) ++bright; }
        if (!bright) continue;
        for (UINT a = 0; a < 3; ++a) {
            DWORD full, past;
            lb_split(own[v[a]], &full, &past);
            copy((BYTE *)(lb_past_verts + at + a), (const BYTE *)(ref->verts + v[a]), sizeof(LitVertex));
            lb_past_verts[at + a].color = 0xff000000u | past; lb_past_verts[at + a].reserved = SCENE_PAST_TAG;
        }
        WORD o = (WORD)((lb_past_tris - from) * 3u);
        lb_past_list[lb_past_tris++] = (ShadowTriangle){o, (WORD)(o + 1u), (WORD)(o + 2u), t->flags};
        ++p->list[s].count;
    } }
    p->count = (lb_past_tris - from) * 3u;
    if (p->count) ++lb_pasts;
}
/* Over the object, among what is blended: they break no list of layers (shadow_patch.c). */
static void lb_past_draw(UINT o, int before) {
    if (!lb_pasts || !rt_baked_valid) return;
    for (UINT i = 0; i < lb_pasts; ++i) if (lb_past[i].object == o) {
        int at = *(int *)(game + 0x53f19c);
        if (at < 1 || at + 1 > 4096) return;
        BYTE *extra = render_entries + at * 96;
        copy(extra, render_entries + before * 96, 96);
        *(UINT *)(extra + 0x40) = 0;
        *(const LitVertex **)(extra + 0x48) = lb_past_verts + lb_past[i].first;
        *(UINT *)(extra + 0x4c) = lb_past[i].count;
        *(const ShadowList **)(extra + 0x50) = lb_past[i].list;
        *(UINT *)(extra + 0x54) = TRUE;
        *(UINT *)(extra + 0x58) = 0;
        *(int *)(game + 0x53f19c) = at + 1;
    }
}
/* The corners of every patch, by where they are: a fence may be an object of its own, or the road's. */
#define LB_STAND_CELLS 16384u
static int *lb_stand_head, *lb_stand_next;
static UINT lb_stand_cell(int x, int y, int z) { return rt_hash((DWORD)x * 73856093u ^ (DWORD)y * 19349663u ^ (DWORD)z * 83492791u) & (LB_STAND_CELLS - 1u); }
static int lb_stand_floor(float v) { int i = (int)v; return (float)i > v ? i - 1 : i; }
static void lb_stand_forget(void) { if (lb_stand_head) VirtualFree(lb_stand_head, 0, MEM_RELEASE); lb_stand_head = lb_stand_next = 0; }
static void lb_stand_make(void) {
    lb_stand_forget();
    lb_stand_head = (int *)rt_valloc((LB_STAND_CELLS + lm_face_count * 4u) * sizeof(int));
    if (!lb_stand_head) return;
    lb_stand_next = lb_stand_head + LB_STAND_CELLS;
    for (UINT i = 0; i < LB_STAND_CELLS; ++i) lb_stand_head[i] = -1;
    for (UINT i = 0; i < lm_face_count; ++i) for (UINT k = 0; k < lm_faces[i].corners; ++k) { /* (the road's too) */
        RtVec3 p = lm_faces[i].p[k];
        UINT cell = lb_stand_cell(lb_stand_floor(p.x / 64.0f), lb_stand_floor(p.y / 64.0f), lb_stand_floor(p.z / 64.0f));
        lb_stand_next[i * 4u + k] = lb_stand_head[cell]; lb_stand_head[cell] = (int)(i * 4u + k);
    }
}
/* What the patches have at their corners within `close` of a place; FALSE: none is. */
static BOOL lb_stand_on(RtVec3 at, float close, float *rgb) {
    UINT n = 0;
    rgb[0] = rgb[1] = rgb[2] = 0;
    if (!lb_stand_head) return FALSE;
    for (int x = lb_stand_floor((at.x - close) / 64.0f); x <= lb_stand_floor((at.x + close) / 64.0f); ++x)
        for (int y = lb_stand_floor((at.y - close) / 64.0f); y <= lb_stand_floor((at.y + close) / 64.0f); ++y)
            for (int z = lb_stand_floor((at.z - close) / 64.0f); z <= lb_stand_floor((at.z + close) / 64.0f); ++z)
                for (int j = lb_stand_head[lb_stand_cell(x, y, z)]; j >= 0; j = lb_stand_next[j]) {
                    const LmFace *f = lm_faces + j / 4;
                    UINT k = (UINT)j % 4u;
                    RtVec3 d = rv3_sub(f->p[k], at);
                    if (rv3_dot(d, d) > close * close || lb_stand_floor(f->p[k].x / 64.0f) != x || lb_stand_floor(f->p[k].y / 64.0f) != y || lb_stand_floor(f->p[k].z / 64.0f) != z) continue;
                    const float *lit = lm_lit + ((UINT)f->at + (k & 2 ? (f->h - 1u) * f->w : 0) + (k & 1 ? f->w - 1u : 0)) * 3u;
                    for (UINT q = 0; q < 3; ++q) rgb[q] += lit[q];
                    ++n;
                }
    if (n) for (UINT q = 0; q < 3; ++q) rgb[q] /= (float)n;
    return n != 0;
}
/* Where boards with holes in their picture stand on a wall, they are as it is there; their points
 * keep their own light, which is the darker as a rule: the wall goes over into it, and no band of
 * another colour begins at an edge. */
static void lb_boards_stand(UINT oi, void *arg) {
    (void)arg;
    const RtScnObjRef *ref = rt_scn_objs + oi;
    if (lb_now->photo <= 0 || !lb_patched || !lb_vertex_slot || ref->is_sign || ref->is_translucent || ref->prop) return;
    float (*own)[4] = (float (*)[4])rt_valloc(ref->vert_count * 4u * sizeof(float) + 16u);
    if (!own) return;
    BOOL any = FALSE;
    for (UINT v = 0; v < ref->vert_count; ++v) {
        UINT idx = ref->orig_offset + v;
        if (lb_patched[idx] || rt_scn_emissive[idx] || !lb_boards(idx, ref->verts + v)) continue;
        if (lb_stand_on(rt_scn_world[idx], 40.0f, own[v])) { own[v][3] = 1.0f; any = TRUE; continue; }
        DWORD c = ref->verts[v].color; /* its own (lb_vertex) */
        for (UINT q = 0; q < 3; ++q) own[v][q] = (float)((c >> (16 - q * 8)) & 255u) / 255.0f;
        own[v][3] = 2.0f;
    }
    if (any) {
        for (UINT v = 0; v < ref->vert_count; ++v) if (own[v][3] == 1.0f) {
            DWORD full, past;
            lb_split(own[v], &full, &past);
            ref->verts[v].color = (ref->verts[v].color & 0xff000000u) | full;
        }
        lb_past_add(oi, own);
    }
    VirtualFree(own, 0, MEM_RELEASE);
}
/* --- The road --- */
static void lb_collect_road(void) {
    for (UINT f = 0; f < SCENE_TRACK_MAX_FACES; ++f) lm_road[f] = -1;
    for (UINT i = 0; i < rt_ctx.face_count && lm_face_count < LM_FACES; ++i) {
        const BYTE *fp = rt_ctx.faces + i * 20;
        const WORD *v = (const WORD *)fp;
        UINT slot;
        float uv[4][2];
        if (lb_tile(fp, &slot, uv)) {
            float lo[2] = {1, 1}, hi[2] = {0, 0};
            for (UINT k = 0; k < 4; ++k) for (UINT q = 0; q < 2; ++q) { if (uv[k][q] < lo[q]) lo[q] = uv[k][q]; if (uv[k][q] > hi[q]) hi[q] = uv[k][q]; }
            if (ship_page_holes(slot, lo[0], lo[1], hi[0], hi[1])) continue;
        }
        LmFace *f = lm_faces + lm_face_count;
        rt_zero(f, sizeof(*f));
        f->object = 0xffff; f->corners = 4; f->v[0] = (WORD)i;
        f->p[0] = rt_tr_verts[v[0]]; f->p[1] = rt_tr_verts[v[1]]; f->p[2] = rt_tr_verts[v[3]]; f->p[3] = rt_tr_verts[v[2]];
        f->n = rv3_norm(rv3((float)*(const SHORT *)(fp + 8), -(float)*(const SHORT *)(fp + 10), (float)*(const SHORT *)(fp + 12)));
        f->rough = 1.0f;
        lm_road[i] = (int)lm_face_count++;
    }
}
/* A road bends from piece to piece and is one road: where two meet they are lit as one, or where
 * the sun strikes along it every piece was a step darker or brighter than the last. */
/* What a track face's tile is listed as; 0xff: none. */
static UINT lb_tile_what(const BYTE *face) {
    for (UINT i = 0; i < mat_rects; ++i) { const MatRect *r = mat_rect + i; if (r->sheet == lb_sheet && r->kind == 'R' && r->number == face[14]) return r->what; }
    return 0xffu;
}
/* The track's own walls of rock, stone, snow or ash are of what nature made, as the scenery's are
 * (lm_natural): they are lit round, and so is where they meet it. */
static void lb_road_natural(void) {
    if (lm_round <= 0) return;
    for (UINT i = lm_scene_faces; i < lm_face_count; ++i) {
        const BYTE *fp = rt_ctx.faces + (UINT)lm_faces[i].v[0] * 20;
        UINT what = fp[15] & 1 ? 0xffu : lb_tile_what(fp);
        const char *name = what < 0xffu ? materials[what].name : "";
        if ((name[0] == 'r' && name[1] == 'o') || (name[0] == 's' && (name[1] == 'n' || (name[1] == 't' && name[2] == 'o'))) || (name[0] == 'a' && name[2] == 'h')) lm_faces[i].round = LM_GROUND;
    }
}
static void lb_road_bends(void) {
    BOOL met = lm_meet();
    for (UINT i = 0; i < lm_face_count; ++i) if (lm_faces[i].object == 0xffff) for (UINT k = 0; k < 4; ++k) {
        LmFace *f = lm_faces + i;
        RtVec3 sum = f->n;
        for (int j = met ? lm_head[lm_spot[i * 4u + k]] : -1; j >= 0; j = lm_next[j]) {
            const LmFace *g = lm_faces + j / 4;
            if ((UINT)(j / 4) != i && g->object == 0xffff && rv3_dot(g->n, f->n) > 0.90f) sum = rv3_add(sum, g->n);
        }
        f->cn[k] = rv3_norm(sum);
    }
    /* Where the track's rock meets rock, its own or the scenery's: one round thing. */
    for (UINT i = 0; met && i < lm_face_count; ++i) if (lm_faces[i].round == LM_GROUND) for (UINT k = 0; k < lm_faces[i].corners; ++k) {
        LmFace *f = lm_faces + i;
        RtVec3 sum = f->n;
        BOOL track = f->object == 0xffff;
        for (int j = lm_head[lm_spot[i * 4u + k]]; j >= 0; j = lm_next[j]) if (lm_faces[j / 4].object == 0xffff && lm_faces[j / 4].round == LM_GROUND) track = TRUE;
        if (!track) continue;
        for (int j = lm_head[lm_spot[i * 4u + k]]; j >= 0; j = lm_next[j]) {
            const LmFace *g = lm_faces + j / 4;
            if ((UINT)(j / 4) != i && g->round == LM_GROUND && rv3_dot(g->n, f->n) > 0.5f) sum = rv3_add(sum, g->n);
        }
        f->cn[k] = rv3_norm(sum);
    }
    if (met) VirtualFree(lm_head, 0, MEM_RELEASE);
}
static void lb_road_sample(const LmFace *f, float s, float t, float *c) {
    float x = s * (float)(f->w - 1u), y = t * (float)(f->h - 1u);
    UINT ix = (UINT)x, iy = (UINT)y;
    if (ix > f->w - 2u) ix = f->w - 2u;
    if (iy > f->h - 2u) iy = f->h - 2u;
    x -= (float)ix; y -= (float)iy;
    const float *p = lm_lit + ((UINT)f->at + iy * f->w + ix) * 3u, *r = p + f->w * 3u;
    for (UINT q = 0; q < 3; ++q) c[q] = (p[q] * (1 - x) + p[q + 3] * x) * (1 - y) + (r[q] * (1 - x) + r[q + 3] * x) * y;
}
static void lb_road_grid(UINT i, void *arg) {
    (void)arg;
    DWORD *grid = rt_track_colors + i * RT_GRID_VERTS;
    const BYTE *fp = rt_ctx.faces + i * 20;
    const WORD *v = (const WORD *)fp;
    RtVec3 p[4] = {rt_tr_verts[v[0]], rt_tr_verts[v[1]], rt_tr_verts[v[2]], rt_tr_verts[v[3]]}, n = rv3_norm(rv3((float)*(const SHORT *)(fp + 8), -(float)*(const SHORT *)(fp + 10), (float)*(const SHORT *)(fp + 12)));
    RtVec3 mid = rv3_mul(rv3_add(rv3_add(p[0], p[1]), rv3_add(p[2], p[3])), 0.25f);
    LbHere h;
    float lit[RT_GRID_VERTS][3];
    if (lm_road[i] < 0) lb_here(mid, 900.0f, 0.002f, &h);
    for (UINT gy = 0; gy < RT_GRID; ++gy) for (UINT gx = 0; gx < RT_GRID; ++gx) {
        float s = (float)gx / (float)RT_SUB, t = (float)gy / (float)RT_SUB, c[3];
        if (lm_road[i] >= 0) {
            const LmFace *f = lm_faces + lm_road[i];
            lb_road_sample(f, s, t, c);
            for (UINT q = 0; q < 3; ++q) if (c[q] < 0.5f * f->most[q]) c[q] = 0.5f * f->most[q];
        } else {
            RtVec3 at = rv3_add(rv3_mul(rv3_add(rv3_mul(p[0], 1 - s), rv3_mul(p[1], s)), 1 - t), rv3_mul(rv3_add(rv3_mul(p[3], 1 - s), rv3_mul(p[2], s)), t));
            float e[3], ind[3];
            at = rv3_add(rv3_add(rv3_mul(at, 0.98f), rv3_mul(mid, 0.02f)), rv3_mul(n, 14.0f));
            lb_straight(at, at, n, n, FALSE, &h, 6, 8, 0.3f, 0.6f, e);
            lb_gather(at, n, n, 96, 0.3f, 0.6f, TRUE, ind);
            for (UINT q = 0; q < 3; ++q) e[q] = (e[q] + ind[q]) * rt_ctx.prof->rt_scene_light;
            lb_film(e, c);
            if (lb_now->follow > 0 && rt_paint) {
                BYTE rgb[3];
                float as[3];
                rt_paint_at(i, s, t, rgb);
                rt_tone_curve((float)rgb[0] / 255.0f, (float)rgb[1] / 255.0f, (float)rgb[2] / 255.0f, rt_ctx.prof, as);
                lb_stronger(as);
                lb_painted_as(as, c);
            }
        }
        for (UINT q = 0; q < 3; ++q) lit[gy * RT_GRID + gx][q] = c[q];
        rt_track_tags[i * RT_GRID_VERTS + gy * RT_GRID + gx] = 0;
    }
    if (lm_road[i] < 0 && lb_now->photo > 0) { /* boards with holes in them, of the road's (lb_boards_stand): as the patches they stand on are, where they do */
        static const BYTE corner[4] = {0, RT_GRID - 1u, RT_GRID_VERTS - 1u, RT_GRID_VERTS - RT_GRID};
        float shift[4][3], m[3];
        for (UINT k = 0; k < 4; ++k) for (UINT q = 0; q < 3; ++q) shift[k][q] = 0;
        for (UINT k = 0; k < 4; ++k) if (lb_stand_on(p[k], 40.0f, m)) for (UINT q = 0; q < 3; ++q) shift[k][q] = m[q] - lit[corner[k]][q];
        for (UINT gy = 0; gy < RT_GRID; ++gy) for (UINT gx = 0; gx < RT_GRID; ++gx) {
            float s = (float)gx / (float)RT_SUB, t = (float)gy / (float)RT_SUB, w[4] = {(1 - s) * (1 - t), s * (1 - t), s * t, (1 - s) * t};
            for (UINT q = 0; q < 3; ++q) for (UINT k = 0; k < 4; ++k) lit[gy * RT_GRID + gx][q] += shift[k][q] * w[k];
        }
    }
    for (UINT k = 0; k < RT_GRID_VERTS; ++k) grid[k] = 0xff000000u | (DWORD)(light_clamp(lit[k][0], 0, 1) * 255.0f + 0.5f) << 16 | (DWORD)(light_clamp(lit[k][1], 0, 1) * 255.0f + 0.5f) << 8 | (DWORD)(light_clamp(lit[k][2], 0, 1) * 255.0f + 0.5f);
    rt_track_level[i] = rt_classify_face_level(i);
}
static void lb_write_road(UINT i, void *arg) {
    (void)arg;
    const LmFace *f = lm_faces + lm_scene_faces + i;
    UINT face = f->v[0], cells = 1u << rt_track_level[face], step = RT_SUB / cells;
    const DWORD *grid = rt_track_colors + face * RT_GRID_VERTS;
    static const BYTE bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    for (int y = -1; y <= (int)f->h; ++y) for (int x = -1; x <= (int)f->w; ++x) {
        UINT sx = x < 0 ? 0 : (x >= f->w ? f->w - 1u : (UINT)x), sy = y < 0 ? 0 : (y >= f->h ? f->h - 1u : (UINT)y);
        const float *c = lm_lit + ((UINT)f->at + sy * f->w + sx) * 3u;
        float gx = (float)sx / (float)(f->w - 1u) * (float)cells, gy = (float)sy / (float)(f->h - 1u) * (float)cells;
        UINT cx = (UINT)gx, cy = (UINT)gy;
        if (cx >= cells) cx = cells - 1u;
        if (cy >= cells) cy = cells - 1u;
        float fx = gx - (float)cx, fy = gy - (float)cy, w[4];
        if (fx >= fy) { w[0] = 1 - fx; w[1] = fx - fy; w[2] = fy; w[3] = 0; } else { w[0] = 1 - fy; w[1] = 0; w[2] = fx; w[3] = fy - fx; }
        DWORD g[4] = {grid[(cy * RT_GRID + cx) * step], grid[(cy * RT_GRID + cx + 1) * step], grid[((cy + 1) * RT_GRID + cx + 1) * step], grid[((cy + 1) * RT_GRID + cx) * step]};
        BYTE *out = lm_pixels + ((UINT)(f->y + y) * LM_WIDE + (UINT)(f->x + x)) * 4u;
        float grain = ((float)bayer[(sy & 3u) * 4u + (sx & 3u)] + 0.5f) / 16.0f;
        for (UINT q = 0; q < 3; ++q) {
            float base = 0;
            for (UINT k = 0; k < 4; ++k) base += w[k] * (float)((g[k] >> (16 - q * 8)) & 255);
            float r = c[q] * 255.0f / (base < 1.0f ? 2.0f : 2.0f * base) * 255.0f + grain;
            out[2u - q] = (BYTE)(r < 0 ? 0 : (r > 255.0f ? 255.0f : r));
        }
        out[3] = 255;
    }
}
/* --- All of it --- */
static BOOL lb_pools(void) {
    if (!lb_light) lb_light = (LbLight *)rt_valloc(LB_LIGHTS * sizeof(LbLight));
    if (!lb_tri_face) lb_tri_face = (int *)rt_valloc(RT_MAX_TRIS * sizeof(int));
    if (!lb_tri_turn) lb_tri_turn = (BYTE *)rt_valloc(RT_MAX_TRIS);
    if (!lb_tri_albedo) lb_tri_albedo = (float (*)[3])rt_valloc(RT_MAX_TRIS * 12u);
    if (!lb_tri_dir) lb_tri_dir = (float (*)[3])rt_valloc(RT_MAX_TRIS * 12u);
    if (!lb_tri_ind) lb_tri_ind = (float (*)[3])rt_valloc(RT_MAX_TRIS * 12u);
    if (!lb_tri_was) lb_tri_was = (float (*)[3])rt_valloc(RT_MAX_TRIS * 12u);
    return lb_light && lb_tri_face && lb_tri_turn && lb_tri_albedo && lb_tri_dir && lb_tri_ind && lb_tri_was;
}
/* --- For what moves --- the lamps that tell at each place along the road. */
#define LB_PLACE 20u
#define LB_PLACES 512u
static WORD lb_place[LB_PLACES][LB_PLACE];
static BYTE lb_place_count[LB_PLACES];
static RtVec3 lb_place_at[LB_PLACES];
static UINT lb_places;
static void lb_find_places(void) {
    UINT step = rt_road_count / LB_PLACES + 1u;
    lb_places = 0;
    for (UINT r = 0; r < rt_road_count && lb_places < LB_PLACES; r += step) {
        UINT n = 0, at = lb_places++;
        float most[LB_PLACE];
        RtVec3 p = rv3_add(rt_road_ctrs[r], rv3(0, 320.0f, 0));
        lb_place_at[at] = p;
        for (UINT i = 0; i < lb_lights; ++i) {
            const LbLight *l = lb_light + i;
            RtVec3 d = rv3_sub(p, l->at);
            float d2 = rv3_dot(d, d), away, e;
            if (l->hung == 2 || d2 > 9000.0f * 9000.0f) continue;
            away = d2 > 1.0f ? rv3_dot(l->n, d) / light_sqrt(d2) : 1.0f;
            e = (l->omni + (1.0f - l->omni) * (away > 0 ? away : 0)) / (d2 + l->size * l->size) * (l->rgb[0] + l->rgb[1] + l->rgb[2]);
            if (e < 0.012f) continue;
            UINT k = n < LB_PLACE ? n++ : LB_PLACE;
            if (k == LB_PLACE) {
                k = 0;
                for (UINT x = 1; x < LB_PLACE; ++x) if (most[x] < most[k]) k = x;
                if (most[k] >= e) continue;
            }
            most[k] = e; lb_place[at][k] = (WORD)i;
        }
        lb_place_count[at] = (BYTE)n;
    }
}
static UINT lb_near_lamps(RtVec3 probe, UINT max_nl, RtVec3 *nl_dir, float (*nl_rgb)[3]) {
    UINT best = 0, n = 0;
    float near2 = 1e30f, most[6];
    for (UINT i = 0; i < lb_places; ++i) {
        RtVec3 d = rv3_sub(lb_place_at[i], probe);
        float d2 = rv3_dot(d, d);
        if (d2 < near2) { near2 = d2; best = i; }
    }
    for (UINT k = 0; lb_places && k < lb_place_count[best]; ++k) {
        const LbLight *l = lb_light + lb_place[best][k];
        RtVec3 to = rv3_sub(l->at, probe);
        float d2 = rv3_dot(to, to), dist = light_sqrt(d2), away, e, top = lb_top(l->rgb);
        if (dist < 10.0f) continue;
        away = -rv3_dot(l->n, to) / dist;
        e = lb_reached(l, dist) * (l->omni + (1.0f - l->omni) * (away > 0 ? away : 0)) / (d2 + l->size * l->size);
        if (e * top < 0.02f) continue;
        UINT at = n;
        if (n == max_nl) {
            at = 0;
            for (UINT x = 1; x < max_nl; ++x) if (most[x] < most[at]) at = x;
            if (most[at] >= e * top) continue;
        }
        RtVec3 d = rv3_mul(to, 1.0f / dist);
        if (rt_bvh_occluded(probe, d, 70.0f, dist > 160.0f ? dist - 160.0f : dist)) continue;
        if (at == n) ++n;
        most[at] = e * top; nl_dir[at] = d;
        float bent = 1.0f / (1.0f + 0.35f * e * top);
        for (UINT q = 0; q < 3; ++q) nl_rgb[at][q] = l->rgb[q] * e * bent;
    }
    return n;
}
static BOOL lb_listed(UINT slot) { /* is its light listed? */
    lb_load();
    return lb_read && slot < SCENE_TRACK_SLOTS && lb_track[slot].listed;
}
static BOOL lb_wanted(const SceneTrackProfile *p, UINT slot) {
    lb_valid = FALSE;
    if (p->rt_scene_light <= 0 || !*(void **)(game + 0xc8d10) || !rt_road_count || !distance_active) return FALSE;
    lb_load();
    mat_load();
    return lb_read && mat_rects && slot < SCENE_TRACK_SLOTS && lb_track[slot].listed;
}
static void lb_map_triangles(void) {
    /* A patch's triangles are known by their object and the three corners. */
    UINT size = 65536u;
    int *head = (int *)rt_valloc((size + LM_FACES * 2u) * sizeof(int)), *next = head + size;
    for (UINT t = 0; t < rt_tri_count; ++t) {
        lb_tri_face[t] = -1; lb_tri_turn[t] = 0;
        if (rt_tri_source[t].face != 0xffffffffu) {
            if (t && rt_tri_source[t - 1].face == rt_tri_source[t].face) lb_tri_turn[t] = 1;
            lb_tri_face[t] = lm_road[rt_tri_source[t].face];
        }
    }
    if (!head) return;
    for (UINT i = 0; i < size; ++i) head[i] = -1;
    for (UINT i = 0; i < lm_scene_faces; ++i) {
        const LmFace *f = lm_faces + i;
        for (UINT h = 0; h < (f->corners == 4 ? 2u : 1u); ++h) {
            UINT sum = h ? (UINT)f->v[1] + f->v[2] + f->v[3] : (UINT)f->v[0] + f->v[1] + f->v[2], at = rt_hash(sum * 2048u + f->object) & (size - 1u);
            next[i * 2 + h] = head[at]; head[at] = (int)(i * 2 + h);
        }
    }
    for (UINT t = 0; t < rt_tri_count; ++t) {
        const RtTriSource *s = rt_tri_source + t;
        if (s->face != 0xffffffffu) continue;
        for (int j = head[rt_hash(((UINT)s->a + s->b + s->c) * 2048u + s->object) & (size - 1u)]; j >= 0; j = next[j]) {
            const LmFace *f = lm_faces + j / 2;
            UINT met = 0;
            for (UINT k = 0; k < f->corners; ++k) met += f->v[k] == s->a || f->v[k] == s->b || f->v[k] == s->c;
            if (f->object == s->object && met == 3) { lb_tri_face[t] = j / 2; break; }
        }
    }
    VirtualFree(head, 0, MEM_RELEASE);
}
static void lb_face_mean(UINT t, void *arg) { /* what comes straight to a triangle, from its patch */
    (void)arg;
    if (lb_tri_face[t] < 0) return;
    const LmFace *f = lm_faces + lb_tri_face[t];
    float sum[3] = {0, 0, 0}, n = 0;
    const float *d = lb_dir + (UINT)f->at * 3u;
    for (UINT y = 0; y < f->h; ++y) for (UINT x = 0; x < f->w; ++x, d += 3) {
        for (UINT q = 0; q < 3; ++q) sum[q] += d[q];
        n += 1.0f;
    }
    for (UINT q = 0; q < 3; ++q) lb_tri_dir[t][q] = sum[q] / n;
}
/* --- Kept --- A track's light takes a while to work out well, so it is worked out once and
 * kept beside lights.txt: light\\nrace05.png is the patches, light\\nrace05.light says whose
 * each is and has the lamps. A face is known by where its corners lie, so the order the game
 * has its faces in is of no matter; what is not there is worked out as the level loads. */
#define LB_MAGIC 0x334c4f57u
typedef struct LbKept { DWORD magic, patches, lamps, hung, wide, high; float sky[3], horizon[3], sun[3]; } LbKept;
static BYTE *lb_kept, *lb_kept_pixels;
static UINT lb_found, lb_missed;
static const LbPatch *lb_patch;
static int *lb_patch_head, *lb_patch_next;
static float lb_kept_light[256];
#define LB_CELLS 16384u
static UINT lb_cell(int x, int y, int z) { return rt_hash((DWORD)x * 73856093u ^ (DWORD)y * 19349663u ^ (DWORD)z * 83492791u) & (LB_CELLS - 1u); }
static int lb_floor(float v) { int i = (int)v; return v < (float)i ? i - 1 : i; }
static void lb_corner(const LbPatch *k, UINT c, float *p) { for (UINT q = 0; q < 3; ++q) p[q] = (float)(k->p[q] + (c ? k->d[c - 1][q] : 0)); }
static BOOL lb_kept_path(UINT slot, const WCHAR *end, WCHAR *path) {
    WCHAR name[40];
    static const WCHAR head[] = L"light\\nrace";
    UINT n = 0;
    for (; head[n]; ++n) name[n] = head[n];
    name[n++] = (WCHAR)(L'0' + slot / 10u % 10u); name[n++] = (WCHAR)(L'0' + slot % 10u);
    while ((name[n] = *end++)) ++n;
    return lb_beside(name, path);
}
static void lb_kept_free(void) {
    if (lb_form_kept) VirtualFree(lb_form_kept, 0, MEM_RELEASE);
    lb_form_kept = 0;
    if (lb_kept) VirtualFree(lb_kept, 0, MEM_RELEASE);
    if (lb_kept_pixels) VirtualFree(lb_kept_pixels, 0, MEM_RELEASE);
    if (lb_patch_head) VirtualFree(lb_patch_head, 0, MEM_RELEASE);
    lb_kept = lb_kept_pixels = 0; lb_patch_head = lb_patch_next = 0; lb_patch = 0;
}
static BOOL lb_kept_load(UINT slot) {
    WCHAR path[MAX_PATH];
    lb_kept_free();
    if (!lb_kept_path(slot, L".light", path)) return FALSE;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    LARGE_INTEGER size;
    DWORD got = 0;
    if (GetFileSizeEx(f, &size) && size.QuadPart >= (LONGLONG)sizeof(LbKept) && size.QuadPart < 8 * 1024 * 1024) {
        lb_kept = (BYTE *)rt_valloc((UINT)size.QuadPart);
        if (lb_kept && (!ReadFile(f, lb_kept, (DWORD)size.QuadPart, &got, 0) || got != size.QuadPart)) got = 0;
    }
    CloseHandle(f);
    const LbKept *k = (const LbKept *)lb_kept;
    if (!got || k->magic != LB_MAGIC || k->patches > LM_FACES || k->lamps > LB_LIGHTS || k->hung > k->lamps || got != sizeof(LbKept) + k->patches * sizeof(LbPatch) + k->lamps * sizeof(LbLight) ||
        !lb_kept_path(slot, L".png", path) || !(lb_kept_pixels = read_art_png(path, &lb_kept_wide, &lb_kept_high)) || lb_kept_wide != k->wide || lb_kept_high != k->high) { lb_kept_free(); return FALSE; }
    lb_patch = (const LbPatch *)(lb_kept + sizeof(LbKept));
    lb_patch_head = (int *)rt_valloc((LB_CELLS + k->patches) * sizeof(int));
    if (!lb_patch_head) { lb_kept_free(); return FALSE; }
    lb_patch_next = lb_patch_head + LB_CELLS;
    for (UINT i = 0; i < LB_CELLS; ++i) lb_patch_head[i] = -1;
    for (UINT i = 0; i < k->patches; ++i) {
        const LbPatch *q = lb_patch + i;
        float mid[3] = {0, 0, 0}, p[3];
        if (q->w < 2 || q->h < 2 || q->x + q->w > k->wide || q->y + q->h > k->high || q->corners < 3 || q->corners > 4) { lb_kept_free(); return FALSE; }
        for (UINT c = 0; c < q->corners; ++c) { lb_corner(q, c, p); for (UINT x = 0; x < 3; ++x) mid[x] += p[x] / (float)q->corners; }
        UINT at = lb_cell(lb_floor(mid[0] / 64.0f), lb_floor(mid[1] / 64.0f), lb_floor(mid[2] / 64.0f));
        lb_patch_next[i] = lb_patch_head[at]; lb_patch_head[at] = (int)i;
    }
    lb_lights = k->lamps; lb_hung = k->hung;
    copy((BYTE *)lb_light, (const BYTE *)(lb_patch + k->patches), k->lamps * sizeof(LbLight));
    for (UINT q = 0; q < 3; ++q) { lb_sky[q] = k->sky[q]; lb_horizon[q] = k->horizon[q]; lb_sun[q] = k->sun[q]; }
    for (UINT i = 0; i < 256; ++i) { float x = light_clamp(light_pow((float)i / 255.0f, 2.2f), 0, 0.985f); lb_kept_light[i] = x / (1.0f - x); }
    return TRUE;
}
/* A face's patch among those kept, and which corner of it each corner is. */
static const LbPatch *lb_patch_of(const LmFace *f, BYTE *turn) {
    float mid[3] = {0, 0, 0}, p[4][3];
    for (UINT c = 0; c < f->corners; ++c) for (UINT q = 0; q < 3; ++q) mid[q] += (p[c][q] = rv3_at(f->p[c], q)) / (float)f->corners;
    int cx = lb_floor(mid[0] / 64.0f - 0.5f), cy = lb_floor(mid[1] / 64.0f - 0.5f), cz = lb_floor(mid[2] / 64.0f - 0.5f);
    for (UINT n = 0; n < 8; ++n) for (int i = lb_patch_head[lb_cell(cx + (int)(n & 1), cy + (int)(n >> 1 & 1), cz + (int)(n >> 2))]; i >= 0; i = lb_patch_next[i]) {
        const LbPatch *k = lb_patch + i;
        UINT used = 0;
        if (k->corners != f->corners || k->road != (f->object == 0xffff)) continue;
        for (UINT c = 0; c < f->corners; ++c) {
            UINT o = 0;
            for (; o < k->corners; ++o) {
                float w[3];
                lb_corner(k, o, w);
                if (!(used >> o & 1) && rt_fabs(w[0] - p[c][0]) < 3.0f && rt_fabs(w[1] - p[c][1]) < 3.0f && rt_fabs(w[2] - p[c][2]) < 3.0f) break;
            }
            if (o == k->corners) break;
            used |= 1u << o; turn[c] = (BYTE)o;
        }
        UINT all = (1u << k->corners) - 1u;
        if (used == all) return k;
    }
    return 0;
}
/* What is kept, between two of its levels. */
static float lb_kept_at(float v) {
    v = light_clamp(v, 0, 255.0f);
    UINT i = (UINT)v;
    if (i > 254u) i = 254u;
    return lb_kept_light[i] + (lb_kept_light[i + 1u] - lb_kept_light[i]) * (v - (float)i);
}
/* Four of `n` texels about `at`, by a cubic through them; past the ends, straight on. */
static void lb_cubic(float at, int n, int *from, float *w) {
    int i = (int)at;
    if (i > n - 2) i = n - 2;
    float x = at - (float)i;
    w[0] = x * (-0.5f + x * (1.0f - 0.5f * x));
    w[1] = 1.0f + x * x * (-2.5f + 1.5f * x);
    w[2] = x * (0.5f + x * (2.0f - 1.5f * x));
    w[3] = x * x * (-0.5f + 0.5f * x);
    if (i == 0) { w[1] += 2.0f * w[0]; w[2] -= w[0]; w[0] = 0; }
    if (i == n - 2) { w[2] += 2.0f * w[3]; w[1] -= w[3]; w[3] = 0; }
    *from = i;
}
static void lb_face_kept(UINT i, void *arg) {
    (void)arg;
    const LmFace *f = lm_faces + i;
    BYTE turn[4] = {0, 1, 2, 3};
    const LbPatch *k = lb_patch_of(f, turn);
    float *out = lm_lit + (UINT)f->at * 3u;
    if (!k) { out[0] = -1.0f; return; }
    BOOL same = k->w == f->w && k->h == f->h && turn[0] == 0 && turn[1] == 1 && turn[2] == 2;
    for (UINT y = 0; y < f->h; ++y) for (UINT x = 0; x < f->w; ++x, out += 3) {
        const BYTE *base = lb_kept_pixels + ((UINT)k->y * lb_kept_wide + k->x) * 4u;
        if (same) {
            const BYTE *c = base + (y * lb_kept_wide + x) * 4u;
            for (UINT q = 0; q < 3; ++q) out[q] = lb_kept_light[c[2 - q]];
            continue;
        }
        float a = (float)x / (float)(f->w - 1u), b = (float)y / (float)(f->h - 1u), w[4] = {0, 0, 0, 0}, s = 0, t = 0;
        if (f->corners == 4 && a + b > 1.0f) { w[1] = 1.0f - b; w[2] = 1.0f - a; w[3] = a + b - 1.0f; }
        else {
            if (a + b > 1.0f) { float over = 0.5f * (a + b - 1.0f); a -= over; b -= over; }
            w[0] = 1.0f - a - b; w[1] = a; w[2] = b;
        }
        for (UINT c = 0; c < f->corners; ++c) { s += w[c] * (float)(turn[c] & 1); t += w[c] * (float)(turn[c] >> 1); }
        float at[2] = {light_clamp(s, 0, 1) * (float)(k->w - 1u), light_clamp(t, 0, 1) * (float)(k->h - 1u)}, by[2][4];
        int from[2], size[2] = {k->w, k->h};
        for (UINT d = 0; d < 2; ++d) lb_cubic(at[d], size[d], from + d, by[d]);
        for (UINT q = 0; q < 3; ++q) { /* as it is kept, which is as it is seen */
            float sum = 0;
            for (int n = 0; n < 4; ++n) for (int m = 0; m < 4; ++m) {
                float w2 = by[0][m] * by[1][n];
                if (w2 != 0) sum += w2 * (float)base[((from[1] - 1 + n) * (int)lb_kept_wide + from[0] - 1 + m) * 4 + 2 - (int)q];
            }
            out[q] = lb_kept_at(sum);
        }
    }
}
static void lb_tri_kept(UINT t, void *arg) { /* all that falls on a triangle, from its patch */
    (void)arg;
    float sum[3] = {0, 0, 0}, n = 0;
    if (lb_tri_face[t] >= 0) {
        const LmFace *f = lm_faces + lb_tri_face[t];
        const float *d = lm_lit + (UINT)f->at * 3u;
        if (d[0] >= 0) for (UINT k = 0; k < (UINT)f->w * f->h; ++k, d += 3) { for (UINT q = 0; q < 3; ++q) sum[q] += d[q]; n += 1.0f; }
    }
    if (n > 0) for (UINT q = 0; q < 3; ++q) lb_tri_dir[t][q] = sum[q] / n;
    else lb_tri_straight(t, 0);
    for (UINT q = 0; q < 3; ++q) lb_tri_ind[t][q] = 0;
}
static void lb_face_missed(UINT i, void *arg) {
    (void)arg;
    if (lm_lit[(UINT)lm_faces[i].at * 3u] >= 0) return;
    lb_face_straight(i, 0);
    lb_face_gather(i, 0);
    InterlockedIncrement((volatile LONG *)&lb_missed);
}
#ifdef LB_SAVE
static int lb_round(float v) { return lb_floor(v + 0.5f); }
static void lb_save(UINT slot) {
    WCHAR path[MAX_PATH];
    static LbPatch patch[LM_FACES];
    LbKept k;
    DWORD wrote;
    rt_zero(&k, sizeof(k));
    k.magic = LB_MAGIC; k.patches = lm_face_count; k.lamps = lb_lights; k.hung = lb_hung; k.wide = LM_WIDE; k.high = lm_high;
    for (UINT q = 0; q < 3; ++q) { k.sky[q] = lb_sky[q]; k.horizon[q] = lb_horizon[q]; k.sun[q] = lb_sun[q]; }
    for (UINT i = 0; i < lm_face_count; ++i) {
        const LmFace *f = lm_faces + i;
        LbPatch *q = patch + i;
        rt_zero(q, sizeof(*q));
        q->x = f->x; q->y = f->y; q->w = (BYTE)f->w; q->h = (BYTE)f->h; q->corners = f->corners; q->road = f->object == 0xffff;
        for (UINT c = 0; c < 3; ++c) q->p[c] = lb_round(rv3_at(f->p[0], c));
        for (UINT n = 1; n < f->corners; ++n) for (UINT c = 0; c < 3; ++c) q->d[n - 1][c] = (SHORT)(lb_round(rv3_at(f->p[n], c)) - q->p[c]);
        for (UINT y = 0; y < f->h; ++y) for (UINT x = 0; x < f->w; ++x) {
            const float *e = lm_lit + ((UINT)f->at + y * f->w + x) * 3u;
            BYTE *o = lm_pixels + ((UINT)(f->y + y) * LM_WIDE + f->x + x) * 4u;
            float grain = (float)(rt_hash((f->y + y) * 4096u + f->x + x) & 255u) / 256.0f;
            for (UINT c = 0; c < 3; ++c) o[2 - c] = (BYTE)light_clamp(light_pow(e[c] / (e[c] + 1.0f), 1.0f / 2.2f) * 255.0f + 0.25f + 0.5f * grain, 0, 255.0f);
            o[3] = 255;
        }
    }
    if (!lb_kept_path(slot, L".light", path)) return;
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return;
    WriteFile(f, &k, sizeof(k), &wrote, 0);
    WriteFile(f, patch, lm_face_count * sizeof(LbPatch), &wrote, 0);
    WriteFile(f, lb_light, lb_lights * sizeof(LbLight), &wrote, 0);
    CloseHandle(f);
    if (!lb_kept_path(slot, L".raw", path)) return;
    f = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return;
    WriteFile(f, lm_pixels, LM_WIDE * lm_high * 4u, &wrote, 0);
    CloseHandle(f);
}
static void lb_form_save(UINT slot) {
    WCHAR path[MAX_PATH];
    DWORD wrote;
    UINT kept = 0;
    BYTE *page = (BYTE *)rt_valloc(lb_kept_wide * lb_kept_high * 4u);
    if (!page) return;
    for (UINT i = 0; i < lb_kept_wide * lb_kept_high; ++i) { page[i * 4] = page[i * 4 + 1] = page[i * 4 + 2] = 128; page[i * 4 + 3] = 255; }
    for (UINT i = 0; i < lm_face_count; ++i) {
        const LmFace *f = lm_faces + i;
        BYTE turn[4] = {0, 1, 2, 3};
        const LbPatch *k = lb_patch_of(f, turn);
        if (!k || k->w != f->w || k->h != f->h || turn[0] != 0 || turn[1] != 1 || turn[2] != 2) continue;
        ++kept;
        const float *mean = lb_form_mean + (f->object == 0xffff ? 2 : 0);
        for (UINT y = 0; y < f->h; ++y) for (UINT x = 0; x < f->w; ++x) {
            float hue[3], inside, l = lb_ln(lb_form_at(f, x, y, hue, &inside)), grain = (float)(rt_hash((k->y + y) * 4096u + k->x + x) & 255u) / 256.0f;
            BYTE *o = page + ((k->y + y) * lb_kept_wide + k->x + x) * 4u;
            l -= mean[0] + (mean[1] - mean[0]) * inside;
            o[2] = (BYTE)light_clamp(128.0f + 40.0f * l + 0.25f + 0.5f * grain, 0, 255.0f);
            o[1] = (BYTE)light_clamp(hue[0] * 128.0f + 0.25f + 0.5f * grain, 0, 255.0f);
            o[0] = (BYTE)light_clamp(hue[2] * 128.0f + 0.25f + 0.5f * grain, 0, 255.0f);
        }
    }
    wo_render_event("light_form_faces", kept);
    wo_render_event("light_form_of", lm_face_count);
    if (lb_kept_path(slot, L"-form.raw", path)) {
        HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
        if (f != INVALID_HANDLE_VALUE) { WriteFile(f, page, lb_kept_wide * lb_kept_high * 4u, &wrote, 0); CloseHandle(f); }
    }
    VirtualFree(page, 0, MEM_RELEASE);
}
#endif
static void lb_pages_free(void) {
    for (UINT i = 0; i < SHIP_SLOTS; ++i) if (lb_page[i]) { VirtualFree(lb_page[i], 0, MEM_RELEASE); lb_page[i] = 0; }
}
/* A board's picture and the bars beside it are one board: where they meet they are as bright as
 * each other, whatever light they were baked in. Told of every level as it is lit, newly baked
 * or kept (and by the tests): bars that are not are a fault of the bake. */
#define LB_BAR_OFF 0.08f
static struct { UINT bars, off; float worst; int object; } lb_bars;
static BOOL lb_one_texel(const LitVertex *a, const LitVertex *b, const LitVertex *c) {
    return rt_fabs(a->u - b->u) + rt_fabs(a->v - b->v) + rt_fabs(a->u - c->u) + rt_fabs(a->v - c->v) <= 0.001f;
}
static float lb_corner_shown(UINT object, UINT first, UINT end, WORD v) { /* of the object's faces, or at its corners */
    for (UINT i = first; i < end; ++i) for (UINT k = 0; k < lm_faces[i].corners; ++k) if (lm_faces[i].v[k] == v) {
        const LmFace *f = lm_faces + i;
        const float *c = lm_lit + ((UINT)f->at + (k & 2 ? f->h - 1u : 0) * f->w + (k & 1 ? f->w - 1u : 0)) * 3u;
        return 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2];
    }
    DWORD c = rt_scn_objs[object].verts[v].color;
    return (0.299f * (float)(c >> 16 & 255) + 0.587f * (float)(c >> 8 & 255) + 0.114f * (float)(c & 255)) / 255.0f;
}
static void lb_check_bars(UINT sets) {
    UINT first = 0;
    lb_bars.bars = lb_bars.off = 0; lb_bars.worst = 0; lb_bars.object = -1;
    for (UINT oi = 0; oi < rt_scn_obj_count; ++oi) {
        const RtScnObjRef *ref = rt_scn_objs + oi;
        const ShadowList *lists = *(const ShadowList *const *)(ref->obj + 0x1c);
        UINT end = first;
        while (end < lm_scene_faces && lm_faces[end].object == oi) ++end;
        for (UINT s = 0; lists && s < sets; ++s) for (UINT i = 0; lb_page[s] && i < lists[s].count && lists[s].triangles && lists[s].count <= 4096; ++i) {
            const ShadowTriangle *q = lists[s].triangles + i;
            const WORD a[3] = {q->a, q->b, q->c};
            if (a[0] >= ref->vert_count || a[1] >= ref->vert_count || a[2] >= ref->vert_count || !lb_one_texel(ref->verts + a[0], ref->verts + a[1], ref->verts + a[2])) continue;
            const MatRect *pic = lb_picture(s, ref->verts[a[0]].u, ref->verts[a[0]].v);
            if (!pic) continue;
            const RtVec3 *w = rt_scn_world + ref->orig_offset;
            RtVec3 n = rv3_norm(rv3_cross(rv3_sub(w[a[1]], w[a[0]]), rv3_sub(w[a[2]], w[a[0]])));
            float mine = 0, theirs = 0;
            UINT met = 0;
            for (UINT j = 0; j < lists[s].count; ++j) { /* the pieces of its picture, flat with it */
                const ShadowTriangle *r = lists[s].triangles + j;
                const WORD b[3] = {r->a, r->b, r->c};
                if (b[0] >= ref->vert_count || b[1] >= ref->vert_count || b[2] >= ref->vert_count || lb_one_texel(ref->verts + b[0], ref->verts + b[1], ref->verts + b[2])) continue;
                if (lb_picture(s, (ref->verts[b[0]].u + ref->verts[b[1]].u + ref->verts[b[2]].u) / 3.0f, (ref->verts[b[0]].v + ref->verts[b[1]].v + ref->verts[b[2]].v) / 3.0f) != pic) continue;
                RtVec3 m = rv3_norm(rv3_cross(rv3_sub(w[b[1]], w[b[0]]), rv3_sub(w[b[2]], w[b[0]])));
                if (rv3_dot(n, m) < 0.999f || rt_fabs(rv3_dot(n, rv3_sub(w[b[0]], w[a[0]]))) > 12.0f) continue;
                for (UINT x = 0; x < 3; ++x) for (UINT y = 0; y < 3; ++y) if (lm_same_place(w[a[x]], w[b[y]])) {
                    mine += lb_corner_shown(oi, first, end, a[x]); theirs += lb_corner_shown(oi, first, end, b[y]); ++met;
                }
            }
            if (met < 2) continue;
            mine /= (float)met; theirs /= (float)met;
            float off = rt_fabs(mine - theirs) / ((mine > theirs ? mine : theirs) + 0.02f);
            ++lb_bars.bars;
            if (off > LB_BAR_OFF) ++lb_bars.off;
            if (off > lb_bars.worst) { lb_bars.worst = off; lb_bars.object = (int)oi; }
        }
        first = end;
    }
    wo_render_event("light_bars", lb_bars.bars);
    wo_render_event("light_bars_off", lb_bars.off);
    wo_render_event("light_bars_worst", (DWORD)(lb_bars.worst * 100.0f + 0.5f));
}
/* The backdrop is a picture on a ring round the world, and the same sun shines on it: what stands
 * away from the sun is lit from the front, what stands under it is seen from its shaded side, and
 * the sky is the brightest round the sun. 0: as it is. */
static BOOL lb_backdrop_lit(void) { return lb_valid && lb_now && lb_now->photo > 0 && rt_baked_valid; }
static float lb_backdrop_light(float x, float y, float z) { /* a place on it, as the game has its axes */
    float flat = light_sqrt(x * x + z * z), all = light_sqrt(x * x + y * y + z * z), sun = light_sqrt(rt_ctx.sun_dir.x * rt_ctx.sun_dir.x + rt_ctx.sun_dir.z * rt_ctx.sun_dir.z);
    if (all < 1e-6f || sun < 0.05f) return 1.0f;
    float toward = flat > 1e-6f ? (x * rt_ctx.sun_dir.x + z * rt_ctx.sun_dir.z) / (flat * sun) : 0, up = -y / all, front = 0.5f - 0.5f * toward;
    float land = 1.0f - light_smoothstep(0.17f, 0.52f, up), lit = 0.52f + 0.50f * front, sky = 0.90f + 0.20f * (1.0f - front) * (1.0f - front);
    return 1.0f + (sky + (lit - sky) * land - 1.0f) * light_clamp(lb_now->photo, 0, 1) * flat / all;
}
/* Where the sun (or the moon) is, as the game has its axes, and how much of a shadow it throws. */
static float lb_sun_spark(void) { return lb_now ? lb_now->spark : 0; }
static float ship_sun_share;
static BOOL ship_sun_dir(float *toward, float *share) {
    if (!lb_valid || !rt_baked_valid || !lb_now || ship_sun_share <= 0) return FALSE;
    toward[0] = rt_ctx.sun_dir.x; toward[1] = -rt_ctx.sun_dir.y; toward[2] = rt_ctx.sun_dir.z;
    *share = ship_sun_share;
    return TRUE;
}
static float ship_ease(float time); /* shadow_patch.c */
static float ship_sun_seen(int ship) { /* eased, from frame to frame */
    static DWORD at[15];
    const LONG *p = (const LONG *)(shadow_render_ships + ship * 240 + 0x40);
    if (at[ship] == ui_present_serial) return ship_sun[ship];
    float seen = 0;
    for (UINT k = 0; k < 4; ++k) {
        RtVec3 o = rv3((float)p[0] + (k & 1 ? 70.0f : -70.0f), -(float)p[1] + 30.0f, (float)p[2] + (k & 2 ? 70.0f : -70.0f));
        if (!rt_bvh_occluded(o, rt_ctx.sun_dir, 40.0f, 60000.0f)) seen += 0.25f;
    }
    ship_sun[ship] = ui_present_serial - at[ship] > 60u ? seen : ship_sun[ship] + (seen - ship_sun[ship]) * ship_ease(0.065f);
    at[ship] = ui_present_serial;
    return ship_sun[ship];
}
/* How far a point of a ship's shadow, on the plane the game lays it on, is under the road there,
 * along `up` (both as the game has its axes); none where the road is lower, and the plane is kept. */
static float ship_shadow_rise(const float *at, const float *up) {
    float t;
    int tri = -1;
    if (!rt_baked_valid || !rt_wide_count) return 0;
    RtVec3 u = rv3(up[0], -up[1], up[2]), p = rv3(at[0], -at[1], at[2]);
    RtVec3 from = rv3_add(p, rv3_mul(u, 400.0f)), down = rv3_mul(u, -1.0f);
    for (UINT k = 0; k < 3; ++k) {
        if (!rt_bvh_closest(from, down, 0, 800.0f, &t, &tri) || tri < 0) return 0;
        if (rt_tri_source[tri].face < rt_ctx.face_count) break; /* the road, not what is over it */
        from = rv3_add(from, rv3_mul(down, t + 4.0f));
        if (k == 2) return 0;
    }
    RtVec3 hit = rv3_add(from, rv3_mul(down, t));
    float rise = rv3_dot(rv3_sub(hit, p), u);
    return rise <= 0 ? 0 : (rise > 300.0f ? 300.0f : rise);
}
/* In place of the bakes of the corners and of lm_bake: the same patches, with this light. */
/* Whose faces the kept light has not: the first of them, by object, eight letters of each. */
static void lb_report_missed(void) {
    UINT last = 0xfffffffeu, told = 0;
    for (UINT i = 0; i < lm_face_count && told < 16; ++i) {
        const LmFace *f = lm_faces + i;
        if (lm_lit[(UINT)f->at * 3u] >= 0 || f->object == last) continue;
        last = f->object; ++told;
        wo_render_event("light_missed_object", last);
        if (last == 0xffff) continue;
        wo_render_event("light_missed_name", *(const DWORD *)rt_scn_objs[last].obj);
        wo_render_event("light_missed_name", *(const DWORD *)(rt_scn_objs[last].obj + 4));
    }
}
/* Light is kept as finely as it needs to be, but a lamp's own shape and its halo are made
 * when it is shown, texel by texel: what room the page has left goes to the patches with a
 * lamp in their picture, as much of it as they can have. No page is made larger for them. */
static void lb_fine_lamps(float scale) {
    static const float fine[7] = {4.0f, 3.0f, 2.5f, 2.0f, 1.75f, 1.5f, 1.25f};
    static BYTE lamps[LM_FACES];
    UINT high = 128, found = 0;
    while (high < lm_high) high *= 2;
    for (UINT i = 0; i < lm_face_count; ++i) {
        UINT slot;
        float uv[4][2];
        const LbSource *s = lb_face_source(lm_faces + i, &slot, uv);
        lamps[i] = s && s->how == 0 && !s->keeps; /* (those are a glow on bricks, and best soft) */
        found += lamps[i];
    }
    if (!found) return;
    lm_lamp_faces = lamps;
    for (UINT k = 0; k < 7; ++k) {
        lm_lamp_fine = fine[k];
        if (lm_place(scale) && lm_high <= high && lm_texels <= 2700000u) { wo_render_event("light_lamps_fine", (DWORD)(fine[k] * 100.0f)); lm_lamp_faces = 0; return; }
    }
    lm_lamp_faces = 0;
    lm_lamp_fine = 1.0f;
    lm_place(scale);
}
/* A board's bars are a texel of its picture: of its own colour, but often of a spot of it inside a
 * letter, which the picture drawn finer has another colour at. It is taken from a corner instead,
 * where all round it is that colour. */
static UINT lb_bars_torn; /* bars that are of more than a texel after it: none */
static BOOL lb_flat_at(UINT slot, float u, float v, const BYTE *as) {
    for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) {
        const BYTE *c;
        if (!lb_texel(slot, u + (float)x * (1.0f / 256.0f), v + (float)y * (1.0f / 256.0f), &c) || !c[3]) return FALSE;
        for (UINT b = 0; b < 3; ++b) if ((int)c[b] - (int)as[b] > 10 || (int)as[b] - (int)c[b] > 10) return FALSE;
    }
    return TRUE;
}
/* And the pictures stand in the middle: more was cut of their right sides than of their left. */
static void lb_bars_corner(UINT sets) {
    static BYTE by[4096]; /* what a point is of: 1 a picture, 2 a bar; 4 it has somewhere to go */
    static float to[4096][2];
    UINT moved = 0;
    lb_bars_torn = 0;
    for (UINT oi = 0; oi < rt_scn_obj_count; ++oi) {
        const RtScnObjRef *ref = rt_scn_objs + oi;
        const ShadowList *lists = *(const ShadowList *const *)(ref->obj + 0x1c);
        if (!lists || ref->vert_count > sizeof(by)) continue;
        for (UINT v = 0; v < ref->vert_count; ++v) by[v] = 0;
        for (UINT pass = 0; pass < 2; ++pass) for (UINT k = 0; k < sets && k < SHIP_SLOTS; ++k) for (UINT i = 0; lists[k].triangles && lists[k].count <= 4096 && i < lists[k].count; ++i) {
            const ShadowTriangle *q = lists[k].triangles + i;
            const WORD id[3] = {q->a, q->b, q->c};
            if (q->a >= ref->vert_count || q->b >= ref->vert_count || q->c >= ref->vert_count) continue;
            const LitVertex *c[3] = {ref->verts + q->a, ref->verts + q->b, ref->verts + q->c};
            BOOL bar = rt_fabs(c[1]->u - c[0]->u) + rt_fabs(c[1]->v - c[0]->v) + rt_fabs(c[2]->u - c[0]->u) + rt_fabs(c[2]->v - c[0]->v) < 0.001f;
            if (!pass) { for (UINT j = 0; j < 3; ++j) by[id[j]] |= bar ? 2u : 1u; continue; }
            const MatRect *r = lb_picture(k, (c[0]->u + c[1]->u + c[2]->u) * (1.0f / 3.0f), (c[0]->v + c[1]->v + c[2]->v) * (1.0f / 3.0f));
            if (!r || r->what != MAT_BOARD || r->w < 16 || r->h < 16) continue;
            if (!bar) {
                for (UINT j = 0; j < 3; ++j) {
                    float u = c[j]->u * 256.0f - (float)r->x, v = c[j]->v * 256.0f - (float)r->y;
                    if (by[id[j]] & 2u) continue; /* (a bar's as well) */
                    if (u > -0.5f && u < 2.5f) u = 1.76f; else if (u > (float)r->w - 2.5f && u < (float)r->w + 0.5f) u = (float)r->w - 1.76f; /* as the game cuts the right: no further out, where its neighbours show */
                    if (v > -0.5f && v < 2.5f) v = 1.0f; else if (v > (float)r->h - 2.5f && v < (float)r->h + 0.5f) v = (float)r->h - 1.0f;
                    to[id[j]][0] = ((float)r->x + u) * (1.0f / 256.0f); to[id[j]][1] = ((float)r->y + v) * (1.0f / 256.0f);
                    by[id[j]] |= 4u;
                }
                continue;
            }
            const BYTE *was;
            BOOL found = FALSE;
            float u = 0, v = 0;
            if ((by[q->a] | by[q->b] | by[q->c]) & 1u || !lb_texel(k, c[0]->u, c[0]->v, &was)) continue;
            for (UINT e = 0; e < 4 && !found; ++e) {
                u = ((float)r->x + (e & 1 ? (float)r->w - 3.5f : 3.5f)) * (1.0f / 256.0f); v = ((float)r->y + (e & 2 ? (float)r->h - 3.5f : 3.5f)) * (1.0f / 256.0f);
                found = lb_flat_at(k, u, v, was);
            }
            for (UINT j = 0; found && j < 3; ++j) { to[id[j]][0] = u; to[id[j]][1] = v; by[id[j]] |= 4u; }
            moved += found;
        }
        /* All of them together: a bar is two triangles, of points they share. */
        for (UINT v = 0; v < ref->vert_count; ++v) if (by[v] & 4u) { ref->verts[v].u = to[v][0]; ref->verts[v].v = to[v][1]; }
        /* And none is left half way. */
        for (UINT k = 0; k < sets && k < SHIP_SLOTS; ++k) for (UINT i = 0; lists[k].triangles && lists[k].count <= 4096 && i < lists[k].count; ++i) {
            const ShadowTriangle *q = lists[k].triangles + i;
            if (q->a >= ref->vert_count || q->b >= ref->vert_count || q->c >= ref->vert_count || !((by[q->a] & by[q->b] & by[q->c]) & 2u) || (by[q->a] | by[q->b] | by[q->c]) & 1u) continue;
            const LitVertex *c[3] = {ref->verts + q->a, ref->verts + q->b, ref->verts + q->c};
            if (rt_fabs(c[1]->u - c[0]->u) + rt_fabs(c[1]->v - c[0]->v) + rt_fabs(c[2]->u - c[0]->u) + rt_fabs(c[2]->v - c[0]->v) >= 0.001f) ++lb_bars_torn;
        }
    }
    wo_render_event("light_bars_corner", moved);
    wo_render_event("light_bars_torn", lb_bars_torn);
}
/* Two boards side by side are two objects, and their edges not quite at the same place: a line of
 * what is behind them. Such corners are brought together. */
#define LB_BOARD_POINTS 1024u
#define LB_GAP 40.0f
static void lb_boards_meet(UINT sets) {
    static struct { WORD object, v; } point[LB_BOARD_POINTS];
    UINT n = 0, met = 0;
    float most = 0;
    for (UINT oi = 0; oi < rt_scn_obj_count; ++oi) {
        const RtScnObjRef *ref = rt_scn_objs + oi;
        const ShadowList *lists = *(const ShadowList *const *)(ref->obj + 0x1c);
        if (!lists || ref->prop || ref->has_super || ref->vert_count > 4096) continue;
        for (UINT k = 0; k < sets && k < SHIP_SLOTS; ++k) for (UINT i = 0; lists[k].triangles && lists[k].count <= 4096 && i < lists[k].count; ++i) {
            const ShadowTriangle *q = lists[k].triangles + i;
            const WORD id[3] = {q->a, q->b, q->c};
            if (q->a >= ref->vert_count || q->b >= ref->vert_count || q->c >= ref->vert_count) continue;
            const LitVertex *c[3] = {ref->verts + q->a, ref->verts + q->b, ref->verts + q->c};
            const MatRect *r = lb_picture(k, (c[0]->u + c[1]->u + c[2]->u) * (1.0f / 3.0f), (c[0]->v + c[1]->v + c[2]->v) * (1.0f / 3.0f));
            if (!r || r->what != MAT_BOARD || r->w < 16) continue;
            for (UINT j = 0; j < 3; ++j) {
                UINT at = 0;
                while (at < n && (point[at].object != oi || point[at].v != id[j])) ++at;
                if (at == n && n < LB_BOARD_POINTS) { point[n].object = (WORD)oi; point[n++].v = id[j]; }
            }
        }
    }
    for (UINT i = 0; i < n; ++i) for (UINT j = i + 1u; j < n; ++j) {
        if (point[i].object == point[j].object) continue;
        const RtScnObjRef *a = rt_scn_objs + point[i].object, *b = rt_scn_objs + point[j].object;
        RtVec3 *to = rt_scn_world + a->orig_offset + point[i].v, *was = rt_scn_world + b->orig_offset + point[j].v, d = rv3_sub(*to, *was);
        float far_off = light_sqrt(rv3_dot(d, d));
        if (far_off < 0.02f || far_off > LB_GAP) continue;
        const float *m = b->baked_m;
        LitVertex *v = b->verts + point[j].v;
        float x = d.x * (1.0f / 4096.0f), y = -d.y * (1.0f / 4096.0f), z = d.z * (1.0f / 4096.0f);
        v->x += x * m[0] + y * m[1] + z * m[2]; v->y += x * m[4] + y * m[5] + z * m[6]; v->z += x * m[8] + y * m[9] + z * m[10];
        *was = *to;
        ++met;
        if (far_off > most) most = far_off;
    }
    wo_render_event("light_boards_meet", met);
    wo_render_event("light_boards_apart", (DWORD)(most * 10.0f));
}
/* The pads of the road, which are lit. */
static const LbSource *lb_pad_source(void) { static LbSource s; s.how = 0; s.lo = 96; s.power = 1; return &s; }
static BOOL lb_is_pad(const MatRect *r) { return r && materials[r->what].name[0] == 'p' && materials[r->what].name[1] == 'a' && materials[r->what].name[2] == 'd'; }
static void lb_note_pads(void) {
    for (UINT i = 0; i < rt_ctx.face_count; ++i) {
        const BYTE *f = rt_ctx.faces + i * 20;
        const WORD *v = (const WORD *)f;
        UINT slot;
        float uv[4][2], hue[3] = {0.5f, 0.5f, 0.5f};
        if (!lb_tile(f, &slot, uv) || !lb_is_pad(lb_picture(slot, 0.25f * (uv[0][0] + uv[1][0] + uv[2][0] + uv[3][0]), 0.25f * (uv[0][1] + uv[1][1] + uv[2][1] + uv[3][1])))) continue;
        for (UINT h = 0; h < 2; ++h) {
            RtVec3 p[3] = {rt_tr_verts[v[0]], rt_tr_verts[v[1 + h]], rt_tr_verts[v[2 + h]]};
            float w[3][2] = {{uv[0][0], uv[0][1]}, {uv[1 + h][0], uv[1 + h][1]}, {uv[2 + h][0], uv[2 + h][1]}};
            lb_note(p, lb_pad_source(), 1000.0f, hue, slot, (const float (*)[2])w);
        }
    }
}
/* Each page's lamps, in a page of their own: what of it glows. */
static void lb_lamp_pages(void) {
    static DWORD page[256 * 256];
    for (UINT slot = 0; slot < SHIP_SLOTS; ++slot) {
        if (!lb_lamp_wanted[slot] || !lb_page[slot]) continue;
        for (UINT i = 0; i < 256 * 256; ++i) page[i] = 0xff000000u;
        for (UINT i = 0; i < mat_rects; ++i) {
            const MatRect *r = mat_rect + i;
            if (r->sheet != lb_sheet || !ship_page_source[slot].known || r->page != ship_page_source[slot].page || track_page_slot(ship_page_source[slot].name) != r->sheet) continue;
            const LbSource *s = lb_source_of(r);
            if (!s && lb_is_pad(r)) s = lb_pad_source();
            if (!s || s->how == 2 || s->how == 4) continue;
            for (UINT y = r->y; y < (UINT)r->y + r->h && y < 256; ++y) for (UINT x = r->x; x < (UINT)r->x + r->w && x < 256; ++x) {
                const BYTE *c = lb_page[slot] + (y * 256u + x) * 4u;
                BYTE top = c[0] > c[1] ? c[0] : c[1];
                if (c[2] > top) top = c[2];
                float lit = !c[3] ? 0 : s->how == 1 ? 1.0f : light_smoothstep((float)s->lo * 0.86f, (float)s->lo, (float)top);
                page[y * 256u + x] = 0xff000000u | (DWORD)(lit * 255.0f + 0.5f) * 0x010101u;
            }
        }
        if (!ui_hd_upload((const BYTE *)page, 256, 256, lb_lamp_page + slot)) wo_render_event("light_lamp_page_error", slot);
    }
}
/* A board that is a screen is its own light: as bright as its picture is, with the bars beside
 * it (which are a texel of it). Boards of their own objects; the others are lit as walls are. */
static void lb_screens(UINT sets) {
    UINT made = 0;
    for (UINT oi = 0; oi < rt_scn_obj_count; ++oi) {
        const RtScnObjRef *ref = rt_scn_objs + oi;
        const ShadowList *lists = *(const ShadowList *const *)(ref->obj + 0x1c);
        if (!lists || !ref->is_sign || ref->prop || ref->is_translucent || ref->vert_count > 4096) continue;
        for (UINT k = 0; k < sets; ++k) for (UINT t = 0; lists[k].triangles && lists[k].count <= 4096 && t < lists[k].count; ++t) {
            const ShadowTriangle *q = lists[k].triangles + t;
            if (q->a >= ref->vert_count || q->b >= ref->vert_count || q->c >= ref->vert_count) continue;
            const WORD id[3] = {q->a, q->b, q->c};
            float u = 0, v = 0;
            for (UINT j = 0; j < 3; ++j) { u += ref->verts[id[j]].u * (1.0f / 3.0f); v += ref->verts[id[j]].v * (1.0f / 3.0f); }
            const LbSource *s = lb_source_of(lb_picture(k, u, v));
            if (!s || s->how != 1) continue;
            for (UINT j = 0; j < 3; ++j) {
                DWORD was = rt_scn_orig_rgb[ref->orig_offset + id[j]], to = was & 0xff000000u;
                to |= 0xffffffu; /* (all of it as bright: its bars are of it) */
                ref->verts[id[j]].color = to;
                ++made;
            }
        }
    }
    wo_render_event("light_screens", made);
}
static BOOL lb_bake(const SceneTrackProfile *p, UINT slot, UINT sets) {
    lm_forget();
    lb_valid = FALSE;
    if (!lm_pools() || !lb_pools()) return FALSE;
    if (!lb_rays.hemi) { lb_rays.hemi = 24; lb_rays.lamp = 3; lb_rays.sun = 8; }
    lm_profile = p;
    lb_now = lb_track + slot;
    lb_sheet = slot;
    lb_reach = 0; /* (what they are worth is told from all they light) */
    for (UINT i = 0; i < MAT_RECTS; ++i) lb_gain[i] = lb_bright[i] = 0;
    for (UINT i = 0; i < 256; ++i) lb_linear[i] = light_pow((float)i / 255.0f, 2.2f);
    for (UINT q = 0; q < 3; ++q) { lb_sky[q] = lb_now->sky[q]; lb_horizon[q] = lb_now->horizon[q]; lb_sun[q] = lb_now->sun[q]; }
    rt_paint_track(rt_ctx.faces, rt_ctx.face_count, (UINT)*(LONG *)*(BYTE **)(game + 0x65f794), TRUE);
    lb_own_light(sets);
    lm_round = light_clamp(lb_now->round, 0, 1);
    if (p->rt_board_gloss > 0) lb_boards_meet(sets);
    for (UINT i = 0; i < SHIP_SLOTS; ++i) if (!lb_page[i] && ship_page_source[i].known && track_page_slot(ship_page_source[i].name) == slot) lb_page[i] = hd_native_page(ship_page_source[i].name, ship_page_source[i].page, ship_page_source[i].pages, 256);
    if (!lm_layout(sets)) return FALSE; /* (the pages first: lm_natural looks at them) */
    if (p->rt_board_gloss > 0) lb_bars_corner(sets);
    lb_collect_road();
    lb_road_natural();
    lb_road_bends();
    float scale = 1.0f;
    UINT tries = 0;
    lm_lamp_fine = 1.0f;
    while (!lm_place(scale) || lm_texels > 2400000u) { scale *= 1.10f; if (++tries > 20) return FALSE; }
    if (!lb_anew && !lb_form_anew) lb_fine_lamps(scale); /* (to be kept: laid out as what is) */
    lb_map_triangles();
    ground_make();
    if (lb_now->photo > 0) { work_run(lb_road_open, 0, lm_face_count - lm_scene_faces, 16); lb_road_corners(); }
    lb_holed = FALSE;
    work_run(lb_tri_prepare, 0, rt_tri_count, 64);
    for (UINT t = 0; t < rt_tri_count; ++t) if (lb_tri_turn[t] & 2u) lb_holed = TRUE;
    lm_lit = (float *)rt_valloc(lm_texels * 3u * sizeof(float));
    UINT high = 128;
    while (high < lm_high) high *= 2;
    lm_high = high;
    lm_pixels = (BYTE *)rt_valloc(LM_WIDE * high * 4u);
    BOOL ok = lm_lit && lm_pixels, kept = ok && !lb_anew && lb_kept_load(slot);
    if (kept) {
        lb_missed = 0;
        work_run(lb_face_kept, 0, lm_face_count, 16);
        work_run(lb_tri_kept, 0, rt_tri_count, 16);
        UINT missing = 0;
        for (UINT i = 0; i < lm_face_count; ++i) if (lm_lit[(UINT)lm_faces[i].at * 3u] < 0) ++missing;
        if (missing) { /* (each tells what it lacks by what its fellows send) */
            lb_dir = (float *)rt_valloc(lm_texels * 3u * sizeof(float));
            ok = lb_dir != 0;
            for (UINT i = 0; ok && i < lm_texels * 3u; ++i) lb_dir[i] = lm_lit[i] < 0 ? 0 : lm_lit[i];
            if (ok) work_run(lb_face_missed, 0, lm_face_count, 1);
        }
        wo_render_event("light_kept", lm_face_count - lb_missed);
        wo_render_event("light_missed", lb_missed);
        if (lb_missed) lb_report_missed();
        if (lb_now->form > 0 && !lb_form_anew) { /* the light that shapes; without it, it is traced */
            WCHAR path[MAX_PATH];
            UINT wide = 0, high_ = 0;
            if (lb_kept_path(slot, L"-form.png", path) && (lb_form_kept = read_art_png(path, &wide, &high_)) != 0 && (wide != lb_kept_wide || high_ != lb_kept_high)) { VirtualFree(lb_form_kept, 0, MEM_RELEASE); lb_form_kept = 0; }
            wo_render_event("light_form_kept", lb_form_kept != 0);
        }
    } else if (ok && (lb_dir = (float *)rt_valloc(lm_texels * 3u * sizeof(float))) != 0) {
        lb_find_lamps(sets);
        wo_render_event("light_lamps", lb_lights);
        lb_rays.tri = 32;
        if (lb_now->hang > 0) lb_fit();
        wo_render_event("light_hung", lb_hung);
        lb_reach = lb_now->reach > 0 ? 1.0f / lb_now->reach : 0;
        work_run(lb_face_straight, 0, lm_face_count, 1);
        work_run(lb_tri_straight, 0, rt_tri_count, 16);
        work_run(lb_face_mean, 0, rt_tri_count, 16);
        lb_rays.tri = lb_rays.hemi < 64 ? 24u : 64u;
        lb_rounds(4);
        work_run(lb_face_gather, 0, lm_face_count, 1);
#ifdef LB_SAVE
        if (lb_anew) lb_save(slot);
#endif
    } else ok = FALSE;
    if (ok) {
        lb_lift_shown = lb_root(lb_now->lift, 1.0f / LB_GAMMA);
        lb_any_keeps = FALSE;
        for (UINT i = 0; i < lb_lights; ++i) if (lb_light[i].keeps) lb_any_keeps = TRUE;
        lb_mark_patched(sets);
        work_run(lb_vertex, 0, rt_scn_obj_count, 1);
        if (lb_now->follow > 0 && !lb_corners_ready()) ok = FALSE;
        lb_formed = 0;
        if (lb_now->form > 0) {
            work_run(lb_form_road, 0, lm_face_count - lm_scene_faces, 16);
            lb_form_corners();
            lb_formed = lb_form_kept ? 2u : (lb_form_make(p) ? 1u : 0u);
        }
#ifdef LB_SAVE
        if (lb_form_anew && lb_formed == 1 && lb_kept) lb_form_save(slot);
#endif
        lb_pads_find(p->rt_screens > 0);
        work_run(lb_face_show, 0, lm_face_count, 8);
        lb_round_seams();
        lm_sets = sets;
        lb_past_forget();
        lb_stand_make();
        for (UINT o = 0; o < rt_scn_obj_count; ++o) lb_boards_stand(o, 0); /* (one by one: they add to one list) */
        ground_forget();
        lb_kept_free();
        if (lm_work) { VirtualFree(lm_work, 0, MEM_RELEASE); lm_work = 0; }
        if (lb_about) { VirtualFree(lb_about, 0, MEM_RELEASE); lb_about = 0; }
        lm_sat_full = 0.30f + 0.14f * light_clamp(p->rt_sat, 0, 1) * (lb_now->outside > 0); lm_sat_half = 0.14f + 0.08f * light_clamp(p->rt_sat, 0, 1) * (lb_now->outside > 0);
        lm_build_verts();
        work_run(lm_write_face, 0, lm_scene_faces, 8);
        work_run(lb_road_grid, 0, rt_ctx.face_count, 4);
        lb_stand_forget();
        work_run(lb_write_road, 0, lm_face_count - lm_scene_faces, 8);
        for (UINT t = 0; t < rt_tri_count; ++t) for (UINT q = 0; q < 3; ++q) rt_tri_emit[t * 3 + q] = 0.45f * (lb_tri_dir[t][q] + lb_tri_ind[t][q]) / (1.0f + 0.45f * (lb_tri_dir[t][q] + lb_tri_ind[t][q]));
        ui_hd_release(&lm_spare);
        lm_spare = lm_page;
        lm_spare_serial = ui_present_serial;
        rt_zero(&lm_page, sizeof(lm_page));
        ok = ui_hd_upload(lm_pixels, LM_WIDE, high, &lm_page);
        if (ok) { lm_handle = lm_page.handle; lm_device = *(void **)(game + 0xc8d10); }
    }
    lb_kept_free();
    if (lb_dir) { VirtualFree(lb_dir, 0, MEM_RELEASE); lb_dir = 0; }
    lb_reach = lb_now->reach > 0 ? 1.0f / lb_now->reach : 0;
    if (ok) lb_find_places();
    { float s = lb_sun[0] + lb_sun[1] + lb_sun[2]; ship_sun_share = ok && lb_now->outside > 0 ? (lb_by_day() ? 1.0f : light_clamp(s * 0.45f, 0, 0.6f)) : 0; }
    if (ok) lb_check_bars(sets);
    if (ok && p->rt_screens > 0) lb_screens(sets);
    lb_emits = 0;
    if (!lb_emit) lb_emit = (LbEmit *)rt_valloc(LB_EMITS * sizeof(LbEmit));
    for (UINT i = 0; i < SHIP_SLOTS; ++i) { ui_hd_release(lb_lamp_page + i); lb_lamp_wanted[i] = FALSE; }
    ++lb_lamp_serial;
    if (ok && lb_emit && p->rt_bloom > 0) { lb_noting = TRUE; lb_find_lamps(sets); lb_note_pads(); lb_noting = FALSE; lb_lamp_pages(); wo_render_event("light_emits", lb_emits); }
    lb_valid = ok;
    if (ok) ref_bake(p);
    if (lm_lit) VirtualFree(lm_lit, 0, MEM_RELEASE);
    if (lm_pixels) VirtualFree(lm_pixels, 0, MEM_RELEASE);
    lm_lit = 0; lm_pixels = 0;
    lb_pages_free();
    lm_valid = ok;
    wo_render_event("scene_light_texels", lm_texels);
    wo_render_event("scene_light_faces", lm_face_count);
    wo_render_event("scene_light", ok);
    return ok;
}
