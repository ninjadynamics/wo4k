/* quick_race.c: a track by its name; what the menus leave for a race; nothing unless it is wanted. */
static UINT quick_test_menus;
static void __cdecl quick_test_front_end(BYTE *config,void *other){(void)config;(void)other;++quick_test_menus;}
static __attribute__((noinline)) void test_quick_race(BYTE *image) {
    static const DWORD rva[]={0x65c364,0x65c360,0x89c9c,0x664820,0x8c98c,0x89c70,0x89c78,0x8c760,0x8c758,0x65c330};
    DWORD kept[sizeof(rva)/sizeof(rva[0])];BYTE numbers[8];BOOL kept_pilot=autopilot_on;UINT track=9,kind=9;
    static const BYTE told[8]={1,8,13,20,2,17,6,7};
    for(UINT i=0;i<sizeof(rva)/sizeof(rva[0]);++i)kept[i]=*(DWORD *)(image+rva[i]);
    for(UINT i=0;i<8;++i)numbers[i]=image[0x8ca20+i];
    if(!equal(image+0x8ca20,told,8))ExitProcess(780);
    if(!quick_parse(L"valparaiso",&track,&kind) || track!=2 || kind!=1)ExitProcess(781);
    if(!quick_parse(L"Gare:0",&track,&kind) || track!=4 || kind!=0)ExitProcess(781);
    if(!quick_parse(L"sp",&track,&kind) || track!=7 || kind!=3)ExitProcess(781);
    if(!quick_parse(L"gare_deuropa",&track,&kind) || track!=4 || !quick_parse(L"talons_reach:2",&track,&kind) || track!=0 || kind!=2 || quick_parse(L"ga_x",&track,&kind))ExitProcess(781);
    if(quick_parse(L"",&track,&kind) || quick_parse(L"garex",&track,&kind) || quick_parse(L"gare:4",&track,&kind) || quick_parse(L"gare:00",&track,&kind) || quick_parse(L":1",&track,&kind))ExitProcess(782);
    static BYTE config[64];
    quick_race.wanted=FALSE;old_front_end=quick_test_front_end;quick_test_menus=0;
    quick_front_end(config,0);
    if(quick_test_menus!=1 || quick_title())ExitProcess(783); /* as ever */
    quick_race.wanted=TRUE;quick_race.track=2;quick_race.kind=1;autopilot_on=FALSE;
    if(!quick_title() || *(DWORD *)(image+0x89c78)!=2 || *(DWORD *)(image+0x8c760) || *(DWORD *)(image+0x8c758)!=1)ExitProcess(784);
    quick_front_end(config,0);
    if(quick_test_menus!=1 || config[0]!=2 || config[1]!=13 || config[3]!=1 || *(DWORD *)(image+0x65c364) || *(WORD *)(image+0x664820)!=9 || *(DWORD *)(image+0x8c98c)!=1 || *(DWORD *)(image+0x89c70)!=2 || !autopilot_on)ExitProcess(785);
    if(quick_title())ExitProcess(786); /* once */
    quick_front_end(config,0);if(quick_test_menus!=2)ExitProcess(786);
    quick_race.racing=FALSE;quick_race.begun.QuadPart=0;quick_frame(TRUE);if(quick_race.begun.QuadPart)ExitProcess(786);
    old_front_end=0;autopilot_on=kept_pilot;
    for(UINT i=0;i<sizeof(rva)/sizeof(rva[0]);++i)*(DWORD *)(image+rva[i])=kept[i];
    for(UINT i=0;i<8;++i)image[0x8ca20+i]=numbers[i];
}
