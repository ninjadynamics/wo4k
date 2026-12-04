/* The menus' turning ship, and their icons: the race's metal in a still hall like
 * Talon's Reach's, the same strip of lamps overhead, so a ship looks as it will on the
 * track. The class medals are left: the game has chrome of its own for those. */
/* The menus' other models, where the game keeps them: the class, race and link icons
 * (HARRY.PRM), the tracks (JUNE.PRM), and the mouse, keyboard and joystick (CNTRL.PRM). */
static const struct { UINT at, count; } icon_models[3] = {{0x511fc0, 11}, {0x511ff0, 8}, {0x511730, 3}};
#define ICON_MODELS 22u
static const BYTE *icon_model(UINT i) {
    for (UINT k = 0; k < 3; ++k) {
        if (i < icon_models[k].count) return ((const BYTE *const *)(game + icon_models[k].at))[i];
        i -= icon_models[k].count;
    }
    return 0;
}
static BOOL icon_is(const BYTE *object) {
    for (UINT i = 0; i < ICON_MODELS; ++i) if (icon_model(i) == object) return TRUE;
    return FALSE;
}
/* Their meshes, all of them, as soon as the game has loaded the models (it calls this at
 * 338f6, in the menus' own load): some hundredths of a second there, none later. */
static void icon_preload(void) {
    const SceneTrackProfile *p = scene_profiles;
    if (!scene_yaml_loaded || p->rt_ship_metal <= 0) return;
    for (UINT i = 0; i < ICON_MODELS; ++i) {
        const BYTE *o = icon_model(i);
        if (o && *(const WORD *)(o + 0x18) == 0x3039 && *(const SHORT *)(o + 0x10) > 0 && *(const LitVertex *const *)(o + 0x2c))
            ship_mesh_of(o, *(const LitVertex *const *)(o + 0x2c), (UINT)*(const SHORT *)(o + 0x10), p->rt_ship_round, TRUE);
    }
    wo_render_event("menu_icon_meshes", ICON_MODELS);
}
static int (__cdecl *old_menu_models_loaded)(void *);
static int __cdecl menu_models_loaded(void *arg) {
    int result = old_menu_models_loaded(arg);
    icon_preload();
    return result;
}
static void initialize_menu_icons(void) {
    static const BYTE call[5] = {0xe8, 0x25, 0xb2, 0x00, 0x00}; /* 43eb20 */
    DWORD protection, ignored;
    if (!equal(game + 0x338f6, call, sizeof(call)) || !VirtualProtect(game + 0x338f6, 5, PAGE_EXECUTE_READWRITE, &protection)) return;
    old_menu_models_loaded = (int (__cdecl *)(void *))(game + 0x3eb20);
    *(LONG *)(game + 0x338f7) = (LONG)((BYTE *)menu_models_loaded - (game + 0x338fb));
    VirtualProtect(game + 0x338f6, 5, protection, &ignored);
    FlushInstructionCache(GetCurrentProcess(), game + 0x338f6, 5);
    wo_render_event("menu_icon_hook", 1);
}
static void ship_menu_metal(const BYTE *object, int before) {
    if (!object || before < 0 || !menu_model_depth || !menu_active() || !scene_yaml_loaded) return;
    if (*(int *)(game + 0x53f19c) != before + 1) return;
    const SceneTrackProfile *p = scene_profiles;
    if (p->rt_ship_metal <= 0) return;
    const BYTE *const *models = (const BYTE *const *)(game + 0x517d00);
    BOOL ship = FALSE;
    for (UINT i = 0; i < 64 && !ship; ++i) ship = models[i] == object;
    const BYTE *entry = render_entries + before * 96;
    const LitVertex *verts = *(const LitVertex *const *)(entry + 0x48);
    UINT count = *(const UINT *)(entry + 0x4c);
    BOOL icon = !ship && icon_is(object);
    if ((!ship && !icon) || !verts || !count || count > 4096 || *(const UINT *)(entry + 0x54)) return;
    if (ship && count > RT_SHIP_NORM_MAXV) return;
    const ShipMesh *m = ship_mesh_of(object, verts, count, p->rt_ship_round, icon);
    if (!m || !ship_mesh_pages(m)) return;
    ShipProbe *probe = ship_probe + (icon ? 16 : 15);
    if (!probe->valid) {
        ship_rays_init();
        for (UINT i = 0; i < SHIP_RAYS; ++i) { /* the hall: lit roof, dim walls with a warm side, the dark blue track below */
            RtVec3 d = ship_ray[i];
            float roof = light_smoothstep(0.15f, 0.85f, d.y), floor = light_smoothstep(0.05f, 0.60f, -d.y);
            float warm = light_clamp(d.x, 0, 1) * (1.0f - roof) * (1.0f - floor);
            /* An icon faces the eye, so its light comes from there: a studio, with no hall around. */
            float front = icon ? light_smoothstep(-0.20f, 0.90f, -d.z) * (1.0f - floor) : 0;
            probe->light[i][0] = 0.15f + 0.10f * roof - 0.06f * floor + (icon ? 0.04f : 0.14f) * warm + 0.20f * front;
            probe->light[i][1] = 0.15f + 0.11f * roof - 0.06f * floor + (icon ? 0.04f : 0.09f) * warm + 0.20f * front;
            probe->light[i][2] = (icon ? 0.15f : 0.17f) + 0.12f * roof - (icon ? 0.06f : 0.02f) * floor + (icon ? 0.04f * warm + 0.20f * front : 0);
        }
        probe->valid = TRUE;
        ship_probe_fit(probe, 0, 0, 0, 1.0f);
    }
    ShipShade s;
    ShipLight lights[1];
    ship_shade_setup(&s, entry, (const float *)(game + 0x8b1d0), 0);
    ship_strip(lights, rv3(s.m[12] * 4096.0f, -s.m[13] * 4096.0f, (s.m[14] - s.eye_z) * 4096.0f), rv3(0.25f, 0, 1), icon ? 1.8f : 3.3f, icon ? 1.8f : 3.4f, icon ? 1.8f : 3.5f);
    s.probe = probe;
    s.lights = lights;
    s.light_count = 1;
    s.metal = p->rt_ship_metal;
    s.shine = p->rt_ship_shine;
    s.horizon = 0; /* (no horizon in a menu) */
    s.relief = p->rt_ship_relief;
    s.exhaust = 0;
    ship_metal_submit(before, m, &s, TRUE);
}
