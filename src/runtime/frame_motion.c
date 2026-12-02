/* What the game moves once a tick, thirty times a second, and draws where the last tick left
 * it, moved with every frame like the ships and the camera are (refresh_patch.c): as much
 * before the last tick's place as the frame is. Nothing of the game's own changes: what is
 * put elsewhere for a draw is put back after it.
 *
 * Particles (RVA 0xc9a0): 256 of 44 bytes; sparks, rain and snow. Each moves the same every
 * tick, and is drawn as a streak from where it was last drawn. Above thirty frames a second
 * that was where it still is, and there was no streak but in one frame of several.
 * Birds (0xe7b0): 32 of 32 bytes, on Valparaiso; their pictures are flat on the screen. The PC
 * game adds them to what is behind them, as ghosts; on the PlayStation they are solid, at three
 * quarters of their picture (0x60 of its 0x80).
 * The road, while a quake goes along it (0x23174 and round it): its points, put up and down.
 * Flares (0xeb50), rockets' (0xf3f0) and mines' (0xfbf0), and bolts (0x10680): made of what
 * the camera, the ships and the weapons were at the last tick.
 * What is worked out on the screen goes through the camera's matrix (0x4d7f0, 0x4d730): that
 * of the frame while a frame is drawn. */
#define MOTION_PARTICLES 256u
#define MOTION_PARTICLE 44u
#define MOTION_WEAPONS 20u
#define MOTION_WEAPON 76u
#define MOTION_BIRDS 32u
#define RVA_particles 0xc9a0
#define RVA_birds 0xe7b0
#define RVA_flares 0xeb50
#define RVA_rocket_flare 0xf3f0
#define RVA_mine_flare 0xfbf0
#define RVA_weapon_effects 0x10e40
#define RVA_bolt 0x10680
#define RVA_set_matrix 0x4d7f0
static const BYTE entry_particles[]={0x8b,0x44,0x24,0x08,0x83,0xec,0x24};
static const BYTE entry_birds[]={0x83,0xec,0x30,0xa1,0x10,0x51,0xa6,0x00};
static const BYTE entry_flares[]={0x81,0xec,0x90,0x00,0x00,0x00};
static const BYTE entry_rocket_flare[]={0x81,0xec,0x80,0x00,0x00,0x00};
static const BYTE entry_mine_flare[]={0x81,0xec,0x84,0x00,0x00,0x00};
static const BYTE entry_weapon_effects[]={0x53,0x56,0x57,0xbe,0x0f,0x00,0x00,0x00};
static const BYTE entry_bolt[]={0x83,0xec,0x24,0x53,0x56,0x57,0x55};
static const BYTE entry_set_matrix[]={0x8b,0x44,0x24,0x04,0x56};
typedef void (__cdecl *MotionParticlesFn)(BYTE *,BYTE *,int);
typedef void (__cdecl *MotionPointFn)(LONG,LONG,LONG);
typedef void (__cdecl *MotionPairFn)(BYTE *,BYTE *);
typedef void (__cdecl *MotionBoltFn)(LONG *,int);
typedef void (__cdecl *MotionMatrixFn)(BYTE *);
static MotionParticlesFn old_particles;
static RefreshVoidFn old_birds,old_flares;
static MotionPointFn old_rocket_flare,old_mine_flare;
static MotionPairFn old_weapon_effects;
static MotionBoltFn old_bolt;
static MotionMatrixFn old_set_matrix;
static BOOL motion_active;
static UINT motion_root_depth; /* the camera's matrix is asked for by what draws on the screen */
static BOOL motion_frame(void) {
    return motion_active && refresh_active && refresh_race && !simulation_active && refresh_pose_valid && *(DWORD *)(game+0x8c98c);
}
static float motion_back(void) { /* of a tick, before the last; nothing moves while the race is paused */
    return *(const DWORD *)(game+0x89cb0)?0.0f:(refresh_alpha<0?1.0f:(refresh_alpha>1?0.0f:1.0f-refresh_alpha));
}
static LONG motion_round(float x) {return (LONG)(x<0?x-0.5f:x+0.5f);}
/* --- What the ticks left --- */
static float weapon_previous[MOTION_WEAPONS][3],weapon_current[MOTION_WEAPONS][3];
static const void *weapon_callback[MOTION_WEAPONS];
static float hud_previous[3],hud_current[3];
static DWORD motion_epoch;
static BOOL motion_sampled;
static void motion_sample(void) { /* once a tick */
    if(motion_sampled && motion_epoch==refresh_epoch)return;
    BOOL next=motion_sampled && motion_epoch+1==refresh_epoch;
    const BYTE *weapons=*(const BYTE *const *)(game+0x518290),*ships=*(const BYTE *const *)(game+0x518030);
    for(UINT w=0;w<MOTION_WEAPONS && weapons;++w) {
        const BYTE *x=weapons+w*MOTION_WEAPON;
        const void *callback=*(const SHORT *)x?*(const void *const *)(x+0x44):0;
        BOOL same=next && callback && callback==weapon_callback[w];
        float far_off=0;
        for(UINT i=0;i<3;++i) {
            float at=(float)*(const LONG *)(x+0x2c+i*4);
            weapon_previous[w][i]=same?weapon_current[w][i]:at;weapon_current[w][i]=at;
            float d=at-weapon_previous[w][i];far_off+=d*d;
        }
        if(far_off>8192.0f*8192.0f)for(UINT i=0;i<3;++i)weapon_previous[w][i]=weapon_current[w][i];
        weapon_callback[w]=callback;
    }
    int own=*(const SHORT *)(game+0x664820);
    if(ships && own>=0 && own<15) {
        const BYTE *s=ships+own*240;
        float now[3]={(float)*(const WORD *)(s+0x94),(float)*(const SHORT *)(s+0x98),(float)*(const LONG *)(game+0x519320+own*4)};
        for(UINT i=0;i<3;++i) {hud_previous[i]=next?hud_current[i]:now[i];hud_current[i]=now[i];}
    }
    motion_epoch=refresh_epoch;motion_sampled=TRUE;
}
/* --- The road --- the points of it a quake moves, between the last two ticks while a frame is
 * drawn. */
#define MOTION_ROAD 16384u
#define MOTION_ROAD_MOVING 4096u
static LONG (*road_is)[3],(*road_was)[3]; /* as the last tick left them, and the one before */
static WORD road_moving[MOTION_ROAD_MOVING];
static UINT road_count,road_moves;
static const BYTE *road_of;
static DWORD road_epoch;
static BOOL road_put;
static void road_sample(void) {
    const BYTE *track=*(const BYTE *const *)(game+0x65f794);
    if(!road_is)road_is=(LONG (*)[3])rt_valloc(MOTION_ROAD*12u);
    if(!road_was)road_was=(LONG (*)[3])rt_valloc(MOTION_ROAD*12u);
    if(!road_is || !road_was || !track)return;
    const LONG *at=*(const LONG *const *)(track+12);
    UINT count=*(const UINT *)track;
    if(!at || count>MOTION_ROAD) {road_moves=0;road_of=0;return;}
    if(road_of!=(const BYTE *)at || road_count!=count || refresh_epoch<road_epoch) { /* another one */
        for(UINT v=0;v<count;++v)for(UINT i=0;i<3;++i)road_is[v][i]=road_was[v][i]=at[v*4+i];
        road_of=(const BYTE *)at;road_count=count;road_epoch=refresh_epoch;road_moves=0;
        return;
    }
    if(road_epoch==refresh_epoch)return;
    for(UINT k=0;k<road_moves;++k)for(UINT i=0;i<3;++i)road_was[road_moving[k]][i]=road_is[road_moving[k]][i];
    BOOL next=road_epoch+1==refresh_epoch;
    road_moves=0;road_epoch=refresh_epoch;
    for(UINT v=0;v<count;++v,at+=4) {
        LONG *is=road_is[v],*was=road_was[v];
        if(at[0]==is[0] && at[1]==is[1] && at[2]==is[2])continue;
        for(UINT i=0;i<3;++i) {was[i]=is[i];is[i]=at[i];}
        if(next && road_moves<MOTION_ROAD_MOVING)road_moving[road_moves++]=(WORD)v;
        else for(UINT i=0;i<3;++i)was[i]=is[i];
    }
}
static void motion_draw_begin(void) {
    refresh_drawing=TRUE;
    if(!motion_frame())return;
    road_sample();
    if(!road_moves || road_put)return;
    LONG *at=*(LONG **)(*(BYTE **)(game+0x65f794)+12);
    float back=motion_back();
    for(UINT k=0;k<road_moves;++k) {
        UINT v=road_moving[k];
        for(UINT i=0;i<3;++i)at[v*4u+i]=road_is[v][i]+motion_round((float)(road_was[v][i]-road_is[v][i])*back);
    }
    road_put=TRUE;
}
static void motion_draw_end(void) {
    refresh_drawing=FALSE;
    if(!road_put)return;
    road_put=FALSE;
    BYTE *track=*(BYTE **)(game+0x65f794);
    LONG *at=track?*(LONG **)(track+12):0;
    if((const BYTE *)at!=road_of)return;
    for(UINT k=0;k<road_moves;++k)for(UINT i=0;i<3;++i)at[road_moving[k]*4u+i]=road_is[road_moving[k]][i];
}
/* --- The camera's matrix --- as the frame has it, for what stands in the last tick's place
 * of the camera: rows of three, a pad, and where it is. */
typedef struct MotionMatrix {SHORT m[10];LONG at[3];} MotionMatrix;
static MotionMatrix motion_matrix;
static const BYTE *motion_root(void) {const BYTE *camera=refresh_camera();return camera?*(const BYTE *const *)(camera+0x44):0;}
static BOOL motion_root_matrix(const BYTE *root) {
    float m[16];
    if(!root || !precise_transform(m,root,0))return FALSE;
    for(UINT r=0;r<3;++r) {
        for(UINT c=0;c<3;++c)motion_matrix.m[r*3+c]=(SHORT)motion_round(light_clamp(m[c*4+r]*4096.0f,-32767.0f,32767.0f));
        motion_matrix.at[r]=motion_round(m[12+r]*4096.0f);
    }
    return TRUE;
}
static const BYTE *motion_skeleton(const BYTE *skeleton) { /* 0: as it is */
    return motion_root_depth && motion_frame() && skeleton==motion_root() && motion_root_matrix(skeleton)?(const BYTE *)&motion_matrix:0;
}
static void __cdecl set_matrix(BYTE *skeleton) {
    old_set_matrix(skeleton);
    if(refresh_drawing && motion_frame() && skeleton==motion_root() && motion_root_matrix(skeleton)) {
        SHORT *m=(SHORT *)(game+0x4e1ed0);LONG *at=(LONG *)(game+0x4e1ed0+0x14);
        for(UINT i=0;i<9;++i)m[i]=motion_matrix.m[i];
        for(UINT i=0;i<3;++i)at[i]=motion_matrix.at[i];
    }
}
static void __cdecl flares(void) {++motion_root_depth;old_flares();--motion_root_depth;}
static void __cdecl rocket_flare(LONG x,LONG y,LONG z) {++motion_root_depth;old_rocket_flare(x,y,z);--motion_root_depth;}
static void __cdecl mine_flare(LONG x,LONG y,LONG z) {++motion_root_depth;old_mine_flare(x,y,z);--motion_root_depth;}
/* --- Particles --- */
static void __cdecl particles(BYTE *drops,BYTE *camera,int n) {
    const BYTE *const *lens=*(const BYTE *const *const *)(game+0x665110);
    const BYTE *eye=lens?*lens:0;
    if(!motion_frame() || !drops || !eye) {old_particles(drops,camera,n);return;}
    static LONG kept[MOTION_PARTICLES][3];
    float back=motion_back();
    LONG before[3]; /* the camera's place a tick ago, as a particle's is made from it */
    for(UINT i=0;i<3;++i)before[i]=*(const LONG *)(eye+0x14+i*4)+motion_round(camera_previous[i]-camera_current[i]);
    for(UINT p=0;p<MOTION_PARTICLES;++p) {
        BYTE *d=drops+p*MOTION_PARTICLE;
        LONG *moves=(LONG *)(d+4),*at=(LONG *)(d+16),*from=(LONG *)(d+28);
        if(*(const LONG *)(d+40)<=0)continue;
        for(UINT i=0;i<3;++i) {
            kept[p][i]=at[i];
            at[i]-=motion_round((float)moves[i]*back);
            from[i]=at[i]-moves[i]+before[i]; /* a whole tick's way behind it, and the camera's */
        }
    }
    old_particles(drops,camera,n);
    for(UINT p=0;p<MOTION_PARTICLES;++p) {
        BYTE *d=drops+p*MOTION_PARTICLE;
        if(*(const LONG *)(d+40)<=0)continue;
        for(UINT i=0;i<3;++i) {((LONG *)(d+16))[i]=kept[p][i];((LONG *)(d+28))[i]=kept[p][i]+*(const LONG *)(eye+0x14+i*4);}
    }
}
/* --- Birds --- */
static BYTE *motion_birds; /* while they are drawn */
static float motion_bird_back;
static void __cdecl birds(void) {
    BYTE *all=*(BYTE **)(game+0x666320);
    if(!all) {old_birds();return;}
    static LONG kept[MOTION_BIRDS][3];
    motion_bird_back=motion_frame()?motion_back():0;motion_birds=all;
    for(UINT b=0;b<MOTION_BIRDS;++b) {
        LONG *at=(LONG *)(all+b*32),*moves=(LONG *)(all+b*32+12);
        for(UINT i=0;i<3;++i) {kept[b][i]=at[i];at[i]-=motion_round((float)moves[i]*motion_bird_back);}
    }
    old_birds();
    for(UINT b=0;b<MOTION_BIRDS;++b)for(UINT i=0;i<3;++i)((LONG *)(all+b*32))[i]=kept[b][i];
    motion_birds=0;
}
/* A bird's picture stands on whole points of 320 by 240: where between them it is, and how far. */
static BOOL motion_bird(const BYTE *p,float *x,float *y,float *depth) {
    const BYTE *base=*(const BYTE *const *)(game+0x66ad34);
    if(!motion_birds || !base || p<base || (UINT)(p-base)%40u)return FALSE;
    int number=(int)((UINT)(p-base)/40u)-*(const SHORT *)(game+0x524130);
    if(number<0 || number&1 || (UINT)number/2u>=MOTION_BIRDS)return FALSE;
    const SHORT *q=(const SHORT *)(p+8);
    float at[3],sx,sy;
    for(UINT i=0;i<3;++i)at[i]=(float)((const LONG *)(motion_birds+number/2*32))[i];
    *x=*y=0;
    if(motion_frame() && project_world_point(at,&sx,&sy,0,depth)) {*x=sx-0.5f*(float)(q[0]+q[4]);*y=sy-0.5f*(float)(q[1]+q[9]);}
    return TRUE;
}
/* --- Bolts and what weapons trail --- */
static BOOL motion_weapon(const BYTE *at,float *delta) { /* of the weapon whose place that is */
    const BYTE *weapons=*(const BYTE *const *)(game+0x518290);
    if(!weapons || at<weapons+0x2c || (UINT)(at-weapons-0x2c)>=MOTION_WEAPONS*MOTION_WEAPON || (UINT)(at-weapons-0x2c)%MOTION_WEAPON)return FALSE;
    UINT w=(UINT)(at-weapons-0x2c)/MOTION_WEAPON;
    for(UINT i=0;i<3;++i)delta[i]=(weapon_previous[w][i]-weapon_current[w][i])*motion_back();
    return TRUE;
}
static void __cdecl weapon_effects(BYTE *weapons,BYTE *ships) {
    if(!motion_frame() || !weapons) {old_weapon_effects(weapons,ships);return;}
    motion_sample();
    LONG kept[MOTION_WEAPONS][3];
    for(UINT w=0;w<MOTION_WEAPONS;++w) {
        LONG *at=(LONG *)(weapons+w*MOTION_WEAPON+0x2c);
        float delta[3]={0,0,0};
        motion_weapon((const BYTE *)at,delta);
        for(UINT i=0;i<3;++i) {kept[w][i]=at[i];at[i]+=motion_round(delta[i]);}
    }
    old_weapon_effects(weapons,ships);
    for(UINT w=0;w<MOTION_WEAPONS;++w)for(UINT i=0;i<3;++i)((LONG *)(weapons+w*MOTION_WEAPON+0x2c))[i]=kept[w][i];
}
/* An arc is three triangles; the tips of two lead a little way (a fortieth, an eightieth) towards
 * corners that have yet to be made: those of the arc before it, in an array that many share. All
 * arcs round a ship are as far from each other as they are long, and thin. But the first one drawn
 * finds what others left there, a corner of some ship's shadow anywhere on the track, and was as
 * wide as that is far. Now it finds where the last arc of its own had them. */
typedef struct BoltTips {LONG tip[2][3];} BoltTips;
static BoltTips bolt_tips[15+MOTION_WEAPONS]; /* from the place they are round */
static const LONG *bolt_last;
static DWORD bolt_serial; /* its frame */
static float bolt_left[2][3];
static float *bolt_corner(UINT k) {return (float *)(game+(k?0x6db700:0x6db6c0));}
static int bolt_victim(const BYTE *at) {
    const BYTE *ships=*(const BYTE *const *)(game+0x518030),*weapons=*(const BYTE *const *)(game+0x518290);
    if(ships && at>=ships && at<ships+15*240)return (int)((at-ships)/240);
    if(weapons && at>=weapons && at<weapons+MOTION_WEAPONS*MOTION_WEAPON)return 15+(int)((at-weapons)/MOTION_WEAPON);
    return -1;
}
static const BYTE *bolt_eye(void) {
    const BYTE *const *lens=*(const BYTE *const *const *)(game+0x665110);
    return lens?*lens:0;
}
static void bolt_before(const LONG *at,int victim,const BYTE *eye,const float *delta) {
    if(at==bolt_last && bolt_serial==ui_present_serial && equal((const BYTE *)bolt_corner(0),(const BYTE *)bolt_left[0],12) && equal((const BYTE *)bolt_corner(1),(const BYTE *)bolt_left[1],12))return;
    for(UINT k=0;k<2;++k)for(UINT i=0;i<3;++i)
        bolt_corner(k)[i]=(float)(at[i]+motion_round(delta[i])+*(const LONG *)(eye+0x14+i*4)+(victim<0?0:bolt_tips[victim].tip[k][i]))*(1.0f/4096.0f);
}
static void bolt_after(const LONG *at,int victim,const BYTE *eye,const float *delta) {
    bolt_last=at;bolt_serial=ui_present_serial;
    for(UINT k=0;k<2;++k)for(UINT i=0;i<3;++i) {
        bolt_left[k][i]=bolt_corner(k)[i];
        if(victim>=0)bolt_tips[victim].tip[k][i]=motion_round(bolt_corner(k)[i]*4096.0f)-*(const LONG *)(eye+0x14+i*4)-at[i]-motion_round(delta[i]);
    }
}
static void __cdecl bolt(LONG *at,int kind) { /* its two ends were laid out round a ship or a weapon at a tick */
    UINT slot=(UINT)(*(const int *)(game+0x899f0)+1);
    const BYTE *ships=*(const BYTE *const *)(game+0x518030),*eye=bolt_eye();
    float delta[3]={0,0,0};
    if(slot>=64u || !eye) {old_bolt(at,kind);return;}
    BOOL moves=motion_frame();
    if(moves) {
        motion_sample();
        if(ships && (const BYTE *)at>=ships && (const BYTE *)at<ships+15*240)refresh_ship_delta((int)(((const BYTE *)at-ships)/240),delta);
        else motion_weapon((const BYTE *)at,delta);
    }
    LONG *ends=(LONG *)(game+0x666730+slot*188u),kept[7];
    int victim=bolt_victim((const BYTE *)at);
    bolt_before(at,victim,eye,delta);
    for(UINT i=0;i<7;++i)kept[i]=ends[i];
    for(UINT i=0;i<3;++i) {ends[i]+=motion_round(delta[i]);ends[4+i]+=motion_round(delta[i]);}
    old_bolt(at,kind);
    for(UINT i=0;i<7;++i)ends[i]=kept[i];
    bolt_after(at,victim,eye,delta);
}
/* --- The HUD's bars --- the speed, the thrust and the shield between the last two ticks. */
static LONG motion_hud_kept[3];
static BOOL motion_hud_on;
static void motion_hud_begin(void) {
    BYTE *ships=*(BYTE **)(game+0x518030);int own=*(const SHORT *)(game+0x664820);
    motion_hud_on=FALSE;
    if(!motion_frame() || !ships || own<0 || own>=15)return;
    motion_sample();
    BYTE *s=ships+own*240;
    float k=1.0f-motion_back(),at[3];
    motion_hud_kept[0]=*(const WORD *)(s+0x94);motion_hud_kept[1]=*(const SHORT *)(s+0x98);motion_hud_kept[2]=*(const LONG *)(game+0x519320+own*4);
    for(UINT i=0;i<3;++i)at[i]=hud_previous[i]+(hud_current[i]-hud_previous[i])*k;
    *(WORD *)(s+0x94)=(WORD)motion_round(light_clamp(at[0],0,65535.0f));
    *(SHORT *)(s+0x98)=(SHORT)motion_round(light_clamp(at[1],-32768.0f,32767.0f));
    *(LONG *)(game+0x519320+own*4)=motion_round(at[2]);
    motion_hud_on=TRUE;
}
static void motion_hud_end(void) {
    BYTE *ships=*(BYTE **)(game+0x518030);int own=*(const SHORT *)(game+0x664820);
    if(!motion_hud_on || !ships || own<0 || own>=15)return;
    BYTE *s=ships+own*240;
    *(WORD *)(s+0x94)=(WORD)motion_hud_kept[0];*(SHORT *)(s+0x98)=(SHORT)motion_hud_kept[1];*(LONG *)(game+0x519320+own*4)=motion_hud_kept[2];
    motion_hud_on=FALSE;
}
static void initialize_frame_motion(void) {
    if(!refresh_active)return;
#define MOTION_VERIFY(name) if(!equal(game+RVA_##name,entry_##name,sizeof(entry_##name)))return
    MOTION_VERIFY(particles);MOTION_VERIFY(birds);MOTION_VERIFY(flares);MOTION_VERIFY(rocket_flare);MOTION_VERIFY(mine_flare);
    MOTION_VERIFY(weapon_effects);MOTION_VERIFY(bolt);MOTION_VERIFY(set_matrix);
#define MOTION_HOOK(name,kind) old_##name=(kind)hook(RVA_##name,entry_##name,sizeof(entry_##name),name)
    MOTION_HOOK(particles,MotionParticlesFn);MOTION_HOOK(birds,RefreshVoidFn);MOTION_HOOK(flares,RefreshVoidFn);
    MOTION_HOOK(rocket_flare,MotionPointFn);MOTION_HOOK(mine_flare,MotionPointFn);MOTION_HOOK(weapon_effects,MotionPairFn);
    MOTION_HOOK(bolt,MotionBoltFn);MOTION_HOOK(set_matrix,MotionMatrixFn);
    motion_active=old_particles && old_birds && old_flares && old_rocket_flare && old_mine_flare && old_weapon_effects && old_bolt && old_set_matrix;
    wo_render_event("render_frame_motion",motion_active);
}
