/* Included by test_render_init.c: the pads and the charging stretches are panels of light. */
static void test_pads(BYTE *image){
    /* Off in a race without weapons, as the game asks it. */
    BYTE config[32]={0};
    if(pads_weapons(0,config) || !pads_weapons(2,config) || pads_weapons(1,config) || pads_weapons(0,0))ExitProcess(927);
    config[0x17]=1;if(!pads_weapons(0,config) || pads_weapons(1,config) || !pads_weapons(2,0))ExitProcess(927);
    float rgb[3];
    pad_weapon_colour(0,rgb);if(rgb[0]>0.01f || rt_fabs(rgb[1]-1)>0.01f || rgb[2]>0.01f)ExitProcess(928);
    pad_weapon_colour(1024,rgb);if(rt_fabs(rgb[0]-1)>0.01f || rt_fabs(rgb[1]-0.5f)>0.01f || rgb[2]>0.01f)ExitProcess(928);
    pad_weapon_colour(2048,rgb);if(rt_fabs(rgb[0]-1)>0.01f || rgb[1]>0.01f || rt_fabs(rgb[2]-1)>0.01f)ExitProcess(928);
    pad_weapon_colour(3072,rgb);if(rgb[0]>0.01f || rt_fabs(rgb[1]-0.5f)>0.01f || rt_fabs(rgb[2]-1)>0.01f)ExitProcess(928);
    for(UINT i=0;i<4096;i+=7){ /* as pure as a speed pad's, and as strong, all the way round */
        pad_weapon_colour((float)i,rgb);
        float top=rgb[0],low=rgb[0];for(UINT q=1;q<3;++q){if(rgb[q]>top)top=rgb[q];if(rgb[q]<low)low=rgb[q];}
        if(top!=1.0f || low!=0)ExitProcess(947);
    }
    /* Faces are found from the game's list: the first of the section's floor, or the next one. */
    static BYTE faces[6*20],sections[2*156],list[PAD_LIST*16],entries_of[SCENE_TRACK_MAX_FACES];static LONG track[6];
    BYTE *keep_entry=pad_entry;pad_entry=entries_of;
    static const BYTE flags[6]={4,1|PAD_WEAPON,1|PAD_WEAPON2|4,0,1|PAD_SPEED,1|PAD_ENERGY};
    for(UINT i=0;i<6;++i)faces[i*20+15]=flags[i];
    for(UINT i=0;i<6;++i)if(pad_kind(faces+i*20)!=(flags[i]&1?(UINT)(flags[i]&PAD_ANY):0u))ExitProcess(929);
    *(WORD *)(sections+0x8e)=0;*(WORD *)(sections+156+0x8e)=3;
    track[1]=6;track[2]=2;track[4]=(LONG)(UINT_PTR)faces;track[5]=(LONG)(UINT_PTR)sections;
    *(BYTE **)list=sections;*(WORD *)(list+4)=PAD_WEAPON;*(WORD *)(list+6)=4000;
    *(BYTE **)(list+16)=sections;*(WORD *)(list+20)=PAD_WEAPON2;*(WORD *)(list+22)=100;*(int *)(list+24)=-10;
    *(BYTE **)(list+32)=sections+3; /* what is no section ends it */
    *(BYTE **)(list+48)=sections;*(WORD *)(list+52)=PAD_WEAPON;
    pads_find((const BYTE *)track,list);
    for(UINT i=0;i<6;++i)if(pad_entry[i]!=(i==1?1:i==2?2:0))ExitProcess(930);
    /* They turn as the game's do, over the end of the circle too, and one that is taken goes out. */
    pad_turn[0]=4000-32;pad_turn[1]=100-32;pad_level[0]=pad_level[1]=1;
    float was=pad_turn[0];
    for(UINT i=0;i<165;++i){
        *(WORD *)(list+6)=(WORD)(4000+(i+1)*960/165);*(WORD *)(list+22)=(WORD)(100+(i+1)*960/165);
        pads_step(list,1.0f/165.0f);
        float step=rt_fmod1((pad_turn[0]-was)/4096.0f+1.0f)*4096.0f;
        if(step<2 || step>10)ExitProcess(931); /* not in jerks */
        was=pad_turn[0];
        if(pad_turn[0]<0 || pad_turn[0]>=4096)ExitProcess(931);
    }
    float off=rt_fmod1((pad_turn[0]-(float)((4000+960-32)&4095))/4096.0f+1.5f)*4096.0f-2048.0f;
    if(rt_fabs(off)>40 || pad_level[0]<0.99f || pad_level[1]>0.01f)ExitProcess(932);
    *(int *)(list+24)=0;*(WORD *)(list+22)=3000;pads_step(list,1.0f/165.0f);
    if(rt_fabs(pad_turn[1]-(3000-32))>8 || pad_level[1]<0.05f)ExitProcess(933); /* one that jumped is followed at once, and it is back */
    /* Over a section's own faces: its speed pad and its charging stretch, twice each. */
    static LitVertex src[24];static ShadowTriangle tris[12];static ShadowList lists[32];static SceneTrackProfile prof;
    BOOL keep_valid=rt_baked_valid,keep_distance=distance_active;const SceneTrackProfile *keep_prof=rt_ctx.prof;BYTE *keep_track=(BYTE *)rt_baked_track_ptr;UINT keep_faces=rt_baked_face_count;
    void *keep_list=*(void **)(image+0x518044),*keep_game_track=*(void **)(image+0x65f794),*keep_config=*(void **)(image+0x517dd8);int keep_mode=*(int *)(image+0x65c364),keep_count=*(int *)(image+0x53f19c);WORD keep_sets=*(WORD *)(image+0xc8620);
    rt_zero(&prof,sizeof(prof));prof.rt_screens=1;
    rt_baked_valid=distance_active=TRUE;rt_ctx.prof=&prof;rt_baked_track_ptr=faces;rt_baked_face_count=6;
    *(void **)(image+0x518044)=list;*(void **)(image+0x65f794)=track;*(void **)(image+0x517dd8)=config;*(int *)(image+0x65c364)=2;*(WORD *)(image+0xc8620)=3;*(int *)(image+0x53f19c)=1;
    static const BYTE tiles[6]={0,3,3,0,4,5};
    for(UINT i=0;i<24;++i){ /* each a square of its own, its picture a quarter of the page; the last one's lies the other way round */
        UINT k=i&3,right=k==1||k==2,low=k>>1;
        src[i].x=(float)(i/4)*2+(float)right;src[i].y=0;src[i].z=(float)low;src[i].color=0xff204060u;src[i].reserved=RT_BAKED_MID_TAG;
        src[i].u=0.25f+0.25f*(float)(i<20?right:!right);src[i].v=0.5f+0.25f*(float)low;
    }
    for(UINT f=0;f<6;++f)faces[f*20+14]=tiles[f];
    for(UINT f=0;f<6;++f){*(SHORT *)(faces+f*20+10)=-4096;tris[f*2]=(ShadowTriangle){(WORD)(f*4),(WORD)(f*4+1),(WORD)(f*4+2),0x700};tris[f*2+1]=(ShadowTriangle){(WORD)(f*4),(WORD)(f*4+2),(WORD)(f*4+3),0x701};}
    lists[2].count=12;lists[2].triangles=tris;
    static BYTE before[96];BYTE *entry=before;
    *(LitVertex **)(entry+0x48)=src;*(UINT *)(entry+0x4c)=24;*(ShadowList **)(entry+0x50)=lists;*(UINT *)(entry+0x58)=1;
    rt_begin_track_frame();pad_frame=0;
    pads_section(entry,0,6);
    if(*(int *)(image+0x53f19c)!=3)ExitProcess(934); /* the panels, and their glow; both among what is blended */
    {
        const BYTE *made=render_entries+96,*glow=render_entries+192;
        const LitVertex *v=*(const LitVertex *const *)(made+0x48),*h=*(const LitVertex *const *)(glow+0x48);const ShadowList *l=*(const ShadowList *const *)(made+0x50),*g=*(const ShadowList *const *)(glow+0x50);
        if(*(const UINT *)(glow+0x54)!=1 || *(const UINT *)(made+0x54)!=1 || *(const UINT *)(made+0x58) || *(const UINT *)(glow+0x58))ExitProcess(934);
        const UINT L=PAD_LAYERS;
        if(*(const UINT *)(made+0x4c)!=51*L || l[2].count!=40*L || l[1].count || *(const UINT *)(glow+0x4c)!=211 || g[0].count!=200)ExitProcess(935); /* four pads: the two of weapons, speed, charging */
        for(UINT i=0;i<51*L;++i){
            if(v[i].reserved!=PS1_ADD_VERTEX_TAG || v[i].y>-PAD_OVER/4096.0f+1e-6f || v[i].u<0.2499f || v[i].u>0.5001f || v[i].v<0.4999f || v[i].v>0.7501f)ExitProcess(936);
            float x=v[i].x-(float)(int)(v[i].x*0.5f+0.0001f)*2,u=(v[i].u-0.25f)*4,w=(v[i].v-0.5f)*4; /* where it lies is where its picture has it */
            if(rt_fabs(w-v[i].z)>0.001f || (rt_fabs(u-x)>0.001f && rt_fabs(1-u-x)>0.001f))ExitProcess(936);
        }
        const LitVertex *speed=v+40*L,*charge=v+45*L;
        for(UINT k=0;k<5*L;++k)if(speed[k].z<0.5f && (speed[k].x-8<0.2f || speed[k].x-8>0.8f))ExitProcess(937); /* of the arrow nothing in its square's upper corners; of the charging stretch, its bright half */
        for(UINT k=0;k<6*L;++k)if(charge[k].z<0.49f)ExitProcess(937);
        for(UINT i=2;i<L;++i){ /* each over the last, and closer to its heart */
            if(speed[i*5].y>=speed[i*5-5].y || (i>2 && speed[i*5+1].x>=speed[i*5-4].x) || rt_fabs(speed[i*5+4].x-speed[4].x)>1e-5f)ExitProcess(938);
            if((speed[i*5].color&255)>=(speed[i*5+4].color&255))ExitProcess(938);
        }
        UINT r=speed[0].color>>16&255,gr=speed[0].color>>8&255,b=speed[0].color&255;
        if(b!=255 || r>5 || gr<20 || gr>50 || (speed[9].color>>16&255)>(speed[9].color>>8&255) || (speed[14].color&255)<100 || (speed[5*L-1].color&255)>=(speed[14].color&255) || charge[0].color&0xffff)ExitProcess(938); /* neon blue: no red to make it violet */
        if(speed[4].color!=speed[0].color || (speed[5].color&255)*2>(speed[9].color&255))ExitProcess(938); /* the panel even, its core at its heart */
        for(UINT i=0;i<l[2].count;++i){const ShadowTriangle *t=l[2].triangles+i;if(t->a>=51*L || t->b>=51*L || t->c>=51*L)ExitProcess(939);}
        if(src[4].color!=0xff204060u)ExitProcess(939);
        /* The glow is brightest at each piece's heart and black at its rim's end, close by and never past the panel. */
        UINT dark=0,bright=0,most=0;
        for(UINT i=0;i<211;++i){
            if(h[i].reserved!=SHIP_HALO_TAG || h[i].z<-1e-4f || h[i].z>1.0001f || h[i].x<2-1e-4f || h[i].x>11.0001f || (h[i].x>5.0001f && h[i].x<8-1e-4f))ExitProcess(944);
            UINT top=0;for(UINT k=0;k<24;k+=8)if((h[i].color>>k&255)>top)top=h[i].color>>k&255;
            if(!top)++dark;else ++bright;
            if(top>most)most=top;
        }
        if(dark!=80 || bright!=131 || most<230)ExitProcess(945);
        for(UINT i=0;i<200;++i)if(g[0].triangles[i].a>=211 || g[0].triangles[i].b>=211 || g[0].triangles[i].c>=211)ExitProcess(946);
        for(UINT i=0;i<3;++i)for(UINT j=0;j<pad_shape[i].pieces;++j)for(UINT k=0;k<pad_shape[i].piece[j].corners;++k){
            float at[2];pad_out(pad_shape[i].piece+j,k,4,at);
            float x=at[0]-pad_shape[i].piece[j].at[k][0],y=at[1]-pad_shape[i].piece[j].at[k][1],d=light_sqrt(x*x+y*y);
            if(d<3.99f || d>10.1f)ExitProcess(943);
        }
        {float at[2];pad_out(pad_shape[1].piece,0,4,at);if(at[1]>=3 || rt_fabs(at[0]-64)>0.1f)ExitProcess(943);pad_out(pad_shape[1].piece,2,4,at);if(at[1]<=96)ExitProcess(943);} /* out: over its tip, and down in its notch */
    }
    /* A ship over it gets its light, and none from the road. */
    float got[3]={0.1f,0.1f,0.1f};pad_throws(4,got);if(got[2]<2.0f || got[0]>0.2f)ExitProcess(940);
    got[0]=got[1]=got[2]=0.1f;pad_throws(0,got);pad_throws(3,got);if(got[0]!=0.1f || got[2]!=0.1f)ExitProcess(940);
    prof.rt_screens=0;pad_throws(4,got);if(got[2]!=0.1f)ExitProcess(941);
    *(int *)(image+0x53f19c)=1;pads_section(entry,0,6);if(*(int *)(image+0x53f19c)!=1)ExitProcess(941);
    /* It is thrown ahead: not along the road, not behind, a ceiling more than a kerb, and not far. */
    {
        LbPad pad={{0,0,0},{0,1,0},1800.0f*1600.0f*0.3183f,0.5f*LB_PAD_LIGHT*1800.0f*1600.0f*0.3183f,rgb};rgb[0]=rgb[1]=0;rgb[2]=1;
        float road[3]={0},under[3]={0},ceiling[3]={0},kerb[3]={0},gone[3]={0};
        lb_pad_light(&pad,rv3(1500,0,0),rv3(0,1,0),road);lb_pad_light(&pad,rv3(0,-500,0),rv3(0,1,0),under);
        lb_pad_light(&pad,rv3(0,1500,0),rv3(0,-1,0),ceiling);lb_pad_light(&pad,rv3(1500,300,0),rv3_norm(rv3(-1,1,0)),kerb);lb_pad_light(&pad,rv3(0,LB_PAD_REACH+1,0),rv3(0,-1,0),gone);
        if(road[2] || under[2] || gone[2] || ceiling[2]<0.02f || ceiling[2]>0.25f || kerb[2]>0.02f*ceiling[2] || ceiling[0])ExitProcess(942);
    }
    pad_entry=keep_entry;rt_baked_valid=keep_valid;distance_active=keep_distance;rt_ctx.prof=keep_prof;rt_baked_track_ptr=keep_track;rt_baked_face_count=keep_faces;pad_serial=0;pad_frame=0;pad_track=0;
    *(void **)(image+0x518044)=keep_list;*(void **)(image+0x65f794)=keep_game_track;*(void **)(image+0x517dd8)=keep_config;*(int *)(image+0x65c364)=keep_mode;*(int *)(image+0x53f19c)=keep_count;*(WORD *)(image+0xc8620)=keep_sets;
}
