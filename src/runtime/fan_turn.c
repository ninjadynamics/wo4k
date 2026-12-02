/* Talon's Reach's fans stand in plates. The game spins every fan about its own axis and
 * nothing more, as the only way it is turned: a fan whose plate stands at an angle (the big
 * one, 15 degrees) does not, and half of it came out through the plate's front, the other
 * half far behind. Drawn back to front, as the PlayStation does, that hardly shows.
 *
 * A fan is turned as the plate it stands in, which is how the plate's points lie seen from
 * above, and spun in it. */
#define FAN_MOST 8
#define FAN_PLATE_NEAR 1500.0f /* from a fan to the middle of its plate */
typedef void (__cdecl *FansFn)(BYTE **,int);
static FansFn old_fans;
static struct {const BYTE *skeleton;LONG at[3];float heading;} fan_known[FAN_MOST];
/* The heading of a flat thing that stands upright, from its points seen from above: FALSE for
 * what is not flat. */
static BOOL fan_heading(const float *points,int count,float *heading) {
    float x=0,z=0,xx=0,xz=0,zz=0;
    if(!points || count<4)return FALSE;
    for(int i=0;i<count;++i){x+=points[i*8];z+=points[i*8+2];}
    x/=(float)count;z/=(float)count;
    for(int i=0;i<count;++i) {
        float a=points[i*8]-x,b=points[i*8+2]-z;
        xx+=a*a;xz+=a*b;zz+=b*b;
    }
    float half=0.5f*(xx+zz),apart=light_sqrt(0.25f*(xx-zz)*(xx-zz)+xz*xz);
    if(apart<=0 || half-apart>(half+apart)*0.02f)return FALSE; /* a seventh as thick as it is wide, at the most */
    *heading=0.5f*refresh_atan2(2*xz,xx-zz);
    return TRUE;
}
static float fan_plate(const BYTE *fan) {
    const BYTE *skeleton=*(const BYTE *const *)(fan+0x30);
    const LONG *at=(const LONG *)(skeleton+0x14);
    BYTE *const *lists=(BYTE *const *)(game+0x517de0);
    int count=*(const SHORT *)(game+0x8c1e4);
    float heading=0,nearest=FAN_PLATE_NEAR*FAN_PLATE_NEAR;
    for(int i=0;i<count && i<32;++i)for(const BYTE *o=lists[i];o;o=*(const BYTE *const *)(o+0x3c)) {
        if(o[0]!='h' || o[1]!='f' || o[2]!='a' || o[3]!='n')continue;
        const BYTE *s=*(const BYTE *const *)(o+0x30);
        if(!s)continue;
        const LONG *p=(const LONG *)(s+0x14);
        float away=0,own;
        for(UINT k=0;k<3;++k){float d=(float)(p[k]-at[k]);away+=d*d;}
        if(away<nearest && fan_heading(*(const float *const *)(o+0x2c),*(const SHORT *)(o+0x10),&own)){nearest=away;heading=own;}
    }
    return heading;
}
static float fan_heading_of(const BYTE *fan) {
    const BYTE *skeleton=*(const BYTE *const *)(fan+0x30);
    const LONG *at=(const LONG *)(skeleton+0x14);
    UINT free=FAN_MOST-1;
    for(UINT i=0;i<FAN_MOST;++i) {
        if(fan_known[i].skeleton==skeleton && fan_known[i].at[0]==at[0] && fan_known[i].at[1]==at[1] && fan_known[i].at[2]==at[2])return fan_known[i].heading;
        if(!fan_known[i].skeleton){free=i;break;}
    }
    fan_known[free].skeleton=skeleton;
    for(UINT k=0;k<3;++k)fan_known[free].at[k]=at[k];
    fan_known[free].heading=fan_plate(fan);
    wo_render_event("fan_heading_thousandths",(DWORD)(LONG)(fan_known[free].heading*1000));
    return fan_known[free].heading;
}
/* A spin, then the heading: both about axes of the world. */
static void fan_turned(float *out,const float *spin,float heading) {
    float s,c;refresh_sincos(heading,&s,&c);
    for(UINT k=0;k<3;++k) {
        out[k]=c*spin[k]-s*spin[6+k];
        out[3+k]=spin[3+k];
        out[6+k]=s*spin[k]+c*spin[6+k];
    }
}
static void __cdecl fans(BYTE **all,int count) {
    SHORT angle=*(SHORT *)(game+0x89b1c);
    old_fans(all,count);
    if(*(BYTE *)(*(BYTE **)(game+0x517958)+1)!=1)return;
    for(int i=0;i<(SHORT)count && i<FAN_MOST;++i) {
        BYTE *skeleton=all[i]?*(BYTE **)(all[i]+0x30):0;
        if(!skeleton)continue;
        float heading=fan_heading_of(all[i]),spin[9],turned[9];
        if(heading>-0.001f && heading<0.001f)continue;
        rotation_float(spin,0,0,0,angle);
        fan_turned(turned,spin,heading);
        record_rotation_matrix(skeleton,turned);
    }
}
static void initialize_fans(void) {
    static const BYTE entry[]={0x56,0x57,0x8b,0x74,0x24,0x10};
    old_fans=(FansFn)hook(0x117c0,entry,sizeof(entry),fans);
    wo_render_event("fans_hook",old_fans!=0);
}
