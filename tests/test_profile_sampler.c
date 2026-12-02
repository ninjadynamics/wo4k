/* profile_sampler.c: nothing without its file; with it, where the thread was. */
static DWORD profile_test_spin(DWORD ms) {
    LARGE_INTEGER a,b,f;DWORD n=0;QueryPerformanceFrequency(&f);QueryPerformanceCounter(&a);
    do{for(volatile UINT i=0;i<20000;++i)++n;QueryPerformanceCounter(&b);}while((double)(b.QuadPart-a.QuadPart)*1000.0<(double)f.QuadPart*ms);
    return n;
}
static void test_profile_sampler(void) {
    WCHAR kept=ui_hd_game_root[0];
    ui_hd_game_root[0]=0; /* (no such file here) */
    profile_frame(FALSE);if(profile.asked)ExitProcess(692); /* not before a race */
    profile_frame(TRUE);profile_report();if(!profile.asked || profile.on || profile.thread)ExitProcess(693);
    ui_hd_game_root[0]=kept;
    /* A place in the mod is told from one in the game and from elsewhere, and added up. */
    DWORD kind;
    profile.own=profile_base((const void *)profile_run,&kind);
    DWORD at=(DWORD)(UINT_PTR)profile_test_spin;
    profile_add(at,0,0);profile_add(at,0,0);profile_add(at,3,0);profile_add((DWORD)(UINT_PTR)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"Sleep"),0,0);
    UINT mine=0,others=0,places=0;
    for(UINT i=0;i<PROFILE_SLOTS;++i)if(profile.slot[i].hits){++places;if(profile.slot[i].key==((at&~63u)|1u))mine+=profile.slot[i].hits;else if(profile.slot[i].key==((at&~63u)|7u)){if(profile.slot[i].hits!=1)ExitProcess(694);}else if(!(profile.slot[i].key&1))others+=profile.slot[i].hits;}
    if(places!=3 || mine!=2 || others!=1)ExitProcess(694);
    for(UINT i=0;i<PROFILE_SLOTS;++i)profile.slot[i].key=profile.slot[i].hits=0;
    (void)profile_test_spin;
}
