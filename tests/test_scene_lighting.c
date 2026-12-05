static UINT fixture_tracks;
static UINT fixture_trails;
static UINT fixture_trails_hidden;
static void __cdecl fixture_trail(void *camera,void *trail,int ship) {(void)camera;(void)trail;(void)ship;++fixture_trails;if(trail_hidden)++fixture_trails_hidden;}
static void __cdecl fixture_old_track(BYTE *camera){(void)camera;++fixture_tracks;}
static UINT scene_finish_calls;
static BOOL scene_expect_world_reset=TRUE;
static BYTE lockon_drawn_green;
static void __cdecl fixture_target_line(float z,const BYTE *p,int blend) {
    (void)z;(void)p;(void)blend;
    BYTE *buf=*(BYTE **)(game+0x87038);
    if(buf)*(UINT *)(buf+0x39214)+=4;
}
static void __cdecl fixture_lockon_effects(void *camera) {
    (void)camera;
    /* Mimic native 0x431ce7: decrement nonzero green by 28 before drawing, then advance bank & spin. */
    for(UINT i=0;i<32;++i) {
        BYTE *g=game+0x5163c5+i*16;
        if(*g)*g=(BYTE)(*g-28);
    }
    lockon_drawn_green=game[0x5163c5+1*64]; /* bank 1 trail green seen during draw */
    *(DWORD *)(game+0x8c96c)+=128;
    game[0x8c974]=(BYTE)((game[0x8c974]+1)&7);
}
static void __cdecl fixture_scene_finish(void){
    ++scene_finish_calls;
    if(scene_expect_world_reset){
        BYTE *p=*(BYTE **)(game+0x53f1a0),*end=*(BYTE **)(game+0x631d54);
        if(end-p<12 || p[0]!=8 || p[1]!=8 || *(WORD *)(p+2)!=1 ||
           *(DWORD *)(p+4)!=15 || *(DWORD *)(p+8)!=0)ExitProcess(146);
        /* Consume the checked prologue so later fixtures start with the same
         * native stream; a real native buffer is retired after this callback. */
        copy(p,p+12,(UINT)(end-p-12));*(BYTE **)(game+0x631d54)=end-12;
    }
}
static UINT scene_test_state(BYTE *p,UINT type,UINT value) {
    p[0]=8;p[1]=8;*(WORD *)(p+2)=1;*(DWORD *)(p+4)=type;*(DWORD *)(p+8)=value;return 12;
}
static UINT scene_test_triangle(BYTE *p,UINT a,UINT b,UINT c) {
    p[0]=3;p[1]=8;*(WORD *)(p+2)=1;*(WORD *)(p+4)=(WORD)a;*(WORD *)(p+6)=(WORD)b;
    *(WORD *)(p+8)=(WORD)c;*(WORD *)(p+10)=0;return 12;
}
static __attribute__((noinline)) void test_scene_lighting(BYTE *image,const WCHAR *settings) {
    DWORD saved_view=*(DWORD *)(image+0x8c98c),saved_menu=*(DWORD *)(image+0x8c9d4),saved_modal=*(DWORD *)(image+0x89cb0);
    BOOL saved_race=refresh_race,saved_shadows=shadows_active,saved_exhaust=exhaust_active;
    FinishFn saved_finish=old_finish_transform;
    BYTE *saved_buffer=*(BYTE **)(image+0x53f190),*saved_start=*(BYTE **)(image+0x53f1a0),*saved_end=*(BYTE **)(image+0x631d54);
    UINT saved_size=*(UINT *)(image+0xc8610),saved_count=*(UINT *)(image+0x631d50);
    WritePrivateProfileStringW(L"Render",L"ShadowLiftPercent",L"0",settings);
    WritePrivateProfileStringW(L"Render",L"HighlightsPercent",L"100",settings);
    initialize_scene_lighting(settings);
    if(scene_shadow_lift || scene_highlights!=100 || scene_light_color(0x80402010)!=0x80402010)ExitProcess(120);
    *(DWORD *)(image+0x8c98c)=1;*(DWORD *)(image+0x8c9d4)=*(DWORD *)(image+0x89cb0)=0;refresh_race=TRUE;
    const SHORT keys[]={0x0d,0x4e,0x0c,0x4a,0xc9,0xc9,0xd1,0xd1};
    const UINT wanted[]={5,10,5,0,105,110,105,100};
    for(UINT i=0;i<8;++i){
        observed_native_key=0;*(SHORT *)(image+0x66496a)=keys[i];
        ((RefreshVoidFn)(image+0x283f0))();setting_wait();
        const WCHAR *pref=i<4?L"ShadowLiftPercent":L"HighlightsPercent";
        UINT value=i<4?scene_shadow_lift:scene_highlights;
        if(value!=wanted[i] || *(SHORT *)(image+0x66496a)!=-1 || observed_native_key ||
           GetPrivateProfileIntW(L"Render",pref,999,settings)!=wanted[i] ||
           (i<4?scene_highlights!=100:scene_shadow_lift!=0))ExitProcess(121);
    }
    WritePrivateProfileStringW(L"Render",L"ShadowLiftPercent",L"275",settings);
    WritePrivateProfileStringW(L"Render",L"HighlightsPercent",L"80",settings);initialize_scene_lighting(settings);
    if(scene_shadow_lift!=275 || scene_highlights!=80)ExitProcess(122);
    for(UINT strength=0;strength<=300;strength+=5)for(UINT highlights=0;highlights<=300;highlights+=5){
        scene_light_set(strength);scene_highlights_set(highlights);UINT previous=0;
        for(UINT c=0;c<256;++c){UINT y=scene_light_curve[c];if(y<previous)ExitProcess(123);previous=y;}
        if(scene_light_curve[0] || (highlights==100 && scene_light_curve[255]!=255))ExitProcess(124);
    }
    scene_light_key(0x4e);scene_light_key(0xc9);if(scene_shadow_lift!=300 || scene_highlights!=300)ExitProcess(125);
    scene_light_set(0);scene_highlights_set(0);scene_light_key(0x4a);scene_light_key(0xd1);
    if(scene_shadow_lift || scene_highlights)ExitProcess(126);
    scene_highlights_set(100);scene_light_set(100);
    if(scene_light_curve[32]!=56 || scene_light_curve[224]!=227 || scene_light_color(0x80402010)!=0x80643219)ExitProcess(127);
    scene_light_set(0);scene_highlights_set(50);
    if(scene_light_curve[64]!=64 || scene_light_curve[255]!=192)ExitProcess(139);
    scene_highlights_set(150);if(scene_light_curve[160]!=176 || scene_light_curve[32]!=32)ExitProcess(140);
    scene_highlights_set(100);scene_light_set(100);
    static BYTE execute[2048],screen[128],stream_copy[512];LitVertex *v=(LitVertex *)execute;
    const LitVertex source={1,2,3,0,0x80402010,0x12345678,.25f,.75f};
    for(UINT i=0;i<10;++i)v[i]=source;
    v[1].color=0xffffffff;v[6].reserved=TRAIL_VERTEX_TAG;v[7].reserved=SKY_VERTEX_TAG;v[8].reserved=SPRITE_VERTEX_TAG;
    BYTE *stream=execute+1024;UINT length=0;
    length+=scene_test_state(stream+length,27,0);
    length+=scene_test_triangle(stream+length,0,1,2);
    length+=scene_test_state(stream+length,27,1);
    length+=scene_test_state(stream+length,19,3); /* SRCCOLOR */
    length+=scene_test_state(stream+length,20,4); /* INVSRCCOLOR */
    length+=scene_test_triangle(stream+length,2,3,4); /* v2 shared with opaque */
    length+=scene_test_state(stream+length,27,0);
    length+=scene_test_triangle(stream+length,5,6,7);
    length+=scene_test_triangle(stream+length,5,7,8);
    copy(stream_copy,stream,length);
    for(UINT i=0;i<sizeof(screen);++i)screen[i]=(BYTE)i;
    BYTE *saved_screen=*(BYTE **)(image+0x7c9690);*(BYTE **)(image+0x7c9690)=screen;
    *(BYTE **)(image+0x53f190)=execute;*(BYTE **)(image+0x53f1a0)=stream;*(BYTE **)(image+0x631d54)=stream+length;
    *(UINT *)(image+0xc8610)=sizeof(execute);*(UINT *)(image+0x631d50)=10;
    shadows_active=exhaust_active=FALSE;old_finish_transform=fixture_scene_finish;
    finish_transform();
    if(scene_finish_calls!=1 || v[0].color!=0x80643219 || v[1].color!=0xffffffff || v[5].color!=0x80643219)ExitProcess(128);
    for(UINT i=2;i<10;++i)if(i!=5 && v[i].color!=source.color)ExitProcess(141);
    DWORD lifted=v[0].color;v[0].color=source.color;
    if(!equal((BYTE *)v,(const BYTE *)&source,sizeof(source)) || !equal(stream,stream_copy,length))ExitProcess(129);
    for(UINT i=0;i<sizeof(screen);++i)if(screen[i]!=(BYTE)i)ExitProcess(130);
    scene_light_set(300);scene_highlights_set(300);exhaust_active=TRUE;
    finish_transform();
    for(UINT i=2;i<=4;++i)if(v[i].color!=source.color)ExitProcess(142);
    exhaust_active=FALSE;scene_highlights_set(100);scene_light_set(100);v[0]=source;
    *(DWORD *)(image+0x8c9d4)=1;finish_transform();
    if(v[0].color!=source.color || scene_light_key(0x0d) || scene_light_key(0xc9))ExitProcess(131);
    *(SHORT *)(image+0x66496a)=0x0d;observed_native_key=0;detail_keys();if(observed_native_key!=0x0d)ExitProcess(132);
    *(DWORD *)(image+0x8c9d4)=0;*(DWORD *)(image+0x89cb0)=1;
    if(scene_light_key(0x4a) || scene_light_key(0xd1))ExitProcess(133);*(DWORD *)(image+0x89cb0)=0;
    *(DWORD *)(image+0x8c98c)=0;finish_transform();if(v[0].color!=source.color)ExitProcess(134);
    *(DWORD *)(image+0x8c98c)=1;*(UINT *)(image+0x631d50)=33;scene_expect_world_reset=FALSE;
    finish_transform();scene_expect_world_reset=TRUE;if(v[0].color!=source.color)ExitProcess(135);
    *(UINT *)(image+0x631d50)=10;scene_light_set(0);finish_transform();if(v[0].color!=source.color)ExitProcess(136);
    scene_light_set(100);copy(stream,stream_copy,length);*(WORD *)(stream+length-8)=10;
    finish_transform();if(v[0].color!=source.color)ExitProcess(143);
    copy(stream,stream_copy,length);v[0]=source;finish_transform();if(v[0].color!=lifted)ExitProcess(137);
    BYTE point[8]={1,4,1,0,2,0,1,0};
    if(!scene_light_classify(point,sizeof(point),4) || scene_light_usage[0] || scene_light_usage[1]!=2 || scene_light_usage[2]!=2 || scene_light_usage[3])ExitProcess(144);
    BYTE line[8]={2,4,1,0,0,0,3,0};
    if(!scene_light_classify(line,sizeof(line),4) || scene_light_usage[0]!=2 || scene_light_usage[3]!=2)ExitProcess(145);
    setting_wait(); /* the keys' last */
    WritePrivateProfileStringW(L"Render",L"ShadowLiftPercent",L"999",settings);
    WritePrivateProfileStringW(L"Render",L"HighlightsPercent",L"999",settings);initialize_scene_lighting(settings);
    if(scene_shadow_lift || scene_highlights!=100)ExitProcess(138);
    WritePrivateProfileStringW(L"Render",L"ShadowLiftPercent",L"0",settings);
    WritePrivateProfileStringW(L"Render",L"HighlightsPercent",L"100",settings);scene_light_notice=FALSE;
    /* Verify freestanding pow accuracy, YAML per-track parsing, strictly
     * hue-preserving intensity grading, sky_exposure, and non-destructive
     * pure-white directional TRACK.TRF relighting. */
    float p_half=light_pow(0.5f,2.0f),p_sqrt=light_pow(0.25f,0.5f);
    if(p_half<0.249f || p_half>0.251f || p_sqrt<0.499f || p_sqrt>0.501f)ExitProcess(147);
    static const char sample_yaml[]=
        "# comment\n"
        "defaults:\n"
        "  shadows: 0\n"
        "  highlights: 100\n"
        "  exposure: 1.00\n"
        "tracks:\n"
        "  sagarmatha:\n"
        "    exposure: 2.10\n"
        "    contrast: 1.32\n"
        "    gamma: 0.98\n"
        "    sky_exposure: 2.05\n"
        "    track_boost: 1.10\n"
        "    sun_dir: [1.0, 0.0, 0.0]\n"
        "    sun_strength: 1.00\n"
        "    sky_strength: 0.60\n"
        "    shadow_depth: 0.45\n"
        "    shadow_floor: 0.07\n"
        "    shadow_ceil: 0.20\n"
        "  track13:\n"
        "    exposure: 2.20\n"
        "    contrast: 1.30\n"
        "    sky_exposure: 2.25\n";
    UINT ylen=0;while(sample_yaml[ylen])++ylen;
    if(!scene_light_parse_yaml(sample_yaml,ylen) || !scene_yaml_loaded)ExitProcess(148);
    if(scene_shadow_lift || scene_highlights!=100)ExitProcess(149);
    UINT sag=scene_track_slot_for_id(8),val=scene_track_slot_for_id(13),tal=scene_track_slot_for_id(1);
    if(!sag || !val || !tal)ExitProcess(150);
    if(scene_profiles[sag].track_boost<1.09f || scene_profiles[sag].track_boost>1.11f ||
       scene_profiles[val].exposure<2.19f || scene_profiles[val].exposure>2.21f ||
       scene_profiles[val].sky_exposure<2.24f || scene_profiles[val].sky_exposure>2.26f ||
       scene_profiles[tal].exposure!=1.0f || scene_profiles[tal].sky_exposure!=1.0f)ExitProcess(151);
    /* Strictly hue-preserving check: neutral grey stays neutral grey (R==G==B),
     * and colored vertices keep exact channel ratios! */
    scene_light_rebuild_for(sag);
    DWORD g_mid=scene_light_color(0xff404040u),g_col=scene_light_color(0xff603018u);
    if(((g_mid>>16)&255)!=((g_mid>>8)&255) || ((g_mid>>8)&255)!=(g_mid&255))ExitProcess(152);
    if(((g_col>>16)&255)<=0x60 || ((g_col>>8)&255)*2<((g_col>>16)&255)-2 || ((g_col>>8)&255)*2>((g_col>>16)&255)+2)ExitProcess(153);
    /* Directional pure-white sun + tunnel occlusion + non-destructive restore on TRACK.TRF. */
    static BYTE fake_track[32],fake_faces[3*20],fake_cfg[32];
    for(UINT i=0;i<sizeof(fake_track);++i)fake_track[i]=0;
    for(UINT i=0;i<sizeof(fake_faces);++i)fake_faces[i]=0;
    for(UINT i=0;i<sizeof(fake_cfg);++i)fake_cfg[i]=0;
    *(LONG *)(fake_track+4)=3;*(BYTE **)(fake_track+16)=fake_faces;
    /* Face 0: sunlit wall facing +X (toward sun_dir=[1,0,0]), baked grey 70. */
    *(SHORT *)(fake_faces+0*20+8)=4096;fake_faces[0*20+16]=fake_faces[0*20+17]=fake_faces[0*20+18]=70;
    /* Face 1: shaded wall facing -X (away from sun), baked grey 70. */
    *(SHORT *)(fake_faces+1*20+8)=-4096;fake_faces[1*20+16]=fake_faces[1*20+17]=fake_faces[1*20+18]=70;
    /* Face 2: dark tunnel face facing +X, baked 12 (< shadow_floor 0.07*255=18). */
    *(SHORT *)(fake_faces+2*20+8)=4096;fake_faces[2*20+16]=fake_faces[2*20+17]=fake_faces[2*20+18]=12;
    BYTE *saved_track=*(BYTE **)(image+0x65f794),*saved_cfg=*(BYTE **)(image+0x517958);
    *(BYTE **)(image+0x65f794)=fake_track;*(BYTE **)(image+0x517958)=fake_cfg;fake_cfg[1]=8;
    scene_track_faces_ptr=0;scene_track_face_count=0;
    scene_light_apply_track(sag);
    /* Sunlit wall must be much brighter than shaded wall while staying strictly neutral grey; tunnel stays dark. */
    if(fake_faces[0*20+16]<=fake_faces[1*20+16]+45)ExitProcess(154);
    if(fake_faces[0*20+16]!=fake_faces[0*20+17] || fake_faces[0*20+17]!=fake_faces[0*20+18])ExitProcess(155);
    if(fake_faces[1*20+16]!=fake_faces[1*20+17] || fake_faces[1*20+17]!=fake_faces[1*20+18])ExitProcess(156);
    if(fake_faces[2*20+16]>20)ExitProcess(157);
    /* Switching to neutral track restores exact original baked bytes. */
    scene_light_apply_track(tal);
    if(fake_faces[0*20+16]!=70 || fake_faces[1*20+16]!=70 || fake_faces[2*20+16]!=12)ExitProcess(158);
    /* Verify the shipped manifests/lighting.yaml parses cleanly if present. */
    WCHAR game_root[MAX_PATH],yaml_file[MAX_PATH];
    UINT gr_len=GetEnvironmentVariableW(L"WO_TEST_GAME_ROOT",game_root,MAX_PATH);
    if(gr_len && gr_len<MAX_PATH-32) {
        UINT at=0;for(UINT i=0;i<gr_len;++i)yaml_file[at++]=game_root[i];
        const WCHAR *tail=L"\\..\\manifests\\lighting.yaml";while(*tail)yaml_file[at++]=*tail++;
        yaml_file[at]=0;
        if(GetFileAttributesW(yaml_file)!=INVALID_FILE_ATTRIBUTES) {
            if(!scene_light_load_yaml_file(yaml_file,FALSE) || scene_shadow_lift>150 || scene_highlights!=100)ExitProcess(159);
            /* Shipped config enables baked RT and Purkinje dynamic saturation (capped <=1.0x),
             * except Talon's Reach (slot 1), whose offline bake (Preset Y) may set its own saturation. */
            for(UINT s=1;s<SCENE_TRACK_SLOTS;++s) {
                if(scene_profiles[s].rt_mode==SCENE_RT_OFF || (!scene_profiles[s].rt_dynamic_sat && s!=1))ExitProcess(160);
                if(s<=8 && scene_profiles[s].rt_frosting && scene_profiles[s].rt_track_metal!=1.0f)ExitProcess(391); /* every track's road */
            }
            /* By slot: Talon's Reach, Sagarmatha (ice), Valparaiso (least of all), Phenitia Park, Gare d'Europa (rain), Odessa Keys, Vostok Island, Spilskinanke. */
            const SceneTrackProfile *shine=scene_profiles;
            for(UINT s=1;s<=8;++s)if(shine[s].rt_scene_light!=1.0f || shine[s].rt_track_least<=0 || shine[s].rt_track_dry<=0)ExitProcess(445); /* every road keeps some shine */
            if(shine[5].rt_track_wet<1 || shine[5].rt_track_under!=0 || shine[2].rt_track_ice!=1 || shine[5].rt_track_ice!=0)ExitProcess(446);
            for(UINT s=1;s<=8;++s) {
                BOOL damp=s==6 || s==8; /* (Talon's is dry since Preset Y, 2026-12-04: natural light, no wet sheen) */
                if(damp && (shine[s].rt_track_wet<0.2f || shine[s].rt_track_wet>0.6f))ExitProcess(445);
                if((s==1 || s==3 || s==4 || s==7) && shine[s].rt_track_wet>0.1f)ExitProcess(445);
                if(s!=3 && shine[s].rt_track_dry<=shine[3].rt_track_dry)ExitProcess(446);
            }
            /* (Sagarmatha's road is frosted asphalt since Preset C, 2026-12-05: rougher than the mirror ice it was, still smoother than Talon's) */
            if(shine[2].rt_track_ripple!=0 || shine[2].rt_track_rough>=shine[1].rt_track_rough || shine[5].rt_track_ripple<=shine[6].rt_track_ripple)ExitProcess(446);
        }
    }
    /* Verify stray-caster exclusion rules (drones, airships, translucent/water excluded; cliffs/arches kept). */
    if(!rt_is_non_caster("camera_2") || !rt_is_non_caster("AGunit_1_1") || !rt_is_non_caster("zeppelin") ||
       !rt_is_non_caster("quetza_DS") || !rt_is_non_caster("alphabill") || !rt_is_non_caster("wfall") ||
       rt_is_non_caster("cube8_1") || rt_is_non_caster("gantry2") || rt_is_non_caster("pylon4"))ExitProcess(161);
    /* Verify pure-C multi-bounce BVH RT bake: a roof over face 0 casts a real shadow vs open-sky face 1,
     * and 4x4 track subdivision expands 1 quad (4 verts, 2 tris) into 25 verts, 32 tris cleanly. */
    static const char rt_yaml[]=
        "defaults:\n"
        "  exposure: 2.00\n"
        "  contrast: 1.15\n"
        "  rt_mode: day_full\n"
        "  rt_bounces: 3\n"
        "  sun_dir: [0.0, 1.0, 0.0]\n"
        "  rt_sun_boost: 1.20\n"
        "  rt_sky_fill: 0.65\n"
        "  rt_gi_bounce: 0.55\n"
        "  rt_dynamic_sat: true\n";
    UINT rylen=0;while(rt_yaml[rylen])++rylen;
    if(!scene_light_parse_yaml(rt_yaml,rylen))ExitProcess(162);
    static LONG rt_test_verts[12*4];
    static BYTE rt_test_faces[3*20];
    static BYTE rt_test_track[32];
    for(UINT i=0;i<sizeof(rt_test_track);++i)rt_test_track[i]=0;
    for(UINT i=0;i<sizeof(rt_test_faces);++i)rt_test_faces[i]=0;
    /* Wipeout Y-down coords: Y=0 is ground, Y=-600 is roof 600 units above face 0. */
    /* Quad 0 (shadowed ground at X=0..1000, Z=0..1000, Y=0) */
    rt_test_verts[0*4+0]=0;    rt_test_verts[0*4+1]=0;    rt_test_verts[0*4+2]=0;
    rt_test_verts[1*4+0]=1000; rt_test_verts[1*4+1]=0;    rt_test_verts[1*4+2]=0;
    rt_test_verts[2*4+0]=1000; rt_test_verts[2*4+1]=0;    rt_test_verts[2*4+2]=1000;
    rt_test_verts[3*4+0]=0;    rt_test_verts[3*4+1]=0;    rt_test_verts[3*4+2]=1000;
    /* Quad 1 (open-sky sunlit ground at X=4000..5000, Z=0..1000, Y=0) */
    rt_test_verts[4*4+0]=4000; rt_test_verts[4*4+1]=0;    rt_test_verts[4*4+2]=0;
    rt_test_verts[5*4+0]=5000; rt_test_verts[5*4+1]=0;    rt_test_verts[5*4+2]=0;
    rt_test_verts[6*4+0]=5000; rt_test_verts[6*4+1]=0;    rt_test_verts[6*4+2]=1000;
    rt_test_verts[7*4+0]=4000; rt_test_verts[7*4+1]=0;    rt_test_verts[7*4+2]=1000;
    /* Quad 2 (opaque roof directly over Quad 0 at Y=-600, X=-500..1500, Z=-500..1500) */
    rt_test_verts[8*4+0]=-500; rt_test_verts[8*4+1]=-600; rt_test_verts[8*4+2]=-500;
    rt_test_verts[9*4+0]=1500; rt_test_verts[9*4+1]=-600; rt_test_verts[9*4+2]=-500;
    rt_test_verts[10*4+0]=1500;rt_test_verts[10*4+1]=-600;rt_test_verts[10*4+2]=1500;
    rt_test_verts[11*4+0]=-500;rt_test_verts[11*4+1]=-600;rt_test_verts[11*4+2]=1500;
    for(UINT q=0;q<3;++q) {
        *(WORD *)(rt_test_faces+q*20+0)=(WORD)(q*4+0);*(WORD *)(rt_test_faces+q*20+2)=(WORD)(q*4+1);
        *(WORD *)(rt_test_faces+q*20+4)=(WORD)(q*4+2);*(WORD *)(rt_test_faces+q*20+6)=(WORD)(q*4+3);
        *(SHORT *)(rt_test_faces+q*20+10)=-4096; /* Y-up normal (0, +1, 0) */
        rt_test_faces[q*20+15]=1;
        rt_test_faces[q*20+16]=rt_test_faces[q*20+17]=rt_test_faces[q*20+18]=80;
    }
    *(LONG *)(rt_test_track+0)=12;*(LONG *)(rt_test_track+4)=3;
    *(LONG **)(rt_test_track+12)=rt_test_verts;*(BYTE **)(rt_test_track+16)=rt_test_faces;
    BYTE **saved_objs=*(BYTE ***)(image+0x6650fc);
    *(BYTE ***)(image+0x6650fc)=0;
    *(BYTE **)(image+0x65f794)=rt_test_track;
    scene_track_faces_ptr=0;scene_track_face_count=0;rt_baked_valid=FALSE;
    rt_prepare_track(sag);
    if(!rt_baked_valid || !rt_dyn_sat_active)ExitProcess(163);
    /* Open-sky quad 1 center must be much brighter than roof-shadowed quad 0 center,
     * strictly neutral grey (R==G==B), and carry Hunt SUN tag vs Purkinje SHADE tag! */
    DWORD sh_c=rt_track_colors[0*RT_GRID_VERTS+12],su_c=rt_track_colors[1*RT_GRID_VERTS+12];
    UINT sh_r=(sh_c>>16)&255,su_r=(su_c>>16)&255;
    if(su_r<=sh_r+55 || sh_r!=((sh_c>>8)&255) || su_r!=((su_c>>8)&255))ExitProcess(164);
    if(rt_track_tags[0*RT_GRID_VERTS+12]!=1 || rt_track_tags[1*RT_GRID_VERTS+12]!=0)ExitProcess(165);
    /* Verify static per-face track subdivision (zero camera-distance LOD popping):
     * 1) Uniformly sunlit face 1 stays 1x1 in-place (4 verts, 2 tris) with baked 1.0x MID tag.
     * 2) Shadow-edge face (level 2) subdivides 4x4 (25 verts, 32 tris) near camera.
     * 3) Same level-2 face far from camera (>8.5 D3D units) STILL subdivides 4x4 identically.
     * 4) Mixed section (levels 0, 1, 2) emits per-face counts (4 + 9 + 25 = 38 verts, 42 tris). */
    static BYTE sub_entry[96];
    static LitVertex sub_src_v[12];
    static ShadowTriangle sub_src_t[6];
    static ShadowList sub_src_lists[32];
    for(UINT i=0;i<96;++i)sub_entry[i]=0;
    for(UINT i=0;i<32;++i){sub_src_lists[i].count=0;sub_src_lists[i].triangles=0;}
    sub_src_v[0]=(LitVertex){0,0,0,0,0xffffffff,0,0.0f,0.0f};
    sub_src_v[1]=(LitVertex){1,0,0,0,0xffffffff,0,1.0f,0.0f};
    sub_src_v[2]=(LitVertex){1,0,1,0,0xffffffff,0,1.0f,1.0f};
    sub_src_v[3]=(LitVertex){0,0,1,0,0xffffffff,0,0.0f,1.0f};
    sub_src_t[0]=(ShadowTriangle){2,1,0,7};sub_src_t[1]=(ShadowTriangle){3,2,0,7};
    sub_src_lists[0].count=2;sub_src_lists[0].triangles=sub_src_t;
    *(LitVertex **)(sub_entry+0x48)=sub_src_v;*(UINT *)(sub_entry+0x4c)=4;*(ShadowList **)(sub_entry+0x50)=sub_src_lists;
    WORD saved_sets=*(WORD *)(image+0xc8620);*(WORD *)(image+0xc8620)=0;
    rt_begin_track_frame();
    rt_subdivide_track_entry(sub_entry,1,1);
    if(*(UINT *)(sub_entry+0x4c)!=4 || sub_src_v[0].reserved!=RT_BAKED_MID_TAG)ExitProcess(166);
    /* Force level 2 (shadow edge) close to camera -> must subdivide 4x4 (25 verts, 32 tris). */
    rt_track_level[1]=2;
    rt_begin_track_frame();
    rt_subdivide_track_entry(sub_entry,1,1);
    ShadowList *out_lists=*(ShadowList **)(sub_entry+0x50);
    LitVertex *out_verts=*(LitVertex **)(sub_entry+0x48);
    if(*(UINT *)(sub_entry+0x4c)!=RT_GRID_VERTS || !out_lists || out_lists[0].count!=RT_SUB_TRIS ||
       !out_verts || out_verts[12].x<0.49f || out_verts[12].x>0.51f || out_verts[12].reserved!=RT_BAKED_MID_TAG)ExitProcess(167);
    /* Same level-2 face far from camera (>8.5 D3D units) -> must stay 4x4 (no distance LOD pop). */
    sub_src_v[0].x=12.0f;sub_src_v[1].x=13.0f;sub_src_v[2].x=13.0f;sub_src_v[3].x=12.0f;
    *(LitVertex **)(sub_entry+0x48)=sub_src_v;*(UINT *)(sub_entry+0x4c)=4;*(ShadowList **)(sub_entry+0x50)=sub_src_lists;
    rt_begin_track_frame();
    rt_subdivide_track_entry(sub_entry,1,1);
    out_lists=*(ShadowList **)(sub_entry+0x50);
    out_verts=*(LitVertex **)(sub_entry+0x48);
    if(*(UINT *)(sub_entry+0x4c)!=RT_GRID_VERTS || !out_lists || out_lists[0].count!=RT_SUB_TRIS ||
       !out_verts || out_verts[12].x<12.49f || out_verts[12].x>12.51f || out_verts[12].reserved!=RT_BAKED_MID_TAG)ExitProcess(168);
    /* Mixed 3-face section (level 0 + level 1 + level 2) -> emits 4 + 9 + 25 = 38 verts, 2 + 8 + 32 = 42 tris. */
    rt_track_level[0]=0;rt_track_level[1]=1;rt_track_level[2]=2;
    for(UINT q=0;q<3;++q) {
        float ox=20.0f+(float)q*2.0f;
        sub_src_v[q*4+0]=(LitVertex){ox,      0,0,0,0xffffffff,0,0.0f,0.0f};
        sub_src_v[q*4+1]=(LitVertex){ox+1.0f, 0,0,0,0xffffffff,0,1.0f,0.0f};
        sub_src_v[q*4+2]=(LitVertex){ox+1.0f, 0,1,0,0xffffffff,0,1.0f,1.0f};
        sub_src_v[q*4+3]=(LitVertex){ox,      0,1,0,0xffffffff,0,0.0f,1.0f};
        sub_src_t[q*2+0]=(ShadowTriangle){(WORD)(q*4+2),(WORD)(q*4+1),(WORD)(q*4+0),7};
        sub_src_t[q*2+1]=(ShadowTriangle){(WORD)(q*4+3),(WORD)(q*4+2),(WORD)(q*4+0),7};
    }
    sub_src_lists[0].count=6;sub_src_lists[0].triangles=sub_src_t;
    *(LitVertex **)(sub_entry+0x48)=sub_src_v;*(UINT *)(sub_entry+0x4c)=12;*(ShadowList **)(sub_entry+0x50)=sub_src_lists;
    rt_begin_track_frame();
    rt_subdivide_track_entry(sub_entry,0,3);
    out_lists=*(ShadowList **)(sub_entry+0x50);
    out_verts=*(LitVertex **)(sub_entry+0x48);
    if(*(UINT *)(sub_entry+0x4c)!=38u || !out_lists || out_lists[0].count!=42u ||
       !out_verts || out_verts[4+4].x<22.49f || out_verts[4+4].x>22.51f ||
       out_verts[4+9+12].x<24.49f || out_verts[4+9+12].x>24.51f)ExitProcess(175);

    /* Verify real-time BVH ship lighting:
     * Shared ship model rendered at ship 0 (under roof at X=500) vs ship 1 (open sun at X=4500)
     * must shade independently into SHADE vs SUN without mutating the shared source vertices. */
    static BYTE ship_obj[64],ship_skel[80],ship_table[15*240],ship_entries[6*96];
    static LitVertex ship_v[5];
    static ShadowTriangle ship_t[2];
    static ShadowList ship_lists[32];
    for(UINT i=0;i<sizeof(ship_obj);++i)ship_obj[i]=0;
    for(UINT i=0;i<sizeof(ship_skel);++i)ship_skel[i]=0;
    for(UINT i=0;i<sizeof(ship_table);++i)ship_table[i]=0;
    for(UINT i=0;i<sizeof(ship_entries);++i)ship_entries[i]=0;
    for(UINT i=0;i<32;++i){ship_lists[i].count=0;ship_lists[i].triangles=0;}
    /* Top-facing hull quad in native Y-down coords (y = -0.1 above keel y = +0.1 -> normal (0,-1,0) = Y-up +Y) */
    ship_v[0]=(LitVertex){-0.1f,-0.1f,-0.1f,0,0xffb0b0b0,0,0,0};
    ship_v[1]=(LitVertex){ 0.1f,-0.1f,-0.1f,0,0xffb0b0b0,0,1,0};
    ship_v[2]=(LitVertex){ 0.1f,-0.1f, 0.1f,0,0xffb0b0b0,0,1,1};
    ship_v[3]=(LitVertex){-0.1f,-0.1f, 0.1f,0,0xffb0b0b0,0,0,1};
    ship_v[4]=(LitVertex){ 0.0f, 0.1f, 0.0f,0,0xffb0b0b0,0,0,0};
    ship_t[0]=(ShadowTriangle){2,1,0,0};ship_t[1]=(ShadowTriangle){3,2,0,0};
    ship_lists[0].count=2;ship_lists[0].triangles=ship_t;
    *(ShadowList **)(ship_obj+0x1c)=ship_lists;
    *(BYTE **)(ship_obj+0x30)=ship_skel;
    /* Identity skeleton rotation (4096 diagonal) */
    ((SHORT *)ship_skel)[0]=4096;((SHORT *)ship_skel)[4]=4096;((SHORT *)ship_skel)[8]=4096;
    /* Ship 0 under roof (500,-100,500); Ship 1 in open sun (4500,-100,500) */
    for(UINT s=0;s<15;++s){((SHORT *)(ship_table+s*240))[0]=-1;((SHORT *)(ship_table+s*240))[1]=-1;}
    ((SHORT *)(ship_table+0*240))[0]=0;
    ((LONG *)(ship_table+0*240+0x40))[0]=500; ((LONG *)(ship_table+0*240+0x40))[1]=-100;((LONG *)(ship_table+0*240+0x40))[2]=500;
    ((SHORT *)(ship_table+1*240))[0]=0;
    ((LONG *)(ship_table+1*240+0x40))[0]=4500;((LONG *)(ship_table+1*240+0x40))[1]=-100;((LONG *)(ship_table+1*240+0x40))[2]=500;
    BYTE *saved_ships=*(BYTE **)(image+0x518030);
    BYTE *saved_model0=((BYTE **)(image+0x517d00))[0];
    BYTE *saved_entries=render_entries;
    int saved_qcount=*(int *)(image+0x53f19c);
    *(BYTE **)(image+0x518030)=ship_table;
    ((BYTE **)(image+0x517d00))[0]=ship_obj;
    render_entries=ship_entries;
    rt_begin_track_frame();
    /* Submit ship 0 (under roof) */
    ((LONG *)(ship_skel+0x14))[0]=500;((LONG *)(ship_skel+0x14))[1]=-100;((LONG *)(ship_skel+0x14))[2]=500;
    *(LitVertex **)(ship_entries+0*96+0x48)=ship_v;*(UINT *)(ship_entries+0*96+0x4c)=5;
    *(int *)(image+0x53f19c)=1;
    rt_light_ship_entry(ship_obj,0);
    /* Submit ship 1 (open sky, same shared model) */
    ((LONG *)(ship_skel+0x14))[0]=4500;((LONG *)(ship_skel+0x14))[1]=-100;((LONG *)(ship_skel+0x14))[2]=500;
    *(LitVertex **)(ship_entries+1*96+0x48)=ship_v;*(UINT *)(ship_entries+1*96+0x4c)=5;
    *(int *)(image+0x53f19c)=2;
    rt_light_ship_entry(ship_obj,1);
    LitVertex *s0_v=*(LitVertex **)(ship_entries+0*96+0x48);
    LitVertex *s1_v=*(LitVertex **)(ship_entries+1*96+0x48);
    UINT s0_r=(s0_v[0].color>>16)&255,s1_r=(s1_v[0].color>>16)&255;
    if(s0_v==ship_v || s1_v==ship_v || s0_v==s1_v || ship_v[0].color!=0xffb0b0b0 || ship_v[0].reserved!=0)ExitProcess(169);
    if(s1_r<=s0_r+35 || s0_v[0].reserved!=RT_BAKED_SHADE_TAG || s1_v[0].reserved!=RT_BAKED_MID_TAG)ExitProcess(170);
    /* Metal ships: the hull is replaced by its re-cut mesh with no flat colour override, its other
     * layers are queued blended behind it, the stream swaps page and states for them and puts every
     * one back; without pages, or switched off, the ship draws as it did. */
    {
        static BYTE metal_cam[0x50],metal_out[1024];
        SceneTrackProfile *mp=(SceneTrackProfile *)rt_ctx.prof;float keep_metal=mp->rt_ship_metal;
        BYTE *old_cam=*(BYTE **)(image+0x517bf0);BOOL old_pose=refresh_pose_valid,old_dist=distance_active;
        WORD old_sets=*(WORD *)(image+0xc8620);DWORD old_handle=((DWORD *)(image+0xc7910))[0];
        refresh_pose_valid=FALSE;distance_active=TRUE;*(BYTE **)(image+0x517bf0)=metal_cam;*(WORD *)(image+0xc8620)=0;
        ((SHORT *)metal_cam)[0]=((SHORT *)metal_cam)[4]=((SHORT *)metal_cam)[8]=4096;
        ((LONG *)(metal_cam+0x14))[0]=-4500;((LONG *)(metal_cam+0x14))[1]=1600;((LONG *)(metal_cam+0x14))[2]=-500;
        ((DWORD *)(image+0xc7910))[0]=5;
        *(float *)(image+0x8b210+40)=1;
        UINT lum[2]={0,0},tris=ship_lists[0].count;
        for(UINT k=0;k<5;++k){
            BOOL metal=k>=2;LONG px=k==3?500:4500; /* 3: under the roof */
            mp->rt_ship_metal=k==0?0:1;
            ship_metal_pages[0].handle=k==1?0:88;ship_relief_pages[0].handle=k==4?99:0;mp->rt_ship_relief=1;
            ((LONG *)(metal_cam+0x14))[0]=-px;((LONG *)(ship_skel+0x14))[0]=px;
            ((LONG *)(ship_skel+0x14))[1]=-100;((LONG *)(ship_skel+0x14))[2]=500;
            for(UINT f=0;f<(k==3?12u:1u);++f){
                ++ui_present_serial;rt_begin_track_frame();
                for(UINT i=0;i<sizeof(ship_entries);++i)ship_entries[i]=0;
                float *em=(float *)ship_entries;em[0]=em[5]=em[10]=em[15]=1;em[14]=0.37f;
                *(LitVertex **)(ship_entries+0x48)=ship_v;*(UINT *)(ship_entries+0x4c)=5;*(UINT *)(ship_entries+0x58)=1;
                *(ShadowList **)(ship_entries+0x50)=ship_lists;*(int *)(image+0x53f19c)=1;
                rt_light_ship_entry(ship_obj,0);
            }
            const LitVertex *hv=*(LitVertex **)(ship_entries+0x48);
            if(ship_metal_owns(hv)!=metal)ExitProcess(228);
            if(!metal){if(*(int *)(image+0x53f19c)!=1 || *(UINT *)(ship_entries+0x58)!=1)ExitProcess(229);continue;}
            const ShadowList *hl=*(ShadowList **)(ship_entries+0x50);
            if(*(UINT *)(ship_entries+0x58) || *(UINT *)(ship_entries+0x54) || *(UINT *)(ship_entries+0x4c)!=tris*SHIP_PTS ||
               hl[0].count!=tris*SHIP_CUTS || render_stage(ship_entries)!=1)ExitProcess(230);
            for(UINT i=0;i<tris*SHIP_PTS;++i)if(hv[i].reserved!=SHIP_METAL_TAG || hv[i].specular || hv[i].color<0xff000000)ExitProcess(231);
            if(k>=3)lum[k-3]=(hv[0].color>>16&255)+(hv[0].color>>8&255)+(hv[0].color&255);
            UINT relief=0;
            for(int e=1;e<*(int *)(image+0x53f19c);++e){
                const BYTE *x=ship_entries+e*96;const LitVertex *xv=*(LitVertex *const *)(x+0x48);
                if(k==4 && (xv[0].reserved==SHIP_DENT_TAG || xv[0].reserved==SHIP_BUMP_TAG)){ /* the darker first, where the hull is, and even where it is flat */
                    const LitVertex *dv=xv,*bv=*(LitVertex *const *)(x+96+0x48);
                    if(*(UINT *)(x+0x4c)!=tris*SHIP_PTS || *(UINT *)(x+0x54)!=1 || *(UINT *)(x+0x58) || !ship_metal_owns(xv))ExitProcess(567);
                    relief+=xv[0].reserved==SHIP_DENT_TAG?1u:10u;
                    if(xv[0].reserved==SHIP_DENT_TAG)for(UINT i=0;i<tris*SHIP_PTS;++i){
                        float less=(float)(dv[i].color&255)/255.0f,more=(float)(bv[i].color&255)/255.0f,flat=(1-0.5f*less)*(1+0.5f*more);
                        if(bv[i].reserved!=SHIP_BUMP_TAG || dv[i].x!=hv[i].x || bv[i].y!=hv[i].y || bv[i].u!=hv[i].u || bv[i].v!=hv[i].v || rt_fabs(flat-1)>0.02f || rt_fabs(dv[i].u-bv[i].u)>RELIEF_STEP*1.001f)ExitProcess(568);
                    }
                    continue;
                }
                if(*(UINT *)(x+0x54)!=1 || *(UINT *)(x+0x58) || render_stage(x)!=2 || !ship_metal_owns(xv) ||
                   (xv[0].reserved!=SHIP_GLEAM_TAG && xv[0].reserved!=SHIP_MIRROR_TAG && xv[0].reserved!=SHIP_GLASS_TAG && xv[0].reserved!=SHIP_HALO_TAG))ExitProcess(232);
            }
            if(relief!=(k==4?11u:0u))ExitProcess(569);
        }
        if(lum[1]<=lum[0]+20)ExitProcess(233); /* open sky lights it more than the roof does */
        /* Lightning: the sky flashes as one sheet behind the world, only where the game makes a storm;
         * the flash is added to the world's points as the game does, not to layers of light. */
        {
            static BYTE storm[64],fv[4*32];
            BYTE *keep_config=*(BYTE **)(image+0x517958);int keep_at=*(int *)(image+0x53f19c);UINT keep_bd=backdrop_count;
            *(BYTE **)(image+0x517958)=storm;*(int *)(image+0x53f19c)=2;*(int *)(image+0x8bba8)=118;storm[1]=1;
            queue_backdrop_flash();if(*(int *)(image+0x53f19c)!=2)ExitProcess(352); /* Talon's Reach: no storm */
            storm[1]=2;*(int *)(image+0x8bba8)=0;queue_backdrop_flash();if(*(int *)(image+0x53f19c)!=2)ExitProcess(353);
            DWORD last=0;
            for(UINT k=0;k<3;++k){
                static const int level[3]={60,118,228};
                *(int *)(image+0x53f19c)=2;*(int *)(image+0x8bba8)=level[k];queue_backdrop_flash();
                const BYTE *fe=ship_entries+2*96;const LitVertex *q=*(LitVertex *const *)(fe+0x48);
                if(*(int *)(image+0x53f19c)!=3 || q!=backdrop_flash || *(UINT *)(fe+0x54)!=1 || *(UINT *)(fe+0x4c)!=4)ExitProcess(354);
                backdrop_count=4;if(render_stage(fe)!=0)ExitProcess(355); /* behind the world */
                for(UINT i=0;i<4;++i)if(q[i].reserved!=SHIP_HALO_TAG || q[i].color!=q[0].color || (q[0].color&255)<=(last&255))ExitProcess(356);
                last=q[0].color;
            }
            if((last&255)!=228 || (last>>16&255)!=228)ExitProcess(357); /* as bright as the cleared screen then */
            BYTE keep_fade[6];copy(keep_fade,image+0x519292,2);copy(keep_fade+2,image+0x5192dc,4);
            *(SHORT *)(image+0x519292)=0;*(SHORT *)(image+0x5192dc)=0;*(SHORT *)(image+0x5192de)=0;*(int *)(image+0x89c84)=0;*(int *)(image+0x8bba8)=118;
            static const DWORD tags[4]={0,SHIP_METAL_TAG,SHIP_HALO_TAG,ICON_SHINE_TAG};
            for(UINT i=0;i<4;++i){((LitVertex *)fv)[i]=(LitVertex){0};((LitVertex *)fv)[i].reserved=tags[i];((LitVertex *)fv)[i].color=0xff0a141eu;}
            flash_vertices(fv,4);
            for(UINT i=0;i<4;++i)if(((LitVertex *)fv)[i].color!=(i<2?0xff808a94u:0xff0a141eu))ExitProcess(358);
            ((LitVertex *)fv)[0].color=0xffff6432u;flash_vertices(fv,1);
            {DWORD c=((LitVertex *)fv)[0].color;if((c>>16&255)<253 || (c>>8&255)<147 || (c>>8&255)>150 || (c&255)<112 || (c&255)>115)ExitProcess(359);} /* past full it keeps its hue */
            *(int *)(image+0x8bba8)=0;*(SHORT *)(image+0x519292)=*(SHORT *)(image+0x5192dc)=*(SHORT *)(image+0x5192de)=-300;
            flash_vertices(fv,4);
            for(UINT i=0;i<4;++i)if(((LitVertex *)fv)[i].color!=0xff000000u)ExitProcess(360); /* a fade takes them all */
            copy(image+0x519292,keep_fade,2);copy(image+0x5192dc,keep_fade+2,4);
            *(BYTE **)(image+0x517958)=keep_config;*(int *)(image+0x53f19c)=keep_at;backdrop_count=keep_bd;
            /* The load screen's line ends before the place its running number takes. */
            char keep_text[30];copy((BYTE *)keep_text,image+0x8ad10,30);
            loading_text();
            if(!equal(image+0x8ad10,(const BYTE *)"  LOAD          33    33",25))ExitProcess(361);
            loading_text();if(!equal(image+0x8ad10,(const BYTE *)"  LOAD          33    33",25))ExitProcess(362);
            copy(image+0x8ad10,(BYTE *)keep_text,30);
        }
        /* The menus' icons: bigger than a ship, cut at once, spread over buckets that hold
         * them, in their own colours; their layers have pages of their own whatever is bound. */
        {
            static BYTE io[64];static LitVertex iv[780];static ShadowTriangle it[260];static ShadowList il[32];
            WORD keep_sets=*(WORD *)(image+0xc8620);DWORD keep_icon=ship_icon_handle,keep_studio=ship_studio_handle;
            *(WORD *)(image+0xc8620)=7;
            for(UINT i=0;i<260;++i){
                float a=(float)i*0.02f;
                iv[i*3]=(LitVertex){0};iv[i*3].x=a;iv[i*3+1]=iv[i*3];iv[i*3+1].x=a+0.02f;iv[i*3+2]=iv[i*3];iv[i*3+2].y=0.02f;iv[i*3+2].z=0.01f*(float)(i%3);
                for(UINT q=0;q<3;++q)iv[i*3+q].color=0xff402010u;
                it[i]=(ShadowTriangle){(WORD)(i*3+2),(WORD)(i*3+1),(WORD)(i*3),0};
            }
            il[7].count=260;il[7].triangles=it;*(ShadowList **)(io+0x1c)=il;
            ui_present_serial+=2;
            if(ship_mesh(io,iv,780,0.6f))ExitProcess(340); /* not a ship */
            ui_present_serial+=2;
            const ShipMesh *im=ship_mesh_of(io,iv,780,0.6f,TRUE);UINT sum=0; /* there when first asked for: never seen as it was */
            if(!im || ship_mesh_of(io,iv,780,0.6f,TRUE)!=im)ExitProcess(341);
            if(im->tris!=260 || !im->fine_fits || im->canopy_count)ExitProcess(342);
            for(UINT b=0;b<8;++b){
                if(im->lists[1][b].count>1700)ExitProcess(343);
                sum+=im->lists[1][b].count;
                for(UINT i=0;i<im->lists[1][b].count;++i)if(im->lists[1][b].triangles[i].a>=260*SHIP_PTS || im->lists[1][b].triangles[i].c>=260*SHIP_PTS)ExitProcess(344);
            }
            if(sum!=260*SHIP_CUTS || im->lists[0][7].count!=260)ExitProcess(345);
            for(UINT i=0;i<260*SHIP_PTS;++i)if(im->paint[i][0]<0x40 || im->paint[i][0]<im->paint[i][1]*2-4 || im->paint[i][1]<im->paint[i][2]*2-4)ExitProcess(346);
            ship_icon_handle=0;if(ship_mesh_pages(im))ExitProcess(347);
            ship_icon_handle=91;ship_studio_handle=92;if(!ship_mesh_pages(im))ExitProcess(348);
            for(UINT k=0;k<3;++k){
                DWORD want=k==2?92:91,seen=0,tex=99,st[48];
                for(UINT i=0;i<48;++i)st[i]=0;
                st[14]=1;st[19]=st[20]=2;
                LitVertex mv[3];for(UINT i=0;i<3;++i){mv[i]=(LitVertex){0};mv[i].reserved=k==0?ICON_METAL_TAG:(k==1?ICON_GLEAM_TAG:ICON_SHINE_TAG);}
                BYTE in[128];UINT n=scene_test_state(in,18,2);n+=scene_test_state(in+n,1,0);n+=scene_test_triangle(in+n,0,1,2);
                UINT m=rewrite_effect_material(in,n,metal_out,sizeof(metal_out),0,0,(const BYTE *)mv,3,FALSE);
                for(UINT at=0;at<m;){
                    UINT c=*(WORD *)(metal_out+at+2);
                    if(metal_out[at]==8)for(UINT i=0;i<c;++i){DWORD q=*(DWORD *)(metal_out+at+4+i*8),val=*(DWORD *)(metal_out+at+8+i*8);if(q==1)tex=val;else if(q<48)st[q]=val;}
                    if(metal_out[at]==3){
                        ++seen;
                        if(tex!=want || st[27]!=(k?1u:0u) || (k && (st[19]!=2 || st[20]!=2)))ExitProcess(349);
                    }
                    at+=4+metal_out[at+1]*c;
                }
                if(seen!=1 || tex!=0 || st[27] || st[18]!=2)ExitProcess(350);
                clear_effect_tags((BYTE *)mv,3,FALSE);if(mv[0].reserved)ExitProcess(351);
            }
            ship_icon_handle=keep_icon;ship_studio_handle=keep_studio;*(WORD *)(image+0xc8620)=keep_sets;
        }
        /* A ship takes the light of where it is, from the bake under it: its hue, its shadows, and
         * over nothing the game's own colour. It sets off gently, and its engine's light stays. */
        {
            static DWORD road_keep[RT_GRID_VERTS];static BYTE fe[96];ShipShade fs;float target[FIELD_CELLS][4];
            DWORD *road=rt_track_colors+RT_GRID_VERTS;const WORD *fv=(const WORD *)(rt_baked_track_ptr+20);
            RtVec3 c=rv3(0,0,0),over;float *fm=(float *)fe,seen[3];BOOL keep_valid=ship_field[5].valid;float keep_dt=ship_frame_seconds;
            for(UINT i=0;i<4;++i)c=rv3_add(c,rv3_mul(rt_tr_verts[fv[i]],0.25f));
            over=rv3_add(c,rv3(0,300,0));
            for(UINT i=0;i<RT_GRID_VERTS;++i)road_keep[i]=road[i];
            for(UINT i=0;i<96;++i)fe[i]=0;
            fm[0]=fm[5]=fm[10]=fm[15]=1;*(UINT *)(fe+0x58)=1;
            /* between the bake's samples */
            for(UINT i=0;i<RT_GRID_VERTS;++i)road[i]=0xff000000u|0x10101u*(i%RT_GRID*63u);
            ship_face_light(1,rt_tr_verts[fv[0]],seen);if(seen[0]>0.01f)ExitProcess(322);
            ship_face_light(1,rt_tr_verts[fv[1]],seen);if(seen[0]<0.94f)ExitProcess(323);
            ship_face_light(1,c,seen);if(seen[0]<0.20f || seen[0]>0.28f)ExitProcess(324);
            ship_face_light(1,rv3_add(c,rv3(90000,0,90000)),seen);if(seen[0]<-0.01f || seen[0]>1.01f)ExitProcess(325);
            /* white, green, nearly dark: each whole on arrival */
            static const DWORD lights[3]={0xffffffffu,0xff093e24u,0xff0a0606u};
            for(UINT k=0;k<3;++k){
                for(UINT i=0;i<RT_GRID_VERTS;++i)road[i]=lights[k];
                for(UINT q=0;q<3;++q)fe[0x5c+q]=k==0?255:(BYTE)(lights[k]>>(16-q*8));
                ship_field[5].valid=FALSE;ship_shade_setup(&fs,fe,(const float *)(image+0x8b210),0);
                for(UINT q=0;q<3;++q)if(fs.cell[0][q]!=1.0f || fs.sun_weight!=0)ExitProcess(326);
                ship_field_update(5,&fs,fe,over,FALSE,2);
                for(UINT i=0;i<FIELD_CELLS;++i){
                    const float *t=fs.cell[i];
                    if(t[3]!=0)ExitProcess(327);
                    if(k==0)for(UINT q=0;q<3;++q)if(t[q]<0.97f || t[q]>1.03f)ExitProcess(328);
                    if(k==1 && (t[1]<t[0]*20 || t[1]<t[2]*2.5f || t[1]<0.30f))ExitProcess(329);
                    if(k==2 && (t[0]>0.40f || t[0]<0.04f))ExitProcess(330);
                }
                if(k==1)for(UINT i=0;i<FIELD_CELLS;++i)for(UINT q=0;q<4;++q)target[i][q]=fs.cell[i][q];
            }
            /* white to green: no step in how it moves, and it gets there */
            ship_frame_seconds=1.0f/60.0f;
            for(UINT i=0;i<RT_GRID_VERTS;++i)road[i]=0xffffffffu;
            for(UINT q=0;q<3;++q)fe[0x5c+q]=255;
            ship_field[5].valid=FALSE;ship_field_update(5,&fs,fe,over,FALSE,12);
            for(UINT i=0;i<RT_GRID_VERTS;++i)road[i]=0xff093e24u;
            for(UINT q=0;q<3;++q)fe[0x5c+q]=(BYTE)(0xff093e24u>>(16-q*8));
            float before=fs.cell[4][0],speed=0;
            for(UINT f=0;f<90;++f){
                ship_field_update(5,&fs,fe,over,FALSE,f%2?12u:4u);
                float move=before-fs.cell[4][0];
                if(move<-0.001f || move-speed>0.06f || speed-move>0.06f)ExitProcess(331);
                before=fs.cell[4][0];speed=move;
            }
            for(UINT i=0;i<FIELD_CELLS;++i)for(UINT q=0;q<3;++q)if(rt_fabs(fs.cell[i][q]-target[i][q])>0.02f)ExitProcess(332);
            /* over nothing */
            ship_field[5].valid=FALSE;ship_field_update(5,&fs,fe,rv3(900000,5000,900000),FALSE,12);
            if(fs.cell[0][1]<fs.cell[0][0]*4)ExitProcess(333);
            *(UINT *)(fe+0x58)=0;ship_field[5].valid=FALSE;ship_field_update(5,&fs,fe,rv3(900000,5000,900000),FALSE,12);
            for(UINT q=0;q<3;++q)if(fs.cell[7][q]<0.97f || fs.cell[7][q]>1.03f)ExitProcess(334);
            /* between the places, past their edges too */
            for(UINT i=0;i<FIELD_CELLS;++i)for(UINT q=0;q<4;++q)fs.cell[i][q]=(float)i;
            float at[4];
            _mm_storeu_ps(at,ship_field_at(&fs,rv3(-1,0,-1)));if(rt_fabs(at[0])>0.001f)ExitProcess(335);
            _mm_storeu_ps(at,ship_field_at(&fs,rv3(1,0,1)));if(rt_fabs(at[3]-11)>0.001f)ExitProcess(336);
            _mm_storeu_ps(at,ship_field_at(&fs,rv3(0,0,0)));if(rt_fabs(at[1]-5.5f)>0.01f)ExitProcess(337);
            /* on the hull itself, as drawn */
            UINT hull[2][3]={{0,0,0},{0,0,0}};
            mp->rt_ship_metal=1;ship_metal_pages[0].handle=88;
            ((LONG *)(metal_cam+0x14))[0]=-4500;((LONG *)(ship_skel+0x14))[0]=4500;
            for(UINT k=0;k<2;++k){
                for(UINT i=0;i<rt_baked_face_count*RT_GRID_VERTS;++i)if(i>=RT_GRID_VERTS && i<2*RT_GRID_VERTS)rt_track_colors[i]=lights[k];
                ship_field[0].valid=ship_field[1].valid=FALSE;
                ++ui_present_serial;rt_begin_track_frame();
                for(UINT i=0;i<sizeof(ship_entries);++i)ship_entries[i]=0;
                float *em=(float *)ship_entries;em[0]=em[5]=em[10]=em[15]=1;em[14]=0.37f;
                *(LitVertex **)(ship_entries+0x48)=ship_v;*(UINT *)(ship_entries+0x4c)=5;*(UINT *)(ship_entries+0x58)=1;
                for(UINT q=0;q<3;++q)ship_entries[0x5c+q]=k==0?255:(BYTE)(lights[k]>>(16-q*8));
                *(ShadowList **)(ship_entries+0x50)=ship_lists;*(int *)(image+0x53f19c)=1;
                rt_light_ship_entry(ship_obj,0);
                const LitVertex *hv=*(LitVertex **)(ship_entries+0x48);
                if(!ship_metal_owns(hv))ExitProcess(338);
                for(UINT i=0;i<tris*SHIP_PTS;++i)for(UINT q=0;q<3;++q)hull[k][q]+=hv[i].color>>(16-q*8)&255;
            }
            if(hull[1][1]<hull[1][0]*3 || hull[1][1]<hull[1][2]+hull[1][2]/3 || hull[0][1]>hull[0][0]*2 || hull[1][1]*2<hull[0][1]/2)ExitProcess(339);
            for(UINT i=0;i<RT_GRID_VERTS;++i)road[i]=road_keep[i];
            ship_field[0].valid=ship_field[1].valid=FALSE;ship_field[5].valid=keep_valid;ship_frame_seconds=keep_dt;
        }
        for(UINT k=0;k<3;++k){
            DWORD tag=k==0?SHIP_METAL_TAG:(k==1?SHIP_GLEAM_TAG:SHIP_MIRROR_TAG),want=k==2?77:88,seen=0,tex=0,st[48];
            for(UINT i=0;i<48;++i)st[i]=0;
            st[19]=st[20]=2;st[14]=1;ship_sky_handle=77;
            LitVertex mv[3];for(UINT i=0;i<3;++i){mv[i]=(LitVertex){0};mv[i].reserved=tag;}
            BYTE in[128];UINT n=scene_test_state(in,18,2);n+=scene_test_state(in+n,1,5);n+=scene_test_triangle(in+n,0,1,2);
            UINT m=rewrite_effect_material(in,n,metal_out,sizeof(metal_out),0,0,(const BYTE *)mv,3,FALSE);
            for(UINT at=0;at<m;){
                UINT c=*(WORD *)(metal_out+at+2);
                if(metal_out[at]==8)for(UINT i=0;i<c;++i){DWORD s=*(DWORD *)(metal_out+at+4+i*8),val=*(DWORD *)(metal_out+at+8+i*8);if(s==1)tex=val;else if(s<48)st[s]=val;}
                if(metal_out[at]==3){
                    ++seen;
                    if(tex!=want || st[27]!=(k?1u:0u) || st[18]!=6 || st[29]!=(k==1?1u:0u))ExitProcess(234); /* its highlights' own colour is added */
                    if(k==0 && (st[19]!=2 || st[20]!=2 || st[14]!=1))ExitProcess(235);
                    if(k==1 && (st[19]!=2 || st[20]!=2))ExitProcess(236);
                    if(k==2 && (st[19]!=9 || st[20]!=2))ExitProcess(237);
                }
                at+=4+metal_out[at+1]*c;
            }
            if(seen!=1 || tex!=5 || st[27] || st[29] || st[18]!=2 || st[19]!=2 || st[20]!=2 || st[14]!=1)ExitProcess(238);
            clear_effect_tags((BYTE *)mv,3,FALSE);if(mv[0].reserved)ExitProcess(239);
        }
        ship_relief_pages[0].handle=0;
        for(UINT k=0;k<3;++k){ /* its relief, through the rewriter; a page that has none draws nothing */
            DWORD seen=0,tex=0,st[48];
            for(UINT i=0;i<48;++i)st[i]=0;
            st[19]=st[20]=2;st[14]=1;
            DWORD old=((DWORD *)(image+0xc7910))[0];((DWORD *)(image+0xc7910))[0]=5;ship_relief_pages[0].handle=k==2?0:99;
            LitVertex mv[3];for(UINT i=0;i<3;++i){mv[i]=(LitVertex){0};mv[i].reserved=k==1?SHIP_BUMP_TAG:SHIP_DENT_TAG;}
            BYTE in[128];UINT n=scene_test_state(in,18,2);n+=scene_test_state(in+n,1,5);n+=scene_test_triangle(in+n,0,1,2);
            UINT m=rewrite_effect_material(in,n,metal_out,sizeof(metal_out),0,0,(const BYTE *)mv,3,FALSE);
            for(UINT at=0;at<m;){
                UINT c=*(WORD *)(metal_out+at+2);
                if(metal_out[at]==8)for(UINT i=0;i<c;++i){DWORD s=*(DWORD *)(metal_out+at+4+i*8),val=*(DWORD *)(metal_out+at+8+i*8);if(s==1)tex=val;else if(s<48)st[s]=val;}
                if(metal_out[at]==3){
                    ++seen; /* (darker: nothing of its own, what is there less its picture; lighter: as much of what is there) */
                    if(tex!=99 || st[27]!=1 || st[18]!=6 || st[14]!=0 || st[19]!=(k?9u:1u) || st[20]!=(k?2u:4u))ExitProcess(570);
                }
                at+=4+metal_out[at+1]*c;
            }
            if(k==2?seen!=0:(seen!=1 || tex!=5 || st[27] || st[18]!=2 || st[19]!=2 || st[20]!=2 || st[14]!=1))ExitProcess(571);
            if(light_layer(mv[0].reserved))ExitProcess(572); /* a share of what is under it: a flash is in that */
            clear_effect_tags((BYTE *)mv,3,FALSE);if(mv[0].reserved)ExitProcess(573);
            ((DWORD *)(image+0xc7910))[0]=old;ship_relief_pages[0].handle=0;
        }
        { /* The ways a page runs over a panel, mirrored or not; none where it has no extent. */
            static ShipMesh wm;
            wm.pos[0]=rv3(0,0,0);wm.pos[1]=rv3(2,0,0);wm.pos[2]=rv3(0,3,0);
            wm.uv[0][0]=0;wm.uv[0][1]=0;wm.uv[1][0]=0.5f;wm.uv[1][1]=0;wm.uv[2][0]=0;wm.uv[2][1]=0.5f;
            ship_mesh_ways(&wm,0);
            if(rt_fabs(wm.ways[0][0].x-1)>1e-4f || rt_fabs(wm.ways[0][1].y-1)>1e-4f)ExitProcess(574);
            wm.uv[1][0]=-0.5f;ship_mesh_ways(&wm,0);
            if(rt_fabs(wm.ways[0][0].x+1)>1e-4f || rt_fabs(wm.ways[0][1].y-1)>1e-4f)ExitProcess(575);
            wm.uv[1][0]=0;ship_mesh_ways(&wm,0);
            if(wm.ways[0][0].x || wm.ways[0][1].y)ExitProcess(576);
        }
        { /* A thin dark line is cut, a thin light one stands up, as deep in dark paint as in light, and a broad shape is flat. */
            static float tone[RELIEF_SIZE*RELIEF_SIZE],a[RELIEF_SIZE*RELIEF_SIZE],by[RELIEF_SIZE*RELIEF_SIZE],deep[RELIEF_SIZE*RELIEF_SIZE],tall[RELIEF_SIZE*RELIEF_SIZE];
            for(UINT y=0;y<RELIEF_SIZE;++y)for(UINT x=0;x<RELIEF_SIZE;++x){
                float v=x<256?0.8f:0.2f;
                if(y>=100 && y<102)v*=0.5f;
                if(y>=200 && y<202)v*=1.8f; /* (a stain is no line) */
                if(y>=300 && y<360)v*=0.5f;
                tone[y*RELIEF_SIZE+x]=v;
            }
            relief_spread(tone,a,by,1);relief_spread(a,deep,by,-1);relief_spread(tone,a,by,-1);relief_spread(a,tall,by,1);
            float cut[2]={0,0},up[2]={0,0},plain[2]={0,0},broad[2]={0,0};
            for(UINT s=0;s<2;++s)for(UINT x=0;x<64;++x){
                int at=(int)(s?384+x:64+x);
                cut[s]+=relief_height(tone,tall,deep,at,100)/64;up[s]+=relief_height(tone,tall,deep,at,200)/64;
                plain[s]+=relief_height(tone,tall,deep,at,50)/64;broad[s]+=relief_height(tone,tall,deep,at,330)/64;
            }
            if(cut[0]>plain[0]-0.25f || cut[1]>plain[1]-0.20f || up[0]<plain[0]+0.03f || up[1]<plain[1]+0.03f || rt_fabs(broad[0]-plain[0])>0.05f || rt_fabs(plain[0]-0.5f)>0.05f)ExitProcess(577);
        }
        /* A canopy's panes are glass, its frame and paint are not. */
        const BYTE pane[4]={255,230,220,255},frame[4]={90,10,5,255},grey[4]={180,180,178,255},red[4]={20,15,150,255},blue[4]={110,50,40,255},orange[4]={20,90,170,255};
        if(ship_canopy_glass(24,pane)<0.95f || ship_canopy_glass(24,frame)>0.05f || ship_canopy_glass(28,grey)<0.95f ||
           ship_canopy_glass(28,red)>0.05f || ship_canopy_glass(52,blue)<0.95f || ship_canopy_glass(52,orange)>0.05f)ExitProcess(240);
        /* Grit stays a texture: no direction, never far from 1. */
        float rows=0,columns=0;
        for(int y=0;y<128;++y)for(int x=0;x<128;++x){
            float g=ship_grit(x,y),gx=ship_grit(x+1,y)-g,gy=ship_grit(x,y+1)-g;
            if(g<0.85f || g>1.15f)ExitProcess(241);
            rows+=gx*gx;columns+=gy*gy;
        }
        if(rows>columns*1.25f || columns>rows*1.25f)ExitProcess(242);
        for(UINT i=0;i<200;++i)if(ship_shown((i+1)*0.04f)<ship_shown(i*0.04f))ExitProcess(243);
        if(ship_shown(1)<0.995f || ship_shown(1)>1.005f)ExitProcess(244);
        /* The light never steps: rays that all change at once move it a little each frame, and a
         * full turn of a mirrored direction changes it smoothly. */
        {
            ShipProbe *pr=ship_probe+14;float was[3],now[3],most=0;
            ship_rays_init();
            for(UINT i=0;i<SHIP_RAYS;++i)for(UINT q=0;q<3;++q)pr->light[i][q]=0.1f;
            ship_probe_fit(pr,0,0,0,1);rgb_store(was,ship_probe_light(pr,rv3(0,1,0)));
            if(was[0]<0.08f || was[0]>0.12f)ExitProcess(252);
            for(UINT i=0;i<SHIP_RAYS;++i)for(UINT q=0;q<3;++q)pr->light[i][q]=2.0f;
            ship_probe_fit(pr,0,0,0,0.045f);rgb_store(now,ship_probe_light(pr,rv3(0,1,0)));
            if(now[0]-was[0]>0.10f || now[0]<=was[0])ExitProcess(253);
            for(UINT i=0;i<SHIP_RAYS;++i)for(UINT q=0;q<3;++q)pr->light[i][q]=ship_ray[i].x>0.3f?1.5f:0.02f;
            ship_probe_fit(pr,0,0,0,1);
            for(UINT i=0;i<=720;++i){float sn,cs;rt_sincos(i*0.00872665f,&sn,&cs);rgb_store(now,ship_probe_light(pr,rv3(cs,0.2f*sn,sn)));
                if(i && rt_fabs(now[0]-was[0])>most)most=rt_fabs(now[0]-was[0]);was[0]=now[0];}
            if(most>0.02f)ExitProcess(254);
            pr->valid=FALSE;
        }
        /* Rounding: over a shallow crease both panels carry the same normal along their shared edge,
         * over a right angle they keep their own; their points on it are the same to the last bit;
         * and a panel bends more the rounder it is asked to be. */
        {
            static LitVertex rv[12];static ShadowTriangle rt[4]={{0,1,2,0},{3,4,5,0},{6,7,8,0},{9,10,11,0}};
            static ShadowList rl[32];static BYTE ro[64];float bend[2];
            for(UINT i=0;i<12;++i)rv[i]=(LitVertex){0};
            /* 0: level; 1: 35 degrees down over x=0; 2, 3: a separate pair at a right angle */
            rv[0].z=-.1f;rv[1].z=.1f;rv[2].x=.2f;
            rv[3].z=.1f;rv[4].z=-.1f;rv[5].x=-.18f;rv[5].y=.126f;
            for(UINT i=6;i<12;++i)rv[i].x=3;
            rv[6].z=-.1f;rv[7].z=.1f;rv[8].x=3.2f;rv[9].z=.1f;rv[10].z=-.1f;rv[11].y=.2f;
            rl[0].count=4;rl[0].triangles=rt;*(ShadowList **)(ro+0x1c)=rl;
            for(UINT k=0;k<2;++k){
                ++ui_present_serial;
                const ShipMesh *rm=ship_mesh(ro,rv,12,k?1.0f:0.0f);
                if(!rm || rm->tris!=4)ExitProcess(257);
                const RtVec3 *rn=rm->normal,*rp=rm->pos;
                /* edge 0-1 of the first is edge 1-0 of the second */
                if(rp[3].x!=rp[SHIP_PTS+4].x || rp[3].y!=rp[SHIP_PTS+4].y || rp[3].z!=rp[SHIP_PTS+4].z)ExitProcess(258);
                float same=rv3_dot(rn[3],rn[SHIP_PTS+4]),apart=rv3_dot(rn[2*SHIP_PTS+3],rn[3*SHIP_PTS+4]);
                if(k && rt_fabs(same)<0.999f)ExitProcess(259);
                if(k && rt_fabs(apart)>0.97f)ExitProcess(260);
                bend[k]=rt_fabs(rv3_dot(rn[9],rm->face[0]));
                for(UINT i=0;i<4*SHIP_PTS;++i){float l=rv3_dot(rn[i],rn[i]);if(l<0.99f || l>1.01f)ExitProcess(261);}
            }
            if(bend[1]>=bend[0])ExitProcess(262);
        }
        /* Metal track: off, a section draws as baked; on, a near face is cut finer on the very surface
         * it had, a face of two tones keeps each baked triangle's tone, the added layer uses the same
         * points, and what the light does stays off the bake. */
        {
            static BYTE sec[156],tent[8*96];static LitVertex tsrc[4];static ShadowTriangle ttri[2]={{2,1,0,7},{3,2,0,7}};static ShadowList tls[32];
            static BYTE tkeep[RT_GRID_VERTS];
            BYTE *tr=*(BYTE **)(image+0x65f794),*keep_secs=*(BYTE **)(tr+0x14),*keep_q=render_entries;LONG keep_n=*(LONG *)(tr+8);BYTE keep_level=rt_track_level[1];
            float keep_tm=mp->rt_track_metal,keep_sm=mp->rt_scene_metal;int keep_count=*(int *)(image+0x53f19c);
            for(UINT i=0;i<156;++i)sec[i]=0;
            *(BYTE **)(sec+8)=sec; /* in memory: an address */
            ((LONG *)(sec+12))[0]=4500;((LONG *)(sec+12))[2]=500;*(WORD *)(sec+0x8e)=0;*(WORD *)(sec+0x90)=(WORD)rt_baked_face_count;
            *(LONG *)(tr+8)=1;*(BYTE **)(tr+0x14)=sec;
            for(UINT i=0;i<32;++i){tls[i].count=0;tls[i].triangles=0;}
            tls[0].count=2;tls[0].triangles=ttri;
            const WORD *tfv=(const WORD *)(rt_baked_track_ptr+20);
            for(UINT i=0;i<4;++i){RtVec3 q=rt_tr_verts[tfv[i]];tsrc[i]=(LitVertex){0};tsrc[i].x=q.x/4096;tsrc[i].y=-q.y/4096;tsrc[i].z=q.z/4096;tsrc[i].u=(i==1||i==2)?1.0f:0.0f;tsrc[i].v=i>=2?1.0f:0.0f;}
            for(UINT i=0;i<RT_GRID_VERTS;++i)tkeep[i]=rt_track_tags[RT_GRID_VERTS+i];
            render_entries=tent;
            float whole=0;
            for(UINT k=0;k<3;++k){
                mp->rt_track_metal=k?1.0f:0.0f;mp->rt_scene_metal=0;
                rt_track_level[1]=k==2?1:0;
                for(UINT i=0;i<RT_GRID_VERTS;++i)rt_track_tags[RT_GRID_VERTS+i]=k==2 && i%RT_GRID>=3?1:0;
                track_metal_forget();++ui_present_serial;rt_begin_track_frame();
                for(UINT i=0;i<sizeof(tent);++i)tent[i]=0;
                for(UINT round=0;round<2;++round){
                    *(LitVertex **)(tent+0x48)=tsrc;*(UINT *)(tent+0x4c)=4;*(ShadowList **)(tent+0x50)=tls;*(int *)(image+0x53f19c)=1;
                    rt_subdivide_track_entry(tent,1,1);
                    if(!k){if(track_metal_built || *(LitVertex **)(tent+0x48)!=tsrc || *(UINT *)(tent+0x4c)!=4 || *(int *)(image+0x53f19c)!=1)ExitProcess(266);continue;}
                    if(!round){if(!track_metal_built)ExitProcess(267);for(UINT w=0;w<3 && !track_metal_ready;++w)track_metal_probes();if(!track_probe[0].ready || track_metal_share!=1)ExitProcess(267);track_metal_ready=TRUE;track_metal_share=1;++ui_present_serial;rt_begin_track_frame();}
                }
                if(!k)continue;
                const LitVertex *tv=*(LitVertex **)(tent+0x48);const ShadowList *tl=*(ShadowList **)(tent+0x50);UINT tn=*(UINT *)(tent+0x4c);
                if(tn!=(k==1?25u:72u) || tl[0].count!=32u || *(UINT *)(tent+0x54))ExitProcess(268);
                float area=0;
                for(UINT i=0;i<tl[0].count;++i){
                    const ShadowTriangle *t3=tl[0].triangles+i;const LitVertex *a=tv+t3->a,*b=tv+t3->b,*c=tv+t3->c;
                    if(t3->a>=tn || t3->b>=tn || t3->c>=tn || t3->flags!=7)ExitProcess(269);
                    RtVec3 x=rv3_sub(rv3(b->x,b->y,b->z),rv3(a->x,a->y,a->z)),y=rv3_sub(rv3(c->x,c->y,c->z),rv3(a->x,a->y,a->z)),z=rv3_cross(x,y);
                    area+=light_sqrt(rv3_dot(z,z))*0.5f;
                    if(a->reserved!=b->reserved || a->reserved!=c->reserved || !rt_is_baked_tag(a->reserved) || a->specular)ExitProcess(270);
                }
                RtVec3 e1=rv3_sub(rv3(tsrc[1].x,tsrc[1].y,tsrc[1].z),rv3(tsrc[0].x,tsrc[0].y,tsrc[0].z)),e2=rv3_sub(rv3(tsrc[3].x,tsrc[3].y,tsrc[3].z),rv3(tsrc[0].x,tsrc[0].y,tsrc[0].z)),e3=rv3_cross(e1,e2);
                whole=light_sqrt(rv3_dot(e3,e3));
                if(area<whole*0.999f || area>whole*1.001f)ExitProcess(271);
                for(UINT i=0;i<tn;++i){ /* on the face, its picture where it was */
                    RtVec3 d=rv3_sub(rv3(tv[i].x,tv[i].y,tv[i].z),rv3(tsrc[0].x,tsrc[0].y,tsrc[0].z));
                    float u=rv3_dot(d,e1)/rv3_dot(e1,e1),w=rv3_dot(d,e2)/rv3_dot(e2,e2),off=rv3_dot(d,e3);
                    if(u<-0.001f || u>1.001f || w<-0.001f || w>1.001f || rt_fabs(off)>0.0001f || rt_fabs(tv[i].u-u)>0.002f || rt_fabs(tv[i].v-w)>0.002f)ExitProcess(272);
                    if((tv[i].color>>24)!=255)ExitProcess(273);
                }
                if(*(int *)(image+0x53f19c)>1){
                    const BYTE *g=tent+96;const LitVertex *gv=*(LitVertex *const *)(g+0x48);
                    if(*(UINT *)(g+0x4c)!=tn || *(UINT *)(g+0x54)!=1 || render_stage(g)!=2 || render_stage(tent)!=1)ExitProcess(274);
                    for(UINT i=0;i<tn;++i)if(gv[i].reserved!=TRACK_GLEAM_TAG || gv[i].x!=tv[i].x || gv[i].y!=tv[i].y || gv[i].z!=tv[i].z)ExitProcess(275);
                }
                if(k==2){UINT tones=0;for(UINT i=0;i<tn;++i)tones|=tv[i].reserved==RT_BAKED_SHADE_TAG?1u:(tv[i].reserved==RT_BAKED_SUN_TAG?2u:4u);if(tones!=6u)ExitProcess(276);}
            }
            /* The game hands its points over moved by the camera's place: the light is the same, and is there. */
            {
                static DWORD seen_colour[81];UINT lit=0;
                rt_track_level[1]=0;for(UINT i=0;i<RT_GRID_VERTS;++i)rt_track_tags[RT_GRID_VERTS+i]=0;
                float keep_sky=mp->rt_track_shine;
                mp->rt_track_metal=1;mp->rt_track_shine=0; /* the metal alone: with the sky on it, it is about as light as the bake */
                for(UINT round=0;round<2;++round){
                    static LitVertex moved_src[4];
                    for(UINT i=0;i<4;++i){moved_src[i]=tsrc[i];if(round){moved_src[i].x-=4500.0f/4096;moved_src[i].y+=1600.0f/4096;moved_src[i].z-=500.0f/4096;}}
                    track_metal_ready=TRUE;track_metal_share=1;++ui_present_serial;rt_begin_track_frame();
                    for(UINT i=0;i<sizeof(tent);++i)tent[i]=0;
                    *(LitVertex **)(tent+0x48)=moved_src;*(UINT *)(tent+0x4c)=4;*(ShadowList **)(tent+0x50)=tls;*(int *)(image+0x53f19c)=1;
                    rt_subdivide_track_entry(tent,1,1);
                    const LitVertex *mv=*(LitVertex **)(tent+0x48);
                    if(*(UINT *)(tent+0x4c)!=25u)ExitProcess(288);
                    for(UINT i=0;i<25;++i){
                        if(!round){seen_colour[i]=mv[i].color;if(((mv[i].color^rt_track_colors[RT_GRID_VERTS+12])&0xf8f8f8u))++lit;continue;}
                        for(UINT z=0;z<24;z+=8){int d=(int)(mv[i].color>>z&255)-(int)(seen_colour[i]>>z&255);if(d>2 || d<-2)ExitProcess(289);}
                        if(mv[i].x>tsrc[0].x+4 || mv[i].x<tsrc[0].x-4)ExitProcess(290);
                    }
                    if(!round && lit<12)ExitProcess(291); /* the metal shows */
                }
                mp->rt_track_shine=keep_sky;
            }
            /* The added layer: its own texture, additive, the sheen on for it alone. */
            {
                DWORD seen=0,tex=0,st[48];for(UINT i=0;i<48;++i)st[i]=0;
                st[19]=st[20]=2;st[14]=1;
                LitVertex mv[3];for(UINT i=0;i<3;++i){mv[i]=(LitVertex){0};mv[i].reserved=TRACK_GLEAM_TAG;}
                BYTE in[128];UINT n=scene_test_state(in,18,2);n+=scene_test_state(in+n,1,5);n+=scene_test_triangle(in+n,0,1,2);
                UINT m=rewrite_effect_material(in,n,metal_out,sizeof(metal_out),0,0,(const BYTE *)mv,3,FALSE);
                for(UINT at=0;at<m;){
                    UINT c=*(WORD *)(metal_out+at+2);
                    if(metal_out[at]==8)for(UINT i=0;i<c;++i){DWORD s=*(DWORD *)(metal_out+at+4+i*8),val=*(DWORD *)(metal_out+at+8+i*8);if(s==1)tex=val;else if(s<48)st[s]=val;}
                    if(metal_out[at]==3){++seen;if(tex!=5 || st[27]!=1 || st[19]!=2 || st[20]!=4 || st[14] || st[29]!=1 || st[18]!=2)ExitProcess(277);}
                    at+=4+metal_out[at+1]*c;
                }
                if(seen!=1 || tex!=5 || st[27] || st[29] || st[18]!=2 || st[14]!=1)ExitProcess(278);
                clear_effect_tags((BYTE *)mv,3,FALSE);if(mv[0].reserved)ExitProcess(279);
            }
            /* By day a wet road has the sky on it: brighter where the bake lets light through,
             * in its own colour, and not where it lets none. */
            {
                UINT keep_mode=mp->rt_mode;float keep_shine=mp->rt_track_shine,got[3][2][3];
                static const float paints[3][3]={{0.004f,0.004f,0.004f},{0.40f,0.25f,0.15f},{0.30f,0.30f,0.30f}};
                static TrackLight none;
                track_profile=mp;mp->rt_mode=SCENE_RT_DAY_FULL;mp->rt_track_metal=1;track_metal_share=1;
                for(UINT i=0;i<3;++i)for(UINT on=0;on<2;++on){
                    TrackPoint pt={0};
                    pt.p=rv3_add(track_eye,rv3(0,-300,900));pt.n=rv3(0,1,0);
                    for(UINT q=0;q<3;++q)pt.c[q]=paints[i][q];
                    mp->rt_track_shine=(float)on;
                    track_shade(&pt,&none,&none,0,1,0,1,1);
                    for(UINT q=0;q<3;++q)got[i][on][q]=pt.base[q];
                }
                for(UINT q=0;q<3;++q){
                    if(got[0][1][q]-got[0][0][q]>0.02f)ExitProcess(392);
                    if(got[1][1][q]<got[1][0][q]*1.08f || got[2][1][q]<got[2][0][q]*1.08f)ExitProcess(393);
                }
                if(rt_fabs(got[2][1][0]-got[2][1][2])>0.01f || got[1][1][0]<got[1][1][1]*1.2f || got[1][1][1]<got[1][1][2]*1.2f)ExitProcess(394);
                mp->rt_mode=keep_mode;mp->rt_track_shine=keep_shine;
            }
            /* Its tiles: red and white of one brightness keep their edge, and each its colour. */
            {
                BYTE *tile=VirtualAlloc(0,256*256*4,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
                if(!tile)ExitProcess(395);
                ship_tables();
                for(UINT y=0;y<256;++y)for(UINT x=0;x<256;++x){BYTE *c=tile+(y*256+x)*4;c[2]=200;c[1]=c[0]=x<64?30:200;c[3]=255;}
                track_metal_tile(tile,256,0,0,128,128);
                for(UINT y=0;y<128;++y)for(UINT x=0;x<128;++x){
                    const BYTE *c=tile+(y*256+x)*4;
                    if(x<64 && c[2]<c[1]*3)ExitProcess(396);
                    if(x>=64 && (c[2]>c[1]+c[1]/8 || c[2]+c[2]/8<c[1]))ExitProcess(397);
                }
                for(UINT y=0;y<256;++y)for(UINT x=128;x<256;++x){const BYTE *c=tile+(y*256+x)*4;if(c[2]!=200 || c[1]!=200)ExitProcess(398);}
                VirtualFree(tile,0,MEM_RELEASE);
            }
            /* The race's sheets are numbered as the profiles are, and only they are the road's. */
            if(track_page_slot("nrace01.tga")!=1 || track_page_slot("Pics\\NRACE08.TGA")!=8 || track_page_slot("nrace09.tga") || track_page_slot("menuhf.tga") || track_page_slot("nra"))ExitProcess(280);
            if(!track_region_road(L"track01-road-6-128.png") || track_region_road(L"track01-scene-cmp-6.png"))ExitProcess(281);
            for(UINT i=0;i<RT_GRID_VERTS;++i)rt_track_tags[RT_GRID_VERTS+i]=tkeep[i];
            rt_track_level[1]=keep_level;*(LONG *)(tr+8)=keep_n;*(BYTE **)(tr+0x14)=keep_secs;render_entries=keep_q;*(int *)(image+0x53f19c)=keep_count;
            mp->rt_track_metal=keep_tm;mp->rt_scene_metal=keep_sm;track_metal_forget();
        }
        /* The title picture is kept as its shown middle, which then fills the screen. */
        if(art_crop_width(7680,2160,16.0/9)!=3840 || art_crop_width(7680,2160,0)!=7680 || art_crop_width(1920,1080,32.0/9)!=1920)ExitProcess(255);
        {ArtLayout al=startup_layout(3840,2160,640,480,3840,2160,FALSE);
         if(al.source.left || al.source.right!=3840 || al.destination.left || al.destination.right!=640 || al.destination.bottom!=480)ExitProcess(256);}
        /* The exhaust's light follows the flare, eased. */
        {
            static BYTE xs[15*240],xo[0x20];BYTE *os=*(BYTE **)(image+0x518030),*oo=*(BYTE **)(image+0x517958);SHORT op=*(SHORT *)(image+0x664820);
            *(BYTE **)(image+0x518030)=xs;*(BYTE **)(image+0x517958)=xo;xo[0x19]=1;*(SHORT *)(image+0x664820)=2;
            exhaust_level[4]=0;exhaust_flare_serial[4]=0;++ui_present_serial;if(ship_exhaust_level(4))ExitProcess(245);
            /* drawn every frame, but with no thrust: none */
            for(UINT i=0;i<60;++i){exhaust_flare_serial[4]=++ui_present_serial;ship_exhaust_level(4);}
            if(exhaust_level[4]>0)ExitProcess(282);
            *(WORD *)(xs+4*240+0x94)=900;*(WORD *)(xs+4*240+0xb6)=1000;
            for(UINT i=0;i<60;++i){exhaust_flare_serial[4]=++ui_present_serial;ship_exhaust_level(4);}
            if(exhaust_level[4]<0.95f)ExitProcess(246);
            *(WORD *)(xs+4*240+0x94)=200;if(ship_exhaust_thrust(4)<0.2f || ship_exhaust_thrust(4)>0.3f)ExitProcess(283);
            xs[4*240+0xad]=0x80;if(ship_exhaust_thrust(4))ExitProcess(284);xs[4*240+0xad]=0;
            xo[0x19]=0;if(ship_exhaust_thrust(4))ExitProcess(285);xo[0x19]=1;
            for(UINT i=0;i<60;++i){++ui_present_serial;ship_exhaust_level(4);}
            if(exhaust_level[4]>0.05f)ExitProcess(247);
            /* the player's own is the HUD's bar */
            *(DWORD *)(xs+2*240+0xc)=0x40;*(WORD *)(xs+2*240+0x94)=999;*(WORD *)(xs+2*240+0xb6)=1000;*(SHORT *)(xs+2*240+0x9a)=500;
            if(ship_exhaust_thrust(2))ExitProcess(286);
            *(SHORT *)(xs+2*240+0x98)=500;if(ship_exhaust_thrust(2)!=1)ExitProcess(287);
            *(BYTE **)(image+0x518030)=os;*(BYTE **)(image+0x517958)=oo;*(SHORT *)(image+0x664820)=op;
        }
        exhaust_level[4]=0;exhaust_flare_serial[4]=0;
        /* It is intense and blue at the tail even on paint with no blue to show, fades forwards,
         * never reaches the nose, is left out of the added layers, and out of a screen fade. */
        {
            static ShipMesh em;static ShipProbe ep;
            float um[16]={0};um[0]=um[5]=um[10]=um[15]=1;
            ShipShade es;BYTE *raw=(BYTE *)&es;for(UINT i=0;i<sizeof(es);++i)raw[i]=0;
            es.m=um;es.eye_z=-3;es.turn[0]=es.turn[4]=es.turn[8]=1;es.probe=&ep;es.metal=1;es.exhaust=1;
            const float at[3]={-380,-100,600};DWORD blue_at[4];LitVertex h,g;
            for(UINT i=0;i<4;++i){
                em.pos[0]=rv3(0,-100.0f/4096.0f,(i<3?at[i]:-380.0f)/4096.0f);em.normal[0]=rv3(0,0,-1);em.open[0]=1;
                image[0x519290]=i==3;
                ship_shade_point(&es,&em,0,&h,&g,0,0);
                if(g.specular || h.specular>>24)ExitProcess(263);
                blue_at[i]=h.specular&255;
                if(h.specular || (i==0 && ((h.color&255)<150 || (h.color>>16&255)*5>(h.color&255)*4)))ExitProcess(264);
                blue_at[i]=h.color&255;
            }
            image[0x519290]=0;
            if(blue_at[1]>=blue_at[0] || blue_at[2]>=blue_at[1])ExitProcess(265);
            /* Its trail: where the ship is metal it takes the native one's place, for
             * ships alone (the star stays, so the native routine still runs); it follows the nozzle, marches back, and leaves no streak after a jump. */
            {
                static BYTE te[4*96],ts[15*240];BYTE *tq=render_entries,*os=*(BYTE **)(image+0x518030);int tc=*(int *)(image+0x53f19c);
                BOOL oa=refresh_active,orr=refresh_race,op=refresh_pose_valid,oe=exhaust_active,od=distance_active,oy=scene_yaml_loaded;float oal=refresh_alpha;double ock=ship_trail_clock;
                TrailFn ot=old_draw_trail;SceneTrackProfile *tp=scene_profiles+rt_baked_slot;float otm=tp->rt_ship_metal,ote=tp->rt_ship_exhaust;BOOL ob=rt_baked_valid;
                DWORD opause=*(DWORD *)(image+0x89cb0);float keep_pose[21];
                for(UINT q=0;q<3;++q){keep_pose[q]=camera_previous[q];keep_pose[3+q]=camera_current[q];keep_pose[6+q]=ship_previous[5][q];keep_pose[9+q]=ship_current[5][q];
                    keep_pose[12+q]=ship_nose_current[5][q];keep_pose[15+q]=ship_wing_current[5][q];keep_pose[18+q]=ship_nose_previous[5][q];}
                *(BYTE **)(image+0x518030)=ts;render_entries=te;old_draw_trail=fixture_trail;
                refresh_active=refresh_race=refresh_pose_valid=exhaust_active=distance_active=scene_yaml_loaded=rt_baked_valid=TRUE;refresh_alpha=1;
                tp->rt_ship_metal=tp->rt_ship_exhaust=1;
                for(UINT q=0;q<3;++q){camera_previous[q]=camera_current[q]=0;ship_nose_previous[5][q]=ship_nose_current[5][q]=q==2?4096.0f:0;ship_wing_previous[5][q]=ship_wing_current[5][q]=q==0?4096.0f:0;}
                fixture_trails=fixture_trails_hidden=0;*(int *)(image+0x53f19c)=0;
                ui_present_serial+=10;ship_halo_serial[5]=0;draw_trail(0,0,5);if(fixture_trails!=1)ExitProcess(302); /* not drawn as metal */
                ship_halo_serial[5]=ui_present_serial;draw_trail(0,0,20);if(fixture_trails!=2)ExitProcess(303); /* a weapon's */
                tp->rt_ship_exhaust=0;draw_trail(0,0,5);if(fixture_trails!=3)ExitProcess(304);tp->rt_ship_exhaust=1;
                ship_trail_on=FALSE;ship_halo_serial[5]=ui_present_serial;if(ship_trail_replaces(5))ExitProcess(318);ship_trail_on=TRUE;if(!ship_trail_replaces(5))ExitProcess(319); /* F5 */
                ship_trails[5].count=0;exhaust_level[5]=1;float first_s=0;
                for(UINT f=0;f<90;++f){
                    ++ui_present_serial;ship_halo_serial[5]=ui_present_serial;*(int *)(image+0x53f19c)=0;
                    ship_previous[5][0]=ship_current[5][0]=0;ship_previous[5][1]=ship_current[5][1]=0;ship_previous[5][2]=ship_current[5][2]=2500.0f+40.0f*f;
                    draw_trail(0,0,5);
                }
                (void)first_s;
                if(fixture_trails!=93 || fixture_trails_hidden!=90 || trail_hidden || *(int *)(image+0x53f19c)!=1)ExitProcess(305);
                {
                    /* of the native trail nothing is left to see; the others' is as it was */
                    static LitVertex nv[6];UINT keep_marks=trail_mark_count;
                    ++trail_depth;
                    for(UINT h=0;h<2;++h){
                        for(UINT i=0;i<6;++i){nv[i]=(LitVertex){0};nv[i].color=0x80406080u;}
                        trail_hidden=h==0;prepare_trail_vertices(nv,6);
                        for(UINT i=0;i<6;++i)if(nv[i].reserved!=TRAIL_VERTEX_TAG || (h==0)!=(nv[i].color==0))ExitProcess(317);
                    }
                    --trail_depth;trail_hidden=FALSE;trail_mark_count=keep_marks;
                }
                const LitVertex *tv=*(LitVertex **)(te+0x48);const ShadowList *tl=*(ShadowList **)(te+0x50);UINT tn=*(UINT *)(te+0x4c);
                if(*(UINT *)(te+0x54)!=1 || render_stage(te)!=2 || tn<TRAIL_COLUMNS*10 || tn>TRAIL_ROWS*TRAIL_COLUMNS || tn%TRAIL_COLUMNS || tl[0].count!=(tn/TRAIL_COLUMNS-1)*(TRAIL_COLUMNS-1)*2)ExitProcess(306);
                for(UINT i=0;i<tl[0].count;++i)if(tl[0].triangles[i].a>=tn || tl[0].triangles[i].b>=tn || tl[0].triangles[i].c>=tn)ExitProcess(307);
                UINT bright=0;
                for(UINT i=0;i<tn;++i){
                    if(tv[i].reserved!=SHIP_HALO_TAG || tv[i].specular)ExitProcess(308);
                    if((i%TRAIL_COLUMNS==0 || i%TRAIL_COLUMNS==TRAIL_COLUMNS-1) && (tv[i].color&0xffffffu))ExitProcess(309); /* soft sides */
                    if((tv[i].color&255)>bright)bright=tv[i].color&255;
                    if(i>=TRAIL_COLUMNS && i%TRAIL_COLUMNS==2 && tv[i].z>=tv[i-TRAIL_COLUMNS].z)ExitProcess(310); /* back from the nozzle */
                }
                if(bright<90)ExitProcess(311);
                /* marching: a pulse moves on, and by as much wherever it is */
                ship_trail_clock=10;float a0=ship_trail_pulse(200),b0=ship_trail_pulse(900);
                ship_trail_clock=10+0.05;float a1=ship_trail_pulse(200+0.05f*TRAIL_RATE*TRAIL_WAVE),b1=ship_trail_pulse(900+0.05f*TRAIL_RATE*TRAIL_WAVE);
                if(rt_fabs(a0-a1)>0.01f || rt_fabs(b0-b1)>0.01f || rt_fabs(ship_trail_pulse(200)-a0)<0.02f)ExitProcess(312);
                for(UINT i=0;i<400;++i){float q=ship_trail_pulse(i*7.0f);if(q<0.29f || q>1.01f || (i && rt_fabs(q-ship_trail_pulse((i-1)*7.0f))>0.06f))ExitProcess(313);}
                /* a ship put somewhere else starts a new trail */
                ++ui_present_serial;ship_previous[5][0]=ship_current[5][0]=30000;*(int *)(image+0x53f19c)=0;ship_halo_serial[5]=ui_present_serial;draw_trail(0,0,5);
                if(*(int *)(image+0x53f19c)!=0 || ship_trails[5].count!=1)ExitProcess(314);
                /* the march stands still while the game is paused */
                ship_trail_clock=5;*(DWORD *)(image+0x89cb0)=1;ship_trail_tick(0.1);if(ship_trail_clock!=5)ExitProcess(315);*(DWORD *)(image+0x89cb0)=0;ship_trail_tick(0.1);if(ship_trail_clock<=5.05)ExitProcess(316);
                render_entries=tq;*(BYTE **)(image+0x518030)=os;*(int *)(image+0x53f19c)=tc;old_draw_trail=ot;tp->rt_ship_metal=otm;tp->rt_ship_exhaust=ote;rt_baked_valid=ob;ship_trail_clock=ock;
                refresh_active=oa;refresh_race=orr;refresh_pose_valid=op;exhaust_active=oe;distance_active=od;scene_yaml_loaded=oy;refresh_alpha=oal;ship_halo_serial[5]=0;exhaust_level[5]=0;exhaust_flare_serial[5]=0;
                *(DWORD *)(image+0x89cb0)=opause;ship_trails[5].count=0;
                for(UINT q=0;q<3;++q){camera_previous[q]=keep_pose[q];camera_current[q]=keep_pose[3+q];ship_previous[5][q]=keep_pose[6+q];ship_current[5][q]=keep_pose[9+q];
                    ship_nose_current[5][q]=keep_pose[12+q];ship_wing_previous[5][q]=ship_wing_current[5][q]=keep_pose[15+q];ship_nose_previous[5][q]=keep_pose[18+q];}
                for(UINT q=0;q<4096;++q)render_history[q].skeleton=0;
            }
            /* Its halo: added, round, bright in the middle, black at the rim, in the camera's own
             * space; as strong as the thrust, none without it, and none in a screen fade. */
            {
                static BYTE he[4*96];BYTE *hq=render_entries;int hc=*(int *)(image+0x53f19c);UINT heart[2];float hm[16]={0};
                hm[0]=hm[5]=hm[10]=hm[15]=1;hm[14]=0.4f;
                render_entries=he;es.m=hm;es.eye_z=0;
                for(UINT k=0;k<4;++k){
                    for(UINT i=0;i<sizeof(he);++i)he[i]=0;
                    copy(he,(BYTE *)hm,64);*(UINT *)(he+0x58)=1;*(int *)(image+0x53f19c)=1;
                    es.exhaust=k==2?0:(k==1?0.4f:1.0f);image[0x519290]=k==3;
                    ship_halo(he,&es);image[0x519290]=0;
                    if(k>=2){if(*(int *)(image+0x53f19c)!=(k==3?2:1))ExitProcess(292);continue;} /* in a fade it fades with the rest (flash_vertices) */
                    const BYTE *g=he+96;const LitVertex *hv2=*(LitVertex *const *)(g+0x48);const ShadowList *hl2=*(ShadowList *const *)(g+0x50);UINT hn2=*(UINT *)(g+0x4c);
                    if(*(int *)(image+0x53f19c)!=2 || *(UINT *)(g+0x54)!=1 || render_stage(g)!=2 || ((float *)g)[0]!=1 || ((float *)g)[14]!=0)ExitProcess(293);
                    for(UINT i=0;i<hn2;++i){
                        if(hv2[i].reserved!=SHIP_HALO_TAG || hv2[i].specular || (hv2[i].color&255)>(hv2[0].color&255))ExitProcess(294);
                        if(i>=hn2-SHIP_HALO_SPOKES && (hv2[i].color&0xffffffu))ExitProcess(295);
                        if(hv2[i].z!=hv2[0].z || hv2[i].z<=0)ExitProcess(296);
                    }
                    for(UINT i=0;i<hl2[0].count;++i)if(hl2[0].triangles[i].a>=hn2 || hl2[0].triangles[i].b>=hn2 || hl2[0].triangles[i].c>=hn2)ExitProcess(297);
                    heart[k]=hv2[0].color&255;
                }
                if(heart[0]<120 || heart[1]>=heart[0] || heart[1]<20)ExitProcess(298);
                render_entries=hq;*(int *)(image+0x53f19c)=hc;es.m=um;es.exhaust=1;
                DWORD seen=0,tex=9,last=0,st[48];for(UINT i=0;i<48;++i)st[i]=0;
                st[19]=st[20]=2;st[14]=1;
                LitVertex av[3];for(UINT i=0;i<3;++i){av[i]=(LitVertex){0};av[i].reserved=SHIP_HALO_TAG;}
                BYTE in[128];UINT n=scene_test_state(in,18,2);n+=scene_test_state(in+n,1,5);n+=scene_test_triangle(in+n,0,1,2);
                UINT m=rewrite_effect_material(in,n,metal_out,sizeof(metal_out),0,0,(const BYTE *)av,3,FALSE);
                for(UINT at=0;at<m;){
                    UINT c=*(WORD *)(metal_out+at+2);
                    if(metal_out[at]==8)for(UINT i=0;i<c;++i){DWORD q=*(DWORD *)(metal_out+at+4+i*8),val=*(DWORD *)(metal_out+at+8+i*8);if(q==1)last=val;else if(q<48)st[q]=val;}
                    if(metal_out[at]==3){++seen;tex=last;if(st[27]!=1 || st[19]!=2 || st[20]!=4 || st[14])ExitProcess(299);}
                    at+=4+metal_out[at+1]*c;
                }
                if(seen!=1 || tex!=0 || last!=5 || st[27] || st[14]!=1)ExitProcess(300);
                clear_effect_tags((BYTE *)av,3,FALSE);if(av[0].reserved)ExitProcess(301);
            }
        }
        ship_metal_pages[0].handle=0;ship_sky_handle=0;mp->rt_ship_metal=keep_metal;
        for(UINT i=0;i<sizeof(ship_entries);++i)ship_entries[i]=0;
        *(ShadowList **)(ship_entries+0x50)=ship_lists;*(ShadowList **)(ship_entries+96+0x50)=ship_lists;
        *(WORD *)(image+0xc8620)=old_sets;((DWORD *)(image+0xc7910))[0]=old_handle;*(float *)(image+0x8b210+40)=0;
        *(BYTE **)(image+0x517bf0)=old_cam;refresh_pose_valid=old_pose;distance_active=old_dist;
    }

    /* A level load draws frames with the last race's flags still set while it overwrites the object
     * list: those must not read it (the pointer here faults), bake or light anything. The next race
     * bakes afresh even when the level lands on the very same addresses. */
    {
        static BYTE *bad_list[1]={(BYTE *)0xff606162u};
        BYTE **saved_list=*(BYTE ***)(image+0x6650fc);BOOL was_race=refresh_race,was_dist=distance_active;
        DWORD was_view=*(DWORD *)(image+0x8c98c),was_menu=*(DWORD *)(image+0x8c9d4);
        refresh_race=TRUE;*(DWORD *)(image+0x8c98c)=1;*(DWORD *)(image+0x8c9d4)=0;
        rt_prepare_track(sag);if(!rt_baked_valid || !scene_light_racing())ExitProcess(221);
        scene_level_load_frame();
        *(BYTE ***)(image+0x6650fc)=bad_list;
        if(scene_light_racing() || rt_baked_valid || rt_scn_obj_count)ExitProcess(222);
        scene_light_prepare_frame();scene_lighting_wanted();
        *(LitVertex **)(ship_entries+0x48)=ship_v;*(int *)(image+0x53f19c)=1;rt_light_ship_entry(ship_obj,0);
        if(rt_baked_valid || *(LitVertex **)(ship_entries+0x48)!=ship_v)ExitProcess(223);
        *(BYTE ***)(image+0x6650fc)=saved_list;
        distance_active=FALSE;old_new_track=fixture_old_track;fixture_tracks=0;new_track(0);
        if(scene_level_loading || fixture_tracks!=1 || !scene_light_racing())ExitProcess(224);
        rt_prepare_track(sag);if(!rt_baked_valid)ExitProcess(225);
        scene_level_load_frame();old_all_track=fixture_old_track;all_track(0);
        if(scene_level_loading || fixture_tracks!=2)ExitProcess(226);
        rt_prepare_track(sag);if(!rt_baked_valid)ExitProcess(227);
        distance_active=was_dist;refresh_race=was_race;*(DWORD *)(image+0x8c98c)=was_view;*(DWORD *)(image+0x8c9d4)=was_menu;
    }

    /* Verify non-ship dynamic object (e.g. rescue droid / rocket) shades live under roof vs open sky,
     * while self-lit FX objects (e.g. "flare01") are left completely untouched. */
    static BYTE dyn_obj[64],dyn_skel[80],fx_obj[64];
    for(UINT i=0;i<sizeof(dyn_obj);++i){dyn_obj[i]=0;fx_obj[i]=0;}
    for(UINT i=0;i<sizeof(dyn_skel);++i)dyn_skel[i]=0;
    copy(dyn_obj,(const BYTE *)"droid01",7);
    copy(fx_obj,(const BYTE *)"flare01",7);
    *(WORD *)(dyn_obj+0x18)=0x3039;*(ShadowList **)(dyn_obj+0x1c)=ship_lists;*(BYTE **)(dyn_obj+0x30)=dyn_skel;
    *(WORD *)(fx_obj+0x18)=0x3039;*(ShadowList **)(fx_obj+0x1c)=ship_lists;*(BYTE **)(fx_obj+0x30)=dyn_skel;
    ((SHORT *)dyn_skel)[0]=4096;((SHORT *)dyn_skel)[4]=4096;((SHORT *)dyn_skel)[8]=4096;
    /* Place droid under roof (500,-100,500) -> SHADE */
    ((LONG *)(dyn_skel+0x14))[0]=500;((LONG *)(dyn_skel+0x14))[1]=-100;((LONG *)(dyn_skel+0x14))[2]=500;
    *(LitVertex **)(ship_entries+0*96+0x48)=ship_v;*(UINT *)(ship_entries+0*96+0x4c)=5;
    *(int *)(image+0x53f19c)=1;
    rt_light_ship_entry(dyn_obj,0);
    /* Move droid to open sun (4500,-100,500) -> 1.0x MID (capped <=1.0x) */
    ((LONG *)(dyn_skel+0x14))[0]=4500;((LONG *)(dyn_skel+0x14))[1]=-100;((LONG *)(dyn_skel+0x14))[2]=500;
    *(LitVertex **)(ship_entries+1*96+0x48)=ship_v;*(UINT *)(ship_entries+1*96+0x4c)=5;
    *(int *)(image+0x53f19c)=2;
    rt_light_ship_entry(dyn_obj,1);
    LitVertex *d0_v=*(LitVertex **)(ship_entries+0*96+0x48);
    LitVertex *d1_v=*(LitVertex **)(ship_entries+1*96+0x48);
    UINT d0_r=(d0_v[0].color>>16)&255,d1_r=(d1_v[0].color>>16)&255;
    if(d0_v==ship_v || d1_v==ship_v || d1_r<=d0_r+35 || d0_v[0].reserved!=RT_BAKED_SHADE_TAG || d1_v[0].reserved!=RT_BAKED_MID_TAG)ExitProcess(171);
    /* Self-lit FX object must be skipped untouched */
    *(LitVertex **)(ship_entries+0*96+0x48)=ship_v;*(UINT *)(ship_entries+0*96+0x4c)=5;
    *(int *)(image+0x53f19c)=1;
    rt_light_ship_entry(fx_obj,0);
    if(*(LitVertex **)(ship_entries+0*96+0x48)!=ship_v)ExitProcess(172);

    /* Verify SCENE.PRM static vs moving detection: unmoved scenery stays untouched (O(1) skip),
     * moved scenery (e.g. train rolling from shade into sunlight) re-lights live from unbaked RGB. */
    rt_scn_obj_count=1;
    for(UINT h=0;h<RT_SCN_HASH_SIZE;++h)rt_scn_hash[h]=-1;
    UINT th=(((UINT)(UINT_PTR)dyn_obj>>4)*2654435761u)&(RT_SCN_HASH_SIZE-1u);
    rt_scn_hash[th]=0;
    rt_scn_objs[0].obj=dyn_obj;rt_scn_objs[0].verts=ship_v;rt_scn_objs[0].vert_count=5;
    rt_scn_objs[0].orig_offset=0;rt_scn_objs[0].is_sign=FALSE;rt_scn_objs[0].is_translucent=FALSE;rt_scn_objs[0].has_super=FALSE;
    ((LONG *)(dyn_skel+0x14))[0]=500;((LONG *)(dyn_skel+0x14))[1]=-100;((LONG *)(dyn_skel+0x14))[2]=500;
    copy(rt_scn_objs[0].baked_skel,dyn_skel,18);
    copy(rt_scn_objs[0].baked_skel+18,dyn_skel+0x14,12);
    for(UINT k=0;k<5;++k){rt_scn_orig_rgb[k]=0xffb0b0b0;rt_scn_emissive[k]=0;}
    /* Unmoved -> must skip (pointer unchanged) */
    *(LitVertex **)(ship_entries+0*96+0x48)=ship_v;*(UINT *)(ship_entries+0*96+0x4c)=5;
    *(int *)(image+0x53f19c)=1;
    rt_light_ship_entry(dyn_obj,0);
    if(*(LitVertex **)(ship_entries+0*96+0x48)!=ship_v)ExitProcess(173);
    /* Moved into open sun (4500,-100,500) -> must re-light live into 1.0x MID */
    ((LONG *)(dyn_skel+0x14))[0]=4500;
    rt_light_ship_entry(dyn_obj,0);
    LitVertex *mv_v=*(LitVertex **)(ship_entries+0*96+0x48);
    if(mv_v==ship_v || mv_v[0].reserved!=RT_BAKED_MID_TAG)ExitProcess(174);

    /* Verify camera-skeleton boundary: SCENE.PRM objects have skel->super == camPos -> camRoot.
     * rt_skeleton_matrix must stop before camPos so world coords ignore camera translation/rotation,
     * and static scenery attached to camPos must never re-light as the camera moves. */
    static BYTE cam_pos_sk[80],cam_root_sk[80];
    for(UINT i=0;i<80;++i){cam_pos_sk[i]=0;cam_root_sk[i]=0;}
    ((SHORT *)cam_pos_sk)[0]=4096;((SHORT *)cam_pos_sk)[4]=4096;((SHORT *)cam_pos_sk)[8]=4096;
    ((LONG *)(cam_pos_sk+0x14))[0]=-40960;((LONG *)(cam_pos_sk+0x14))[2]=-81920;
    *(BYTE **)(cam_pos_sk+0x44)=cam_root_sk;
    /* 90-deg yaw on cam_root_sk */
    ((SHORT *)cam_root_sk)[2]=4096;((SHORT *)cam_root_sk)[4]=4096;((SHORT *)cam_root_sk)[6]=-4096;
    BYTE *saved_campos=*(BYTE **)(image+0x517bf0),*saved_camroot=*(BYTE **)(image+0x518040);
    *(BYTE **)(image+0x517bf0)=cam_pos_sk;*(BYTE **)(image+0x518040)=cam_root_sk;
    *(BYTE **)(dyn_skel+0x44)=cam_pos_sk;
    ((LONG *)(dyn_skel+0x14))[0]=8192;((LONG *)(dyn_skel+0x14))[1]=0;((LONG *)(dyn_skel+0x14))[2]=4096;
    float wm[16];
    if(!rt_is_camera_skeleton(cam_pos_sk) || !rt_is_camera_skeleton(cam_root_sk))ExitProcess(176);
    if(!rt_skeleton_matrix(wm,dyn_skel,0) || wm[12]<1.99f || wm[12]>2.01f || wm[14]<0.99f || wm[14]>1.01f)ExitProcess(177);
    if(rt_skeleton_matrix(wm,cam_pos_sk,0) || rt_skeleton_matrix(wm,cam_root_sk,0))ExitProcess(178);
    /* Static SCENE.PRM object with skel->super == cam_pos_sk keeps has_super == FALSE and skips live re-light */
    rt_scn_objs[0].has_super=(*(const BYTE *const *)(dyn_skel+0x44)!=0 && !rt_is_camera_skeleton(*(const BYTE *const *)(dyn_skel+0x44)));
    copy(rt_scn_objs[0].baked_skel,dyn_skel,18);
    copy(rt_scn_objs[0].baked_skel+18,dyn_skel+0x14,12);
    ((LONG *)(cam_pos_sk+0x14))[0]=-99999; /* camera moves; building did not */
    *(LitVertex **)(ship_entries+0*96+0x48)=ship_v;*(UINT *)(ship_entries+0*96+0x4c)=5;
    *(int *)(image+0x53f19c)=1;
    rt_light_ship_entry(dyn_obj,0);
    if(rt_scn_objs[0].has_super || *(LitVertex **)(ship_entries+0*96+0x48)!=ship_v)ExitProcess(179);

    /* Verify distant static geometry split interpolation (SO(3) SLERP + world-space split):
     * A building 200,000 units away rotated by 15 deg sweeps >12 float units in camera space
     * (exceeding distance>4) yet must interpolate smoothly along the circular arc matching the track. */
    BOOL saved_ref_act=refresh_active,saved_pose_v=refresh_pose_valid;
    DWORD saved_ep=refresh_epoch,saved_fr=refresh_frame;
    float saved_alpha=refresh_alpha;
    refresh_active=TRUE;refresh_race=TRUE;*(DWORD *)(image+0x8c98c)=1;
    for(UINT i=0;i<3;++i){camera_previous[i]=0;camera_current[i]=0;}
    refresh_pose_valid=TRUE;
    ((LONG *)(cam_pos_sk+0x14))[0]=0;((LONG *)(cam_pos_sk+0x14))[1]=0;((LONG *)(cam_pos_sk+0x14))[2]=0;
    ((LONG *)(dyn_skel+0x14))[0]=200000;((LONG *)(dyn_skel+0x14))[1]=0;((LONG *)(dyn_skel+0x14))[2]=0;
    /* Frame 1 (epoch 100): cam_root identity (0 deg yaw) */
    for(UINT i=0;i<9;++i)((SHORT *)cam_root_sk)[i]=0;
    ((SHORT *)cam_root_sk)[0]=4096;((SHORT *)cam_root_sk)[4]=4096;((SHORT *)cam_root_sk)[8]=4096;
    refresh_epoch=100;refresh_frame=1000;refresh_alpha=1.0f;
    float m_init[16];
    if(!precise_transform(m_init,dyn_skel,0))ExitProcess(180);
    /* Frame 2 (epoch 101, alpha=0.5): cam_root rotated 15 deg around Y (cos=3956, sin=1060) */
    ((SHORT *)cam_root_sk)[0]=3956;((SHORT *)cam_root_sk)[2]=1060;
    ((SHORT *)cam_root_sk)[6]=-1060;((SHORT *)cam_root_sk)[8]=3956;
    refresh_epoch=101;refresh_frame=1001;refresh_alpha=0.5f;
    float m_half[16],m_track[16];
    if(!precise_transform(m_half,dyn_skel,0) || !precise_transform(m_track,cam_root_sk,0))ExitProcess(181);
    /* Check circular arc: radius preserved (~48.828f) and matches track transform of (200000/4096,0,0) */
    float wx=200000.0f/4096.0f;
    float tx=wx*m_track[0]+m_track[12],tz=wx*m_track[2]+m_track[14];
    float rad=refresh_sqrt(m_half[12]*m_half[12]+m_half[14]*m_half[14]);
    float dx_t=m_half[12]-tx,dz_t=m_half[14]-tz;
    if(dx_t<-0.01f || dx_t>0.01f || dz_t<-0.01f || dz_t>0.01f)ExitProcess(182);
    if(rad<wx-0.02f || rad>wx+0.02f || m_half[14]>-3.0f || m_half[14]<-9.0f)ExitProcess(183);
    *(BYTE **)(dyn_skel+0x44)=0;
    *(BYTE **)(image+0x517bf0)=saved_campos;*(BYTE **)(image+0x518040)=saved_camroot;
    refresh_active=saved_ref_act;refresh_pose_valid=saved_pose_v;
    refresh_epoch=saved_ep;refresh_frame=saved_fr;refresh_alpha=saved_alpha;

    /* Verify lock-on reticle target_line emits aspect-correct uniform-width mitered square
     * at 45 deg on Wipeout2097's real 640x480 logical viewport stretched to 16:9 (ui_x=0.75, ui_y=1.0),
     * and smoothly tracks interpolated glow_ship_matrix center/radius across sub-frames. */
    static BYTE ret_buf[0x3a000];
    BYTE *saved_vbuf=*(BYTE **)(image+0x87038);
    float saved_w=*(float *)(image+0xaf0b4),saved_h=*(float *)(image+0xc8630);
    float saved_ux=ui_x,saved_uy=ui_y;
    BOOL saved_inst=installed;
    QuadFn saved_tline=old_target_line;
    *(BYTE **)(image+0x87038)=ret_buf;
    *(UINT *)(ret_buf+0x39214)=0;
    *(float *)(image+0xaf0b4)=640.0f;*(float *)(image+0xc8630)=480.0f;
    ui_x=0.75f;ui_y=1.0f;installed=TRUE;
    /* Populate bank 0 with a 45-deg square (radius ~19.8 in 320x240 around (160,120)) */
    BYTE *rb0=image+0x5163c0;
    SHORT rx[4]={174,174,146,146},ry[4]={134,106,106,134};
    for(UINT s=0;s<4;++s){
        *(SHORT *)(rb0+s*16+8)=rx[s];*(SHORT *)(rb0+s*16+10)=ry[s];
        *(SHORT *)(rb0+s*16+12)=rx[(s+1)&3];*(SHORT *)(rb0+s*16+14)=ry[(s+1)&3];
    }
    reticle_bank[0].angle=0.78539816f; /* exactly 45 deg */
    reticle_bank[0].valid=TRUE;
    reticle_bank[0].live_pos=FALSE;
    old_target_line=fixture_target_line;
    for(UINT s=0;s<4;++s)target_line(0.11f,rb0+s*16,1);
    TLVertex *rv=(TLVertex *)(ret_buf+0xa410);
    /* Map 640x480 logical TLVertex coords to 3840x2160 (16:9 4K) physical pixels (sx=6.0, sy=4.5):
     * Every side must have identical physical length (1:1 square) and uniform stroke (0.55*9 = 4.95 px). */
    float side0_phys=0.0f;
    for(UINT s=0;s<4;++s) {
        TLVertex *e=rv+s*4,*en=rv+((s+1)&3)*4;
        float ex=(e[2].x-e[0].x)*6.0f,ey=(e[2].y-e[0].y)*4.5f;
        float elen=refresh_sqrt(ex*ex+ey*ey);
        if(s==0)side0_phys=elen;
        else if(elen<side0_phys-0.1f || elen>side0_phys+0.1f)ExitProcess(184);
        float vx=(e[1].x-e[0].x)*6.0f,vy=(e[1].y-e[0].y)*4.5f;
        float perp=ex*vy-ey*vx;if(perp<0)perp=-perp;
        float width_px=elen>1e-3f?perp/elen:0.0f;
        if(width_px<4.85f || width_px>5.05f)ExitProcess(184);
        float mx=e[2].x-en[0].x,my=e[2].y-en[0].y;
        if(mx<-0.01f || mx>0.01f || my<-0.01f || my>0.01f)ExitProcess(185);
    }
    reticle_bank[0].valid=FALSE;

    /* Verify ship_effects preserves active bank/trail brightness on ui_steps == 0
     * and projects live interpolated glow_ship_matrix into smooth float center/radius. */
    void (__cdecl *saved_eff)(void *)=old_ship_effects;
    DWORD saved_uisteps=ui_steps,saved_angstep=ui_angle_step,saved_spin=*(DWORD *)(image+0x8c96c);
    BYTE saved_bank=image[0x8c974];SHORT saved_timer=*(SHORT *)(image+0x8bb9c),saved_own=*(SHORT *)(image+0x664820);
    refresh_active=TRUE;refresh_race=TRUE;*(DWORD *)(image+0x8c98c)=1;*(DWORD *)(image+0x89cb0)=0;
    *(SHORT *)(image+0x664820)=0;
    ship_table[0*240+0xb8]=2;ship_table[0*240+0xbb]=1;
    *(WORD *)(ship_table+1*240+0x94)=1600;
    *(SHORT *)(image+0x8c970)=1;*(SHORT *)(image+0x8bb9c)=10;
    image[0x8c974]=2;*(DWORD *)(image+0x8c96c)=1000;
    /* Bank 2 = fresh square (x0=123), Bank 3 = stale square (x0=999), Bank 1 = trail (green=140) */
    *(SHORT *)(image+0x5163c0+2*64+8)=123;image[0x5163c5+2*64]=224;
    *(SHORT *)(image+0x5163c0+3*64+8)=999;image[0x5163c5+3*64]=56;
    image[0x5163c5+1*64]=140;
    /* Identity view + simple 16:9 projection + interpolated target ship 1 at camera (0.25, 0.0, 1.0) */
    float *view_m=(float *)(image+0x8b210),*proj_m=(float *)(image+0x8b190);
    for(UINT i=0;i<16;++i){view_m[i]=0;proj_m[i]=0;glow_ship_matrix[1][i]=0;}
    view_m[0]=view_m[5]=view_m[10]=view_m[15]=1.0f;
    proj_m[0]=0.375f;proj_m[5]=0.5f;proj_m[10]=1.0f;proj_m[14]=-0.1f;
    glow_ship_matrix[1][0]=glow_ship_matrix[1][5]=glow_ship_matrix[1][10]=glow_ship_matrix[1][15]=1.0f;
    glow_ship_matrix[1][12]=0.25f;glow_ship_matrix[1][13]=0.0f;glow_ship_matrix[1][14]=1.0f;
    glow_ship_frame[1]=refresh_frame;glow_ship_valid[1]=TRUE;
    ui_steps=0;ui_angle_step=23;lockon_drawn_green=0;
    old_ship_effects=fixture_lockon_effects;
    ship_effects(0);
    if(image[0x8c974]!=2 || *(SHORT *)(image+0x5163c0+2*64+8)!=123)ExitProcess(186);
    if(lockon_drawn_green!=140 || image[0x5163c5+1*64]!=140)ExitProcess(187);
    /* Expected live cx = (0.25*0.375/1.0*2 + 1)*160 = 190.0f, cy = 120.0f */
    if(!reticle_bank[2].valid || !reticle_bank[2].live_pos ||
       reticle_bank[2].cx<189.9f || reticle_bank[2].cx>190.1f ||
       reticle_bank[2].cy<119.9f || reticle_bank[2].cy>120.1f)ExitProcess(188);
    /* target_line on bank 2 must center at live scx = 190*2 = 380, ignoring stale integer bank corners */
    *(UINT *)(ret_buf+0x39214)=0;
    for(UINT s=0;s<4;++s)target_line(0.11f,image+0x5163c0+2*64+s*16,1);
    float live_cx=0.25f*(rv[0].x+rv[4].x+rv[8].x+rv[12].x);
    if(live_cx<379.5f || live_cx>380.5f)ExitProcess(189);

    /* Far-distance reticle test: DrawShips skips DrawObject beyond distance/8 >= 0x4b0
     * so glow_ship_valid[1] is FALSE. Verify project_ship_reticle still smoothly interpolates
     * world ship pose through interpolated camera at z = 40960 (10.0 D3D units, far beyond 2.34). */
    glow_ship_valid[1]=FALSE;
    static BYTE far_cam_pos[0x50],far_cam_root[0x50];
    for(UINT i=0;i<0x50;++i)far_cam_pos[i]=far_cam_root[i]=0;
    ((SHORT *)far_cam_pos)[0]=4096;((SHORT *)far_cam_pos)[4]=4096;((SHORT *)far_cam_pos)[8]=4096;
    ((SHORT *)far_cam_root)[0]=4096;((SHORT *)far_cam_root)[4]=4096;((SHORT *)far_cam_root)[8]=4096;
    *(BYTE **)(far_cam_pos+0x44)=far_cam_root;
    *(BYTE **)(image+0x517bf0)=far_cam_pos;*(BYTE **)(image+0x518040)=far_cam_root;
    refresh_pose_valid=TRUE;
    for(UINT i=0;i<3;++i){camera_previous[i]=0;camera_current[i]=0;}
    ship_previous[1][0]=0.0f;ship_previous[1][1]=0.0f;ship_previous[1][2]=40960.0f;
    ship_current[1][0]=8192.0f;ship_current[1][1]=0.0f;ship_current[1][2]=40960.0f;
    refresh_alpha=0.25f;
    ship_effects(0);
    /* At alpha=0.25: wx = 0.5, wz = 10.0 -> px = (0.5*0.375/10.0*2 + 1)*160 = 166.0f */
    if(!reticle_bank[2].valid || !reticle_bank[2].live_pos ||
       reticle_bank[2].cx<165.9f || reticle_bank[2].cx>166.1f ||
       reticle_bank[2].cy<119.9f || reticle_bank[2].cy>120.1f)ExitProcess(190);
    refresh_alpha=0.75f;
    ship_effects(0);
    /* At alpha=0.75: wx = 1.5, wz = 10.0 -> px = (1.5*0.375/10.0*2 + 1)*160 = 178.0f */
    if(!reticle_bank[2].valid || !reticle_bank[2].live_pos ||
       reticle_bank[2].cx<177.9f || reticle_bank[2].cx>178.1f)ExitProcess(191);

    *(BYTE **)(image+0x517bf0)=saved_campos;*(BYTE **)(image+0x518040)=saved_camroot;
    refresh_pose_valid=saved_pose_v;refresh_alpha=saved_alpha;

    glow_ship_valid[1]=FALSE;reticle_bank[2].valid=FALSE;
    old_target_line=saved_tline;
    *(BYTE **)(image+0x87038)=saved_vbuf;
    *(float *)(image+0xaf0b4)=saved_w;*(float *)(image+0xc8630)=saved_h;
    ui_x=saved_ux;ui_y=saved_uy;installed=saved_inst;
    old_ship_effects=saved_eff;ui_steps=saved_uisteps;ui_angle_step=saved_angstep;
    *(DWORD *)(image+0x8c96c)=saved_spin;image[0x8c974]=saved_bank;
    *(SHORT *)(image+0x8bb9c)=saved_timer;*(SHORT *)(image+0x664820)=saved_own;
    refresh_active=saved_ref_act;

    /* Verify softened Purkinje saturation floor (~0.82x = 210/256 instead of steep 0.66x) */
    test_same_pictures();
    test_scene_light(image);
    test_track_reflect(image);

    rt_scn_obj_count=0;

    *(BYTE **)(image+0x518030)=saved_ships;
    ((BYTE **)(image+0x517d00))[0]=saved_model0;
    render_entries=saved_entries;
    *(int *)(image+0x53f19c)=saved_qcount;
    *(WORD *)(image+0xc8620)=saved_sets;
    *(BYTE ***)(image+0x6650fc)=saved_objs;
    *(BYTE **)(image+0x65f794)=saved_track;*(BYTE **)(image+0x517958)=saved_cfg;
    scene_track_faces_ptr=0;scene_track_face_count=0;rt_baked_valid=FALSE;rt_dyn_sat_active=FALSE;
    initialize_scene_lighting(settings);
    *(DWORD *)(image+0x8c98c)=saved_view;*(DWORD *)(image+0x8c9d4)=saved_menu;*(DWORD *)(image+0x89cb0)=saved_modal;
    refresh_race=saved_race;shadows_active=saved_shadows;exhaust_active=saved_exhaust;old_finish_transform=saved_finish;
    *(BYTE **)(image+0x53f190)=saved_buffer;*(BYTE **)(image+0x53f1a0)=saved_start;*(BYTE **)(image+0x631d54)=saved_end;
    *(BYTE **)(image+0x7c9690)=saved_screen;*(UINT *)(image+0xc8610)=saved_size;*(UINT *)(image+0x631d50)=saved_count;
}
