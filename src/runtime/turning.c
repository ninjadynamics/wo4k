/* Pictures that change while a race goes on: Valparaiso's fall (palette_cycle.c) and the boards'
 * advert (board_adverts.c). A page is sent to the card whole, whatever of it was painted: sixteen
 * megabytes, for each of the two to four there are of it. Such a picture has small pages of its own
 * besides, and the scenery's triangles that draw from its place on the sheet's page are drawn from
 * those instead, their points moved there (queue_jobs.c). Which triangles those are is found once a
 * level, of the scenery's own models; where there are none, the sheet's page is painted as before. */
#define TURN_LISTS 512u
#define TURN_TRIANGLES 32768u
typedef struct TurnList { const ShadowList *lists; const LitVertex *verts; UINT of, set, outside, inside[TURN_KINDS]; } TurnList; /* triangles from `of` on: the others, then each kind's */
static TurnList turn_list[TURN_LISTS];
static WORD turn_triangle[TURN_TRIANGLES][4];
static UINT turn_lists, turn_triangles, turn_found[TURN_KINDS];
static const void *turn_of; /* the scenery they are of */
static BOOL turn_known;
/* --- A logo that goes by --- (board_adverts.c) The board's picture and the bars beside it are one
 * strip of it: where each of their points is on that strip, from how the picture lies on them. Each
 * logo on it is as large as the board's picture is, and of its shape. While the other picture is
 * shown it waits, and goes on from there. */
#define LOGO_BOARDS 8u
#define LOGO_POINTS 512u
#define LOGO_SPEED 0.264f /* of them go by in a second */
static struct { const LitVertex *verts; UINT first, count; } logo_board[LOGO_BOARDS];
static float logo_point[LOGO_POINTS][2];
static UINT logo_boards, logo_points;
static double logo_seen, logo_at; /* the race's clock at the last frame; how many have gone by, less the whole ones */
static const float (*logo_lookup(const LitVertex *verts))[2] {
    for (UINT i = 0; i < logo_boards; ++i) if (logo_board[i].verts == verts) return (const float (*)[2])(logo_point + logo_board[i].first);
    return 0;
}
static void logo_add(const TurnList *t, UINT count) {
    const TurnPlace *p = turn_place + TURN_ADVERT;
    const WORD (*q)[4] = (const WORD (*)[4])(turn_triangle + t->of + t->outside);
    if (!t->inside[TURN_ADVERT] || logo_boards >= LOGO_BOARDS || logo_points + count > LOGO_POINTS || logo_lookup(t->verts)) return;
    q += t->inside[TURN_CYCLE];
    for (UINT i = 0; i < t->inside[TURN_ADVERT]; ++i) {
        const LitVertex *a = t->verts + q[i][0], *b = t->verts + q[i][1], *c = t->verts + q[i][2];
        float u[3] = {(a->u * 256.0f - (float)p->x) / (float)p->width, (b->u * 256.0f - (float)p->x) / (float)p->width, (c->u * 256.0f - (float)p->x) / (float)p->width};
        float v[3] = {(a->v * 256.0f - (float)p->y) / (float)p->height, (b->v * 256.0f - (float)p->y) / (float)p->height, (c->v * 256.0f - (float)p->y) / (float)p->height};
        float det = (u[1] - u[0]) * (v[2] - v[0]) - (u[2] - u[0]) * (v[1] - v[0]);
        if (det < 0.05f && det > -0.05f) continue; /* a bar */
        /* How the place changes with the picture's two directions. */
        RtVec3 o = rv3(a->x, a->y, a->z), e = rv3_sub(rv3(b->x, b->y, b->z), o), f = rv3_sub(rv3(c->x, c->y, c->z), o);
        RtVec3 du = rv3_mul(rv3_sub(rv3_mul(e, v[2] - v[0]), rv3_mul(f, v[1] - v[0])), 1.0f / det), dv = rv3_mul(rv3_sub(rv3_mul(f, u[1] - u[0]), rv3_mul(e, u[2] - u[0])), 1.0f / det);
        float uu = rv3_dot(du, du), vv = rv3_dot(dv, dv);
        if (uu < 1e-12f || vv < 1e-12f) continue;
        logo_board[logo_boards].verts = t->verts; logo_board[logo_boards].first = logo_points; logo_board[logo_boards].count = count;
        for (UINT k = 0; k < count; ++k) {
            RtVec3 d = rv3_sub(rv3(t->verts[k].x, t->verts[k].y, t->verts[k].z), o);
            logo_point[logo_points + k][0] = u[0] + rv3_dot(d, du) / uu;
            logo_point[logo_points + k][1] = v[0] + rv3_dot(d, dv) / vv;
        }
        logo_points += count;
        ++logo_boards;
        return;
    }
}
static BOOL logo_shown(void) { return board_advert.live && board_advert.logo_goes && !board_advert.shown && logo_boards && turn_own(TURN_LOGO, 0)->handle && turn_own(TURN_LOGO, 1)->handle; }
static float logo_gone_by(void) { return (float)logo_at; }
/* Once a frame, when it has been presented. */
static void logo_frame(void) {
    double gone = ship_trail_clock - logo_seen;
    logo_seen = ship_trail_clock;
    if (gone < 0 || gone > 0.25 || !logo_shown()) return; /* (the clock begins anew now and then) */
    logo_at += gone * LOGO_SPEED;
    if (logo_at >= 1.0) logo_at -= 1.0;
}
static void turn_forget(void) { logo_boards = logo_points = 0; turn_lists = turn_triangles = 0; turn_known = FALSE; for (UINT k = 0; k < TURN_KINDS; ++k) turn_found[k] = 0; }
static BOOL turn_inside(const TurnPlace *p, const LitVertex *v) {
    float x = v->u * 256.0f - (float)p->x, y = v->v * 256.0f - (float)p->y;
    return x >= -0.6f && y >= -0.6f && x <= (float)p->width + 0.6f && y <= (float)p->height + 0.6f;
}
static void turn_add(const ShadowList *lists, const LitVertex *verts, UINT set, UINT count) {
    const ShadowList *l = lists + set;
    TurnList t = {lists, verts, turn_triangles, set, 0, {0}};
    BYTE kind[2048];
    if (!l->count || l->count > 2048u || turn_lists >= TURN_LISTS || turn_triangles + l->count > TURN_TRIANGLES) return;
    for (UINT i = 0; i < l->count; ++i) {
        const ShadowTriangle *q = l->triangles + i;
        kind[i] = 0;
        if (q->a >= count || q->b >= count || q->c >= count) return;
        for (UINT k = 0; k < TURN_KINDS && !kind[i]; ++k) {
            const TurnPlace *p = turn_place + k;
            if (p->live && p->slot == set && turn_inside(p, verts + q->a) && turn_inside(p, verts + q->b) && turn_inside(p, verts + q->c)) kind[i] = (BYTE)(k + 1u);
        }
        if (kind[i]) ++t.inside[kind[i] - 1u]; else ++t.outside;
    }
    if (t.outside == l->count) return;
    for (UINT k = 0; k <= TURN_KINDS; ++k) for (UINT i = 0; i < l->count; ++i) if (kind[i] == k) {
        const ShadowTriangle *q = l->triangles + i;
        WORD *o = turn_triangle[turn_triangles++];
        o[0] = q->a; o[1] = q->b; o[2] = q->c; o[3] = q->flags;
    }
    for (UINT k = 0; k < TURN_KINDS; ++k) turn_found[k] += t.inside[k];
    logo_add(&t, count);
    turn_list[turn_lists++] = t;
}
static void turn_find_all(void) {
    if (turn_known && turn_of == rt_scn_objs[0].obj) return;
    turn_forget();
    turn_known = TRUE;
    turn_of = rt_scn_objs[0].obj;
    for (UINT o = 0; o < rt_scn_obj_count; ++o) {
        const RtScnObjRef *r = rt_scn_objs + o;
        const ShadowList *own = *(const ShadowList *const *)(r->obj + 0x1c);
        if (!own || !r->verts) continue;
        for (UINT k = 0; k < TURN_KINDS; ++k) if (turn_place[k].live && (!k || turn_place[k].slot != turn_place[0].slot || !turn_place[0].live)) turn_add(own, r->verts, turn_place[k].slot, r->vert_count);
    }
    for (UINT k = 0; k < TURN_KINDS; ++k) wo_render_event("turning_triangles", turn_found[k]);
}
/* Has it pages of its own, and triangles that draw from them? Then the sheet's is left alone. */
static BOOL turn_owns(UINT kind) {
    if (!tl_scratch_made || !turn_place[kind].live || !rt_scn_obj_count || !turn_own(kind, 0)->handle || !turn_own(kind, 1)->handle) return FALSE;
    turn_find_all();
    return turn_found[kind] != 0;
}
static const TurnList *turn_lookup(const void *lists, const void *verts, UINT set) {
    for (UINT i = 0; i < turn_lists; ++i) if (turn_list[i].lists == lists && turn_list[i].verts == verts && turn_list[i].set == set) return turn_list + i;
    return 0;
}
static void turn_move(UINT kind, float *u, float *v) {
    const TurnPlace *p = turn_place + kind;
    *u = (*u * 256.0f - (float)p->x) / (float)p->width;
    *v = (*v * 256.0f - (float)p->y) / (float)p->height;
}
