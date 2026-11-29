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
            if(!scene_light_load_yaml_file(yaml_file,FALSE) || scene_shadow_lift>150 || scene_highlights!=100)ExitProcess(159);
            /* Shipped config enables baked RT and Purkinje dynamic saturation (capped <=1.0x). */
            for(UINT s=1;s<SCENE_TRACK_SLOTS;++s) {
                if(scene_profiles[s].rt_mode==SCENE_RT_OFF || !scene_profiles[s].rt_dynamic_sat)ExitProcess(160);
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
    static BYTE ship_obj[64],ship_skel[80],ship_table[15*240],ship_entries[2*96];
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
    ui_hd_scale_saturation((const BYTE[]) {20, 20, 120, 255}, ret_buf, 1, 0.82f);
    if(ret_buf[2]<104 || ret_buf[2]>112)ExitProcess(188);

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
