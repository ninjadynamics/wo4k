/* What the drawing and the loading leave out, share out or look up must come to what
 * was worked out the long way. */
static volatile LONG same_done[1000];
static void same_item(UINT i,void *arg) {
    if(arg!=same_done || i>=1000)ExitProcess(364);
    InterlockedIncrement(same_done+i);
}
static DWORD same_seed=12345;
static float same_random(float from,float to) {
    same_seed=same_seed*1664525u+1013904223u;
    return from+(to-from)*(float)(same_seed>>8&0xffff)*(1.0f/65535.0f);
}
/* A triangle and a ray, one at a time. */
static BOOL same_hit(const RtTri *tr,RtVec3 o,RtVec3 d,float tmin,float tmax,float *t) {
    RtVec3 p=rv3_cross(d,tr->e2);
    float det=rv3_dot(tr->e1,p);
    if(rt_fabs(det)<1e-7f)return FALSE;
    float inv=1.0f/det;
    RtVec3 s=rv3_sub(o,tr->v0);
    float u=rv3_dot(s,p)*inv;
    if(u<0.0f || u>1.0f)return FALSE;
    RtVec3 q=rv3_cross(s,tr->e1);
    float v=rv3_dot(d,q)*inv;
    if(v<0.0f || u+v>1.0f)return FALSE;
    *t=rv3_dot(tr->e2,q)*inv;
    return *t>tmin && *t<tmax;
}
static void test_same_pictures(void) {
    /* Work: every item once, however it is dealt out. */
    for(UINT lot=1;lot<=97;lot+=48) {
        for(UINT i=0;i<1000;++i)same_done[i]=0;
        work_run(same_item,(void *)same_done,1000,lot);
        for(UINT i=0;i<1000;++i)if(same_done[i]!=1)ExitProcess(365);
    }
    work_run(same_item,(void *)same_done,0,1);
    /* Rays: the nearest of them all, and whether there is one. */
    if(!rt_ensure_pools())ExitProcess(366);
    rt_tri_count=0;
    for(UINT i=0;i<700;++i) {
        RtVec3 c=rv3(same_random(-9000,9000),same_random(-3000,3000),same_random(-9000,9000)),e[3];
        for(UINT k=0;k<3;++k)e[k]=rv3_add(c,rv3(same_random(-900,900),same_random(-900,900),same_random(-900,900)));
        rt_push_tri(e[0],e[1],e[2],0.5f,0);
        if(i%50==0)rt_push_tri(e[0],e[1],e[2],0.5f,0); /* two in one place */
    }
    rt_bvh_build();
    UINT hits=0,twice=0;
    for(UINT i=0;i<4000;++i) {
        RtVec3 o=rv3(same_random(-9000,9000),same_random(-3000,3000),same_random(-9000,9000));
        RtVec3 d=rv3(same_random(-1,1),i%7?same_random(-1,1):0,same_random(-1,1));
        d=rv3_norm(d);
        float best=20000,t,got=0;
        int which=-1,met=-1;
        UINT turn=0;
        for(UINT at=0;at<rt_tri_count;++at) { /* in the tree's own order of them */
            int tri=rt_tri_idx[at];
            if(!same_hit(rt_tris+tri,o,d,60,20000,&t))continue;
            if(which>=0 && t==best)++twice;
            if(which<0 || t<best || (t==best && (UINT)rt_tri_visit[at]<turn)){best=t;which=tri;turn=(UINT)rt_tri_visit[at];}
        }
        BOOL hit=rt_bvh_closest(o,d,60,20000,&got,&met);
        if(hit!=(which>=0) || (hit && (met!=which || got!=best)))ExitProcess(367);
        if(rt_bvh_occluded(o,d,60,20000)!=hit)ExitProcess(368);
        if(hit && rt_bvh_occluded(o,d,60,best))ExitProcess(369); /* nothing nearer than the nearest */
        hits+=hit;
    }
    if(hits<400 || !twice)ExitProcess(370);
    rt_tri_count=0;rt_bvh_build();
    float none;int no_tri;
    if(rt_bvh_closest(rv3(0,0,0),rv3(0,1,0),1,10000,&none,&no_tri) || rt_bvh_occluded(rv3(0,0,0),rv3(0,1,0),1,10000))ExitProcess(371);
    /* Colours: three at a time as one by one. */
    ship_shown_ready();
    for(UINT i=0;i<20000;++i) {
        float c[3],one[3];
        for(UINT q=0;q<3;++q)c[q]=i<10000?same_random(-0.5f,1.5f):same_random(0,9);
        if(rgb_colour(rgb_load(c))!=ship_colour(c))ExitProcess(372);
        rgb_store(one,ship_shown_rgb(rgb_load(c)));
        for(UINT q=0;q<3;++q)if(one[q]!=ship_shown(c[q]))ExitProcess(373);
    }
    /* Tags: the table of them says what the vertices do. */
    static LitVertex tagged[64];
    static const DWORD tags[]={0,TRAIL_VERTEX_TAG,SKY_VERTEX_TAG,SPRITE_VERTEX_TAG,PS1_ADD_VERTEX_TAG,PS1_SUB_VERTEX_TAG,SHIP_MIRROR_TAG,SHIP_GLEAM_TAG,
        SHIP_METAL_TAG,TRACK_GLEAM_TAG,SHIP_GLASS_TAG,SHIP_HALO_TAG,ICON_METAL_TAG,ICON_GLEAM_TAG,ICON_SHINE_TAG,RT_BAKED_SHADE_TAG,RT_BAKED_SUN_TAG,RT_BAKED_MID_TAG,0x574f0001u,7};
    UINT kinds=sizeof(tags)/sizeof(tags[0]);
    for(UINT i=0;i<64;++i)tagged[i].reserved=tags[i/3%kinds];
    for(UINT pass=0;pass<2;++pass) {
        static UINT plain[400];
        if(pass)vertex_kinds_begin((const BYTE *)tagged,64);else vertex_kind_of=0;
        for(UINT i=0;i<400;++i) {
            WORD t[4]={(WORD)(i<60?i/3*3:i*7%66),(WORD)(i<60?i/3*3+1:i*5%66),(WORD)(i<60?i/3*3+2:i*11%66),0};
            UINT kind=effect_triangle_kind((const BYTE *)t,(const BYTE *)tagged,64,FALSE);
            if(!pass)plain[i]=kind;
            else if(plain[i]!=kind)ExitProcess(374);
        }
    }
    vertex_kinds_clear((BYTE *)tagged);
    if(vertex_kind_of)ExitProcess(375);
    for(UINT i=0;i<64;++i) {
        DWORD tag=tags[i/3%kinds];
        if(tagged[i].reserved!=(tag==0x574f0001u || tag==7?tag:0))ExitProcess(376);
    }
    /* Saturation of a page: each pixel by itself, as it always was. */
    static BYTE page[16*16*4],out[16*16*4];
    for(UINT i=0;i<sizeof(page);++i)page[i]=(BYTE)(same_random(0,255));
    page[0]=20;page[1]=20;page[2]=120;page[3]=255;
    for(UINT pass=0;pass<2;++pass) {
        float sat=pass?1.6f:0.82f;
        UiHdShade row={page,out,16,{sat,0,0}};
        if(pass)work_run(ui_hd_shade_row,&row,16,64);
        else {ui_sat_curve=ui_sat_hold=0;ui_hd_saturate(page,out,16,16,UI_SAT_SHADE);} /* without the curve: the same for all colours */
        for(UINT i=0;i<256;++i) {
            const BYTE *c=page+i*4;
            float r=c[2],g=c[1],b=c[0],y=0.299f*r+0.587f*g+0.114f*b,n[3]={y+sat*(b-y),y+sat*(g-y),y+sat*(r-y)};
            for(UINT q=0;q<3;++q)if(out[i*4+q]!=(BYTE)(n[q]<0?0:(n[q]>255?255:n[q]+0.5f)))ExitProcess(377);
            if(out[i*4+3]!=c[3])ExitProcess(378);
        }
        /* softened Purkinje saturation floor (~0.82x = 210/256 instead of steep 0.66x) */
        if(!pass && (out[2]<104 || out[2]>112))ExitProcess(188);
    }
    /* The view: what is in it, or on its edge, is never left out. */
    ViewCull keep=view_cull;
    rt_zero(&view_cull,sizeof(view_cull));
    if(view_misses(0,0,-100,1))ExitProcess(379); /* no view known: nothing is */
    view_cull.x=1.25f;view_cull.y=0.75f;
    view_cull.xr=light_sqrt(1+view_cull.x*view_cull.x);view_cull.yr=light_sqrt(1+view_cull.y*view_cull.y);
    view_cull.valid=TRUE;
    for(UINT i=0;i<20000;++i) {
        float p[3]={same_random(-6,6),same_random(-6,6),same_random(-6,6)},r=same_random(0,2);
        /* any point of it in view? */
        BOOL seen=FALSE;
        for(UINT k=0;k<40 && !seen;++k) {
            RtVec3 d=rv3_norm(rv3(same_random(-1,1),same_random(-1,1),same_random(-1,1)));
            float z=p[2]+d.z*r,x=rt_fabs(p[0]+d.x*r),y=rt_fabs(p[1]+d.y*r);
            seen=z>0 && x<=view_cull.x*z && y<=view_cull.y*z;
        }
        if(seen && view_misses(p[0],p[1],p[2],r))ExitProcess(380);
    }
    if(!view_misses(0,0,-3,1) || !view_misses(9,0,3,1) || !view_misses(0,-9,3,1) || view_misses(0,0,0,0.1f) || view_misses(4.5f,0,3,1))ExitProcess(381);
    /* A model: its points, its scale, its sprites. */
    static LitVertex model[4];
    static BYTE entry[96];
    for(UINT i=0;i<96;++i)entry[i]=0;
    for(UINT i=0;i<4;++i){model[i].x=i&1?0.5f:-0.5f;model[i].y=i&2?0.5f:-0.5f;model[i].z=0;}
    float *m=(float *)entry;
    m[0]=m[5]=m[10]=m[15]=1;m[14]=3;
    *(LitVertex **)(entry+0x48)=model;*(UINT *)(entry+0x4c)=4;
    view_cull_forget();
    if(view_misses_entry(entry))ExitProcess(382);
    m[12]=7;if(!view_misses_entry(entry))ExitProcess(383);
    m[0]=m[5]=m[10]=8;if(view_misses_entry(entry))ExitProcess(384);
    m[0]=m[5]=m[10]=1;
    static SHORT sprite[16];
    sprite[0]=-16384;sprite[8]=256;sprite[9]=256;sprite[10]=4096;sprite[11]=4096;
    *(SHORT **)(entry+0x44)=sprite;*(UINT *)(entry+0x40)=1;
    if(view_misses_entry(entry))ExitProcess(385); /* its sprite is in view */
    *(UINT *)(entry+0x40)=0;*(UINT *)(entry+0x4c)=0;
    if(view_misses_entry(entry))ExitProcess(386); /* nothing known of it */
    /* Sections: each is drawn a few times before it may be left out. */
    rt_zero(view_cull.cam,sizeof(view_cull.cam));
    view_cull.cam[0]=view_cull.cam[5]=view_cull.cam[10]=view_cull.cam[15]=1;
    float keep_section[4];
    BYTE keep_drawn=view_section_drawn[0];
    copy((BYTE *)keep_section,(const BYTE *)view_section[0],16);
    view_section[0][0]=view_section[0][1]=0;view_section[0][2]=-4096*9;view_section[0][3]=1000;view_section_drawn[0]=0;
    for(UINT i=0;i<4;++i)if(view_misses_section(0))ExitProcess(387);
    if(!view_misses_section(0))ExitProcess(388);
    view_section[0][2]=4096*9;if(view_misses_section(0))ExitProcess(389);
    if(view_misses_section(VIEW_SECTIONS))ExitProcess(390);
    copy((BYTE *)view_section[0],(const BYTE *)keep_section,16);view_section_drawn[0]=keep_drawn;
    view_cull=keep;
    view_cull_forget();
}
