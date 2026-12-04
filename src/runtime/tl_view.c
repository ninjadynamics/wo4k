/* A finished world buffer's points, put on the screen here. Direct3D would transform and clip
 * them one by one on the game's own processor, and that was half of what a frame's drawing
 * takes. Points that are on the screen already are only copied. Triangles that cannot be seen
 * go, with the points nothing else has; those that come too near the eye, or far beyond the
 * screen's edges, are clipped. The order of what is left is as it was. For the water, what it
 * mirrors is made the same way, by the mirror's matrices, of the same points: only what shows
 * in it. A buffer this cannot do (no room) is drawn as it was. */
#define TL_POINTS 8192u
#define TL_BYTES 196608u
#define TL_GUARD 6.0f        /* of the screen's half: past it, triangles are clipped there */
#define TL_MIRRORS 160u
typedef struct TlPoint { float x, y, z, rhw; DWORD color, specular; float u, v; } TlPoint;
typedef struct TlView {
    float m[16];             /* from the camera's space to the clip space */
    float cx, cy, sx, sy;    /* the middle, and the scale */
    float wide, high;        /* as far as it is seen, of w */
    float guard;             /* of those; 1: to the edge itself */
    BOOL ready;
} TlView;
static TlView tl_view, tl_mirror[2]; /* the mirror's: of what is cut at the water, and of the sky */
/* The camera's view, as this frame's scenery is put in front of it (precise_transform). Each object's points
 * were moved by a matrix of its own, its place and the view rounded into one: two objects' corners at one place
 * in the world came out a hair apart (a hundredth of a pixel at 300 units, a fifth at 20), and where the screen's
 * samples fell between them, what was behind showed through, a dotted hairline as the camera turned. A static
 * object stands at whole units, so its place is had back from its matrix exactly, and its points are put as the
 * world's first (exact), then the camera's (exact near it: two numbers close together), then turned: the same
 * for every object, so a corner they share is one point on the screen. Off unless WO4K_EXACT=1: tried for Bruno's
 * hairline in a light strip on 2026-12-04, and it was not that one (kept for the next). */
typedef struct ExactView { float r[9], vt[3], t[3]; BOOL ok; } ExactView; /* turned; moved, as the view has it; the camera's place */
static ExactView exact_view;
static volatile LONG exact_runs, exact_near_runs, exact_other_runs, exact_close_runs; /* counted: put exactly; turned as the view, not at whole units; neither; turned within a hundred-thousandth of it (the road, left as it is) */
static int exact_wanted = -1; /* WO4K_EXACT=1 (read once) */
static void exact_view_take(const float *view) {
    if (exact_wanted < 0) { WCHAR v[4]; exact_wanted = GetEnvironmentVariableW(L"WO4K_EXACT", v, 4) == 1 && v[0] == L'1'; }
    ExactView e;
    e.ok = exact_wanted > 0;
    for (UINT i = 0; i < 3; ++i) { for (UINT j = 0; j < 3; ++j) e.r[i * 3 + j] = view[i * 4 + j]; e.vt[i] = view[12 + i]; }
    for (UINT i = 0; i < 3; ++i) { /* (turned only: its rows square to one and meet square) */
        e.t[i] = e.vt[0] * e.r[i * 3 + 0] + e.vt[1] * e.r[i * 3 + 1] + e.vt[2] * e.r[i * 3 + 2]; /* (turned back: (p + t) turned is p turned and moved) */
        for (UINT k = 0; k < 3; ++k) {
            float d = e.r[i * 3 + 0] * e.r[k * 3 + 0] + e.r[i * 3 + 1] * e.r[k * 3 + 1] + e.r[i * 3 + 2] * e.r[k * 3 + 2] - (i == k ? 1.0f : 0.0f);
            if (d > 1e-4f || d < -1e-4f) e.ok = FALSE;
        }
    }
    copy((BYTE *)&exact_view, (const BYTE *)&e, sizeof(e));
}
static BOOL tl_on = TRUE;
static DWORD tl_frames;
typedef struct TlDrawn { IDirect3DExecuteBuffer *buffer; DWORD flags, view, projection; BYTE stage, own; } TlDrawn;
static TlDrawn tl_drawn[256];            /* for the water, in their order: its own, or the game's (by the mirror's matrices) */
static UINT tl_drawns;
static IDirect3DExecuteBuffer *tl_buffer[TL_MIRRORS];
static UINT tl_buffers, tl_buffers_made; /* this frame's; as many as there are */
static void *tl_buffer_device;
static BYTE tl_stage;                    /* of the batch that is being made */
/* A frame's buffers are filled one after another and left open; their points are worked out all
 * at once, on whatever processors there are, and they are closed. */
#define TL_JOBS 256u
typedef struct TlJob {
    IDirect3DExecuteBuffer *buffer;
    BYTE *data, *start, *op;
    UINT size, count, length, index;     /* as it was filled */
    UINT points, bytes;                  /* as it is drawn */
    UINT mirror_points, mirror_bytes, mirror_at;
    BYTE *mirror;                        /* for the water: points, and then instructions */
    DWORD view, projection;
    FinishHow how;
    ExactView exact;                     /* the view its scenery is put in front of (exact_view, as it was dealt) */
    UINT run, runs;                      /* queue_jobs.c: what it is filled with */
    BYTE stage, native, placed, mirrored, own, closes;
} TlJob;
static TlJob tl_job[TL_JOBS];
static UINT tl_jobs;
static BYTE *tl_store;                   /* what is for the water, until it has its buffer */
#define TL_STORE (16u * 1024u * 1024u)
static volatile LONG tl_store_used;
static IDirect3DExecuteBuffer *queue_drawn[256]; /* in place of the game's own buffer of that number */
static UINT tl_out_triangles, tl_cut_triangles, tl_triangles, tl_points, tl_failed; /* counted */

static void tl_matrix(TlView *v, const float *view, const float *projection) {
    for (UINT i = 0; i < 4; ++i) for (UINT j = 0; j < 4; ++j) {
        float s = 0;
        for (UINT k = 0; k < 4; ++k) s += view[i * 4 + k] * projection[k * 4 + j];
        v->m[i * 4 + j] = s;
    }
}
