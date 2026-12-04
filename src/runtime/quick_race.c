/* For trying things: a race at once, driven by the autopilot. With WO2097_RACE in the environment
 * (Play --race does that), a track by its name or the beginning of it, and ":" and a class from 0 if
 * it is not to be the track's own, the game goes from its start to that race: no notice, intro,
 * title or menus. What the title and the menus leave for a race is left here: the attract mode's
 * races have no menus before them either. With WO2097_RACE_SECONDS the game ends by itself after
 * as many of them, as QUIT TO WINDOWS ends it. Afterwards, and without those, it is as ever. */
static const char *const quick_tracks[8]={"talons","sagarmatha","valparaiso","phenitia","gare","odessa","vostok","spilskinanke"}; /* as 0x8ca20 has their numbers */
static struct {BOOL wanted,racing;UINT track,kind,seconds;LARGE_INTEGER begun;} quick_race;
static BOOL quick_parse(const WCHAR *text,UINT *track,UINT *kind) {
    for(UINT i=0;i<8;++i) {
        UINT n=0;
        while(text[n] && text[n]!=L':' && quick_tracks[i][n] && (text[n]|32)==(WCHAR)quick_tracks[i][n])++n;
        if(n && text[n]==L'_' && !quick_tracks[i][n])while(text[n] && text[n]!=L':')++n; /* (as lighting.yaml has them) */
        if(!n || (text[n] && text[n]!=L':'))continue;
        *track=i;*kind=i/2;
        if(text[n]) {
            if(text[n+1]<L'0' || text[n+1]>L'3' || text[n+2])return FALSE;
            *kind=(UINT)(text[n+1]-L'0');
        }
        return TRUE;
    }
    return FALSE;
}
static void (__cdecl *old_front_end)(BYTE *,void *);
static void __cdecl quick_front_end(BYTE *config,void *other) {
    if(!quick_race.wanted){old_front_end(config,other);return;}
    quick_race.wanted=FALSE;quick_race.racing=TRUE;
    config[0]=(BYTE)quick_race.track;config[1]=game[0x8ca20+quick_race.track];config[3]=(BYTE)quick_race.kind;
    config[0x2d]=config[0x2e]=0;
    *(DWORD *)(game+0x65c364)=0; /* arcade */
    game[0x65c360]=0;game[0x89c9c]=0;
    *(WORD *)(game+0x664820)=9; /* FEISAR's */
    *(DWORD *)(game+0x8c98c)=1;
    *(DWORD *)(game+0x89c70)=2; /* to the race */
    if(!autopilot_on)autopilot_toggle();
    wo_render_event("quick_race",config[1]);
}
/* In place of the title. */
static BOOL quick_title(void) {
    if(!quick_race.wanted)return FALSE;
    *(DWORD *)(game+0x89c78)=2; /* its START */
    *(DWORD *)(game+0x8c760)=0; /* the menus are next */
    *(DWORD *)(game+0x8c758)=1; /* it has been */
    return TRUE;
}
/* At every presented frame. */
static void quick_frame(BOOL race) {
    LARGE_INTEGER now;
    if(!quick_race.racing || !quick_race.seconds)return;
    if(!race){quick_race.begun.QuadPart=0;return;}
    QueryPerformanceCounter(&now);
    if(!quick_race.begun.QuadPart)quick_race.begun=now;
    if((double)(now.QuadPart-quick_race.begun.QuadPart)<(double)refresh_frequency.QuadPart*quick_race.seconds)return;
    quick_race.racing=FALSE;
    wo_render_event("quick_race_over",quick_race.seconds);
    scene_leaving=TRUE; /* (the game lets the level go while it draws its last frames: scene_lighting.c) */
    *(DWORD *)(game+0x65c330)=1;*(DWORD *)(game+0x89c70)=1;*(DWORD *)(game+0x65c364)=0x63; /* 1a7e2 */
    PostQuitMessage(0);
}
static void initialize_quick_race(void) {
    static const BYTE entry[]={0x81,0xec,0xd4,0x06,0x00,0x00},frames[]={0x46,0x81,0xfe,0x2c,0x01,0x00,0x00};
    WCHAR text[40];
    UINT n=GetEnvironmentVariableW(L"WO2097_RACE",text,40);
    if(!n || n>=40)return;
    if(!refresh_active || !old_title_screen || !quick_parse(text,&quick_race.track,&quick_race.kind) ||
       !equal(game+0x33230,entry,sizeof(entry)) || !equal(game+0x3012c,frames,sizeof(frames))){wo_render_event("quick_race_refused",1);return;}
    old_front_end=(void *)hook(0x33230,entry,sizeof(entry),quick_front_end);
    if(!old_front_end)return;
    DWORD protection;
    if(VirtualProtect(game+0x3012f,4,PAGE_EXECUTE_READWRITE,&protection)) { /* the notice: for a frame */
        *(DWORD *)(game+0x3012f)=1;
        VirtualProtect(game+0x3012f,4,protection,&protection);FlushInstructionCache(GetCurrentProcess(),game+0x3012f,4);
    }
    movie_intro_seen=TRUE;
    n=GetEnvironmentVariableW(L"WO2097_RACE_SECONDS",text,40);
    if(n && n<6)for(UINT i=0;i<n && text[i]>=L'0' && text[i]<=L'9';++i)quick_race.seconds=quick_race.seconds*10+(UINT)(text[i]-L'0');
    quick_race.wanted=TRUE;
    wo_render_event("quick_race_wanted",quick_race.track);
}
