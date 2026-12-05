/* Rendering-only patches for the hash-verified original PC EXE, always on.
 * Nothing is changed unless every entry below verifies.
 * Original code is called through verified-instruction trampolines; simulation
 * state, AI, input and timing are never replaced here.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "build/render_hooks.h"
#include "simulation_api.h"
#include "audio_api.h"
#include "title_clock.h"

typedef struct TLVertex {
    float x,y,z,rhw;
    DWORD color,specular;
    float u,v;
} TLVertex;
typedef void (__cdecl *VertexFn)(TLVertex *,int,int,float,UINT,UINT,UINT);
typedef void (__cdecl *QuadFn)(float,const BYTE *,int);
typedef void (__cdecl *HudFn)(void *,int,void *,void *);
typedef void (__cdecl *ObjectFn)(BYTE *,int,BYTE *);
typedef void (__cdecl *SkeletonFn)(BYTE *,void *,int,void *,void *,int,int);
typedef void (__cdecl *SectionFn)(void *,BYTE *);
static BYTE *game;
static VertexFn old_vertex,old_scaled_vertex;
static QuadFn old_quad,old_scaled_quad,old_gouraud_quad,old_gradient_quad;
static HudFn old_hud;
static ObjectFn old_render_object;
static SkeletonFn old_render_skeleton;
static SectionFn old_section_objects;
static float ui_x=1,ui_y=1,anchor_x=0.5f,anchor_y=0.5f;
static float projection_x=1;
static float physical_aspect=1,geometry_width_scale=1;
static int hud_depth,ui_depth;
static float hud_message_motion_x;
static BOOL installed;
static BOOL distance_active;
static BOOL exhaust_active;
static BOOL refresh_active,refresh_race,simulation_active;
static DWORD refresh_frame;
static DWORD present_serial; /* every presented frame, menus included */
/* The level's setup runs on a thread of its own while the game shows its load screen (refresh_patch.c):
 * what either does with DirectDraw is done under this, never both at once. */
static CRITICAL_SECTION level_guard;
static volatile LONG level_guard_state; /* 0, 1 being made, 2 made */
static volatile LONG level_guard_waiting; /* (the load screen lets the setup in first: the lock is not fair) */
static void level_guard_take(void) {
    if (level_guard_state != 2) {
        if (InterlockedCompareExchange(&level_guard_state, 1, 0) == 0) { InitializeCriticalSection(&level_guard); InterlockedExchange(&level_guard_state, 2); }
        else while (level_guard_state != 2) Sleep(0);
    }
    InterlockedIncrement(&level_guard_waiting);
    EnterCriticalSection(&level_guard);
    InterlockedDecrement(&level_guard_waiting);
}
static void level_guard_give(void) { LeaveCriticalSection(&level_guard); }
static BOOL level_setup_running; /* the load screen is up while the level is set up (refresh_patch.c) */
static BOOL dx_on; /* the new renderer (dx11_gpu.c) */
static DWORD hd_low_alpha_triangles; /* opaque HD world triangles whose vertex alpha would fail a key test */
static const BYTE *refresh_last_matrix,*refresh_last_skeleton;
static BOOL refresh_drawing; /* from the race's clock to the frame's end (frame_motion.c) */
static const BYTE *motion_skeleton(const BYTE *skeleton);
static BOOL motion_bird(const BYTE *p,float *x,float *y,float *depth);
static void palette_cycle_drawn(const char *name);
/* What the game's own thread is at, for profile_sampler.c: 0 the frame itself, 1 its buffers,
 * 2 the water's, 3 its presentation, 4 the closing of its buffers, 5 the queue, 6 a buffer's finishing, 7 its points. */
static volatile UINT profile_phase;
static LONGLONG profile_in[8],profile_since; /* what each has taken of this frame, in ticks of the clock; since when it is at this one */
static BOOL profile_timed;
static UINT profile_into(UINT phase) { /* what it was at */
    UINT was=profile_phase;
    if(profile_timed){LARGE_INTEGER now;QueryPerformanceCounter(&now);profile_in[was&7u]+=now.QuadPart-profile_since;profile_since=now.QuadPart;}
    profile_phase=phase;return was;
}
static double frame_execute_us,frame_mirror_us; /* what the buffers, and the water's, have taken since that was last asked for */
static void ref_reserve(void);
static void motion_draw_begin(void);
static void motion_draw_end(void);
static void motion_hud_begin(void);
static void motion_hud_end(void);
static void initialize_frame_motion(void);
static BOOL motion_frame(void);
static float motion_back(void);
static void refresh_ship_delta(int ship,float *delta);
static BOOL refresh_ship_pose(int ship,float *position,float *nose,float *wing);
static BYTE *refresh_camera(void);
#define TRAIL_VERTEX_TAG 0x574f5452u
#define FLARE_VERTEX_TAG 0x574f474cu
#define SKY_VERTEX_TAG 0x574f534bu
#define SPRITE_VERTEX_TAG 0x574f5350u
#define SHIP_METAL_TAG 0x574f534du
#define SHIP_GLEAM_TAG 0x574f5347u
#define SHIP_MIRROR_TAG 0x574f5352u
#define TRACK_GLEAM_TAG 0x574f5447u
#define SHIP_GLASS_TAG 0x574f5358u
#define SHIP_HALO_TAG 0x574f5359u
#define SHIP_BUMP_TAG 0x574f5345u  /* a hull's relief: what stands up in it, lighter, */
#define SHIP_DENT_TAG 0x574f5346u  /* and a hair towards the light, darker */
#define ICON_METAL_TAG 0x574f5341u
#define ICON_GLEAM_TAG 0x574f5342u
#define ICON_SHINE_TAG 0x574f5343u
#define SCENE_LIGHT_TAG 0x574f534cu
#define TRACK_MIRROR_TAG 0x574f5457u /* the road's shine, in layers: what it mirrors ... */
#define TRACK_MIRROR2_TAG 0x574f5458u
#define TRACK_CLOUD_TAG 0x574f5459u  /* ... where it does */
#define TRACK_GLOSS_TAG 0x574f545au  /* ... what it is made of */
#define TRACK_DAMP_TAG 0x574f545bu   /* ... what water darkens */
#define PUDDLE_TAG 0x574f545du       /* standing water (track_puddles.c): its bed, and what it mirrors of the pictures along the track; */
#define PUDDLE_FRAME_TAG 0x574f545eu /* of the last frame */
#define TRACK_RAIL_TAG 0x574f5460u   /* what the rails mirror: rough metal */
#define RING_TAG 0x574f5461u         /* a drop's rings on the water: the sides that turn from the light, */
#define RING_LIT_TAG 0x574f5462u     /* and to it */
#define SCENE_LAMP_TAG 0x574f545fu   /* the lamps in a wall's picture: they are their own light */
#define SCENE_COAT_TAG 0x574f5464u  /* and the light in its clear coat */
#define SCENE_GRAIN_TAG 0x574f5463u /* a board's own grain */
#define SCENE_SCAN_TAG 0x574f5465u  /* a screen's scanlines and flicker (frozen: no kind of its own yet; 1 is the ships' shadows, shadow_patch.c) */
#define SCENE_MIRROR_TAG 0x574f545cu /* what is metal or glass beside it, over its own picture */
#define RT_OVER_SHADE_TAG 0x574f4f53u /* ... and its picture over them, in the bake's three tones */
#define RT_OVER_MID_TAG 0x574f4f4du
#define RT_OVER_SUN_TAG 0x574f4f48u
/* ship_metal_texture.c: pages by the game's texture handle or slot, 0 where there is none. */
static DWORD ship_sky_handle,ship_icon_handle,ship_studio_handle;
static DWORD redmap_handle; /* light_bake.c (lb_redmap) */
static float lb_rbloom_now,lb_exstreak_now; /* light_bake.c -> shadow_patch.c, track_metal.c */
static BOOL lb_baked_active; /* light_bake.c -> rt_lighting.c, ship_metal.c, prop_metal.c, shadow_patch.c */
static DWORD lm_handle,ref_handle,cloud_handle,puddle_handle,water_handle,rough_handle,ring_handle,grain_handle,coat_handle,ice_handle,scan_handle;
static BOOL puddle_frozen; /* track_puddles.c: this level's pools are ice: their two layers draw its picture (ice_handle) and the road's soft sheen */ /* scene_lightmap.c, track_reflect.c, track_materials.c, track_puddles.c */
static DWORD mat_gloss_handle(DWORD texture),mat_lamp_handle(DWORD texture);
static void ship_sky_load(void);
static void ship_sky_at(float x,float z,float *rgb);
static DWORD ship_metal_handle(DWORD texture);
static BOOL ship_metal_ready(UINT slot);
static DWORD ship_glass_handle(DWORD texture);
static DWORD ship_relief_handle(DWORD texture);
static BOOL ship_relief_ready(UINT slot);
static BOOL ship_glass_ready(UINT slot);
static BOOL ship_slot_canopy(UINT slot,float u,float v);
static BOOL ship_page_colour(UINT slot,float u,float v,float *rgb);
static float ship_exhaust_level(int ship);
#define PS1_ADD_VERTEX_TAG 0x574f4131u
#define SCENE_REDMAP_TAG 0x574f4173u /* the red uplights' light, texel by texel, screened over the scenery from its own texture (lb_redmap) */
#define SCENE_RED_TAG 0x574f4172u /* a red uplight's light, added over the scenery untextured: it shows on what is painted any colour (lb_red_add) */
#define SCENE_PAST_TAG 0x574f4171u /* what a corner's light is past full: as that is added, but it does not glow */
/* The kinds of vertices there are. */
enum { KIND_NONE=0, KIND_TRAIL=2, KIND_COAT=3 /* (the screen's flares are 3 too: they have no other) */, KIND_SKY=4, KIND_SPRITE=5, KIND_GRAIN=6, KIND_LIGHT=18, KIND_MIRROR=19, KIND_MIRROR2=20, KIND_CLOUD=21, KIND_GLOSS=22, KIND_DAMP=23, KIND_PUDDLE=24, KIND_PUDDLE_FRAME=25, KIND_SHEEN=26, KIND_LAMP=27, KIND_BUMP=28, KIND_DENT=29, KIND_RAIL=30, KIND_RING=31, KIND_RING_LIT=32, KIND_REDMAP=33, KIND_LAST_EFFECT=33, KIND_OVER=34, KIND_OVER_SUN=35, KIND_OVER_MID=36, KIND_SHADE=37, KIND_SUN=38, KIND_MID=39, KIND_OTHER=40 };
#define KIND_BIT(kind) ((kind)==KIND_OTHER?2u:((kind)<32?1u<<(kind):0u)) /* in vertex_kind_mask */
void wo_render_event(const char *name,DWORD value);
#include "scratch.c"
#define PS1_SUB_VERTEX_TAG 0x574f5332u
static void fix_queued_matrix(int before,const BYTE *skeleton);
static void initialize_sprites(void);
static float ui_panel_phase(void);
static SHORT interpolate_menu_angle(const BYTE *object,int x,int y,int z,SHORT angle,SHORT pitch);
static float particle_motion_x,particle_motion_y;
static void controller_input(void);
static void keyboard_focus(void);
static BOOL title_input_active(void);
static const char *title_prompt(const char *text);
static void initialize_title(void);
static void title_overlay_present(void);
static void hide_game_cursor(void);
static void prepare_intro_movie(void);
static void movie_frames_present(DWORD player);
static void movie_frames_close(void);
static void startup_present(void);
static void screenshot_poll(void);
static void recorder_poll(void);
static BOOL free_camera_on;
static double free_camera_frame(double seconds);
static BOOL free_camera_matrix(float *matrix,const BYTE *skeleton,BOOL track);
static void free_camera_look(int *heading,int *pitch);
static void initialize_controller(void);
static void initialize_credits(void);
static void initialize_race_ui(const WCHAR *settings);
static void hud_layout_begin(BOOL fps);
static void hud_layout_finish(void);
static void apply_race_preferences(void);
static void finish_race_ui_effects(void);
static BOOL autopilot_shown(void);
static void autopilot_frame(float seconds);
static void ui_hd_finish(void);
static void ui_hd_presented(void);
static void ui_hd_finish_filled(Finishing *f);
static void frame_presented(void);
/* tl_patch.c */
static BOOL tl_begun;
static BYTE tl_stage;
static DWORD *distance_execute,*distance_states; /* distance_patch.c: a frame's buffers, and how they are drawn */
static void tl_prepare(void);
static BOOL queue_batch(UINT first,UINT end,BOOL grouped); /* queue_jobs.c */
static BOOL tl_defer(const Finishing *f,const FinishHow *how);
static void tl_finished(UINT index);
static void tl_flush(void);
static void tl_forget(void);
/* distance_patch.c: what a frame's batches are, in the order they are drawn, and how to get at them. */
enum { QUEUE_STAGE_SKY, QUEUE_STAGE_TRACK, QUEUE_STAGE_WATER, QUEUE_STAGE_SOLID, QUEUE_STAGE_UNSEEN, QUEUE_STAGE_ON_TRACK, QUEUE_STAGE_ON_HULLS, QUEUE_STAGE_EFFECTS, QUEUE_STAGES };
static void queue_beside(int at); /* an entry that stands beside the road */
static BOOL ui_hd_frame_page(UINT slot);
static float credits_motion_y;
static BYTE *render_entries;
static BOOL initialize_distance(void);
static BOOL initialize_emit(void);
static DWORD precise_matrices,scenery_candidates,scenery_visible;
void wo_render_event(const char *name,DWORD value);
static BOOL precise_transform(float *out,const BYTE *skeleton,UINT depth);
static void update_projection(void) {
    if(!installed)return;
    float *view=(float *)(game+(*(int *)(game+0x8c98c)?0x8b210:0x8b1d0));
    float x=view[0],y=view[5];if(x<0)x=-x;if(y<0)y=-y;
    if(x<=0.000001f || y<=0.000001f)return;
    projection_x=physical_aspect*(y/x)*geometry_width_scale;
    *(float *)(game+0x8b190)=projection_x;
}

static BOOL equal(const BYTE *a,const BYTE *b,UINT n) {while(n--)if(*a++!=*b++)return FALSE;return TRUE;}
static __attribute__((noinline)) void copy(BYTE *a,const BYTE *b,UINT n) {
    if(a<=b || a>=b+n) {
        if(n>=64) {
            UINT words=n>>2;n&=3;
            __asm__ volatile("rep movsl":"+D"(a),"+S"(b),"+c"(words)::"memory");
        }
        while(n>=4){*(DWORD *)a=*(const DWORD *)b;a+=4;b+=4;n-=4;}
    }
    while(n--)*a++=*b++;
}
static void jump(BYTE *at,const void *to) {at[0]=0xe9;*(LONG *)(at+1)=(LONG)((const BYTE *)to-at-5);}
static void *hook(UINT rva,const BYTE *expected,UINT n,const void *replacement) {
    BYTE *entry=game+rva,*trampoline;DWORD protection,ignored;
    if(!equal(entry,expected,n))return 0;
    /* Never writable and executable at once: write, then seal as code. */
    trampoline=VirtualAlloc(0,n+5,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if(!trampoline)return 0;
    copy(trampoline,entry,n);jump(trampoline+n,entry+n);
    if(!VirtualProtect(trampoline,n+5,PAGE_EXECUTE_READ,&ignored)){VirtualFree(trampoline,0,MEM_RELEASE);return 0;}
    FlushInstructionCache(GetCurrentProcess(),trampoline,n+5);
    if(!VirtualProtect(entry,n,PAGE_EXECUTE_READWRITE,&protection)){VirtualFree(trampoline,0,MEM_RELEASE);return 0;}
    jump(entry,replacement);for(UINT i=5;i<n;++i)entry[i]=0x90;
    VirtualProtect(entry,n,protection,&ignored);
    FlushInstructionCache(GetCurrentProcess(),entry,n);
    return trampoline;
}
#include "hud_text.c"
#include "menu_patch.c"
#include "work.c"
#include "settings_write.c"
#include "view_cull.c"
#include "scene_lighting.c"
#include "shadow_patch.c"
#include "rt_lighting.c"
#include "scene_weld.c"
#include "ship_menu_metal.c"
#include "backdrop_patch.c"
#include "rotation_patch.c"
#include "exhaust_patch.c"
static void profile_frame(BOOL race);
static void profile_report(void);
static void quick_frame(BOOL race);
static void profile_frame_was(double work,double execute,double mirror,double present,double interval,UINT buffers);
#include "refresh_patch.c"
#include "race_ui_patch.c"
#include "menu_model_motion.c"
#include "controller_patch.c"
#include "keyboard_focus.c"
#include "movies_patch.c"
#include "title_patch.c"
#include "quick_race.c"
#include "train_route.c"
#include "fan_turn.c"
#include "audio_menu_patch.c"
#include "png_art.c"
#include "startup_art.c"
#include "screenshot.c"
#include "recorder.c"
#include "movie_frames.c"
#include "dx_error.c"
#include "page_warm.c"
#include "ui_hd.c"
#include "ship_metal_texture.c"
#include "track_materials.c"
#include "scene_lightmap.c"
#include "light_bake.c"
#include "ground.c"
#include "pads.c"
#include "track_reflect.c"
#include "tl_view.c"
#include "track_puddles.c"
#include "bloom.c"
#include "prop_metal.c"
#include "credits_patch.c"
#include "sprite_patch.c"
#include "hud_layout.c"
static void adjust(TLVertex *v) {
    v->x+=*(float *)(game+0xaf0b4)*hud_message_motion_x/320;
    v->y+=*(float *)(game+0xc8630)*credits_motion_y/240;
    v->x+=*(float *)(game+0xaf0b4)*particle_motion_x/320;
    v->y+=*(float *)(game+0xc8630)*particle_motion_y/240;
    if(menu_motion_dx)v->x+=*(float *)(game+0xaf0b4)*menu_motion_dx;
    if(reticle_depth) {adjust_reticle_vertex(v);return;}
    if(installed && exhaust_active && flare_depth) {adjust_flare_vertex(v);return;}
    if(installed && menu_frame_depth) {menu_adjust_vertex(v);return;}
    if(!installed || !ui_depth)return;
    float width=*(float *)(game+0xaf0b4),height=*(float *)(game+0xc8630);
    v->x=v->x*ui_x+width*anchor_x*(1-ui_x);
    v->y=v->y*ui_y+height*anchor_y*(1-ui_y);
    hud_layout_vertex(v);
}
/* The game's screen points are the same ones frame after frame, and its flat
 * and shaded fills leave their texture coordinates (and all of them their
 * specular) as the last owner had them. A flare's mark left there made the
 * menu's START band, after a race, light over the frame: purple. */
static void vertex_unmark(TLVertex *v) {
    if(*(DWORD *)&v->u==FLARE_VERTEX_TAG)v->u=0;
    if(v->specular==UI_HD_LOGO_TAG)v->specular=0;
}
static void __cdecl vertex(TLVertex *v,int x,int y,float z,UINT r,UINT g,UINT b) {
    vertex_unmark(v);old_vertex(v,x,y,z,r,g,b);adjust(v);
}
static void __cdecl scaled_vertex(TLVertex *v,int x,int y,float z,UINT r,UINT g,UINT b) {
    vertex_unmark(v);old_scaled_vertex(v,x,y,z,r,g,b);adjust(v);
}
static void draw_quad(QuadFn original,float z,const BYTE *p,int blend,float basis,BOOL always_ui) {
    float previous_motion=menu_motion_dx;menu_motion_dx=panel_motion(p,basis);
    float previous_x=anchor_x,previous_y=anchor_y;
    int previous_depth=ui_depth;
    if(installed && (hud_depth || always_ui)) {
        float x=((SHORT *)(p+8))[0]+((SHORT *)(p+16))[0]+((SHORT *)(p+24))[0]+((SHORT *)(p+32))[0];
        float y=((SHORT *)(p+8))[1]+((SHORT *)(p+16))[1]+((SHORT *)(p+24))[1]+((SHORT *)(p+32))[1];
        x/=4*basis;y/=3*basis;
        /* Classify complete primitives, never individual corners: bars and
         * glyphs retain their shapes. Thresholds separate the original HUD's
         * left timer, centered indicator, and right race/speed/energy groups. */
        if(!anchor_depth && menu_active()) {
            /* Menu widgets keep their shape about their responsive location.
             * The header logo and its SD halves share their native anchor. */
            if(*(const WORD *)(p+22)==35) {menu_anchor(141,54);}
            else {menu_anchor((int)(x*320),(int)(y*240));}
        } else if(!anchor_depth) {
            anchor_x=hud_depth?(x<0.4f?0:(x>0.65f?1:0.5f)):0.5f;
            anchor_y=hud_depth?(y<0.375f?0:(y>0.625f?1:0.5f)):0.5f;
        }
        ++ui_depth;
    }
    UINT previous_group=hud_layout_group,first=hud_layout_count;
    hud_layout_group=(original==old_quad || original==old_scaled_quad)?hud_layout_classify(p):HUD_NONE;
    BYTE *buffer=*(BYTE **)(game+0x87038);UINT before=buffer?*(UINT *)(buffer+0x39214):0;
    original(z,p,blend);
    if(buffer && menu_footer_icon(p) && *(BYTE **)(game+0x87038)==buffer && *(UINT *)(buffer+0x39214)==before+4)
        menu_mirror_footer(MENU_FOOTER_ICON,*(const SHORT *)(p+8)+15<320,(TLVertex *)(buffer+0xa410)+before,4);
    hud_layout_quad(p,first);hud_layout_group=previous_group;
    anchor_x=previous_x;anchor_y=previous_y;ui_depth=previous_depth;
    menu_motion_dx=previous_motion;
}
BOOL wo_render_active(void) {return installed;}
#include "ui_hd_logo.c"
static void __cdecl quad(float z,const BYTE *p,int blend) {
    if(is_menu_frame(p))draw_menu_frame(z,p,blend);
    else if(motion_bird(p,&particle_motion_x,&particle_motion_y,&z)) { /* solid, and behind what it is behind */
        BYTE bird[40];copy(bird,p,sizeof(bird));bird[4]=bird[5]=bird[6]=0xc0;
        draw_quad(old_quad,z,bird,0,320,FALSE);particle_motion_x=particle_motion_y=0;
    } else draw_quad(old_quad,z,p,blend,320,FALSE);
}
static void __cdecl scaled_quad(float z,const BYTE *p,int blend) {
    if(free_camera_on)return; /* (the weapon's box is no part of the HUD) */
    if(ui_hd_draw_logo(z,p,blend))return;
    BYTE positioned[40];p=audio_layout_quad(p,positioned);
    if(menu_stat_gauge(p)) {
        /* Map shared FT4 endpoints identically instead of anchoring each
         * coloured segment at its own centre, which opens widescreen gaps. */
        BOOL thin_x=menu_thin_x,thin_y=menu_thin_y;
        menu_thin_x=menu_thin_y=FALSE;
        ++menu_frame_depth;old_scaled_quad(z,p,blend);--menu_frame_depth;
        menu_thin_x=thin_x;menu_thin_y=thin_y;
        return;
    }
    draw_quad(old_scaled_quad,z,p,blend,640,TRUE);
}
/* Native 402991 is DrawPolyG4, also used by projected world flares. It is
 * not a textured UI primitive: those projected centers must never be recentered. */
static void __cdecl gouraud_quad(float z,const BYTE *p,int blend) {
    draw_quad(old_gouraud_quad,z,p,blend,320,menu_active());
}
static void __cdecl gradient_quad(float z,const BYTE *p,int blend) {draw_quad(old_gradient_quad,z,p,blend,320,FALSE);}
static void __cdecl hud(void *ships,int choice,void *config,void *score) {
    if(free_camera_on)return; /* the world alone */
    DWORD saved_hud_frame=*(DWORD *)(game+0x875a8);
    BYTE saved_rear_cycle=game[0x8bb90];
    if(refresh_active) {*(DWORD *)(game+0x875a8)=ui_ticks;game[0x8bb90]=(BYTE)(ui_ticks%20);}
    hud_layout_begin(FALSE);
    motion_hud_begin();
    ++hud_depth;old_hud(ships,choice,config,score);--hud_depth;
    motion_hud_end();
    hud_layout_finish();
    *(DWORD *)(game+0x875a8)=saved_hud_frame;
    game[0x8bb90]=saved_rear_cycle;
    static UINT frames;
    if(installed && !(frames++%300)) {
        wo_render_event("render_precision_matrices",precise_matrices);
        wo_render_event("render_float_rotation_reads",float_rotation_reads);
        wo_render_event("render_projection_x_million",(DWORD)(projection_x*1000000));
        wo_render_event("render_active_view",*(DWORD *)(game+0x8c98c));
        wo_render_event("render_scenery_candidates",scenery_candidates);
        wo_render_event("render_scenery_visible",scenery_visible);
    }
    draw_refresh_stats();
    draw_scene_light_status();
}

/* Compose the original LOCAL transforms using floats. The game's original
 * GetSkeletonMatrix still runs and updates its integer cache for simulation.
 * Only the separate D3D queue matrix is replaced, so fractional contributions
 * survive every parent multiplication and translation instead of >>12 steps.
 */
static void precise_local(float local[16],const BYTE *skeleton) {
    for(UINT i=0;i<16;++i)local[i]=0;
    const float *rotation=cached_rotation(skeleton);
    for(UINT row=0;row<3;++row)
        for(UINT col=0;col<3;++col)
            local[row*4+col]=rotation?rotation[col*3+row]:((const SHORT *)skeleton)[col*3+row]*(1.0f/4096.0f);
    for(UINT col=0;col<3;++col)local[12+col]=((const LONG *)(skeleton+0x14))[col]*(1.0f/4096.0f);
    local[15]=1;
}
static void precise_mul(float out[16],const float a[16],const float b[16]) {
    for(UINT row=0;row<4;++row)
        for(UINT col=0;col<4;++col) {
            float value=0;
            for(UINT k=0;k<4;++k)value+=a[row*4+k]*b[k*4+col];
            out[row*4+col]=value;
        }
}
static BOOL precise_chain_until(float out[16],const BYTE *skeleton,const BYTE *cam_pos,const BYTE *cam_root,const BYTE **camera_anc,UINT depth) {
    float local[16],parent[16];
    if(!skeleton || depth>=32)return FALSE;
    precise_local(local,skeleton);
    const BYTE *super=*(const BYTE *const *)(skeleton+0x44);
    if(!super || super==cam_pos || super==cam_root) {
        if(camera_anc)*camera_anc=super;
        copy((BYTE *)out,(const BYTE *)local,sizeof(local));
        return TRUE;
    }
    if(!precise_chain_until(parent,super,cam_pos,cam_root,camera_anc,depth+1))return FALSE;
    precise_mul(out,local,parent);
    return TRUE;
}
static BOOL precise_transform(float *out,const BYTE *skeleton,UINT depth) {
    if(!skeleton || depth>=32)return FALSE;
    if(!depth && refresh_active && refresh_race && *(DWORD *)(game+0x8c98c)) {
        const BYTE *cam_pos=refresh_camera();
        const BYTE *cam_root=cam_pos?*(const BYTE *const *)(cam_pos+0x44):0;
        if(cam_root && skeleton==cam_root) {
            precise_local(out,cam_root);
            interpolate_render_matrix_core(out,cam_root,TRUE);
            return TRUE;
        }
        if(cam_pos && skeleton==cam_pos) {
            float cp[16],cr[16];
            precise_local(cp,cam_pos);
            interpolate_render_matrix_core(cp,cam_pos,FALSE);
            if(refresh_pose_valid)for(UINT i=0;i<3;++i)
                cp[12+i]=(camera_previous[i]+(camera_current[i]-camera_previous[i])*refresh_alpha)*(1.0f/4096.0f);
            if(!cam_root) {copy((BYTE *)out,(const BYTE *)cp,sizeof(cp));return TRUE;}
            precise_local(cr,cam_root);
            interpolate_render_matrix_core(cr,cam_root,FALSE);
            precise_mul(out,cp,cr);
            return TRUE;
        }
        /* Split object world transform from camera pose so distant geometry
         * interpolates in world space (zero teleport resets, smooth SO(3) arcs). */
        float obj_world[16];
        const BYTE *cam_anc=0;
        if(!precise_chain_until(obj_world,skeleton,cam_pos,cam_root,&cam_anc,0))return FALSE;
        interpolate_render_matrix_core(obj_world,skeleton,FALSE);
        if(cam_anc && cam_anc==cam_pos) {
            float cp[16],cr[16],view[16];
            precise_local(cp,cam_pos);
            interpolate_render_matrix_core(cp,cam_pos,FALSE);
            if(refresh_pose_valid)for(UINT i=0;i<3;++i)
                cp[12+i]=(camera_previous[i]+(camera_current[i]-camera_previous[i])*refresh_alpha)*(1.0f/4096.0f);
            if(cam_root) {
                precise_local(cr,cam_root);
                interpolate_render_matrix_core(cr,cam_root,FALSE);
                precise_mul(view,cp,cr);
            } else copy((BYTE *)view,(const BYTE *)cp,sizeof(view));
            precise_mul(out,obj_world,view);
            exact_view_take(view); /* (the same for all of a frame's: queue_jobs.c puts static scenery by it exactly) */
            return TRUE;
        }
        if(cam_anc && cam_anc==cam_root) {
            float cr[16];
            precise_local(cr,cam_root);
            interpolate_render_matrix_core(cr,cam_root,FALSE);
            precise_mul(out,obj_world,cr);
            return TRUE;
        }
        copy((BYTE *)out,(const BYTE *)obj_world,sizeof(obj_world));
        return TRUE;
    }
    float local[16],parent[16];
    precise_local(local,skeleton);
    const BYTE *super=*(const BYTE *const *)(skeleton+0x44);
    if(!super) {
        copy((BYTE *)out,(const BYTE *)local,sizeof(local));
        if(!depth)interpolate_render_matrix(out,skeleton);
        return TRUE;
    }
    if(!precise_transform(parent,super,depth+1))return FALSE;
    precise_mul(out,local,parent);
    if(!depth)interpolate_render_matrix(out,skeleton);
    return TRUE;
}
static void fix_queued_matrix(int before,const BYTE *skeleton) {
    int after=*(int *)(game+0x53f19c);
    if(before>=0 && after==before+1) {
        float precise[16];
        if(precise_transform(precise,skeleton,0)) {
            menu_position_model(precise);
            copy(render_entries+before*96,(const BYTE *)precise,sizeof(precise));
            ++precise_matrices;
        }
    }
}
static BOOL view_cull_scenery; /* the scenery is being queued */
static void __cdecl render_object(BYTE *object,int mode,BYTE *rgb) {
    update_projection();
    int before=*(int *)(game+0x53f19c);
    old_render_object(object,mode,rgb);
    BOOL is_backdrop = installed && __builtin_return_address(0)==game+0x2bb17;
    if(is_backdrop)capture_backdrop(before);
    if(installed && object) {
        fix_queued_matrix(before,*(BYTE **)(object+0x30));
        capture_ship_glow_matrix(object,before);
        if(!view_cull_scenery || *(int *)(game+0x53f19c)!=before+1 || !view_misses_entry_by(render_entries+before*96,3))palette_cycle_drawn((const char *)object); /* in view, or soon */
        if(view_cull_scenery && *(int *)(game+0x53f19c)==before+1 && view_misses_entry(render_entries+before*96)) {
            *(int *)(game+0x53f19c)=before;return;
        }
        if(menu_model_depth)ship_menu_metal(object,before);
        else if(!is_backdrop)rt_light_ship_entry(object,before);
        else if(backdrop_count && *(int *)(game+0x53f19c)==before+1)queue_backdrop_flash();
    }
}
static void __cdecl render_skeleton(BYTE *skeleton,void *vertices,int count,void *triangles,void *quads,int quad_count,int mode) {
    update_projection();
    if(soft_sprite_submission(skeleton,vertices,count,triangles,quads,quad_count,mode))return;
    soften_shadow(&vertices,&count,&triangles);
    prepare_trail_vertices(vertices,count);
    int before=*(int *)(game+0x53f19c);
    old_render_skeleton(skeleton,vertices,count,triangles,quads,quad_count,mode);
    if(installed)fix_queued_matrix(before,skeleton);
}

/* The full-scene path submits every scenery object and lets D3D clip it. The
 * native origin/radius tests can discard visible geometry around corners.
 * Outside full-scene mode, retain section candidates and float frustum tests.
 */
static void __cdecl section_objects(void *unused,BYTE *camera) {
    if(!installed) {old_section_objects(unused,camera);return;}
    BYTE *section=*(BYTE **)(camera+4);
    SHORT *indices=*(SHORT **)(section+0x1c);
    int count=*(SHORT *)(section+0x20);
    BYTE **objects=*(BYTE ***)(game+0x6650fc);
    BYTE *config=*(BYTE **)(game+0x517958);
    UINT limit=((WORD *)(game+0x899d8))[(unsigned char)config[0x1b]&7];
    SHORT origin[4]={0,0,0,0};LONG position[4],flag;
    typedef void (__cdecl *SetFn)(BYTE *);
    typedef void (__cdecl *RotFn)(const SHORT *,LONG *,LONG *);
    SetFn set=(SetFn)(game+0x4d7f0);
    RotFn rot=(RotFn)(game+0x56e10);
    BYTE *next=distance_active?objects[0]:0;
    if(distance_active){view_cull_begin(refresh_camera());view_cull_scenery=view_cull.valid;}
    for(int i=count-1;distance_active?next!=0:i>=0;--i) {
        BYTE *object=distance_active?next:objects[indices[i]],*skeleton=*(BYTE **)(object+0x30);
        if(distance_active)next=*(BYTE **)(object+0x3c);
        *(SHORT *)(skeleton+0x40)=1;set(skeleton);rot(origin,position,&flag);
        float radius=(float)*(LONG *)(object+0x34),z=(float)position[2]+radius;
        ++scenery_candidates;
        if(distance_active) {
            render_object(object,0,0);++scenery_visible;continue;
        }
        if(z<=2048 || (float)position[2]-radius>=(float)limit)continue;
        float x=position[0]*160.0f/z,y=position[1]*160.0f/z,r=radius*160.0f/z;
        float half_width=160.0f/projection_x;
        if(x < -half_width-r || x > half_width+r || y < -120-r || y > 120+r)continue;
        render_object(object,0,0);++scenery_visible;
    }
    view_cull_scenery=FALSE;
    ++*(int *)(game+0x899d0);
}

void wo_render_initialize(BYTE *image,const WCHAR *root) {
    WCHAR settings[MAX_PATH];int width,height;float ratio;
    IMAGE_NT_HEADERS32 *nt=(IMAGE_NT_HEADERS32 *)(image+((IMAGE_DOS_HEADER *)image)->e_lfanew);
    if(installed || nt->OptionalHeader.Magic!=0x10b || nt->OptionalHeader.SizeOfImage!=0x7ee000)return;
    game=image;
    render_entries=game+0x533c50;
    /* Validate every entry before changing anything. */
#define VERIFY(name) if(!equal(game+RVA_##name,entry_##name,sizeof(entry_##name)))return
    VERIFY(hud);VERIFY(vertex);VERIFY(scaled_vertex);VERIFY(quad);
    VERIFY(scaled_quad);VERIFY(gouraud_quad);VERIFY(gradient_quad);
    VERIFY(render_object);VERIFY(render_skeleton);VERIFY(section_objects);
    if(*(DWORD *)(game+0x8b190)!=0x3f800000)return;
    width=GetSystemMetrics(SM_CXSCREEN);height=GetSystemMetrics(SM_CYSCREEN);
    if(width<=0 || height<=0)return;
    ratio=(4.0f/3.0f)/((float)width/(float)height);
    /* The selected view matrix ALSO scales X/Y differently during races
     * (27.2 vs32); menus use38/38. Compensate its active ratio as well as the
     * physical display, before both software effects and native D3D draw. */
    physical_aspect=(float)height/(float)width;
    projection_x=physical_aspect;
    UINT path_length=0;
    while(root[path_length] && path_length<MAX_PATH-32) {settings[path_length]=root[path_length];++path_length;}
    const WCHAR *settings_name=L"Wipeout2097.ini";
    while((*((WCHAR *)settings+path_length++)=*settings_name++)) {}
    UINT geometry_width=GetPrivateProfileIntW(L"Render",L"GeometryWidthPercent",100,settings);
    if(geometry_width<75 || geometry_width>150)geometry_width=100;
    geometry_width_scale=geometry_width/100.0f;
    ui_x=ratio<1?ratio:1;ui_y=ratio>1?1/ratio:1;
#define INSTALL(name,kind) old_##name=(kind)hook(RVA_##name,entry_##name,sizeof(entry_##name),name)
    INSTALL(vertex,VertexFn);INSTALL(scaled_vertex,VertexFn);
    INSTALL(quad,QuadFn);INSTALL(scaled_quad,QuadFn);INSTALL(gouraud_quad,QuadFn);INSTALL(gradient_quad,QuadFn);
    INSTALL(hud,HudFn);
    INSTALL(render_object,ObjectFn);INSTALL(render_skeleton,SkeletonFn);INSTALL(section_objects,SectionFn);
    if(!old_vertex || !old_scaled_vertex || !old_quad || !old_scaled_quad || !old_gouraud_quad || !old_gradient_quad || !old_hud)return;
    if(!old_render_object || !old_render_skeleton || !old_section_objects)return;
    /* Horizontal FOV expansion. Both native D3D world geometry and the
     * software-projected effects read this same matrix coefficient. */
    *(float *)(game+0x8b190)=projection_x;
    installed=TRUE;
    update_projection();
    wo_render_event("render_patch_version",44);
    ref_reserve();
    wo_render_event("render_display_width",width);wo_render_event("render_display_height",height);
    wo_render_event("render_geometry_width_percent",geometry_width);
    initialize_menu();
    initialize_menu_icons();
    initialize_scene_lighting(settings);
    initialize_shadows(settings);
    initialize_exhaust(settings);
    initialize_rotations(settings);
    initialize_distance();
    wo_render_event("render_emit",initialize_emit());
    initialize_puddles();
    initialize_refresh(settings);
    initialize_frame_motion();
    initialize_movies(root,(UINT)width,(UINT)height);
    initialize_title();
    initialize_quick_race();
    initialize_train_route();
    initialize_fans();
    initialize_audio_menu();
    initialize_startup_art(root,(UINT)width,(UINT)height);
    initialize_dx_error();
    initialize_ui_hd(root);
    initialize_hud_layout();
    if(refresh_active)simulation_active=wo_sim_initialize(image);
}

#include "frame_motion.c"
#include "free_camera.c"
#include "profile_sampler.c"
#include "distance_patch.c"
#include "emit_patch.c"
#include "tl_patch.c"
#include "turning.c"
#include "board_faces.c"
#include "queue_jobs.c"
#include "title_overlay.c"
#include "dx11_gpu.c"
#include "dx5_ddraw.c"
#include "dx5_d3d.c"
#include "dx11_bloom.c"
