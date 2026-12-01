/* What moves beside the ships is made as they are: the hovering cameras, the airship and
 * the trains, turning signs and fans, the droids, missiles and mines. Their
 * metal faces go through the ships' own pages, probes and lamps (ship_metal.c); lamps,
 * boards, what is cut out and what is no metal stay as they were. */
#define PROP_FAR 16000.0f
#define PROP_MOST 10u /* in a frame: the first that are drawn */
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
/* Is a triangle metal? ref: of the scenery, whose materials are known; 0: a thing of its own. */
static BOOL prop_takes(const RtScnObjRef *ref, UINT slot, UINT sets, const LitVertex *const *c, const WORD *v) {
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
    const ShipMesh *m = ship_mesh_prop(object, verts, count, ref, FALSE);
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
    if (d - size > PROP_FAR + size * 4.0f) return 0;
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
