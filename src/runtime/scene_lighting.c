/* Per-track pure lighting: intensity, contrast, midtone gamma, sky dome
 * brightness, and directional sun/hemisphere shading on TRACK.TRF normals.
 * Strictly preserves all original color hues (zero color tinting or split-
 * toning). Driven by manifests/lighting.yaml (hot-reloaded automatically while
 * racing), falling back to Wipeout2097.ini ShadowLiftPercent/HighlightsPercent
 * when no YAML file is present. Source files on disk, HUD/text, trails, and
 * blended effects are never altered; original track face RGBs are backed up in
 * memory so every reload recomputes cleanly from baked lighting. */
#define SCENE_TRACK_MAX_FACES 8192
#define SCENE_TRACK_SLOTS 9 /* 0 = defaults/unknown, 1..8 = the 8 retail tracks */

enum {
    SCENE_RT_OFF = 0,
    SCENE_RT_DAY_FULL = 1,
    SCENE_RT_DAY_PRESERVE = 2,
    SCENE_RT_NIGHT_LOCAL = 3
};

typedef struct SceneTrackProfile {
    UINT shadows;        /* 0..300 (0 = neutral; legacy shadow lift) */
    UINT highlights;     /* 0..300 (100 = neutral; legacy highlight gain) */
    float exposure;      /* 0.1..4.0 overall intensity (1.0 = neutral) */
    float contrast;      /* 0.2..3.0 S-curve around 0.5 (1.0 = neutral) */
    float gamma;         /* 0.2..3.0 midtone power curve (1.0 = neutral) */
    float sky_exposure;  /* 0.2..4.0 sky dome brightness (1.0 = neutral) */
    float track_boost;   /* 0.2..4.0 road/wall balance before directional sun */
    float sun_dir[3];    /* Y-up direction toward the light source */
    float sun_strength;  /* 0.0..3.0 pure white directional sun strength (fallback when rt_mode=off) */
    float sky_strength;  /* 0.0..1.0 hemisphere shading blend (fallback when rt_mode=off) */
    float shadow_depth;  /* 0.0..1.0 shaded-wall floor under hemisphere light */
    float shadow_floor;  /* 0.0..1.0 baked lum below which sun is occluded */
    float shadow_ceil;   /* 0.0..1.0 baked lum above which sun is full */
    UINT rt_mode;        /* 0=off, 1=day_full, 2=day_preserve, 3=night_local */
    UINT rt_bounces;     /* 1..4 radiosity GI bounces (+ final gather = 2..5 total bounces) */
    float rt_sun_boost;  /* 0.0..3.0 ray-traced direct sun intensity */
    float rt_sky_fill;   /* 0.0..2.0 ray-traced hemisphere sky fill */
    float rt_gi_bounce;  /* 0.0..2.0 multi-bounce GI intensity */
    float rt_sun_cone;   /* 0.01..0.25 soft-penumbra solar disc radius */
    float rt_ship_metal; /* 0..2 light of the surroundings on the metal ships; 0 = the game's ships */
    float rt_ship_shine; /* 0..2 sun and lamp highlights on them */
    float rt_ship_relief; /* 0..2 how deep their panels are cut */
    float rt_ship_round; /* 0..1 how far their panels shade as one rounded surface */
    float rt_ship_exhaust; /* 0..2 exhaust light on the hull and the track; 0 = off */
    float rt_track_metal; /* 0..1 how far the road and its walls are metal; 0 = painted */
    float rt_track_shine; /* 0..2 lamps and sun on that metal */
    float rt_scene_metal; /* 0..1 the same for scenery */
    float rt_track_wet; /* 0..1.5 how wet it is: 0 dry, 0.35 damp, 1 soaked */
    float rt_track_dry; /* 0..2 the shine of what is dry */
    float rt_track_ice; /* 0..1 how far the wet of it is frozen */
    float rt_track_under; /* 0..1 how wet it is well under cover, where no rain comes */
    float rt_bloom; /* 0..1.5 how strong the glow is (bloom.c) */
    float rt_screens; /* 0..1 boards that change, signs and start lights are their own light */
    float rt_board_gloss; /* 0..2 what the boards mirror */
    float rt_board_scan; /* 0..1 a screen's scanlines: how dark every other line is (1: half as bright; track_reflect.c) */
    float rt_board_scan_lines; /* 4..480 a screen's lines, dark and clear, as many pairs from its top to its bottom whatever its size */
    float rt_board_flicker; /* 0..1 a screen's flicker: 1, its brightness between three quarters and five quarters of it */
    float rt_board_flicker_hz; /* 0..240 how many times a second, in real time */
    float rt_sat_hold; /* 0..1 and how much the strongest colours are held back */
    float rt_sat; /* 0..1 how much of the saturation curve (ui_hd.c) */
    float rt_track_expose; /* 0.2..8 how bright what is mirrored is shown */
    float rt_scene_gloss; /* 0..2 what scenery of metal or glass mirrors */
    UINT rt_frosting;     /* 0: the light alone, with nothing that shines on it */
    float rt_track_least; /* 0..1 the share of its shine the clouds leave anywhere */
    float rt_track_rough; /* 0..1 how far that is drawn out: ice little, asphalt more */
    float rt_track_ripple; /* 0..2 how much its water moves */
    float rt_track_rain;   /* 0 | 1 does it rain: standing water, and drops on it */
    float rt_track_pools;  /* 0..2 how much of it stands under water where it rains */
    float rt_track_rails;  /* 0..2 how much its rails mirror, as rough metal */
    float rt_track_relief; /* 0..2 how deep its grain, joints and plates are cut (a normal map) */
    float rt_track_detail; /* 0..1 how much of Neon's grit (detail-asphalt.png) its asphalt takes (track_materials.c; 0 none) */
    float rt_track_asphalt; /* 0..1 its turquoise ice made cold dark asphalt as the page loads (track_materials.c; 0 none) */
    float rt_track_sheets;  /* 0..1 frozen sheets: its pools as ice, with no rain, on slopes too (track_puddles.c; 0 none) */
    float rt_track_glint;   /* 0..1 frost on clear asphalt: sparse cold glints in its gloss (track_materials.c; 0 none) */
    float rt_ship_horizon;  /* the least a hull's mirrored horizon falls to (ship_metal.c; 0: as it falls) */
    float rt_ship_bounce;   /* how much of the lit scenery's light reaches a ship's shadowed side on a baked track (1) */
    float rt_scene_light; /* 0..2 scenery lit by the texel; 0 = by its corners */
    UINT rt_dynamic_sat; /* 0=off, 1=real-life Purkinje shade + Hunt sunlight saturation */
} SceneTrackProfile;

#define RT_BAKED_SHADE_TAG 0x574f5253u /* 'WORS': Purkinje shade (0.66x sat) */
#define RT_BAKED_MID_TAG   0x574f524du /* 'WORM': Full native saturation (1.00x cap) */
#define RT_BAKED_SUN_TAG   0x574f5248u /* 'WORH': Soft-shade transition (0.84x sat) */
static BOOL rt_dyn_sat_active;
static void rt_prepare_track(UINT slot);
static BOOL rt_is_baked_tag(DWORD tag);
static void rt_clear_baked_tags(BYTE *vertices,UINT count);

static const BYTE scene_track_ids[SCENE_TRACK_SLOTS]={0,1,8,13,20,2,17,6,7};
static SceneTrackProfile scene_profiles[SCENE_TRACK_SLOTS];
static BOOL scene_yaml_loaded;
static DWORD scene_yaml_gen=1;
static FILETIME scene_yaml_mtime;
static DWORD scene_yaml_last_check;
static WCHAR scene_yaml_path[MAX_PATH];

static UINT scene_shadow_lift;
static UINT scene_highlights=100;
static BOOL scene_hotkey_override;
static BYTE scene_light_curve[256];
static UINT scene_sky_fp=256; /* 8.8 fixed point (256 = 1.0) */
static BOOL scene_grade_active;
static UINT scene_active_slot;
static DWORD scene_built_gen;

static WCHAR scene_light_settings[MAX_PATH];
static DWORD scene_light_notice_until;
static BOOL scene_light_notice;

/* Original TRACK.TRF face RGB backup for non-destructive track relighting. */
static BYTE scene_track_orig_rgb[SCENE_TRACK_MAX_FACES*3];
static const BYTE *scene_track_faces_ptr;
static UINT scene_track_face_count;
static UINT scene_track_applied_slot;
static DWORD scene_track_applied_gen;

/* For maintainers, with WO4K_LIGHT_CAPTURE=1 in the environment
 * (tools\capture-light-preview.cmd): F9 in a race holds the scene still and
 * takes three screenshots of it: lit as the game lights it, fully lit, and
 * unlit, which leaves what these settings never touch. Then the race runs
 * on. Setup's preview of these settings is made from the three
 * (tools/Build-LightPreview.py). The screenshot code steps through them. */
enum {SCENE_CAPTURE_OFF,SCENE_CAPTURE_LIT,SCENE_CAPTURE_FULL,SCENE_CAPTURE_BARE,SCENE_CAPTURE_STATES};
static BOOL scene_light_capture_offered;
static UINT scene_light_capture;

static float light_clamp(float x,float lo,float hi) {return x<lo?lo:(x>hi?hi:x);}
static float light_sqrt(float x) {
    if(x<=0)return 0;
    float y;__asm__("sqrtss %1,%0":"=x"(y):"x"(x));return y; /* as fsqrt, rounded to a float */
}
/* Portable freestanding pow(x, p) for x in (0, 1] and p > 0, accurate to <1e-5. */
static float light_pow(float x,float p) {
    if(x<=0)return 0;
    if(x>=1 || p==1)return x;
    union {float f;DWORD u;} v;v.f=x;
    int e=(int)((v.u>>23)&255)-127;
    v.u=(v.u&0x7fffffu)|(127u<<23);
    float m=v.f,t=(m-1)/(m+1),t2=t*t;
    float lnm=2*t*(1+t2*(1.0f/3+t2*(1.0f/5+t2*(1.0f/7))));
    float y=((float)e+lnm*1.44269504f)*p;
    if(y<-30)return 0;
    if(y>0)return 1;
    int k=(int)y;if((float)k>y)--k;
    float f=y-(float)k,u=f*0.69314718f;
    float ef=1+u*(1+u*(0.5f+u*(0.16666667f+u*(0.04166667f+u*(0.00833333f+u*0.00138889f)))));
    v.u=(DWORD)(k+127)<<23;
    return ef*v.f;
}
static float light_smoothstep(float a,float b,float x) {
    if(b<=a)return x>=b?1:0;
    float t=light_clamp((x-a)/(b-a),0,1);
    return t*t*(3-2*t);
}
static void scene_profile_neutral(SceneTrackProfile *p) {
    p->shadows=0;p->highlights=100;
    p->exposure=1;p->contrast=1;p->gamma=1;p->sky_exposure=1;
    p->track_boost=1;
    p->sun_dir[0]=0.45f;p->sun_dir[1]=0.72f;p->sun_dir[2]=0.52f;
    p->sun_strength=0;p->sky_strength=0;p->shadow_depth=0.55f;
    p->shadow_floor=0.06f;p->shadow_ceil=0.22f;
    p->rt_mode=SCENE_RT_OFF;p->rt_bounces=3;
    p->rt_sun_boost=1.18f;p->rt_sky_fill=0.70f;p->rt_gi_bounce=0.55f;
    p->rt_screens=p->rt_board_gloss=p->rt_bloom=p->rt_sat=p->rt_sat_hold=0;p->rt_sun_cone=0.060f;p->rt_ship_metal=1;p->rt_ship_shine=1;p->rt_ship_relief=1;p->rt_ship_round=0.6f;p->rt_ship_exhaust=1;p->rt_track_metal=0;p->rt_track_shine=1;p->rt_scene_metal=0;p->rt_scene_light=1;p->rt_track_wet=0;p->rt_track_dry=1;p->rt_track_ice=0;p->rt_track_least=0.45f;p->rt_track_expose=1.4f;p->rt_track_under=0;p->rt_scene_gloss=1;p->rt_frosting=1;p->rt_track_rough=0.5f;p->rt_track_ripple=0.35f;p->rt_track_pools=0.5f;p->rt_track_rails=1;p->rt_track_relief=1;p->rt_track_detail=0;p->rt_track_asphalt=0;p->rt_track_sheets=0;p->rt_track_glint=0;p->rt_ship_horizon=0;p->rt_ship_bounce=1;p->rt_dynamic_sat=1;
    p->rt_board_scan=0;p->rt_board_scan_lines=48.0f;p->rt_board_flicker=0;p->rt_board_flicker_hz=60.0f; /* (screens' lines and flicker: frozen and off, Bruno 2026-12-05) */
}
static UINT scene_track_slot_for_id(UINT track_id) {
    for(UINT i=1;i<SCENE_TRACK_SLOTS;++i)if(scene_track_ids[i]==track_id)return i;
    return 0;
}
static UINT scene_current_track_slot(void) {
    if(!game)return 0;
    const BYTE *config=*(const BYTE *const *)(game+0x517958);
    return config?scene_track_slot_for_id(config[1]):0;
}
/* A level load draws its own frames (a loading screen) with the race flags of
 * the previous race still set, while it overwrites that level's track, object
 * list and vertices. Nothing is lit or baked from the first such frame until a
 * track is drawn again, and the old level's bake is forgotten: reading the list
 * being overwritten crashed, and the next level can land on the same addresses. */
static BOOL scene_level_loading;
static BOOL scene_light_racing(void) {
    return installed && refresh_race && !scene_level_loading && *(DWORD *)(game+0x8c98c) && !*(DWORD *)(game+0x8c9d4);
}
/* Build the 256-entry hue-preserving intensity LUT for the active track. */
static void scene_light_rebuild_for(UINT slot) {
    if(slot>=SCENE_TRACK_SLOTS)slot=0;
    const SceneTrackProfile *p=scene_profiles+slot;
    UINT shd=scene_hotkey_override?scene_shadow_lift:p->shadows;
    UINT hi=scene_hotkey_override?scene_highlights:p->highlights;
    if(!scene_yaml_loaded) {shd=scene_shadow_lift;hi=scene_highlights;}
    BOOL pure_curve=p->exposure==1 && p->gamma==1 && p->contrast==1;
    for(UINT c=0;c<256;++c) {
        /* y=x+s*x*(1-x)^2. Black/white stay fixed; the lift tapers toward
         * highlights. s<=3 keeps the curve monotonic, including at the cap. */
        UINT lift=(shd*c*(255-c)*(255-c)+3251250u)/6502500u;
        UINT value=c+lift;
        /* Adjust the upper half around a fixed midpoint. 100 is neutral;
         * 0 compresses highlights to the midpoint, 300 increases their gain. */
        if(value>128)value=128+((value-128)*hi+50)/100;
        if(value>255)value=255;
        if(!pure_curve && value) {
            float x=light_clamp((float)value/255.0f*p->exposure,0,1);
            if(p->gamma!=1)x=light_pow(x,p->gamma);
            if(p->contrast!=1) {
                x=x<0.5f?0.5f*light_pow(2*x,p->contrast):1.0f-0.5f*light_pow(2*(1-x),p->contrast);
            }
            value=(UINT)(light_clamp(x,0,1)*255.0f+0.5f);
            if(value>255)value=255;
        }
        scene_light_curve[c]=(BYTE)value;
    }
    scene_sky_fp=(UINT)(light_clamp(p->sky_exposure,0.2f,4.0f)*256.0f+0.5f);
    scene_grade_active=shd!=0 || hi!=100 || !pure_curve || scene_sky_fp!=256;
    scene_active_slot=slot;
    scene_built_gen=scene_yaml_gen;
}
static void scene_light_rebuild(void) {
    scene_light_rebuild_for(scene_active_slot);
}
static void scene_light_set(UINT percent) {
    scene_shadow_lift=percent>300?300:percent;
    scene_hotkey_override=TRUE;
    scene_light_rebuild();
}
static void scene_highlights_set(UINT percent) {
    scene_highlights=percent>300?300:percent;
    scene_hotkey_override=TRUE;
    scene_light_rebuild();
}
static void scene_light_number(WCHAR *text,UINT n) {
    WCHAR reverse[4];UINT at=0,used=0;
    do{reverse[used++]=(WCHAR)(L'0'+n%10);n/=10;}while(n);
    while(used)text[at++]=reverse[--used];text[at]=0;
}
static BOOL scene_light_key(SHORT key) {
    if(key==0x43 && scene_light_capture_offered && scene_light_racing()) { /* DirectInput F9. */
        if(!scene_light_capture)scene_light_capture=SCENE_CAPTURE_LIT;
        wo_render_event("render_light_capture",scene_light_capture);
        return TRUE;
    }
    BOOL highlights=key==0xc9 || key==0xd1; /* DirectInput Page Up / Page Down. */
    int delta=(key==0x0d || key==0x4e || key==0xc9)?5:((key==0x0c || key==0x4a || key==0xd1)?-5:0);
    if(!delta || !scene_light_racing() || *(DWORD *)(game+0x89cb0))return FALSE;
    int next=(int)(highlights?scene_highlights:scene_shadow_lift)+delta;
    if(highlights)scene_highlights_set(next<0?0:(UINT)next);
    else scene_light_set(next<0?0:(UINT)next);
    scene_light_notice=TRUE;scene_light_notice_until=GetTickCount()+2500;
    WCHAR value[4];scene_light_number(value,highlights?scene_highlights:scene_shadow_lift);
    setting_write(L"Render",highlights?L"HighlightsPercent":L"ShadowLiftPercent",value,scene_light_settings);
    wo_render_event(highlights?"render_highlights_percent":"render_shadow_lift_percent",highlights?scene_highlights:scene_shadow_lift);
    return TRUE;
}
/* Strictly hue-preserving lighting intensity: scales R, G, B equally by peak. */
static DWORD scene_light_color(DWORD color) {
    UINT r=(color>>16)&255,g=(color>>8)&255,b=color&255;
    UINT peak=r>g?r:g;if(b>peak)peak=b;
    if(!peak)return color;
    UINT lifted=scene_light_curve[peak];
    if(lifted==peak)return color;
    r=(r*lifted+peak/2)/peak;g=(g*lifted+peak/2)/peak;b=(b*lifted+peak/2)/peak;
    return (color&0xff000000u)|(r<<16)|(g<<8)|b;
}

/* --- Freestanding YAML parser for manifests/lighting.yaml ------------------- */
static BOOL yaml_space(char c) {return c==' ' || c=='\t';}
static char yaml_lower(char c) {return c>='A' && c<='Z'?(char)(c+32):c;}
static BOOL yaml_ieq(const char *a,UINT len,const char *b) {
    UINT i=0;for(;i<len && b[i];++i)if(yaml_lower(a[i])!=b[i])return FALSE;
    return i==len && !b[i];
}
static BOOL yaml_parse_float(const char **cursor,const char *end,float *out) {
    const char *p=*cursor;
    while(p<end && yaml_space(*p))++p;
    if(p>=end)return FALSE;
    BOOL neg=FALSE;
    if(*p=='-'){neg=TRUE;++p;}else if(*p=='+')++p;
    BOOL any=FALSE;double value=0,frac=0.1;
    while(p<end && *p>='0' && *p<='9'){value=value*10+(*p-'0');any=TRUE;++p;}
    if(p<end && *p=='.') {
        ++p;
        while(p<end && *p>='0' && *p<='9'){value+=(*p-'0')*frac;frac*=0.1;any=TRUE;++p;}
    }
    if(!any)return FALSE;
    *out=(float)(neg?-value:value);*cursor=p;return TRUE;
}
static BOOL yaml_parse_vec3(const char *p,const char *end,float out[3],float lo,float hi) {
    while(p<end && yaml_space(*p))++p;
    if(p>=end || *p!='[')return FALSE;
    ++p;
    float tmp[3];
    for(UINT i=0;i<3;++i) {
        if(!yaml_parse_float(&p,end,&tmp[i]))return FALSE;
        while(p<end && yaml_space(*p))++p;
        if(i<2) {if(p>=end || *p!=',')return FALSE;++p;}
    }
    while(p<end && yaml_space(*p))++p;
    if(p>=end || *p!=']')return FALSE;
    for(UINT i=0;i<3;++i)out[i]=light_clamp(tmp[i],lo,hi);
    return TRUE;
}
static int yaml_track_slot_for_name(const char *name,UINT len) {
    static const struct {const char *key;BYTE slot;} map[]={
        {"talons_reach",1},{"track01",1},{"talon",1},
        {"sagarmatha",2},{"track08",2},
        {"valparaiso",3},{"track13",3},
        {"phenitia_park",4},{"track20",4},{"phenitia",4},
        {"gare_deuropa",5},{"track02",5},{"gare",5},
        {"odessa_keys",6},{"track17",6},{"odessa",6},
        {"vostok_island",7},{"track06",7},{"vostok",7},
        {"spilskinanke",8},{"track07",8},
    };
    for(UINT i=0;i<sizeof(map)/sizeof(map[0]);++i)
        if(yaml_ieq(name,len,map[i].key))return map[i].slot;
    return -1;
}
static void yaml_apply_field(SceneTrackProfile *p,const char *key,UINT klen,const char *val,const char *end) {
    float f=0;const char *vp=val;
    if(yaml_ieq(key,klen,"shadows")) {if(yaml_parse_float(&vp,end,&f))p->shadows=(UINT)light_clamp(f+0.5f,0,300);}
    else if(yaml_ieq(key,klen,"highlights")) {if(yaml_parse_float(&vp,end,&f))p->highlights=(UINT)light_clamp(f+0.5f,0,300);}
    else if(yaml_ieq(key,klen,"exposure")) {if(yaml_parse_float(&vp,end,&f))p->exposure=light_clamp(f,0.1f,4.0f);}
    else if(yaml_ieq(key,klen,"contrast")) {if(yaml_parse_float(&vp,end,&f))p->contrast=light_clamp(f,0.2f,3.0f);}
    else if(yaml_ieq(key,klen,"gamma")) {if(yaml_parse_float(&vp,end,&f))p->gamma=light_clamp(f,0.2f,3.0f);}
    else if(yaml_ieq(key,klen,"sky_exposure")) {if(yaml_parse_float(&vp,end,&f))p->sky_exposure=light_clamp(f,0.2f,4.0f);}
    else if(yaml_ieq(key,klen,"track_boost")) {if(yaml_parse_float(&vp,end,&f))p->track_boost=light_clamp(f,0.2f,4.0f);}
    else if(yaml_ieq(key,klen,"sun_dir")) yaml_parse_vec3(val,end,p->sun_dir,-10.0f,10.0f);
    else if(yaml_ieq(key,klen,"sun_strength")) {if(yaml_parse_float(&vp,end,&f))p->sun_strength=light_clamp(f,0.0f,3.0f);}
    else if(yaml_ieq(key,klen,"sky_strength")) {if(yaml_parse_float(&vp,end,&f))p->sky_strength=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"shadow_depth")) {if(yaml_parse_float(&vp,end,&f))p->shadow_depth=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"shadow_floor")) {if(yaml_parse_float(&vp,end,&f))p->shadow_floor=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"shadow_ceil")) {if(yaml_parse_float(&vp,end,&f))p->shadow_ceil=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_mode")) {
        UINT vlen=(UINT)(end-val);
        while(vlen && yaml_space(val[vlen-1]))--vlen;
        if(yaml_ieq(val,vlen,"off") || yaml_ieq(val,vlen,"none"))p->rt_mode=SCENE_RT_OFF;
        else if(yaml_ieq(val,vlen,"day_full") || yaml_ieq(val,vlen,"day"))p->rt_mode=SCENE_RT_DAY_FULL;
        else if(yaml_ieq(val,vlen,"day_preserve") || yaml_ieq(val,vlen,"preserve"))p->rt_mode=SCENE_RT_DAY_PRESERVE;
        else if(yaml_ieq(val,vlen,"night_local") || yaml_ieq(val,vlen,"night"))p->rt_mode=SCENE_RT_NIGHT_LOCAL;
    }
    else if(yaml_ieq(key,klen,"rt_bounces")) {if(yaml_parse_float(&vp,end,&f))p->rt_bounces=(UINT)light_clamp(f+0.5f,1.0f,4.0f);}
    else if(yaml_ieq(key,klen,"rt_sun_boost")) {if(yaml_parse_float(&vp,end,&f))p->rt_sun_boost=light_clamp(f,0.0f,3.0f);}
    else if(yaml_ieq(key,klen,"rt_sky_fill")) {if(yaml_parse_float(&vp,end,&f))p->rt_sky_fill=light_clamp(f,0.0f,2.0f);}
    else if(yaml_ieq(key,klen,"rt_gi_bounce")) {if(yaml_parse_float(&vp,end,&f))p->rt_gi_bounce=light_clamp(f,0.0f,2.0f);}
    else if(yaml_ieq(key,klen,"rt_sun_cone")) {if(yaml_parse_float(&vp,end,&f))p->rt_sun_cone=light_clamp(f,0.01f,0.25f);}
    else if(yaml_ieq(key,klen,"rt_ship_relief")) {if(yaml_parse_float(&vp,end,&f))p->rt_ship_relief=light_clamp(f,0.0f,2.0f);}
    else if(yaml_ieq(key,klen,"rt_ship_shine")) {if(yaml_parse_float(&vp,end,&f))p->rt_ship_shine=light_clamp(f,0.0f,2.0f);}
    else if(yaml_ieq(key,klen,"rt_ship_metal")) {if(yaml_parse_float(&vp,end,&f))p->rt_ship_metal=light_clamp(f,0.0f,2.0f);}
    else if(yaml_ieq(key,klen,"rt_ship_round")) {if(yaml_parse_float(&vp,end,&f))p->rt_ship_round=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_track_metal")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_metal=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_track_shine")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_shine=light_clamp(f,0.0f,2.0f);}
    else if(yaml_ieq(key,klen,"rt_scene_metal")) {if(yaml_parse_float(&vp,end,&f))p->rt_scene_metal=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_track_wet")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_wet=light_clamp(f,0.0f,2.0f);}
    else if(yaml_ieq(key,klen,"rt_track_dry")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_dry=light_clamp(f,0.0f,2.0f);}
    else if(yaml_ieq(key,klen,"rt_track_ice")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_ice=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_scene_gloss")) {if(yaml_parse_float(&vp,end,&f))p->rt_scene_gloss=light_clamp(f,0.0f,2.0f);}
    else if(yaml_ieq(key,klen,"rt_track_under")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_under=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_screens")) {if(yaml_parse_float(&vp,end,&f))p->rt_screens=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_board_gloss")) {if(yaml_parse_float(&vp,end,&f))p->rt_board_gloss=light_clamp(f,0.0f,2.0f);}
    else if(yaml_ieq(key,klen,"rt_board_scan")) {if(yaml_parse_float(&vp,end,&f))p->rt_board_scan=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_board_scan_lines")) {if(yaml_parse_float(&vp,end,&f))p->rt_board_scan_lines=light_clamp(f,4.0f,480.0f);}
    else if(yaml_ieq(key,klen,"rt_board_flicker")) {if(yaml_parse_float(&vp,end,&f))p->rt_board_flicker=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_board_flicker_hz")) {if(yaml_parse_float(&vp,end,&f))p->rt_board_flicker_hz=light_clamp(f,0.0f,240.0f);}
    else if(yaml_ieq(key,klen,"rt_bloom")) {if(yaml_parse_float(&vp,end,&f))p->rt_bloom=light_clamp(f,0.0f,1.5f);}
    else if(yaml_ieq(key,klen,"rt_sat_hold")) {if(yaml_parse_float(&vp,end,&f))p->rt_sat_hold=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_sat")) {if(yaml_parse_float(&vp,end,&f))p->rt_sat=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_track_expose")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_expose=light_clamp(f,0.2f,8.0f);}
    else if(yaml_ieq(key,klen,"rt_track_least")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_least=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_track_rough")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_rough=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_track_ripple")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_ripple=light_clamp(f,0.0f,2.0f);}
    else if(yaml_ieq(key,klen,"rt_track_relief")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_relief=light_clamp(f,0.0f,2.0f);}
    else if(yaml_ieq(key,klen,"rt_track_detail")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_detail=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_track_asphalt")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_asphalt=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_track_sheets")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_sheets=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_track_glint")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_glint=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_ship_horizon")) {if(yaml_parse_float(&vp,end,&f))p->rt_ship_horizon=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_ship_bounce")) {if(yaml_parse_float(&vp,end,&f))p->rt_ship_bounce=light_clamp(f,0.0f,4.0f);}
    else if(yaml_ieq(key,klen,"rt_track_rails")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_rails=light_clamp(f,0.0f,2.0f);}
    else if(yaml_ieq(key,klen,"rt_track_rain")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_rain=light_clamp(f,0.0f,1.0f);}
    else if(yaml_ieq(key,klen,"rt_track_pools")) {if(yaml_parse_float(&vp,end,&f))p->rt_track_pools=light_clamp(f,0.0f,2.0f);}
    else if(yaml_ieq(key,klen,"rt_scene_light")) {if(yaml_parse_float(&vp,end,&f))p->rt_scene_light=light_clamp(f,0.0f,2.0f);}
    else if(yaml_ieq(key,klen,"rt_ship_exhaust")) {if(yaml_parse_float(&vp,end,&f))p->rt_ship_exhaust=light_clamp(f,0.0f,2.0f);}
    else if(yaml_ieq(key,klen,"rt_frosting")) {
        UINT vlen=(UINT)(end-val);
        while(vlen && yaml_space(val[vlen-1]))--vlen;
        p->rt_frosting=!(yaml_ieq(val,vlen,"false") || yaml_ieq(val,vlen,"off") || yaml_ieq(val,vlen,"0"));
    }
    else if(yaml_ieq(key,klen,"rt_dynamic_sat")) {
        UINT vlen=(UINT)(end-val);
        while(vlen && yaml_space(val[vlen-1]))--vlen;
        if(yaml_ieq(val,vlen,"true") || yaml_ieq(val,vlen,"on") || yaml_ieq(val,vlen,"1"))p->rt_dynamic_sat=1;
        else if(yaml_ieq(val,vlen,"false") || yaml_ieq(val,vlen,"off") || yaml_ieq(val,vlen,"0"))p->rt_dynamic_sat=0;
    }
}
static BOOL scene_light_parse_yaml(const char *text,UINT length) {
    SceneTrackProfile parsed[SCENE_TRACK_SLOTS];
    BOOL track_seen[SCENE_TRACK_SLOTS];
    for(UINT i=0;i<SCENE_TRACK_SLOTS;++i){scene_profile_neutral(parsed+i);track_seen[i]=FALSE;}
    UINT section=0; /* 0 = none, 1 = defaults, 2 = tracks */
    int target=-1;
    BOOL any_section=FALSE;
    UINT at=0;
    while(at<length) {
        UINT line_start=at;
        while(at<length && text[at]!='\n' && text[at]!='\r')++at;
        UINT line_end=at;
        while(at<length && (text[at]=='\n' || text[at]=='\r'))++at;
        /* Strip # comments. */
        for(UINT i=line_start;i<line_end;++i)if(text[i]=='#'){line_end=i;break;}
        while(line_end>line_start && yaml_space(text[line_end-1]))--line_end;
        UINT indent=0;
        while(line_start+indent<line_end && text[line_start+indent]==' ')++indent;
        UINT p=line_start+indent;
        if(p>=line_end)continue;
        UINT colon=p;
        while(colon<line_end && text[colon]!=':')++colon;
        if(colon>=line_end)continue;
        UINT klen=colon-p;
        while(klen && yaml_space(text[p+klen-1]))--klen;
        UINT vstart=colon+1;
        while(vstart<line_end && yaml_space(text[vstart]))++vstart;
        if(indent==0) {
            if(yaml_ieq(text+p,klen,"defaults")){section=1;target=0;any_section=TRUE;}
            else if(yaml_ieq(text+p,klen,"tracks")){section=2;target=-1;any_section=TRUE;}
            else {section=0;target=-1;}
            continue;
        }
        if(section==1) {
            yaml_apply_field(parsed+0,text+p,klen,text+vstart,text+line_end);
        } else if(section==2) {
            if(vstart>=line_end) {
                target=yaml_track_slot_for_name(text+p,klen);
                if(target>0 && !track_seen[target]) {
                    copy((BYTE *)(parsed+target),(const BYTE *)(parsed+0),sizeof(SceneTrackProfile));
                    track_seen[target]=TRUE;
                }
            } else if(target>0) {
                yaml_apply_field(parsed+target,text+p,klen,text+vstart,text+line_end);
            }
        }
    }
    if(!any_section)return FALSE;
    for(UINT i=1;i<SCENE_TRACK_SLOTS;++i)
        if(!track_seen[i])copy((BYTE *)(parsed+i),(const BYTE *)(parsed+0),sizeof(SceneTrackProfile));
    for(UINT i=0;i<SCENE_TRACK_SLOTS;++i)if(!parsed[i].rt_frosting)parsed[i].rt_ship_relief=parsed[i].rt_track_relief=parsed[i].rt_track_metal=parsed[i].rt_scene_metal=parsed[i].rt_scene_gloss=0;
    copy((BYTE *)scene_profiles,(const BYTE *)parsed,sizeof(scene_profiles));
    scene_yaml_loaded=TRUE;
    scene_hotkey_override=FALSE;
    scene_shadow_lift=scene_profiles[0].shadows;
    scene_highlights=scene_profiles[0].highlights;
    ++scene_yaml_gen;
    scene_light_rebuild_for(scene_current_track_slot());
    return TRUE;
}
static BOOL scene_light_load_yaml_file(const WCHAR *path,BOOL check_mtime) {
    if(!path || !path[0])return FALSE;
    WIN32_FILE_ATTRIBUTE_DATA info;
    if(!GetFileAttributesExW(path,GetFileExInfoStandard,&info) || (info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY))return FALSE;
    if(check_mtime && info.ftLastWriteTime.dwLowDateTime==scene_yaml_mtime.dwLowDateTime &&
       info.ftLastWriteTime.dwHighDateTime==scene_yaml_mtime.dwHighDateTime)return FALSE;
    if(info.nFileSizeHigh || !info.nFileSizeLow || info.nFileSizeLow>65536)return FALSE;
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,0,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,0);
    if(file==INVALID_HANDLE_VALUE)return FALSE;
    static char yaml_buf[65536];
    DWORD read=0;BOOL ok=ReadFile(file,yaml_buf,info.nFileSizeLow,&read,0) && read==info.nFileSizeLow;
    CloseHandle(file);
    if(!ok)return FALSE;
    scene_yaml_mtime=info.ftLastWriteTime;
    if(!scene_light_parse_yaml(yaml_buf,read))return FALSE;
    wo_render_event("render_lighting_yaml_loaded",scene_yaml_gen);
    return TRUE;
}
static void scene_light_build_yaml_path(const WCHAR *settings) {
    scene_yaml_path[0]=0;
    WCHAR override[MAX_PATH];
    UINT env_len=GetEnvironmentVariableW(L"WO4K_LIGHTING_YAML",override,MAX_PATH);
    if(env_len && env_len<MAX_PATH) {
        for(UINT i=0;i<=env_len;++i)scene_yaml_path[i]=override[i];
        return;
    }
    if(!settings)return;
    UINT slash=0;BOOL has_slash=FALSE;
    for(UINT i=0;settings[i] && i<MAX_PATH-32;++i) {
        if(settings[i]==L'\\' || settings[i]==L'/'){slash=i;has_slash=TRUE;}
    }
    if(!has_slash)return;
    UINT at=0;
    for(UINT i=0;i<=slash;++i)scene_yaml_path[at++]=settings[i];
    const WCHAR *rel=L"..\\manifests\\lighting.yaml";
    while(*rel && at<MAX_PATH-1)scene_yaml_path[at++]=*rel++;
    scene_yaml_path[at]=0;
}

/* Non-destructive pure-white directional sun + neutral hemisphere relighting on
 * TRACK.TRF faces in memory. Scales each face's original R, G, B by a single
 * scalar so original track color tones are never altered; uses baked luminance
 * as an occlusion mask so tunnels and overhangs stay genuinely dark. */
static void scene_light_apply_track(UINT slot) {
    if(!game)return;
    BYTE *track=*(BYTE **)(game+0x65f794);
    if(!track)return;
    LONG face_count=*(LONG *)(track+4);
    BYTE *faces=*(BYTE **)(track+16);
    if(!faces || face_count<=0 || face_count>SCENE_TRACK_MAX_FACES)return;
    UINT count=(UINT)face_count;
    if(faces!=scene_track_faces_ptr || count!=scene_track_face_count) {
        for(UINT i=0;i<count;++i) {
            scene_track_orig_rgb[i*3+0]=faces[i*20+16];
            scene_track_orig_rgb[i*3+1]=faces[i*20+17];
            scene_track_orig_rgb[i*3+2]=faces[i*20+18];
        }
        scene_track_faces_ptr=faces;
        scene_track_face_count=count;
        scene_track_applied_gen=0;
    }
    if(scene_track_applied_slot==slot && scene_track_applied_gen==scene_yaml_gen)return;
    const SceneTrackProfile *p=scene_profiles+(slot<SCENE_TRACK_SLOTS?slot:0);
    BOOL identity=!scene_yaml_loaded || (p->track_boost==1 && p->sun_strength==0 && p->sky_strength==0);
    if(identity) {
        for(UINT i=0;i<count;++i) {
            faces[i*20+16]=scene_track_orig_rgb[i*3+0];
            faces[i*20+17]=scene_track_orig_rgb[i*3+1];
            faces[i*20+18]=scene_track_orig_rgb[i*3+2];
        }
        scene_track_applied_slot=slot;scene_track_applied_gen=scene_yaml_gen;
        return;
    }
    float sx=p->sun_dir[0],sy=p->sun_dir[1],sz=p->sun_dir[2];
    float sl=light_sqrt(sx*sx+sy*sy+sz*sz);
    if(sl>0.0001f){sx/=sl;sy/=sl;sz/=sl;}else{sx=0;sy=1;sz=0;}
    for(UINT i=0;i<count;++i) {
        float r0=(float)scene_track_orig_rgb[i*3+0]/255.0f;
        float g0=(float)scene_track_orig_rgb[i*3+1]/255.0f;
        float b0=(float)scene_track_orig_rgb[i*3+2]/255.0f;
        /* Wipeout world coordinates are Y-down, so negate normal.vy for Y-up. */
        float nx=(float)(*(const SHORT *)(faces+i*20+8))/4096.0f;
        float ny=-(float)(*(const SHORT *)(faces+i*20+10))/4096.0f;
        float nz=(float)(*(const SHORT *)(faces+i*20+12))/4096.0f;
        float nl=light_sqrt(nx*nx+ny*ny+nz*nz);
        if(nl>0.0001f){nx/=nl;ny/=nl;nz/=nl;}else{nx=0;ny=1;nz=0;}
        float lum0=0.299f*r0+0.587f*g0+0.114f*b0;
        float mask=light_smoothstep(p->shadow_floor,p->shadow_ceil,lum0);
        float ndotl=nx*sx+ny*sy+nz*sz;
        float sun_w=light_clamp((ndotl+0.10f)/1.10f,0,1);
        float hemi=light_clamp(0.5f+0.5f*ny,0,1);
        float amb=(1.0f-p->sky_strength)+p->sky_strength*(p->shadow_depth*(1-hemi)+hemi);
        float mult=p->track_boost*(amb+p->sun_strength*sun_w*mask);
        /* Scale by peak so saturated lights retain exact hue when clamping. */
        float peak=r0>g0?r0:g0;if(b0>peak)peak=b0;
        float scale=peak>0?light_clamp(peak*mult,0,1)/peak:0;
        faces[i*20+16]=(BYTE)(light_clamp(r0*scale,0,1)*255.0f+0.5f);
        faces[i*20+17]=(BYTE)(light_clamp(g0*scale,0,1)*255.0f+0.5f);
        faces[i*20+18]=(BYTE)(light_clamp(b0*scale,0,1)*255.0f+0.5f);
    }
    scene_track_applied_slot=slot;scene_track_applied_gen=scene_yaml_gen;
}

/* Color-dependent legacy blend modes use RGB as opacity, even when alpha is
 * unchanged. Only adjust vertices used exclusively by depth-writing opaque
 * triangles. Shared opaque/blended vertices retain their exact original color.
 * Validate the whole stream before editing any vertices. */
static BOOL scene_light_classify(const BYTE *input,UINT length,UINT count) {
    UINT offset=0;DWORD blend=0,zwrite=1;
    if(count>65535)return FALSE;
    for(UINT i=0;i<count;++i)scene_light_usage[i]=0;
    while(offset<length) {
        if(length-offset<4)return FALSE;
        UINT opcode=input[offset],size=input[offset+1],n=*(const WORD *)(input+offset+2),bytes=4+size*n;
        if(bytes>length-offset)return FALSE;
        if(opcode==8) {
            if(size!=8)return FALSE;
            for(UINT i=0;i<n;++i) {
                DWORD type=*(const DWORD *)(input+offset+4+i*8),value=*(const DWORD *)(input+offset+8+i*8);
                if(type==27)blend=value;if(type==14)zwrite=value;
            }
        } else if(opcode==3) {
            if(size!=8)return FALSE;
            BYTE usage=!blend && zwrite?1:2;
            for(UINT i=0;i<n;++i)for(UINT corner=0;corner<3;++corner) {
                UINT index=*(const WORD *)(input+offset+4+i*8+corner*2);
                if(index>=count)return FALSE;
                scene_light_usage[index]|=usage;
            }
        } else if(opcode==1 || opcode==2) {
            /* Points/lines can share triangle vertices. Preserve their color. */
            if(size!=4)return FALSE;
            for(UINT i=0;i<n;++i) {
                UINT first=*(const WORD *)(input+offset+4+i*4),last;
                if(opcode==1) {
                    UINT amount=first;first=*(const WORD *)(input+offset+6+i*4);
                    if(first>count || amount>count-first)return FALSE;
                    for(last=first;last<first+amount;++last)scene_light_usage[last]|=2;
                } else {
                    last=*(const WORD *)(input+offset+6+i*4);if(first>=count || last>=count)return FALSE;
                    scene_light_usage[first]|=2;scene_light_usage[last]|=2;
                }
            }
        } else if(opcode==12 || opcode==13) {
            /* Branch-dependent state cannot be classified with a linear scan. */
            return FALSE;
        }
        offset+=bytes;
    }
    return TRUE;
}
static BOOL scene_any_dynamic_sat(void) {
    if(!scene_yaml_loaded)return FALSE;
    for(UINT i=0;i<SCENE_TRACK_SLOTS;++i)
        if(scene_profiles[i].rt_dynamic_sat)return TRUE;
    return FALSE;
}
static void rt_forget_level(void);
static BOOL scene_welded; /* this level's scenery is sealed (scene_weld.c) */
static void scene_weld_level(void);
static void board_faces_prepare(void),board_faces_forget(void); /* board_faces.c: each board drawn from a texture of its own */
static BOOL scene_leaving; /* quick_race.c: the race was left (its level is let go before its last frames are drawn) */
static void scene_level_load_frame(void) {
    /* Every load screen frame is loading; the last level is forgotten only when a load begins (none for two
     * seconds before). The game shows a load frame once more after the race's first: forgetting there threw
     * away the bake just made, and the level was lit twice while the race's sound already played. */
    static DWORD last;
    DWORD now=GetTickCount();
    BOOL begins=!last || now-last>2000u;
    last=now;
    scene_level_loading=TRUE;
    if(!begins)return;
    rt_forget_level();view_cull_forget();view_track.track=0;scene_welded=FALSE;board_faces_forget();scene_leaving=FALSE;
    scene_track_faces_ptr=0;scene_track_face_count=0;scene_track_applied_gen=0;
}
static void scene_light_prepare_now(void) {
    if(scene_leaving)return; /* (nothing of the level is to be read now) */
    scene_weld_level(); /* (before anything works out from where its corners are) */
    board_faces_prepare(); /* (before it is lit: the bake moves a bar's texture coordinate) */
    if(scene_yaml_path[0]) {
        DWORD now=GetTickCount();
        if(now-scene_yaml_last_check>=500) {
            scene_yaml_last_check=now;
            scene_light_load_yaml_file(scene_yaml_path,TRUE);
        }
    }
    UINT slot=scene_current_track_slot();
    if(slot!=scene_active_slot || scene_built_gen!=scene_yaml_gen)scene_light_rebuild_for(slot);
    if(scene_yaml_loaded && !scene_light_capture) {
        const SceneTrackProfile *p=scene_profiles+(slot<SCENE_TRACK_SLOTS?slot:0);
        if(p->rt_mode!=SCENE_RT_OFF)rt_prepare_track(slot);
        else {rt_prepare_track(slot);scene_light_apply_track(slot);rt_dyn_sat_active=p->rt_dynamic_sat!=0;}
    }
}
static void scene_light_prepare_frame(void) {
    if(scene_light_capture==SCENE_CAPTURE_LIT || !scene_light_racing())return;
    scene_light_prepare_now();
}
static BOOL scene_lighting_wanted(void) { /* on the game's thread: whether a buffer is to be graded */
    if(scene_light_capture==SCENE_CAPTURE_LIT || !scene_light_racing())return FALSE;
    scene_light_prepare_frame();
    return scene_grade_active || scene_light_capture;
}
static void scene_lighting_grade(const Finishing *f) {
    BYTE *buffer=f->buffer,*start=f->start,*end=f->end;
    UINT size=f->size,count=f->count;
    if(!buffer || start<buffer || end<start || end>=buffer+size || count>(UINT)(start-buffer)/32)return;
    BOOL known=buffer==vertex_kind_of && count>=vertex_kind_count;
    /* Nothing but what the bake or the metal lit, and layers of light: none of it is graded here. */
    BOOL plain=!known || scene_light_capture || count>vertex_kind_count || (vertex_kind_mask&(KIND_BIT(KIND_NONE)|KIND_BIT(KIND_OTHER)))!=0;
    if(!plain && !(vertex_kind_mask&KIND_BIT(KIND_SKY)))return;
    if(plain && !scene_light_classify(start,(UINT)(end-start),count))return;
    for(UINT i=0;i<count;++i) {
        if(known && !scene_light_capture && i<vertex_kind_count && vertex_kind[i] && vertex_kind[i]!=KIND_OTHER && vertex_kind[i]!=KIND_SKY)continue;
        BYTE *v=buffer+i*32;DWORD tag=*(DWORD *)(v+12);
        if(tag==SKY_VERTEX_TAG) {
            if(scene_sky_fp!=256 && !scene_light_capture) {
                DWORD colour=*(DWORD *)(v+16);
                UINT r=(colour>>16)&255,g=(colour>>8)&255,b=colour&255;
                UINT peak=r>g?r:g;if(b>peak)peak=b;
                if(peak) {
                    UINT lifted=(peak*scene_sky_fp+128)>>8;if(lifted>255)lifted=255;
                    r=(r*lifted+peak/2)/peak;g=(g*lifted+peak/2)/peak;b=(b*lifted+peak/2)/peak;
                    *(DWORD *)(v+16)=(colour&0xff000000u)|(r<<16)|(g<<8)|b;
                }
            }
            continue;
        }
        if(scene_light_usage[i]!=1 || tag==TRAIL_VERTEX_TAG || tag==SPRITE_VERTEX_TAG || tag==SHIP_METAL_TAG || tag==ICON_METAL_TAG || (tag>=TRACK_MIRROR_TAG && tag<=SCENE_LAMP_TAG))continue;
        /* RT-baked vertices already carry the full post-tone-curve RGB; skip double LUT unless F9 capture. */
        if(!scene_light_capture && rt_is_baked_tag(tag))continue;
        DWORD colour=*(DWORD *)(v+16);
        DWORD out_c=scene_light_capture==SCENE_CAPTURE_FULL?colour|0xffffffu:
            scene_light_capture==SCENE_CAPTURE_BARE?colour&0xff000000u:scene_light_color(colour);
        if(!scene_light_capture && rt_dyn_sat_active) {
            /* Purkinje dynamic saturation capped strictly at 1.00x (never oversaturates):
             * dark shade -> 0.82x, soft shade -> 0.91x, bright/sunlit -> exact 1.00x. */
            UINT r=(out_c>>16)&255,g=(out_c>>8)&255,b=out_c&255;
            UINT lum=(77u*r+150u*g+29u*b+128u)>>8;
            if(lum<152u) {
                /* Gently desaturate colored vertex lighting in shadows (0.82x..1.00x) */
                UINT sat_fp=lum<=42u?210u:(210u+((lum-42u)*46u+55u)/110u);
                int nr=(int)lum+(((int)r-(int)lum)*(int)sat_fp+128)/256;
                int ng=(int)lum+(((int)g-(int)lum)*(int)sat_fp+128)/256;
                int nb=(int)lum+(((int)b-(int)lum)*(int)sat_fp+128)/256;
                r=(UINT)(nr<0?0:(nr>255?255:nr));
                g=(UINT)(ng<0?0:(ng>255?255:ng));
                b=(UINT)(nb<0?0:(nb>255?255:nb));
                out_c=(out_c&0xff000000u)|(r<<16)|(g<<8)|b;
            }
            *(DWORD *)(v+12)=lum<92u?RT_BAKED_SHADE_TAG:(lum<148u?RT_BAKED_SUN_TAG:RT_BAKED_MID_TAG);
            if(known && i<vertex_kind_count)vertex_kind[i]=lum<92u?KIND_SHADE:(lum<148u?KIND_SUN:KIND_MID);
        }
        *(DWORD *)(v+16)=out_c;
    }
}
static void draw_scene_light_status(void) {
    if(!scene_light_notice || !scene_light_racing())return;
    if((LONG)(scene_light_notice_until-GetTickCount())<=0){scene_light_notice=FALSE;return;}
    char text[48]="SHADOWS ";WCHAR number[4];UINT at=8;
    scene_light_number(number,scene_shadow_lift);
    for(UINT i=0;number[i];++i)text[at++]=(char)number[i];
    text[at++]='%';const char *label="   HIGHLIGHTS ";while(*label)text[at++]=*label++;
    scene_light_number(number,scene_highlights);for(UINT i=0;number[i];++i)text[at++]=(char)number[i];
    text[at++]='%';text[at]=0;
    ++hud_depth;center_text(text,160,214,8,0);--hud_depth;
}
static void initialize_scene_lighting(const WCHAR *settings) {
    UINT n=0;while(settings[n] && n<MAX_PATH-1){scene_light_settings[n]=settings[n];++n;}
    scene_light_settings[n]=0;
    for(UINT i=0;i<SCENE_TRACK_SLOTS;++i)scene_profile_neutral(scene_profiles+i);
    scene_yaml_loaded=FALSE;scene_hotkey_override=FALSE;
    scene_yaml_mtime.dwLowDateTime=scene_yaml_mtime.dwHighDateTime=0;
    scene_yaml_last_check=GetTickCount();
    scene_track_faces_ptr=0;scene_track_face_count=0;scene_track_applied_slot=0;scene_track_applied_gen=0;
    WCHAR capture[4];
    scene_light_capture_offered=GetEnvironmentVariableW(L"WO4K_LIGHT_CAPTURE",capture,4) && capture[0]==L'1';
    UINT percent=GetPrivateProfileIntW(L"Render",L"ShadowLiftPercent",0,settings);
    UINT highlights=GetPrivateProfileIntW(L"Render",L"HighlightsPercent",100,settings);
    scene_highlights=highlights>300?100:highlights;
    scene_shadow_lift=percent>300?0:percent;
    scene_light_build_yaml_path(settings);
    if(!scene_light_load_yaml_file(scene_yaml_path,FALSE)) {
        scene_light_rebuild_for(0);
    }
    wo_render_event("render_shadow_lift_percent",scene_shadow_lift);
    wo_render_event("render_highlights_percent",scene_highlights);
}
