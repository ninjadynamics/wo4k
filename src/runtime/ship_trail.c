/* A metal ship's exhaust: its halo (ship_metal.c) glows round the native star, and this
 * takes the place of the native trail. A ribbon of light along the way the nozzle
 * really went, soft at its sides, screened over the world, with pulses that march back
 * along it. It is cut at fixed distances from the nozzle, so the pulses slide along it
 * and never shimmer; how bright a stretch is depends on how hard the engine burnt there. */
#define TRAIL_POINTS 64u
#define TRAIL_STEP 70.0f     /* between two cuts */
#define TRAIL_ROWS 40u       /* cuts, at most */
#define TRAIL_COLUMNS 5u
#define TRAIL_KEEP 60.0f     /* between two remembered places */
#define TRAIL_WAVE 560.0f    /* between two pulses */
#define TRAIL_RATE 3.1f      /* pulses a second */
#define TRAIL_SEEN 1.20f     /* how bright */
typedef struct TrailPoint { RtVec3 at; float level; } TrailPoint; /* world, Y-down */
typedef struct ShipTrail { TrailPoint point[TRAIL_POINTS]; UINT head, count; DWORD serial; } ShipTrail;
static BOOL ship_trail_on = TRUE; /* F5: off, the classic trail (race_ui_patch.c) */
static ShipTrail ship_trails[15];
static double ship_trail_clock;    /* seconds of a race that is not paused */
static ShadowTriangle ship_trail_triangles[(TRAIL_ROWS - 1u) * (TRAIL_COLUMNS - 1u) * 2u];
static ShadowList ship_trail_lists[15][32];

static void ship_trail_tick(double seconds) {
    if (seconds > 0 && seconds < 0.25) ship_frame_seconds = (float)seconds;
    if (seconds < 0 || seconds > 0.25 || !refresh_race || *(DWORD *)(game + 0x89cb0)) return;
    ship_trail_clock += seconds;
    if (ship_trail_clock > 3600.0) ship_trail_clock -= 3600.0; /* a whole number of pulses */
}
/* Is the native trail of a ship replaced? */
static BOOL ship_trail_replaces(int ship) {
    if (!ship_trail_on || ship < 0 || ship >= 15 || !exhaust_active || !refresh_active || !refresh_race || scene_light_capture) return FALSE;
    const SceneTrackProfile *p = scene_profiles + (rt_baked_slot < SCENE_TRACK_SLOTS ? rt_baked_slot : 0);
    if (!rt_baked_valid || !scene_yaml_loaded || p->rt_ship_metal <= 0 || p->rt_ship_exhaust <= 0) return FALSE;
    return ship_halo_serial[ship] && ui_present_serial - ship_halo_serial[ship] <= 2u;
}
/* Where the nozzle is now, and the way it went. */
static BOOL ship_trail_follow(int ship, float level) {
    ShipTrail *t = ship_trails + ship;
    float at[3], nose[3], wing[3];
    if (!refresh_ship_pose(ship, at, nose, wing)) { t->count = 0; return FALSE; }
    RtVec3 n = rv3(nose[0], nose[1], nose[2]), fin = rv3_mul(rv3_cross(n, rv3(wing[0], wing[1], wing[2])), 1.0f / 4096.0f); /* down */
    RtVec3 p = rv3_sub(rv3_sub(rv3(at[0], at[1], at[2]), rv3_mul(n, (430.0f + (float)glow_aft_offset) / 4096.0f)),
                       rv3_mul(fin, (15.0f + (float)glow_up_offset) / 4096.0f));
    if (ui_present_serial - t->serial > 8u) t->count = 0; /* it was away: no streak across the track */
    t->serial = ui_present_serial;
    if (t->count) {
        RtVec3 d = rv3_sub(p, t->point[t->head].at);
        float d2 = rv3_dot(d, d);
        if (d2 > 2500.0f * 2500.0f) t->count = 0;
        else if (t->count > 1) {
            /* The newest is where the nozzle is; it stays behind once the next is far enough. */
            const TrailPoint *before = t->point + (t->head + TRAIL_POINTS - 1u) % TRAIL_POINTS;
            RtVec3 e = rv3_sub(p, before->at);
            if (rv3_dot(e, e) < TRAIL_KEEP * TRAIL_KEEP) {
                t->point[t->head].at = p; t->point[t->head].level = level;
                return TRUE;
            }
        }
    }
    t->head = t->count ? (t->head + 1u) % TRAIL_POINTS : 0;
    if (t->count < TRAIL_POINTS) ++t->count;
    t->point[t->head].at = p; t->point[t->head].level = level;
    return TRUE;
}
static float ship_trail_pulse(float along) {
    float x = rt_fmod1((float)(along / TRAIL_WAVE) - (float)(ship_trail_clock * TRAIL_RATE - (double)(int)(ship_trail_clock * TRAIL_RATE)) + 1.0f);
    float up = 1.0f - rt_fabs(x * 2.0f - 1.0f); /* up and down again, smoothly at both ends */
    up = up * up * (3.0f - 2.0f * up);
    return 0.30f + 0.70f * up * up;
}
static void ship_trail_draw(int ship) {
    float level = exhaust_level[ship] * scene_profiles[rt_baked_slot < SCENE_TRACK_SLOTS ? rt_baked_slot : 0].rt_ship_exhaust;
    if (level > 1.0f) level = 1.0f;
    if (!ship_trail_follow(ship, level)) return;
    const ShipTrail *t = ship_trails + ship;
    const BYTE *camera = refresh_camera();
    float m[16];
    int at_entry = *(int *)(game + 0x53f19c);
    if (t->count < 2 || !camera || !distance_active || at_entry < 0 || at_entry + 1 > 4096 || !precise_transform(m, camera, 0)) return;
    /* Cut at fixed distances from the nozzle. */
    RtVec3 row[TRAIL_ROWS];
    float burnt[TRAIL_ROWS], gone = 0, next = 0;
    UINT rows = 0, i = t->head, left = t->count - 1u;
    RtVec3 a = t->point[i].at;
    float la = t->point[i].level;
    while (left-- && rows < TRAIL_ROWS) {
        UINT j = (i + TRAIL_POINTS - 1u) % TRAIL_POINTS;
        RtVec3 b = t->point[j].at, d = rv3_sub(b, a);
        float len = light_sqrt(rv3_dot(d, d)), lb = t->point[j].level;
        while (len > 0.001f && next <= gone + len && rows < TRAIL_ROWS) {
            float u = (next - gone) / len;
            row[rows] = rv3_add(a, rv3_mul(d, u));
            burnt[rows++] = la + (lb - la) * u;
            next += TRAIL_STEP;
        }
        gone += len; a = b; la = lb; i = j;
    }
    if (rows < 3) return;
    float whole = gone < TRAIL_STEP * (float)(TRAIL_ROWS - 1u) ? gone : TRAIL_STEP * (float)(TRAIL_ROWS - 1u);
    RtVec3 cam[TRAIL_ROWS];
    for (UINT r = 0; r < rows; ++r) {
        RtVec3 p = rv3_mul(row[r], 1.0f / 4096.0f);
        cam[r] = rv3(p.x * m[0] + p.y * m[4] + p.z * m[8] + m[12], p.x * m[1] + p.y * m[5] + p.z * m[9] + m[13], p.x * m[2] + p.y * m[6] + p.z * m[10] + m[14]);
    }
    /* Out of view altogether? */
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f}, far_off = 0;
    for (UINT r = 0; r < rows; ++r) for (UINT q = 0; q < 3; ++q) {
        float x = rv3_at(cam[r], q);
        if (x < lo[q]) lo[q] = x;
        if (x > hi[q]) hi[q] = x;
    }
    for (UINT q = 0; q < 3; ++q) far_off += (hi[q] - lo[q]) * (hi[q] - lo[q]) * 0.25f;
    view_cull_now();
    if (view_misses(0.5f * (lo[0] + hi[0]), 0.5f * (lo[1] + hi[1]), 0.5f * (lo[2] + hi[2]), light_sqrt(far_off) + 0.03f)) return;
    static const float across[TRAIL_COLUMNS] = {-1.0f, -0.40f, 0, 0.40f, 1.0f}, soft[TRAIL_COLUMNS] = {0, 0.42f, 1.0f, 0.42f, 0};
    LitVertex *v = ship_metal_alloc(rows * TRAIL_COLUMNS);
    if (!v) return;
    BOOL any = FALSE;
    for (UINT r = 0; r < rows; ++r) {
        float s = (float)r * TRAIL_STEP, share = whole > 1.0f ? s / whole : 1.0f, k = 1.0f - share;
        RtVec3 along = rv3_sub(cam[r + 1 < rows ? r + 1 : r], cam[r ? r - 1 : 0]), side = rv3_cross(along, cam[r]);
        float l = light_sqrt(rv3_dot(side, side));
        side = l > 1e-9f ? rv3_mul(side, 1.0f / l) : rv3(1, 0, 0);
        float width = (52.0f - 34.0f * share) * (1.0f / 4096.0f);
        /* It goes past under the camera: gone before it is close, and never behind the eye. */
        float seen = light_smoothstep(0.020f, 0.085f, cam[r].z), bright = burnt[r] * k * (0.25f + 0.75f * k) * ship_trail_pulse(s) * seen * 0.95f;
        for (UINT c = 0; c < TRAIL_COLUMNS; ++c) {
            LitVertex *q = v + r * TRAIL_COLUMNS + c;
            float x = bright * soft[c], rgb[3] = {TRAIL_SEEN * (0.015f * x + 0.50f * x * x * x * x), TRAIL_SEEN * (0.12f * x + 0.50f * x * x * x), TRAIL_SEEN * 1.25f * x};
            rt_zero(q, sizeof(*q));
            q->x = cam[r].x + side.x * width * across[c];
            q->y = cam[r].y + side.y * width * across[c];
            q->z = cam[r].z + side.z * width * across[c];
            q->reserved = SHIP_HALO_TAG;
            q->color = ship_colour(rgb);
            if (q->color & 0xfcfcfcu) any = TRUE;
        }
    }
    if (!any) return;
    if (!ship_trail_triangles[0].a) {
        UINT n = 0;
        for (UINT r = 0; r + 1 < TRAIL_ROWS; ++r) for (UINT c = 0; c + 1 < TRAIL_COLUMNS; ++c) {
            WORD p = (WORD)(r * TRAIL_COLUMNS + c), q = (WORD)(p + 1), z = (WORD)(p + TRAIL_COLUMNS), w = (WORD)(z + 1);
            ship_trail_triangles[n++] = (ShadowTriangle){w, q, p, 0};
            ship_trail_triangles[n++] = (ShadowTriangle){z, w, p, 0};
        }
    }
    ShadowList *lists = ship_trail_lists[ship];
    lists[0].triangles = ship_trail_triangles;
    lists[0].count = (rows - 1u) * (TRAIL_COLUMNS - 1u) * 2u;
    BYTE entry[96];
    rt_zero(entry, sizeof(entry));
    float *e = (float *)entry;
    e[0] = e[5] = e[10] = e[15] = 1.0f; /* its points are the camera's already */
    BYTE *queue = render_entries + at_entry * 96;
    copy(queue, entry, sizeof(entry));
    *(const LitVertex **)(queue + 0x48) = v;
    *(UINT *)(queue + 0x4c) = rows * TRAIL_COLUMNS;
    *(const ShadowList **)(queue + 0x50) = lists;
    *(UINT *)(queue + 0x54) = 1;
    *(int *)(game + 0x53f19c) = at_entry + 1;
}
