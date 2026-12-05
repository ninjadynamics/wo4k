/* The original camera-centred sky mesh is much smaller than the full circuit.
 * It must not become a depth-writing wall around the newly complete scene. */
static LitVertex backdrop_vertices[2048];
static UINT backdrop_count;
static const ShadowList *backdrop_lists;
static BOOL lb_backdrop_lit(void);
static float lb_backdrop_light(float x,float y,float z);
/* Lightning lights the track and what stands round it, vertex by vertex, but a night
 * sky's picture is black, and above the sky's ring of faces there is only the screen's
 * clear colour. So the sky itself flashes: a sheet of light over all of it, behind the
 * world, as bright as the game's flash is and gone with it. */
static LitVertex backdrop_flash[4];
static ShadowTriangle backdrop_flash_faces[2]={{2,1,0,0},{3,1,2,0}};
static ShadowList backdrop_flash_lists[32];
static BOOL backdrop_storm(void) { /* where the game's own code makes lightning (2b31c) */
    const BYTE *config=*(const BYTE *const *)(game+0x517958);
    return config && (config[1]==2 || config[1]==7 || game[0x89c90]);
}
static void queue_backdrop_flash(void) {
    int flash=*(int *)(game+0x8bba8),at=*(int *)(game+0x53f19c);
    if(flash<=0 || at<0 || at+1>4096 || !backdrop_storm())return;
    if(flash>255)flash=255;
    /* Past 180 the game clears the screen to the flash itself. */
    float k=(float)flash*(1.0f/255.0f),tint[3]={0.34f,0.38f,0.47f};
    DWORD colour=0xff000000u;
    for(UINT q=0;q<3;++q)colour|=(DWORD)((flash>180?k:k*tint[q])*255.0f+0.5f)<<(16-q*8);
    static const float corner[4][2]={{-6,-6},{6,-6},{-6,6},{6,6}};
    for(UINT i=0;i<4;++i) {
        LitVertex v={0};
        v.x=corner[i][0];v.y=corner[i][1];v.z=2.0f;v.reserved=SHIP_HALO_TAG;v.color=colour;
        backdrop_flash[i]=v;
    }
    backdrop_flash_lists[0].count=2;backdrop_flash_lists[0].triangles=backdrop_flash_faces;
    BYTE *entry=render_entries+at*96;
    for(UINT i=0;i<96;++i)entry[i]=0;
    float *m=(float *)entry;m[0]=m[5]=m[10]=m[15]=1;
    *(LitVertex **)(entry+0x48)=backdrop_flash;*(UINT *)(entry+0x4c)=4;
    *(ShadowList **)(entry+0x50)=backdrop_flash_lists;*(UINT *)(entry+0x54)=1;
    *(int *)(game+0x53f19c)=at+1;
}
/* The sky's walls meet where its picture ends, the picture mirrored from one wall to the next: there a
 * corner's texture coordinate is on the picture's very edge, and the filtering took half of what lies
 * beyond it on the page (a dark line down the sky where two walls meet). Those corners are moved half a
 * texel in, so that both walls end on the same column of the picture. */
static void backdrop_inset(UINT count,const ShadowList *lists) {
    static BYTE moved[2048];
    const float half=0.5f/256.0f,near_by=0.01f/256.0f;
    if(!lists || count>2048)return;
    for(UINT i=0;i<count;++i)moved[i]=0;
    UINT sets=*(const WORD *)(game+0xc8620)+1u; /* (the lists are as many as the level's pages, and one) */
    for(UINT s=0;s<sets && s<32;++s) { /* each page's picture its own */
        const ShadowList *l=lists+s;
        if(!l->triangles || !l->count || l->count>4096)continue;
        float lo[2]={1e9f,1e9f},hi[2]={-1e9f,-1e9f};
        for(UINT t=0;t<l->count;++t)for(UINT c=0;c<3;++c) {
            UINT i=c==0?l->triangles[t].a:c==1?l->triangles[t].b:l->triangles[t].c;
            if(i>=count)return;
            const float uv[2]={backdrop_vertices[i].u,backdrop_vertices[i].v};
            for(UINT k=0;k<2;++k){if(uv[k]<lo[k])lo[k]=uv[k];if(uv[k]>hi[k])hi[k]=uv[k];}
        }
        if(hi[0]-lo[0]<4.0f*half || hi[1]-lo[1]<4.0f*half)continue; /* (not a picture) */
        for(UINT t=0;t<l->count;++t)for(UINT c=0;c<3;++c) {
            UINT i=c==0?l->triangles[t].a:c==1?l->triangles[t].b:l->triangles[t].c;
            if(moved[i])continue;
            moved[i]=1;
            float *uv[2]={&backdrop_vertices[i].u,&backdrop_vertices[i].v};
            for(UINT k=0;k<2;++k) {
                if(*uv[k]<=lo[k]+near_by)*uv[k]=lo[k]+half;
                else if(*uv[k]>=hi[k]-near_by)*uv[k]=hi[k]-half;
            }
        }
    }
}
static void backdrop_take(const BYTE *vertices,UINT count,const ShadowList *lists) {
    copy((BYTE *)backdrop_vertices,vertices,count*32);
    backdrop_inset(count,lists);
    BOOL lit=lb_backdrop_lit();
    for(UINT i=0;i<count;++i) {
        LitVertex *v=backdrop_vertices+i;
        v->reserved=SKY_VERTEX_TAG;
        if(!lit)continue;
        float k=lb_backdrop_light(v->x,v->y,v->z);DWORD colour=v->color&0xff000000u;
        for(UINT shift=0;shift<24;shift+=8) {
            UINT to=(UINT)((float)(v->color>>shift&255)*k+0.5f);
            colour|=(to>255?255:to)<<shift;
        }
        v->color=colour;
    }
}
static void capture_backdrop(int before) {
    int after=*(int *)(game+0x53f19c);
    if(!distance_active || !exhaust_active || before<0 || after!=before+1)return;
    BYTE *entry=render_entries+before*96;
    UINT count=*(UINT *)(entry+0x4c);
    if(!count || count>2048 || *(UINT *)(entry+0x40))return;
    backdrop_take(*(const BYTE **)(entry+0x48),count,*(const ShadowList *const *)(entry+0x50));
    *(void **)(entry+0x48)=backdrop_vertices;backdrop_count=count;
    backdrop_lists=*(const ShadowList *const *)(entry+0x50);
}
/* The sky as the race's first frame will draw it, from the level as loaded: the second of the game's two
 * skies (0x517de0, the one drawn on every track), its own points and faces (what the game queues are the
 * same), so the level can be lit before a race frame is drawn. */
static BOOL backdrop_from_level(void) {
    BYTE *sky=*(BYTE **)(game+0x517de0+4);
    if(!sky)sky=*(BYTE **)(game+0x517de0);
    if(!distance_active || !exhaust_active || !sky)return FALSE;
    UINT count=(UINT)*(const SHORT *)(sky+0x10);
    const BYTE *vertices=*(const BYTE *const *)(sky+0x2c);
    const ShadowList *lists=*(const ShadowList *const *)(sky+0x1c);
    if(!count || count>2048 || !vertices || !lists)return FALSE;
    backdrop_take(vertices,count,lists);
    backdrop_count=count;backdrop_lists=lists;
    return TRUE;
}
