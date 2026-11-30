/* Included by render_patch.c. Full-scene drawing, always on. Uses original
 * track tessellation and D3D submission.
 * Larger frame storage plus bounded native batches replace visibility limits.
 */
#include "build/render_refs.h"
#define DISTANCE_QUEUE_CAPACITY 4096
#define DISTANCE_EXECUTE_CAPACITY 256
typedef void (__cdecl *FrameFn)(void);
typedef void (__cdecl *TrackFn)(BYTE *);
static TrackFn old_new_track,old_all_track;
static FrameFn old_render_queue,old_release_matrices;
static BYTE *distance_queue,*distance_primitives;
static BYTE *distance_ordered;
static BYTE distance_stage[DISTANCE_QUEUE_CAPACITY],distance_side[DISTANCE_QUEUE_CAPACITY]; /* what each entry of the queue is; those beside the road */
static int distance_track[2]; /* the track's: from, to */
/* The frame's batches, as they will be executed: what they are, the matrices they are drawn
 * by, and their buffers (track_puddles.c draws them again, mirrored). */
typedef struct QueueBatch { BYTE stage; DWORD view,projection; UINT first,last; } QueueBatch;
static QueueBatch queue_batch[96];
static UINT queue_batches;
static DWORD *distance_execute,*distance_states;
static DWORD retained_matrices[DISTANCE_QUEUE_CAPACITY*3];
static UINT retained_count;
static BOOL have_matrices;
static DWORD distance_batches,distance_sections;
static DWORD track_sections_last,track_faces_last,track_vertices_last,track_incomplete_last;

static UINT queue_batch_count(void) {return queue_batches<=sizeof(queue_batch)/sizeof(queue_batch[0])?queue_batches:0;}
static void queue_batch_clear(void) {queue_batches=0;}
static void queue_batch_at(UINT i,UINT *stage,DWORD *matrix,UINT *first,UINT *last) {
    const QueueBatch *b=queue_batch+i;
    *stage=b->stage;matrix[0]=b->view;matrix[1]=b->projection;*first=b->first;*last=b->last;
}
static void queue_buffer_at(UINT k,DWORD *buffer,DWORD *flags) {
    *buffer=k<DISTANCE_EXECUTE_CAPACITY?distance_execute[k]:0;*flags=k<DISTANCE_EXECUTE_CAPACITY?distance_states[k]:0;
}
static void queue_beside(int at) {if(at>=0 && at<DISTANCE_QUEUE_CAPACITY)distance_side[at]=1;}
static BOOL valid_refs(const OperandRef *refs,UINT n) {
    for(UINT i=0;i<n;++i)if(*(UINT *)(game+refs[i].rva)!=refs[i].expected)return FALSE;
    return TRUE;
}
static BOOL write_operand(UINT rva,UINT value) {
    DWORD old,ignored;
    if(!VirtualProtect(game+rva,4,PAGE_EXECUTE_READWRITE,&old))return FALSE;
    *(UINT *)(game+rva)=value;
    VirtualProtect(game+rva,4,old,&ignored);
    return TRUE;
}
static BOOL relocate_refs(const OperandRef *refs,UINT n,BYTE *base) {
    for(UINT i=0;i<n;++i)
        if(!write_operand(refs[i].rva,(UINT)(base+refs[i].offset)))return FALSE;
    return TRUE;
}
static void restore_refs(const OperandRef *refs,UINT n) {
    for(UINT i=0;i<n;++i)write_operand(refs[i].rva,refs[i].expected);
}

static void draw_complete_track(BYTE *camera) {
    scene_light_prepare_frame();
    rt_begin_track_frame();
    for(UINT i=0;i<DISTANCE_QUEUE_CAPACITY;++i)distance_side[i]=0;
    distance_track[0]=distance_track[1]=*(int *)(game+0x53f19c);
    BYTE *track=*(BYTE **)(game+0x65f794);
    typedef BYTE *(__cdecl *DrawFn)(BYTE *,BYTE *,SHORT);
    DrawFn draw=(DrawFn)(game+0x1d2a0);
    FrameFn next=(FrameFn)(game+0x1d290);
    next();
    if(!track)return;
    int count=*(int *)(track+8);
    BYTE *sections=*(BYTE **)(track+0x14),*skeleton=*(BYTE **)camera;
    track_sections_last=track_faces_last=track_vertices_last=track_incomplete_last=0;
    backdrop_count=0;
    /* One section per native call keeps temporary per-texture face buckets
     * bounded, including long tracks. Every face that can show is submitted. */
    view_track_begin(track);
    view_cull_begin(skeleton);
    for(int i=0;i<count;++i) {
        if(view_misses_section((UINT)i))continue;
        int before=*(int *)(game+0x53f19c);
        draw(sections+i*156,skeleton,1);
        int after=*(int *)(game+0x53f19c);
        UINT face_start=*(WORD *)(sections+i*156+0x8e);
        UINT faces=*(WORD *)(sections+i*156+0x90);
        if(before>=0 && after==before+1 && after<=DISTANCE_QUEUE_CAPACITY) {
            UINT vertices=*(UINT *)(render_entries+before*96+0x4c);
            track_vertices_last+=vertices;
            if(vertices==faces*4) {
                ++track_sections_last;track_faces_last+=faces;
                rt_subdivide_track_entry(render_entries+before*96,face_start,faces);
            }
            else ++track_incomplete_last;
        } else ++track_incomplete_last;
        ++distance_sections;
    }
    puddle_rain();
    distance_track[1]=*(int *)(game+0x53f19c);
}
static void __cdecl new_track(BYTE *camera) {
    scene_level_loading=FALSE;
    if(distance_active)draw_complete_track(camera);else old_new_track(camera);
}
static void __cdecl all_track(BYTE *camera) {
    scene_level_loading=FALSE;
    if(distance_active)draw_complete_track(camera);else old_all_track(camera);
}

/* Independent limits in the preserved native renderer: 7000 source vertices,
 * 1800 triangles in EACH texture/blend bucket, 1800 temporary billboard tris.
 * Count both opaque/translucent together, conservatively, before appending.
 */
static BOOL entry_budget(const BYTE *entry,UINT *vertices,UINT *triangles) {
    int count=*(const int *)(entry+0x4c),quads=*(const int *)(entry+0x40);
    const BYTE *lists=*(const BYTE *const *)(entry+0x50);
    const BYTE *sprites=*(const BYTE *const *)(entry+0x44);
    UINT sets=*(WORD *)(game+0xc8620)+1;
    if(count<0 || quads<0 || sets>32)return FALSE;
    *vertices=(UINT)count+(UINT)quads*4;
    for(UINT j=0;j<32;++j)triangles[j]=0;
    for(UINT j=0;j<sets;++j) {
        if(lists)triangles[j]=*(const UINT *)(lists+j*8);
    }
    for(int j=0;j<quads;++j) {
        UINT set=*(const UINT *)(sprites+j*32+8);
        if(set>=sets)return FALSE;
        triangles[set]+=2;
        if(*(const WORD *)(sprites+j*32+6)==0x5752)*vertices+=4;
    }
    return TRUE;
}
static void retain_current_matrices(void) {
    if(!have_matrices)return;
    retained_matrices[retained_count++]=*(DWORD *)(game+0x53f198);
    retained_matrices[retained_count++]=*(DWORD *)(game+0x53f1d4);
    retained_matrices[retained_count++]=*(DWORD *)(game+0x53f1b0);
}
static UINT render_stage(const BYTE *entry) {
    const void *vertices=*(const void *const *)(entry+0x48);
    if(backdrop_count && (vertices==backdrop_vertices || vertices==backdrop_flash))return 0;
    if((ship_metal_owns(vertices) || track_metal_owns(vertices)) && *(UINT *)(entry+0x54))return 2; /* on the finished hulls and track, under the effects */
    if(*(UINT *)(entry+0x54))return 3;
    UINT count=*(UINT *)(entry+0x40);const BYTE *sprites=*(const BYTE *const *)(entry+0x44);
    if(sprites && count<=32)for(UINT i=0;i<count;++i){
        WORD tag=*(const WORD *)(sprites+i*32+6);if(tag==0x5751 || tag==0x5752)return 3;
    }
    if(shadows_active && vertices==shadow_vertices)return 2;
    return 1;
}
/* In the order they are drawn. The water lies on the track, under what stands over it. */
static UINT queue_stage(UINT i,const BYTE *entry) {
    UINT stage=render_stage(entry);
    BOOL track=(int)i>=distance_track[0] && (int)i<distance_track[1];
    const BYTE *vertices=*(const BYTE *const *)(entry+0x48);
    if(stage==0)return QUEUE_STAGE_SKY;
    if(stage==3)return QUEUE_STAGE_EFFECTS;
    if(stage==2) {
        DWORD tag=vertices?*(const DWORD *)(vertices+12):0;
        if(tag==PUDDLE_TAG || tag==PUDDLE_FRAME_TAG || tag==RING_TAG)return QUEUE_STAGE_WATER;
        return track || vertices==(const BYTE *)shadow_vertices?QUEUE_STAGE_ON_TRACK:QUEUE_STAGE_ON_HULLS;
    }
    if(track && !distance_side[i])return QUEUE_STAGE_TRACK;
    return water_shows(entry)?QUEUE_STAGE_SOLID:QUEUE_STAGE_UNSEEN;
}
static void order_render_effects(UINT total) {
    static BYTE kind[DISTANCE_QUEUE_CAPACITY];
    UINT output=0;
    for(UINT i=0;i<total;++i)kind[i]=(BYTE)queue_stage(i,distance_queue+i*96);
    for(UINT stage=0;stage<QUEUE_STAGES;++stage)for(UINT i=0;i<total;++i)
        if(kind[i]==stage) {
            copy(distance_ordered+output*96,distance_queue+i*96,96);distance_stage[output]=(BYTE)stage;++output;
        }
    copy(distance_queue,distance_ordered,total*96);
    distance_track[0]=distance_track[1]=0;
}
static void __cdecl render_queue(void) {
    if(!distance_active) {old_render_queue();return;}
    UINT total=*(UINT *)(game+0x53f19c),start=0;
    BOOL ordered=(exhaust_active || sprites_active) && total<=DISTANCE_QUEUE_CAPACITY;
    if(ordered)order_render_effects(total);
    DWORD fade_before=*(DWORD *)(game+0x8b2d0);
    if(!total) {
        retain_current_matrices();old_render_queue();have_matrices=TRUE;return;
    }
    while(start<total) {
        UINT end=start,vertices=0,billboard_vertices=0,triangles[32];
        for(UINT j=0;j<32;++j)triangles[j]=0;
        while(end<total) {
            /* Opaque geometry must finish before shadow and additive-effect
             * batches. Disabling effect depth writes alone cannot provide
             * correct compositing when later opaque batches overdraw them. */
            if(ordered && end>start && distance_stage[end]!=distance_stage[start])break;
            UINT add_vertices,add_triangles[32];BOOL fits=TRUE;
            if(!entry_budget(distance_queue+end*96,&add_vertices,add_triangles))break;
            if(vertices+add_vertices>6500)fits=FALSE;
            UINT add_billboards=*(UINT *)(distance_queue+end*96+0x40)*4;
            if(billboard_vertices+add_billboards>1000)fits=FALSE;
            for(UINT j=0;j<32;++j)if(triangles[j]+add_triangles[j]>1800)fits=FALSE;
            if(!fits)break;
            vertices+=add_vertices;
            billboard_vertices+=add_billboards;
            for(UINT j=0;j<32;++j)triangles[j]+=add_triangles[j];
            ++end;
        }
        if(end==start) {
            /* An individual model too large for the original renderer is an
             * explicit diagnostic, never an unchecked native buffer write. */
            wo_render_event("distance_model_exceeds_native_capacity",start);
            break;
        }
        /* Destination precedes source, so forward copy is overlap-safe. All
         * entries after this batch remain intact for the next iteration. */
        if(start)copy(distance_queue,distance_queue+start*96,(end-start)*96);
        *(UINT *)(game+0x53f19c)=end-start;
        /* Native high-brightness fades skip alternate FRAMES. Every batch
         * must see the same prior-frame flag, rather than alternate batches. */
        *(DWORD *)(game+0x8b2d0)=fade_before;
        UINT buffers=*(UINT *)(game+0x8f8dc);
        layers_grouped=ordered && (distance_stage[start]==QUEUE_STAGE_TRACK || distance_stage[start]==QUEUE_STAGE_SOLID || distance_stage[start]==QUEUE_STAGE_UNSEEN);
        retain_current_matrices();old_render_queue();have_matrices=TRUE;
        layers_grouped=FALSE;
        if(ordered && queue_batches<sizeof(queue_batch)/sizeof(queue_batch[0])) {
            QueueBatch *b=queue_batch+queue_batches++;
            b->stage=distance_stage[start];b->view=*(DWORD *)(game+0x53f1d4);b->projection=*(DWORD *)(game+0x53f1b0);
            b->first=buffers;b->last=*(UINT *)(game+0x8f8dc);
        } else queue_batches=0xffff; /* too many to know */
        ++distance_batches;start=end;
    }
    *(UINT *)(game+0x53f19c)=total;
}
static void __cdecl release_matrices(void) {
    if(distance_active) {
        void *device=*(void **)(game+0xc8d10);
        typedef LONG (__stdcall *DeleteFn)(void *,DWORD);
        if(device) {
            DeleteFn release=(DeleteFn)(*(void ***)device)[18];
            for(UINT i=0;i<retained_count;++i)release(device,retained_matrices[i]);
        }
        retained_count=0;have_matrices=FALSE;
        static UINT frames;
        if(!(frames++%300)) {
            wo_render_event("distance_sections_submitted",distance_sections);
            wo_render_event("distance_native_batches",distance_batches);
            wo_render_event("distance_execute_buffers",*(UINT *)(game+0x8f8dc));
            wo_render_event("distance_track_sections_last",track_sections_last);
            wo_render_event("distance_track_faces_last",track_faces_last);
            wo_render_event("distance_track_vertices_last",track_vertices_last);
            wo_render_event("distance_track_incomplete_last",track_incomplete_last);
            wo_render_event("distance_backdrop_vertices",backdrop_count);
        }
    }
    old_release_matrices();
}

#define REF_COUNT(name) (sizeof(refs_##name)/sizeof(refs_##name[0]))
static BOOL initialize_distance(void) {
#define CHECK_REFS(name) if(!valid_refs(refs_##name,REF_COUNT(name)))return FALSE
    CHECK_REFS(queue);CHECK_REFS(primitive);CHECK_REFS(execute);CHECK_REFS(execute_state);
#define CHECK_ENTRY(name) if(!equal(game+RVA_##name,entry_##name,sizeof(entry_##name)))return FALSE
    CHECK_ENTRY(new_track);CHECK_ENTRY(all_track);CHECK_ENTRY(render_queue);CHECK_ENTRY(release_matrices);
    distance_queue=VirtualAlloc(0,DISTANCE_QUEUE_CAPACITY*96,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    distance_ordered=VirtualAlloc(0,DISTANCE_QUEUE_CAPACITY*96,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    distance_primitives=VirtualAlloc(0,8*1024*1024,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    distance_execute=VirtualAlloc(0,DISTANCE_EXECUTE_CAPACITY*4,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    distance_states=VirtualAlloc(0,DISTANCE_EXECUTE_CAPACITY*4,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if(!distance_queue || !distance_ordered || !distance_primitives || !distance_execute || !distance_states)return FALSE;
    old_new_track=(TrackFn)hook(RVA_new_track,entry_new_track,sizeof(entry_new_track),new_track);
    old_all_track=(TrackFn)hook(RVA_all_track,entry_all_track,sizeof(entry_all_track),all_track);
    old_render_queue=(FrameFn)hook(RVA_render_queue,entry_render_queue,sizeof(entry_render_queue),render_queue);
    old_release_matrices=(FrameFn)hook(RVA_release_matrices,entry_release_matrices,sizeof(entry_release_matrices),release_matrices);
    if(!old_new_track || !old_all_track || !old_render_queue || !old_release_matrices)return FALSE;
    if(!relocate_refs(refs_queue,REF_COUNT(queue),distance_queue) ||
       !relocate_refs(refs_primitive,REF_COUNT(primitive),distance_primitives) ||
       !relocate_refs(refs_execute,REF_COUNT(execute),(BYTE *)distance_execute) ||
       !relocate_refs(refs_execute_state,REF_COUNT(execute_state),(BYTE *)distance_states)) {
        restore_refs(refs_queue,REF_COUNT(queue));restore_refs(refs_primitive,REF_COUNT(primitive));
        restore_refs(refs_execute,REF_COUNT(execute));restore_refs(refs_execute_state,REF_COUNT(execute_state));
        return FALSE;
    }
    render_entries=distance_queue;
    *(BYTE **)(game+0x65d020)=distance_primitives;
    FlushInstructionCache(GetCurrentProcess(),0,0);
    distance_active=TRUE;
    wo_render_event("render_full_distance_test",1);
    return TRUE;
}
