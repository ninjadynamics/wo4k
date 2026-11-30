/* DDrawCompat 0.7.2 tells DirectDraw that no card has more than 512 MB of its own and as much of
 * the computer's (KernelModeThunks.cpp, queryAdapterInfo), for games that would take more for a
 * negative number: a thousand megabytes in all, of which this game's pages take nearly all, and
 * whatever is wanted then is refused (DDERR_OUTOFVIDEOMEMORY) with most of the card free. This
 * game counts in pieces of 128 KB, in 16 bits: it is right up to 4 GB. The first of the two limits
 * is made three; its file stays as it is. Only at that very code: any other is left alone. */
#define VIDEO_CAP_RVA 0x9fc13u
#define VIDEO_CAP_COMPARED 8u /* where in it the limit is, twice */
#define VIDEO_CAP_TAKEN 15u
#define VIDEO_CAP_OWN 0x20000000u
#define VIDEO_CAP 0xc0000000u
static const BYTE video_cap_code[] = {
    0x85, 0xd2, 0x72, 0x11, 0x77, 0x08, 0x81, 0xf9, 0, 0, 0, 0x20, 0x76, 0x07, 0xb9, 0, 0, 0, 0x20, 0x33, 0xd2, 0x89, 0x0e, 0x89, 0x56, 0x04, /* the card's */
    0x8b, 0x50, 0x04, 0x8b, 0x08, 0x85, 0xd2, 0x72, 0x11, 0x77, 0x08, 0x81, 0xf9, 0, 0, 0, 0x20, 0x76, 0x07, 0xb9, 0, 0, 0, 0x20, 0x33, 0xd2, 0x89, 0x08, 0x89, 0x50, 0x04}; /* and the computer's */
static BOOL video_memory_is(const BYTE *at) {
    for (UINT i = 0; i < sizeof(video_cap_code); ++i) if (at[i] != video_cap_code[i]) return FALSE;
    return TRUE;
}
/* `ddraw`: as it is loaded. Before anything is created. */
static BOOL video_memory_lift(BYTE *ddraw) {
    if (!ddraw || *(const WORD *)ddraw != 0x5a4d) return FALSE;
    const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(ddraw + ((const IMAGE_DOS_HEADER *)ddraw)->e_lfanew);
    if (nt->Signature != 0x4550 || nt->OptionalHeader.SizeOfImage < VIDEO_CAP_RVA + sizeof(video_cap_code)) return FALSE;
    BYTE *at = ddraw + VIDEO_CAP_RVA;
    DWORD protection, ignored;
    if (!video_memory_is(at) || !VirtualProtect(at, sizeof(video_cap_code), PAGE_EXECUTE_READWRITE, &protection)) return FALSE;
    *(DWORD *)(at + VIDEO_CAP_COMPARED) = VIDEO_CAP;
    *(DWORD *)(at + VIDEO_CAP_TAKEN) = VIDEO_CAP;
    VirtualProtect(at, sizeof(video_cap_code), protection, &ignored);
    FlushInstructionCache(GetCurrentProcess(), at, sizeof(video_cap_code));
    return TRUE;
}
