/* What moves beside the ships is made as they are: the hovering cameras, the airship and
 * the trains, turning signs and fans, the droids, missiles and mines. Their
 * metal faces go through the ships' own pages, probes and lamps (ship_metal.c); lamps,
 * boards, what is cut out and what is no metal stay as they were. */
#define PROP_FAR 140000.0f /* as far as they are drawn: what is made of metal only when it is near is seen to turn into it */
#define PROP_MOST 20u /* in a frame: the first that are drawn, and may be seen */
static struct { const BYTE *object, *skel; DWORD used; } prop_slot[PROP_SLOTS];
static DWORD prop_frame;
static UINT prop_drawn;

static BOOL prop_page(const char *name, UINT page) {
    if (startup_name(name, "menuhf.tga")) return page < 2; /* the droids */
    UINT sheet = track_page_slot(name);
    mat_load();
    return sheet && page < 32 && (prop_sheet[sheet] >> page & 1u);
}
/* Its metal, as it is loaded: no finer than it needs to be. */
static void prop_page_build(UINT slot, const BYTE *pixels, UINT width) {
    UINT step = width > 512 ? width / 512u : 1u, size = width / step;
    if (step == 1) { ship_metal_build(slot, SHIP_NO_PAINT, pixels, width); return; }
    BYTE *small = (BYTE *)rt_valloc(size * size * 4u);
    if (!small) return;
    for (UINT y = 0; y < size; ++y) for (UINT x = 0; x < size; ++x) for (UINT q = 0; q < 4; ++q) {
        UINT sum = 0;
        for (UINT j = 0; j < step; ++j) for (UINT i = 0; i < step; ++i) sum += pixels[((y * step + j) * width + x * step + i) * 4u + q];
        small[(y * size + x) * 4u + q] = (BYTE)((sum + step * step / 2u) / (step * step));
    }
    ship_metal_build(slot, SHIP_NO_PAINT, small, size);
    VirtualFree(small, 0, MEM_RELEASE);
}
/* The droid that shows the start, the checkpoints and the finish: its sign, and the lamps
 * beside it, which are faces without a picture that the game paints red, orange and green. */
static BOOL prop_screen; /* it is that one's mesh that is cut */
static BOOL prop_panel(UINT slot, float u, float v) {
    if (slot >= SHIP_SLOTS || !ship_page_source[slot].known || !startup_name(ship_page_source[slot].name, "menuhf.tga")) return FALSE;
    UINT page = ship_page_source[slot].page;
    return page == 3 ? u > 0.66f && v < 0.80f : page == 1 ? u > 0.66f && v > 0.18f && v < 0.52f : page == 0 && u > 0.18f && u < 0.57f && v > 0.62f;
}
/* And the lamps of the start (light.prm), a row of them over the road: each a white spot that the
 * game paints red, orange and green, as strong as the PlayStation shows it: 128 is all of it. */
static BOOL prop_lamp(UINT slot, float u, float v) {
    return slot < SHIP_SLOTS && ship_page_source[slot].known && startup_name(ship_page_source[slot].name, "menuhf.tga") && ship_page_source[slot].page == 0 && u > 0.215f && u < 0.30f && v > 0.31f && v < 0.43f;
}
/* A lamp's picture is no more than grey: it is laid over itself, as light is. */
static void prop_lamps_again(const BYTE *entry, const ShadowList *lists, const LitVertex *v, UINT count, UINT sets) {
    static ShadowTriangle tris[2][64];
    static ShadowList list[2][32];
    static LitVertex points[2][192];
    static UINT turn;
    UINT made = 0, n = 0, w = turn ^= 1u; /* (two frames' worth: the queue reads them when it is drawn) */
    int at = *(int *)(game + 0x53f19c);
    if (at < 1 || at + 1 > 4096) return;
    for (UINT s = 0; s < 32; ++s) { list[w][s].count = 0; list[w][s].triangles = tris[w] + made; if (s < sets) for (UINT i = 0; lists[s].triangles && i < lists[s].count && made < 64 && n + 3u <= 192; ++i) {
        const ShadowTriangle *t = lists[s].triangles + i;
        if (t->a >= count || t->b >= count || t->c >= count || !prop_lamp(s, (v[t->a].u + v[t->b].u + v[t->c].u) * (1.0f / 3.0f), (v[t->a].v + v[t->b].v + v[t->c].v) * (1.0f / 3.0f))) continue;
        points[w][n] = v[t->a]; points[w][n + 1] = v[t->b]; points[w][n + 2] = v[t->c];
        for (UINT k = 0; k < 3; ++k) points[w][n + k].reserved = PS1_ADD_VERTEX_TAG;
        tris[w][made++] = (ShadowTriangle){(WORD)n, (WORD)(n + 1u), (WORD)(n + 2u), t->flags};
        ++list[w][s].count; n += 3u;
    } }
    if (!made) return;
    BYTE *extra = render_entries + at * 96;
    copy(extra, entry, 96);
    *(UINT *)(extra + 0x40) = 0;
    *(const LitVertex **)(extra + 0x48) = points[w];
    *(UINT *)(extra + 0x4c) = n;
    *(const ShadowList **)(extra + 0x50) = list[w];
    *(int *)(game + 0x53f19c) = at + 1;
}
/* Those as their own light, and noted for their glow. `v`: a copy, of this frame. */
static void prop_screens(const BYTE *entry, const ShadowList *lists, LitVertex *v, UINT count, BOOL start) {
    const float *m = (const float *)entry;
    UINT sets = *(const WORD *)(game + 0xc8620) + 1u;
    if (!lists || sets > 32) return;
    for (UINT s = 0; s < sets; ++s) for (UINT i = 0; lists[s].triangles && i < lists[s].count; ++i) {
        const ShadowTriangle *t = lists[s].triangles + i;
        if (t->a >= count || t->b >= count || t->c >= count) continue;
        LitVertex *c[3] = {v + t->a, v + t->b, v + t->c};
        float u = (c[0]->u + c[1]->u + c[2]->u) * (1.0f / 3.0f), w = (c[0]->v + c[1]->v + c[2]->v) * (1.0f / 3.0f);
        BOOL spot = start && prop_lamp(s, u, w), lamp = spot || (!start && s + 1u == sets);
        if (!lamp && (start || !prop_panel(s, u, w))) continue;
        UINT top = 0;
        for (UINT k = 0; k < 3; ++k) for (UINT b = 0; b < 24; b += 8) if ((c[k]->color >> b & 255u) > top) top = c[k]->color >> b & 255u;
        if (lamp && top < (spot ? 12u : 90u)) continue; /* one that is off */
        for (UINT k = 0; k < 3; ++k) {
            if (spot && c[k]->reserved == 1u) continue; /* (two triangles have it: once) */
            DWORD was = c[k]->color, rgb = 0xffffffu;
            if (lamp) { UINT to = spot ? (top * 2u > 255u ? 255u : top * 2u) : 255u; rgb = 0; for (UINT b = 0; b < 24; b += 8) rgb |= ((was >> b & 255u) * to / top) << b; }
            c[k]->color = (was & 0xff000000u) | rgb; /* (done twice for what two triangles share: the same) */
            c[k]->reserved = spot ? 1u : 0;
        }
        glow_add(c[0], c[1], c[2], m, spot ? light_clamp((float)top * (1.0f / 128.0f), 0, 1) : lamp ? 1.0f : 0.90f);
    }
    if (start) for (UINT i = 0; i < count; ++i) if (v[i].reserved == 1u) v[i].reserved = 0;
    if (start) prop_lamps_again(entry, lists, v, count, sets);
}
/* Is a triangle metal? ref: of the scenery, whose materials are known; 0: a thing of its own. */
static BOOL prop_takes(const RtScnObjRef *ref, UINT slot, UINT sets, const LitVertex *const *c, const WORD *v) {
    if (!ref && prop_screen && (slot + 1u == sets || prop_panel(slot, (c[0]->u + c[1]->u + c[2]->u) * (1.0f / 3.0f), (c[0]->v + c[1]->v + c[2]->v) * (1.0f / 3.0f)))) return FALSE;
    if (slot + 1u == sets) return !ref && ship_icon_handle != 0; /* a plain colour: on scenery, a lamp */
    if (!ship_metal_ready(slot)) return FALSE;
    float lo[2] = {1, 1}, hi[2] = {0, 0}, u = 0, w = 0;
    for (UINT k = 0; k < 3; ++k) {
        u += c[k]->u * (1.0f / 3.0f); w += c[k]->v * (1.0f / 3.0f);
        if (c[k]->u < lo[0]) lo[0] = c[k]->u;
        if (c[k]->u > hi[0]) hi[0] = c[k]->u;
        if (c[k]->v < lo[1]) lo[1] = c[k]->v;
        if (c[k]->v > hi[1]) hi[1] = c[k]->v;
    }
    if (ship_page_holes(slot, lo[0], lo[1], hi[0], hi[1])) return FALSE;
    if (!ref) return TRUE;
    if (rt_scn_emissive[ref->orig_offset + v[0]] && rt_scn_emissive[ref->orig_offset + v[1]] && rt_scn_emissive[ref->orig_offset + v[2]] && !ref->prop && !ref->is_sign) return FALSE; /* (a sign is all its own light: what of it is metal is not) */
    UINT what = ship_page_source[slot].known ? mat_at(track_page_slot(ship_page_source[slot].name), ship_page_source[slot].page, u, w) : 0;
    return (what >= 1 && what <= 4) || what == MAT_RAIL; /* (pictures of rails are on cameras and the airship too) */
}
static BOOL prop_named(const char *name) {
    return rt_ci_has(name, "camera") || rt_ci_has(name, "zeppelin") || rt_ci_has(name, "train") || rt_ci_has(name, "agunit");
}
/* Scenery that is sure to move: its meshes, while the level loads. */
static void prop_preload(void) {
    UINT made = 0;
    for (UINT o = 0; o < rt_scn_obj_count; ++o) {
        const RtScnObjRef *r = rt_scn_objs + o;
        if (r->prop && r->vert_count <= RT_SHIP_NORM_MAXV && ship_mesh_prop(r->obj, r->verts, r->vert_count, r, TRUE)) ++made;
    }
    wo_render_event("prop_meshes", made);
}
static UINT prop_slot_of(const BYTE *object, const BYTE *skel) {
    UINT best = 0;
    for (UINT i = 0; i < PROP_SLOTS; ++i) {
        if (prop_slot[i].object == object && prop_slot[i].skel == skel) { prop_slot[i].used = ui_present_serial; return i; }
        if (ui_present_serial - prop_slot[i].used > ui_present_serial - prop_slot[best].used) best = i;
    }
    prop_slot[best].object = object; prop_slot[best].skel = skel; prop_slot[best].used = ui_present_serial;
    ship_probe[17u + best].valid = ship_field[15u + best].valid = FALSE;
    return best;
}
/* 0: it is drawn as before. 1: all of it is drawn. 2: what is left in its entry is still to be lit. */
static int prop_metal_draw(int before, const BYTE *object, const RtScnObjRef *ref, const BYTE *skel, const LitVertex *verts, UINT count) {
    const SceneTrackProfile *p = rt_ctx.prof;
    RtVec3 eye;
    int at = *(int *)(game + 0x53f19c);
    if (!p || p->rt_ship_metal <= 0 || scene_light_capture || !distance_active || at + 4 > 4096 || !ship_shine_eye(&eye)) return 0;
    if (prop_frame != ui_present_serial + 1u) { prop_frame = ui_present_serial + 1u; prop_drawn = 0; }
    if (prop_drawn >= PROP_MOST) return 0;
    BYTE *entry = render_entries + before * 96;
    char name[20];
    copy((BYTE *)name, object, 16); name[16] = 0;
    prop_screen = !ref && p->rt_screens > 0 && rt_ci_has(name, "screen");
    const ShipMesh *m = ship_mesh_prop(object, verts, count, ref, FALSE);
    prop_screen = FALSE;
    if (!m || !ship_mesh_pages(m)) return 0;
    ShipLight lights[2];
    ShipShade s;
    s.lights = lights;
    s.light_count = 0;
    ship_shade_setup(&s, entry, (const float *)(game + 0x8b210), refresh_camera());
    const float *x = s.m;
    RtVec3 away = rv3_mul(ship_to_world(&s, rv3(m->mid.x * x[0] + m->mid.y * x[4] + m->mid.z * x[8] + x[12], m->mid.x * x[1] + m->mid.y * x[5] + m->mid.z * x[9] + x[13],
                                                m->mid.x * x[2] + m->mid.y * x[6] + m->mid.z * x[10] + x[14] - s.eye_z)), 4096.0f);
    float d = light_sqrt(rv3_dot(away, away)), size = m->radius * 4096.0f;
    if (d - size > PROP_FAR) return 0;
    if (d > size * 3.0f && rv3_dot(track_ahead, track_ahead) > 0.5f && rv3_dot(away, track_ahead) < d * 0.30f - size * 1.5f) return 1; /* it is not seen: as it is */
    RtVec3 from = rv3_add(rv3_add(eye, away), rv3(0, size * 0.3f < 120.0f ? size * 0.3f : 120.0f, 0)), lamp_dir[6];
    float lamp[6][3];
    BOOL night = p->rt_mode == SCENE_RT_NIGHT_LOCAL;
    UINT lamps = night ? rt_near_lamps(from, size > 180.0f ? 6u : 3u, lamp_dir, lamp) : 0;
    for (UINT i = 0; i < lamps; ++i) for (UINT q = 0; q < 3; ++q) lamp[i][q] *= 0.85f;
    UINT slot = prop_slot_of(object, skel);
    s.probe = ship_probe_update((int)(17u + slot), p, from, lamp_dir, lamp, lamps, d < 3000.0f + size ? 8 : 4);
    if (!night) {
        float k = p->rt_sun_boost * (p->rt_mode == SCENE_RT_DAY_PRESERVE ? 0.5f : 1.7f);
        ShipLight *l = lights + s.light_count++;
        l->at = rt_ctx.sun_dir; l->sun = TRUE;
        l->rgb[0] = k; l->rgb[1] = k * 0.96f; l->rgb[2] = k * 0.88f;
    }
    if (p->rt_mode != SCENE_RT_DAY_FULL) {
        RtVec3 heading = ship_to_world(&s, rv3(x[8], x[9], x[10]));
        if (night) ship_strip(lights + s.light_count++, away, heading, 0.9f, 1.0f, 1.2f);
        else ship_strip(lights + s.light_count++, away, heading, 3.3f, 3.4f, 3.5f);
    }
    s.metal = p->rt_ship_metal;
    s.shine = p->rt_ship_shine;
    float near_by = d - (size < 1500.0f ? size : 1500.0f); /* (a train is long) */
    s.relief = p->rt_ship_relief * (1.0f - light_smoothstep(2200.0f, 4200.0f, near_by));
    s.exhaust = 0;
    s.sun_dir = rt_ctx.sun_dir;
    s.sun_weight = night ? 0 : (p->rt_mode == SCENE_RT_DAY_PRESERVE ? 0.25f : 0.45f);
    ship_field_update((int)(15u + slot), &s, entry, from, !night, d < 3000.0f + size ? 4u : 2u);
    /* The hull goes beside its entry, which keeps what is no metal. */
    BYTE *hull = render_entries + at * 96;
    copy(hull, entry, 96);
    *(UINT *)(hull + 0x40) = 0;
    *(int *)(game + 0x53f19c) = at + 1;
    if (!ship_metal_submit(at, m, &s, near_by < 2400.0f)) { *(int *)(game + 0x53f19c) = at; return 0; }
    static ShadowList none[32];
    *(const ShadowList **)(entry + 0x50) = m->rest ? m->rest_lists : none;
    ++prop_drawn;
    return m->rest ? 2 : 1;
}
