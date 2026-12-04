/* Independent GPU textures retain authored resolution and8-bit alpha. */
#include <d3d.h>
#include "hud_coverage.h"
typedef void (__cdecl *UiNativeLoadFn)(int,const char *,SHORT,SHORT);
typedef struct UiHdPage {IDirectDrawSurface *surface;IDirect3DTexture *texture;DWORD handle;UINT width;UiHdFrameArt frame_art;BYTE *hud_coverage;BOOL world;} UiHdPage;
enum {UI_HD_PAGE_COUNT=256};
enum {UI_HD_STATE_COUNT=13};
static UiHdPage ui_hd_pages[UI_HD_PAGE_COUNT];
static UiHdPage ui_hd_opaque_pages[UI_HD_PAGE_COUNT];
static UiHdPage ui_hd_shade_pages[UI_HD_PAGE_COUNT]; /* Purkinje desaturated shade (0.66x sat) */
static UiHdPage ui_hd_sun_pages[UI_HD_PAGE_COUNT];   /* Hunt vibrant direct sun (1.22x sat) */
static UiHdPage ui_hd_logo;
#define UI_HD_LOGO_TAG 0x574f4c47u
static UiNativeLoadFn old_ui_native_load;
/* Artwork folders, best first: authored (ui_hd_directory), upscaled, and
 * the installer's debanded pictures. */
static WCHAR ui_hd_directory[MAX_PATH],ui_upscaled_directory[MAX_PATH],ui_sd_directory[MAX_PATH];
#include "ui_hd_assets.c"
#include "palette_cycle.c"
#include "board_adverts.c"
static DWORD ui_hd_original_key=TRUE,ui_hd_original_test,ui_hd_original_ref,ui_hd_original_func=8,ui_hd_original_address=1;
/* The game's V1 device rejects Device2 QI (E_INVALIDARG, with and without
 * DDrawCompat), so these are its inherited defaults. The native game never
 * changes alpha-test enable/ref/function: FALSE/0/ALWAYS. Nor COLORKEYENABLE:
 * a V1 device starts with color keying on, which is how native foliage and
 * billboards lose their BLACK. FALSE here sent every keyed world triangle on
 * an HD page to the opaque copy, drawing BLACK squares around them. Track
 * explicit execute-buffer state changes too, and restore those after HD UI. */
static BOOL ui_hd_extra_states;
static const GUID ui_hd_texture_iid={0x2cdcd9e0,0x25a0,0x11cf,{0xa3,0x1a,0x00,0xaa,0x00,0xb9,0x33,0x56}};
static const GUID ui_hd_device2_iid={0x93281501,0x8cf8,0x11d0,{0x89,0xab,0x00,0xa0,0xc9,0x05,0x41,0x29}};
typedef struct UiHdDeferred {DWORD handle;UINT states[UI_HD_STATE_COUNT],count;} UiHdDeferred;
static int ui_hd_last_slot;
static int ui_hd_slot(DWORD handle) {
    if(!handle)return -1;
    int last=*(volatile int *)&ui_hd_last_slot; /* (others may be asking) */
    if(last>=0 && last<UI_HD_PAGE_COUNT && ui_hd_pages[last].handle==handle)return last;
    for(UINT i=0;i<UI_HD_PAGE_COUNT;++i)if(ui_hd_pages[i].handle==handle){ui_hd_last_slot=(int)i;return (int)i;}
    return -1;
}
static BOOL ui_hd_handle(DWORD handle) {
    return ui_hd_slot(handle)>=0;
}
static BOOL ui_hd_frame_white(const BYTE *pixels,UINT width,UINT x,UINT y){
    const BYTE *p=pixels+(y*width+x)*4;
    return p[0]>=240 && p[1]>=240 && p[2]>=240 && p[3]>=240;
}
static void ui_hd_measure_frame(const BYTE *pixels,UINT width,UINT page,UiHdFrameArt *art){
    *art=(UiHdFrameArt){0};
    if(!pixels || width<256 || (page!=0 && page!=2))return;
    UINT y=width*50/256;
    if(!page){
        UINT x=0;while(x<width/16 && ui_hd_frame_white(pixels,width,x,y))++x;
        if(!x || x==width/16)return;
        art->left_inner=(float)x*256/width;
        x=width/2;y=width*114/256;
        while(y<width*128/256 && ui_hd_frame_white(pixels,width,x,y))++y;
        if(y==width*128/256)return;art->start_top=(float)y*256/width;
        while(y<width*160/256 && !ui_hd_frame_white(pixels,width,x,y))++y;
        if(y==width*160/256)return;art->footer_top=(float)y*256/width;
        while(y<width*160/256 && ui_hd_frame_white(pixels,width,x,y))++y;
        if(y==width*160/256)return;art->footer_bottom=(float)y*256/width;
        while(y<width*186/256 && !ui_hd_frame_white(pixels,width,x,y))++y;
        if(y==width*186/256)return;art->footer_end=(float)y*256/width;
    }else{
        UINT x=width*48/256,end=width*64/256;
        while(x<end && !ui_hd_frame_white(pixels,width,x,y))++x;
        if(x==end)return;art->right_inner=(float)x*256/width;
        while(x<end && ui_hd_frame_white(pixels,width,x,y))++x;
        art->right_outer=(float)x*256/width;
        if(art->right_inner==art->right_outer)return;
    }
    art->valid=TRUE;
}
static BOOL ui_hd_frame_art(UiHdFrameArt *art){
    if(!ui_hd_pages[1].handle || !ui_hd_pages[2].handle || !ui_hd_pages[3].handle ||
       !ui_hd_pages[1].frame_art.valid || !ui_hd_pages[3].frame_art.valid)return FALSE;
    *art=ui_hd_pages[1].frame_art;
    art->right_inner=ui_hd_pages[3].frame_art.right_inner;
    art->right_outer=ui_hd_pages[3].frame_art.right_outer;return TRUE;
}
/* The game executes a frame's buffers during the NEXT present. When a race or
 * the attract demo ends, its last frame is still queued while the menu pages
 * load over the track's slots, and that queued frame names the replaced HD
 * pages' texture handles. Released at once, a handle that no new texture had
 * reused reached D3D dead: system DirectDraw faulted in D3dDrawPrimitives2
 * (Sagarmatha frees four, the menu frame art reuses three). Keep replaced
 * pages until a present has completed, then release them. */
enum {UI_HD_RETIRED_COUNT=1024};
static IUnknown *ui_hd_retired[UI_HD_RETIRED_COUNT];
static UINT ui_hd_retired_count;
static BOOL ui_hd_deferred_release; /* a present hook calls ui_hd_presented */
static void ui_hd_retire(IUnknown *object) {
    if(!object)return;
    if(ui_hd_deferred_release && ui_hd_retired_count<UI_HD_RETIRED_COUNT){ui_hd_retired[ui_hd_retired_count++]=object;return;}
    object->lpVtbl->Release(object);
}
static void ui_hd_presented(void) {
    for(UINT i=0;i<ui_hd_retired_count;++i)ui_hd_retired[i]->lpVtbl->Release(ui_hd_retired[i]);
    ui_hd_retired_count=0;
    palette_cycle_present();
    board_advert_present();
}
static void ui_hd_release(UiHdPage *page) {
    level_guard_take();
    warm_gone(page->handle);
    ui_hd_retire((IUnknown *)page->texture);
    ui_hd_retire((IUnknown *)page->surface);
    page->texture=0;page->surface=0;page->handle=0;page->width=0;
    page->frame_art.valid=FALSE;
    page->world=FALSE;
    if(page->hud_coverage)VirtualFree(page->hud_coverage,0,MEM_RELEASE);page->hud_coverage=0;
    level_guard_give();
}
static void ui_hd_capture_states(IDirect3DDevice *device) {
    IDirect3DDevice2 *device2=0;ui_hd_extra_states=FALSE;
    if(device->lpVtbl->QueryInterface(device,&ui_hd_device2_iid,(void **)&device2)>=0 && device2) {
        HRESULT a=device2->lpVtbl->GetRenderState(device2,D3DRENDERSTATE_COLORKEYENABLE,&ui_hd_original_key);
        HRESULT b=device2->lpVtbl->GetRenderState(device2,D3DRENDERSTATE_ALPHATESTENABLE,&ui_hd_original_test);
        HRESULT c=device2->lpVtbl->GetRenderState(device2,D3DRENDERSTATE_ALPHAREF,&ui_hd_original_ref);
        HRESULT d=device2->lpVtbl->GetRenderState(device2,D3DRENDERSTATE_ALPHAFUNC,&ui_hd_original_func);
        device2->lpVtbl->GetRenderState(device2,D3DRENDERSTATE_TEXTUREADDRESS,&ui_hd_original_address);
        ui_hd_extra_states=a>=0 && b>=0 && c>=0 && d>=0;device2->lpVtbl->Release(device2);
    }
}
static BOOL ui_hd_upload(const BYTE *pixels,UINT width,UINT height,UiHdPage *page) {
    BOOL ok=width>=128 && width<=8192 && !(width&(width-1)) && height>=128 && height<=8192 && !(height&(height-1));
    IDirectDraw *dd=*(IDirectDraw **)(game+0xc8b50);
    IDirect3DDevice *device=*(IDirect3DDevice **)(game+0xc8d10);
    HRESULT hr=E_FAIL;
    BOOL whole=!dx_on; /* (the new renderer keeps its calls apart itself: the setup's copying need not hold up the load screen) */
    if(whole)level_guard_take();
    if(ok && dd && device) {
        DDSURFACEDESC desc={0};desc.dwSize=sizeof(desc);
        desc.dwFlags=DDSD_CAPS|DDSD_WIDTH|DDSD_HEIGHT|DDSD_PIXELFORMAT;
        desc.dwWidth=width;desc.dwHeight=height;desc.ddsCaps.dwCaps=DDSCAPS_TEXTURE|DDSCAPS_VIDEOMEMORY;
        DDPIXELFORMAT *format=&desc.ddpfPixelFormat;format->dwSize=sizeof(*format);
        format->dwFlags=DDPF_RGB|DDPF_ALPHAPIXELS;format->dwRGBBitCount=32;
        format->dwRBitMask=0xff0000;format->dwGBitMask=0xff00;format->dwBBitMask=0xff;format->dwRGBAlphaBitMask=0xff000000;
        hr=dd->lpVtbl->CreateSurface(dd,&desc,&page->surface,0);
        if(hr>=0 && page->surface) {
            DDSURFACEDESC lock={0};lock.dwSize=sizeof(lock);
            hr=page->surface->lpVtbl->Lock(page->surface,0,&lock,DDLOCK_WAIT|DDLOCK_WRITEONLY,0);
            if(hr>=0) {
                ok=lock.lpSurface && lock.lPitch>=(LONG)width*4;
                if(ok)for(UINT y=0;y<height;++y)copy((BYTE *)lock.lpSurface+y*lock.lPitch,pixels+y*width*4,width*4);
                HRESULT unlock=page->surface->lpVtbl->Unlock(page->surface,0);
                if(!ok || unlock<0)hr=E_FAIL;
            }
            if(hr>=0)hr=page->surface->lpVtbl->QueryInterface(page->surface,&ui_hd_texture_iid,(void **)&page->texture);
            if(hr>=0 && page->texture)hr=page->texture->lpVtbl->GetHandle(page->texture,device,&page->handle);
            if(hr>=0 && page->handle){page->width=width;level_guard_take();warm_made(page->handle);level_guard_give();}
            else hr=E_FAIL;
        }
    }
    if(hr<0) {wo_render_event("ui_hd_load_error",(DWORD)hr);ui_hd_release(page);if(whole)level_guard_give();return FALSE;}
    if(whole)level_guard_give();
    return TRUE;
}
/* The supported EXE places the second half at x304, abutting the first half's
 * right edge. Keep all254+210 source pixels and filter across the join in one
 * continuous texture; the reference decomp's x302 is a different layout. */
static BYTE *ui_hd_join_logo(const BYTE *atlas,UINT size,UINT *width,UINT *height) {
    if(!atlas || size<256 || size>4096 || (size&(size-1)))return 0;
    *width=size*2;*height=size/2;
    BYTE *joined=VirtualAlloc(0,*width**height*4,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if(!joined)return 0;
    UINT scale=size/256;
    for(UINT y=0;y<64*scale;++y){
        copy(joined+y**width*4,atlas+y*size*4,254*scale*4);
        copy(joined+(y**width+254*scale)*4,atlas+((y+64*scale)*size)*4,210*scale*4);
    }
    return joined;
}
/* Colours by how much light there is, as the eye has them: full in the light, paler in half
 * shade and paler still in shade. With the curve (rt_sat) what is coloured gains in the light, and
 * loses less in the shade; with rt_sat_hold the strongest are held back, the more so the darker. */
static float ui_sat_curve,ui_sat_hold; /* the track's: 0, the same for all colours; to 1 */
enum {UI_SAT_LIGHT=0,UI_SAT_SHADE=1,UI_SAT_HALF=2};
typedef struct UiHdShade {const BYTE *src;BYTE *dst;UINT width;float k[3];} UiHdShade;
static void ui_sat_gain(UINT level,float *k) {
    static const float flat[3]={1.0f,0.82f,0.91f},more[3][3]={{0.15f,0.06f,-0.12f},{0.08f,0.02f,-0.06f},{0.11f,0.04f,-0.09f}},hold[3]={0.14f,0.20f,0.17f};
    for(UINT i=0;i<3;++i)k[i]=(i?0.0f:flat[level])+more[level][i]*ui_sat_curve-(i==2?hold[level]*ui_sat_hold:0.0f);
}
static void ui_hd_shade_row(UINT row,void *arg) {
    const UiHdShade *w=(const UiHdShade *)arg;
    const __m128i low=_mm_set1_epi32(255),alpha=_mm_set1_epi32((int)0xff000000u);
    const __m128 top=_mm_set1_ps(255.0f),half=_mm_set1_ps(0.5f),k0=_mm_set1_ps(w->k[0]),k1=_mm_set1_ps(w->k[1]),k2=_mm_set1_ps(w->k[2]);
    const BYTE *src=w->src+row*w->width*4;BYTE *dst=w->dst+row*w->width*4;
    for(UINT x=0;x<w->width;x+=4) { /* D3D 32-bit BGRA */
        __m128i c=_mm_loadu_si128((const __m128i *)(src+x*4)),out=_mm_and_si128(c,alpha);
        __m128 r=_mm_cvtepi32_ps(_mm_and_si128(_mm_srli_epi32(c,16),low)),g=_mm_cvtepi32_ps(_mm_and_si128(_mm_srli_epi32(c,8),low)),b=_mm_cvtepi32_ps(_mm_and_si128(c,low));
        __m128 y=_mm_add_ps(_mm_add_ps(_mm_mul_ps(_mm_set1_ps(0.299f),r),_mm_mul_ps(_mm_set1_ps(0.587f),g)),_mm_mul_ps(_mm_set1_ps(0.114f),b));
        __m128 most=_mm_max_ps(_mm_max_ps(r,g),b),least=_mm_min_ps(_mm_min_ps(r,g),b),own=_mm_mul_ps(_mm_sub_ps(most,least),_mm_rcp_ps(_mm_max_ps(most,_mm_set1_ps(1.0f))));
        __m128 sat=_mm_add_ps(k0,_mm_mul_ps(own,_mm_add_ps(k1,_mm_mul_ps(own,k2))));
        r=_mm_add_ps(y,_mm_mul_ps(sat,_mm_sub_ps(r,y)));g=_mm_add_ps(y,_mm_mul_ps(sat,_mm_sub_ps(g,y)));b=_mm_add_ps(y,_mm_mul_ps(sat,_mm_sub_ps(b,y)));
        r=_mm_add_ps(_mm_max_ps(_mm_min_ps(r,top),_mm_setzero_ps()),half);g=_mm_add_ps(_mm_max_ps(_mm_min_ps(g,top),_mm_setzero_ps()),half);b=_mm_add_ps(_mm_max_ps(_mm_min_ps(b,top),_mm_setzero_ps()),half);
        out=_mm_or_si128(out,_mm_or_si128(_mm_slli_epi32(_mm_cvttps_epi32(r),16),_mm_or_si128(_mm_slli_epi32(_mm_cvttps_epi32(g),8),_mm_cvttps_epi32(b))));
        _mm_storeu_si128((__m128i *)(dst+x*4),out);
    }
}
static void ui_hd_saturate(const BYTE *src,BYTE *dst,UINT width,UINT rows,UINT level) { /* width a multiple of 4 */
    UiHdShade w={src,dst,width,{0,0,0}};
    ui_sat_gain(level,w.k);
    work_run(ui_hd_shade_row,&w,rows,64);
}
static void ship_page_loaded(UINT slot,const char *filename,UINT page,UINT pages);
static void ship_page_fallback(UINT slot);
static UINT track_page_slot(const char *filename);
static BOOL ship_paint_sheet(const char *filename,UINT page);
static BOOL ship_icon_sheet(const char *filename);
#define SHIP_NO_PAINT 0xffu /* a sheet without ships on it */
static void ship_metal_build(UINT slot,UINT page,const BYTE *pixels,UINT width);
static void track_metal_page(const char *filename,UINT page,BYTE *pixels,UINT width);
static void mat_gloss_build(UINT slot,const char *name,UINT page,const BYTE *pixels,UINT width);
static void mat_lamp_build(UINT slot,const char *name,UINT page,const BYTE *pixels,UINT width);
static void track_relief_build(UINT slot,const char *name,UINT page,const BYTE *pixels,UINT width);
static void track_detail_page(const char *name,UINT page,BYTE *pixels,UINT width);
static BOOL prop_page(const char *name,UINT page);
static void prop_page_build(UINT slot,const BYTE *pixels,UINT width);
/* Pages are read and put together some at a time; what follows needs them in order. */
#define UI_HD_AHEAD 6u
typedef struct UiHdReady {const char *filename;UINT first,pages,width[UI_HD_AHEAD];BYTE *pixels[UI_HD_AHEAD];} UiHdReady;
static void ui_hd_ready_page(UINT i,void *arg) {
    UiHdReady *r=(UiHdReady *)arg;
    r->pixels[i]=hd_asset_pixels(r->filename,r->first+i,r->pages,r->width+i);
}
static void ui_hd_ready(UiHdReady *r,const char *filename,UINT first,UINT pages) {
    r->filename=filename;r->first=first;r->pages=pages;
    for(UINT i=0;i<UI_HD_AHEAD;++i){r->pixels[i]=0;r->width[i]=0;}
    work_run(ui_hd_ready_page,r,pages-first<UI_HD_AHEAD?pages-first:UI_HD_AHEAD,1);
}
static BOOL ui_hd_load(UINT slot,const char *filename,UINT index,UINT pages,BOOL cycled,BOOL advert,BYTE *pixels,UINT width,
                       UiHdPage *page,UiHdPage *opaque,UiHdPage *shade,UiHdPage *sun) {
    BOOL logo=index==0 && startup_name(filename,"xllogo.tga");
    if(logo)ui_hd_release(&ui_hd_logo);
    if(cycled)pixels=palette_cycle_page(filename,index,pages,pixels,&width);
    if(advert)pixels=board_advert_page(filename,index,pages,pixels,&width);
    if(!pixels)return FALSE;
    track_detail_page(filename,index,pixels,width); /* (first: what is worked out from the page has it too) */
    track_metal_page(filename,index,pixels,width);
    mat_gloss_build(slot,filename,index,pixels,width);
    mat_lamp_build(slot,filename,index,pixels,width);
    track_relief_build(slot,filename,index,pixels,width);
    if(startup_name(filename,"testmenu.tga"))ui_hd_measure_frame(pixels,width,index,&page->frame_art);
    UINT of=track_page_slot(filename);
    if(of){ui_sat_curve=scene_profiles[of].rt_sat;ui_sat_hold=scene_profiles[of].rt_sat_hold;}
    BYTE *lively=of && (ui_sat_curve>0 || ui_sat_hold>0) && !ship_paint_sheet(filename,index)?VirtualAlloc(0,width*width*4,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE):0;
    if(lively)ui_hd_saturate(pixels,lively,width,width,UI_SAT_LIGHT);
    BOOL ok=ui_hd_upload(lively?lively:pixels,width,width,page);
    if(ok && ship_paint_sheet(filename,index))ship_metal_build(slot,index,pixels,width);
    else if(ok && ship_icon_sheet(filename))ship_metal_build(slot,SHIP_NO_PAINT,pixels,width);
    else if(ok && prop_page(filename,index))prop_page_build(slot,pixels,width);
    if(ok && hd_world_name(filename)){
        page->world=TRUE;
        /* Upload Purkinje shade (0.82x) and soft-shade (0.91x) sibling pages (capped at 1.00x native max). */
        if(width<=2048 && scene_any_dynamic_sat()) {
            BYTE *variant=VirtualAlloc(0,width*width*4,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
            if(variant) {
                ui_hd_saturate(pixels,variant,width,width,UI_SAT_SHADE);
                if(ui_hd_upload(variant,width,width,shade))shade->world=TRUE;
                ui_hd_saturate(pixels,variant,width,width,UI_SAT_HALF);
                if(ui_hd_upload(variant,width,width,sun))sun->world=TRUE;
                VirtualFree(variant,0,MEM_RELEASE);
            }
        }
        BYTE *whole=lively?lively:pixels;
        for(UINT i=0;i<width*width;++i)whole[i*4+3]=255;
        ok=ui_hd_upload(whole,width,width,opaque);opaque->world=TRUE;
        if(!ok){ui_hd_release(page);ui_hd_release(opaque);ui_hd_release(shade);ui_hd_release(sun);}
    }
    if(ok && startup_name(filename,"hud2.tga"))page->hud_coverage=hud_coverage_create(pixels,width);
    if(ok && logo){
        UINT w=0,h=0;BYTE *joined=ui_hd_join_logo(pixels,width,&w,&h);
        if(joined){
            ui_hd_upload(joined,w,h,&ui_hd_logo);VirtualFree(joined,0,MEM_RELEASE);
            wo_render_event("ui_hd_joined_logo",ui_hd_logo.handle!=0);
        }
    }
    if(lively)VirtualFree(lively,0,MEM_RELEASE);
    VirtualFree(pixels,0,MEM_RELEASE);return ok;
}
static void ui_hd_commit_page(UINT slot,const UiHdPage *fresh) {
    if(slot>=UI_HD_PAGE_COUNT)return;
    ui_hd_release(ui_hd_pages+slot);ui_hd_pages[slot]=*fresh;
    if(fresh->handle)((DWORD *)(game+0xc7910))[slot]=fresh->handle;
}
static void __cdecl ui_native_load(int unused,const char *filename,SHORT first,SHORT count) {
    old_ui_native_load(unused,filename,first,count);
    if(first<0 || count<1 || (UINT)first+(UINT)count>UI_HD_PAGE_COUNT)return;
    UiHdReady ready;
    UINT loaded=0;int cycled=palette_cycle_claim(filename,(UINT)first,(UINT)count);
    int advert=board_advert_claim(filename,(UINT)first,(UINT)count);
    for(UINT i=0;i<(UINT)count;++i){
        UiHdPage fresh={0},opaque={0},shade={0},sun={0};
        if(i%UI_HD_AHEAD==0)ui_hd_ready(&ready,filename,i,(UINT)count);
        ship_page_loaded((UINT)first+i,filename,i,(UINT)count);
        if(ui_hd_load((UINT)first+i,filename,i,(UINT)count,(int)i==cycled,(int)i==advert,ready.pixels[i%UI_HD_AHEAD],ready.width[i%UI_HD_AHEAD],&fresh,&opaque,&shade,&sun)){
            ++loaded;wo_render_event("ui_hd_loaded_slot",(UINT)first+i);wo_render_event("ui_hd_loaded_width",fresh.width);
        }
        ship_page_fallback((UINT)first+i);
        ui_hd_commit_page((UINT)first+i,&fresh);
        ui_hd_release(ui_hd_opaque_pages+(UINT)first+i);ui_hd_opaque_pages[(UINT)first+i]=opaque;
        ui_hd_release(ui_hd_shade_pages+(UINT)first+i);ui_hd_shade_pages[(UINT)first+i]=shade;
        ui_hd_release(ui_hd_sun_pages+(UINT)first+i);ui_hd_sun_pages[(UINT)first+i]=sun;
        if((int)i==cycled)palette_cycle_make((UINT)first+i);
        if((int)i==advert)board_advert_make((UINT)first+i);
        load_screen_breath(); /* (refresh_patch.c: the load screen moves on between pages) */
    }
    IDirect3DDevice *device=*(IDirect3DDevice **)(game+0xc8d10);
    if(loaded && device)ui_hd_capture_states(device);
    ship_sky_load();
    UINT total=0;for(UINT i=0;i<UI_HD_PAGE_COUNT;++i)if(ui_hd_pages[i].handle)++total;
    if(loaded)wo_render_event("ui_hd_active_pages",total);
}
static UINT ui_hd_world_sat_tier(const BYTE *triangle,const TLVertex *vertices,UINT count) {
    if(!rt_dyn_sat_active || !vertices)return 0;
    /* Average 3 corners: SHADE(0.66x)=0, SOFT-SHADE(0.84x)=1, FULL(1.00x)=2.
     * Boundary triangles between shade and sunlight smoothly land on 0.84x. */
    UINT sum=0;
    if((const void *)vertices==vertex_kind_of && count<=vertex_kind_count) {
        static const BYTE tone[35]={2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,0,1,2,0,1,2,2};
        const WORD *t=(const WORD *)triangle;
        if(t[0]>=count || t[1]>=count || t[2]>=count)return 0;
        sum=tone[vertex_kind[t[0]]]+tone[vertex_kind[t[1]]]+tone[vertex_kind[t[2]]];
        return sum<=1u?1u:(sum<=4u?2u:0u);
    }
    for(UINT k=0;k<3;++k) {
        UINT idx=((const WORD *)triangle)[k];
        if(idx>=count)return 0;
        DWORD tag=*(const DWORD *)((const BYTE *)(vertices+idx)+12);
        sum+=(tag==RT_BAKED_SHADE_TAG || tag==RT_OVER_SHADE_TAG)?0u:((tag==RT_BAKED_SUN_TAG || tag==RT_OVER_SUN_TAG)?1u:2u);
    }
    return sum<=1u?1u:(sum<=4u?2u:0u);
}
static BOOL ui_hd_logo_triangle(const BYTE *triangle,const TLVertex *vertices,UINT count) {
    if(!ui_hd_logo.handle || !vertices)return FALSE;
    for(UINT i=0;i<3;++i){
        UINT index=((const WORD *)triangle)[i];
        if(index>=count || vertices[index].specular!=UI_HD_LOGO_TAG)return FALSE;
    }
    return TRUE;
}
static BOOL ui_hd_texture(BYTE *out,UINT *written,UINT capacity,DWORD handle) {
    if(12>capacity-*written)return FALSE;
    BYTE *p=out+*written;p[0]=8;p[1]=8;*(WORD *)(p+2)=1;
    *(DWORD *)(p+4)=1;*(DWORD *)(p+8)=handle;*written+=12;return TRUE;
}
static BOOL ui_hd_frame_page(UINT slot){return slot>=1 && slot<=3 && ui_hd_pages[slot].handle!=0;}
static const UINT ui_hd_states[UI_HD_STATE_COUNT]={27,19,20,21,14,7,41,15,17,18,24,25,3};
static BOOL ui_hd_emit(BYTE *out,UINT *written,UINT capacity,UINT *effective,const UINT *wanted) {
    UINT changes=0;for(UINT i=0;i<UI_HD_STATE_COUNT;++i)if(effective[i]!=wanted[i])++changes;
    if(!changes)return TRUE;
    UINT bytes=4+changes*8;if(bytes>capacity-*written)return FALSE;
    BYTE *p=out+*written;p[0]=8;p[1]=8;*(WORD *)(p+2)=(WORD)changes;p+=4;
    for(UINT i=0;i<UI_HD_STATE_COUNT;++i)if(effective[i]!=wanted[i]) {
        *(UINT *)p=ui_hd_states[i];*(UINT *)(p+4)=wanted[i];p+=8;effective[i]=wanted[i];
    }
    *written+=bytes;return TRUE;
}
/* DrawMenuBox41b200 samples font page22 at(109,53)/(109,59).
 * Those opaque1x1 patches are panels, not transparent lettering. Native
 * callers can enqueue text BEFORE the box and rely on depth writes to retain
 * it. Draw these panels first, back to front, retaining their native depth
 * writes; then blend lettering over them, discarding alpha0 before depth. */
static BOOL ui_hd_panel(const BYTE *triangle,const TLVertex *vertices,UINT count,float *depth) {
    if(!vertices)return FALSE;
    UINT first=((const WORD *)triangle)[0];if(first>=count)return FALSE;
    float v=vertices[first].v,top;
    if(v>=53.0f/256 && v<=54.0f/256)top=53.0f/256;
    else if(v>=59.0f/256 && v<=60.0f/256)top=59.0f/256;
    else return FALSE;
    float z=0;
    for(UINT i=0;i<3;++i) {
        UINT index=((const WORD *)triangle)[i];if(index>=count)return FALSE;
        const TLVertex *p=vertices+index;
        if(!(p->u>=109.0f/256 && p->u<=110.0f/256 && p->v>=top && p->v<=top+1.0f/256))return FALSE;
        z+=p->z;
    }
    *depth=z/3;return TRUE;
}
static BOOL ui_hd_defer(DWORD handle,const UINT *states,const BYTE *triangles,UINT count,
                        const TLVertex *vertices,UINT vertex_count,BOOL omit_panels,UINT *length) {
    UINT room=scratch_hd_room();
    if(sizeof(UiHdDeferred)>room-*length)return FALSE;
    UiHdDeferred *record=(UiHdDeferred *)(ui_hd_deferred+*length);
    record->handle=handle;record->count=0;
    for(UINT i=0;i<UI_HD_STATE_COUNT;++i)record->states[i]=states[i];
    UINT bytes=sizeof(*record);
    for(UINT i=0;i<count;++i) {
        const BYTE *triangle=triangles+i*8;float z;
        if(omit_panels && ui_hd_panel(triangle,vertices,vertex_count,&z))continue;
        if(bytes+8>room-*length)return FALSE;
        copy((BYTE *)record+bytes,triangle,8);bytes+=8;++record->count;
    }
    if(record->count)*length+=bytes;
    return TRUE;
}
static BOOL ui_hd_flush(BYTE *out,UINT *written,UINT capacity,UINT *effective,const UINT *original,DWORD handle,UINT length) {
    DWORD current=handle;
    for(UINT offset=0;offset<length;) {
        const UiHdDeferred *record=(const UiHdDeferred *)(ui_hd_deferred+offset);
        if(!ui_hd_emit(out,written,capacity,effective,record->states))return FALSE;
        if(current!=record->handle) {
            if(12>capacity-*written)return FALSE;
            BYTE *p=out+*written;p[0]=8;p[1]=8;*(WORD *)(p+2)=1;
            *(DWORD *)(p+4)=1;*(DWORD *)(p+8)=record->handle;*written+=12;current=record->handle;
        }
        UINT bytes=4+record->count*8;if(bytes>capacity-*written)return FALSE;
        BYTE *p=out+*written;p[0]=3;p[1]=8;*(WORD *)(p+2)=(WORD)record->count;
        copy(p+4,(const BYTE *)(record+1),bytes-4);*written+=bytes;
        offset+=sizeof(*record)+bytes-4;
    }
    if(!ui_hd_emit(out,written,capacity,effective,original))return FALSE;
    if(current!=handle) {
        if(12>capacity-*written)return FALSE;
        BYTE *p=out+*written;p[0]=8;p[1]=8;*(WORD *)(p+2)=1;
        *(DWORD *)(p+4)=1;*(DWORD *)(p+8)=handle;*written+=12;
    }
    return TRUE;
}
static __attribute__((noinline)) UINT ui_hd_rewrite(const BYTE *input,UINT length,BYTE *out,UINT capacity,const TLVertex *vertices,UINT vertex_count) {
    UINT original[UI_HD_STATE_COUNT]={0,2,2,2,1,1,0,0,1,1,0,8,1},effective[UI_HD_STATE_COUNT];
    original[6]=ui_hd_original_key;original[7]=ui_hd_original_test;
    original[10]=ui_hd_original_ref;original[11]=ui_hd_original_func;
    original[12]=ui_hd_original_address;
    for(UINT i=0;i<UI_HD_STATE_COUNT;++i)effective[i]=original[i];
    UINT offset=0,written=0,deferred=0;DWORD handle=0;BOOL touched=FALSE;
    while(offset<length) {
        if(length-offset<4)return 0;
        UINT opcode=input[offset],size=input[offset+1],count=*(const WORD *)(input+offset+2),bytes=4+size*count;
        if(bytes>length-offset)return 0;
        /* Restore every injected state before the next original instruction;
         * original packets can update a subset of states. */
        if(!ui_hd_emit(out,&written,capacity,effective,original))return 0;
        if(opcode==11) {
            if(size || count || bytes!=length-offset)return 0;
            if(!ui_hd_flush(out,&written,capacity,effective,original,handle,deferred))return 0;
            deferred=0;
        }
        if(opcode==8) {
            if(size!=8)return 0;
            for(UINT j=0;j<count;++j) {
                UINT state=*(const UINT *)(input+offset+4+j*8),value=*(const UINT *)(input+offset+8+j*8);
                if(state==1)handle=value;
                for(UINT i=0;i<UI_HD_STATE_COUNT;++i)if(state==ui_hd_states[i])original[i]=effective[i]=value;
            }
        }
        if(opcode==3 && ui_hd_handle(handle)) {
            if(size!=8)return 0;
            UINT wanted[UI_HD_STATE_COUNT];for(UINT i=0;i<UI_HD_STATE_COUNT;++i)wanted[i]=original[i];
            int slot=ui_hd_slot(handle);
            if(slot>=0 && ui_hd_pages[slot].world){
                /* World textures keep native blend/depth/modulation. A second
                 * upload makes keyed BLACK opaque again when keying is off. */
                DWORD texture=original[6]?handle:ui_hd_opaque_pages[slot].handle;
                if(!texture)return 0;
                /* Legacy MODULATE selects texture alpha when one exists.
                 * MODULATEALPHA preserves the diffuse opacity that RGB pages
                 * supplied before this RGBA replacement was introduced, which
                 * only blended draws show. Opaque draws stay on MODULATE, so
                 * the key's alpha test sees the texture alone: the game never
                 * looks at their vertex alpha, and where that is low (track
                 * faces carry whatever their data holds) testing texture
                 * times vertex alpha cut the panel out of the track. */
                /* Light over light takes no alpha from either (the road over
                 * its shine, a gleam): it goes as an opaque one does. */
                BOOL blended=original[0] && !(original[1]==2 && original[2]==4);
                if(wanted[3]==2 && blended)wanted[3]=4;
                static UINT sampled; /* a diagnostic: one draw in sixteen says as much */
                if(!blended && vertices && !(++sampled&15))for(UINT j=0;j<count;++j)for(UINT k=0;k<3;++k){
                    UINT index=((const WORD *)(input+offset+4+j*8))[k];
                    if(index<vertex_count && vertices[index].color>>24<127){++hd_low_alpha_triangles;break;}
                }
                wanted[6]=0;
                if(original[6]){wanted[7]=1;wanted[10]=127;wanted[11]=5;}
                if(!ui_hd_emit(out,&written,capacity,effective,wanted))return 0;
                BOOL dyn_sat=rt_dyn_sat_active && original[6] && vertices &&
                    ui_hd_shade_pages[slot].handle && ui_hd_sun_pages[slot].handle;
                if(dyn_sat && !blended && count<=8192) {
                    /* Group opaque world triangles into at most 3 contiguous tier batches
                     * (mid / shade / sun) so texture binds drop from hundreds to <=2 per bucket. */
                    UINT tc[3]={0,0,0};
                    const BYTE *src_tris=input+offset+4;
                    for(UINT j=0;j<count;++j) {
                        UINT tier=ui_hd_world_sat_tier(src_tris+j*8,vertices,vertex_count);
                        ui_hd_tri_tiers[j]=(BYTE)tier;
                        ++tc[tier];
                    }
                    DWORD th[3]={handle,ui_hd_shade_pages[slot].handle,ui_hd_sun_pages[slot].handle};
                    for(UINT t=0;t<3;++t)if(tc[t])turn_drawn(slot,t?t+1:0,ui_present_serial);
                    if(tc[0]==count) {
                        if(bytes>capacity-written)return 0;
                        copy(out+written,input+offset,bytes);written+=bytes;
                    } else if(tc[1]==count || tc[2]==count) {
                        DWORD tex_h=tc[1]==count?th[1]:th[2];
                        if(!ui_hd_texture(out,&written,capacity,tex_h))return 0;
                        if(bytes>capacity-written)return 0;
                        copy(out+written,input+offset,bytes);written+=bytes;
                        if(!ui_hd_texture(out,&written,capacity,handle))return 0;
                    } else {
                        DWORD current=handle;
                        BYTE *tier_dst[3]={0,0,0};
                        for(UINT t=0;t<3;++t) {
                            if(!tc[t])continue;
                            if(current!=th[t] && !ui_hd_texture(out,&written,capacity,th[t]))return 0;
                            current=th[t];
                            UINT run=4+tc[t]*8;if(run>capacity-written)return 0;
                            BYTE *p=out+written;p[0]=3;p[1]=8;*(WORD *)(p+2)=(WORD)tc[t];
                            tier_dst[t]=p+4;written+=run;
                        }
                        for(UINT j=0;j<count;++j) {
                            UINT t=ui_hd_tri_tiers[j];
                            const DWORD *sp=(const DWORD *)(src_tris+j*8);
                            DWORD *dp=(DWORD *)tier_dst[t];
                            dp[0]=sp[0];dp[1]=sp[1];
                            tier_dst[t]+=8;
                        }
                        if(current!=handle && !ui_hd_texture(out,&written,capacity,handle))return 0;
                    }
                } else if(dyn_sat) {
                    for(UINT t=0;t<4;++t)turn_drawn(slot,t,ui_present_serial);
                    DWORD current=handle;
                    for(UINT first=0;first<count;) {
                        UINT tier=ui_hd_world_sat_tier(input+offset+4+first*8,vertices,vertex_count);
                        UINT last=first+1;
                        while(last<count && ui_hd_world_sat_tier(input+offset+4+last*8,vertices,vertex_count)==tier)++last;
                        DWORD tex_h=tier==1?ui_hd_shade_pages[slot].handle:(tier==2?ui_hd_sun_pages[slot].handle:handle);
                        if(current!=tex_h && !ui_hd_texture(out,&written,capacity,tex_h))return 0;
                        current=tex_h;
                        UINT run=4+(last-first)*8;if(run>capacity-written)return 0;
                        BYTE *p=out+written;p[0]=3;p[1]=8;*(WORD *)(p+2)=(WORD)(last-first);
                        copy(p+4,input+offset+4+first*8,run-4);written+=run;first=last;
                    }
                    if(current!=handle && !ui_hd_texture(out,&written,capacity,handle))return 0;
                } else {
                    turn_drawn(slot,texture==handle?0:1,ui_present_serial);
                    if(texture!=handle && !ui_hd_texture(out,&written,capacity,texture))return 0;
                    if(bytes>capacity-written)return 0;copy(out+written,input+offset,bytes);written+=bytes;
                    if(texture!=handle && !ui_hd_texture(out,&written,capacity,handle))return 0;
                }
                offset+=bytes;touched=TRUE;continue;
            }
            wanted[0]=1;wanted[1]=2;wanted[2]=6;wanted[3]=4;wanted[4]=original[4];
            if(ui_hd_extra_states)wanted[6]=0;
            wanted[7]=1;wanted[10]=0;wanted[11]=5; /* discard alpha0 before depth writes */
            wanted[8]=wanted[9]=2;
            if(title_input_active()){wanted[4]=0;wanted[5]=0;} /* title lettering overlays the artwork, no scene depth */
            if(slot>=1 && slot<=3)wanted[12]=D3DTADDRESS_CLAMP;
            if(slot<22 || slot>24){
                if(!ui_hd_emit(out,&written,capacity,effective,wanted))return 0;
                DWORD current=handle;
                for(UINT first=0;first<count;){
                    BOOL logo=slot==25 && ui_hd_logo_triangle(input+offset+4+first*8,vertices,vertex_count);
                    UINT last=first+1;
                    while(last<count && (slot==25 && ui_hd_logo_triangle(input+offset+4+last*8,vertices,vertex_count))==logo)++last;
                    DWORD texture=logo?ui_hd_logo.handle:handle;
                    if(current!=texture && !ui_hd_texture(out,&written,capacity,texture))return 0;
                    current=texture;UINT run=4+(last-first)*8;if(run>capacity-written)return 0;
                    BYTE *p=out+written;p[0]=3;p[1]=8;*(WORD *)(p+2)=(WORD)(last-first);
                    copy(p+4,input+offset+4+first*8,run-4);written+=run;first=last;
                }
                if(current!=handle && !ui_hd_texture(out,&written,capacity,handle))return 0;
                offset+=bytes;touched=TRUE;continue;
            }
            UINT panels=0;
            if(handle==ui_hd_pages[22].handle && vertices) {
                for(UINT j=0;j<count;++j) {float z;if(ui_hd_panel(input+offset+4+j*8,vertices,vertex_count,&z))++panels;}
            }
            if(panels) {
                wanted[4]=original[4];
                if(!ui_hd_emit(out,&written,capacity,effective,wanted) || 4+panels*8>capacity-written)return 0;
                BYTE *ordered=out+written;ordered[0]=3;ordered[1]=8;*(WORD *)(ordered+2)=(WORD)panels;
                UINT placed=0;
                for(UINT j=0;j<count;++j) {
                    const BYTE *triangle=input+offset+4+j*8;float z;
                    if(!ui_hd_panel(triangle,vertices,vertex_count,&z))continue;
                    UINT at=placed++;
                    while(at) {
                        float before;if(!ui_hd_panel(ordered+4+(at-1)*8,vertices,vertex_count,&before) || before>=z)break;
                        copy(ordered+4+at*8,ordered+4+(at-1)*8,8);--at;
                    }
                    copy(ordered+4+at*8,triangle,8);
                }
                written+=4+panels*8;
                if(count>panels) {
                    if(!ui_hd_defer(handle,wanted,input+offset+4,count,vertices,vertex_count,TRUE,&deferred))return 0;
                }
                touched=TRUE;offset+=bytes;continue;
            }
            /* Native flat button fills are in the last texture bucket. Keep
             * transparent UI after them, with depth tests against all solid
             * backgrounds. Alpha testing rejects invisible texels before depth writes.
             * Retain native depth for visible glyphs across execute buffers. */
            if(!ui_hd_defer(handle,wanted,input+offset+4,count,vertices,vertex_count,FALSE,&deferred))return 0;
            touched=TRUE;offset+=bytes;continue;
        }
        if(bytes>capacity-written)return 0;
        copy(out+written,input+offset,bytes);written+=bytes;offset+=bytes;
    }
    if(!ui_hd_flush(out,&written,capacity,effective,original,handle,deferred))return 0;
    return touched?written:0;
}
/* Clone only translucent UI vertices, preserving SD/shared vertices and fades. */
static BOOL ui_hd_prepare(BYTE *instructions,UINT length,TLVertex *vertices,UINT *count,UINT capacity) {
    if(*count>65535 || *count>capacity)return FALSE;
    if(capacity>65535)capacity=65535;
    UINT initial=*count,used=initial,offset=0;DWORD handle=0;
    BOOL mapped=FALSE;
    while(offset<length){
        if(length-offset<4)return FALSE;
        UINT opcode=instructions[offset],size=instructions[offset+1],n=*(WORD *)(instructions+offset+2),bytes=4+size*n;
        if(bytes>length-offset)return FALSE;
        if(opcode==8){if(size!=8)return FALSE;for(UINT i=0;i<n;++i)if(*(DWORD *)(instructions+offset+4+i*8)==1)handle=*(DWORD *)(instructions+offset+8+i*8);}
        int slot=ui_hd_slot(handle);
        if(opcode==3 && slot>=0 && !ui_hd_pages[slot].world){
            if(size!=8)return FALSE;
            if(!mapped){for(UINT i=0;i<initial;++i)ui_hd_vertex_map[i]=65535;mapped=TRUE;}
            for(UINT i=0;i<n;++i)for(UINT corner=0;corner<3;++corner){
                WORD *index=(WORD *)(instructions+offset+4+i*8+corner*2);
                if(*index>=initial)return FALSE;
                if(vertices[*index].color>>24==255)continue;
                if(ui_hd_vertex_map[*index]==65535){
                    if(used>=capacity)return FALSE;
                    vertices[used]=vertices[*index];vertices[used].color=hd_premultiply_color(vertices[used].color);
                    ui_hd_vertex_map[*index]=(WORD)used++;
                }
                *index=ui_hd_vertex_map[*index];
            }
        }
        offset+=bytes;
    }
    *count=used;return TRUE;
}
static void ui_hd_finish_filled(Finishing *f) {
    BOOL any=FALSE;for(UINT i=0;i<UI_HD_PAGE_COUNT;++i)if(ui_hd_pages[i].handle){any=TRUE;break;}if(!any)return;
    BYTE *buffer=f->buffer,*start=f->start,*end=f->end;
    UINT size=f->size;
    if(!buffer || !start || end<start || start<buffer || end>=buffer+size)return;
    UINT capacity=(UINT)(buffer+size-start),room=scratch_hd_room();if(capacity>room)capacity=room;
    UINT count=f->count,length=(UINT)(end-start),vertex_capacity=(UINT)(start-buffer)/sizeof(TLVertex);
    if(count>vertex_capacity || length>room)return;
    copy(ui_hd_source,start,length);
    if(!ui_hd_prepare(ui_hd_source,length,(TLVertex *)buffer,&count,vertex_capacity)){wo_render_event("ui_hd_vertex_capacity",vertex_capacity);return;}
    UINT n=capacity>4?ui_hd_rewrite(ui_hd_source,length,ui_hd_instructions,capacity-4,(const TLVertex *)buffer,count):0;
    if(n){copy(start,ui_hd_instructions,n);f->end=start+n;f->count=count;}
    if(buffer!=vertex_kind_of)for(UINT i=0;i<count;++i)if(((TLVertex *)buffer)[i].specular==UI_HD_LOGO_TAG)((TLVertex *)buffer)[i].specular=0; /* (never in the world's) */
}
static void ui_hd_finish(void) {
    Finishing f={*(BYTE **)(game+0x7c9690),*(BYTE **)(game+0x53f1a0),*(BYTE **)(game+0x631d54),*(UINT *)(game+0xc8610),*(UINT *)(game+0x631d50)};
    ui_hd_finish_filled(&f);
    *(BYTE **)(game+0x631d54)=f.end;*(UINT *)(game+0x631d50)=f.count;
}
/* The loader always runs: the debanded pictures are not a setting. Install
 * HD artwork (WO2097_HD_ART) and Upscale textures (WO2097_UPSCALED) each
 * switch their own folder, on unless set to 0. */
static void initialize_ui_hd(const WCHAR *root) {
    WCHAR setting[4];
    ui_hd_authored=!(GetEnvironmentVariableW(L"WO2097_HD_ART",setting,4) && setting[0]==L'0');
    BOOL upscaled_on=!(GetEnvironmentVariableW(L"WO2097_UPSCALED",setting,4) && setting[0]==L'0');
    UINT n=0;while(root[n] && n<MAX_PATH-40) {ui_hd_directory[n]=root[n];++n;}
    if(root[n])return;
    for(UINT i=0;i<=n;++i)ui_hd_game_root[i]=root[i];
    for(UINT i=0;i<n;++i)ui_sd_directory[i]=root[i];
    const WCHAR *smooth=L"..\\assets\\sd\\";for(UINT i=n;(ui_sd_directory[i]=*smooth++);++i) {}
    for(UINT i=0;i<n;++i)ui_upscaled_directory[i]=root[i];
    const WCHAR *upscaled=L"..\\assets\\hd\\";for(UINT i=n;(ui_upscaled_directory[i]=*upscaled++);++i) {}
    if(!upscaled_on)ui_upscaled_directory[0]=0;
    const WCHAR *suffix=L"..\\assets\\auth\\";while((*((WCHAR *)ui_hd_directory+n++)=*suffix++)) {}
    ui_preset_directory[0]=0;
    {
        WCHAR yaml[MAX_PATH];
        UINT ylen=GetEnvironmentVariableW(L"WO4K_LIGHTING_YAML",yaml,MAX_PATH);
        if(ylen>0 && ylen<MAX_PATH-16){
            UINT slash=0;for(UINT i=0;i<ylen;++i)if(yaml[i]==L'\\' || yaml[i]==L'/')slash=i+1;
            if(slash>0 && slash+10<MAX_PATH){
                for(UINT i=0;i<slash;++i)ui_preset_directory[i]=yaml[i]==L'/'?L'\\':yaml[i];
                const WCHAR *tex=L"textures\\";
                for(UINT i=0;(ui_preset_directory[slash+i]=tex[i])!=0;++i) {}
            }
        }
    }
    /* Replaced pages are released after the next present (ui_hd_retire),
     * which only the refresh hooks see: without them, native art stays. */
    if(!refresh_active){wo_render_event("ui_hd_needs_refresh",1);return;}
    hd_load_region_index();
    ui_hd_deferred_release=TRUE;
    old_ui_native_load=(UiNativeLoadFn)hook(RVA_ui_native_load,entry_ui_native_load,sizeof(entry_ui_native_load),ui_native_load);
    wo_render_event("ui_hd_loader_hook",old_ui_native_load!=0);
    if(old_ui_native_load){initialize_palette_cycle();initialize_board_adverts();}
}
