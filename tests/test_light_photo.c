/* Included by test_render_init.c: a track whose light is kept as a photograph has it. */
static void test_light_photo(void){
    const LbTrack *keep=lb_now;LbTrack here;RtVec3 was=rt_ctx.sun_dir;BOOL valid=lb_valid,baked=rt_baked_valid;
    rt_zero(&here,sizeof(here));lb_now=&here;
    /* The shoulder leaves alone what is under it, stays under its ceiling, and keeps order and hue. */
    float last=0;
    for(UINT k=1;k<60;++k){
        float top=0.05f*(float)k,c[3]={top,top*0.5f,top*0.25f};
        lb_shoulder(c,1.95f);
        if(top<1.28f && rt_fabs(c[0]-top)>1e-4f)ExitProcess(916);
        if(c[0]>=1.95f || c[0]<=last || rt_fabs(c[1]-0.5f*c[0])>1e-3f || rt_fabs(c[2]-0.25f*c[0])>1e-3f)ExitProcess(917);
        last=c[0];
    }
    /* Sun and shade stay apart on a picture that is helped; without the key nothing is changed. */
    float sun[3]={1.35f,1.35f,1.35f},shade[3]={0.55f,0.55f,0.55f},old[3]={1.2f,0.9f,0.6f};
    lb_photo(sun,1.95f,1.95f,1);lb_photo(shade,1.95f,1.95f,1);
    if(sun[0]>1.95f || sun[0]<1.5f || shade[0]<0.95f || shade[0]>0.97f || sun[0]<1.7f*shade[0])ExitProcess(918);
    lb_photo(old,1.0f,1.95f,0);if(old[0]!=1.2f || old[1]!=0.9f || old[2]!=0.6f)ExitProcess(919);
    float over[3]={3.4f,1.7f,0};lb_photo(over,1.95f,1.9f,0.2f);if(over[0]>1.901f || rt_fabs(over[1]-0.5f*over[0])>1e-3f)ExitProcess(920); /* and nothing is past its picture's most, between the two */
    /* The backdrop: from the front away from the sun, its shaded side under it, the sky bright round it. */
    rt_ctx.sun_dir=rv3_norm(rv3(1,0.8f,0));
    lb_valid=rt_baked_valid=TRUE;
    if(lb_backdrop_lit())ExitProcess(921);
    here.photo=1;
    if(!lb_backdrop_lit())ExitProcess(921);
    float front=lb_backdrop_light(-100,-5,0),side=lb_backdrop_light(0,-5,100),back=lb_backdrop_light(100,-5,0);
    if(front<0.98f || front>1.06f || side>=front-0.15f || back>=side-0.15f || back<0.45f)ExitProcess(922);
    if(lb_backdrop_light(100,-100,0)<=lb_backdrop_light(-100,-100,0)+0.05f)ExitProcess(923);
    if(rt_fabs(lb_backdrop_light(0,-100,0)-1)>0.01f || lb_backdrop_light(0,0,0)!=1.0f)ExitProcess(924); /* overhead there is no side to it */
    here.photo=0;if(lb_backdrop_light(100,-5,0)!=1.0f)ExitProcess(925);
    {   /* and the key is read for its track alone */
        static const char t[]="[nrace02] a\nsun 5 5 5\n[nrace03] b\nphoto 0.5\noutside 0.4\n";
        static LbTrack tracks[SCENE_TRACK_SLOTS];
        for(UINT i=0;i<SCENE_TRACK_SLOTS;++i)copy((BYTE *)(tracks+i),(const BYTE *)(lb_track+i),sizeof(LbTrack));
        UINT sources=lb_sources;
        lb_parse(t,sizeof(t)-1);
        if(lb_track[2].photo!=0 || lb_track[3].photo!=0.5f || rt_fabs(lb_track[3].outside-0.4f)>1e-4f)ExitProcess(926);
        for(UINT i=0;i<SCENE_TRACK_SLOTS;++i)copy((BYTE *)(lb_track+i),(const BYTE *)(tracks+i),sizeof(LbTrack));
        lb_sources=sources;
    }
    lb_now=keep;rt_ctx.sun_dir=was;lb_valid=valid;rt_baked_valid=baked;
}
