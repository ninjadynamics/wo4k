/* What a wet road mirrors (track_reflect.c), the road's own light (scene_lightmap.c) and
 * the blending of its paint: six sections in a ring, a lit wall beside them, a sky. */
static void test_track_reflect(BYTE *image){
    enum {SECTIONS=6};
    static LONG rv[SECTIONS*2*4];static BYTE rf[SECTIONS*20],secs[SECTIONS*156],track[32],wall[128],sk[80],entries[16*96];
    static LitVertex wv[4];static ShadowTriangle wt[2];static ShadowList wl[32];
    static IDirectDrawVtbl ddv={.CreateSurface=light_create};static IDirectDraw dd={&ddv};static IDirect3DDeviceVtbl dev;static IDirect3DDevice device={&dev};
    for(UINT i=0;i<sizeof(secs);++i)secs[i]=0;
    for(UINT i=0;i<sizeof(rf);++i)rf[i]=0;
    for(UINT i=0;i<32;++i)track[i]=0;
    for(UINT s=0;s<SECTIONS;++s){
        for(UINT k=0;k<2;++k){LONG *v=rv+(s*2+k)*4;v[0]=k?1400:-1400;v[1]=0;v[2]=(LONG)s*1800;}
        BYTE *f=rf+s*20,*x=secs+s*156;UINT n=(s+1)%SECTIONS;
        *(WORD *)f=(WORD)(s*2);*(WORD *)(f+2)=(WORD)(s*2+1);*(WORD *)(f+4)=(WORD)(n*2+1);*(WORD *)(f+6)=(WORD)(n*2);
        *(SHORT *)(f+10)=-4096;f[15]=1;f[16]=f[17]=f[18]=(BYTE)(s<3?40:120);
        *(BYTE **)(x+8)=secs+n*156;((LONG *)(x+12))[2]=(LONG)s*1800+900;*(WORD *)(x+0x8e)=(WORD)s;*(WORD *)(x+0x90)=1;
    }
    *(LONG *)track=SECTIONS*2;*(LONG *)(track+4)=SECTIONS;*(LONG *)(track+8)=SECTIONS;*(LONG **)(track+12)=rv;*(BYTE **)(track+16)=rf;*(BYTE **)(track+0x14)=secs;
    static const float wall_at[4][3]={{2200,-5000,-2000},{2200,-5000,12000},{2200,-200,-2000},{2200,-200,12000}};
    light_quad(wv,wt,0,0xffe02020u,wall_at);
    light_object(wall,sk,wv,4,wl,wt,2,"wall");
    BYTE *list[2]={wall,0},**old_objects=*(BYTE ***)(image+0x6650fc),*old_track=*(BYTE **)(image+0x65f794),*old_queue=render_entries;
    IDirectDraw *old_dd=*(IDirectDraw **)(image+0xc8b50);IDirect3DDevice *old_device=*(IDirect3DDevice **)(image+0xc8d10);
    BOOL old_distance=distance_active;int old_count=*(int *)(image+0x53f19c);WORD old_sets=*(WORD *)(image+0xc8620);
    UINT old_sky=backdrop_count;const ShadowList *old_lists=backdrop_lists;
    static SceneTrackProfile kept;copy((BYTE *)&kept,(const BYTE *)scene_profiles,sizeof(kept));
    *(BYTE ***)(image+0x6650fc)=list;*(BYTE **)(image+0x65f794)=track;*(WORD *)(image+0xc8620)=0;
    *(IDirectDraw **)(image+0xc8b50)=&dd;*(IDirect3DDevice **)(image+0xc8d10)=&device;distance_active=TRUE;light_refuses=FALSE;backdrop_count=0;backdrop_lists=0;
    static const char yaml[]="defaults:\n  rt_mode: day_full\n  sun_dir: [0.44, 1.0, 0.02]\n  rt_track_metal: 1.0\n  rt_track_wet: 1.25\n  rt_track_rough: 0.2\n  rt_track_ripple: 0.0\n";
    UINT length=0;while(yaml[length])++length;
    SceneTrackProfile *p=scene_profiles;
    if(!scene_light_parse_yaml(yaml,length) || p->rt_track_wet!=1.25f || p->rt_track_rough!=0.2f || p->rt_track_ripple!=0)ExitProcess(422);
    scene_track_faces_ptr=0;rt_baked_valid=FALSE;rt_baked_scn_head=0;++scene_yaml_gen;light_made=0;
    rt_prepare_track(0);
    if(!rt_baked_valid || !ref_handle || light_made!=2 || ref_count!=SECTIONS/2)ExitProcess(423);
    /* A direction's place in a picture, and back. */
    for(UINT i=0;i<500;++i){
        RtVec3 d=rv3_norm(rv3(same_random(-1,1),same_random(-0.1f,1),same_random(-1,1)));float a,b;
        if(d.y< -0.13f)continue;
        ref_place(d,&a,&b);RtVec3 e=ref_direction(a,b);
        if(rv3_dot(d,e)<0.9999f)ExitProcess(424);
        /* The sky's own map: round from +x to +z, and up. */
        float rgb[3],turn;
        for(UINT y=0;y<REF_SKY_TALL;++y)for(UINT x=0;x<REF_SKY_WIDE;++x){ref_sky[y*REF_SKY_WIDE+x][0]=-0.14f+1.71f*((float)y+0.5f)/REF_SKY_TALL;float s,c;rt_sincos(6.2831853f*((float)x+0.5f)/REF_SKY_WIDE,&s,&c);ref_sky[y*REF_SKY_WIDE+x][1]=s;ref_sky[y*REF_SKY_WIDE+x][2]=c;if(i)goto laid;}
laid:
        ref_sky_at(d,rgb);turn=light_sqrt(d.x*d.x+d.z*d.z);
        float s,c;rt_sincos(rgb[0],&s,&c);
        if(d.y<0.98f && d.y>-0.1f && (rt_fabs(s-d.y)>0.02f || (turn>0.1f && (rt_fabs(rgb[1]-d.z/turn)>0.03f || rt_fabs(rgb[2]-d.x/turn)>0.03f))))ExitProcess(425);
    }
    /* Round the ring each face goes on where the last one ended, and wholly in one picture at the joints between pairs. */
    for(UINT f=0;f<SECTIONS;++f){
        const RefFace *r=ref_face+f,*n=ref_face+(f+1)%SECTIONS;
        if(!r->wet || r->w[0]!=r->w[1] || r->w[2]!=r->w[3] || r->w[2]<=r->w[0])ExitProcess(426);
        if(f&1){if(r->w[2]!=1 || n->w[0]!=0 || n->a!=r->b)ExitProcess(427);}
        else if(r->w[2]!=n->w[0] || n->a!=r->a || n->b!=r->b)ExitProcess(428);
    }
    /* A picture shows the wall where it stands: east of the road, up to its height. */
    {
        float a,b,seen[2]={0,0};
        for(UINT k=0;k<2;++k){
            ref_place(rv3_norm(rv3(k?-1.0f:1.0f,0.45f,0.1f)),&a,&b);
            UINT x=(UINT)((a+1)*0.5f*REF_SIZE),y=(UINT)((b+1)*0.5f*REF_SIZE);
            const BYTE *t=light_surface.pixels+(y*light_surface.w+REF_SIZE+x)*4;
            seen[k]=(float)t[2]-(float)t[0]; /* how red */
        }
        if(light_surface.w!=REF_WIDE || seen[0]<40 || seen[1]>20)ExitProcess(429);
    }
    /* A point of the road: in both its pictures' own squares, its strength shared out by
     * where it lies, more of it farther off, and as the track is wet. */
    track_eye=rv3(0,600,-1500);track_metal_share=1;track_profile=ref_profile=p;
    for(UINT i=0;i<400;++i){
        const RefFace *r=ref_face+i%SECTIONS;LitVertex place={0},two[2];
        RtVec3 at=rv3(same_random(-1400,1400),0,same_random(0,10000));float w=same_random(0,1);
        ref_point(two,two+1,&place,at,rv3(same_random(-.2f,.2f),1,same_random(-.2f,.2f)),r,w,1.0f,FALSE);
        for(UINT k=0;k<2;++k){
            UINT pic=k?r->b:r->a;float x=two[k].u*REF_WIDE-(pic%REF_ACROSS)*REF_SIZE,y=two[k].v*ref_high-(pic/REF_ACROSS)*REF_SIZE;
            if(two[k].reserved!=TRACK_MIRROR_TAG)ExitProcess(430);
            if((two[k].color&255) && (x<0.5f || y<0.5f || x>REF_SIZE-0.5f || y>REF_SIZE-0.5f))ExitProcess(431);
        }
    }
    {
        LitVertex place={0},near_by[2],far_off[2],dry[2];
        ref_point(near_by,near_by+1,&place,rv3(0,0,-600),rv3(0,1,0),ref_face,0,1.2f,FALSE);
        ref_point(far_off,far_off+1,&place,rv3(0,0,9000),rv3(0,1,0),ref_face,0,1.2f,FALSE);
        p->rt_track_wet=0.5f;ref_point(dry,dry+1,&place,rv3(0,0,-600),rv3(0,1,0),ref_face,0,1.2f,FALSE);p->rt_track_wet=1.25f;
        if((far_off[0].color&255)<=(near_by[0].color&255) || (near_by[0].color&255)<=(dry[0].color&255)*2 || (near_by[1].color&255))ExitProcess(432);
    }
    /* Paint: between a dark face and a light one their corners meet half way; a pad keeps its own. */
    if(rt_paint[2][0][0]!=40 || rt_paint[2][2][0]!=80 || rt_paint[3][0][0]!=80 || rt_paint[3][2][0]!=120)ExitProcess(433);
    rf[3*20+15]=1|8;rt_paint_track(rf,SECTIONS,SECTIONS*2,TRUE);
    if(rt_paint[2][2][0]!=40 || rt_paint[3][0][0]!=120)ExitProcess(434);
    rf[3*20+15]=1;
    /* The road's light: over a face with an edge of shadow in it, about 1 on the whole. */
    if(lm_face_count<=lm_scene_faces || !lm_road_lit(2))ExitProcess(435);
    {
        lm_pixels=(BYTE *)rt_valloc(LM_WIDE*lm_high*4);lm_lit=(float *)rt_valloc((lm_texels+16)*3*sizeof(float));
        rt_ctx.faces=rf;rt_ctx.face_count=SECTIONS;rt_ctx.prof=p;
        UINT i=(UINT)lm_road[2]-lm_scene_faces,n=0,up=0,down=0;float sum=0;const LmFace *f=lm_faces+lm_road[2];
        lm_trace_road(i,0);lm_write_road(i,0);
        for(UINT y=0;y<f->h;++y)for(UINT x=0;x<f->w;++x){BYTE v=lm_pixels[((f->y+y)*LM_WIDE+f->x+x)*4];sum+=v;++n;up+=v>136;down+=v<118;}
        sum/=(float)n;
        if(sum<112 || sum>146 || !up || !down)ExitProcess(443);
        float u0,v0,u1,v1;lm_road_uv(2,0,0,&u0,&v0);lm_road_uv(2,1,1,&u1,&v1);
        if(rt_fabs(u0*LM_WIDE-f->x-0.5f)>0.01f || rt_fabs(v0*lm_high-f->y-0.5f)>0.01f || rt_fabs(u1*LM_WIDE-f->x-f->w+0.5f)>0.01f || rt_fabs(v1*lm_high-f->y-f->h+0.5f)>0.01f)ExitProcess(444);
        VirtualFree(lm_pixels,0,MEM_RELEASE);VirtualFree(lm_lit,0,MEM_RELEASE);lm_pixels=0;lm_lit=0;
    }
    /* Its far layer: corners, a hair nearer along the same line of sight, among the blended things. */
    {
        static LitVertex src[4];static ShadowTriangle t[2]={{2,1,0,7},{3,2,0,7}};static ShadowList l[32];
        for(UINT i=0;i<32;++i){l[i].count=0;l[i].triangles=0;}
        l[0].count=2;l[0].triangles=t;
        render_entries=entries;track_metal_build();
        for(UINT i=0;i<sizeof(entries);++i)entries[i]=0;
        static const BYTE order[4]={0,1,2,3};
        for(UINT k=0;k<4;++k){RtVec3 q=rt_tr_verts[((const WORD *)rf)[order[k]]];src[k]=(LitVertex){0};src[k].x=(q.x-track_eye.x)/4096;src[k].y=-(q.y-track_eye.y)/4096;src[k].z=(q.z-track_eye.z)/4096;}
        BYTE *e=entries+96;*(LitVertex **)(e+0x48)=src;*(UINT *)(e+0x4c)=4;*(ShadowList **)(e+0x50)=l;*(int *)(image+0x53f19c)=2;
        track_metal_serial=ui_present_serial+1u;track_metal_frame=TRUE;track_profile=p;track_metal_share=1;rt_begin_track_frame();
        track_far_layers(e,0,1,track_eye,src,src,0,0,0);
        BYTE *x=entries+192;const LitVertex *v=*(LitVertex **)(x+0x48);const ShadowList *made=*(ShadowList **)(x+0x50);
        if(*(int *)(image+0x53f19c)!=3 || *(UINT *)(x+0x54)!=1 || *(UINT *)(x+0x4c)!=8 || made[0].count!=4 || v[0].reserved!=TRACK_MIRROR_TAG)ExitProcess(436);
        for(UINT k=0;k<8;++k){
            const LitVertex *own=src+(k&3);float part=own->z!=0?v[k].z/own->z:0;
            if(part<0.998f || part>=1 || rt_fabs(v[k].x-own->x*part)>1e-4f || rt_fabs(v[k].y-own->y*part)>1e-4f)ExitProcess(437);
        }
    }
    /* Its triangles: its own page, screened, and all as it was after. */
    {
        static LitVertex tags[3];static BYTE in[64],out[512];UINT n=0,drawn=0;DWORD state[32]={0};
        for(UINT i=0;i<3;++i)tags[i].reserved=TRACK_MIRROR_TAG;
        state[19]=state[20]=2;state[14]=1; /* the game's own */
        n+=scene_test_state(in+n,1,42);n+=scene_test_triangle(in+n,0,1,2);
        ref_handle=78;UINT got=rewrite_effect_material(in,n,out,sizeof(out),0,0,(const BYTE *)tags,3,FALSE);
        for(UINT at=0;at<got;){
            UINT op=out[at],size=out[at+1],c=*(WORD *)(out+at+2);
            if(op==8)for(UINT i=0;i<c;++i){UINT s=*(DWORD *)(out+at+4+i*8);if(s<32)state[s]=*(DWORD *)(out+at+8+i*8);}
            if(op==3){++drawn;if(state[1]!=78 || state[27]!=1 || state[19]!=2 || state[20]!=4 || state[14])ExitProcess(438);}
            at+=4+size*c;
        }
        if(drawn!=1 || state[1]!=42 || state[27])ExitProcess(439);
        LitVertex one={0};one.reserved=TRACK_MIRROR_TAG;
        if(!light_layer(one.reserved))ExitProcess(440); /* a flash is not a grey sheet on it; a fade takes it along */
    }
    /* A sky that comes later, or another device, and it is made anew. */
    rt_baked_valid=TRUE;ref_handle=78;ref_device=&device;ref_skyless=TRUE;backdrop_count=3;
    if(ref_frame() || rt_baked_valid)ExitProcess(441);
    backdrop_count=0;rt_baked_valid=TRUE;*(IDirect3DDevice **)(image+0xc8d10)=0;
    if(ref_frame() || ref_handle || rt_baked_valid)ExitProcess(442);
    copy((BYTE *)scene_profiles,(const BYTE *)&kept,sizeof(kept));
    *(BYTE ***)(image+0x6650fc)=old_objects;*(BYTE **)(image+0x65f794)=old_track;render_entries=old_queue;
    *(IDirectDraw **)(image+0xc8b50)=old_dd;*(IDirect3DDevice **)(image+0xc8d10)=old_device;
    distance_active=old_distance;*(int *)(image+0x53f19c)=old_count;*(WORD *)(image+0xc8620)=old_sets;
    rt_forget_level();backdrop_count=old_sky;backdrop_lists=old_lists;scene_track_faces_ptr=0;track_metal_forget();
}
