/* What a buffer's finishing works with. The game's own thread has one; a buffer that is finished
 * elsewhere (tl_patch.c) has that of who is at it, which is found by the thread. */
#define LAYER_MOST 8192u
#define SCRATCH_PLACES 9216u
typedef struct Scratch {
    BYTE kind[65536];            /* what each vertex is, by its tag, worked out once: the kinds of */
    const void *kind_of;         /* effect_triangle_kind, then the bake's tones. Other buffers go by the tags. */
    UINT kind_count, kind_mask;
    BOOL grouped;                /* the batch goes by layers: distance_patch.c */
    BYTE layer_list[LAYER_MOST * 8], layer_of[LAYER_MOST];
    WORD white[16384];
    BYTE rewritten[131072];
    BYTE usage[65536];
    BYTE *hd[3]; /* ui_hd.c; 0: the game's own thread's */
    BYTE hd_tiers[LAYER_MOST];
    WORD hd_map[65536];
    DWORD place[SCRATCH_PLACES], stamp; /* queue_jobs.c: where a point has been put, and of which buffer that is */
} Scratch;
#define SCRATCH_HD (1024u * 1024u)
#define SCRATCH_HD_LESS 131072u
static BYTE scratch_hd[3][SCRATCH_HD];
static Scratch scratch_own;
static DWORD scratch_at; /* where a thread's is told, in its own block; 0: nobody but the game's has one */
static __inline__ Scratch *scratch(void) {
    Scratch *s;
    if (!scratch_at) return &scratch_own;
    __asm__("movl %%fs:(%1),%0" : "=r"(s) : "r"(scratch_at));
    return s ? s : &scratch_own;
}
static __inline__ BYTE *scratch_hd_at(UINT i) { Scratch *s = scratch(); return s->hd[i] ? s->hd[i] : scratch_hd[i]; }
static __inline__ UINT scratch_hd_room(void) { return scratch()->hd[0] ? SCRATCH_HD_LESS : SCRATCH_HD; }
#define vertex_kind (scratch()->kind)
#define vertex_kind_of (scratch()->kind_of)
#define vertex_kind_count (scratch()->kind_count)
#define vertex_kind_mask (scratch()->kind_mask)
#define layers_grouped (scratch()->grouped)
#define layer_triangles (scratch()->layer_list)
#define layer_kind (scratch()->layer_of)
#define ps1_white_indices (scratch()->white)
#define shadow_instructions (scratch()->rewritten)
#define scene_light_usage (scratch()->usage)
#define ui_hd_source scratch_hd_at(0)
#define ui_hd_instructions scratch_hd_at(1)
#define ui_hd_deferred scratch_hd_at(2)
#define ui_hd_tri_tiers (scratch()->hd_tiers)
#define ui_hd_vertex_map (scratch()->hd_map)
static BOOL scratch_ready(void) { /* may other threads have theirs? */
    static BOOL asked;
    if (!asked) {
        DWORD slot = TlsAlloc();
        asked = TRUE;
        if (slot < 64) scratch_at = 0xe10u + slot * 4u; /* TlsSlots of the thread's environment block */
    }
    return scratch_at != 0;
}
static void scratch_use(Scratch *s) { TlsSetValue((scratch_at - 0xe10u) / 4u, s); } /* 0: the game's */
static Scratch *scratch_make(void) {
    Scratch *s = (Scratch *)VirtualAlloc(0, sizeof(Scratch) + 3u * SCRATCH_HD_LESS, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!s) return 0;
    for (UINT i = 0; i < 3; ++i) s->hd[i] = (BYTE *)(s + 1) + i * SCRATCH_HD_LESS;
    return s;
}
/* A buffer that has been filled, and how it is to be finished. */
typedef struct Finishing { BYTE *buffer, *start, *end; UINT size, count; } Finishing;
typedef struct FinishHow { DWORD handle15, handle16; BOOL graded, flash, grouped; } FinishHow;
