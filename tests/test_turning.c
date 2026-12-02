/* turning.c: which triangles draw from a picture that changes, and that they are drawn from its own
 * page, their points moved there; those beside it, and everything where there is no such page, not. */
static __attribute__((noinline)) void test_turning(BYTE *image) {
    static BYTE object[64];static LitVertex verts[12];static ShadowTriangle triangles[3];static ShadowList lists[32];
    static IDirect3DDeviceVtbl vt={.CreateExecuteBuffer=queue_test_create,.CreateMatrix=queue_test_matrix,.SetMatrix=queue_test_set};
    static IDirect3DDevice device={&vt};static BYTE config[64];
    static const UINT rva[]={0xc8d10,0xc8620,0x517958,0x8f8dc,0x8bba8,0x8ace0,0x631d48,0x8b2d0,0x8c98c,0x53f198,0x53f1d4,0x53f1b0,0xc7910+5*4};
    DWORD kept[sizeof(rva)/sizeof(rva[0])],*keep_execute=distance_execute,*keep_states=distance_states;BYTE *keep_ordered=distance_ordered,keep_fade=image[0x519290];
    UINT keep_count=rt_scn_obj_count,keep_capture=scene_light_capture;static RtScnObjRef keep_object;copy((BYTE *)&keep_object,(const BYTE *)rt_scn_objs,sizeof(keep_object));BOOL keep_made=tl_scratch_made,keep_matrices=have_matrices,keep_shadows=shadows_active;
    UINT keep_shown=board_advert.shown;
    for(UINT i=0;i<sizeof(rva)/sizeof(rva[0]);++i)kept[i]=*(DWORD *)(image+rva[i]);
    static BYTE memory[4096];BYTE *data=VirtualAlloc(0,4u*(QUEUE_OWN_POINTS*32u+QUEUE_OWN_BYTES),MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if(!data)ExitProcess(790);
    queue_test_data=data;queue_test_made=0;queue_test_fail=0;
    distance_ordered=memory;distance_execute=(DWORD *)(memory+1024);distance_states=(DWORD *)(memory+2048);
    for(UINT i=0;i<256;++i)distance_execute[i]=i+1u;
    /* Three triangles of page 5: within the first picture (64,128 on it, 64 square), within the second, and across. */
    for(UINT i=0;i<9;++i){verts[i]=(LitVertex){0};verts[i].x=(float)i;verts[i].z=1;verts[i].color=0xffffffffu;}
    for(UINT i=0;i<3;++i){triangles[i]=(ShadowTriangle){(WORD)(i*3),(WORD)(i*3+1),(WORD)(i*3+2),9};}
    static const float u[9]={64,127,96, 0,63,32, 64,200,96},v[9]={128,128,191, 0,0,63, 128,128,191};
    for(UINT i=0;i<9;++i){verts[i].u=u[i]/256.0f;verts[i].v=v[i]/256.0f;}
    for(UINT s=0;s<32;++s)lists[s]=(ShadowList){0};
    lists[5].count=3;lists[5].triangles=triangles;
    *(const ShadowList **)(object+0x1c)=lists;
    for(UINT i=0;i<sizeof(RtScnObjRef);++i)((BYTE *)rt_scn_objs)[i]=0;
    rt_scn_objs[0].obj=object;rt_scn_objs[0].verts=verts;rt_scn_objs[0].vert_count=9;rt_scn_obj_count=1;
    *(IDirect3DDevice **)(image+0xc8d10)=&device;*(WORD *)(image+0xc8620)=22;*(BYTE **)(image+0x517958)=config;*(DWORD *)(image+0x8f8dc)=0;*(DWORD *)(image+0x8bba8)=0;*(DWORD *)(image+0xc7910+5*4)=505;*(DWORD *)(image+0x8c98c)=1;
    image[0x519290]=0;scene_light_capture=SCENE_CAPTURE_LIT;shadows_active=FALSE;have_matrices=FALSE;
    tl_rooms();tl_scratch_made=TRUE;tl_mirror[0].ready=FALSE;tl_stage=QUEUE_STAGE_SOLID;
    for(UINT k=0;k<2;++k){turn_own(k,0)->handle=900+k*10;turn_own(k,1)->handle=901+k*10;}
    turn_place[TURN_CYCLE]=(TurnPlace){TRUE,5,64,128,64,64};turn_place[TURN_ADVERT]=(TurnPlace){TRUE,5,0,0,64,64};
    turn_forget();
    if(!turn_owns(TURN_CYCLE) || !turn_owns(TURN_ADVERT) || turn_found[0]!=1 || turn_found[1]!=1 || turn_lists!=1)ExitProcess(791);
    const TurnList *t=turn_lookup(lists,verts,5);
    if(!t || t->outside!=1 || t->inside[0]!=1 || t->inside[1]!=1 || turn_triangle[t->of][0]!=6 || turn_triangle[t->of+1][0]!=0 || turn_triangle[t->of+2][0]!=3)ExitProcess(792);
    if(turn_lookup(lists,verts+1,5) || turn_lookup(lists,verts,4))ExitProcess(792); /* another's points are not it */
    for(UINT round=0;round<3;++round) {
        BYTE *x=distance_ordered;for(UINT i=0;i<96;++i)x[i]=0;
        for(UINT i=0;i<16;++i)((float *)x)[i]=i%5?0.0f:1.0f;
        *(LitVertex **)(x+0x48)=verts;*(UINT *)(x+0x4c)=9;*(ShadowList **)(x+0x50)=lists;
        board_advert.shown=round==1; /* the advert is drawn from its own only then */
        tl_scratch_made=round<2;
        tl_view.ready=TRUE;tl_jobs=0;queue_own_device=0;queue_owns=queue_owns_made=queue_runs=queue_sprites_used=0;queue_test_made=0;queue_forget_drawn();*(DWORD *)(image+0x8f8dc)=0;
        if(round==2){if(turn_owns(TURN_CYCLE) || turn_owns(TURN_ADVERT))ExitProcess(793);continue;} /* it cannot be had */
        if(!queue_batch(0,1,FALSE) || tl_jobs!=1)ExitProcess(794);
        TlJob *job=tl_job;queue_fill(job,tl_scratch[0]);
        DWORD page=0;UINT seen=0;
        for(const BYTE *p=job->start;p<job->start+job->length;p+=4+p[1]*(UINT)*(const WORD *)(p+2)) {
            UINT n=*(const WORD *)(p+2);
            if(p[0]==8)for(UINT i=0;i<n;++i)if(*(const DWORD *)(p+4+i*8)==1)page=*(const DWORD *)(p+8+i*8);
            if(p[0]==3)for(UINT i=0;i<n;++i) {
                const WORD *q=(const WORD *)(p+4+i*8);const LitVertex *a=(const LitVertex *)job->data+q[0],*b=(const LitVertex *)job->data+q[1];
                UINT which=(UINT)(a->x/3.0f+0.1f);++seen;
                DWORD want=which==0?900u:(which==1 && round==1?910u:505u);
                if(page!=want)ExitProcess(795);
                if(want!=505u && (a->u<-0.001f || a->u>0.001f || a->v<-0.001f || a->v>0.001f || b->u<0.98f || b->u>0.99f))ExitProcess(796); /* at its own corner */
                if(want==505u && (a->u!=verts[which*3].u || a->v!=verts[which*3].v))ExitProcess(796);
            }
        }
        if(seen!=3)ExitProcess(797);
    }
    { /* A logo that goes by: the picture and the bar beside it are one strip, the logo as large on it as the picture. */
        static LitVertex board[7];static ShadowTriangle parts[3];static ShadowList own[32];
        static const float at[7][4]={{-2,1,1,1},{2,1,63,1},{2,-1,63,63},{-2,-1,1,63},{-5,1,12,9},{-2,1,12,9},{-5,-1,12,9}};
        for(UINT i=0;i<7;++i){board[i]=(LitVertex){0};board[i].x=at[i][0];board[i].y=at[i][1];board[i].z=1;board[i].color=0xffffffffu;board[i].u=at[i][2]/256.0f;board[i].v=at[i][3]/256.0f;}
        parts[0]=(ShadowTriangle){0,1,2,9};parts[1]=(ShadowTriangle){0,2,3,9};parts[2]=(ShadowTriangle){4,5,6,9};
        for(UINT s=0;s<32;++s)own[s]=(ShadowList){0};
        own[5].count=3;own[5].triangles=parts;*(const ShadowList **)(object+0x1c)=own;rt_scn_objs[0].verts=board;rt_scn_objs[0].vert_count=7;
        BOOL was_live=board_advert.live;double was_clock=ship_trail_clock;
        tl_scratch_made=TRUE;turn_place[TURN_CYCLE].live=FALSE;board_advert.live=board_advert.logo_goes=TRUE;board_advert.shown=0;ship_trail_clock=1.0;logo_seen=0.9;logo_at=0.25;
        for(UINT i=0;i<2;++i)turn_own(TURN_LOGO,i)->handle=920+i;
        turn_forget();
        if(!turn_owns(TURN_ADVERT))ExitProcess(817);
        logo_frame();if(rt_fabs((float)logo_at-(0.25f+0.1f*LOGO_SPEED))>0.0001f)ExitProcess(825);
        board_advert.shown=1;ship_trail_clock=1.2;logo_frame();if(rt_fabs((float)logo_at-(0.25f+0.1f*LOGO_SPEED))>0.0001f)ExitProcess(826); /* it waits behind the slogan */
        board_advert.shown=0;ship_trail_clock=1.3;logo_frame();if(rt_fabs((float)logo_at-(0.25f+0.2f*LOGO_SPEED))>0.0001f)ExitProcess(827); /* and goes on */
        ship_trail_clock=0.1;logo_frame();if(rt_fabs((float)logo_at-(0.25f+0.2f*LOGO_SPEED))>0.0001f)ExitProcess(828);
        logo_at=0.99;ship_trail_clock=0.2;logo_frame();if(logo_at>=1.0 || logo_at>0.1)ExitProcess(829);
        logo_at=0.4;
        if(logo_boards!=1 || !logo_shown() || !logo_lookup(board) || logo_lookup(board+1))ExitProcess(817);
        const float (*strip)[2]=logo_lookup(board);
        float tile=4.0f/(62.0f/64.0f); /* of it, in the board's own measure */
        for(UINT i=0;i<7;++i)if(rt_fabs(strip[i][0]-(0.5f+board[i].x/tile))>0.002f || rt_fabs(strip[i][1]-(board[i].y>0?1.0f:63.0f)/64.0f)>0.002f)ExitProcess(818);
        for(UINT round=0;round<2;++round) { /* the logo; then the slogan, which stands still on its own page */
            BYTE *x=distance_ordered;for(UINT i=0;i<96;++i)x[i]=0;
            for(UINT i=0;i<16;++i)((float *)x)[i]=i%5?0.0f:1.0f;
            *(LitVertex **)(x+0x48)=board;*(UINT *)(x+0x4c)=7;*(ShadowList **)(x+0x50)=own;board_advert.shown=round;
            tl_view.ready=TRUE;tl_jobs=0;queue_own_device=0;queue_owns=queue_owns_made=queue_runs=queue_sprites_used=0;queue_test_made=0;queue_forget_drawn();*(DWORD *)(image+0x8f8dc)=0;
            if(!queue_batch(0,1,FALSE) || tl_jobs!=1)ExitProcess(819);
            TlJob *job=tl_job;queue_fill(job,tl_scratch[0]);
            DWORD page=0;UINT seen=0;
            for(const BYTE *p=job->start;p<job->start+job->length;p+=4+p[1]*(UINT)*(const WORD *)(p+2)) {
                UINT n=*(const WORD *)(p+2);
                if(p[0]==8)for(UINT i=0;i<n;++i)if(*(const DWORD *)(p+4+i*8)==1)page=*(const DWORD *)(p+8+i*8);
                if(p[0]==3)for(UINT i=0;i<n;++i)for(UINT k=0;k<3;++k) {
                    const LitVertex *a=(const LitVertex *)job->data+((const WORD *)(p+4+i*8))[k];
                    if(page!=(round?910u:920u))ExitProcess(820);
                    ++seen;
                    if(!round && rt_fabs(a->u-(0.5f+a->x/tile+0.4f))>0.002f)ExitProcess(821); /* it has gone by, to the left */
                    if(round && (a->u<-0.01f || a->u>1.01f))ExitProcess(822);
                }
            }
            if(seen!=9)ExitProcess(823);
        }
        board_advert.logo_goes=FALSE;board_advert.shown=0;if(logo_shown())ExitProcess(824);
        board_advert.live=was_live;ship_trail_clock=was_clock;logo_at=logo_seen=0;for(UINT i=0;i<2;++i)turn_own(TURN_LOGO,i)->handle=0;
    }
    for(UINT k=0;k<2;++k){for(UINT i=0;i<2;++i)turn_own(k,i)->handle=0;turn_place[k].live=FALSE;}
    turn_forget();tl_view.ready=FALSE;tl_jobs=0;queue_runs=queue_owns=queue_owns_made=queue_sprites_used=0;queue_own_device=0;queue_forget_drawn();
    copy((BYTE *)rt_scn_objs,(const BYTE *)&keep_object,sizeof(keep_object));rt_scn_obj_count=keep_count;tl_scratch_made=keep_made;scene_light_capture=keep_capture;have_matrices=keep_matrices;shadows_active=keep_shadows;board_advert.shown=keep_shown;
    distance_ordered=keep_ordered;distance_execute=keep_execute;distance_states=keep_states;image[0x519290]=keep_fade;
    for(UINT i=0;i<sizeof(rva)/sizeof(rva[0]);++i)*(DWORD *)(image+rva[i])=kept[i];
    VirtualFree(data,0,MEM_RELEASE);
}
