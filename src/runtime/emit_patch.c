/* The game's own loop from a page's triangles to an execute buffer's points (1bbe9..1bfb3):
 * each point once, by its entry's matrix. It copies that matrix, all sixty-four bytes of it,
 * for every point, and reckons with the x87: a tenth of a frame. The same here, plainly. What
 * it leaves behind is what the game's leaves, but for the last bit or two of a position. */
#define RVA_emit_triangles 0x1bbe9
#define RVA_emit_after 0x1bfb3
#define EMIT_MOST 0x3f7 /* points, before another is begun */
static const BYTE entry_emit_triangles[10] = {0xa1, 0x50, 0x1d, 0xa3, 0x00, 0x3d, 0xf7, 0x03, 0x00, 0x00}; /* mov eax,[a31d50]; cmp eax,3f7h */
static const BYTE entry_emit_after[4] = {0x8b, 0x44, 0x24, 0x3c};
/* Where its tables are: as its code has them, distance_patch.c having moved some. */
static const struct { UINT rva; BYTE before[3]; } emit_operand[4] = {
    {0x1bc05, {0x8b, 0x04, 0x95}}, {0x1bc10, {0x8b, 0x04, 0x95}}, {0x1bc2c, {0x8b, 0x34, 0x95}}, {0x1bc60, {0x8d, 0xb4, 0x40}}};
static BYTE *emit_table(UINT i) { return *(BYTE **)(game + emit_operand[i].rva); }
__attribute__((used)) static void __cdecl emit_triangles(BYTE *frame) {
    int count = *(int *)(frame + 0x3c), i = *(int *)(frame + 0x30);
    const WORD *triangle = *(const WORD **)(frame + 0x10);
    UINT *list = *(UINT **)(frame + 0x18);
    const int *entry_of = (const int *)emit_table(0);
    int *made = (int *)emit_table(1);
    const float *const *source = (const float *const *)emit_table(2);
    const BYTE *entries = emit_table(3);
    int n = *(int *)(game + 0x631d50);
    WORD *out = *(WORD **)(game + 0x631d54);
    BYTE *points = *(BYTE **)(game + 0x53f190);
    int first = i;
    for (; i < count && n <= EMIT_MOST; ++i, triangle += 4, out += 4) {
        const BYTE *entry = entries + entry_of[triangle[0]] * 96; /* a triangle is of one */
        const float *m = (const float *)entry;
        for (UINT k = 0; k < 3; ++k) {
            UINT at = triangle[k];
            int as = made[at];
            if (as == -1) {
                const float *from = source[at];
                float *to = (float *)(points + n * 32), x = from[0], y = from[1], z = from[2];
                to[0] = x * m[0] + y * m[4] + z * m[8] + m[12];
                to[1] = x * m[1] + y * m[5] + z * m[9] + m[13];
                to[2] = x * m[2] + y * m[6] + z * m[10] + m[14];
                for (UINT j = 3; j < 8; ++j) ((DWORD *)to)[j] = ((const DWORD *)from)[j];
                if (*(const DWORD *)(entry + 0x58)) {
                    BYTE *c = (BYTE *)(to + 4);
                    c[2] = entry[0x5c]; c[1] = entry[0x5d]; c[0] = entry[0x5e];
                }
                made[at] = as = n++;
            }
            out[k] = (WORD)as;
        }
        out[3] = 0x700;
    }
    *list += (UINT)(i - first);
    *(int *)(frame + 0x30) = i;
    *(const WORD **)(frame + 0x10) = triangle;
    *(int *)(game + 0x631d50) = n;
    *(WORD **)(game + 0x631d54) = out;
}
__attribute__((used)) static void *emit_after;
__attribute__((naked)) static void emit_entry(void) {
    __asm__("movl %esp,%eax\n\tpushl %eax\n\tcall _emit_triangles\n\taddl $4,%esp\n\tjmpl *_emit_after");
}
static BOOL initialize_emit(void) {
    BYTE *at = game + RVA_emit_triangles;
    DWORD protection, ignored;
    if (!equal(at, entry_emit_triangles, sizeof(entry_emit_triangles)) || !equal(game + RVA_emit_after, entry_emit_after, sizeof(entry_emit_after))) return FALSE;
    for (UINT i = 0; i < 4; ++i) if (!equal(game + emit_operand[i].rva - 3, emit_operand[i].before, 3)) return FALSE;
    if (!VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &protection)) return FALSE;
    emit_after = game + RVA_emit_after;
    jump(at, (const void *)emit_entry);
    VirtualProtect(at, 5, protection, &ignored);
    FlushInstructionCache(GetCurrentProcess(), at, 5);
    return TRUE;
}
