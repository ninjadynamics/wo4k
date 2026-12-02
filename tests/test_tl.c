/* tl_patch.c: points put on the screen here. */
static UINT tl_test_list(BYTE *in,const WORD (*t)[4],UINT n) { /* a state, the points, a list, a state, a list of the same turned round */
    UINT w=0;
    in[w]=8;in[w+1]=8;*(WORD *)(in+w+2)=1;*(DWORD *)(in+w+4)=22;*(DWORD *)(in+w+8)=1;w+=12;
    in[w]=9;in[w+1]=16;*(WORD *)(in+w+2)=1;for(UINT i=0;i<16;++i)in[w+4+i]=7;w+=20;
    in[w]=3;in[w+1]=8;*(WORD *)(in+w+2)=(WORD)n;copy(in+w+4,(const BYTE *)t,n*8);w+=4+n*8;
    in[w]=8;in[w+1]=8;*(WORD *)(in+w+2)=1;*(DWORD *)(in+w+4)=14;*(DWORD *)(in+w+8)=0;w+=12;
    return w;
}
static UINT tl_test_unlocked,tl_test_set;static BYTE tl_test_memory[8192];
static HRESULT __stdcall tl_test_unlock(IDirect3DExecuteBuffer *b){(void)b;++tl_test_unlocked;return DD_OK;}
static HRESULT __stdcall tl_test_data(IDirect3DExecuteBuffer *b,LPD3DEXECUTEDATA d){(void)b;if(!d->dwVertexCount || !d->dwInstructionLength)ExitProcess(753);++tl_test_set;return DD_OK;}
static HRESULT __stdcall tl_test_lock(IDirect3DExecuteBuffer *b,LPD3DEXECUTEBUFFERDESC d){(void)b;d->lpData=tl_test_memory;return DD_OK;}
static IDirect3DExecuteBufferVtbl tl_test_vt;static IDirect3DExecuteBuffer tl_test_made={&tl_test_vt};
static HRESULT __stdcall tl_test_create(IDirect3DDevice *d,LPD3DEXECUTEBUFFERDESC e,IDirect3DExecuteBuffer **out,IUnknown *u){(void)d;(void)u;if(e->dwBufferSize!=QUEUE_OWN_POINTS*32u+QUEUE_OWN_BYTES)ExitProcess(753);tl_test_vt.Lock=tl_test_lock;tl_test_vt.Unlock=tl_test_unlock;tl_test_vt.SetExecuteData=tl_test_data;*out=&tl_test_made;return DD_OK;}
static void tl_test_finish(UINT i,void *arg) {UINT which;(void)arg;tl_take(&which);tl_finish_by(tl_job+i,tl_scratch[which]);InterlockedExchange(tl_taken+which,0);}
static BOOL tl_test_defer(BYTE *image,BYTE *data,BYTE *start,UINT size) {
    Finishing f={data,start,*(BYTE **)(image+0x631d54),size,*(UINT *)(image+0x631d50)};FinishHow how={0};
    return tl_defer(&f,&how);
}
static __attribute__((noinline)) void test_tl(BYTE *image) {
    static LitVertex v[64];static BYTE in[2048];
    static const float view[16]={27.2f,0,0,0,0,-32,0,0,0,0,48,0,0,0,0,1},projection[16]={0.6618f,0,0,0,0,1,0,0,0,0,1.0007f,1,0,0,-2.0013f,0};
    TlView s={{0},0,0,0,0,0,0,0,FALSE};D3DVIEWPORT p={0};
    p.dwWidth=640;p.dwHeight=480;p.dvScaleX=640;p.dvScaleY=480;p.dvMaxZ=1;
    if(!tl_screen(&s,&p) || s.cx!=320 || s.cy!=240 || s.wide!=0.5f)ExitProcess(734);
    {D3DVIEWPORT bad=p;TlView b;bad.dvMaxZ=0.5f;if(tl_screen(&b,&bad))ExitProcess(734);}
    tl_matrix(&s,view,projection);s.guard=TL_GUARD;
    for(UINT i=0;i<64;++i){for(UINT k=0;k<8;++k)((DWORD *)(v+i))[k]=0;v[i].color=0xff000000u|i*0x010203u;v[i].specular=i*0x030201u;v[i].u=(float)i;v[i].v=(float)(2*i);v[i].reserved=0x574f0000u|i;}
    /* 0..2 in sight; 3..5 off to the left; 6..8 one of them behind the eye; 9..11 reach far off to the right */
    static const float at[12][3]={{0,0,1},{0.1f,0,1},{0,0.1f,1.5f}, {-9,0,1},{-8,0.1f,1},{-9,0.2f,1.2f}, {0,0,1},{0.2f,0.1f,1},{0.1f,-0.1f,-0.5f}, {0,0,1},{900,0,1},{0,0.2f,1}};
    for(UINT i=0;i<12;++i){v[i].x=at[i][0];v[i].y=at[i][1];v[i].z=at[i][2];}
    static const WORD list[5][4]={{0,1,2,1},{3,4,5,2},{6,7,8,3},{9,10,11,4},{2,1,0,5}};
    UINT length=tl_test_list(in,list,5),n,bytes,where;
    if(!tl_make(tl_work,&s,v,12,in,length,64,sizeof(in),&n,&bytes,&where))ExitProcess(735);
    const BYTE *o=tl_work->in;
    if(where!=12 || o[0]!=8 || o[where]!=9 || o[where+20]!=3)ExitProcess(736);
    UINT tris=*(const WORD *)(o+where+22);const WORD *t=(const WORD *)(o+where+24);
    if(o[where+24+tris*8]!=8 || bytes!=where+24+tris*8+12)ExitProcess(736); /* what follows is there, and whole */
    /* The first as it is, where Direct3D would have it; the second gone, with its points; the last shares the first's. */
    if(t[0]!=0 || t[1]!=1 || t[2]!=2 || t[3]!=1 || t[(tris-1)*4]!=2 || t[(tris-1)*4+1]!=1 || t[(tris-1)*4+2]!=0 || t[(tris-1)*4+3]!=5)ExitProcess(737);
    for(UINT i=0;i<3;++i){
        float w=48*at[i][2],x=320+27.2f*0.6618f*at[i][0]/w*640,y=240+32*at[i][1]/w*480,z=(w*1.0007f-2.0013f)/w;
        const TlPoint *q=tl_work->out+i;
        if(rt_fabs(q->x-x)>0.01f || rt_fabs(q->y-y)>0.01f || rt_fabs(q->z-z)>1e-5f || rt_fabs(q->rhw*w-1)>1e-5f || q->color!=v[i].color || q->specular!=v[i].specular || q->u!=v[i].u || q->v!=v[i].v)ExitProcess(738);
    }
    BOOL second=FALSE;UINT third=0,fourth=0;
    for(UINT i=0;i<tris;++i){
        second|=t[i*4+3]==2;third+=t[i*4+3]==3;fourth+=t[i*4+3]==4;
        for(UINT e=0;e<3;++e){
            if(t[i*4+e]>=n)ExitProcess(739);
            const TlPoint *q=tl_work->out+t[i*4+e];
            if(q->z<-1e-5f || q->z>1.0001f || q->rhw<=0 || q->x<320-320*TL_GUARD-1 || q->x>320+320*TL_GUARD+1 || q->y<240-240*TL_GUARD-1 || q->y>240+240*TL_GUARD+1)ExitProcess(739); /* in front, and within bounds */
            if(t[i*4+3]==3 && (q->u<6 || q->u>8.0001f || rt_fabs(q->v-2*q->u)>0.01f))ExitProcess(740);
        }
    }
    if(second || third!=2 || !fourth || fourth>3)ExitProcess(741); /* cut at the near plane: four corners; at the guard */
    /* To the edge itself, where there is nothing beside it. */
    s.guard=1;
    if(!tl_make(tl_work,&s,v,12,in,length,64,sizeof(in),&n,&bytes,&where))ExitProcess(742);
    for(UINT i=0;i<n;++i)if(tl_work->out[i].x<-0.01f || tl_work->out[i].x>640.01f || tl_work->out[i].y<-0.01f || tl_work->out[i].y>480.01f)ExitProcess(742);
    s.guard=TL_GUARD;
    /* No room, or what it does not know: not at all. */
    if(tl_make(tl_work,&s,v,12,in,length,4,sizeof(in),&n,&bytes,&where) || tl_make(tl_work,&s,v,12,in,length,64,60,&n,&bytes,&where) || tl_make(tl_work,&s,v,2,in,length,64,sizeof(in),&n,&bytes,&where) || tl_make(tl_work,&s,v,12,in,length-3,64,sizeof(in),&n,&bytes,&where))ExitProcess(743);
    /* In the game's buffers: left open, then all at once, and closed in their order. */
    static BYTE buffer[6][4096];static IDirect3DExecuteBufferVtbl bt;static IDirect3DExecuteBuffer fake[6];
    bt.Unlock=tl_test_unlock;bt.SetExecuteData=tl_test_data;
    BYTE *kept[2];static const UINT at_rva[2]={0x631d54,0x63f820};for(UINT i=0;i<2;++i)kept[i]=*(BYTE **)(image+at_rva[i]);
    DWORD kept_n=*(DWORD *)(image+0x631d50),kept_index=*(DWORD *)(image+0x8f8dc),kept_on=*(DWORD *)(image+0x631d48),*keep_states=distance_states,*keep_execute=distance_execute;
    tl_rooms();if(!tl_scratch_made)ExitProcess(755);
    { /* Each thread its own, in the first slots there are and in the others. */
        DWORD was=scratch_slot,slot=was;
        for(UINT i=0;i<2;++i) {
            if(i)while(slot<64 && slot!=TLS_OUT_OF_INDEXES)slot=TlsAlloc();
            if(slot==TLS_OUT_OF_INDEXES || !scratch_in(slot) || scratch_more!=(slot>=64) || scratch()!=&scratch_own)ExitProcess(772);
            scratch_use(tl_scratch[1]);if(scratch()!=tl_scratch[1] || vertex_kind!=tl_scratch[1]->kind)ExitProcess(772);
            scratch_use(0);if(scratch()!=&scratch_own)ExitProcess(772);
        }
        if(scratch_in(64+1024) || scratch_in(TLS_OUT_OF_INDEXES))ExitProcess(772);
        /* the rest is done in one of the others, as the game does it */
        scratch_in(slot);(void)was;
    }
    static DWORD states[256],execute[256];distance_states=states;distance_execute=execute;
    for(UINT i=0;i<6;++i){fake[i].lpVtbl=&bt;execute[i]=(DWORD)(UINT_PTR)(fake+i);states[i]=9;}
    *(UINT *)(image+0x8f8dc)=0;*(DWORD *)(image+0x631d48)=1;tl_jobs=tl_drawns=0;tl_test_unlocked=tl_test_set=0;
    copy((BYTE *)&tl_view,(const BYTE *)&s,sizeof(s));tl_view.ready=TRUE;tl_mirror[0].ready=tl_mirror[1].ready=FALSE;tl_stage=QUEUE_STAGE_TRACK;
    static const WORD gone[1][4]={{3,4,5,2}};
    for(UINT b=0;b<6;++b){ /* 0 1 4: as they should be; 2: nothing to be seen; 3: one whose list is wrong; 5: not while it is ready */
        BYTE *start=buffer[b]+64*32;UINT n2=b==2?tl_test_list(start,gone,1):tl_test_list(start,list,5);
        copy(buffer[b],(const BYTE *)v,12*32);
        if(b==3)*(WORD *)(start+36)=50; /* a point there is not */
        *(BYTE **)(image+0x631d54)=start+n2;*(BYTE **)(image+0x63f820)=start+12;*(UINT *)(image+0x631d50)=12;
        if(b==5)tl_view.ready=FALSE;
        if(tl_test_defer(image,buffer[b],start,4096)!=(b<5))ExitProcess(744);
        if(b==5)tl_view.ready=TRUE;
        if(*(UINT *)(image+0x8f8dc)!=(b<5?b+1:5) || (b<5 && states[b]) || ((LitVertex *)buffer[b])[1].x!=v[1].x)ExitProcess(745);
    }
    *(UINT *)(image+0x631d50)=100;if(tl_test_defer(image,buffer[5],buffer[5]+64*32,4096))ExitProcess(745);
    if(tl_jobs!=5 || tl_test_unlocked)ExitProcess(746);
    tl_flush();
    if(tl_jobs || tl_test_unlocked!=5 || tl_test_set!=4 || tl_view.ready)ExitProcess(746); /* the empty one is not set */
    if(states[0]!=D3DEXECUTE_UNCLIPPED || states[1]!=D3DEXECUTE_UNCLIPPED || states[4]!=D3DEXECUTE_UNCLIPPED || states[2] || states[3]!=D3DEXECUTE_CLIPPED)ExitProcess(747);
    for(UINT b=0;b<5;++b){
        BYTE *start=buffer[b]+64*32;
        if(start[12]!=9 || *(DWORD *)(start+16)!=(DWORD)(b==3?D3DPROCESSVERTICES_TRANSFORM:D3DPROCESSVERTICES_COPY) || (b==3 && *(DWORD *)(start+24)!=12))ExitProcess(748);
        if(b!=2 && b!=3 && rt_fabs(((TlPoint *)buffer[b])[0].x-320)>0.01f)ExitProcess(748);
        if(b==3 && ((LitVertex *)buffer[b])[1].x!=v[1].x)ExitProcess(748);
    }
    /* The same however many were at it. */
    for(UINT b=0;b<2;++b)for(UINT i=0;i<n*32;++i)if(buffer[0][i]!=buffer[4][i])ExitProcess(749);
    /* All kinds of vertices, many buffers: what their finishing makes of them is what it makes
     * of each on the game's own thread. */
    {
        enum { MANY=96 };
        static const DWORD tags[]={0,TRAIL_VERTEX_TAG,SPRITE_VERTEX_TAG,PS1_ADD_VERTEX_TAG,SHIP_METAL_TAG,SHIP_GLEAM_TAG,TRACK_GLEAM_TAG,RT_BAKED_SHADE_TAG,RT_OVER_SUN_TAG,TRACK_MIRROR_TAG,TRACK_CLOUD_TAG,SCENE_LIGHT_TAG};
        BYTE *many=(BYTE *)VirtualAlloc(0,MANY*2*8192,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
        static IDirect3DExecuteBuffer each[MANY];static Finishing alone[MANY];
        if(!many)ExitProcess(756);
        DWORD seed=77;static TlView none;copy((BYTE *)&none,(const BYTE *)&s,sizeof(s));
        *(UINT *)(image+0x8f8dc)=0;tl_view.ready=TRUE;tl_stage=QUEUE_STAGE_TRACK;
        for(UINT b=0;b<MANY;++b) {
            BYTE *data=many+b*16384,*start=data+120*32;each[b].lpVtbl=&bt;execute[b]=(DWORD)(UINT_PTR)(each+b);
            LitVertex *q=(LitVertex *)data;UINT points=30+b%31*3;
            for(UINT i=0;i<points;++i) {
                seed=seed*1664525u+1013904223u;
                q[i]=v[i%12];q[i].x+=(float)(seed>>8&15)*0.01f;q[i].color=seed|0xff000000u;
                q[i].reserved=tags[(seed>>(i%3?20:12)&255)%(sizeof(tags)/sizeof(tags[0]))];
                if(i%3)q[i].reserved=q[i-i%3].reserved; /* a triangle is of one */
            }
            BYTE *p=start+12;*(DWORD *)start=0x00010808;*(DWORD *)(start+4)=14;*(DWORD *)(start+8)=1;
            p[0]=9;p[1]=16;*(WORD *)(p+2)=1;for(UINT i=4;i<20;++i)p[i]=0;
            p+=20;
            for(UINT run=0;run<3;++run) {
                p[0]=8;p[1]=8;*(WORD *)(p+2)=1;*(DWORD *)(p+4)=1;*(DWORD *)(p+8)=run+5;p+=12;
                UINT have=points/9;p[0]=3;p[1]=8;*(WORD *)(p+2)=(WORD)have;p+=4;
                for(UINT i=0;i<have;++i,p+=8){((WORD *)p)[0]=(WORD)((run*have+i)*3);((WORD *)p)[1]=(WORD)((run*have+i)*3+1);((WORD *)p)[2]=(WORD)((run*have+i)*3+2);((WORD *)p)[3]=0x700;}
            }
            copy(data+8192,data,8192);
            Finishing f={data+8192,data+8192+120*32,data+8192+(p-data),8192,points};FinishHow how={0,0,FALSE,b%5==4,b%2==0};
            finish_chain(&f,&how);alone[b]=f;
            *(BYTE **)(image+0x631d54)=p;*(BYTE **)(image+0x63f820)=start+12;*(UINT *)(image+0x631d50)=points;
            Finishing g={data,start,p,8192,points};
            if(!tl_defer(&g,&how))ExitProcess(757);
        }
        work_run_by(TL_AT_ONCE,tl_test_finish,0,tl_jobs,1);
        for(UINT b=0;b<MANY;++b) {
            const TlJob *j=tl_job+b;const BYTE *data=many+b*16384;
            if(j->count!=alone[b].count || j->length!=(UINT)(alone[b].end-alone[b].start))ExitProcess(758);
            for(UINT i=0;i<j->count*32;++i)if(data[i]!=data[8192+i])ExitProcess(759);
            for(UINT i=0;i<j->length;++i)if(j->start[i]!=alone[b].start[i])ExitProcess(760);
        }
        tl_jobs=0;tl_view.ready=FALSE;copy((BYTE *)&tl_view,(const BYTE *)&none,sizeof(none));*(UINT *)(image+0x8f8dc)=0;
        for(UINT i=0;i<6;++i)execute[i]=(DWORD)(UINT_PTR)(fake+i);
        VirtualFree(many,0,MEM_RELEASE);
    }
    /* For the water: one of its own after the game's; what failed, by the matrices; what it does not show, nothing. */
    tl_view.ready=TRUE;copy((BYTE *)tl_mirror,(const BYTE *)&s,sizeof(s));tl_mirror[0].ready=TRUE;copy((BYTE *)(tl_mirror+1),(const BYTE *)tl_mirror,sizeof(s));
    static IDirect3DDeviceVtbl dt;static IDirect3DDevice dev={&dt};dt.CreateExecuteBuffer=tl_test_create;IDirect3DDevice *old_dev=*(IDirect3DDevice **)(image+0xc8d10);DWORD old_size=*(DWORD *)(image+0xc8610);
    *(IDirect3DDevice **)(image+0xc8d10)=&dev;*(DWORD *)(image+0xc8610)=4096;tl_buffers=tl_buffers_made=0;tl_buffer_device=&dev;
    *(UINT *)(image+0x8f8dc)=0;
    for(UINT b=0;b<4;++b){
        BYTE *start=buffer[b]+64*32;UINT n2=b==2?tl_test_list(start,gone,1):tl_test_list(start,list,5);
        copy(buffer[b],(const BYTE *)v,12*32);
        if(b==3)*(WORD *)(start+36)=50;
        *(BYTE **)(image+0x631d54)=start+n2;*(BYTE **)(image+0x63f820)=start+12;*(UINT *)(image+0x631d50)=12;
        tl_stage=b==1?QUEUE_STAGE_TRACK:QUEUE_STAGE_SOLID; /* (the road is not in it) */
        if(!tl_test_defer(image,buffer[b],start,4096))ExitProcess(750);
    }
    tl_flush();
    if(tl_drawns!=2 || !tl_drawn[0].own || tl_drawn[0].flags!=D3DEXECUTE_UNCLIPPED || tl_drawn[0].buffer!=&tl_test_made || tl_drawn[1].own || tl_drawn[1].buffer!=fake+3 || tl_drawn[1].flags!=D3DEXECUTE_CLIPPED)ExitProcess(751);
    if(((TlPoint *)tl_test_memory)[0].rhw<=0)ExitProcess(752);
    tl_buffers=tl_buffers_made=tl_drawns=0;tl_buffer_device=0;tl_mirror[0].ready=tl_mirror[1].ready=FALSE;
    *(IDirect3DDevice **)(image+0xc8d10)=old_dev;*(DWORD *)(image+0xc8610)=old_size;
    distance_states=keep_states;distance_execute=keep_execute;*(DWORD *)(image+0x631d48)=kept_on;
    tl_view.ready=FALSE;tl_stage=0xff;
    for(UINT i=0;i<2;++i)*(BYTE **)(image+at_rva[i])=kept[i];
    *(DWORD *)(image+0x631d50)=kept_n;*(DWORD *)(image+0x8f8dc)=kept_index;
}
