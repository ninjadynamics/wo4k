/* queue_jobs.c: a batch dealt out and filled draws what the queue says, in the game's order. */
static BYTE queue_test_memory[QUEUE_OWN][16];
static BYTE *queue_test_data;
static UINT queue_test_made,queue_test_locked,queue_test_unlocked,queue_test_fail;
static HRESULT __stdcall queue_test_lock(IDirect3DExecuteBuffer *b,LPD3DEXECUTEBUFFERDESC d) {
    UINT i=(UINT)((BYTE *)b-queue_test_memory[0])/16u;
    ++queue_test_locked;
    if(queue_test_fail && queue_test_locked==queue_test_fail)return E_FAIL;
    d->lpData=queue_test_data+i*(QUEUE_OWN_POINTS*32u+QUEUE_OWN_BYTES);return DD_OK;
}
static HRESULT __stdcall queue_test_unlock(IDirect3DExecuteBuffer *b){(void)b;++queue_test_unlocked;return DD_OK;}
static ULONG __stdcall queue_test_release(IDirect3DExecuteBuffer *b){(void)b;return 0;}
static IDirect3DExecuteBufferVtbl queue_test_vt={.Lock=queue_test_lock,.Unlock=queue_test_unlock,.Release=queue_test_release};
static HRESULT __stdcall queue_test_create(IDirect3DDevice *d,LPD3DEXECUTEBUFFERDESC e,IDirect3DExecuteBuffer **out,IUnknown *u) {
    (void)d;(void)u;
    if(e->dwBufferSize!=QUEUE_OWN_POINTS*32u+QUEUE_OWN_BYTES || queue_test_made>=4)return E_FAIL; /* there is room for four */
    *(IDirect3DExecuteBufferVtbl **)queue_test_memory[queue_test_made]=&queue_test_vt;
    *out=(IDirect3DExecuteBuffer *)queue_test_memory[queue_test_made++];return DD_OK;
}
static UINT queue_test_matrices;
static HRESULT __stdcall queue_test_matrix(IDirect3DDevice *d,D3DMATRIXHANDLE *h){(void)d;*h=100+ ++queue_test_matrices;return DD_OK;}
static HRESULT __stdcall queue_test_set(IDirect3DDevice *d,D3DMATRIXHANDLE h,D3DMATRIX *m){(void)d;(void)h;(void)m;return DD_OK;}
/* (in place of 1c900: each a square, its two triangles after whatever the untextured page's table has) */
static void __cdecl queue_test_sprites(UINT n,const BYTE *list,const BYTE *entry) {
    (void)list;(void)entry;
    UINT *count=(UINT *)(game+0x5e0ed4+22*0x3848);
    for(UINT i=0;i<n;++i) {
        for(UINT k=0;k<4;++k){LitVertex *v=(LitVertex *)(game+0x537490)+i*4+k;v->x=(float)(k&1);v->y=(float)(k>>1);v->z=5;v->reserved=0;v->color=0xff00ff00u;v->specular=0;v->u=v->v=0;}
        for(UINT k=0;k<2;++k){WORD *t=(WORD *)(count+1)+(*count)++*4u;t[0]=(WORD)(i*4);t[1]=(WORD)(i*4+1+k);t[2]=(WORD)(i*4+3-k);t[3]=k?31:1;}
    }
}
typedef struct QueueDrawn { DWORD page,blended; LitVertex v[3]; } QueueDrawn;
static __attribute__((noinline)) void test_queue(BYTE *image) {
    enum { ENTRIES=60, MOST=24000 };
    static IDirect3DDeviceVtbl vt={.CreateExecuteBuffer=queue_test_create,.CreateMatrix=queue_test_matrix,.SetMatrix=queue_test_set};
    static IDirect3DDevice device={&vt};
    static BYTE config[64];
    static const UINT rva[]={0xc8d10,0xc8620,0x517958,0x8f8dc,0x8bba8,0x8ace0,0x631d48,0x8b2d0,0x8c98c,0x53f198,0x53f1d4,0x53f1b0};
    DWORD kept[sizeof(rva)/sizeof(rva[0])],pages[32],*keep_execute=distance_execute,*keep_states=distance_states;BYTE *keep_ordered=distance_ordered;
    BYTE keep_fade=image[0x519290];BOOL keep_matrices=have_matrices,keep_shadows=shadows_active;BYTE keep_stage=tl_stage;
    UINT keep_capture=scene_light_capture;
    for(UINT i=0;i<sizeof(rva)/sizeof(rva[0]);++i)kept[i]=*(DWORD *)(image+rva[i]);
    BYTE *all=(BYTE *)VirtualAlloc(0,4u*(QUEUE_OWN_POINTS*32u+QUEUE_OWN_BYTES)+ENTRIES*96u+4096u+200000u*32u+MOST*2u*8u+MOST*2u*sizeof(QueueDrawn),MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if(!all)ExitProcess(761);
    queue_test_data=all;all+=4u*(QUEUE_OWN_POINTS*32u+QUEUE_OWN_BYTES);
    distance_ordered=all;all+=ENTRIES*96u+2048u;
    distance_execute=(DWORD *)all;distance_states=distance_execute+256;all+=2048u;
    LitVertex *points=(LitVertex *)all;all+=100000u*32u;
    ShadowTriangle *triangles=(ShadowTriangle *)all;all+=MOST*8u;
    QueueDrawn *wanted=(QueueDrawn *)all,*drawn=wanted+MOST;
    static ShadowList lists[ENTRIES][32];
    for(UINT i=0;i<256;++i)distance_execute[i]=i+1u;
    for(UINT i=0;i<32;++i){pages[i]=((DWORD *)(image+0xc7910))[i];((DWORD *)(image+0xc7910))[i]=500+i;}
    *(IDirect3DDevice **)(image+0xc8d10)=&device;*(WORD *)(image+0xc8620)=22;*(BYTE **)(image+0x517958)=config;*(DWORD *)(image+0x8f8dc)=3;*(DWORD *)(image+0x8bba8)=0;
    image[0x519290]=0;scene_light_capture=SCENE_CAPTURE_LIT;shadows_active=FALSE;have_matrices=FALSE;*(DWORD *)(image+0x8c98c)=1;
    tl_rooms();tl_view.ready=TRUE;tl_mirror[0].ready=FALSE;tl_stage=QUEUE_STAGE_SOLID;tl_jobs=0;queue_own_device=0;queue_owns=queue_owns_made=queue_runs=queue_sprites_used=0;queue_forget_drawn();
    DWORD seed=99;UINT point=0,triangle=0,count=0;
    for(UINT e=0;e<ENTRIES;++e) {
        BYTE *x=distance_ordered+e*96;UINT have=e==7?3000u:40u+e%13*9u;
        for(UINT i=0;i<96;++i)x[i]=0;
        for(UINT i=0;i<16;++i)((float *)x)[i]=i%5?0.0f:1.0f+(float)(e%3);
        ((float *)x)[12]=(float)e;
        *(LitVertex **)(x+0x48)=points+point;*(UINT *)(x+0x4c)=have;*(ShadowList **)(x+0x50)=lists[e];
        *(DWORD *)(x+0x54)=e%4==3;if(e%5==2){*(DWORD *)(x+0x58)=1;x[0x5c]=10;x[0x5d]=20;x[0x5e]=30;}
        for(UINT i=0;i<have;++i){LitVertex *v=points+point+i;v->x=(float)i;v->y=(float)e;v->z=1;v->reserved=0;v->color=0xff000000u|i;v->specular=e;v->u=(float)i*0.25f;v->v=0.5f;}
        for(UINT s=0;s<32;++s){lists[e][s].count=0;lists[e][s].triangles=0;}
        for(UINT k=0;k<3;++k){
            UINT s=(e*5+k*9)%23,n=e==7?900u:20u+e%7*5u;
            lists[e][s].count=n;lists[e][s].triangles=triangles+triangle;
            for(UINT i=0;i<n;++i){ShadowTriangle *t=triangles+triangle++;seed=seed*1664525u+1013904223u;t->a=(WORD)((seed>>8)%have);t->b=(WORD)((t->a+1u)%have);t->c=(WORD)((t->a+2u)%have);t->flags=9;}
        }
        point+=have;
    }
    /* What is to be drawn: what is opaque and then what is blended, page by page, entry by entry. */
    for(UINT half=0;half<2;++half)for(UINT s=0;s<23;++s)for(UINT e=0;e<ENTRIES;++e) {
        const BYTE *x=distance_ordered+e*96;const float *m=(const float *)x;
        if((*(DWORD *)(x+0x54)!=0)!=half)continue;
        for(UINT i=0;i<lists[e][s].count;++i) {
            const ShadowTriangle *t=lists[e][s].triangles+i;const WORD q[3]={t->a,t->b,t->c};QueueDrawn *d=wanted+count++;
            d->page=s<22?500+s:0;d->blended=half;
            for(UINT k=0;k<3;++k){const LitVertex *v=*(LitVertex **)(x+0x48)+q[k];copy((BYTE *)&d->v[k],(const BYTE *)v,32);d->v[k].x=v->x*m[0]+m[12];d->v[k].y=v->y*m[5];d->v[k].z=v->z*m[10];if(*(DWORD *)(x+0x58))d->v[k].color=(v->color&0xff000000u)|0x0a141eu;}
        }
    }
    if(count<4000 || count>MOST)ExitProcess(761);
    if(!queue_batch(0,ENTRIES,TRUE))ExitProcess(762);
    if(tl_jobs<2 || *(UINT *)(image+0x8f8dc)!=3+tl_jobs || queue_test_matrices!=3 || queue_owns!=tl_jobs)ExitProcess(763);
    UINT seen=0;DWORD page=77,blended=77;
    for(UINT j=0;j<tl_jobs;++j) {
        TlJob *job=tl_job+j;
        if(!job->own || job->index!=3+j || distance_states[3+j] || queue_drawn[3+j]!=job->buffer || !job->how.grouped)ExitProcess(764);
        queue_fill(job,tl_scratch[j%TL_AT_ONCE]);
        if(job->count>QUEUE_POINTS || job->length>QUEUE_OWN_BYTES-4u || job->op[0]!=9 || *(DWORD *)(job->start)!=0x00030806u)ExitProcess(765);
        for(const BYTE *p=job->start;p<job->start+job->length;p+=4+p[1]*(UINT)*(const WORD *)(p+2)) {
            UINT n=*(const WORD *)(p+2);
            if(p[0]==8)for(UINT i=0;i<n;++i){DWORD s=*(const DWORD *)(p+4+i*8),value=*(const DWORD *)(p+8+i*8);if(s==1)page=value;if(s==27)blended=value;}
            if(p[0]==3)for(UINT i=0;i<n;++i) {
                const WORD *t=(const WORD *)(p+4+i*8);QueueDrawn *d=drawn+seen++;
                if(seen>count || t[3]!=0x700)ExitProcess(766);
                d->page=page;d->blended=blended;
                for(UINT k=0;k<3;++k){if(t[k]>=job->count)ExitProcess(766);copy((BYTE *)&d->v[k],job->data+t[k]*32u,32);}
            }
        }
    }
    if(seen!=count || blended!=1 || !equal((const BYTE *)drawn,(const BYTE *)wanted,count*sizeof(*wanted)))ExitProcess(767);
    /* An entry's sprites are its own alone: what others left in the table they are made in is not drawn with them. */
    {
        BYTE code[5];UINT *table=(UINT *)(image+0x5e0ed4+22*0x3848),table_was=*table,made_was=*(UINT *)(image+0x631d4c);
        copy(code,image+0x1c900,5);
        image[0x1c900]=0xe9;*(DWORD *)(image+0x1c901)=(DWORD)(UINT_PTR)queue_test_sprites-(DWORD)(UINT_PTR)(image+0x1c905);
        UINT jobs=tl_jobs,index=*(UINT *)(image+0x8f8dc);
        BYTE x[96];copy(x,distance_ordered,96);
        for(UINT i=0x40;i<96;++i)distance_ordered[i]=0;
        *(UINT *)(distance_ordered+0x40)=2;
        *table=30;for(UINT i=0;i<120;++i)((WORD *)(table+1))[i]=(WORD)i;
        if(!queue_batch(0,1,FALSE) || tl_jobs!=jobs+1)ExitProcess(773);
        TlJob *job=tl_job+jobs;
        queue_fill(job,tl_scratch[0]);
        UINT squares=0;
        for(const BYTE *p=job->start;p<job->start+job->length;p+=4+p[1]*(UINT)*(const WORD *)(p+2))if(p[0]==3)squares+=*(const WORD *)(p+2);
        if(squares!=4 || job->count!=8 || *table)ExitProcess(774);
        copy(distance_ordered,x,96);copy(image+0x1c900,code,5);*table=table_was;*(UINT *)(image+0x631d4c)=made_was;
        tl_jobs=jobs;*(UINT *)(image+0x8f8dc)=index;
    }
    /* It is the game's when it cannot be had: a buffer that cannot be locked, no room, a fade of the game's own. */
    UINT jobs=tl_jobs,runs=queue_runs,owns=queue_owns,index=*(UINT *)(image+0x8f8dc);
    queue_test_fail=queue_test_locked+2u;queue_test_unlocked=0;queue_owns=0;
    if(queue_batch(0,ENTRIES,TRUE) || queue_test_unlocked!=1 || tl_jobs!=jobs || queue_runs!=runs || queue_owns || *(UINT *)(image+0x8f8dc)!=index)ExitProcess(768);
    queue_test_fail=0;queue_owns=owns;
    image[0x519290]=1;*(DWORD *)(image+0x8ace0)=0;if(queue_batch(0,ENTRIES,TRUE))ExitProcess(769);image[0x519290]=0;
    *(DWORD *)(image+0x8bba8)=200;if(queue_batch(0,ENTRIES,TRUE))ExitProcess(769);*(DWORD *)(image+0x8bba8)=0;
    tl_view.ready=FALSE;if(queue_batch(0,ENTRIES,TRUE))ExitProcess(769);
    *(UINT *)(image+0x8f8dc)=DISTANCE_EXECUTE_CAPACITY-1u;tl_view.ready=TRUE;queue_owns=0;if(queue_batch(0,ENTRIES,TRUE) || queue_owns)ExitProcess(769);
    tl_view.ready=FALSE;tl_jobs=0;queue_runs=queue_owns=queue_owns_made=queue_sprites_used=0;queue_own_device=0;queue_forget_drawn();
    for(UINT i=0;i<32;++i)((DWORD *)(image+0xc7910))[i]=pages[i];
    for(UINT i=0;i<sizeof(rva)/sizeof(rva[0]);++i)*(DWORD *)(image+rva[i])=kept[i];
    image[0x519290]=keep_fade;scene_light_capture=keep_capture;shadows_active=keep_shadows;have_matrices=keep_matrices;tl_stage=keep_stage;
    distance_execute=keep_execute;distance_states=keep_states;distance_ordered=keep_ordered;
    VirtualFree(queue_test_data,0,MEM_RELEASE);
}
