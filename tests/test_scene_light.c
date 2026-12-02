/* Scenery lit by the texel (scene_lightmap.c): a wall beside a road, a plate that keeps
 * the moon off its foot, a second wall in the same place, and a lamp. */
typedef struct LightSurface {IDirectDrawSurfaceVtbl *v;BYTE *pixels;UINT w,h;BOOL alive;} LightSurface;
typedef struct LightTexture {IDirect3DTextureVtbl *v;} LightTexture;
static LightSurface light_surface;static LightTexture light_texture;static BOOL light_refuses;static UINT light_made;
static HRESULT WINAPI light_lock(IDirectDrawSurface *s,RECT *r,DDSURFACEDESC *d,DWORD f,HANDLE h){d->lpSurface=((LightSurface *)s)->pixels;d->lPitch=(LONG)((LightSurface *)s)->w*4;return 0;}
static HRESULT WINAPI light_unlock(IDirectDrawSurface *s,void *p){return 0;}
static ULONG WINAPI light_release(IDirectDrawSurface *s){((LightSurface *)s)->alive=FALSE;return 0;}
static HRESULT WINAPI light_query(IDirectDrawSurface *s,REFIID i,void **o){*o=&light_texture;return 0;}
static HRESULT WINAPI light_get_handle(IDirect3DTexture *t,IDirect3DDevice *d,D3DTEXTUREHANDLE *h){*h=7001;return 0;}
static ULONG WINAPI light_texture_release(IDirect3DTexture *t){return 0;}
static LightSurface light_small; /* the smaller copies of it, as one */
static HRESULT WINAPI light_attached(IDirectDrawSurface *s,DDSCAPS *c,IDirectDrawSurface **o){(void)c;light_small=light_surface;light_small.pixels=((LightSurface *)s)->pixels;*o=(IDirectDrawSurface *)&light_small;return 0;}
static HRESULT WINAPI light_create(IDirectDraw *dd,DDSURFACEDESC *d,IDirectDrawSurface **o,IUnknown *u){
    static IDirectDrawSurfaceVtbl sv={.QueryInterface=light_query,.Release=light_release,.Lock=light_lock,.Unlock=light_unlock,.GetAttachedSurface=light_attached};
    static IDirect3DTextureVtbl tv={.GetHandle=light_get_handle,.Release=light_texture_release};
    if(light_refuses)return E_FAIL;
    ++light_made;
    light_texture.v=&tv;light_surface.v=&sv;light_surface.w=d->dwWidth;light_surface.h=d->dwHeight;light_surface.alive=TRUE;
    if(light_surface.pixels)VirtualFree(light_surface.pixels,0,MEM_RELEASE);
    light_surface.pixels=VirtualAlloc(0,d->dwWidth*d->dwHeight*4,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    *o=(IDirectDrawSurface *)&light_surface;return 0;
}
static void light_object(BYTE *object,BYTE *skeleton,LitVertex *v,UINT n,ShadowList *lists,ShadowTriangle *t,UINT triangles,const char *name){
    for(UINT i=0;i<128;++i)object[i]=0;
    for(UINT i=0;i<80;++i)skeleton[i]=0;
    for(UINT i=0;name[i] && i<15;++i)object[i]=(BYTE)name[i];
    ((SHORT *)skeleton)[0]=((SHORT *)skeleton)[4]=((SHORT *)skeleton)[8]=4096;
    for(UINT i=0;i<32;++i){lists[i].count=0;lists[i].triangles=0;}
    lists[0].count=triangles;lists[0].triangles=t;
    *(SHORT *)(object+0x10)=(SHORT)n;*(WORD *)(object+0x18)=0x3039;*(ShadowList **)(object+0x1c)=lists;
    *(LitVertex **)(object+0x2c)=v;*(BYTE **)(object+0x30)=skeleton;
}
static void light_quad(LitVertex *v,ShadowTriangle *t,UINT from,DWORD colour,const float p[4][3]){
    for(UINT k=0;k<4;++k){v[k]=(LitVertex){0};v[k].x=p[k][0]/4096;v[k].y=p[k][1]/4096;v[k].z=p[k][2]/4096;v[k].color=colour;}
    t[0]=(ShadowTriangle){(WORD)from,(WORD)(from+1),(WORD)(from+2),0x700};t[1]=(ShadowTriangle){(WORD)(from+1),(WORD)(from+3),(WORD)(from+2),0x700};
}
/* What a point of a face shows: twice its texel, times its corners' colour. */
static float light_shown(const LmFace *f,UINT x,UINT y){
    const BYTE *t=light_surface.pixels+((f->y+y)*light_surface.w+f->x+x)*4;
    DWORD c=rt_scn_objs[f->object].verts[f->v[0]].color;
    return 2.0f*(float)t[1]/255.0f*(float)((c>>8)&255)/255.0f;
}
static void test_scene_light(BYTE *image){
    static LONG rv[8*4];static BYTE rf[2*20],track[32],wall[128],plate[128],lamp[128],sk[3][80],entries[8*96];
    static LitVertex wv[8],pv[4],lv[4];static ShadowTriangle wt[4],pt[2],lt[2];static ShadowList wl[32],pl[32],ll[32];
    static IDirectDrawVtbl ddv={.CreateSurface=light_create};static IDirectDraw dd={&ddv};static IDirect3DDeviceVtbl dev;static IDirect3DDevice device={&dev};
    /* Road: x -3000..3000, z 0..8000, on the ground. */
    for(UINT q=0;q<2;++q){
        for(UINT k=0;k<4;++k){rv[(q*4+k)*4]=(k==1 || k==2)?3000:-3000;rv[(q*4+k)*4+1]=0;rv[(q*4+k)*4+2]=(LONG)(q*4000+(k>=2?4000:0));*(WORD *)(rf+q*20+k*2)=(WORD)(q*4+k);}
        *(SHORT *)(rf+q*20+10)=-4096;rf[q*20+15]=1;rf[q*20+16]=rf[q*20+17]=rf[q*20+18]=90;
    }
    for(UINT i=0;i<32;++i)track[i]=0;
    *(LONG *)track=8;*(LONG *)(track+4)=2;*(LONG **)(track+12)=rv;*(BYTE **)(track+16)=rf;
    static const float wall_at[4][3]={{3200,-6000,1000},{3200,-6000,5000},{3200,0,1000},{3200,0,5000}};
    static const float plate_at[4][3]={{1800,-3000,0},{3190,-3000,0},{1800,-3000,6000},{3190,-3000,6000}};
    static const float lamp_at[4][3]={{3100,-5000,6000},{3100,-5000,6300},{3100,-4700,6000},{3100,-4700,6300}};
    light_quad(wv,wt,0,0xff808080u,wall_at);light_quad(wv+4,wt+2,4,0xff606060u,wall_at);
    light_quad(pv,pt,0,0xff707070u,plate_at);light_quad(lv,lt,0,0xffffffffu,lamp_at);
    for(UINT k=1;k<4;++k)pv[k].color=0xff101010u; /* one corner of it far brighter than the rest */
    light_object(wall,sk[0],wv,8,wl,wt,4,"wall");light_object(plate,sk[1],pv,4,pl,pt,2,"plate");light_object(lamp,sk[2],lv,4,ll,lt,2,"tile");
    *(BYTE **)(wall+0x3c)=plate;*(BYTE **)(plate+0x3c)=lamp;
    BYTE *list[2]={wall,0},**old_objects=*(BYTE ***)(image+0x6650fc),*old_track=*(BYTE **)(image+0x65f794),*old_queue=render_entries;
    IDirectDraw *old_dd=*(IDirectDraw **)(image+0xc8b50);IDirect3DDevice *old_device=*(IDirect3DDevice **)(image+0xc8d10);
    BOOL old_distance=distance_active,old_race=refresh_race,old_installed=installed,old_loading=scene_level_loading;
    int old_count=*(int *)(image+0x53f19c);WORD old_sets=*(WORD *)(image+0xc8620);
    DWORD old_view=*(DWORD *)(image+0x8c98c),old_menu=*(DWORD *)(image+0x8c9d4);
    *(BYTE ***)(image+0x6650fc)=list;*(BYTE **)(image+0x65f794)=track;*(WORD *)(image+0xc8620)=0;
    *(IDirectDraw **)(image+0xc8b50)=&dd;*(IDirect3DDevice **)(image+0xc8d10)=&device;distance_active=TRUE;
    static SceneTrackProfile kept;copy((BYTE *)&kept,(const BYTE *)scene_profiles,sizeof(kept));
    SceneTrackProfile *p=scene_profiles;
    static const char night[]="defaults:\n  rt_mode: night_local\n  sun_dir: [-0.70, 0.60, 0.05]\n  rt_scene_light: 1.00\n  rt_gi_bounce: 0.0\n  exposure: 1.00\n";
    UINT length=0;while(night[length])++length;
    if(!scene_light_parse_yaml(night,length) || p->rt_scene_light!=1.0f)ExitProcess(399);
    /* Round 0: no texture to be had; 1: turned off; 2: lit. */
    static DWORD corner[3];
    for(UINT round=0;round<3;++round){
        light_refuses=round==0;p->rt_scene_light=round==1?0.0f:1.0f;
        scene_track_faces_ptr=0;rt_baked_valid=FALSE;rt_baked_scn_head=0;++scene_yaml_gen;
        for(UINT i=0;i<8;++i)wv[i].color=i<4?0xff808080u:0xff606060u;
        light_made=0;rt_prepare_track(0);
        if(!rt_baked_valid)ExitProcess(400);
        corner[round]=wv[4].color; /* of two in one place, the one drawn last */
        if(round<2 && (lm_valid || lm_handle || light_made))ExitProcess(401);
    }
    if(!lm_valid || lm_handle!=7001 || light_made!=1 || light_surface.w!=LM_WIDE)ExitProcess(402);
    /* One wall is lit, not both, and the lamp is what it was; wall and plate are one patch each. */
    if(lm_scene_faces!=2 || lm_object[2].count || lm_object[0].count!=4 || lm_object[1].count!=4)ExitProcess(403);
    const LmFace *w=lm_faces[0].object==0?lm_faces:lm_faces+1;
    if(w->corners!=4 || w->n.x>-0.99f)ExitProcess(404); /* it faces the road */
    /* Above the plate it lies in the moon, under it in the shade, and the step is soft. */
    UINT column=w->w/2,high=0,low=0;float most=0,least=9,step=0;
    for(UINT y=0;y<w->h;++y){
        RtVec3 at,n;float c[3];lm_texel_at(w,column,y,&at,&n,c);
        float s=light_shown(w,column,y);
        if(at.y>4800){++high;if(s>most)most=s;}
        if(at.y>2050 && at.y<2700){++low;if(s<least)least=s;}
        if(y){float d=rt_fabs(s-light_shown(w,column,y-1));if(d>step)step=d;}
    }
    if(!high || !low || most<least*1.35f || step>(most-least)*0.75f)ExitProcess(405);
    /* Nothing of it was cut off at twice the corners' colour. */
    for(UINT y=0;y<w->h;++y)for(UINT x=0;x<w->w;++x)for(UINT q=0;q<3;++q)if(light_surface.pixels[((w->y+y)*light_surface.w+w->x+x)*4+q]>=255)ExitProcess(406);
    for(UINT i=0;i<lm_scene_faces;++i)for(UINT q=0;q<3;++q)if(lm_faces[i].mean[q]*2.0f<lm_faces[i].most[q]-1e-4f)ExitProcess(406);
    if(corner[2]==corner[1])ExitProcess(407);
    /* In the frame: right after the object, with it among the solid things, on its own points. */
    render_entries=entries;installed=refresh_race=TRUE;scene_level_loading=FALSE;*(DWORD *)(image+0x8c98c)=1;*(DWORD *)(image+0x8c9d4)=0;
    for(UINT moved=0;moved<4;++moved){
        for(UINT i=0;i<sizeof(entries);++i)entries[i]=0;
        BYTE *e=entries+96;
        for(UINT i=0;i<16;++i)((float *)e)[i]=(float)i;
        *(LitVertex **)(e+0x48)=wv;*(UINT *)(e+0x4c)=8;*(ShadowList **)(e+0x50)=wl;*(int *)(image+0x53f19c)=2;
        if(moved==1)((LONG *)(sk[0]+0x14))[1]=-500;
        if(moved==2){((LONG *)(sk[0]+0x14))[1]=0;*(IDirect3DDevice **)(image+0xc8d10)=0;}
        if(moved==3){if(lm_valid || rt_baked_valid)ExitProcess(421);rt_baked_valid=TRUE;*(IDirect3DDevice **)(image+0xc8d10)=&device;} /* a lost device: baked anew */
        rt_light_ship_entry(wall,1);
        if(moved){if(*(int *)(image+0x53f19c)!=2)ExitProcess(408);continue;}
        BYTE *x=entries+192;const LitVertex *v=*(LitVertex **)(x+0x48);const ShadowList *l=*(ShadowList **)(x+0x50);
        if(*(int *)(image+0x53f19c)!=3 || *(UINT *)(x+0x54) || *(UINT *)(x+0x4c)!=4 || !equal(x,e,64) || l[0].count!=2 || l[1].count)ExitProcess(409);
        for(UINT k=0;k<4;++k){
            const LitVertex *own=wv+w->v[k];
            if(v[k].reserved!=SCENE_LIGHT_TAG || v[k].color!=0xffffffffu || v[k].x!=own->x || v[k].y!=own->y || v[k].z!=own->z)ExitProcess(410);
            float tx=v[k].u*LM_WIDE-0.5f-w->x,ty=v[k].v*light_surface.h-0.5f-w->y;
            if(rt_fabs(tx-(k&1?w->w-1:0))>0.01f || rt_fabs(ty-(k&2?w->h-1:0))>0.01f)ExitProcess(411);
        }
    }
    /* Easing weighs the four turns of the rays alike. */
    {
        static LmFace f;rt_zero(&f,sizeof(f));f.w=9;f.h=7;f.at=0;
        lm_work=(float *)rt_valloc(9*7*8*sizeof(float));
        for(UINT y=0;y<7;++y)for(UINT x=0;x<9;++x)lm_work[(y*9+x)*8+4]=(x&1u)+2.0f*(y&1u)==3.0f?4.0f:0.0f;
        lm_ease(&f,lm_work,8,4,5,1,1);
        for(UINT y=1;y<6;++y)for(UINT x=1;x<8;++x)if(rt_fabs(lm_work[(y*9+x)*8+4]-1.0f)>1e-5f)ExitProcess(412);
        VirtualFree(lm_work,0,MEM_RELEASE);lm_work=0;
    }
    /* Its triangles: its own page, the picture times twice it, and all as it was after. */
    {
        static LitVertex tags[3];static BYTE in[64],out[512];UINT n=0,at=0,own=0,back=0,drawn=0;DWORD state[32]={0};
        for(UINT i=0;i<3;++i)tags[i].reserved=SCENE_LIGHT_TAG;
        n+=scene_test_state(in+n,1,42);n+=scene_test_triangle(in+n,0,1,2);
        for(UINT there=0;there<2;++there){
            lm_handle=there?77u:0u;drawn=own=back=0;
            UINT got=rewrite_effect_material(in,n,out,sizeof(out),0,0,(const BYTE *)tags,3,FALSE);
            if(!got)ExitProcess(413);
            for(at=0;at<got;){
                UINT op=out[at],size=out[at+1],c=*(WORD *)(out+at+2);
                if(op==8)for(UINT i=0;i<c;++i){UINT s=*(DWORD *)(out+at+4+i*8),value=*(DWORD *)(out+at+8+i*8);if(s<32)state[s]=value;if(s==1 && value==77)own=1;if(s==1 && value==42 && own)back=1;}
                if(op==3){++drawn;if(state[1]!=77 || state[27]!=1 || state[19]!=9 || state[20]!=3 || state[14])ExitProcess(414);}
                at+=4+size*c;
            }
            if(there?(drawn!=1 || !back || state[27]!=0 || state[19]!=2 || state[20]!=2 || state[14]!=1 || state[18]!=1):drawn!=0)ExitProcess(415);
        }
        lm_handle=0;
    }
    /* A flash or a fade is on the picture under it already. */
    {
        LitVertex two[2]={{0},{0}};int keep=*(int *)(image+0x8bba8);
        two[0].color=two[1].color=0xff404040u;two[1].reserved=SCENE_LIGHT_TAG;
        *(int *)(image+0x8bba8)=-40;flash_vertices((BYTE *)two,2);*(int *)(image+0x8bba8)=keep;
        if(two[1].color!=0xff404040u || two[0].color==0xff404040u)ExitProcess(416);
    }
    copy((BYTE *)scene_profiles,(const BYTE *)&kept,sizeof(kept));
    *(BYTE ***)(image+0x6650fc)=old_objects;*(BYTE **)(image+0x65f794)=old_track;render_entries=old_queue;
    *(IDirectDraw **)(image+0xc8b50)=old_dd;*(IDirect3DDevice **)(image+0xc8d10)=old_device;
    distance_active=old_distance;refresh_race=old_race;installed=old_installed;scene_level_loading=old_loading;
    *(int *)(image+0x53f19c)=old_count;*(WORD *)(image+0xc8620)=old_sets;*(DWORD *)(image+0x8c98c)=old_view;*(DWORD *)(image+0x8c9d4)=old_menu;
    rt_forget_level();scene_track_faces_ptr=0;
}
