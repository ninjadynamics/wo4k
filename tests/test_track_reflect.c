/* What the road throws back (track_reflect.c), the road's own light (scene_lightmap.c) and
 * the blending of its paint: six sections in a ring, a lit wall beside them, a sky. */
static RECT puddle_test_to;
static UINT puddle_test_calls[8],puddle_test_order[32],puddle_test_half,puddle_test_wide;static BOOL puddle_test_restored;
static HRESULT __stdcall puddle_test_execute(IDirect3DDevice *d,IDirect3DExecuteBuffer *b,IDirect3DViewport *v,DWORD f){(void)d;(void)v;(void)f;if(puddle_test_calls[0]<32)puddle_test_order[puddle_test_calls[0]]=(UINT)(UINT_PTR)b;++puddle_test_calls[0];return (HRESULT)(UINT_PTR)b;}
static HRESULT __stdcall puddle_test_begin(IDirect3DDevice *d){(void)d;++puddle_test_calls[1];return 0;}
static HRESULT __stdcall puddle_test_end(IDirect3DDevice *d){(void)d;++puddle_test_calls[2];return 0;}
static HRESULT __stdcall puddle_test_matrix(IDirect3DDevice *d,D3DMATRIXHANDLE h,D3DMATRIX *m){(void)d;(void)h;++puddle_test_calls[3];puddle_test_restored=(BYTE *)m==game+0x8b210 || (BYTE *)m==game+0x8b190;return 0;}
static HRESULT __stdcall puddle_test_get(IDirect3DViewport *v,D3DVIEWPORT *p){(void)v;p->dwX=p->dwY=0;p->dwWidth=640;p->dwHeight=480;p->dvScaleX=640;p->dvScaleY=480;return 0;}
static HRESULT __stdcall puddle_test_set(IDirect3DViewport *v,D3DVIEWPORT *p){(void)v;++puddle_test_calls[4];if(puddle_test_calls[4]==1)puddle_test_half=p->dwWidth;puddle_test_wide=p->dwWidth;return 0;}
static HRESULT __stdcall puddle_test_clear(IDirect3DViewport *v,DWORD n,D3DRECT *r,DWORD f){(void)v;(void)n;(void)r;(void)f;++puddle_test_calls[5];return 0;}
static HRESULT __stdcall puddle_test_blt(IDirectDrawSurface *s,LPRECT a,IDirectDrawSurface *o,LPRECT b,DWORD f,LPDDBLTFX x){(void)s;(void)o;(void)b;(void)f;(void)x;if(a)puddle_test_to=*a;++puddle_test_calls[6];return 0;}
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
    static const char yaml[]="defaults:\n  rt_mode: day_full\n  sun_dir: [0.44, 1.0, 0.02]\n  rt_track_metal: 1.0\n  rt_track_wet: 1.25\n  rt_track_rain: 1\n  rt_track_rough: 0.2\n  rt_track_ripple: 0.0\n  rt_track_pools: 0.6\n  rt_track_rails: 0.9\n";
    UINT length=0;while(yaml[length])++length;
    SceneTrackProfile *p=scene_profiles;
    if(!scene_light_parse_yaml(yaml,length) || p->rt_track_rain!=1 || p->rt_track_wet!=1.25f || p->rt_track_rough!=0.2f || p->rt_track_ripple!=0 || rt_fabs(p->rt_track_pools-0.6f)>1e-4f || rt_fabs(p->rt_track_rails-0.9f)>1e-4f)ExitProcess(422);
    scene_track_faces_ptr=0;rt_baked_valid=FALSE;rt_baked_scn_head=0;++scene_yaml_gen;light_made=0;
    rt_prepare_track(0);
    if(!rt_baked_valid || !ref_handle || !cloud_handle || light_made!=5 || ref_count!=SECTIONS/2)ExitProcess(423);
    { /* What the game says is covered is, where it rains, and nowhere else. */
        static RefFace was[SECTIONS];float most[3]={0,0,0};
        copy((BYTE *)was,(const BYTE *)ref_face,sizeof(was));
        for(UINT way=0;way<3;++way){
            for(UINT s=0;s<SECTIONS;++s)secs[s*156+0x9b]=way!=0;
            p->rt_track_rain=way==2?0.0f:1.0f;
            if(!ref_hang())ExitProcess(644);
            for(UINT f=0;f<SECTIONS;++f)for(UINT k=0;k<4;++k)if(ref_face[f].rain[k]>most[way])most[way]=ref_face[f].rain[k];
        }
        if(most[0]<0.5f || most[1]>0.001f || rt_fabs(most[2]-most[0])>0.001f)ExitProcess(645);
        for(UINT s=0;s<SECTIONS;++s)secs[s*156+0x9b]=0;
        p->rt_track_rain=1;copy((BYTE *)ref_face,(const BYTE *)was,sizeof(was));
    }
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
    /* Round the ring each face goes on where the last one ended: the first of a pair all in one picture, the next coming in along the second. */
    for(UINT f=0;f<SECTIONS;++f){
        const RefFace *r=ref_face+f,*n=ref_face+(f+1)%SECTIONS;
        if(!r->shiny || r->axis!=1 || r->w[0]!=r->w[1] || r->w[2]!=r->w[3] || r->w[0]!=0)ExitProcess(426);
        if(f&1){if(r->w[2]!=1 || !r->second || n->a!=r->b)ExitProcess(427);}
        else if(r->w[2]!=0 || r->second || n->a!=r->a || n->b!=r->b)ExitProcess(428);
    }
    /* A picture shows the wall where it stands: east of the road, up to its height. */
    {
        float a,b,seen[2]={0,0};
        for(UINT k=0;k<2;++k){
            ref_place(rv3_norm(rv3(k?-1.0f:1.0f,0.45f,0.1f)),&a,&b);
            UINT x=(UINT)((a+1)*0.5f*ref_size),y=(UINT)((b+1)*0.5f*ref_size);
            const BYTE *t=light_surface.pixels+(y*light_surface.w+ref_size+x)*4;
            seen[k]=(float)t[2]-(float)t[0]; /* how red */
        }
        if(light_surface.w!=ref_wide || seen[0]<14 || seen[1]>7)ExitProcess(429); /* (held back, and of a range that has room for a lamp) */
    }
    /* A point of the road: in both its pictures' own squares, its strength shared out by
     * where it lies, more of it farther off, and as the track is wet. */
    track_eye=rv3(0,600,-1500);track_metal_share=1;track_profile=ref_profile=p;
    for(UINT i=0;i<400;++i){
        const RefFace *r=ref_face+i%SECTIONS;RefPoint o;
        RtVec3 at=rv3(same_random(-1400,1400),0,same_random(0,10000));float w=same_random(0,1);
        ref_point(&o,at,rv3(same_random(-.2f,.2f),1,same_random(-.2f,.2f)),r,w,1.0f,1.0f,TRUE,FALSE);
        for(UINT k=0;k<2;++k){
            UINT pic=k!=r->second?r->b:r->a;float x=o.u[k]*ref_wide-(pic%REF_ACROSS)*ref_size,y=o.v[k]*ref_high-(pic/REF_ACROSS)*ref_size;
            if(x<0.5f || y<0.5f || x>ref_size-0.5f || y>ref_size-0.5f)ExitProcess(431);
        }
    }
    {
        RefPoint near_by,far_off,dry;RefFace face=ref_face[0];face.gloss=0.5f;
        ref_point(&near_by,rv3(0,0,-600),rv3(0,1,0),&face,0,1,1,TRUE,FALSE);
        ref_point(&far_off,rv3(0,0,9000),rv3(0,1,0),&face,0,1,1,TRUE,FALSE);
        ref_point(&dry,rv3(0,0,9000),rv3(0,1,0),&face,0,0,1,TRUE,FALSE);
        if(far_off.c[0]<=near_by.c[0] || near_by.c[1]!=0 || dry.dull<=far_off.dull || far_off.damp<=dry.damp)ExitProcess(432);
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
    /* What moves: its metal faces as a hull of their own beside its entry, which keeps the rest. */
    {
        static LitVertex v[9];static ShadowTriangle t[3]={{0,1,2,7},{3,4,5,7},{6,7,8,7}};static ShadowList l[32];static BYTE object[128],skeleton[96];
        static const float at[9][3]={{-.1f,0,-.1f},{.1f,0,-.1f},{0,.1f,0},{-.1f,0,.1f},{.1f,0,.1f},{0,.1f,0},{-.1f,-.1f,0},{.1f,-.1f,0},{0,-.1f,.1f}};
        for(UINT i=0;i<9;++i){v[i]=(LitVertex){0};v[i].x=at[i][0];v[i].y=at[i][1];v[i].z=at[i][2];v[i].color=0xffc0a080u;v[i].u=.1f+.01f*i;v[i].v=.1f;}
        for(UINT i=0;i<32;++i){l[i].count=0;l[i].triangles=0;}
        WORD sets=*(WORD *)(image+0xc8620);*(WORD *)(image+0xc8620)=1; /* two pages: one of metal, and the plain colours */
        l[0].count=2;l[0].triangles=t;l[1].count=1;l[1].triangles=t+2;
        *(const ShadowList **)(object+0x1c)=l;object[0]='d';
        static BYTE cam[0x50];((SHORT *)cam)[0]=((SHORT *)cam)[4]=((SHORT *)cam)[8]=4096;
        BYTE *keep_cam=*(BYTE **)(image+0x517bf0);BOOL keep_pose=refresh_pose_valid;*(BYTE **)(image+0x517bf0)=cam;refresh_pose_valid=FALSE;
        BYTE *keep_queue=render_entries;DWORD keep_metal=ship_metal_pages[0].handle,keep_icon=ship_icon_handle;
        render_entries=entries;ship_metal_pages[0].handle=90;ship_icon_handle=0;
        ship_mesh_forget_props();
        ShipMesh *m=ship_mesh_prop(object,v,9,0,TRUE);
        if(!m || m->tris!=2 || m->rest!=1 || m->rest_lists[1].count!=1 || m->rest_lists[1].triangles[0].a!=6 || m->rest_lists[0].count || m->canopy_count || m->radius<0.05f)ExitProcess(492);
        /* Another just like it has the same one. */
        static LitVertex w[9];for(UINT i=0;i<9;++i)w[i]=v[i];
        if(ship_mesh_prop(object,w,9,0,TRUE)!=m || ship_mesh(object,v,9,0.6f)==m)ExitProcess(493);
        BYTE *e=entries+96;
        for(UINT round=0;round<2;++round){
            if(round){ship_icon_handle=91;ship_mesh_forget_props();m=ship_mesh_prop(object,v,9,0,TRUE);if(!m || m->tris!=3 || m->rest)ExitProcess(494);}
            for(UINT i=0;i<sizeof(entries);++i)entries[i]=0;
            float *x=(float *)e;x[0]=x[5]=x[10]=x[15]=1;x[14]=0.4f;
            *(LitVertex **)(e+0x48)=v;*(UINT *)(e+0x4c)=9;*(ShadowList **)(e+0x50)=l;*(int *)(image+0x53f19c)=2;
            rt_ctx.prof=p;prop_frame=0;++ui_present_serial;
            int made=prop_metal_draw(1,object,0,skeleton,v,9);
            if(made!=(round?1:2))ExitProcess(495);
            const BYTE *hull=entries+192;const LitVertex *h=*(LitVertex *const *)(hull+0x48);const ShadowList *rest=*(ShadowList *const *)(e+0x50);
            if(!ship_metal_owns(h) || h[0].reserved!=SHIP_METAL_TAG || *(UINT *)(hull+0x54) || *(LitVertex **)(e+0x48)!=v)ExitProcess(496);
            if(round?(rest[0].count || rest[1].count):(rest[0].count || rest[1].count!=1))ExitProcess(497);
            UINT plain=0;for(UINT i=0;i<*(UINT *)(hull+0x4c);++i)plain+=h[i].reserved==ICON_METAL_TAG;
            if((plain!=0)!=round)ExitProcess(498);
        }
        /* Too far off, or too many, and it is as it was. */
        ((float *)e)[14]=60.0f;*(int *)(image+0x53f19c)=2;if(prop_metal_draw(1,object,0,skeleton,v,9) || *(int *)(image+0x53f19c)!=2)ExitProcess(499);
        ((float *)e)[14]=0.4f;prop_drawn=PROP_MOST;if(prop_metal_draw(1,object,0,skeleton,v,9) || *(int *)(image+0x53f19c)!=2)ExitProcess(500);
        if(!prop_named("camera_2") || !prop_named("zeppelin") || prop_named("quetza_DS") || prop_named("cube"))ExitProcess(501);
        prop_frame=0;ship_mesh_forget_props();
        *(BYTE **)(image+0x517bf0)=keep_cam;refresh_pose_valid=keep_pose;
        ship_metal_pages[0].handle=keep_metal;ship_icon_handle=keep_icon;render_entries=keep_queue;*(WORD *)(image+0xc8620)=sets;
    }
    /* Its layers, far off: on the very points of its own picture, which comes after them in
     * the queue and is drawn over them; what is wet is darkened after that. */
    {
        static LitVertex src[4],own[25];static ShadowTriangle tri[32];static ShadowList l[32];
        static const WORD voff[1]={0},flags[1]={7};static const BYTE bucket[1]={0};
        for(UINT i=0;i<32;++i){l[i].count=0;l[i].triangles=0;}
        l[0].count=2;l[0].triangles=tri;
        BYTE *keep_queue=render_entries;
        render_entries=entries;track_metal_build();
        BYTE level=rt_track_level[0];rt_track_level[0]=1;
        ((DWORD *)(image+0xc7910))[0]=0;
        for(UINT away=0;away<2;++away){
            for(UINT i=0;i<sizeof(entries);++i)entries[i]=0;
            track_eye=rv3(0,600,away?-90000.0f:-1500.0f);
            for(UINT k=0;k<4;++k){RtVec3 q=rt_tr_verts[((const WORD *)rf)[k]];src[k]=(LitVertex){0};src[k].x=(q.x-track_eye.x)/4096;src[k].y=-(q.y-track_eye.y)/4096;src[k].z=(q.z-track_eye.z)/4096;}
            for(UINT i=0;i<9;++i){
                float u=(float)(i%3)/2,w=(float)(i/3)/2;own[i]=(LitVertex){0};
                own[i].x=(src[0].x*(1-u)+src[1].x*u)*(1-w)+(src[3].x*(1-u)+src[2].x*u)*w;own[i].y=src[0].y;own[i].z=(src[0].z*(1-u)+src[1].z*u)*(1-w)+(src[3].z*(1-u)+src[2].z*u)*w;
                own[i].color=0xffc0c0c0u;own[i].reserved=i<3?RT_BAKED_SHADE_TAG:RT_BAKED_MID_TAG;
            }
            BYTE *e=entries+96;*(LitVertex **)(e+0x48)=own;*(UINT *)(e+0x4c)=9;*(ShadowList **)(e+0x50)=l;*(int *)(image+0x53f19c)=2;
            track_metal_serial=ui_present_serial+1u;track_metal_frame=TRUE;track_profile=p;track_metal_share=1;rt_begin_track_frame();
            ref_handle=78;ref_device=*(void **)(image+0xc8d10);ref_skyless=FALSE;
            for(UINT f=0;f<SECTIONS;++f){ref_holes[f]=1;for(UINT k=0;k<4;++k)ref_face[f].level[k]=1;}
            track_far_layers(e,0,1,track_eye,src,own,voff,bucket,flags);
            BYTE *x=entries+192;const LitVertex *v=*(LitVertex **)(e+0x48);const ShadowList *made=*(ShadowList **)(e+0x50);UINT n=*(UINT *)(e+0x4c),layers=n/9;
            /* near: one picture (its pair's second comes in with the next section), the clouds; far: what it mirrors alone */
            if(*(LitVertex **)(x+0x48)!=own || *(UINT *)(x+0x4c)!=9 || *(ShadowList **)(x+0x50)!=l || *(UINT *)(x+0x54) || *(UINT *)(e+0x54) || n%9)ExitProcess(436);
            if(layers!=(away?1u:2u) || made[0].count!=layers*8u || v[0].reserved!=TRACK_MIRROR_TAG || (!away && v[9].reserved!=TRACK_CLOUD_TAG))ExitProcess(437);
            for(UINT i=0;i<n;++i)if(v[i].x!=own[i%9].x || v[i].y!=own[i%9].y || v[i].z!=own[i%9].z)ExitProcess(440);
            if(own[0].reserved!=RT_OVER_SHADE_TAG || own[8].reserved!=RT_OVER_MID_TAG)ExitProcess(463);
            UINT last=(UINT)*(int *)(image+0x53f19c)-1u;const LitVertex *d=*(LitVertex **)(entries+last*96+0x48);
            if(away?last!=2 || (own[0].color&255)>=0xc0:last!=3 || (d[0].reserved!=SCENE_LIGHT_TAG && d[0].reserved!=TRACK_DAMP_TAG))ExitProcess(464);
        }
        /* A face that is not cut has its points in their order round it, not by rows: its layers
         * are the same two triangles as its own, or it is black where they lie before it and
         * seen through where they are missing. */
        rt_track_level[0]=0;track_eye=rv3(0,600,-20000);
        for(UINT i=0;i<sizeof(entries);++i)entries[i]=0;
        for(UINT k=0;k<4;++k){RtVec3 q=rt_tr_verts[((const WORD *)rf)[k]];own[k]=(LitVertex){0};own[k].x=(q.x-track_eye.x)/4096;own[k].y=-(q.y-track_eye.y)/4096+0.01f*(k==2);own[k].z=(q.z-track_eye.z)/4096;own[k].color=0xffc0c0c0u;own[k].reserved=RT_BAKED_MID_TAG;src[k]=own[k];}
        {
            BYTE *e=entries+96;*(LitVertex **)(e+0x48)=own;*(UINT *)(e+0x4c)=4;*(ShadowList **)(e+0x50)=l;*(int *)(image+0x53f19c)=2;rt_begin_track_frame();
            track_far_layers(e,0,1,track_eye,src,own,voff,bucket,flags);
            const LitVertex *v=*(LitVertex **)(e+0x48);const ShadowList *made=*(ShadowList **)(e+0x50);
            static const BYTE round[2][3]={{2,1,0},{3,2,0}};
            if(v==own || made[0].count<2 || made[0].count&1)ExitProcess(502);
            for(UINT i=0;i<made[0].count;++i)for(UINT k=0;k<3;++k){
                const LitVertex *c=v+(&made[0].triangles[i].a)[k],*w=own+round[i&1][k];
                if(c->x!=w->x || c->y!=w->y || c->z!=w->z)ExitProcess(503);
            }
        }
        rt_track_level[0]=1;
        /* An exhaust over it: a patch of its own, on the face and a hair nearer, dense under the
         * nozzle, its light on the paint and its mirror image; the face's points are left out of it. */
        {
            static const BYTE here[1]={0};static const WORD flag[1]={7};
            track_eye=rv3(0,600,-900);
            for(UINT k=0;k<4;++k){RtVec3 q=rt_tr_verts[((const WORD *)rf)[k]];src[k]=(LitVertex){0};src[k].x=(q.x-track_eye.x)/4096;src[k].y=-(q.y-track_eye.y)/4096;src[k].z=(q.z-track_eye.z)/4096;src[k].u=(k==1||k==2)?1.0f:0;src[k].v=k>=2?1.0f:0;}
            track_flares=1;track_flare[0].at=rv3(200,220,700);track_flare[0].level=1;
            for(UINT i=0;i<sizeof(entries);++i)entries[i]=0;
            BYTE *e=entries+96;*(LitVertex **)(e+0x48)=src;*(UINT *)(e+0x4c)=4;*(ShadowList **)(e+0x50)=l;*(int *)(image+0x53f19c)=2;rt_begin_track_frame();
            track_flare_patches(e,0,1,here,flag,src);
            const BYTE *x=entries+192;const LitVertex *v=*(LitVertex *const *)(x+0x48);const ShadowList *made=*(ShadowList *const *)(x+0x50);UINT n=*(UINT *)(x+0x4c),paint=0,gloss=0,near_by=0;
            if(*(int *)(image+0x53f19c)!=3 || *(UINT *)(x+0x54)!=1 || n!=2u*(TRACK_POOL_CELLS+1u)*(TRACK_POOL_CELLS+1u) || made[0].count!=TRACK_POOL_CELLS*TRACK_POOL_CELLS*4u || made[0].count>1800)ExitProcess(504);
            for(UINT i=0;i<n;++i){
                float px=v[i].x*4096+track_eye.x,k=-track_eye.y/(-v[i].y*4096); /* where the eye's line through it meets the road */
                float gx=v[i].x*4096*k+track_eye.x,gz=v[i].z*4096*k+track_eye.z;(void)px;
                if(k<1.0005f || k>1.05f || gx<-1402 || gx>1402 || gz<-2 || gz>1802)ExitProcess(505);
                if(v[i].reserved==TRACK_GLEAM_TAG)paint+=(v[i].color&0xff)>8;else if(v[i].reserved==SHIP_HALO_TAG)gloss+=(v[i].color&0xff)>2;else ExitProcess(506);
                RtVec3 d=rv3_sub(rv3(gx,0,gz),rv3(200,0,700));near_by+=rv3_dot(d,d)<350*350;
                if(v[i].reserved==TRACK_GLEAM_TAG && rv3_dot(d,d)>1250.0f*1250.0f*TRACK_FLARE_MORE*TRACK_FLARE_MORE && (v[i].color&0xffffff))ExitProcess(507);
            }
            if(paint<20 || !gloss || near_by<24)ExitProcess(508);
            TrackPoint pt;TrackLight li;rt_zero(&pt,sizeof(pt));rt_zero(&li,sizeof(li));float lit[2];
            for(UINT r=0;r<2;++r){pt.p=rv3(200,0,700);pt.n=rv3(0,1,0);pt.c[0]=pt.c[1]=pt.c[2]=0.3f;li.along=rv3(0,0,1);track_flares=r;track_shade(&pt,&li,&li,0,1,0,1,1);lit[r]=pt.base[2];}
            if(lit[0]!=lit[1])ExitProcess(509);
            for(UINT r=0;r<2;++r){pt.c[0]=pt.c[1]=pt.c[2]=0.3f;track_flares=r;track_shade(&pt,&li,&li,0,1,0,-1,0);lit[r]=pt.base[2];}
            if(lit[1]<=lit[0]+0.05f)ExitProcess(510); /* scenery's do */
            track_flares=0;
        }
        /* From behind it shows nothing. */
        track_eye=rv3(0,-900,-1500);if(ref_layers(0,0,src))ExitProcess(465);
        track_eye=rv3(0,600,-1500);if(!(ref_layers(0,0,src)&1))ExitProcess(466);
        rt_track_level[0]=level;render_entries=keep_queue;
    }
    /* However many faces there are, no piece of the queue is more than the native draw takes. */
    {
        static BYTE bucket[64],cells[64];static WORD flags[64];
        for(UINT slots=1;slots<=2;++slots)for(UINT size=2;size<=8;size*=2)for(UINT faces=1;faces<=24;++faces){
            for(UINT q=0;q<faces;++q){bucket[q]=(BYTE)(q%slots);cells[q]=(BYTE)size;flags[q]=7;track_plan.has[q]=511;}
            track_plan.split=FALSE;rt_begin_track_frame();
            if(!track_plan_make(&track_plan,faces,bucket,cells))continue;
            track_plan_lists(&track_plan,faces,bucket,flags,cells);
            UINT drawn=0;
            for(UINT e=0;e<4;++e){
                if(e<2?e>=track_plan.unders:e-2>=track_plan.overs)continue;
                const TrackLayer *l=track_plan.entry+e;
                if(l->verts>6500)ExitProcess(467);
                for(UINT s=0;s<32;++s){
                    if(l->lists[s].count>1800)ExitProcess(468);
                    drawn+=l->lists[s].count;
                    for(UINT i=0;i<l->lists[s].count;++i)if(l->lists[s].triangles[i].a>=l->verts || l->lists[s].triangles[i].b>=l->verts || l->lists[s].triangles[i].c>=l->verts)ExitProcess(469);
                }
            }
            if(drawn!=faces*size*size*18)ExitProcess(470);
        }
        for(UINT q=0;q<12;++q){bucket[q]=0;cells[q]=4;track_plan.has[q]=63;}
        if(!track_plan_make(&track_plan,12,bucket,cells))ExitProcess(471); /* as many as a section has */
        rt_begin_track_frame();
    }
    /* Materials: what a page is of, where; what a dark part of metal keeps; and the clouds. */
    {
        static const char list[]="# x\n[nrace01] talons_reach\nR0    3   0 128 128 128 asphalt\nS7    2  64   0  32  64 metal\nprops 6 10\n[nrace03] v\nR0 1 0 0 64 64 wood\n";
        UINT length=0;while(list[length])++length;
        mat_parse(list,length);
        if(mat_rects!=3 || mat_at(1,3,0.1f,0.6f)!=5 || mat_at(1,2,0.3f,0.1f)!=1 || mat_at(1,2,0.1f,0.1f)!=0 || mat_at(2,3,0.1f,0.6f)!=0 || mat_at(3,1,0.2f,0.2f)!=10)ExitProcess(472);
        if(!mat_mirrors(1) || !mat_mirrors(4) || mat_mirrors(5) || mat_mirrors(10) || mat_mirrors(20) || mat_mirrors(21))ExitProcess(473);
        { /* What lies over a board, over rusted plate, over a rail and over plain metal. */
            DWORD keep[3]={grain_handle,coat_handle,rough_handle};static SceneTrackProfile with;with=*p;with.rt_board_gloss=1;with.rt_track_rails=1;
            if(mat_named("rust",4)!=MAT_RUST || mat_named("board",5)!=MAT_BOARD || mat_named("rail",4)!=MAT_RAIL || mat_mirrors(MAT_RUST))ExitProcess(830);
            grain_handle=coat_handle=rough_handle=1;
            if(ref_role(&with,MAT_BOARD,0)!=ROLE_GRAIN || ref_role(&with,MAT_BOARD,1)!=ROLE_MIRROR || ref_role(&with,MAT_BOARD,2)!=ROLE_COAT || ref_role(&with,MAT_BOARD,3)!=ROLE_NONE)ExitProcess(831);
            if(ref_role(&with,MAT_RUST,0)!=ROLE_GRAIN || ref_role(&with,MAT_RUST,1)!=ROLE_DENT || ref_role(&with,MAT_RUST,2)!=ROLE_BUMP || ref_role(&with,MAT_RUST,3)!=ROLE_ROUGH)ExitProcess(832);
            if(ref_role(&with,MAT_RAIL,0)!=ROLE_MIRROR || ref_role(&with,MAT_RAIL,1)!=ROLE_ROUGH || ref_role(&with,MAT_RAIL,2)!=ROLE_GLINT || ref_role(&with,1,0)!=ROLE_MIRROR || ref_role(&with,1,1)!=ROLE_NONE)ExitProcess(833);
            if(ref_role_share(MAT_RUST,ROLE_ROUGH)>=ref_role_share(MAT_RAIL,ROLE_ROUGH) || ref_role_share(MAT_RAIL,ROLE_MIRROR)!=0.50f)ExitProcess(834);
            with.rt_board_gloss=0;for(UINT l=0;l<4;++l)if(ref_role(&with,MAT_BOARD,l)!=ROLE_NONE || ref_role(&with,MAT_RUST,l)!=ROLE_NONE)ExitProcess(835);
            grain_handle=coat_handle=rough_handle=0;with.rt_board_gloss=1;if(ref_role(&with,MAT_RUST,0)!=ROLE_NONE || ref_role(&with,MAT_BOARD,2)!=ROLE_NONE || ref_role(&with,MAT_RAIL,1)!=ROLE_NONE || ref_role(&with,MAT_RAIL,0)!=ROLE_MIRROR)ExitProcess(836);
            { /* What is dark in a plate's relief lies towards the light: up on its picture, where that comes from above. */
                RtVec3 at[3]={rv3(0,100,0),rv3(100,100,0),rv3(0,0,0)},kept_sun=rt_ctx.sun_dir;static const float uv[3][2]={{0,0},{0.5f,0},{0,0.5f}};float lean[2];
                rt_ctx.sun_dir=rv3_norm(rv3(0.6f,0.7f,0.4f));ref_relief_lean(at,uv,rv3(0,0,1),lean);if(lean[1]>=0 || lean[0]<=0 || lean[0]>0.006f || lean[1]<-0.006f)ExitProcess(837);
                ref_relief_lean(at,uv,rv3(0,0,-1),lean);if(lean[1]>=0)ExitProcess(838);
                RtVec3 one[3]={at[0],at[0],at[0]};static const float none[3][2]={{0,0},{0,0},{0,0}};ref_relief_lean(one,none,rv3(0,0,1),lean);if(lean[0] || lean[1])ExitProcess(839);
                rt_ctx.sun_dir=kept_sun;
            }
            grain_handle=keep[0];coat_handle=keep[1];rough_handle=keep[2];
        }
        float light[3],dark[3],wood[3];
        mat_gloss_of(1,0.7f,0.7f,0.7f,light);mat_gloss_of(1,0.04f,0.04f,0.04f,dark);mat_gloss_of(10,0.7f,0.7f,0.7f,wood);
        if(light[0]<0.9f || dark[0]>0.1f || wood[0]>light[0]*0.3f)ExitProcess(474);
        if(prop_sheet[1]!=(1u<<6|1u<<10) || prop_sheet[3] || !prop_page("menuhf.tga",1) || prop_page("menuhf.tga",2) || !prop_page("nrace01.tga",6) || prop_page("nrace01.tga",7) || prop_page("sky01.tga",6))ExitProcess(491);
        for(UINT i=0;i<SCENE_TRACK_SLOTS;++i)prop_sheet[i]=0;
        mat_rects=0;mat_read=FALSE;
        /* The list that is shipped: what moves has its pages on every track with cameras, an airship, trains. */
        WCHAR file[MAX_PATH];UINT at=GetEnvironmentVariableW(L"WO_TEST_GAME_ROOT",file,MAX_PATH);
        if(at>=MAX_PATH-32)at=0;
        const WCHAR *tail=L"\\..\\manifests\\materials.txt";while(*tail)file[at++]=*tail++;
        file[at]=0;
        if(GetFileAttributesW(file)!=INVALID_FILE_ATTRIBUTES) {
            static const struct {UINT sheet;DWORD pages;} want[6]={{1,1u<<6},{2,1u<<6|1u<<7|1u<<10},{4,1u<<7|1u<<8},{5,1u<<4|1u<<8|1u<<9},{6,1u<<8|1u<<9},{7,1u<<5|1u<<6|1u<<8|1u<<10}};
            mat_load_file(file);
            if(mat_rects<200)ExitProcess(770);
            for(UINT i=0;i<6;++i)if((prop_sheet[want[i].sheet]&want[i].pages)!=want[i].pages)ExitProcess(771);
            for(UINT i=0;i<SCENE_TRACK_SLOTS;++i)prop_sheet[i]=0;
            mat_rects=0;mat_read=FALSE;
        }
    }
    {
        static BYTE row[CLOUD_SIZE*CLOUD_SIZE*4];UINT shine[3],dark[3];
        for(UINT kind=0;kind<3;++kind){ /* dry, raining, frozen */
            cloud_job.out=row;cloud_job.wet=kind?1.0f:0.0f;cloud_job.ice=kind==2?1.0f:0.0f;cloud_job.least=0.45f;
            UINT least=255,most=0,lit=0,step=0;shine[kind]=dark[kind]=0;
            for(UINT y=0;y<CLOUD_SIZE;y+=31)cloud_row(y,0);
            for(UINT y=0;y<CLOUD_SIZE;y+=31)for(UINT x=0;x<CLOUD_SIZE;++x){
                const BYTE *c=row+(y*CLOUD_SIZE+x)*4,*n=row+(y*CLOUD_SIZE+(x+1)%CLOUD_SIZE)*4;
                UINT s=255u-c[3],a=(UINT)(c[3]>n[3]?c[3]-n[3]:n[3]-c[3]);
                if(s<least)least=s;if(s>most)most=s;if(a>step)step=a;shine[kind]+=s;dark[kind]+=c[0];lit+=s>=250;
            }
            if(least<110 || most<least+30)ExitProcess(475); /* never away */
            if(step>(kind==2?40u:16u))ExitProcess(476); /* felt and not seen: no edges, and it tiles */
            if(kind==1 && lit)ExitProcess(484);
        }
        if(dark[0] || dark[2] || !dark[1] || shine[1]<=shine[0]/2)ExitProcess(485);
    }
    { /* One with holes in it, or away from the eye, has no shine; and which parts the others have. */
        static LitVertex q[4];
        for(UINT k=0;k<4;++k)q[k]=(LitVertex){0};
        ref_handle=78;cloud_handle=79;track_profile=ref_profile=p;track_eye=rv3(0,600,-1500);ref_fine_from=32000;
        ref_holes[0]=0;
        BYTE has=ref_layers(0,40,q);
        if((has&(1|4|16))!=(1|4|16) || (has&(64|128)))ExitProcess(486);
        RefPoint o;ref_point(&o,rv3(0,0,500),rv3(0,1,0),ref_face,0,1,ref_face[0].level[0],FALSE,FALSE);
        if(o.mask<0.99f || o.damp<=0)ExitProcess(488);
        ref_holes[0]=0;
    }
    /* Its triangles: each with its own page, put together as they say, and all as it was after. */
    {
        static const struct {DWORD tag,handle;UINT blend,src,dst,map,write;} want[13]={
            {RING_TAG,84,1,1,4,2,0},{RING_LIT_TAG,84,1,2,4,2,0},
            {PUDDLE_TAG,82,1,2,6,4,0},{PUDDLE_FRAME_TAG,81,1,2,6,2,0},{TRACK_RAIL_TAG,77,1,9,2,2,0},
            {TRACK_MIRROR_TAG,78,0,2,1,2,1},{TRACK_MIRROR2_TAG,78,1,2,2,2,0},{TRACK_CLOUD_TAG,79,1,1,6,4,0},{TRACK_GLOSS_TAG,80,1,1,4,2,0},
            {RT_OVER_MID_TAG,42,1,2,4,2,1},{RT_OVER_SHADE_TAG,42,1,2,4,2,1},{TRACK_DAMP_TAG,79,1,1,4,2,0},{SCENE_MIRROR_TAG,78,1,2,4,2,0}};
        ((DWORD *)(image+0xc7910))[5]=42;mat_gloss[5].handle=80;cloud_handle=79;puddle_handle=81;water_handle=82;rough_handle=77;ring_handle=84;
        for(UINT k=0;k<13;++k){
            static LitVertex tags[3];static BYTE in[64],out[512];UINT n=0,drawn=0;DWORD state[32]={0};
            for(UINT i=0;i<3;++i)tags[i].reserved=want[k].tag;
            state[19]=state[20]=state[21]=2;state[14]=1; /* the game's own */
            n+=scene_test_state(in+n,1,42);n+=scene_test_triangle(in+n,0,1,2);
            ref_handle=78;UINT got=rewrite_effect_material(in,n,out,sizeof(out),0,0,(const BYTE *)tags,3,FALSE);
            for(UINT at=0;at<got;){
                UINT op=out[at],size=out[at+1],c=*(WORD *)(out+at+2);
                if(op==8)for(UINT i=0;i<c;++i){UINT s=*(DWORD *)(out+at+4+i*8);if(s<32)state[s]=*(DWORD *)(out+at+8+i*8);}
                if(op==3){++drawn;if(state[1]!=want[k].handle || state[27]!=want[k].blend || state[19]!=want[k].src || state[20]!=want[k].dst || state[21]!=want[k].map || state[14]!=want[k].write)ExitProcess(438);}
                at+=4+size*c;
            }
            if(drawn!=1 || state[1]!=42 || state[27] || state[19]!=2 || state[20]!=2 || state[21]!=2 || state[14]!=1)ExitProcess(439);
        }
        ((DWORD *)(image+0xc7910))[5]=0;mat_gloss[5].handle=0;puddle_handle=water_handle=rough_handle=ring_handle=0;
        if(!rt_is_baked_tag(RT_OVER_SHADE_TAG) || !rt_is_baked_tag(RT_OVER_MID_TAG) || !rt_is_baked_tag(RT_OVER_SUN_TAG) || tag_kind(SCENE_MIRROR_TAG)!=KIND_SHEEN || KIND_BIT(KIND_OTHER)!=2u || KIND_BIT(KIND_MID)!=0 || KIND_BIT(8)!=1u<<8)ExitProcess(479); /* graded once, like any baked one */
        if(!light_layer(PUDDLE_TAG) || !light_layer(PUDDLE_FRAME_TAG) || tag_kind(PUDDLE_TAG)!=KIND_PUDDLE || tag_kind(PUDDLE_FRAME_TAG)!=KIND_PUDDLE_FRAME)ExitProcess(584);
        if(!light_layer(TRACK_MIRROR_TAG) || !light_layer(SCENE_MIRROR_TAG) || light_layer(RT_OVER_MID_TAG))ExitProcess(477); /* a flash is not a grey sheet on it; a fade takes it along */
        /* With the pictures gone its own is drawn as ever. */
        static LitVertex tags[3];static BYTE in[64],out[512];UINT n=0;
        for(UINT i=0;i<3;++i)tags[i].reserved=RT_OVER_MID_TAG;
        n+=scene_test_state(in+n,1,42);n+=scene_test_triangle(in+n,0,1,2);ref_handle=0;
        UINT got=rewrite_effect_material(in,n,out,sizeof(out),0,0,(const BYTE *)tags,3,FALSE);
        for(UINT at=0;at<got;){if(out[at]==8)for(UINT i=0;i<*(WORD *)(out+at+2);++i)if(*(DWORD *)(out+at+4+i*8)==27 && *(DWORD *)(out+at+8+i*8))ExitProcess(478);at+=4+out[at+1]*(UINT)*(WORD *)(out+at+2);}
        ref_handle=78;
    }
    { /* What the road throws back: more the more along it is looked at; next to nothing from above, and standing water most. */
        float last=0;
        for(UINT i=0;i<=50;++i){
            float g=(float)i/50.0f,dry=ref_share(g,0,0,1),damp=ref_share(g,0.35f,1,1),rain=ref_share(g,1,1,1);
            if(dry<0 || rain>0.73f || rain+1e-6f<damp || rain+1e-6f<last || damp>0.42f)ExitProcess(578);
            last=rain;
        }
        if(ref_share(0,1,1,1)>0.05f || ref_share(0,0,0,1)>0.05f || ref_share(1,1,1,1)<0.6f || ref_share(1,0,0,1)>0.30f || ref_share(0.5f,0,0,0))ExitProcess(579);
        float was=0;
        for(UINT i=0;i<=400;++i){
            float s=(float)i/400.0f,m=ref_mirrored(s);
            if(m+1e-5f<was || (s>0.02f && s<0.24f && rt_fabs(m-light_pow(s*REF_RANGE,1.0f/2.2f))>0.02f))ExitProcess(580);
            was=m;
        }
        if(ref_mirrored(0))ExitProcess(581);
        /* A lamp is as bright as it is and keeps its colour; what is no lamp is not one for being bright. */
        static BYTE own[4][2]={{0,0},{1,190},{2,0},{3,100}};BYTE (*keep)[2]=ref_own;float light=0,rgb[3];
        const BYTE lit[4]={60,220,40,255},dim[4]={60,120,40,255},hole[4]={60,220,40,0};
        ref_own=own;
        if(ref_lights(-1,lit,&light) || ref_lights(0,lit,&light) || !ref_lights(1,lit,&light) || light!=REF_LAMP_LIGHT || ref_lights(1,dim,&light) || ref_lights(1,hole,&light) ||
           !ref_lights(2,dim,&light) || light!=REF_BOARD_LIGHT || !ref_lights(3,dim,&light) || light!=REF_PANE_LIGHT)ExitProcess(582);
        ref_own=keep;
        {float shown[3]={0.2f,0.8f,0.4f};ref_own_light(shown,8,rgb);
        if(rt_fabs(rgb[1]-8)>0.05f || rgb[0]>rgb[2] || rgb[2]>rgb[1]*0.35f)ExitProcess(583);}
    }
    { /* Water runs off what is steep: none from 16 degrees on, and the less the steeper it is. */
        float was=1;
        for(UINT d=0;d<=90;++d){float s,c;rt_sincos((float)d*0.0174533f,&s,&c);float k=ref_stays(c);if(k>was+1e-5f || k<0 || (d<=2 && k<0.995f) || (d>=17 && k!=0) || (d==9 && (k<0.2f || k>0.8f)))ExitProcess(597);was=k;}
        if(ref_stays(-1)!=0 || ref_stays(1.0001f)!=1)ExitProcess(598);
        RefPoint flat,steep;RefFace kept_face;copy((BYTE *)&kept_face,(BYTE *)ref_face,sizeof(kept_face));
        track_eye=rv3(0,600,-1500);track_profile=ref_profile=p;track_metal_share=1;
        ref_point(&flat,rv3(0,0,500),rv3(0,1,0),ref_face,0,1,1,FALSE,FALSE);ref_point(&steep,rv3(0,0,500),rv3(0,1,0),ref_face,0,1,0,FALSE,FALSE);
        if(steep.damp!=0 || flat.damp<0.5f || steep.c[0]>flat.c[0]*0.90f || steep.dull<=flat.dull)ExitProcess(599);
        /* A rail is rough metal: its own layer and nothing of the weather's, as far as it is seen. */
        static LitVertex rq[4];rough_handle=77;ref_face[0].rail=1;ref_holes[0]=0;
        if(ref_layers(0,40,rq)!=64)ExitProcess(600);
        ref_point(&steep,rv3(0,0,500),rv3(0,1,0),ref_face,0.5f,1,1,TRUE,TRUE);
        if(steep.c[0]<20 || steep.c[1]!=0 || steep.mask!=0 || steep.damp!=0 || steep.rest!=0 || steep.u[0]<0 || steep.u[0]>1 || steep.v[0]<0 || steep.v[0]>1)ExitProcess(601);
        ref_point(&flat,rv3(0,0,40000),rv3(0,1,0),ref_face,0.5f,1,1,TRUE,TRUE);if(flat.c[0]!=0)ExitProcess(602);
        p->rt_track_rails=0;if(ref_layers(0,40,rq))ExitProcess(603);
        p->rt_track_rails=1;track_eye=rv3(0,600,-60000);if(ref_layers(0,40,rq))ExitProcess(604);
        copy((BYTE *)ref_face,(BYTE *)&kept_face,sizeof(kept_face));ref_holes[0]=0;rough_handle=0;track_eye=rv3(0,600,-1500);
    }
    { /* Pools: cut out of the level road where it rains; their points on its surface, their shore at nothing. */
        RtVec3 keep_normal[SECTIONS][4];float area[2]={0,0},all=0;
        if(!track_metal_built)track_metal_build();
        for(UINT f=0;f<SECTIONS;++f)for(UINT k=0;k<4;++k){keep_normal[f][k]=track_normal[f][k];track_normal[f][k]=rv3(0,1,0);ref_face[f].rain[k]=1;ref_face[f].rail=0;}
        p->rt_track_pools=0.5f;ref_profile=p;
        p->rt_track_wet=0.35f;p->rt_track_rain=0;if(puddle_rains())ExitProcess(643); /* damp is no rain; where it rains, damp will do */
        p->rt_track_rain=1;
        if(!puddle_rains() || !puddle_make() || !puddle_triangles || puddle_points>PUDDLE_POINTS)ExitProcess(605);
        UINT count[2]={0,0};
        for(UINT c=0;c<2;++c)for(UINT f=0;f<SECTIONS;++f){
            const PuddleFace *o=puddle_face[c]+f;count[c]+=o->points;
            if(o->points>PUDDLE_FACE_POINTS || o->triangles>1700)ExitProcess(606);
            for(UINT i=0;i<o->points;++i){
                const PuddlePoint *q=puddle_point+o->point+i;
                if(rt_fabs(q->at.y)>0.01f || q->edge<0 || q->edge>1 || q->n.y<0.999f)ExitProcess(607);
                float deep=puddle_deep(q->at.x,q->at.z,1,0.5f,0);
                if(!c && ((q->edge<0.001f && rt_fabs(deep)>0.07f) || deep< -0.07f))ExitProcess(608); /* (straight between the points it was found at) */
            }
            for(UINT i=0;i<o->triangles;++i){
                const WORD *q=puddle_triangle[o->triangle+i];
                if(q[0]>=o->points || q[1]>=o->points || q[2]>=o->points)ExitProcess(609);
                const PuddlePoint *pp=puddle_point+o->point;
                RtVec3 n=rv3_cross(rv3_sub(pp[q[1]].at,pp[q[0]].at),rv3_sub(pp[q[2]].at,pp[q[0]].at));
                if(pp[q[0]].edge<0.001f && pp[q[1]].edge<0.001f && pp[q[2]].edge<0.001f && n.y!=0 && rt_fabs(n.y)>9000.0f)ExitProcess(610);
                area[c]+=0.5f*rt_fabs(n.y);
                static float turns[SECTIONS];if(rt_fabs(n.y)>4.0f){float turn=turns[f];if(turn==0)turns[f]=turn=n.y;if(turn*n.y<0)ExitProcess(611);} /* all one way round */
            }
        }
        all=2800.0f*1800.0f*SECTIONS;
        if(area[0]<all*0.08f || area[0]>all*0.70f || rt_fabs(area[1]-area[0])>area[0]*0.06f || count[1]*2>count[0])ExitProcess(612);
        /* None on a slope, none where it is dry, none where none are wanted. */
        for(UINT way=0;way<3;++way){
            for(UINT f=0;f<SECTIONS;++f)for(UINT k=0;k<4;++k){track_normal[f][k]=way?rv3(0,1,0):rv3(0.1736f,0.9848f,0);ref_face[f].rain[k]=way==1?0.0f:1.0f;}
            p->rt_track_pools=way==2?0.0f:0.5f;
            if(puddle_make() && puddle_triangles)ExitProcess(613);
        }
        /* Rain: the game's own drops, each where and when it comes down on deep water, and once. */
        for(UINT f=0;f<SECTIONS;++f)for(UINT k=0;k<4;++k){track_normal[f][k]=rv3(0,1,0);ref_face[f].rain[k]=1;}
        p->rt_track_pools=0.8f;p->rt_track_ripple=1;puddle_make();ring_faces=0;rain_forget();
        for(UINT f=0;f+1<SECTIONS;++f)if(puddle_face[0][f].triangles)ring_face[ring_faces++]=(WORD)f;
        {
            static BYTE drops[RAIN_DROPS*RAIN_DROP];
            BYTE *keep_drops=*(BYTE **)(game+0x518440);
            UINT wet=0,dry=0,seed=77;
            *(BYTE **)(game+0x518440)=drops;
            for(UINT i=0;i<RAIN_DROPS;++i){ /* a tick's fall before the road, all over it */
                BYTE *d=drops+i*RAIN_DROP;LONG *m=(LONG *)(d+4),*at=(LONG *)(d+16);
                rt_zero(d,RAIN_DROP);
                d[0]=i<RINGS/RAIN_EACH?3:(i<228?4:2);m[0]=160;m[1]=480;
                at[0]=(LONG)(rain_chance(seed++)*2400.0f)-1200;at[1]=-240;at[2]=(LONG)(rain_chance(seed++)*(1800.0f*(SECTIONS-2)))+100;
                *(LONG *)(d+40)=10;
            }
            rain_falls(5.0f); /* seen for the first time, where they are: too long ago to tell */
            if(rain_rings)ExitProcess(631);
            rain_falls(5.1f);if(rain_rings)ExitProcess(632); /* nothing moved */
            for(UINT tick=0;tick<3;++tick){
                for(UINT i=0;i<RAIN_DROPS;++i){BYTE *d=drops+i*RAIN_DROP;for(UINT k=0;k<3;++k)((LONG *)(d+16))[k]+=((LONG *)(d+4))[k];--*(LONG *)(d+40);}
                rain_falls(5.2f);
                if(tick && rain_rings!=wet)ExitProcess(633); /* below it: never again */
                wet=rain_rings;
            }
            UINT want=0;
            for(UINT i=0;i<RINGS/RAIN_EACH;++i){
                const LONG *at=(const LONG *)(drops+i*RAIN_DROP+16);
                float x=(float)at[0]-400.0f,z=(float)at[2]; /* as it went through: half of its first tick */
                float deep=puddle_deep(x,z,1,0.8f,0);
                if(deep>PUDDLE_RIM+0.004f){++want;BOOL has=FALSE;for(UINT r=0;r<RINGS;++r)if(ring[r].live && rt_fabs(ring[r].at.x-x)<2 && rt_fabs(ring[r].at.z-z)<2)has=TRUE;if(!has && deep>PUDDLE_RIM*1.2f)ExitProcess(634);}
                else if(deep<PUDDLE_RIM-0.004f)++dry;
            }
            if(want<4 || !dry || wet<want || wet>RINGS)ExitProcess(635);
            for(UINT r=0;r<RINGS;++r)if(ring[r].live){
                const PuddleRing *o=ring+r;
                if(puddle_deep(o->at.x,o->at.z,1,0.8f,0)<PUDDLE_RIM*0.99f || rt_fabs(o->at.y)>0.01f || o->size<15 || o->size>170 || o->life<0.4f || o->life>1.1f || o->born>5.2f || o->born<5.2f-1.001f/30.0f)ExitProcess(638);
            }
            /* A new drop in an old one's place, two ticks on at once, and none on a slope or under a roof. */
            rain_forget();
            for(UINT i=0;i<RAIN_DROPS;++i){BYTE *d=drops+i*RAIN_DROP;rt_zero(d,RAIN_DROP);}
            for(UINT r=0;r<2;++r){
                BYTE *d=drops;LONG *m=(LONG *)(d+4),*at=(LONG *)(d+16);
                const PuddlePoint *q=0;
                for(UINT k=0;k<puddle_points && !q;++k)if(puddle_point[k].edge>=0.999f && puddle_deep(puddle_point[k].at.x,puddle_point[k].at.z,1,0.8f,0)>PUDDLE_RIM*2 && rt_fabs(puddle_point[k].at.x)<1000)q=puddle_point+k;
                if(!q)ExitProcess(639);
                rain_left[0]=5;d[0]=3;m[0]=0;m[1]=480;at[0]=(LONG)q->at.x;at[1]=600;at[2]=(LONG)q->at.z;*(LONG *)(d+40)=18;
                if(r)for(UINT f=0;f<SECTIONS;++f)for(UINT k=0;k<4;++k)track_normal[f][k]=rv3(0,0.9f,0.43f);
                rain_falls(6.0f);
                if(r?rain_rings!=1:rain_rings<1)ExitProcess(640+r);
                if(!r){BOOL has=FALSE;for(UINT k=0;k<RINGS;++k)if(ring[k].live && rt_fabs(ring[k].at.x-(float)at[0])<2 && rt_fabs(ring[k].at.z-(float)at[2])<2 && rt_fabs(ring[k].born-(6.0f-1.25f/30.0f))<0.002f)has=TRUE;if(!has)ExitProcess(642);}
                rain_rings=1;
            }
            for(UINT f=0;f<SECTIONS;++f)for(UINT k=0;k<4;++k)track_normal[f][k]=rv3(0,1,0);
            *(BYTE **)(game+0x518440)=keep_drops;rain_forget();
        }
        /* Its picture: nothing at its edge or in its middle, lighter on one side and darker on the other. */
        float far_side=0,near_side=0;
        for(UINT i=0;i<64;++i){float s,c;rt_sincos((float)i*0.0981748f,&s,&c);if(ring_slope(c,s)!=0 || ring_slope(0.04f*c,0.04f*s)!=0)ExitProcess(633);}
        for(UINT i=0;i<100;++i){float y=0.60f+0.004f*(float)i,a=ring_slope(0,y),b=ring_slope(0,-y);if(a>1 || a< -1)ExitProcess(634);if(a>far_side)far_side=a;if(b< -near_side)near_side=-b;}
        if(far_side<0.3f || near_side<0.3f)ExitProcess(635);
        for(UINT f=0;f<SECTIONS;++f)for(UINT k=0;k<4;++k)track_normal[f][k]=keep_normal[f][k];
        puddle_forget();
        /* On the water's plane a place mirrors what is seen through itself, however far off. */
        static PuddleView view;float u,v;rt_zero(&view,sizeof(view));
        view.m[0]=view.m[5]=view.m[10]=view.m[15]=1;view.x=0.375f;view.y=-0.6667f;view.moved=rv3(100,200,300);view.up=rv3(0,1,0);view.at=rv3(-40,0,70);
        for(UINT i=0;i<3;++i){
            puddle_place(&view,rv3(600,0,1300),rv3_norm(rv3(500,200,1000)),i==0?0.0f:(i==1?0.001f:0.00005f),&u,&v);
            if(rt_fabs(u-(1-0.6875f))>1e-3f || rt_fabs(v-(0.5f+0.6667f*0.2f))>1e-3f)ExitProcess(614);
        }
        /* A little over it, what is far off is where it was, and what is near moves down with it. */
        float u2,v2;puddle_place(&view,rv3(600,50,1300),rv3_norm(rv3(500,150,1000)),0,&u2,&v2);
        if(rt_fabs(v2-(0.5f+0.6667f*0.15f))>1e-3f)ExitProcess(615);
        puddle_place(&view,rv3(600,50,1300),rv3_norm(rv3(500,150,1000)),0.002f,&u,&v);
        if(v<=v2+0.005f)ExitProcess(616);
        /* Its matrices: a point over the plane is upside down under it, what is under it is cut. */
        float *vm=(float *)(image+0x8b210),*pm=(float *)(image+0x8b190),keep_v[16],keep_p[16],n[3]={0,-1,0},mv[16],mp[16];
        copy((BYTE *)keep_v,(BYTE *)vm,64);copy((BYTE *)keep_p,(BYTE *)pm,64);
        for(UINT i=0;i<16;++i)vm[i]=pm[i]=0;
        vm[0]=27.2f;vm[5]=-32;vm[10]=48;vm[15]=1;pm[0]=0.6618f;pm[5]=1;pm[10]=1.0007f;pm[11]=1;pm[14]=-2.0013f;
        puddle_matrices(n,0.16f,TRUE,mv,mp); /* (y down: the plane 0.16 under the eye) */
        for(UINT i=0;i<4;++i){
            static const float at[4][3]={{0.7f,-0.5f,4},{0.7f,0.15f,4},{0.7f,0.17f,4},{-2,-9,30}};float c[4],q[4];
            for(UINT k=0;k<4;++k)c[k]=at[i][0]*mv[k]+at[i][1]*mv[4+k]+at[i][2]*mv[8+k]+mv[12+k];
            for(UINT k=0;k<4;++k)q[k]=c[0]*mp[k]+c[1]*mp[4+k]+c[2]*mp[8+k]+c[3]*mp[12+k];
            float x=q[0]/q[3],y=q[1]/q[3],depth=q[2]/q[3];
            if(rt_fabs(x-(-at[i][0]*27.2f*0.6618f/(at[i][2]*48)))>1e-3f || rt_fabs(y-(-(0.32f-at[i][1])*32/(at[i][2]*48)))>1e-3f)ExitProcess(617);
            if(i==2?depth>0:(depth<=0 || depth>=1))ExitProcess(618);
        }
        puddle_matrices(n,0,FALSE,mv,mp);for(UINT k=0;k<16;++k)if(mp[k]!=pm[k])ExitProcess(619);
        copy((BYTE *)vm,(BYTE *)keep_v,64);copy((BYTE *)pm,(BYTE *)keep_p,64);
    }
    { /* A part of the screen: whole points, drawn and kept; what is wanted is in it; and everything is where it was, at half the size. */
        RECT from,drawn,to;float rect[4]={0.30f,0.60f,0.55f,0.90f},none[4]={2,-1,2,-1},all[4]={0,1,0,1};
        D3DVIEWPORT whole={0};whole.dwWidth=640;whole.dwHeight=480;whole.dvScaleX=640;whole.dvScaleY=480;whole.dwX=8;whole.dwY=4;whole.dvMaxZ=1;
        if(water_part(none,&whole,&from,&drawn,&to) || !water_part(all,&whole,&from,&drawn,&to) || from.left || from.top || from.right<640 || from.right>645 || from.bottom!=480 || drawn.right-drawn.left!=from.right/2)ExitProcess(685);
        for(UINT pass=0;pass<3;++pass){
            if(pass==1){rect[0]=0.02f;rect[1]=0.5f;}
            if(pass==2){rect[0]=0.9f;rect[1]=1.0f;rect[2]=0.93f;rect[3]=1.0f;}
            if(!water_part(rect,&whole,&from,&drawn,&to) || from.left%6 || from.right%6 || from.top%6 || from.bottom%6 || from.left>(LONG)(rect[0]*640) || from.right<(LONG)(rect[1]*640) || from.top>(LONG)(rect[2]*480) || from.bottom<(LONG)(rect[3]*480))ExitProcess(686);
            if(drawn.right-drawn.left!=(from.right-from.left)/2 || drawn.bottom-drawn.top!=(from.bottom-from.top)/2 || to.left*3!=from.left || to.right*3!=from.right || to.top*3!=from.top || to.bottom*3!=from.bottom || drawn.left<8 || drawn.right>648 || drawn.top<4 || drawn.bottom>484)ExitProcess(687);
            D3DVIEWPORT part=whole;
            part.dwX=(DWORD)drawn.left;part.dwY=(DWORD)drawn.top;part.dwWidth=(DWORD)(drawn.right-drawn.left);part.dwHeight=(DWORD)(drawn.bottom-drawn.top);part.dvScaleX=(float)part.dwWidth;part.dvScaleY=(float)part.dwHeight;
            float view[16]={27.2f,0,0,0,0,-32,0,0,0,0,48,0,0,0,0,1},p0[16]={0.6618f,0,0,0,0,1.0f,0,0,0,0,1.0007f,1,0,0,-2.0013f,0};
            TlView v;tl_matrix(&v,view,p0);water_lens(&v,&whole,&part,&from);
            copy((BYTE *)&water_now.full,(const BYTE *)&whole,sizeof(whole));copy((BYTE *)&water_now.part,(const BYTE *)&part,sizeof(part));water_now.to=to;
            for(UINT n=0;n<20;++n){
                float q[4]={same_random(-0.3f,0.3f),same_random(-0.2f,0.2f),same_random(0.2f,3),1},a[4]={0,0,0,0},b[4]={0,0,0,0},m[16];
                for(UINT x=0;x<4;++x)for(UINT y=0;y<4;++y){m[x*4+y]=0;for(UINT z=0;z<4;++z)m[x*4+y]+=view[x*4+z]*p0[z*4+y];}
                for(UINT x=0;x<4;++x)for(UINT y=0;y<4;++y){a[y]+=q[x]*m[x*4+y];b[y]+=q[x]*v.m[x*4+y];}
                float x0=8+320+a[0]/a[3]*640,y0=4+240-a[1]/a[3]*480,x1=v.cx+b[0]/b[3]*v.sx,y1=v.cy-b[1]/b[3]*v.sy;
                if(rt_fabs((float)drawn.left+(x0-8-(float)from.left)*0.5f-x1)>0.03f || rt_fabs((float)drawn.top+(y0-4-(float)from.top)*0.5f-y1)>0.03f || a[2]!=b[2] || a[3]!=b[3])ExitProcess(688);
                /* inside the part, and nowhere else, it is not off the screen */
                BOOL in=x1>=(float)drawn.left && x1<=(float)drawn.right && y1>=(float)drawn.top && y1<=(float)drawn.bottom;
                TlClip c={b[0],b[1],b[2],b[3]};if(in!=!(tl_code(&v,&c)&15u) && rt_fabs(x1-(float)drawn.left)>0.1f && rt_fabs(x1-(float)drawn.right)>0.1f && rt_fabs(y1-(float)drawn.top)>0.1f && rt_fabs(y1-(float)drawn.bottom)>0.1f)ExitProcess(688);
            }
        }
    }
    { /* The frame: first what stands over the water, upside down and copied; then all of it, by its own matrices. */
        static IDirect3DDeviceVtbl vt;static IDirect3DViewportVtbl pt;static IDirectDrawSurfaceVtbl st;
        IDirect3DDevice d={&vt};IDirect3DViewport port={&pt};IDirectDrawSurface surface={&st};
        IDirectDrawSurface *old_target=*(IDirectDrawSurface **)(image+0xabd24);IDirect3DDevice *old_dev=*(IDirect3DDevice **)(image+0xc8d10);int old_flash=*(int *)(image+0x8bba8);
        vt.Execute=puddle_test_execute;vt.BeginScene=puddle_test_begin;vt.EndScene=puddle_test_end;vt.SetMatrix=puddle_test_matrix;
        pt.GetViewport=puddle_test_get;pt.SetViewport=puddle_test_set;pt.Clear=puddle_test_clear;st.Blt=puddle_test_blt;
        static DWORD execute[8]={11,12,13,14,15,16,17,18},states[8]={1,1,1,1,1,2,2,2},*keep_execute=0,*keep_states=0;
        keep_execute=distance_execute;keep_states=distance_states;distance_execute=execute;distance_states=states;
        *(IDirectDrawSurface **)(image+0xabd24)=&surface;*(IDirect3DDevice **)(image+0xc8d10)=&d;*(int *)(image+0x8bba8)=0;
        puddle_page.surface=&surface;puddle_page.handle=90;puddle_handle=90;puddle_device=&d;puddle_failed=0;puddle_wide=256;puddle_high=256;
        puddle_now.rect[0]=0.30f;puddle_now.rect[1]=0.60f;puddle_now.rect[2]=0.55f;puddle_now.rect[3]=0.90f;
        D3DVIEWPORT whole={0};whole.dwSize=sizeof(whole);whole.dwWidth=640;whole.dwHeight=480;whole.dvScaleX=640;whole.dvScaleY=480;whole.dvMaxZ=1;
        for(UINT way=0;way<4;++way){ /* wanted; not; a flash; no plane */
            puddle_wanted=way!=1;puddle_now.mirrors=way!=3;puddle_now.n[0]=puddle_now.n[2]=0;puddle_now.n[1]=-1;puddle_now.d=0.2f;*(int *)(image+0x8bba8)=way==2?255:0;
            for(UINT i=0;i<8;++i)puddle_test_calls[i]=0;
            frame_begun=FALSE;tl_mirror[0].ready=tl_mirror[1].ready=FALSE;
            water_begin(&whole);
            if(water_now.on!=(way==0) || tl_mirror[0].ready!=(way==0) || tl_mirror[1].ready!=(way==0))ExitProcess(619);
            /* Two of its own, and one of the game's between them. */
            for(UINT i=0;i<3;++i){tl_drawn[i].buffer=(IDirect3DExecuteBuffer *)(UINT_PTR)(21+i);tl_drawn[i].flags=i==1?1:2;tl_drawn[i].own=i!=1;tl_drawn[i].stage=QUEUE_STAGE_SOLID;tl_drawn[i].view=100;tl_drawn[i].projection=200;}
            tl_drawns=3;
            for(UINT i=0;i<8;++i)if(frame_execute(&d,(IDirect3DExecuteBuffer *)(UINT_PTR)(i+11),&port,states[i])!=(HRESULT)(i+11))ExitProcess(620);
            for(UINT i=0;i<3 && way==0;++i)if(puddle_test_order[i]!=21+i)ExitProcess(621);
            for(UINT i=0;i<8;++i)if(puddle_test_order[(way?0:3)+i]!=11+i)ExitProcess(622);
            /* executes, scenes, matrices (the game's one: both, and back), copies */
            if(puddle_test_calls[0]!=(way?8u:11u) || puddle_test_calls[1]!=(way?0u:2u) || puddle_test_calls[2]!=(way?0u:2u) || puddle_test_calls[3]!=(way?0u:4u) || puddle_test_calls[4]!=(way?0u:2u) || puddle_test_calls[5]!=(way?0u:2u))ExitProcess(623);
            if(!way && (puddle_test_wide!=640 || !puddle_test_restored || puddle_test_half<96 || puddle_test_half>120))ExitProcess(624); /* the part with water, at half the size, and the whole again */
            if(!way && (puddle_test_to.right-puddle_test_to.left!=(LONG)(puddle_test_half*2/3) || puddle_test_to.bottom>160 || puddle_test_to.top>(LONG)(0.52f*160)))ExitProcess(624);
            frame_presented();if(frame_begun || water_now.on || tl_begun)ExitProcess(625);
        }
        tl_drawns=0;tl_mirror[0].ready=tl_mirror[1].ready=FALSE;
        { /* What cannot be copied to is tried smaller, until there is nothing smaller; a new level starts again. */
            puddle_page.surface=0;puddle_page.handle=0;puddle_option=0;puddle_failed=0;puddle_error=0;
            for(UINT k=0;k<PUDDLE_OPTIONS;++k){if(puddle_failed || puddle_option!=k)ExitProcess(689);puddle_smaller((HRESULT)0x8007000e);}
            if(puddle_failed<=3 || puddle_error!=(HRESULT)0x8007000e)ExitProcess(690);
            puddle_forget();if(puddle_option || puddle_failed)ExitProcess(691);
        }
        distance_execute=keep_execute;distance_states=keep_states;puddle_page.surface=0;puddle_page.handle=0;puddle_device=0;puddle_handle=0;puddle_now.mirrors=FALSE;
        *(IDirectDrawSurface **)(image+0xabd24)=old_target;*(IDirect3DDevice **)(image+0xc8d10)=old_dev;*(int *)(image+0x8bba8)=old_flash;
        if(image[RVA_frame_execute]!=0xe8 || image[RVA_frame_execute+5]!=0x47 || image+RVA_frame_execute+5+*(LONG *)(image+RVA_frame_execute+1)!=(BYTE *)(UINT_PTR)frame_execute)ExitProcess(626);
    }
    { /* A dry track's road opens up along the view; its walls and ceiling, what is wet, and the other tracks do not. */
        float keep_dry=ref_dry,last=0;
        ref_dry=1;
        for(UINT i=0;i<=20;++i){
            float facing=1.0f-(float)i*0.05f,o=ref_open(facing,1,1);
            if(o<last || o>1.0001f || (facing>0.52f && o!=0))ExitProcess(646);
            last=o;
        }
        if(last<0.99f || ref_open(0.05f,0.2f,1)!=0 || ref_open(0.05f,-1,1)!=0 || ref_open(0.05f,1,0.36f)!=0)ExitProcess(647);
        float up=ref_share(0.2f,0,0,1),along=ref_share(0.95f,0,0,1),wet=ref_share(0.95f,1,1,1);
        ref_dry=0;
        if(ref_open(0.05f,1,1)!=0 || rt_fabs(ref_share(0.2f,0,0,1)-(0.035f+0.22f*0.00032f))>1e-4f || up>ref_share(0.2f,0,0,1) || along<ref_share(0.95f,0,0,1)*0.95f || wet!=ref_share(0.95f,1,1,1) || up>0.03f)ExitProcess(648);
        ref_dry=keep_dry;
        /* Seen in what a point shows: less kept back by the material and the clouds from low down (but some: its grain shines). */
        RefFace face;RefPoint far_off,close_by;rt_zero(&face,sizeof(face));face.gloss=0.3f;face.axis=1;
        float keep_wet=p->rt_track_wet,keep_ripple=p->rt_track_ripple;
        ref_profile=p;p->rt_track_wet=0;p->rt_track_ripple=0;track_eye=rv3(0,400,0);track_metal_share=1;ref_dry=1;
        ref_point(&far_off,rv3(0,0,6000),rv3(0,1,0),&face,0,0,1,FALSE,FALSE);ref_point(&close_by,rv3(0,0,250),rv3(0,1,0),&face,0,0,1,FALSE,FALSE);
        if(far_off.dull>0.45f || far_off.dull<0.25f || close_by.dull<0.9f || far_off.mask>0.4f || close_by.mask<0.9f || far_off.c[0]<150 || far_off.c[0]<close_by.c[0]*1.5f)ExitProcess(649);
        p->rt_track_wet=keep_wet;p->rt_track_ripple=keep_ripple;ref_dry=keep_dry;track_eye=rv3(0,600,-1500);
    }
    { /* The road's relief is seen by its light: none of it under light from all round, more under light from a side or in what is thrown back. */
        TrackCarve c[3];TrackPoint tp;rt_zero(&tp,sizeof(tp));tp.p=rv3(0,0,500);tp.n=rv3(0,1,0);
        track_eye=rv3(0,600,-600);track_metal_share=1;p->rt_track_relief=1;track_profile=p;
        track_relief_point(c,&tp,0,0,0,rv3(1,0,0),rv3(0,0,1));track_relief_point(c+1,&tp,0.9f,0,0,rv3(1,0,0),rv3(0,0,1));track_relief_point(c+2,&tp,0,0,0.6f,rv3(1,0,0),rv3(0,0,1));
        if(c[0].cut!=0 || c[1].cut<0.3f || c[1].cut>0.62f || c[2].cut<0.3f || c[1].lean[0]<0.7f || c[0].lean[1]<=0)ExitProcess(636);
        tp.p=rv3(0,0,12000);track_relief_point(c,&tp,0.9f,0,1,rv3(1,0,0),rv3(0,0,1));if(c[0].cut!=0)ExitProcess(637);
        track_eye=rv3(0,600,-1500);
    }
    { /* What is drawn when: the track, the water on it, what stands over that, what is thrown on all of it. */
        static LitVertex plain[3],water[3];static BYTE e[96];
        for(UINT i=0;i<3;++i){plain[i]=(LitVertex){0};water[i]=(LitVertex){0};water[i].reserved=PUDDLE_FRAME_TAG;}
        for(UINT i=0;i<sizeof(e);++i)e[i]=0;
        UINT sky=backdrop_count;backdrop_count=0;
        *(LitVertex **)(e+0x48)=plain;*(UINT *)(e+0x4c)=3;distance_track[0]=4;distance_track[1]=9;distance_side[6]=1;
        puddle_wanted=FALSE;
        if(queue_stage(5,e)!=QUEUE_STAGE_TRACK || queue_stage(6,e)==QUEUE_STAGE_TRACK || queue_stage(9,e)!=QUEUE_STAGE_UNSEEN)ExitProcess(627);
        *(UINT *)(e+0x54)=1;if(queue_stage(9,e)!=QUEUE_STAGE_EFFECTS)ExitProcess(628);
        LitVertex *frame=rt_frame_verts;frame[0].reserved=PUDDLE_FRAME_TAG;*(LitVertex **)(e+0x48)=frame;if(queue_stage(5,e)!=QUEUE_STAGE_WATER)ExitProcess(629);
        frame[0].reserved=SHIP_HALO_TAG;if(queue_stage(5,e)!=QUEUE_STAGE_ON_TRACK || queue_stage(20,e)!=QUEUE_STAGE_ON_HULLS)ExitProcess(630);
        frame[0].reserved=0;distance_side[6]=0;distance_track[0]=distance_track[1]=0;backdrop_count=sky;
    }
    /* A sky that comes later, or another device, and it is made anew. */
    rt_baked_valid=TRUE;ref_handle=78;ref_device=&device;ref_skyless=TRUE;backdrop_count=3;
    if(ref_frame() || rt_baked_valid)ExitProcess(441);
    backdrop_count=0;rt_baked_valid=TRUE;*(IDirect3DDevice **)(image+0xc8d10)=0;
    if(ref_frame() || ref_handle || rt_baked_valid)ExitProcess(442);
    *(IDirect3DDevice **)(image+0xc8d10)=&device;
    test_light_bake(image,wall,wv);
    copy((BYTE *)scene_profiles,(const BYTE *)&kept,sizeof(kept));
    *(BYTE ***)(image+0x6650fc)=old_objects;*(BYTE **)(image+0x65f794)=old_track;render_entries=old_queue;
    *(IDirectDraw **)(image+0xc8b50)=old_dd;*(IDirect3DDevice **)(image+0xc8d10)=old_device;
    distance_active=old_distance;*(int *)(image+0x53f19c)=old_count;*(WORD *)(image+0xc8620)=old_sets;
    rt_forget_level();backdrop_count=old_sky;backdrop_lists=old_lists;scene_track_faces_ptr=0;track_metal_forget();
}
