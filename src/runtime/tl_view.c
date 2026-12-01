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
