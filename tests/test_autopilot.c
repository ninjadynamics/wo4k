/* race_ui_patch.c: F6, the autopilot. */
static void test_autopilot(BYTE *image) {
    static BYTE ships[15*240];
    BYTE *kept=*(BYTE **)(image+0x518030);SHORT kept_own=*(SHORT *)(image+0x664820);DWORD kept_pause=*(DWORD *)(image+0x89cb0);
    SHORT kept_key=*(SHORT *)(image+0x66496a);BOOL kept_race=refresh_race;
    for(UINT i=0;i<sizeof(ships);++i)ships[i]=0;
    BYTE *s=ships+3*240;
    *(BYTE **)(image+0x518030)=ships;*(SHORT *)(image+0x664820)=3;*(DWORD *)(image+0x89cb0)=0;refresh_race=TRUE;
    *(BYTE **)(s+0xec)=image+0x63680;*(SHORT *)(s+0x9a)=1000;*(SHORT *)(s+0x98)=100;*(WORD *)(s+0xaa)=50;*(WORD *)(s+0xb6)=2000;
    autopilot_on=FALSE;
    autopilot_frame(0.01f);
    if(*(BYTE **)(s+0xec)!=image+0x63680 || wo_sim_autopilot_held || autopilot_shown())ExitProcess(723); /* not asked for */
    *(SHORT *)(image+0x66496a)=0x40;detail_keys();
    if(!autopilot_on || *(SHORT *)(image+0x66496a)!=-1 || !autopilot_shown())ExitProcess(724);
    autopilot_frame(0.01f);
    /* Handed over, at the speed it had (450, of 2000 at most), its count held, its engine up. */
    if(*(BYTE **)(s+0xec)!=image+0x59450 || *(SHORT *)(s+0xc0)!=AUTOPILOT_COUNT || *(WORD *)(s+0x94)!=450 || !wo_sim_autopilot_held)ExitProcess(725);
    if(*(SHORT *)(s+0x98)<=100 || *(SHORT *)(s+0x98)>1000)ExitProcess(726);
    *(SHORT *)(s+0xc0)=5;for(UINT i=0;i<300;++i)autopilot_frame(0.01f);
    if(*(SHORT *)(s+0xc0)!=AUTOPILOT_COUNT || *(SHORT *)(s+0x98)!=1000)ExitProcess(727);
    /* Not while it is paused; not a ship that is being rescued, that waits for the start, that has finished. */
    *(DWORD *)(image+0x89cb0)=1;autopilot_frame(0.01f);if(wo_sim_autopilot_held)ExitProcess(728);*(DWORD *)(image+0x89cb0)=0;
    *(BYTE **)(s+0xec)=image+0x4c780;*(SHORT *)(s+0xc0)=7;autopilot_frame(0.01f);
    if(*(BYTE **)(s+0xec)!=image+0x4c780 || *(SHORT *)(s+0xc0)!=7 || wo_sim_autopilot_held)ExitProcess(729);
    *(BYTE **)(s+0xec)=image+0x59450;*(SHORT *)(s+0xc0)=0;autopilot_frame(0.01f);
    if(*(SHORT *)(s+0xc0) || wo_sim_autopilot_held)ExitProcess(730);
    /* Knocked out of it: taken again; a wreck is left. */
    *(BYTE **)(s+0xec)=image+0x63680;*(WORD *)(s+0xac)=4;autopilot_frame(0.01f);if(*(BYTE **)(s+0xec)!=image+0x63680)ExitProcess(731);
    *(WORD *)(s+0xac)=0;autopilot_frame(0.01f);if(*(BYTE **)(s+0xec)!=image+0x59450)ExitProcess(731);
    /* And given back, at once. */
    *(SHORT *)(s+0x76)=9;*(SHORT *)(image+0x66496a)=0x40;detail_keys();
    if(autopilot_on || *(BYTE **)(s+0xec)!=image+0x63680 || *(SHORT *)(s+0xc0) || *(SHORT *)(s+0x76) || wo_sim_autopilot_held || autopilot_shown())ExitProcess(732);
    for(UINT i=0;i<15;++i)if(i!=3 && *(DWORD *)(ships+i*240+0xec))ExitProcess(733); /* the others are the game's */
    *(BYTE **)(image+0x518030)=kept;*(SHORT *)(image+0x664820)=kept_own;*(DWORD *)(image+0x89cb0)=kept_pause;*(SHORT *)(image+0x66496a)=kept_key;refresh_race=kept_race;
}
