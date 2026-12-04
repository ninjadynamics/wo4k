/* High-refresh rendering, always on with the renderer. Original simulation
 * functions still run only at 30 Hz; render matrices interpolate between
 * their completed states. No game pose is overwritten to manufacture an
 * intermediate frame. */
typedef int (__cdecl *RefreshClockFn)(int);
typedef void (__cdecl *RefreshVoidFn)(void);
typedef const BYTE *(__cdecl *RefreshSkeletonFn)(BYTE *);
static RefreshClockFn old_refresh_clock;
static int (__cdecl *old_refresh_present)(void);
static LARGE_INTEGER menu_profile_last,menu_profile_window;
static DWORD menu_profile_frames,menu_profile_max_us,menu_profile_late;
static DWORD stall_present_max_us,stall_frame_max_us,stall_frame_count,stall_present_count;
static double profile_work_us,profile_present_us,profile_cost_max;
static DWORD profile_cost_over; /* frames that took more of the processor than a 165th of a second */
static LARGE_INTEGER profile_frame_end;
static BOOL profile_frame_valid;
/* Race pacing, once a second: the typical interval between presentations
 * (median), how many came later than 1.5 times that, and how many presents
 * executed no queued buffers, which shows an empty, black frame. The first
 * few late frames each second are logged with their present/work split. */
#define PACING_BUCKET_US 250
#define PACING_BUCKETS 160 /* up to 40 ms; the last also counts longer ones */
static DWORD pacing_buckets[PACING_BUCKETS],pacing_frames,pacing_empty,pacing_median_us,pacing_hitches_logged;
static LARGE_INTEGER pacing_last;
static BOOL pacing_last_valid;
static RefreshVoidFn old_refresh_reset,old_refresh_input;
static RefreshSkeletonFn old_refresh_skeleton;
static float refresh_frame_delta; /* seconds, the last frame's; none while the race stands still */
static LARGE_INTEGER refresh_frequency,refresh_last_time,refresh_measure_time;
static double refresh_phase;
static float refresh_alpha;
static DWORD refresh_extra_serial;
static DWORD refresh_epoch,refresh_pose_epoch;
static void (__cdecl *old_ship_effects)(void *);
static LARGE_INTEGER ui_last_time;
static double ui_phase,ui_angle_phase;
static float ui_draw_phase;
static float ui_panel_phase(void) {return ui_draw_phase;}
static DWORD ui_steps,ui_ticks,ui_angle_step,ui_units,model_units;
static DWORD ui_present_serial;
static void advance_ui_clock(double seconds) {
    ship_trail_tick(seconds);
    ++ui_present_serial;
    if(seconds<0)seconds=0;
    ui_draw_phase=(float)ui_phase;
    ui_phase+=seconds*30;
    ui_steps=(DWORD)(ui_phase+1e-9);ui_phase-=ui_steps;
    ui_ticks+=ui_steps;
    ui_units=ui_steps*2;model_units=ui_steps*2;
    ui_angle_phase+=seconds*(128.0*30.0);
    ui_angle_step=(DWORD)(ui_angle_phase+1e-9);ui_angle_phase-=ui_angle_step;
}
static RefreshVoidFn old_ui_particles;
static RefreshVoidFn old_loading_ui;
/* The load screen prints a running number over the third of "LOAD 33 33 33". */
static void loading_text(void) {
    char *text=(char *)game+0x8ad10;
    static const char native[]="  LOAD          33    33    33";
    if(equal((const BYTE *)text,(const BYTE *)native,sizeof(native)))text[24]=0;
}
static DWORD loading_frame_at; /* when the load screen was last drawn (GetTickCount) */
static LARGE_INTEGER present_at; /* when a frame was last shown */
static void __cdecl loading_ui(void) {
    { DWORD now=GetTickCount(); if(loading_frame_at && now-loading_frame_at>40u && now-loading_frame_at<10000u) wo_render_event("loading_gap_ms",now-loading_frame_at); } /* (a load screen that stood still) */
    loading_frame_at=GetTickCount();
    scene_level_load_frame();
    loading_text();
    if(!refresh_active) {++loading_depth;old_loading_ui();--loading_depth;return;}
    BYTE bars[47];copy(bars,game+0x65aee0,47);
    *(SHORT *)(game+0x65af70)+=(SHORT)(ui_steps-1);
    *(DWORD *)(game+0x65adbc)=(*(DWORD *)(game+0x65adbc)+10-ui_steps*10)&255;
    ++loading_depth;old_loading_ui();--loading_depth;
    if(!ui_steps)copy(game+0x65aee0,bars,47);
    else for(UINT n=1;n<ui_steps;++n)for(UINT i=0;i<47;++i) {
        UINT step=((int (__cdecl *)(void))(game+0xc820))()&3;
        signed char *height=(signed char *)(game+0x65aee0+i);
        if(step==1 && *height>8)*height-=2;
        if(step==2 && *height<40)*height+=2;
    }
}
static void __cdecl ui_particles(void) {
    if(!refresh_active) {old_ui_particles();return;}
    int *life=*(int **)(game+0x65af74),*x=*(int **)(game+0x65af78),*y=*(int **)(game+0x65af7c);
    int *vx=*(int **)(game+0x65af84),*vy=*(int **)(game+0x65af88);
    BYTE *polys=*(BYTE **)(game+0x65adc0);
    if(!life || !x || !y || !vx || !vy || !polys)return;
    static int seen_x[128],seen_y[128],seen_life[128],previous_x[128],previous_y[128];
    static BOOL valid[128];
    for(UINT i=0;i<128;++i)if(life[i]>0) {
        if(!valid[i] || x[i]!=seen_x[i] || y[i]!=seen_y[i] || life[i]>seen_life[i]) {
            previous_x[i]=x[i];previous_y[i]=y[i];valid[i]=TRUE;
        }
        for(UINT n=0;n<ui_steps && life[i]>0;++n) {
            previous_x[i]=x[i];previous_y[i]=y[i];
            life[i]-=3;x[i]+=vx[i];y[i]+=vy[i];++vy[i];
        }
        seen_x[i]=x[i];seen_y[i]=y[i];seen_life[i]=life[i];
        if(life[i]<=0) {valid[i]=FALSE;continue;}
        BYTE *p=polys+i*20;p[4]=p[5]=(BYTE)(life[i]*2);p[6]=0;
        SHORT px=(SHORT)(x[i]>>7),py=(SHORT)(y[i]>>7);
        *(SHORT *)(p+8)=px;*(SHORT *)(p+10)=py;
        *(SHORT *)(p+12)=px+1;*(SHORT *)(p+14)=py;
        *(SHORT *)(p+16)=px;*(SHORT *)(p+18)=py+1;
        particle_motion_x=(previous_x[i]+(x[i]-previous_x[i])*(float)ui_phase)/128-px;
        particle_motion_y=(previous_y[i]+(y[i]-previous_y[i])*(float)ui_phase)/128-py;
        ((FlatFn)(game+0x1350))(0,p);particle_motion_x=particle_motion_y=0;
    }
}
static DWORD target_animation_epoch;
static BOOL target_animation_valid;
typedef struct ReticleBank {
    float cx,cy,radius,angle;
    BOOL valid;
    BOOL live_pos;
} ReticleBank;
static ReticleBank reticle_bank[8];
static BOOL reticle_timer_was_positive;
/* Angular speed 3840 engine units/second (128/tick at 30 Hz). Trail-bank
 * history and fading advance on 30 Hz ticks without clobbering the active bank
 * or flickering trail brightness on sub-tick frames. */
static void __cdecl ship_effects(void *camera) {
    if(!refresh_active || !refresh_race || !*(DWORD *)(game+0x8c98c)) {
        old_ship_effects(camera);return;
    }
    BOOL advance=!target_animation_valid || target_animation_epoch!=refresh_epoch;
    DWORD spin=*(DWORD *)(game+0x8c96c);
    BYTE bank=game[0x8c974]&7,green[32];
    SHORT last_target=*(SHORT *)(game+0x8c970);
    SHORT timer=*(SHORT *)(game+0x8bb9c);
    const BYTE *ships=*(const BYTE **)(game+0x518030);
    int own=*(SHORT *)(game+0x664820);
    BOOL has_weapon=ships && own>=0 && own<15 && ships[own*240+0xb8];
    BOOL rotating=has_weapon && !*(DWORD *)(game+0x89cb0);
    if(!has_weapon) {
        for(UINT b=0;b<8;++b)reticle_bank[b].valid=FALSE;
        reticle_timer_was_positive=FALSE;
    } else if(rotating) {
        int target_ship=(signed char)ships[own*240+0xbb];
        if(last_target!=target_ship) {
            for(UINT b=0;b<8;++b)reticle_bank[b].valid=FALSE;
            reticle_timer_was_positive=FALSE;
        }
        reticle_bank[bank].angle=(float)(((double)spin+(double)ui_angle_step+ui_angle_phase)*(6.283185307179586476925286766559/4096.0));
        reticle_bank[bank].valid=TRUE;
        reticle_bank[bank].live_pos=FALSE;
        float px,py,z_cam;
        if(project_ship_reticle(target_ship,&px,&py,&z_cam)) {
            const BYTE *target_ptr=ships+target_ship*240;
            float size=(float)(((WORD)*(const SHORT *)(target_ptr+0x94))>>1);
            if(target_ship==own && (*(const DWORD *)(target_ptr+0x0c)&0x40)) {
                size=(float)*(const SHORT *)(target_ptr+0x98);
            }
            float z_native=z_cam*1024.0f;
            float base_d=z_native>1e-3f?(size*8.0f)/z_native:80.0f;
            if(base_d>80.0f)base_d=80.0f;
            if(base_d<0.0f)base_d=0.0f;
            float phase=(float)refresh_phase;
            if(phase<0.0f)phase=0.0f;
            if(phase>1.0f)phase=1.0f;
            float timer_f=0.0f;
            if(timer>0) {
                timer_f=advance?(float)timer-phase:(float)timer+(1.0f-phase);
                if(timer_f<0.0f)timer_f=0.0f;
            } else if(!advance && reticle_timer_was_positive) {
                timer_f=1.0f-phase;
            }
            float radius=base_d*0.5f+timer_f*8.0f;
            if(radius<8.0f)radius=8.0f;
            reticle_bank[bank].cx=px;
            reticle_bank[bank].cy=py;
            reticle_bank[bank].radius=radius;
            reticle_bank[bank].live_pos=TRUE;
        }
        if(advance)reticle_timer_was_positive=timer>0;
        *(DWORD *)(game+0x8c96c)=spin+ui_angle_step-128;
    }
    for(UINT i=0;i<32;++i)green[i]=game[0x5163c5+i*16];
    BOOL precomp[32];
    for(UINT i=0;i<32;++i) {
        precomp[i]=FALSE;
        if(rotating && !ui_steps && timer>0 && (i>>2)!=bank && green[i]>0 && green[i]<=227) {
            game[0x5163c5+i*16]=(BYTE)(green[i]+28);
            precomp[i]=TRUE;
        }
    }
    old_ship_effects(camera);
    if(rotating) {
        game[0x8c974]=(BYTE)((bank+(ui_steps?1u:0u))&7u);
    }
    for(UINT i=0;i<32;++i) {
        BYTE *value=game+0x5163c5+i*16;
        if(precomp[i]) {
            *value=green[i];
        } else if(*value==(BYTE)(green[i]-28)) {
            if(!ui_steps) {
                *value=green[i];
            } else if(ui_steps>1) {
                UINT g=green[i];
                for(UINT n=0;n<ui_steps && g;++n)g=g>28u?g-28u:0u;
                *value=(BYTE)g;
            }
        }
    }
    /* Lock acquisition is gameplay, so retain its accepted 30 Hz clock. */
    if(!advance)*(SHORT *)(game+0x8bb9c)=timer;
    target_animation_epoch=refresh_epoch;target_animation_valid=TRUE;
    finish_race_ui_effects();
}
static DWORD refresh_frames_measured,refresh_ticks_measured,refresh_measured_fps;
static BOOL refresh_pose_valid,refresh_show_fps;
static float camera_previous[3],camera_current[3],ship_previous[15][3],ship_current[15][3];
static float ship_nose_previous[15][3],ship_nose_current[15][3];
static float ship_wing_previous[15][3],ship_wing_current[15][3];
typedef struct RenderHistory {
    const BYTE *skeleton;
    DWORD epoch,frame;
    float previous[16],current[16];
} RenderHistory;
static RenderHistory render_history[4096];
static DWORD motion_frame_seen=0xffffffffu,motion_raw_previous,motion_draw_previous;
static DWORD motion_frames,motion_raw_changes,motion_draw_changes,motion_history_gaps,motion_history_resets;
static DWORD motion_hash(const float *matrix,const LONG *position) {
    DWORD hash=2166136261u;
    for(UINT i=0;i<16;++i)hash=(hash^((const DWORD *)matrix)[i])*16777619u;
    if(position)for(UINT i=0;i<3;++i)hash=(hash^(DWORD)position[i])*16777619u;
    return hash;
}

/* Time the real driver call and the work between presentations separately.
 * Keep logging out of the per-frame hot path; emit aggregates once a second. */
static DWORD refresh_elapsed_us(LARGE_INTEGER begin,LARGE_INTEGER end) {
    double us=(double)(end.QuadPart-begin.QuadPart)*1000000.0/(double)refresh_frequency.QuadPart;
    return us<0?0:(us>4294967295.0?0xffffffffu:(DWORD)us);
}
static int __cdecl refresh_present(void) {
    if(!refresh_active)return old_refresh_present();
    motion_draw_end();
    ++present_serial;QueryPerformanceCounter(&present_at);
    hide_game_cursor();
    prepare_intro_movie();
    startup_present();
    LARGE_INTEGER begin,end;QueryPerformanceCounter(&begin);
    BOOL race=refresh_race && *(DWORD *)(game+0x8c98c);
    static BOOL raced;
    if(race!=raced){raced=race;SetThreadPriority(GetCurrentThread(),race?THREAD_PRIORITY_HIGHEST:THREAD_PRIORITY_NORMAL);} /* it has one processor alone (DDrawCompat): not to be shared with what else there is */
    quick_frame(race);
    profile_frame(race);
    if(!race)profile_frame_valid=FALSE;
    else if(profile_frame_valid) {
        DWORD us=refresh_elapsed_us(profile_frame_end,begin);
        if(us>stall_frame_max_us)stall_frame_max_us=us;
        profile_work_us+=us;
        if(us>=50000)++stall_frame_count;
    }
    title_overlay_present();
    if(race && !*(UINT *)(game+0x8f8dc))++pacing_empty;
    if(race)frame_submit();
    profile_into(3);
    int result=old_refresh_present();QueryPerformanceCounter(&end);
    profile_into(0);
    frame_presented();
    ui_hd_presented();
    screenshot_poll();
    recorder_poll();
    double ui_seconds=ui_last_time.QuadPart?(double)(end.QuadPart-ui_last_time.QuadPart)/refresh_frequency.QuadPart:0;
    if(free_camera_on)ui_seconds=0;
    ui_last_time=end;advance_ui_clock(ui_seconds);
    *(DWORD *)(game+0x664824)=ui_ticks*2;
    *(DWORD *)(game+0x65f684)=(ui_ticks*2)%30<20;
    if(!race) {
        /* Original menu rotations/slides consume60Hz units. Two units per
         * clock tick gives the requested2x speed, independent of presentation. */
        *(DWORD *)(game+0x89c7c)=ui_units;
        if(menu_profile_last.QuadPart) {
            DWORD us=refresh_elapsed_us(menu_profile_last,end);
            if(us>menu_profile_max_us)menu_profile_max_us=us;
            if(us>=50000)++menu_profile_late;
        } else {menu_profile_window=end;menu_profile_frames=menu_profile_max_us=menu_profile_late=0;}
        menu_profile_last=end;++menu_profile_frames;
        double seconds=(double)(end.QuadPart-menu_profile_window.QuadPart)/refresh_frequency.QuadPart;
        if(seconds>=1) {
            wo_render_event("menu_present_fps_milli",(DWORD)(menu_profile_frames*1000.0/seconds));
            wo_render_event("menu_present_max_interval_us",menu_profile_max_us);
            wo_render_event("menu_present_over_50ms",menu_profile_late);
            menu_profile_window=end;menu_profile_frames=menu_profile_max_us=menu_profile_late=0;
        }
    }
    if(race) {
        DWORD us=refresh_elapsed_us(begin,end);
        if(us>stall_present_max_us)stall_present_max_us=us;
        profile_present_us+=us;
        {
            static double execute_was,mirror_was;
            double execute=frame_execute_us-execute_was,mirror=frame_mirror_us-mirror_was,work=profile_frame_valid?refresh_elapsed_us(profile_frame_end,begin):0;
            if(execute<0 || mirror<0){execute=frame_execute_us;mirror=frame_mirror_us;} /* (they begin anew once a second) */
            execute_was=frame_execute_us;mirror_was=frame_mirror_us;
            double cost=work+execute+mirror;
            if(profile_frame_valid){if(cost>profile_cost_max)profile_cost_max=cost;if(cost>6060)++profile_cost_over;}
            profile_frame_was(work,execute,mirror,us,pacing_last_valid?refresh_elapsed_us(pacing_last,end):0,*(UINT *)(game+0x8f8dc));
        }
        if(us>=50000)++stall_present_count;
        if(pacing_last_valid) {
            DWORD interval=refresh_elapsed_us(pacing_last,end),bucket=interval/PACING_BUCKET_US;
            ++pacing_buckets[bucket<PACING_BUCKETS?bucket:PACING_BUCKETS-1];++pacing_frames;
            if(pacing_median_us && interval*2>pacing_median_us*3 && pacing_hitches_logged<3) {
                ++pacing_hitches_logged;
                wo_render_event("pacing_late_us",interval);
                wo_render_event("pacing_late_present_us",us);
                wo_render_event("pacing_late_work_us",profile_frame_valid?refresh_elapsed_us(profile_frame_end,begin):0);
            }
        }
        pacing_last=end;pacing_last_valid=TRUE;
        profile_frame_end=end;profile_frame_valid=TRUE;
    } else pacing_last_valid=FALSE;
    return result;
}
static UINT advance_refresh_clock(double seconds) {
    if(seconds<0)seconds=0;
    refresh_phase+=seconds*30;
    /* What a one-off stall left behind (a level's last loads, a bake) is let go, all but three steps: run off
     * at eight a frame it played the start of a race back like a tape fast-forwarded. A frame at 165 Hz is a
     * fifth of a step, so play never comes near it. */
    if(refresh_phase>3)refresh_phase=3;
    UINT steps=refresh_phase>=8?8:(UINT)refresh_phase;
    refresh_phase-=steps;
    refresh_alpha=refresh_phase<1?(float)refresh_phase:1;
    if(simulation_active && refresh_phase<1) {refresh_alpha=(float)(refresh_phase*2);if(refresh_alpha>=1)refresh_alpha-=1;}
    return steps;
}
static UINT schedule_next_refresh(double seconds) {
    float completed_pose_alpha=refresh_phase<1?(float)refresh_phase:1;
    UINT steps=advance_refresh_clock(seconds);
    if(!simulation_active)refresh_alpha=completed_pose_alpha;
    return steps;
}
static BYTE *refresh_camera(void) {return *(BYTE **)(game+0x517bf0);}
static void sample_refresh_pose(void) {
    BYTE *camera=refresh_camera(),*ships=*(BYTE **)(game+0x518030);
    if(!camera || !ships)return;
    if(refresh_pose_valid && refresh_pose_epoch==refresh_epoch)return;
    BOOL continuous=refresh_pose_valid && refresh_pose_epoch+1==refresh_epoch;
    for(UINT i=0;i<3;++i) {
        float value=(float)((LONG *)(camera+0x14))[i];
        camera_previous[i]=continuous?camera_current[i]:value;camera_current[i]=value;
        for(UINT ship=0;ship<15;++ship) {
            const BYTE *entry=ships+ship*240;
            value=(float)((const LONG *)(entry+0x40))[i];
            ship_previous[ship][i]=continuous?ship_current[ship][i]:value;
            ship_current[ship][i]=value;
            value=(float)((const LONG *)(entry+0x10))[i];
            ship_nose_previous[ship][i]=continuous?ship_nose_current[ship][i]:value;
            ship_nose_current[ship][i]=value;
            value=(float)((const LONG *)(entry+0x20))[i];
            ship_wing_previous[ship][i]=continuous?ship_wing_current[ship][i]:value;
            ship_wing_current[ship][i]=value;
        }
    }
    for(UINT ship=0;ship<15;++ship) { /* (shadow_patch.c) */
        const BYTE *section=*(const BYTE *const *)(ships+ship*240+4);
        ship_section_previous[ship]=continuous?ship_section_current[ship]:section;
        ship_section_current[ship]=section;
    }
    if(continuous) {
        float cdist2=0;
        for(UINT i=0;i<3;++i) {float d=camera_current[i]-camera_previous[i];cdist2+=d*d;}
        if(cdist2>8192.0f*8192.0f)for(UINT i=0;i<3;++i)camera_previous[i]=camera_current[i];
        for(UINT ship=0;ship<15;++ship) {
            float dist2=0;
            for(UINT i=0;i<3;++i) {float d=ship_current[ship][i]-ship_previous[ship][i];dist2+=d*d;}
            if(dist2>8192.0f*8192.0f)for(UINT i=0;i<3;++i) {
                ship_previous[ship][i]=ship_current[ship][i];
                ship_nose_previous[ship][i]=ship_nose_current[ship][i];
                ship_wing_previous[ship][i]=ship_wing_current[ship][i];
                ship_section_previous[ship]=ship_section_current[ship];
            }
        }
    }
    refresh_pose_epoch=refresh_epoch;refresh_pose_valid=TRUE;
}
static BOOL refresh_ship_pose(int ship,float *position,float *nose,float *wing) {
    if(!refresh_active || !refresh_race || !refresh_pose_valid || ship<0 || ship>=15)return FALSE;
    for(UINT i=0;i<3;++i) {
        position[i]=ship_previous[ship][i]+(ship_current[ship][i]-ship_previous[ship][i])*refresh_alpha;
        nose[i]=ship_nose_previous[ship][i]+(ship_nose_current[ship][i]-ship_nose_previous[ship][i])*refresh_alpha;
        wing[i]=ship_wing_previous[ship][i]+(ship_wing_current[ship][i]-ship_wing_previous[ship][i])*refresh_alpha;
    }
    return TRUE;
}
static void refresh_ship_delta(int ship,float *delta) {
    float trail_shift[3]={0,0,0};
    if(simulation_active)wo_sim_trail_shift(ship,trail_shift);
    for(UINT i=0;i<3;++i)delta[i]=refresh_active && refresh_race && refresh_pose_valid && ship>=0 && ship<15?
        (ship_previous[ship][i]-ship_current[ship][i])*(1-refresh_alpha)+trail_shift[i]:0;
}
static float refresh_sqrt(float x) {
    double y;__asm__("fsqrt":"=t"(y):"0"((double)x));return (float)y;
}
static float refresh_atan2(float y,float x) {
    double r;__asm__("fpatan":"=t"(r):"0"((double)x),"u"((double)y):"st(1)");return (float)r;
}
static void refresh_sincos(float a,float *s,float *c) {
    double ds,dc;__asm__("fsincos":"=t"(dc),"=u"(ds):"0"((double)a));*s=(float)ds;*c=(float)dc;
}
/* Geodesic SO(3) interpolation for the 3x3 basis with preserved per-row scale,
 * avoiding chordal wobble and shear on distant geometry during camera turns. */
static void interpolate_rigid_matrix(float *out,const float *prev,const float *curr,float alpha) {
    for(UINT i=0;i<16;++i)out[i]=prev[i]+(curr[i]-prev[i])*alpha;
    float p[3][3],c[3][3],sp[3],sc[3];
    for(UINT r=0;r<3;++r) {
        float lp=prev[r*4+0]*prev[r*4+0]+prev[r*4+1]*prev[r*4+1]+prev[r*4+2]*prev[r*4+2];
        float lc=curr[r*4+0]*curr[r*4+0]+curr[r*4+1]*curr[r*4+1]+curr[r*4+2]*curr[r*4+2];
        if(lp<1e-8f || lc<1e-8f)return;
        sp[r]=refresh_sqrt(lp);sc[r]=refresh_sqrt(lc);
        float ip=1.0f/sp[r],ic=1.0f/sc[r];
        for(UINT k=0;k<3;++k) {p[r][k]=prev[r*4+k]*ip;c[r][k]=curr[r*4+k]*ic;}
    }
    for(UINT r=0;r<3;++r) {
        UINT n=(r+1)%3;
        float dp=p[r][0]*p[n][0]+p[r][1]*p[n][1]+p[r][2]*p[n][2];
        float dc=c[r][0]*c[n][0]+c[r][1]*c[n][1]+c[r][2]*c[n][2];
        if(dp<-0.05f || dp>0.05f || dc<-0.05f || dc>0.05f)return;
    }
    float dr[3][3];
    for(UINT i=0;i<3;++i)for(UINT j=0;j<3;++j)
        dr[i][j]=p[0][i]*c[0][j]+p[1][i]*c[1][j]+p[2][i]*c[2][j];
    float ax=0.5f*(dr[2][1]-dr[1][2]);
    float ay=0.5f*(dr[0][2]-dr[2][0]);
    float az=0.5f*(dr[1][0]-dr[0][1]);
    float sin_t=refresh_sqrt(ax*ax+ay*ay+az*az);
    float cos_t=0.5f*(dr[0][0]+dr[1][1]+dr[2][2]-1.0f);
    if(cos_t<-1.0f)cos_t=-1.0f;
    if(cos_t>1.0f)cos_t=1.0f;
    float rstep[3][3];
    if(sin_t<1e-6f) {
        if(cos_t<0.0f) {
            const float (*src)[3]=alpha<0.5f?p:c;
            for(UINT r=0;r<3;++r) {
                float s=sp[r]+(sc[r]-sp[r])*alpha;
                for(UINT k=0;k<3;++k)out[r*4+k]=src[r][k]*s;
            }
            return;
        }
        for(UINT r=0;r<3;++r) {
            float s=sp[r]+(sc[r]-sp[r])*alpha;
            for(UINT k=0;k<3;++k)out[r*4+k]=p[r][k]*s;
        }
        return;
    }
    float inv=1.0f/sin_t,ux=ax*inv,uy=ay*inv,uz=az*inv;
    float phi=refresh_atan2(sin_t,cos_t)*alpha,sp_phi,cp_phi;
    refresh_sincos(phi,&sp_phi,&cp_phi);
    float omc=1.0f-cp_phi;
    rstep[0][0]=cp_phi+ux*ux*omc;        rstep[0][1]=ux*uy*omc-uz*sp_phi; rstep[0][2]=ux*uz*omc+uy*sp_phi;
    rstep[1][0]=uy*ux*omc+uz*sp_phi;     rstep[1][1]=cp_phi+uy*uy*omc;    rstep[1][2]=uy*uz*omc-ux*sp_phi;
    rstep[2][0]=uz*ux*omc-uy*sp_phi;     rstep[2][1]=uz*uy*omc+ux*sp_phi; rstep[2][2]=cp_phi+uz*uz*omc;
    for(UINT r=0;r<3;++r) {
        float s=sp[r]+(sc[r]-sp[r])*alpha;
        for(UINT col=0;col<3;++col)
            out[r*4+col]=(p[r][0]*rstep[0][col]+p[r][1]*rstep[1][col]+p[r][2]*rstep[2][col])*s;
    }
}
static void interpolate_render_matrix_core(float *matrix,const BYTE *skeleton,BOOL apply_track_delta) {
    if(!refresh_active || !refresh_race || !*(DWORD *)(game+0x8c98c))return;
    if(free_camera_matrix(matrix,skeleton,apply_track_delta))return;
    BYTE *motion_camera=refresh_camera();
    BOOL camera_root=motion_camera && skeleton==*(BYTE **)(motion_camera+0x44);
    DWORD raw_hash=camera_root?motion_hash(matrix,(LONG *)(motion_camera+0x14)):0;
    UINT start=((UINT)skeleton>>4)&4095;RenderHistory *entry=0;
    for(UINT i=0;i<8;++i) {
        RenderHistory *candidate=render_history+((start+i)&4095);
        if(candidate->skeleton==skeleton || !candidate->skeleton) {entry=candidate;break;}
    }
    if(!entry)entry=render_history+start;
    if(entry->skeleton!=skeleton) {
        entry->skeleton=skeleton;entry->epoch=refresh_epoch;entry->frame=refresh_frame;
        copy((BYTE *)entry->previous,(const BYTE *)matrix,64);copy((BYTE *)entry->current,(const BYTE *)matrix,64);
    } else if(entry->frame!=refresh_frame) {
        if(entry->epoch!=refresh_epoch) {
            if(camera_root && entry->epoch+1!=refresh_epoch)++motion_history_gaps;
            const float *previous=entry->epoch+1==refresh_epoch?entry->current:matrix;
            copy((BYTE *)entry->previous,(const BYTE *)previous,64);
        }
        copy((BYTE *)entry->current,(const BYTE *)matrix,64);
        entry->epoch=refresh_epoch;entry->frame=refresh_frame;
        float distance=0;
        for(UINT i=12;i<15;++i) {float d=entry->current[i]-entry->previous[i];distance+=d*d;}
        if(distance>4) {copy((BYTE *)entry->previous,(const BYTE *)entry->current,64);if(camera_root)++motion_history_resets;}
    }
    interpolate_rigid_matrix(matrix,entry->previous,entry->current,refresh_alpha);
    /* Track and effects already contain the current camera translation in
     * their input vertices. Compensate it through their interpolated parent. */
    BYTE *camera=refresh_camera();
    if(apply_track_delta && refresh_pose_valid && camera && skeleton==*(BYTE **)(camera+0x44)) {
        float delta[3];
        for(UINT i=0;i<3;++i)delta[i]=(camera_previous[i]-camera_current[i])*(1-refresh_alpha)/4096;
        for(UINT i=0;i<3;++i)matrix[12+i]+=delta[0]*matrix[i]+delta[1]*matrix[4+i]+delta[2]*matrix[8+i];
    }
    if(camera_root && motion_frame_seen!=refresh_frame) {
        DWORD draw_hash=motion_hash(matrix,0);
        ++motion_frames;if(raw_hash!=motion_raw_previous)++motion_raw_changes;
        if(draw_hash!=motion_draw_previous)++motion_draw_changes;
        motion_raw_previous=raw_hash;motion_draw_previous=draw_hash;motion_frame_seen=refresh_frame;
    }
}
static void interpolate_render_matrix(float *matrix,const BYTE *skeleton) {
    interpolate_render_matrix_core(matrix,skeleton,TRUE);
}
static const BYTE *__cdecl refresh_skeleton(BYTE *skeleton) {
    const BYTE *matrix=old_refresh_skeleton(skeleton),*own=motion_skeleton(skeleton);
    if(own) {refresh_last_matrix=refresh_last_skeleton=0;return own;}
    refresh_last_matrix=matrix;refresh_last_skeleton=skeleton;
    return matrix;
}
static void __cdecl __attribute__((noinline)) refresh_input(void) {
    motion_draw_end();
    if(refresh_active && refresh_race && __builtin_return_address(0)==game+0x2abae) {
        ++refresh_epoch;++refresh_ticks_measured;
        /* Every original simulation iteration receives exactly one30Hz step,
         * including when the outer loop catches up multiple ticks. */
        *(DWORD *)(game+0x89c7c)=2;
    }
    keyboard_focus();
    old_refresh_input();
    controller_input();
    if(simulation_active)wo_sim_restore_input();
}
/* The level's own setup (its light and the road's mirror, half a second and more) was done in the race's
 * first frame: the load screen stood still while the race's sound played. Now, once the game has loaded the
 * level and before its first race frame, the setup runs on a thread of its own and the game's load screen
 * goes on as the game draws it (its own routine, as between its loading steps) until the setup is done.
 * The two meet only under level_guard (DirectDraw). */
static DWORD WINAPI level_setup(void *unused) {
    (void)unused;
    DWORD_PTR own=0,all=0;
    if(GetProcessAffinityMask(GetCurrentProcess(),&own,&all) && own)SetThreadAffinityMask(GetCurrentThread(),own); /* (DDrawCompat pins the game's to one core) */
    scene_light_prepare_now();
    return 0;
}
/* One load screen frame as the game's loader makes one between its steps: 39790 begins it, the load screen,
 * d070 shows it. */
static BOOL load_screen_known(void) { /* (the supported game's two routines, as they begin) */
    return game[0x39790]==0x83 && game[0x39791]==0xec && game[0x39792]==0x28 && game[0xd070]==0x53 && game[0xd071]==0xa1;
}
static void load_screen_frame(void) {
    level_guard_take();((void (__cdecl *)(void))(game+0x39790))();loading_ui();((void (__cdecl *)(void))(game+0xd070))();level_guard_give();
}
/* Within one of the loader's steps that this mod makes long (the level's HD pages): a load screen frame
 * whenever the display has shown the last for a whole refresh, so the load screen keeps moving. */
static void load_screen_breath(void) {
    static LONGLONG period;
    if(!refresh_active || !loading_frame_at || GetTickCount()-loading_frame_at>500u || !present_at.QuadPart || !load_screen_known())return; /* (a level's load, not a menu's) */
    if(!period) {
        DEVMODEW mode;rt_zero(&mode,sizeof(mode));mode.dmSize=sizeof(mode);
        double hz=EnumDisplaySettingsW(0,ENUM_CURRENT_SETTINGS,&mode) && mode.dmDisplayFrequency>=24?(double)mode.dmDisplayFrequency:60.0;
        period=(LONGLONG)((double)refresh_frequency.QuadPart/hz);
    }
    LARGE_INTEGER now;QueryPerformanceCounter(&now);
    if(now.QuadPart-present_at.QuadPart>=period)load_screen_frame();
}
static void level_setup_behind_load_screen(void) {
    if(!scene_yaml_loaded || scene_light_capture)return;
    backdrop_from_level();
    if(!load_screen_known()) {scene_light_prepare_now();return;}
    DWORD began=GetTickCount(),frames=0,presents_before=present_serial;
    HANDLE setup=CreateThread(0,0,level_setup,0,0,0);
    if(!setup) {scene_light_prepare_now();return;}
    level_setup_running=TRUE;
    if(WaitForSingleObject(setup,5)==WAIT_TIMEOUT) /* (nothing to do, on a restart: no load screen) */
        while(WaitForSingleObject(setup,0)==WAIT_TIMEOUT) {
            while(level_guard_waiting && WaitForSingleObject(setup,0)==WAIT_TIMEOUT)Sleep(0); /* (the setup wants it: its turn) */
            LARGE_INTEGER a,b;QueryPerformanceCounter(&a);
            load_screen_frame();++frames;
            QueryPerformanceCounter(&b);
            if((double)(b.QuadPart-a.QuadPart)<(double)refresh_frequency.QuadPart*0.001)Sleep(1); /* (when it drew nothing) */
        }
    level_setup_running=FALSE;
    CloseHandle(setup);
    wo_render_event("level_setup_ms",GetTickCount()-began);wo_render_event("level_setup_load_frames",frames);wo_render_event("level_setup_presents",present_serial-presents_before);
}
static void __cdecl __attribute__((noinline)) refresh_reset(void) {
    old_refresh_reset();
    if(!refresh_active || __builtin_return_address(0)!=game+0x2ab07)return;
    level_setup_behind_load_screen();
    refresh_race=TRUE;refresh_phase=0;refresh_alpha=1;free_camera_on=FALSE;
    apply_race_preferences();
    target_animation_valid=FALSE;
    refresh_epoch=refresh_frame=refresh_pose_epoch=0;
    refresh_extra_serial=0;if(simulation_active)wo_sim_reset();refresh_pose_valid=FALSE;
    refresh_frames_measured=refresh_ticks_measured=refresh_measured_fps=0;
    profile_frame_valid=FALSE;stall_present_max_us=stall_frame_max_us=stall_frame_count=stall_present_count=0;
    for(UINT i=0;i<PACING_BUCKETS;++i)pacing_buckets[i]=0;
    pacing_frames=pacing_empty=pacing_median_us=pacing_hitches_logged=0;pacing_last_valid=FALSE;
    for(UINT i=0;i<4096;++i)render_history[i].skeleton=0;
    QueryPerformanceCounter(&refresh_last_time);refresh_measure_time=refresh_last_time;
    *(DWORD *)(game+0x89c7c)=2;
}
static void refresh_forget_time(void) { if(refresh_active)QueryPerformanceCounter(&refresh_last_time); }
static int __cdecl __attribute__((noinline)) refresh_clock(int unused) {
    if(!refresh_active || !refresh_race || __builtin_return_address(0)!=game+0x2b870)return old_refresh_clock(unused);
    if(simulation_active) {
        if(!free_camera_on && refresh_phase>=.5 && wo_sim_wants_half_tick()) {
            old_refresh_input();wo_sim_latch_input();wo_sim_half_tick();
        }
        DWORD serial=wo_sim_extra_serial(),ticks=serial-refresh_extra_serial;
        refresh_epoch+=ticks;refresh_ticks_measured+=ticks;refresh_extra_serial=serial;
    }
    sample_refresh_pose();
    int result=old_refresh_clock(unused);
    LARGE_INTEGER now;QueryPerformanceCounter(&now);
    double delta=(double)(now.QuadPart-refresh_last_time.QuadPart)/(double)refresh_frequency.QuadPart;
    refresh_last_time=now;
    delta=free_camera_frame(delta); /* none, while it flies: no step is scheduled */
    refresh_frame_delta=(float)(delta<0?0:(delta>0.1?0.1:delta));
    autopilot_frame((float)delta);
    if(scene_light_capture)delta=0; /* held still: no step is scheduled */
    /* The loop has consumed the steps scheduled LAST time. Its completed
     * poses therefore belong to the previous clock phase. Advancing the clock
     * now schedules NEXT iteration's physics; applying that new remainder to
     * these old poses jumps backwards whenever it wraps from near1 to near0. */
    UINT steps=schedule_next_refresh(delta);
    *(DWORD *)(game+0x89c7c)=steps*2;
    ++refresh_frame;++refresh_frames_measured;
    motion_draw_begin();
    double elapsed=(double)(now.QuadPart-refresh_measure_time.QuadPart)/(double)refresh_frequency.QuadPart;
    if(elapsed>=1) {
        refresh_measured_fps=(UINT)(refresh_frames_measured/elapsed+0.5);
        wo_render_event("refresh_render_fps_milli",(DWORD)(refresh_frames_measured*1000.0/elapsed));
        wo_render_event("refresh_physics_hz_milli",(DWORD)(refresh_ticks_measured*1000.0/elapsed));
        wo_render_event("motion_camera_frames",motion_frames);
        wo_render_event("motion_camera_raw_changes",motion_raw_changes);
        wo_render_event("motion_camera_draw_changes",motion_draw_changes);
        wo_render_event("motion_history_gaps",motion_history_gaps);
        wo_render_event("motion_history_resets",motion_history_resets);
        motion_frames=motion_raw_changes=motion_draw_changes=motion_history_gaps=motion_history_resets=0;
        wo_render_event("profile_present_max_us",stall_present_max_us);
        if(refresh_frames_measured) { /* on the whole: the game and the mod up to a frame's end, then what it hands the card (its buffers, and the water's), and the rest, which is the card and the screen */
            wo_render_event("profile_work_mean_us",(DWORD)(profile_work_us/refresh_frames_measured));
            wo_render_event("profile_execute_mean_us",(DWORD)(frame_execute_us/refresh_frames_measured));
            wo_render_event("profile_mirror_mean_us",(DWORD)(frame_mirror_us/refresh_frames_measured));
            wo_render_event("profile_present_mean_us",(DWORD)(profile_present_us/refresh_frames_measured));
        }
        profile_work_us=profile_present_us=0;frame_execute_us=frame_mirror_us=0;
        wo_render_event("profile_work_max_us",stall_frame_max_us);
        wo_render_event("profile_cost_max_us",(DWORD)profile_cost_max);
        wo_render_event("profile_cost_over",profile_cost_over);
        profile_cost_max=0;profile_cost_over=0;
        wo_render_event("profile_present_over_50ms",stall_present_count);
        wo_render_event("profile_work_over_50ms",stall_frame_count);
        if(pacing_frames) {
            DWORD seen=0,median=0,late=0;
            for(UINT i=0;i<PACING_BUCKETS;++i){seen+=pacing_buckets[i];if(seen*2>=pacing_frames){median=i;break;}}
            pacing_median_us=median*PACING_BUCKET_US+PACING_BUCKET_US/2;
            for(UINT i=0;i<PACING_BUCKETS;++i)if((i*PACING_BUCKET_US)*2>pacing_median_us*3)late+=pacing_buckets[i];
            wo_render_event("pacing_median_us",pacing_median_us);
            wo_render_event("pacing_late_frames",late);
        }
        profile_report();
        wo_render_event("pacing_empty_frames",pacing_empty);
        wo_render_event("effect_rewrite_failures",effect_rewrite_failures);effect_rewrite_failures=0;
        wo_render_event("hd_low_alpha_triangles",hd_low_alpha_triangles);hd_low_alpha_triangles=0;
        for(UINT i=0;i<PACING_BUCKETS;++i)pacing_buckets[i]=0;
        pacing_frames=pacing_empty=pacing_hitches_logged=0;
        stall_present_max_us=stall_frame_max_us=stall_frame_count=stall_present_count=0;
        refresh_frames_measured=refresh_ticks_measured=0;refresh_measure_time=now;
    }
    return result;
}
static void draw_refresh_stats(void) {
    if(!refresh_active || !refresh_race || !refresh_show_fps || !*(DWORD *)(game+0x8c98c))return;
    char text[16],reverse[10];UINT length=0,n=refresh_measured_fps;
    if(!n) {text[length++]='-';text[length++]='-';}
    else {
        UINT digits=0;while(n && digits<10) {reverse[digits++]=(char)('0'+n%10);n/=10;}
        while(digits)text[length++]=reverse[--digits];
    }
    text[length++]=' ';text[length++]='F';text[length++]='P';text[length++]='S';text[length]=0;
    hud_layout_begin(TRUE);
    ++hud_depth;center_text(text,160,226,8,0);--hud_depth;
    hud_layout_finish();
}
static void initialize_refresh(const WCHAR *settings) {
    if(!QueryPerformanceFrequency(&refresh_frequency) || !refresh_frequency.QuadPart)return;
    /* This read serves only the race/pause menu card rotations, not physics. */
    if(*(DWORD *)(game+0x2bca9)!=0x489c7c)return;
    if(*(DWORD *)(game+0x33d1d)!=0x489c7c)return;
    const BYTE minimum[8]={0xc7,0x44,0x24,0x30,1,0,0,0};
    if(!equal(game+0x2ab8e,minimum,8))return;
#define REFRESH_VERIFY(name) if(!equal(game+RVA_##name,entry_##name,sizeof(entry_##name)))return
    REFRESH_VERIFY(refresh_present);REFRESH_VERIFY(refresh_clock);REFRESH_VERIFY(refresh_reset);REFRESH_VERIFY(refresh_input);REFRESH_VERIFY(refresh_skeleton);REFRESH_VERIFY(ship_effects);REFRESH_VERIFY(ui_particles);REFRESH_VERIFY(loading_ui);
    DWORD protection,ignored;
    if(!VirtualProtect(game+0x2bca9,4,PAGE_EXECUTE_READWRITE,&protection))return;
    *(DWORD *)(game+0x2bca9)=(DWORD)&model_units;
    if(VirtualProtect(game+0x33d1d,4,PAGE_EXECUTE_READWRITE,&protection)) {
        *(DWORD *)(game+0x33d1d)=(DWORD)&model_units;
        VirtualProtect(game+0x33d1d,4,protection,&ignored);
    }
    VirtualProtect(game+0x2bca9,4,protection,&ignored);
    if(!VirtualProtect(game+0x2ab92,4,PAGE_EXECUTE_READWRITE,&protection))return;
    *(DWORD *)(game+0x2ab92)=0;VirtualProtect(game+0x2ab92,4,protection,&ignored);
    old_refresh_present=(void *)hook(RVA_refresh_present,entry_refresh_present,sizeof(entry_refresh_present),refresh_present);
    old_refresh_clock=(RefreshClockFn)hook(RVA_refresh_clock,entry_refresh_clock,sizeof(entry_refresh_clock),refresh_clock);
    old_refresh_reset=(RefreshVoidFn)hook(RVA_refresh_reset,entry_refresh_reset,sizeof(entry_refresh_reset),refresh_reset);
    old_refresh_input=(RefreshVoidFn)hook(RVA_refresh_input,entry_refresh_input,sizeof(entry_refresh_input),refresh_input);
    old_refresh_skeleton=(RefreshSkeletonFn)hook(RVA_refresh_skeleton,entry_refresh_skeleton,sizeof(entry_refresh_skeleton),refresh_skeleton);
    old_ship_effects=(void *)hook(RVA_ship_effects,entry_ship_effects,sizeof(entry_ship_effects),ship_effects);
    old_ui_particles=(RefreshVoidFn)hook(RVA_ui_particles,entry_ui_particles,sizeof(entry_ui_particles),ui_particles);
    old_loading_ui=(RefreshVoidFn)hook(RVA_loading_ui,entry_loading_ui,sizeof(entry_loading_ui),loading_ui);
    refresh_active=old_refresh_present && old_refresh_clock && old_refresh_reset && old_refresh_input && old_refresh_skeleton && old_ship_effects && old_ui_particles && old_loading_ui;
    if(!refresh_active) {
        if(VirtualProtect(game+0x2bca9,4,PAGE_EXECUTE_READWRITE,&protection)) {
            *(DWORD *)(game+0x2bca9)=0x489c7c;VirtualProtect(game+0x2bca9,4,protection,&ignored);
        }
        /* model_units only advances with the refresh hooks. */
        if(VirtualProtect(game+0x33d1d,4,PAGE_EXECUTE_READWRITE,&protection)) {
            *(DWORD *)(game+0x33d1d)=0x489c7c;VirtualProtect(game+0x33d1d,4,protection,&ignored);
        }
        if(VirtualProtect(game+0x2ab92,4,PAGE_EXECUTE_READWRITE,&protection)) {
            *(DWORD *)(game+0x2ab92)=1;VirtualProtect(game+0x2ab92,4,protection,&ignored);
        }
    }
    refresh_show_fps=GetPrivateProfileIntW(L"Render",L"ShowFPS",0,settings)!=0;
    initialize_race_ui(settings);
    FlushInstructionCache(GetCurrentProcess(),game+0x2ab92,4);
    FlushInstructionCache(GetCurrentProcess(),game+0x2bca9,4);
    FlushInstructionCache(GetCurrentProcess(),game+0x33d1d,4);
    wo_render_event("render_high_refresh_test",refresh_active);
    if(refresh_active)wo_render_event("render_ui_animation_hz",30);
    old_slide_menu=(void *)hook(RVA_slide_menu,entry_slide_menu,sizeof(entry_slide_menu),slide_menu);
    initialize_sprites();
    initialize_controller();
    initialize_credits();
}
