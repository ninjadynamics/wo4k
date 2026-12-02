/* frame_motion.c: what is drawn between two ticks, and put back after. */
static BYTE motion_test_seen[MOTION_PARTICLES*MOTION_PARTICLE],motion_test_birds[MOTION_BIRDS*32],motion_test_weapons[MOTION_WEAPONS*MOTION_WEAPON];
static LONG motion_test_ends[7];
static UINT motion_test_calls,motion_test_hud[3];
static BYTE *motion_test_drops,*motion_test_flock;
static void __cdecl motion_test_particles(BYTE *d,BYTE *c,int n){(void)c;(void)n;++motion_test_calls;copy(motion_test_seen,d,sizeof(motion_test_seen));
    for(UINT p=0;p<MOTION_PARTICLES;++p)for(UINT i=0;i<3;++i)((LONG *)(d+p*MOTION_PARTICLE+28))[i]=((LONG *)(d+p*MOTION_PARTICLE+16))[i];} /* (as the game does) */
static void __cdecl motion_test_flock_draw(void){++motion_test_calls;copy(motion_test_birds,motion_test_flock,sizeof(motion_test_birds));}
static void __cdecl motion_test_effects(BYTE *w,BYTE *s){(void)s;++motion_test_calls;copy(motion_test_weapons,w,sizeof(motion_test_weapons));}
static float motion_test_found[2][3],motion_test_made[2][3];static BOOL motion_test_makes;
static void __cdecl motion_test_bolt(LONG *at,int kind){(void)at;(void)kind;for(UINT k=0;k<2;++k)for(UINT i=0;i<3;++i){motion_test_found[k][i]=bolt_corner(k)[i];if(motion_test_makes)bolt_corner(k)[i]=motion_test_made[k][i];}++motion_test_calls;copy((BYTE *)motion_test_ends,game+0x666730+(UINT)(*(int *)(game+0x899f0)+1)*188u,28);++*(int *)(game+0x899f0);}
static int motion_test_blend;static BYTE motion_test_colour;
static void __cdecl motion_test_quad(float z,const BYTE *p,int blend){(void)z;motion_test_blend=blend;motion_test_colour=p[4];}
static void __cdecl motion_test_set(BYTE *s){(void)s;for(UINT i=0;i<9;++i)((SHORT *)(game+0x4e1ed0))[i]=77;}
static void test_frame_motion(BYTE *image){
    /* Hooked, and only where the game's own code is. */
    const struct {UINT at;const void *to;} want[]={{RVA_particles,particles},{RVA_birds,birds},{RVA_flares,flares},{RVA_rocket_flare,rocket_flare},{RVA_mine_flare,mine_flare},{RVA_weapon_effects,weapon_effects},{RVA_bolt,bolt},{RVA_set_matrix,set_matrix}};
    if(!motion_active)ExitProcess(650);
    for(UINT i=0;i<sizeof(want)/sizeof(want[0]);++i)if(image[want[i].at]!=0xe9 || image+want[i].at+5+*(LONG *)(image+want[i].at+1)!=(const BYTE *)want[i].to)ExitProcess(651);
    BOOL saved_refresh=refresh_active,saved_race=refresh_race,saved_sim=simulation_active,saved_pose=refresh_pose_valid,saved_sampled=motion_sampled;
    DWORD saved_epoch=refresh_epoch,saved_view=*(DWORD *)(image+0x8c98c),saved_paused=*(DWORD *)(image+0x89cb0);
    float saved_alpha=refresh_alpha;
    BYTE *saved_lens=*(BYTE **)(image+0x665110),*saved_ships=*(BYTE **)(image+0x518030),*saved_weapons=*(BYTE **)(image+0x518290),*saved_flock=*(BYTE **)(image+0x666320),*saved_camera=*(BYTE **)(image+0x517bf0),*saved_root=*(BYTE **)(image+0x518040);
    BYTE *saved_quads=*(BYTE **)(image+0x66ad34);SHORT saved_own=*(SHORT *)(image+0x664820),saved_page=*(SHORT *)(image+0x524130);
    MotionParticlesFn saved_particles=old_particles;RefreshVoidFn saved_birds=old_birds;MotionPairFn saved_effects=old_weapon_effects;MotionBoltFn saved_bolt=old_bolt;MotionMatrixFn saved_set=old_set_matrix;
    static BYTE eye[128],ships[15*240],weapons[MOTION_WEAPONS*MOTION_WEAPON],drops[MOTION_PARTICLES*MOTION_PARTICLE],flock[MOTION_BIRDS*32],root[128],camera[128];
    static BYTE *lens[2];
    refresh_active=refresh_race=refresh_pose_valid=TRUE;simulation_active=FALSE;*(DWORD *)(image+0x8c98c)=1;*(DWORD *)(image+0x89cb0)=0;
    lens[0]=eye;*(BYTE ***)(image+0x665110)=lens;*(BYTE **)(image+0x518030)=ships;*(BYTE **)(image+0x518290)=weapons;*(BYTE **)(image+0x666320)=flock;*(SHORT *)(image+0x664820)=2;
    old_particles=motion_test_particles;old_birds=motion_test_flock_draw;old_weapon_effects=motion_test_effects;old_bolt=motion_test_bolt;old_set_matrix=motion_test_set;
    for(UINT i=0;i<3;++i){((LONG *)(eye+0x14))[i]=1000*(LONG)(i+1);camera_current[i]=(float)(1000*(i+1));camera_previous[i]=camera_current[i]-(float)(40*(i+1));}
    /* Particles: a part of a tick back, with a whole tick's way behind them, the camera's and their own. */
    motion_test_drops=drops;
    for(UINT p=0;p<MOTION_PARTICLES;++p){
        BYTE *d=drops+p*MOTION_PARTICLE;rt_zero(d,MOTION_PARTICLE);
        d[0]=3;d[1]=1;((LONG *)(d+4))[0]=160;((LONG *)(d+4))[1]=480;((LONG *)(d+4))[2]=-8;
        for(UINT i=0;i<3;++i)((LONG *)(d+16))[i]=(LONG)(p*10+i);
        *(LONG *)(d+40)=p==5?0:7;
    }
    float last=0;
    for(UINT k=0;k<=4;++k){
        refresh_alpha=(float)k*0.25f;particles(drops,0,0);
        const BYTE *d=motion_test_seen+8*MOTION_PARTICLE;const LONG *at=(const LONG *)(d+16),*from=(const LONG *)(d+28);
        if(rt_fabs((float)at[1]-(81.0f-480.0f*(1-refresh_alpha)))>0.51f || rt_fabs((float)at[0]-(80.0f-160.0f*(1-refresh_alpha)))>0.51f)ExitProcess(652);
        for(UINT i=0;i<3;++i)if(from[i]!=at[i]-((const LONG *)(d+4))[i]+((LONG *)(eye+0x14))[i]-(LONG)(40*(i+1)))ExitProcess(653);
        if(k && rt_fabs((float)at[1]-last-120.0f)>1.01f)ExitProcess(654); /* the same step every frame */
        last=(float)at[1];
        if(((LONG *)(drops+8*MOTION_PARTICLE+16))[1]!=81 || ((LONG *)(drops+8*MOTION_PARTICLE+28))[0]!=80+1000 || ((LONG *)(motion_test_seen+5*MOTION_PARTICLE+16))[1]!=51)ExitProcess(655); /* put back; what is over is let be */
    }
    refresh_alpha=0.25f;*(DWORD *)(image+0x89cb0)=1;particles(drops,0,0);
    if(((LONG *)(motion_test_seen+8*MOTION_PARTICLE+16))[1]!=81)ExitProcess(656); /* paused */
    *(DWORD *)(image+0x89cb0)=0;
    refresh_race=FALSE;particles(drops,0,0);if(((LONG *)(motion_test_seen+8*MOTION_PARTICLE+16))[1]!=81)ExitProcess(657);refresh_race=TRUE;
    /* Birds, likewise; and where on the screen, between its points. */
    motion_test_flock=flock;
    for(UINT b=0;b<MOTION_BIRDS;++b)for(UINT i=0;i<3;++i){((LONG *)(flock+b*32))[i]=(LONG)(b*100+i);((LONG *)(flock+b*32+12))[i]=(LONG)(i*64+20);}
    birds();
    if(((LONG *)(motion_test_birds+3*32))[1]!=301-63 || ((LONG *)(flock+3*32))[1]!=301 || motion_birds)ExitProcess(658);
    float x,y,depth=0.1f;
    if(motion_bird(flock,&x,&y,&depth))ExitProcess(659); /* none is being drawn */
    static BYTE quads[40*80];
    *(BYTE **)(image+0x66ad34)=quads;*(SHORT *)(image+0x524130)=1;motion_birds=flock;
    if(motion_bird(quads+40*0,&x,&y,&depth) || motion_bird(quads+40*2,&x,&y,&depth) || motion_bird(quads+13,&x,&y,&depth) || motion_bird(quads+40*(1+64),&x,&y,&depth))ExitProcess(660); /* not one's */
    if(!motion_bird(quads+40*(1+6),&x,&y,&depth))ExitProcess(681);
    motion_birds=0;
    /* Drawn solid, at three quarters of its picture. */
    BYTE *saved_list=*(BYTE **)(image+0x87038);*(BYTE **)(image+0x87038)=0;
    motion_birds=flock;rt_zero(quads+40*7,40);quads[40*7+4]=quads[40*7+5]=quads[40*7+6]=0x60;
    {QuadFn saved_quad=old_quad;old_quad=motion_test_quad;motion_test_blend=9;quad(0.1f,quads+40*7,1);old_quad=saved_quad;}
    if(motion_test_blend!=0 || motion_test_colour!=0xc0 || quads[40*7+4]!=0x60 || particle_motion_x || particle_motion_y)ExitProcess(682);
    motion_birds=0;
    {QuadFn saved_quad=old_quad;old_quad=motion_test_quad;quad(0.1f,quads+40*7,1);old_quad=saved_quad;}
    *(BYTE **)(image+0x87038)=saved_list;
    if(motion_test_blend!=1 || motion_test_colour!=0x60)ExitProcess(683); /* (another's is as it was) */
    /* Weapons and bolts: from where they were a tick ago to where they are. */
    refresh_epoch=100;motion_sampled=FALSE;
    for(UINT w=0;w<MOTION_WEAPONS;++w){BYTE *r=weapons+w*MOTION_WEAPON;rt_zero(r,MOTION_WEAPON);if(w<3){*(SHORT *)r=5;*(DWORD *)(r+0x44)=0x1234;for(UINT i=0;i<3;++i)((LONG *)(r+0x2c))[i]=(LONG)(w*1000);}}
    motion_sample();
    ++refresh_epoch;
    ((LONG *)(weapons+0x2c))[0]+=400;((LONG *)(weapons+MOTION_WEAPON+0x2c))[2]+=400;*(DWORD *)(weapons+MOTION_WEAPON+0x44)=0x5678; /* another in its place */
    ((LONG *)(weapons+2*MOTION_WEAPON+0x2c))[1]+=90000;
    refresh_alpha=0.25f;weapon_effects(weapons,ships);
    if(((LONG *)(motion_test_weapons+0x2c))[0]!=100 || ((LONG *)(motion_test_weapons+MOTION_WEAPON+0x2c))[2]!=1400 || ((LONG *)(motion_test_weapons+2*MOTION_WEAPON+0x2c))[1]!=92000 || ((LONG *)(weapons+0x2c))[0]!=400)ExitProcess(661);
    *(int *)(image+0x899f0)=3;
    LONG *ends=(LONG *)(image+0x666730+4*188);
    for(UINT i=0;i<7;++i)ends[i]=(LONG)(50+i);
    bolt((LONG *)(weapons+0x2c),0);
    if(motion_test_ends[0]!=50-300 || motion_test_ends[4]!=54-300 || motion_test_ends[1]!=51 || motion_test_ends[3]!=53 || ends[0]!=50 || ends[4]!=54)ExitProcess(662);
    for(UINT i=0;i<3;++i){ship_previous[4][i]=0;ship_current[4][i]=i==2?800.0f:0;}
    bolt((LONG *)(ships+4*240+0x40),1);
    if(((LONG *)motion_test_ends)[2]==0 && motion_test_ends[6]==0)ExitProcess(663);
    /* An arc's tips: what others left is not what they lead to. */
    {
        LONG *own=(LONG *)(ships+4*240+0x40),*other=(LONG *)(ships+5*240+0x40),*weapon=(LONG *)(weapons+0x2c);
        for(UINT i=0;i<3;++i){ship_previous[4][i]=ship_current[4][i]=ship_previous[5][i]=ship_current[5][i]=0;own[i]=(LONG)(20000+i*1000);other[i]=-30000;}
        for(UINT i=0;i<sizeof(bolt_tips);++i)((BYTE *)bolt_tips)[i]=0;
        bolt_last=0;motion_test_makes=TRUE;
        for(UINT k=0;k<2;++k)for(UINT i=0;i<3;++i){bolt_corner(k)[i]=500.0f;motion_test_made[k][i]=((float)own[i]+(float)(1000*(i+1))+(float)(64*(k+1)))/4096.0f;}
        *(int *)(image+0x899f0)=3;bolt(own,0); /* none yet: to the ship itself */
        for(UINT k=0;k<2;++k)for(UINT i=0;i<3;++i)if(rt_fabs(motion_test_found[k][i]-((float)own[i]+(float)(1000*(i+1)))/4096.0f)>0.001f)ExitProcess(800);
        *(int *)(image+0x899f0)=3;bolt(own,1); /* the next of them: as it was left */
        if(!equal((const BYTE *)motion_test_found,(const BYTE *)motion_test_made,sizeof(motion_test_made)))ExitProcess(801);
        *(int *)(image+0x899f0)=3;bolt(other,0); /* another ship's, far off: not to this one's */
        for(UINT i=0;i<3;++i)if(rt_fabs(motion_test_found[0][i]-((float)other[i]+(float)(1000*(i+1)))/4096.0f)>0.001f)ExitProcess(802);
        for(UINT k=0;k<2;++k)for(UINT i=0;i<3;++i)bolt_corner(k)[i]=-70.0f; /* a shadow's */
        own[0]+=4096;
        *(int *)(image+0x899f0)=3;bolt(own,0); /* as its last, where it is now */
        for(UINT k=0;k<2;++k)for(UINT i=0;i<3;++i)if(rt_fabs(motion_test_found[k][i]-((float)own[i]+(float)(1000*(i+1))+(float)(64*(k+1)))/4096.0f)>0.001f)ExitProcess(803);
        for(UINT k=0;k<2;++k)for(UINT i=0;i<3;++i)bolt_corner(k)[i]=-70.0f;
        *(int *)(image+0x899f0)=3;bolt(weapon,0); /* a weapon's have their own */
        for(UINT i=0;i<3;++i)if(motion_test_found[0][i]<-20.0f)ExitProcess(804);
        refresh_pose_valid=FALSE; /* and where nothing is moved between ticks */
        for(UINT k=0;k<2;++k)for(UINT i=0;i<3;++i)bolt_corner(k)[i]=-70.0f;
        *(int *)(image+0x899f0)=3;bolt(own,0);
        for(UINT i=0;i<3;++i)if(motion_test_found[0][i]<-20.0f)ExitProcess(805);
        refresh_pose_valid=TRUE;motion_test_makes=FALSE;bolt_last=0;
        for(UINT k=0;k<2;++k)for(UINT i=0;i<3;++i)bolt_corner(k)[i]=0;
    }
    /* The HUD's bars. */
    BYTE *s=ships+2*240;*(WORD *)(s+0x94)=1000;*(SHORT *)(s+0x98)=-200;*(LONG *)(image+0x519320+8)=10;
    ++refresh_epoch;motion_sample();++refresh_epoch;
    *(WORD *)(s+0x94)=1400;*(SHORT *)(s+0x98)=200;*(LONG *)(image+0x519320+8)=30;
    refresh_alpha=0.25f;motion_hud_begin();
    motion_test_hud[0]=*(WORD *)(s+0x94);
    if(motion_test_hud[0]!=1100 || *(SHORT *)(s+0x98)!=-100 || *(LONG *)(image+0x519320+8)!=15)ExitProcess(664);
    motion_hud_end();
    if(*(WORD *)(s+0x94)!=1400 || *(SHORT *)(s+0x98)!=200 || *(LONG *)(image+0x519320+8)!=30)ExitProcess(665);
    /* The camera's matrix: the frame's while one is drawn, and for what asks for it. */
    rt_zero(root,sizeof(root));rt_zero(camera,sizeof(camera));
    for(UINT i=0;i<3;++i)((SHORT *)root)[i*4]=4096;
    *(BYTE **)(camera+0x44)=root;*(BYTE **)(image+0x517bf0)=camera;
    ((LONG *)(root+0x14))[1]=-2048;
    refresh_drawing=FALSE;set_matrix(root);if(*(SHORT *)(image+0x4e1ed0)!=77)ExitProcess(666);
    refresh_drawing=TRUE;set_matrix(root);
    if(rt_fabs((float)*(SHORT *)(image+0x4e1ed0)-4096.0f)>2 || ((SHORT *)(image+0x4e1ed0))[1]!=0)ExitProcess(667);
    set_matrix(camera);if(*(SHORT *)(image+0x4e1ed0)!=77)ExitProcess(668);
    refresh_drawing=FALSE;
    if(motion_skeleton(root))ExitProcess(669);
    motion_root_depth=1;if(!motion_skeleton(root) || motion_skeleton(camera))ExitProcess(670);motion_root_depth=0;
    /* The road: what a tick moved is drawn on its way, and is back where it was for the next. */
    {
        static BYTE track[32];static LONG points[5*4];
        BYTE *saved_track=*(BYTE **)(image+0x65f794);
        *(UINT *)track=5;*(LONG **)(track+12)=points;*(BYTE **)(image+0x65f794)=track;
        for(UINT i=0;i<20;++i)points[i]=(LONG)i*100;
        refresh_epoch=500;refresh_alpha=0.25f;motion_draw_begin();motion_draw_end();
        ++refresh_epoch;points[2*4+1]-=800;
        for(UINT k=0;k<2;++k){
            motion_draw_begin();
            if(!refresh_drawing || points[2*4+1]!=900-200 || points[2*4]!=800 || points[3*4+1]!=1300)ExitProcess(675);
            motion_draw_end();
            if(refresh_drawing || points[2*4+1]!=100)ExitProcess(676);
        }
        ++refresh_epoch;points[2*4+1]+=400; /* on its way back */
        motion_draw_begin();if(points[2*4+1]!=200)ExitProcess(677);motion_draw_end();if(points[2*4+1]!=500)ExitProcess(678);
        ++refresh_epoch;motion_draw_begin();if(points[2*4+1]!=500 || road_moves)ExitProcess(679);motion_draw_end();
        refresh_epoch+=3;points[2*4+1]+=400;motion_draw_begin();if(points[2*4+1]!=900)ExitProcess(680);motion_draw_end(); /* too long ago to tell */
        *(BYTE **)(image+0x65f794)=saved_track;
    }
    /* The waterfall's colours, half way. */
    WORD *store=(WORD *)(image+PALETTE_CYCLE_STORE),saved_store[16];DWORD colours[16];
    for(UINT i=0;i<16;++i){saved_store[i]=store[i];palette_cycle_before[i]=0x001f;store[i]=0x03e0;}
    palette_cycle_between(colours,0.5f);
    if((colours[3]>>16&255)<120 || (colours[3]>>16&255)>136 || (colours[3]>>8&255)<120 || (colours[3]>>8&255)>136 || (colours[3]&255))ExitProcess(671);
    palette_cycle_between(colours,1.0f);if(colours[3]!=0xff00ff00)ExitProcess(672);
    for(UINT i=0;i<16;++i)store[i]=saved_store[i];
    PaletteCycle kept=palette_cycle;palette_cycle.live=TRUE;palette_cycle_seen=0;
    palette_cycle_drawn("tree01");if(palette_cycle_seen==ui_present_serial && ui_present_serial)ExitProcess(673);
    palette_cycle_drawn("WFALL");if(palette_cycle_seen!=ui_present_serial)ExitProcess(674);
    palette_cycle=kept;
    old_particles=saved_particles;old_birds=saved_birds;old_weapon_effects=saved_effects;old_bolt=saved_bolt;old_set_matrix=saved_set;
    *(BYTE **)(image+0x665110)=saved_lens;*(BYTE **)(image+0x518030)=saved_ships;*(BYTE **)(image+0x518290)=saved_weapons;*(BYTE **)(image+0x666320)=saved_flock;*(BYTE **)(image+0x517bf0)=saved_camera;*(BYTE **)(image+0x518040)=saved_root;
    *(BYTE **)(image+0x66ad34)=saved_quads;*(SHORT *)(image+0x664820)=saved_own;*(SHORT *)(image+0x524130)=saved_page;*(int *)(image+0x899f0)=0;
    refresh_active=saved_refresh;refresh_race=saved_race;simulation_active=saved_sim;refresh_pose_valid=saved_pose;motion_sampled=saved_sampled;refresh_epoch=saved_epoch;refresh_alpha=saved_alpha;
    *(DWORD *)(image+0x8c98c)=saved_view;*(DWORD *)(image+0x89cb0)=saved_paused;
}
