static UINT scene_finish_calls;
static BOOL scene_expect_world_reset=TRUE;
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
        ((RefreshVoidFn)(image+0x283f0))();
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
            if(!scene_light_load_yaml_file(yaml_file,FALSE) || scene_shadow_lift || scene_highlights!=100)ExitProcess(159);
            /* All 8 retail tracks must have multi-bounce RT & dynamic saturation active. */
            for(UINT s=1;s<SCENE_TRACK_SLOTS;++s) {
                if(scene_profiles[s].rt_mode==SCENE_RT_OFF || scene_profiles[s].rt_bounces<3 || !scene_profiles[s].rt_dynamic_sat)ExitProcess(160);
            }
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
    if(rt_track_tags[0*RT_GRID_VERTS+12]!=1 || rt_track_tags[1*RT_GRID_VERTS+12]!=2)ExitProcess(165);
    /* Verify adaptive track subdivision:
     * 1) Uniformly sunlit face 1 stays 1x1 in-place (4 verts, 2 tris) with baked SUN tag.
     * 2) Shadow-edge face (level 2) close to camera subdivides 4x4 (25 verts, 32 tris).
     * 3) Far-distance face (d > 8.5 D3D units) drops to 1x1 in-place even at level 2. */
    static BYTE sub_entry[96];
    static LitVertex sub_src_v[4];
    static ShadowTriangle sub_src_t[2];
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
    if(*(UINT *)(sub_entry+0x4c)!=4 || sub_src_v[0].reserved!=RT_BAKED_SUN_TAG)ExitProcess(166);
    /* Force level 2 (shadow edge) close to camera -> must subdivide 4x4 (25 verts, 32 tris). */
    rt_track_level[1]=2;
    rt_begin_track_frame();
    rt_subdivide_track_entry(sub_entry,1,1);
    ShadowList *out_lists=*(ShadowList **)(sub_entry+0x50);
    LitVertex *out_verts=*(LitVertex **)(sub_entry+0x48);
    if(*(UINT *)(sub_entry+0x4c)!=RT_GRID_VERTS || !out_lists || out_lists[0].count!=RT_SUB_TRIS ||
       !out_verts || out_verts[12].x<0.49f || out_verts[12].x>0.51f || out_verts[12].reserved!=RT_BAKED_SUN_TAG)ExitProcess(167);
    /* Same level-2 face far from camera (>8.5 D3D units) -> must stay 1x1 in-place. */
    sub_src_v[0].x=12.0f;sub_src_v[1].x=13.0f;sub_src_v[2].x=13.0f;sub_src_v[3].x=12.0f;
    *(LitVertex **)(sub_entry+0x48)=sub_src_v;*(UINT *)(sub_entry+0x4c)=4;*(ShadowList **)(sub_entry+0x50)=sub_src_lists;
    rt_begin_track_frame();
    rt_subdivide_track_entry(sub_entry,1,1);
    if(*(UINT *)(sub_entry+0x4c)!=4 || sub_src_v[0].reserved!=RT_BAKED_SUN_TAG)ExitProcess(168);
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
