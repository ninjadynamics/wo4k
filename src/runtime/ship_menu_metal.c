/* The menus' turning ship: the race's metal in a still hall like Talon's Reach's,
 * the same strip of lamps overhead, so it looks as it will on the track. */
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
    if (!ship || !verts || !count || count > RT_SHIP_NORM_MAXV || *(const UINT *)(entry + 0x54)) return;
    const ShipMesh *m = ship_mesh(object, verts, count, p->rt_ship_round);
    if (!m || !ship_mesh_pages(m)) return;
    ShipProbe *probe = ship_probe + 15;
    if (!probe->valid) {
        ship_rays_init();
        for (UINT i = 0; i < SHIP_RAYS; ++i) { /* the hall: lit roof, dim walls with a warm side, the dark blue track below */
            RtVec3 d = ship_ray[i];
            float roof = light_smoothstep(0.15f, 0.85f, d.y), floor = light_smoothstep(0.05f, 0.60f, -d.y);
            float warm = light_clamp(d.x, 0, 1) * (1.0f - roof) * (1.0f - floor);
            probe->light[i][0] = 0.15f + 0.10f * roof - 0.06f * floor + 0.14f * warm;
            probe->light[i][1] = 0.15f + 0.11f * roof - 0.06f * floor + 0.09f * warm;
            probe->light[i][2] = 0.17f + 0.12f * roof - 0.02f * floor;
        }
        probe->valid = TRUE;
        ship_probe_fit(probe, 0, 0, 0, 1.0f);
    }
    ShipShade s;
    ShipLight lights[1];
    ship_shade_setup(&s, entry, (const float *)(game + 0x8b1d0), 0);
    ship_strip(lights, rv3(s.m[12] * 4096.0f, -s.m[13] * 4096.0f, (s.m[14] - s.eye_z) * 4096.0f), rv3(0.25f, 0, 1), 3.3f, 3.4f, 3.5f);
    s.probe = probe;
    s.lights = lights;
    s.light_count = 1;
    s.metal = p->rt_ship_metal;
    s.shine = p->rt_ship_shine;
    s.exhaust = 0;
    ship_metal_submit(before, m, &s, TRUE);
}
