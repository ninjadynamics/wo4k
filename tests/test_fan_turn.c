/* Included by test_render_init.c: a fan is turned as its plate. */
static void __cdecl fan_test_native(BYTE **all,int count){ /* as the game's: spun, and the angle on */
    float spin[9];rotation_float(spin,0,0,0,*(SHORT *)(game+0x89b1c));
    for(int i=0;i<count;++i)for(UINT k=0;k<9;++k)((SHORT *)*(BYTE **)(all[i]+0x30))[k]=(SHORT)(spin[k]*4096);
    *(SHORT *)(game+0x89b1c)+=100;
}
static void test_fan_turn(BYTE *image){
    static BYTE fan[128],skeleton[128],plate[128],plate_skeleton[128],post[128],post_skeleton[128],config[64];
    static float points[16][8],round[16][8];
    static BYTE *all[1],*lists[4];
    BYTE *was_lists[4],*was_config=*(BYTE **)(image+0x517958);SHORT was_count=*(SHORT *)(image+0x8c1e4),was_angle=*(SHORT *)(image+0x89b1c);
    BOOL was_rotations=rotations_active;FansFn was_fans=old_fans;
    if(!old_fans || image[0x117c0]!=0xe9 || image+0x117c0+5+*(LONG *)(image+0x117c1)!=(BYTE *)fans)ExitProcess(880);
    for(UINT i=0;i<4;++i)was_lists[i]=((BYTE **)(image+0x517de0))[i];
    /* The big plate of Talon's Reach: 15 degrees round, and thin. */
    for(UINT i=0;i<16;++i) {
        float along=(i&1?1.0f:-1.0f)*(0.2f+0.03f*(float)(i>>2)),thick=(i&2?0.004f:-0.004f);
        points[i][0]=along*0.9659f-thick*0.2588f;points[i][1]=i&4?0.7f:-0.7f;points[i][2]=along*0.2588f+thick*0.9659f;
        round[i][0]=i&1?0.3f:-0.3f;round[i][2]=i&2?0.3f:-0.3f;
    }
    float heading;
    if(!fan_heading(points[0],16,&heading) || heading<0.2608f || heading>0.2628f)ExitProcess(881);
    if(fan_heading(round[0],16,&heading) || fan_heading(points[0],3,&heading) || fan_heading(0,16,&heading))ExitProcess(882); /* not a plate */
    *(BYTE **)(fan+0x30)=skeleton;*(BYTE **)(plate+0x30)=plate_skeleton;*(BYTE **)(post+0x30)=post_skeleton;
    *(float **)(plate+0x2c)=points[0];*(SHORT *)(plate+0x10)=16;*(float **)(post+0x2c)=points[0];*(SHORT *)(post+0x10)=16;
    plate[0]='h';plate[1]='f';plate[2]='a';plate[3]='n';post[0]='h';post[1]='p';post[2]='i';post[3]='p';
    const LONG at[3]={-60544,-2576,-23654},by[3]={-60489,-2576,-24020};
    for(UINT i=0;i<3;++i){((LONG *)(skeleton+0x14))[i]=at[i];((LONG *)(plate_skeleton+0x14))[i]=by[i];((LONG *)(post_skeleton+0x14))[i]=at[i];}
    lists[0]=post;*(BYTE **)(post+0x3c)=plate;*(BYTE **)(image+0x517de0)=lists[0];*(SHORT *)(image+0x8c1e4)=1;
    *(BYTE **)(image+0x517958)=config;config[1]=1;all[0]=fan;
    for(UINT i=0;i<FAN_MOST;++i)fan_known[i].skeleton=0;
    rotations_active=TRUE;old_fans=fan_test_native;
    *(SHORT *)(image+0x89b1c)=300;
    ((FansFn)(image+0x117c0))(all,1);
    if(*(SHORT *)(image+0x89b1c)!=400)ExitProcess(883); /* the game's own step */
    /* Its axis is the plate's, and it still spins by the game's angle. */
    const SHORT *m=(const SHORT *)skeleton;
    if(m[2]<-1062 || m[2]>-1058 || m[5] || m[8]<3954 || m[8]>3959)ExitProcess(884);
    float s=render_sin(300),c=render_cos(300);
    if(m[4]<(LONG)(c*4096)-2 || m[4]>(LONG)(c*4096)+2 || m[3]<(LONG)(s*4096)-2 || m[3]>(LONG)(s*4096)+2)ExitProcess(885);
    const float *exact=cached_rotation(skeleton);
    if(!exact || exact[2]<-0.2590f || exact[2]>-0.2586f || !*(WORD *)(skeleton+0x40))ExitProcess(886); /* and so it is drawn */
    /* No plate near, another track: as ever. */
    for(UINT i=0;i<FAN_MOST;++i)fan_known[i].skeleton=0;
    ((LONG *)(plate_skeleton+0x14))[0]+=5000;
    ((FansFn)(image+0x117c0))(all,1);if(m[2] || m[8]!=4096)ExitProcess(887);
    for(UINT i=0;i<FAN_MOST;++i)fan_known[i].skeleton=0;
    ((LONG *)(plate_skeleton+0x14))[0]-=5000;config[1]=8;
    ((FansFn)(image+0x117c0))(all,1);if(m[2] || m[8]!=4096)ExitProcess(888);
    for(UINT i=0;i<FAN_MOST;++i)fan_known[i].skeleton=0;
    for(UINT i=0;i<4;++i)((BYTE **)(image+0x517de0))[i]=was_lists[i];
    *(SHORT *)(image+0x8c1e4)=was_count;*(SHORT *)(image+0x89b1c)=was_angle;*(BYTE **)(image+0x517958)=was_config;
    rotations_active=was_rotations;old_fans=was_fans;forget_rotation(skeleton);
}
