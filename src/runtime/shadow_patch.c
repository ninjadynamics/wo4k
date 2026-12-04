/* Shadow material correction. Original DrawShadow still projects its quad and
 * runs all original side effects. Only the submitted vertices/material change.
 * No texture asset is modified. Small concentric copies feather its silhouette.
 */
#define SHADOW_LAYERS 12
#define SHADOW_MAX_VERTICES 60
typedef struct LitVertex {float x,y,z;DWORD reserved,color,specular;float u,v;} LitVertex;
typedef struct ShadowTriangle {WORD a,b,c,flags;} ShadowTriangle;
typedef struct ShadowList {UINT count;ShadowTriangle *triangles;} ShadowList;
typedef void (__cdecl *ShadowFn)(void *,void *);
typedef void (__cdecl *FinishFn)(void);
static ShadowFn old_draw_shadow;
static FinishFn old_finish_transform;
static BOOL shadows_active;
static int shadow_depth;
static UINT shadow_alpha=20;
static float shadow_expansion=0.12f;
static LitVertex shadow_vertices[SHADOW_MAX_VERTICES*SHADOW_LAYERS];
static ShadowTriangle shadow_triangles[23][30*SHADOW_LAYERS];
static ShadowList shadow_lists[23];
static DWORD shadow_draws;
static volatile LONG shadow_material_batches;
static BYTE shadow_render_ships[15*240];
static float refresh_alpha;
static float ship_current[15][3];

/* Under a sun a ship's shadow is where the sun throws it, darker and with a sharper edge; where
 * the sun does not come it is what the hull keeps from the sky, straight below, as it always was.
 * The game's quads lie on the track, under the hull: from there its height is known. */
static float lb_sun_spark(void);
static float ship_sun[15];
static BOOL ship_sun_dir(float *toward,float *share);
static float ship_sun_seen(int ship);
typedef struct SunShadow {float seen;} SunShadow;
static SunShadow sun_shadow_of(int ship) { /* in the sun a ship's shadow is darker, and its edge sharper; where it is stays */
    SunShadow s={0};
    float d[3],share;
    if(ship<0 || !refresh_race || !ship_sun_dir(d,&share))return s;
    s.seen=ship_sun_seen(ship)*share;
    if(s.seen<=0.004f)s.seen=0;
    return s;
}
/* The game lays a ship's shadow on the plane of the piece of road it is on, with the ship as the
 * physics has it, thirty times a second, in whole units: it jumped forward at each tick, and from
 * plane to plane. It is laid here as the hull is drawn, between the planes of the pieces it was on
 * at the last two ticks as far as it is between those ticks. Where it is, is all the game's. */
static float refresh_frame_delta; /* refresh_patch.c */
static float ship_ease(float time) { float k=refresh_frame_delta/time; return k<=0?0:k/(1.0f+k); } /* the same at any rate */
static int shadow_quad_ship[15];
static UINT shadow_quads;
static const BYTE *ship_section_previous[15],*ship_section_current[15];
static BOOL refresh_ship_pose(int ship,float *position,float *nose,float *wing);
static void refresh_ship_delta(int ship,float *delta);
static BOOL shadow_plane(const BYTE *section,float *at,float *n) { /* its first face of road, as DrawShadow takes it */
    const BYTE *track=*(const BYTE *const *)(game+0x65f794);
    if(!section || !track || !*(const BYTE *const *)(track+0xc) || !*(const BYTE *const *)(track+0x10))return FALSE;
    const BYTE *face=*(const BYTE *const *)(track+0x10)+(UINT)(*(const SHORT *)(section+0x8e))*20u;
    for(UINT k=0;k<64 && !(face[0xf]&1);++k)face+=20;
    if(!(face[0xf]&1))return FALSE;
    const LONG *point=(const LONG *)(*(const BYTE *const *)(track+0xc)+(UINT)(*(const SHORT *)face)*16u);
    float l=0;
    for(UINT q=0;q<3;++q){at[q]=(float)point[q];n[q]=(float)*(const SHORT *)(face+8+q*2);l+=n[q]*n[q];}
    if(l<1.0f)return FALSE;
    l=1.0f/light_sqrt(l);for(UINT q=0;q<3;++q)n[q]*=l; /* (as the game's sums do) */
    return TRUE;
}
static void shadow_on_plane(const float *corner,const float *at,const float *n,float *to) {
    float d=(corner[0]-at[0])*n[0]+(corner[1]-at[1])*n[1]+(corner[2]-at[2])*n[2];
    for(UINT q=0;q<3;++q)to[q]=corner[q]-n[q]*d;
}
/* Where the road is over the plane (a bank, a hump) it hid the shadow: there it lies on the road.
 * Nine points to a quad; how far each is lifted, along the plane's normal (light_bake.c). */
static float ship_shadow_rise(const float *at,const float *up);
#define SHADOW_POINTS 9u
static LitVertex shadow_laid[15u*SHADOW_POINTS*SHADOW_LAYERS];
static ShadowTriangle shadow_laid_triangles[15u*8u*SHADOW_LAYERS];
static float shadow_grid[15][SHADOW_POINTS][3]; /* as the game has its axes, before the eye */
static float shadow_up[15][3];
/* The four corners of a ship's, as the game makes them, where they are now. */
static BOOL shadow_corners(int ship,const LONG *eye,LitVertex *quad,float (*grid)[3],float *up) {
    float unused[3],nose[3],wing[3],delta[3],at[2][3],n[2][3];
    if(ship<0 || ship>=15 || !refresh_ship_pose(ship,unused,nose,wing))return FALSE;
    if(!shadow_plane(ship_section_previous[ship],at[0],n[0]) || !shadow_plane(ship_section_current[ship],at[1],n[1]))return FALSE;
    refresh_ship_delta(ship,delta);
    static const float along[4][2]={{1,-1},{1,1},{-1,-1},{-1,1}}; /* nose and wing: the game's order */
    float lie=0;
    for(UINT i=0;i<3;++i){up[i]=n[0][i]+(n[1][i]-n[0][i])*refresh_alpha;lie+=up[i]*(ship_current[ship][i]+delta[i]-at[1][i]);}
    if(lie<0)for(UINT i=0;i<3;++i)up[i]=-up[i]; /* toward the ship */
    for(UINT k=0;k<4;++k) {
        float c[3],p[3],q[3];
        for(UINT i=0;i<3;++i)c[i]=ship_current[ship][i]+delta[i]+along[k][0]*nose[i]*0.125f+along[k][1]*wing[i]*0.0625f;
        shadow_on_plane(c,at[0],n[0],p);shadow_on_plane(c,at[1],n[1],q);
        for(UINT i=0;i<3;++i)p[i]+=(q[i]-p[i])*refresh_alpha;
        for(UINT i=0;i<3;++i)grid[k==0?0:(k==1?2:(k==2?6:8))][i]=p[i];
        quad[k].x=(p[0]+(float)eye[0])*(1.0f/4096.0f);
        quad[k].y=(p[1]+(float)eye[1])*(1.0f/4096.0f)-0.005f; /* (the game's, over the road) */
        quad[k].z=(p[2]+(float)eye[2])*(1.0f/4096.0f);
    }
    for(UINT i=0;i<3;++i) {
        grid[1][i]=0.5f*(grid[0][i]+grid[2][i]);grid[7][i]=0.5f*(grid[6][i]+grid[8][i]);
        grid[3][i]=0.5f*(grid[0][i]+grid[6][i]);grid[5][i]=0.5f*(grid[2][i]+grid[8][i]);grid[4][i]=0.5f*(grid[3][i]+grid[5][i]);
    }
    return TRUE;
}
/* Its quads, of nine points each, in twelve layers; FALSE: as the game has them. */
static BOOL shadow_on_road(void **vertices,int *count,void **triangles,const LitVertex *input,const BOOL *grid,const LONG *eye,const SunShadow *sun) {
    const ShadowList *lists=*triangles;
    UINT quads=(UINT)*count/4u,laid=0,made=0,points=quads*SHADOW_POINTS;
    for(UINT layer=0;layer<SHADOW_LAYERS;++layer)for(UINT q=0;q<quads;++q) {
        const LitVertex *in=input+q*4;
        float p[SHADOW_POINTS][3],c[3]={0,0,0},scale=1+shadow_expansion*(1.0f-0.15f*sun[q].seen)*layer/(SHADOW_LAYERS-1);
        UINT alpha=shadow_alpha+(UINT)(0.35f*(float)shadow_alpha*sun[q].seen+((float)(layer*5u%SHADOW_LAYERS)+0.5f)/SHADOW_LAYERS);
        for(UINT i=0;i<SHADOW_POINTS;++i) {
            float s=(float)(i%3)*0.5f,t=(float)(i/3)*0.5f;
            if(grid[q]) {
                p[i][0]=(shadow_grid[q][i][0]+(float)eye[0])*(1.0f/4096.0f);
                p[i][1]=(shadow_grid[q][i][1]+(float)eye[1])*(1.0f/4096.0f)-0.005f;
                p[i][2]=(shadow_grid[q][i][2]+(float)eye[2])*(1.0f/4096.0f);
            } else {
                p[i][0]=(in[0].x*(1-s)+in[1].x*s)*(1-t)+(in[2].x*(1-s)+in[3].x*s)*t;
                p[i][1]=(in[0].y*(1-s)+in[1].y*s)*(1-t)+(in[2].y*(1-s)+in[3].y*s)*t;
                p[i][2]=(in[0].z*(1-s)+in[1].z*s)*(1-t)+(in[2].z*(1-s)+in[3].z*s)*t;
            }
            for(UINT a=0;a<3;++a)c[a]+=p[i][a]*(1.0f/SHADOW_POINTS);
        }
        for(UINT i=0;i<SHADOW_POINTS;++i) {
            LitVertex *v=shadow_laid+laid++;
            float s=(float)(i%3)*0.5f,t=(float)(i/3)*0.5f;
            *v=in[0];
            v->x=c[0]+(p[i][0]-c[0])*scale;v->y=c[1]+(p[i][1]-c[1])*scale;v->z=c[2]+(p[i][2]-c[2])*scale;
            v->u=(in[0].u*(1-s)+in[1].u*s)*(1-t)+(in[2].u*(1-s)+in[3].u*s)*t;
            v->v=(in[0].v*(1-s)+in[1].v*s)*(1-t)+(in[2].v*(1-s)+in[3].v*s)*t;
            v->color=(v->color&0xffffff)|((alpha>255u?255u:alpha)<<24);
        }
    }
    for(UINT material=0;material<23;++material) {
        UINT done=0;
        shadow_lists[material].triangles=shadow_laid_triangles+made;
        for(UINT n=0;n<lists[material].count;++n) {
            const ShadowTriangle *t=lists[material].triangles+n;
            UINT q=t->a/4u;
            if(q>=quads || t->b/4u!=q || t->c/4u!=q)return FALSE;
            if(done&1u<<q)continue;
            done|=1u<<q;
            for(UINT layer=0;layer<SHADOW_LAYERS;++layer)for(UINT cell=0;cell<4;++cell) {
                WORD o=(WORD)(layer*points+q*SHADOW_POINTS+(cell>>1)*3u+(cell&1u));
                shadow_laid_triangles[made++]=(ShadowTriangle){o,(WORD)(o+1u),(WORD)(o+4u),t->flags};
                shadow_laid_triangles[made++]=(ShadowTriangle){o,(WORD)(o+4u),(WORD)(o+3u),t->flags};
            }
        }
        shadow_lists[material].count=(UINT)(shadow_laid_triangles+made-shadow_lists[material].triangles);
    }
    *vertices=shadow_laid;*triangles=shadow_lists;*count=(int)laid;
    ++shadow_draws;return TRUE;
}
static BOOL soften_shadow(void **vertices,int *count,void **triangles) {
    if(!shadows_active || !shadow_depth || *count<=0 || *count>60 || (*count%4))return FALSE;
    LitVertex *input=*vertices;ShadowList *lists=*triangles;
    if(!input || !lists)return FALSE;
    static LitVertex laid[SHADOW_MAX_VERTICES];
    const BYTE *const *lens=*(const BYTE *const *const *)(game+0x665110),*eye=lens?*lens:0;
    BOOL ours=eye && refresh_race && (UINT)*count==shadow_quads*4u,grid[15]={0},rises=FALSE;
    if(ours) {
        copy((BYTE *)laid,(const BYTE *)input,(UINT)*count*sizeof(LitVertex));
        for(UINT q=0;q<shadow_quads;++q)if(shadow_corners(shadow_quad_ship[q],(const LONG *)(eye+0x14),laid+q*4,shadow_grid[q],shadow_up[q])) { /* (one that cannot be is the game's) */
            for(UINT i=0;i<SHADOW_POINTS;++i) {
                float rise=ship_shadow_rise(shadow_grid[q][i],shadow_up[q]);
                for(UINT a=0;a<3;++a)shadow_grid[q][i][a]+=shadow_up[q][a]*rise;
                rises|=rise>0;
            }
            grid[q]=TRUE;
        }
        input=laid;
    }
    for(UINT material=0;material<23;++material) {
        shadow_lists[material].count=lists[material].count*SHADOW_LAYERS;
        shadow_lists[material].triangles=shadow_triangles[material];
        for(UINT layer=0;layer<SHADOW_LAYERS;++layer)
            for(UINT n=0;n<lists[material].count;++n) {
                ShadowTriangle triangle=lists[material].triangles[n];
                if(triangle.a>=*count || triangle.b>=*count || triangle.c>=*count)return FALSE;
                triangle.a+=(WORD)(layer*(*count));triangle.b+=(WORD)(layer*(*count));triangle.c+=(WORD)(layer*(*count));
                shadow_triangles[material][layer*lists[material].count+n]=triangle;
            }
    }
    SunShadow sun[SHADOW_MAX_VERTICES/4];
    for(int quad=0;quad<*count;quad+=4)sun[quad/4]=sun_shadow_of((UINT)quad/4u<shadow_quads && (UINT)*count==shadow_quads*4u?shadow_quad_ship[quad/4]:-1);
    if(ours && rises && shadow_on_road(vertices,count,triangles,input,grid,(const LONG *)(eye+0x14),sun))return TRUE;
    for(UINT layer=0;layer<SHADOW_LAYERS;++layer) {
        for(int quad=0;quad<*count;quad+=4) {
            const SunShadow *s=sun+quad/4;
            float x=0,y=0,z=0,scale=1+shadow_expansion*(1.0f-0.15f*s->seen)*layer/(SHADOW_LAYERS-1);
            UINT alpha=shadow_alpha+(UINT)(0.35f*(float)shadow_alpha*s->seen+((float)(layer*5u%SHADOW_LAYERS)+0.5f)/SHADOW_LAYERS); /* (what is less than one step, in some of them) */
            for(UINT c=0;c<4;++c) {x+=input[quad+c].x;y+=input[quad+c].y;z+=input[quad+c].z;}
            x*=0.25f;y*=0.25f;z*=0.25f;
            for(UINT c=0;c<4;++c) {
                LitVertex v=input[quad+c];
                v.x=x+(v.x-x)*scale;v.y=y+(v.y-y)*scale;v.z=z+(v.z-z)*scale;
                v.color=(v.color&0xffffff)|(alpha<<24);
                shadow_vertices[layer*(*count)+quad+c]=v;
            }
        }
    }
    *vertices=shadow_vertices;*triangles=shadow_lists;*count*=SHADOW_LAYERS;
    ++shadow_draws;return TRUE;
}
static void __cdecl draw_shadow(void *shapes,void *ships) {
    void *render_ships=ships;
    if(refresh_active && refresh_race && ships) {
        /* DrawShadow projects the current physics pose onto the track. The
         * mesh uses the previous/current render phase instead; using different
         * poses makes its shadow jump forward at each simulation tick. Project
         * a private render copy so the original track-plane math still runs,
         * with no mutation of ship physics, collision pointers or flags. */
        copy(shadow_render_ships,ships,sizeof(shadow_render_ships));
        for(UINT ship=0;ship<15;++ship) {
            float delta[3];refresh_ship_delta(ship,delta);
            LONG *position=(LONG *)(shadow_render_ships+ship*240+0x40);
            for(UINT axis=0;axis<3;++axis)position[axis]+=(LONG)delta[axis];
        }
        render_ships=shadow_render_ships;
    }
    /* Whose shadows the game draws, as it tells, and in that order. */
    shadow_quads=0;
    if(refresh_active && refresh_race && ships)for(UINT ship=0;ship<15;++ship) {
        const BYTE *s=(const BYTE *)ships+ship*240,*now=*(const BYTE *const *)(s+4),*next=*(const BYTE *const *)(s+8);
        DWORD flags=*(const DWORD *)(s+12);
        if(!now || !next || (*(const DWORD *)(game+0x65c364)==1 && *(const SHORT *)(game+0x664820)==(SHORT)ship))continue;
        if((flags&0x400) || !(flags&0x200) || (game[0x8e670+ship*2]&0x10) || ((next[0x96]&1) && !(now[0x96]&1)) || (*(const WORD *)(s+0xac)&0x8080))continue;
        shadow_quad_ship[shadow_quads++]=(int)ship;
    }
    ++shadow_depth;old_draw_shadow(shapes,render_ships);--shadow_depth;
}

/* Rewrite only STATERENDER commands around shadow triangles. Keep depth tests,
 * disable depth writes, combine texture alpha with per-layer vertex alpha and
 * use ordinary source-alpha blending. Restore original material state outside
 * these triangles and at buffer exit, including before the exhaust/HUD pass.
 */
static const UINT shadow_states[6]={27,19,20,21,14,7};
static const UINT shadow_values[6]={1,5,6,4,0,1};
static BOOL emit_material(BYTE *output,UINT *length,UINT capacity,UINT *effective,const UINT *wanted) {
    UINT changed=0;
    for(UINT i=0;i<6;++i)if(effective[i]!=wanted[i])++changed;
    if(!changed)return TRUE;
    if(*length+4+changed*8>capacity)return FALSE;
    BYTE *p=output+*length;p[0]=8;p[1]=8;*(WORD *)(p+2)=(WORD)changed;p+=4;
    for(UINT i=0;i<6;++i)if(effective[i]!=wanted[i]) {
        *(UINT *)p=shadow_states[i];*(UINT *)(p+4)=wanted[i];p+=8;effective[i]=wanted[i];
    }
    *length+=4+changed*8;return TRUE;
}
static BYTE tag_kind(DWORD tag) {
    switch(tag) {
    case TRAIL_VERTEX_TAG:return KIND_TRAIL;
    case SKY_VERTEX_TAG:return KIND_SKY;
    case SPRITE_VERTEX_TAG:return KIND_SPRITE;
    case PS1_ADD_VERTEX_TAG:case SCENE_PAST_TAG:case SCENE_RED_TAG:return 7;
    case SCENE_REDMAP_TAG:return KIND_REDMAP;
    case PS1_SUB_VERTEX_TAG:return 8;
    case SHIP_MIRROR_TAG:return 9;
    case SHIP_GLEAM_TAG:return 10;
    case SHIP_METAL_TAG:return 11;
    case TRACK_GLEAM_TAG:return 12;
    case SHIP_GLASS_TAG:return 13;
    case SHIP_HALO_TAG:return 14;
    case ICON_METAL_TAG:return 15;
    case ICON_GLEAM_TAG:return 16;
    case ICON_SHINE_TAG:return 17;
    case SCENE_LIGHT_TAG:return KIND_LIGHT;
    case TRACK_MIRROR_TAG:return KIND_MIRROR;
    case TRACK_MIRROR2_TAG:return KIND_MIRROR2;
    case TRACK_CLOUD_TAG:return KIND_CLOUD;
    case TRACK_GLOSS_TAG:return KIND_GLOSS;
    case TRACK_DAMP_TAG:return KIND_DAMP;
    case PUDDLE_TAG:return KIND_PUDDLE;
    case PUDDLE_FRAME_TAG:return KIND_PUDDLE_FRAME;
    case TRACK_RAIL_TAG:return KIND_RAIL;
    case RING_TAG:return KIND_RING;
    case RING_LIT_TAG:return KIND_RING_LIT;
    case SCENE_MIRROR_TAG:return KIND_SHEEN;
    case SCENE_GRAIN_TAG:return KIND_GRAIN;
    case SCENE_COAT_TAG:return KIND_COAT;
    case SCENE_LAMP_TAG:return KIND_LAMP;
    case SHIP_BUMP_TAG:return KIND_BUMP;
    case SHIP_DENT_TAG:return KIND_DENT;
    case RT_OVER_SHADE_TAG:return KIND_OVER;
    case RT_OVER_SUN_TAG:return KIND_OVER_SUN;
    case RT_OVER_MID_TAG:return KIND_OVER_MID;
    case RT_BAKED_SHADE_TAG:return KIND_SHADE;
    case RT_BAKED_SUN_TAG:return KIND_SUN;
    case RT_BAKED_MID_TAG:return KIND_MID;
    }
    return tag?KIND_OTHER:KIND_NONE;
}
static void vertex_kinds_begin(const BYTE *vertices,UINT count) {
    DWORD last=0;UINT kind=0,mask=0;
    vertex_kind_of=0;
    if(count>65536)return;
    for(UINT i=0;i<count;++i) {
        DWORD tag=*(const DWORD *)(vertices+i*32+12);
        if(tag!=last){last=tag;kind=(tag>>16)==0x574fu?tag_kind(tag):(tag?KIND_OTHER:KIND_NONE);mask|=KIND_BIT(kind);}
        vertex_kind[i]=(BYTE)kind;
    }
    if(count && !*(const DWORD *)(vertices+12))mask|=1;
    vertex_kind_of=vertices;vertex_kind_count=count;vertex_kind_mask=mask;
}
/* Every tag this code knows, done with. */
static void vertex_kinds_clear(BYTE *vertices) {
    for(UINT i=0;i<vertex_kind_count;++i)
        if(vertex_kind[i] && vertex_kind[i]!=KIND_OTHER)*(DWORD *)(vertices+i*32+12)=0;
    vertex_kind_of=0;
}
static UINT effect_triangle_kind(const BYTE *triangle,const BYTE *vertices,UINT count,BOOL screen) {
    if(!vertices)return 0;
    UINT first=((const WORD *)triangle)[0];
    if(first>=count)return 0;
    if(!screen && vertices==vertex_kind_of) {
        UINT kind=vertex_kind[first],b=((const WORD *)triangle)[1],c=((const WORD *)triangle)[2];
        if(kind>=KIND_OVER && kind<=KIND_OVER_MID && b<count && c<count) /* of any of its tones */
            return vertex_kind[b]>=KIND_OVER && vertex_kind[b]<=KIND_OVER_MID && vertex_kind[c]>=KIND_OVER && vertex_kind[c]<=KIND_OVER_MID?KIND_OVER:0;
        if(!kind || kind>KIND_LAST_EFFECT || b>=count || c>=count || vertex_kind[b]!=kind || vertex_kind[c]!=kind)return 0;
        return kind;
    }
    DWORD wanted=screen?FLARE_VERTEX_TAG:*(const DWORD *)(vertices+first*32+12);
    UINT kind=screen?3:tag_kind(wanted);
    if(kind>=KIND_OVER && kind<=KIND_OVER_MID) {
        for(UINT corner=1;corner<3;++corner) {
            UINT index=((const WORD *)triangle)[corner],other=index<count?tag_kind(*(const DWORD *)(vertices+index*32+12)):0;
            if(other<KIND_OVER || other>KIND_OVER_MID)return 0;
        }
        return KIND_OVER;
    }
    if(!kind || kind>KIND_LAST_EFFECT)return 0;
    for(UINT corner=0;corner<3;++corner) {
        UINT index=((const WORD *)triangle)[corner];
        if(index>=count || *(const DWORD *)(vertices+index*32+(screen?24:12))!=wanted)return 0;
    }
    return kind;
}
static void clear_effect_tags(BYTE *vertices,UINT count,BOOL screen) {
    for(UINT i=0;i<count;++i) {
        DWORD *tag=(DWORD *)(vertices+i*32+(screen?24:12));
        if(!*tag)continue;
        if(screen){if(*tag==FLARE_VERTEX_TAG)*tag=0;continue;}
        UINT kind=tag_kind(*tag);
        if(kind && kind<KIND_SHADE)*tag=0;
    }
}
static const UINT trail_values[6]={1,5,2,4,0,1};
static const UINT flare_values[6]={1,2,2,2,0,1};
static const UINT backdrop_values[6]={0,2,2,2,0,0};
static const UINT ps1_add_values[6]={1,2,2,2,0,1};
/* The layers of a metal ship (ship_metal.c): the hull, plainly opaque, and
 * screen + screen * sky. */
static const UINT ship_hull_values[6]={0,2,2,2,1,1};
static const UINT ship_mirror_values[6]={1,9,2,2,0,1};
/* Light: screen, the source over what the source leaves of the screen. It
 * brightens what it falls on and never flattens it. */
static const UINT light_screen_values[6]={1,2,4,2,0,1};
/* Scenery's light (scene_lightmap.c): the screen, times twice it. */
static const UINT scene_light_values[6]={1,9,3,2,0,1};
/* The road's shine (track_reflect.c) is put together where it will be seen: what it
 * mirrors, the one picture and then the other; that, less where the clouds and its
 * material have none; and its own picture over it, as light over light. */
static const UINT mirror_values[6]={0,2,1,2,1,1};
static const UINT mirror2_values[6]={1,2,2,2,0,1};
static const UINT mirror_cloud_values[6]={1,1,6,4,0,1}; /* less, by its picture's alpha */
static const UINT mirror_gloss_values[6]={1,1,4,2,0,1}; /* less, by its picture */
/* Standing water: what it throws back, and as much less of what is under it as its points say. */
static const UINT puddle_values[6]={1,2,6,4,0,1};
static const UINT puddle_frame_values[6]={1,2,6,2,0,1}; /* the mirror image has no alpha of its own (as a screen has none): its points' */
static const UINT over_values[6]={1,2,4,2,1,1};
/* Their pages have mipmaps; afterwards the world's own filter. */
static BOOL ship_filter(BYTE *out,UINT *written,UINT capacity,UINT filter,BOOL hull,BOOL sheen){
    UINT states=hull?2:1;
    if(*written>capacity || capacity-*written<4+states*8)return FALSE;
    BYTE *p=out+*written;p[0]=8;p[1]=8;*(WORD *)(p+2)=(WORD)states;
    *(DWORD *)(p+4)=18;*(DWORD *)(p+8)=filter;
    /* SPECULARENABLE, which the game leaves off: the track's light layer and the hulls'. */
    if(hull){*(DWORD *)(p+12)=29;*(DWORD *)(p+16)=sheen;}
    *written+=4+states*8;return TRUE;
}
static const UINT ps1_invert_values[6]={1,10,1,2,0,1};
static UINT ps1_white_vertices(BYTE *buffer,UINT count,UINT capacity,WORD *indices){
    if(count>16384 || capacity>65535 || count>capacity)return 0;
    if(buffer==vertex_kind_of && !(vertex_kind_mask&1u<<8))return count; /* none */
    UINT needed=0;
    for(UINT i=0;i<count;++i)if(((LitVertex *)buffer)[i].reserved==PS1_SUB_VERTEX_TAG)++needed;
    if(needed>capacity-count)return 0;
    UINT next=count;
    for(UINT i=0;i<count;++i){
        indices[i]=0xffff;
        if(((LitVertex *)buffer)[i].reserved==PS1_SUB_VERTEX_TAG){
            LitVertex white=((LitVertex *)buffer)[i];white.reserved=0;white.color=0xffffffff;white.specular=0;
            ((LitVertex *)buffer)[next]=white;indices[i]=(WORD)next++;
        }
    }
    return next;
}
static BOOL ps1_texture_state(BYTE *out,UINT *written,UINT capacity,DWORD handle){
    if(*written>capacity || capacity-*written<12)return FALSE;
    BYTE *p=out+*written;p[0]=8;p[1]=8;*(WORD *)(p+2)=1;*(DWORD *)(p+4)=1;*(DWORD *)(p+8)=handle;*written+=12;return TRUE;
}
static BOOL ps1_triangle(BYTE *out,UINT *written,UINT capacity,const BYTE *triangle,const WORD *white,UINT count){
    if(*written>capacity || capacity-*written<12)return FALSE;
    BYTE *p=out+*written;p[0]=3;p[1]=8;*(WORD *)(p+2)=1;copy(p+4,triangle,8);
    if(white)for(UINT c=0;c<3;++c){UINT index=((const WORD *)triangle)[c];if(index>=count || white[index]==0xffff)return FALSE;((WORD *)(p+4))[c]=white[index];}
    *written+=12;return TRUE;
}
static BOOL emit_world_reset(BYTE *output,UINT *written,UINT capacity) {
    if(capacity-*written<12)return FALSE;
    BYTE *p=output+*written;p[0]=8;p[1]=8;*(WORD *)(p+2)=1;
    *(UINT *)(p+4)=15;*(UINT *)(p+8)=0;
    *written+=12;return TRUE;
}
/* A rewrite that cannot complete leaves the buffer native: its effect
 * triangles then draw with the game's opaque state. Counted per second. */
static volatile LONG effect_rewrite_failures;
static UINT effect_rewrite_failed(void){InterlockedIncrement(&effect_rewrite_failures);return 0;}
/* A list of the game's is a page's triangles, one entry after another, and an entry's layers
 * are entries: road mirrored, road, light, and the next section's the same. Drawn as they come
 * that is a draw, half a dozen states and two pages for every one of them, eighteen hundred
 * draws for a hundred lists, and it took longer than everything else in a frame. The road and
 * what is solid may go by layers instead: what lies on a surface is drawn only where that is
 * the nearest there is, whether the others were drawn before it or after. Within a layer the
 * triangles keep their order; a list with anything else in it keeps it whole. */
#define LAYER_RANKS 14u
static const BYTE layer_rank[KIND_OVER+1]={ /* from 1; 0: of no known order */
    [KIND_NONE]=1,[KIND_MIRROR]=2,[KIND_MIRROR2]=3,[KIND_CLOUD]=4,[KIND_GLOSS]=5,[KIND_OVER]=6,
    [KIND_LIGHT]=7,[KIND_REDMAP]=8,[KIND_DAMP]=9,[KIND_GRAIN]=9,[KIND_COAT]=10,[KIND_SHEEN]=10,[KIND_LAMP]=11,[KIND_RAIL]=12,[KIND_DENT]=13,[KIND_BUMP]=14}; /* as they are queued: track_plan_order, and scenery after it */
/* Flames, sparks and trails, for their glow (bloom.c): as bright as they are painted. */
static BOOL glow_wanted;
static volatile LONG glow_nows; /* rt_lighting.c */
static void glow_add(const LitVertex *a,const LitVertex *b,const LitVertex *c,const float *m,float level); /* rt_lighting.c */
static void glow_triangles(const BYTE *triangles,UINT n,const BYTE *vertices,UINT count,UINT kind) {
    if(glow_nows>=256)return;
    for(UINT i=0;i<n;++i) {
        if(glow_nows>=256)return;
        const WORD *t=(const WORD *)(triangles+i*8);UINT top=0;
        if(t[0]>=count || t[1]>=count || t[2]>=count)continue;
        DWORD tag=((const LitVertex *)(vertices+t[0]*32))->reserved;
        if(tag==SCENE_PAST_TAG || tag==SCENE_REDMAP_TAG)continue;
        if(tag==SCENE_RED_TAG && lb_rbloom_now<=0)continue;
        for(UINT k=0;k<3;++k){DWORD c=((const LitVertex *)(vertices+t[k]*32))->color;for(UINT b=0;b<24;b+=8)if((c>>b&255u)>top)top=c>>b&255u;}
        if(tag==SCENE_RED_TAG) {
            if(top<=135u)continue;
            float lv=(float)(top-135u)*(1.0f/120.0f)*lb_rbloom_now*0.75f;
            glow_add((const LitVertex *)(vertices+t[0]*32),(const LitVertex *)(vertices+t[1]*32),(const LitVertex *)(vertices+t[2]*32),0,lv>1.0f?1.0f:lv);
            continue;
        }
        if(top<48u)continue;
        glow_add((const LitVertex *)(vertices+t[0]*32),(const LitVertex *)(vertices+t[1]*32),(const LitVertex *)(vertices+t[2]*32),0,(float)top*(kind==14?0.45f:0.65f)*(1.0f/255.0f));
    }
}
/* The list by layers, or 0 when it is so already, or must not be. */
static const BYTE *group_layers(const BYTE *triangles,UINT n,const BYTE *vertices,UINT count) {
    UINT at[LAYER_RANKS+1],last=0;BOOL turns=FALSE;
    if(n<2 || n>LAYER_MOST)return 0;
    for(UINT i=0;i<=LAYER_RANKS;++i)at[i]=0;
    for(UINT i=0;i<n;++i) {
        UINT kind=effect_triangle_kind(triangles+i*8,vertices,count,FALSE),rank=kind<=KIND_OVER?layer_rank[kind]:0;
        if(!rank)return 0;
        if(rank<last)turns=TRUE;
        last=rank;layer_kind[i]=(BYTE)rank;++at[rank];
    }
    if(!turns)return 0;
    for(UINT i=0,from=0;i<=LAYER_RANKS;++i){UINT of=at[i];at[i]=from;from+=of;}
    for(UINT i=0;i<n;++i) {
        DWORD *to=(DWORD *)(layer_triangles+at[layer_kind[i]]++*8);
        to[0]=((const DWORD *)(triangles+i*8))[0];to[1]=((const DWORD *)(triangles+i*8))[1];
    }
    return layer_triangles;
}
static UINT rewrite_effect_material_ps1(const BYTE *input,UINT length,BYTE *output,UINT capacity,DWORD handle15,DWORD handle16,
                                   const BYTE *vertices,UINT vertex_count,BOOL screen,const WORD *white_indices) {
    UINT original[6]={0,2,2,2,1,1},effective[6]={0,2,2,2,1,1};
    DWORD texture=0;UINT offset=0,written=0,reset_at=0,filter=1;BOOL touched=FALSE,reset_done=screen;
    if(!screen) {
        /* Reset the HD UI's alpha-test rejection, independently of lighting.
         * Preserve native COLORKEYENABLE: world foliage/billboards use keyed
         * black pixels even when alpha blending is disabled. Color keying and
         * explicit alpha testing are separate states in the legacy renderer. */
        /* FinishTransformBuffer still holds a pointer to its PROCESSVERTICES
         * placeholder and fills it AFTER this rewrite. Keep that packet at
         * its native address; insert states immediately AFTER it. */
        for(UINT at=0;at<length;) {
            if(length-at<4)return effect_rewrite_failed();
            UINT size=input[at+1],n=*(const WORD *)(input+at+2),bytes=4+size*n;
            if(bytes>length-at)return effect_rewrite_failed();
            if(input[at]==9){reset_at=at+bytes;break;}
            at+=bytes;
        }
    }
    while(offset<length) {
        if(length-offset<4)return effect_rewrite_failed();
        UINT opcode=input[offset],size=input[offset+1],n=*(const WORD *)(input+offset+2);
        UINT bytes=4+size*n;
        if(bytes>length-offset)return effect_rewrite_failed();
        if(!reset_done && offset==reset_at) {
            if(!emit_world_reset(output,&written,capacity))return effect_rewrite_failed();
            reset_done=TRUE;touched=TRUE;
        }
        if(opcode==8) {
            if(size!=8)return effect_rewrite_failed();
            for(UINT j=0;j<n;++j) {
                UINT state=*(const UINT *)(input+offset+4+j*8),value=*(const UINT *)(input+offset+8+j*8);
                if(state==1)texture=value;
                if(state==18)filter=value;
                for(UINT i=0;i<6;++i)if(state==shadow_states[i])original[i]=effective[i]=value;
            }
        }
        if(opcode==3) {
            if(size!=8)return effect_rewrite_failed();
            UINT first=0;
            const BYTE *list=input+offset+4;
            if(layers_grouped && !screen && !(texture && (texture==handle15 || texture==handle16))) {
                const BYTE *grouped=group_layers(list,n,vertices,vertex_count);
                if(grouped){list=grouped;touched=TRUE;}
            }
            while(first<n) {
                const BYTE *triangle=list+first*8;
                UINT kind=effect_triangle_kind(triangle,vertices,vertex_count,screen);
                if(!kind && texture && (texture==handle15 || texture==handle16))kind=1;
                UINT last=first+1;
                while(last<n) {
                    UINT next=effect_triangle_kind(list+last*8,vertices,vertex_count,screen);
                    if(!next && texture && (texture==handle15 || texture==handle16))next=1;
                    if(next!=kind)break;
                    ++last;
                }
                if(kind==8){
                    /* D3D1 has no subtract blend equation. Invert B with a
                     * white, untextured triangle; add F; invert once more:
                     * 1 - clamp(1-B+F) = clamp(B-F). Run per triangle so
                     * intersecting smoke quads cannot cancel the inversions.
                     * Depth writes stay off, including the two white passes. */
                    if(!white_indices || !texture)return effect_rewrite_failed();
                    for(UINT tri=first;tri<last;++tri){
                        const BYTE *source=list+tri*8;
                        if(!ps1_texture_state(output,&written,capacity,0) ||
                           !emit_material(output,&written,capacity,effective,ps1_invert_values) ||
                           !ps1_triangle(output,&written,capacity,source,white_indices,vertex_count) ||
                           !ps1_texture_state(output,&written,capacity,texture) ||
                           !emit_material(output,&written,capacity,effective,ps1_add_values) ||
                           !ps1_triangle(output,&written,capacity,source,0,vertex_count) ||
                           !ps1_texture_state(output,&written,capacity,0) ||
                           !emit_material(output,&written,capacity,effective,ps1_invert_values) ||
                           !ps1_triangle(output,&written,capacity,source,white_indices,vertex_count) ||
                           !ps1_texture_state(output,&written,capacity,texture))return effect_rewrite_failed();
                    }
                    touched=TRUE;first=last;continue;
                }
                if(kind==7 && ((const WORD *)triangle)[0]<vertex_count && ((const LitVertex *)(vertices+((const WORD *)triangle)[0]*32))->reserved==SCENE_RED_TAG){
                    /* Red light over the scenery, screened (1-(1-a)(1-b)), through the object's own picture: where that is
                     * see-through (its colour key) there is nothing to light, and none is drawn; elsewhere it takes the
                     * picture's light and dark, as light on a surface does. */
                    UINT run=(last-first)*8;
                    if(!emit_material(output,&written,capacity,effective,light_screen_values) || written+4+run>capacity)return effect_rewrite_failed();
                    output[written]=3;output[written+1]=8;*(WORD *)(output+written+2)=(WORD)(last-first);
                    copy(output+written+4,triangle,run);written+=4+run;
                    touched=TRUE;first=last;continue;
                }
                if(glow_wanted && !screen && (kind==KIND_TRAIL || kind==KIND_SPRITE || kind==7 || kind==14))glow_triangles(list+first*8,last-first,vertices,vertex_count,kind);
                if(kind==14){
                    /* Light in the air: colours alone, screened. */
                    UINT run=(last-first)*8;
                    if(!ps1_texture_state(output,&written,capacity,0) ||
                       !emit_material(output,&written,capacity,effective,light_screen_values) ||
                       written+4+run>capacity)return effect_rewrite_failed();
                    output[written]=3;output[written+1]=8;*(WORD *)(output+written+2)=(WORD)(last-first);
                    copy(output+written+4,triangle,run);written+=4+run;
                    if(!ps1_texture_state(output,&written,capacity,texture))return effect_rewrite_failed();
                    touched=TRUE;first=last;continue;
                }
                if(kind==12){
                    /* The track's light past full, through its own page, and its sheen. */
                    UINT run=(last-first)*8;
                    if(!ship_filter(output,&written,capacity,filter,TRUE,TRUE) ||
                       !emit_material(output,&written,capacity,effective,light_screen_values) ||
                       written+4+run>capacity)return effect_rewrite_failed();
                    output[written]=3;output[written+1]=8;*(WORD *)(output+written+2)=(WORD)(last-first);
                    copy(output+written+4,triangle,run);written+=4+run;
                    if(!ship_filter(output,&written,capacity,filter,TRUE,FALSE))return effect_rewrite_failed();
                    touched=TRUE;first=last;continue;
                }
                if(kind==KIND_GRAIN || (kind==KIND_COAT && !screen)){
                    UINT run=(last-first)*8;DWORD own=kind==KIND_COAT?coat_handle:grain_handle;
                    if(own){
                        if(!ps1_texture_state(output,&written,capacity,own) || !ship_filter(output,&written,capacity,6,FALSE,FALSE) ||
                           !emit_material(output,&written,capacity,effective,kind==KIND_COAT?light_screen_values:scene_light_values) || written+4+run>capacity)return effect_rewrite_failed();
                        output[written]=3;output[written+1]=8;*(WORD *)(output+written+2)=(WORD)(last-first);
                        copy(output+written+4,triangle,run);written+=4+run;
                        if(!ship_filter(output,&written,capacity,filter,FALSE,FALSE) || !ps1_texture_state(output,&written,capacity,texture))return effect_rewrite_failed();
                    }
                    touched=TRUE;first=last;continue;
                }
                if(kind>=KIND_LIGHT && kind<=KIND_REDMAP){
                    UINT run=(last-first)*8;DWORD own=kind==KIND_LIGHT?lm_handle:(kind==KIND_REDMAP?redmap_handle:(kind==KIND_CLOUD || kind==KIND_DAMP?cloud_handle:(kind>=KIND_RING?ring_handle:(kind==KIND_RAIL?rough_handle:(kind==KIND_PUDDLE?(puddle_frozen?ice_handle:water_handle):(kind==KIND_PUDDLE_FRAME?(puddle_frozen?ref_handle:puddle_handle):(kind==KIND_GLOSS?mat_gloss_handle(texture):(kind==KIND_LAMP?mat_lamp_handle(texture):(kind>=KIND_BUMP?ship_relief_handle(texture):ref_handle)))))))));
                    static const UINT *const layer[16]={scene_light_values,mirror_values,mirror2_values,mirror_cloud_values,mirror_gloss_values,mirror_gloss_values,puddle_values,puddle_frame_values,light_screen_values,light_screen_values,ship_mirror_values,mirror_gloss_values,ship_mirror_values,mirror_gloss_values,light_screen_values,light_screen_values};
                    if(own){
                        if(!ps1_texture_state(output,&written,capacity,own) || !ship_filter(output,&written,capacity,(kind>=KIND_CLOUD && kind!=KIND_SHEEN && kind!=KIND_PUDDLE && kind!=KIND_PUDDLE_FRAME && kind!=KIND_RAIL && kind!=KIND_REDMAP) || (kind==KIND_PUDDLE && puddle_frozen)?6:2,kind==KIND_RAIL,kind==KIND_RAIL) ||
                           !emit_material(output,&written,capacity,effective,puddle_frozen && kind==KIND_PUDDLE?shadow_values:(puddle_frozen && kind==KIND_PUDDLE_FRAME?ps1_add_values:layer[kind-KIND_LIGHT])) || /* (ice: its picture over the road, and the sheen added) */
                           written+4+run>capacity)return effect_rewrite_failed();
                        output[written]=3;output[written+1]=8;*(WORD *)(output+written+2)=(WORD)(last-first);
                        copy(output+written+4,triangle,run);written+=4+run;
                        if(!ship_filter(output,&written,capacity,filter,kind==KIND_RAIL,FALSE) ||
                           !ps1_texture_state(output,&written,capacity,texture))return effect_rewrite_failed();
                    }
                    touched=TRUE;first=last;continue;
                }
                if(kind>=9 && kind<=KIND_LAST_EFFECT){
                    /* Without its page a layer draws nothing, rather than a wrong texture. */
                    DWORD own=kind==9?ship_sky_handle:(kind==17?ship_studio_handle:(kind>=15?ship_icon_handle:(kind==13?ship_glass_handle(texture):ship_metal_handle(texture))));
                    if(own){
                        UINT run=(last-first)*8;
                        if(!ps1_texture_state(output,&written,capacity,own) || !ship_filter(output,&written,capacity,6,kind==10,kind==10) ||
                           !emit_material(output,&written,capacity,effective,kind==9?ship_mirror_values:(kind==10 || kind==13 || kind>=16?ps1_add_values:ship_hull_values)) ||
                           written+4+run>capacity)return effect_rewrite_failed();
                        output[written]=3;output[written+1]=8;*(WORD *)(output+written+2)=(WORD)(last-first);
                        copy(output+written+4,triangle,run);written+=4+run;
                        if(!ship_filter(output,&written,capacity,filter,kind==10,FALSE) ||
                           !ps1_texture_state(output,&written,capacity,texture))return effect_rewrite_failed();
                    }
                    touched=TRUE;first=last;continue;
                }
                UINT sprite_values[6];for(UINT s=0;s<6;++s)sprite_values[s]=original[s];
                /* Effect RGB already includes black-matte texture coverage.
                 * Fade RGB with vertex alpha once, then use ONE here instead
                 * of multiplying filtered coverage a second time. */
                sprite_values[0]=1;sprite_values[1]=2;sprite_values[3]=4;sprite_values[4]=0;sprite_values[5]=1;
                const UINT *wanted=kind==7?ps1_add_values:(kind==1?shadow_values:(kind==2?trail_values:(kind==3?flare_values:(kind==4?backdrop_values:(kind==5?sprite_values:(kind==KIND_OVER && ref_handle?over_values:original))))));
                if(!emit_material(output,&written,capacity,effective,wanted))return effect_rewrite_failed();
                UINT run_bytes=(last-first)*8;
                if(written+4+run_bytes>capacity)return effect_rewrite_failed();
                output[written]=3;output[written+1]=8;*(WORD *)(output+written+2)=(WORD)(last-first);
                copy(output+written+4,triangle,run_bytes);written+=4+run_bytes;
                if(kind)touched=TRUE;
                first=last;
            }
            offset+=bytes;continue;
        }
        if(written+bytes>capacity)return effect_rewrite_failed();
        copy(output+written,input+offset,bytes);written+=bytes;offset+=bytes;
    }
    if(!reset_done){if(!emit_world_reset(output,&written,capacity))return effect_rewrite_failed();touched=TRUE;}
    if(!emit_material(output,&written,capacity,effective,original))return effect_rewrite_failed();
    return touched?written:0;
}
static UINT rewrite_effect_material(const BYTE *input,UINT length,BYTE *output,UINT capacity,DWORD handle15,DWORD handle16,
                                   const BYTE *vertices,UINT vertex_count,BOOL screen){
    return rewrite_effect_material_ps1(input,length,output,capacity,handle15,handle16,vertices,vertex_count,screen,0);
}
/* A flash (lightning, a great explosion) or a screen fade: the native code adds it to
 * every vertex (1c4e0). On a layer of light that is added or screened over the picture
 * that would be a grey sheet, so the same sum is done here, and those take only what
 * darkens: they go out with the rest in a fade, and a flash passes them by. */
static BOOL light_layer(DWORD tag) {
    return tag==SHIP_GLEAM_TAG || tag==SHIP_MIRROR_TAG || tag==TRACK_GLEAM_TAG || tag==TRACK_MIRROR_TAG || tag==TRACK_MIRROR2_TAG || tag==PUDDLE_TAG || tag==PUDDLE_FRAME_TAG || tag==TRACK_RAIL_TAG || tag==RING_LIT_TAG || tag==SCENE_MIRROR_TAG || tag==SCENE_LAMP_TAG || tag==SHIP_GLASS_TAG || tag==SHIP_HALO_TAG || tag==ICON_GLEAM_TAG || tag==ICON_SHINE_TAG;
}
static void flash_vertices(BYTE *vertices,UINT count) {
    int flash=*(int *)(game+0x8bba8),add[3]; /* blue, green, red: as they lie */
    add[0]=*(SHORT *)(game+0x519292)+flash;
    add[1]=*(SHORT *)(game+0x5192dc)+*(int *)(game+0x89c84)+flash;
    add[2]=*(SHORT *)(game+0x5192de)+flash;
    for(UINT i=0;i<count;++i) {
        BYTE *c=vertices+i*32+16;
        DWORD of=*(DWORD *)(vertices+i*32+12);
        if(of==SCENE_LIGHT_TAG || of==TRACK_CLOUD_TAG || of==TRACK_GLOSS_TAG || of==TRACK_DAMP_TAG || of==SHIP_BUMP_TAG || of==SHIP_DENT_TAG || of==RING_TAG)continue; /* a share of what is under it, which has the flash */
        BOOL light=light_layer(*(DWORD *)(vertices+i*32+12));
        int v[3],top=0;
        for(UINT q=0;q<3;++q){v[q]=c[q]+(light && add[q]>0?0:add[q]);if(v[q]>top)top=v[q];}
        if(top>255){float k=255.0f/(float)top;for(UINT q=0;q<3;++q)v[q]=(int)((float)v[q]*k);}
        for(UINT q=0;q<3;++q)c[q]=(BYTE)(v[q]<0?0:(v[q]>255?255:v[q]));
    }
}
/* All that is done to a world buffer before it is drawn. Of nothing but the buffer, and what
 * stays as it is while a frame is made: whoever's thread it is on (tl_patch.c). */
static void finish_chain(Finishing *f,const FinishHow *how) {
    UINT capacity=(UINT)(f->buffer+f->size-f->start);
    if(capacity>sizeof(shadow_instructions))capacity=sizeof(shadow_instructions);
    layers_grouped=how->grouped;
    /* Leave the native epilogue four bytes for D3DOP_EXIT. */
    vertex_kinds_begin(f->buffer,f->count);
    UINT augmented=ps1_white_vertices(f->buffer,f->count,(UINT)(f->start-f->buffer)/32,ps1_white_indices);
    UINT rewritten=capacity>4?rewrite_effect_material_ps1(f->start,(UINT)(f->end-f->start),shadow_instructions,capacity-4,
        how->handle15,how->handle16,f->buffer,f->count,FALSE,augmented>f->count?ps1_white_indices:0):0;
    layers_grouped=FALSE;
    if(rewritten) {
        copy(f->start,shadow_instructions,rewritten);
        f->end=f->start+rewritten;
        if(augmented>f->count) { /* the white ones have no tags */
            for(UINT i=f->count;i<augmented;++i)vertex_kind[i]=KIND_NONE;
            f->count=augmented;
        }
        if(!((InterlockedIncrement(&shadow_material_batches)-1)%60000))wo_render_event("render_soft_shadow_batches",(DWORD)shadow_material_batches);
    }
    /* Classify the final material states, before effect tags are cleared. */
    if(how->graded)scene_lighting_grade(f);
    if(how->flash)flash_vertices(f->buffer,f->count);
    ui_hd_finish_filled(f);
    if(vertex_kind_of)vertex_kinds_clear(f->buffer);
    else {clear_effect_tags(f->buffer,f->count,FALSE);rt_clear_baked_tags(f->buffer,f->count);}
}
static void __cdecl finish_transform(void) {
    BYTE fading=game[0x519290];BOOL flashed=FALSE;UINT was=profile_phase;
    UINT index=*(UINT *)(game+0x8f8dc);
    Finishing f={*(BYTE **)(game+0x53f190),*(BYTE **)(game+0x53f1a0),*(BYTE **)(game+0x631d54),*(UINT *)(game+0xc8610),*(UINT *)(game+0x631d50)};
    profile_into(6);
    if(f.buffer && f.start && f.end>=f.start && f.start>=f.buffer && f.end<f.buffer+f.size && f.count<=(UINT)(f.start-f.buffer)/32) {
        FinishHow how={shadows_active?((DWORD *)(game+0xc7910))[15]:0,shadows_active?((DWORD *)(game+0xc7910))[16]:0,
            scene_lighting_wanted(),fading && *(DWORD *)(game+0x8ace0),layers_grouped};
        /* (the game's own sums, of a fade, are done to what it transforms) */
        if((!fading || how.flash) && tl_defer(&f,&how)){profile_into(was);return;}
        finish_chain(&f,&how);
        layers_grouped=how.grouped;
        *(BYTE **)(game+0x631d54)=f.end;*(UINT *)(game+0x631d50)=f.count;
        flashed=how.flash;
    }
    profile_into(was);
    if(flashed)game[0x519290]=0;
    old_finish_transform();
    if(flashed)game[0x519290]=fading;
    tl_finished(index);
}
static void initialize_shadows(const WCHAR *settings) {
    if(!equal(game+RVA_finish_transform,entry_finish_transform,sizeof(entry_finish_transform)))return;
    old_finish_transform=(FinishFn)hook(RVA_finish_transform,entry_finish_transform,sizeof(entry_finish_transform),finish_transform);
    if(!old_finish_transform)return;
    if(!equal(game+RVA_draw_shadow,entry_draw_shadow,sizeof(entry_draw_shadow)))return;
    old_draw_shadow=(ShadowFn)hook(RVA_draw_shadow,entry_draw_shadow,sizeof(entry_draw_shadow),draw_shadow);
    wo_render_event("render_shadow_motion_test",old_draw_shadow!=0);
    if(!GetPrivateProfileIntW(L"Render",L"SoftShadows",1,settings))return;
    UINT opacity=GetPrivateProfileIntW(L"Render",L"ShadowOpacityPercent",60,settings);
    UINT softness=GetPrivateProfileIntW(L"Render",L"ShadowSoftnessPercent",12,settings);
    if(opacity>95)opacity=95;if(softness>40)softness=40;
    float low=0,high=1,target=1-opacity/100.0f;
    for(UINT step=0;step<24;++step) {
        float middle=(low+high)*0.5f,power=1;
        for(UINT layer=0;layer<SHADOW_LAYERS;++layer)power*=middle;
        if(power>target)high=middle;else low=middle;
    }
    shadow_alpha=(UINT)((1-(low+high)*0.5f)*255+0.5f);
    shadow_expansion=softness/100.0f;
    shadows_active=old_draw_shadow && old_finish_transform;
    wo_render_event("render_soft_shadows_test",shadows_active);
}
