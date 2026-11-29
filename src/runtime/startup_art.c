/* Full-resolution startup artwork, kept outside the legacy 640x480 PPM path. */
#include <ddraw.h>
#include <d3d.h>
typedef IDirectDrawSurface *(__cdecl *ArtLoadFn)(const char *,int);
typedef void (__cdecl *ArtFlushFn)(int);
typedef struct StartupArt {
    IDirectDrawSurface *surface;
    UINT width,height;
} StartupArt;
typedef struct ArtBlit {
    DWORD operation;
    IDirectDrawSurface *surface;
    RECT source,destination;
} ArtBlit;
typedef struct ArtLayout {RECT source,destination;} ArtLayout;
_Static_assert(sizeof(ArtBlit)==40,"Native blit record ABI");
static StartupArt startup_art[2];
static WCHAR startup_directory[MAX_PATH];
static ArtLoadFn old_startup_load;
static ArtFlushFn old_startup_flush;
static int startup_visible=-1;
static UINT startup_display_width,startup_display_height;
#define STARTUP_NOTICE_MIN_FRAMES 1
#define STARTUP_NOTICE_FRAMES 300 /* the game shows the notice for 300 frames */
#define STARTUP_FADE_MS 350.0
static UINT startup_notice_frames;
static BOOL startup_notice_drawn,startup_notice_finished;
static LARGE_INTEGER startup_notice_first;
/* Own reference to notice.png so the surface stays valid after the native
 * notice loop releases its own pointer at 0x430148 right before our fade. */
static IDirectDrawSurface *startup_notice_hold;

static ArtLayout startup_layout(UINT sw,UINT sh,LONG dw,LONG dh,UINT display_w,UINT display_h,BOOL notice) {
    ArtLayout r;
    r.source.left=r.source.top=0;r.source.right=(LONG)sw;r.source.bottom=(LONG)sh;
    r.destination.left=r.destination.top=0;r.destination.right=dw;r.destination.bottom=dh;
    if(!sw || !sh || dw<=0 || dh<=0 || !display_w || !display_h)return r;
    double aspect=(double)display_w/display_h,art_aspect=(double)sw/sh;
    if(notice && aspect<art_aspect) {
        LONG height=(LONG)(dh*aspect/art_aspect+.5);
        r.destination.top=(dh-height)/2;r.destination.bottom=r.destination.top+height;
    } else if(aspect>art_aspect) {
        LONG width=(LONG)(dw*art_aspect/aspect+.5);
        r.destination.left=(dw-width)/2;r.destination.right=r.destination.left+width;
    } else if(!notice) {
        LONG width=(LONG)(sh*aspect+.5);
        if(width>(LONG)sw)width=(LONG)sw;
        r.source.left=((LONG)sw-width)/2;r.source.right=r.source.left+width;
    }
    return r;
}
static BOOL startup_name(const char *path,const char *wanted) {
    const char *base=path;
    for(UINT i=0;path[i];++i)if(path[i]=='\\' || path[i]=='/')base=path+i+1;
    while(*base && *wanted) {
        char c=*base++;if(c>='A' && c<='Z')c+=32;
        if(c!=*wanted++)return FALSE;
    }
    return !*base && !*wanted;
}
static void startup_path(WCHAR *path,const WCHAR *name) {
    UINT n=0;while(startup_directory[n]) {path[n]=startup_directory[n];++n;}
    while((*((WCHAR *)path+n++)=*name++)) {}
}
static IDirectDrawSurface *startup_read_png(UINT index) {
    WCHAR path[MAX_PATH];startup_path(path,index?L"notice.png":L"title.png");
    UINT png_width=0,png_height=0;
    /* The title picture is far wider than most screens, which show its middle. */
    double aspect=!index && startup_display_width && startup_display_height?(double)startup_display_width/startup_display_height:0;
    BYTE *pixels=read_art_png_middle(path,&png_width,&png_height,aspect);
    if(!pixels)return 0;
    LONG width=(LONG)png_width,height=-(LONG)png_height;BOOL valid=TRUE;
    IDirectDrawSurface *surface=0;
    IDirectDraw *dd=*(IDirectDraw **)(game+0xc8b50);
    if(valid && dd) {
        DDSURFACEDESC desc={0};desc.dwSize=sizeof(desc);
        desc.dwFlags=DDSD_CAPS|DDSD_WIDTH|DDSD_HEIGHT|DDSD_PIXELFORMAT;
        desc.dwWidth=(DWORD)width;desc.dwHeight=(DWORD)(-height);
        desc.ddsCaps.dwCaps=(index?DDSCAPS_OFFSCREENPLAIN:DDSCAPS_TEXTURE)|DDSCAPS_VIDEOMEMORY;
        desc.ddpfPixelFormat.dwSize=sizeof(desc.ddpfPixelFormat);desc.ddpfPixelFormat.dwFlags=DDPF_RGB;
        desc.ddpfPixelFormat.dwRGBBitCount=32;desc.ddpfPixelFormat.dwRBitMask=0x00ff0000;
        desc.ddpfPixelFormat.dwGBitMask=0x0000ff00;desc.ddpfPixelFormat.dwBBitMask=0x000000ff;
        /* A texture is drawn from as it is. From a plain surface DDrawCompat first
         * copies the shown part to one, and in a nearly full address space that
         * failed (0x8876017c): the title stayed black. */
        HRESULT hr=dd->lpVtbl->CreateSurface(dd,&desc,&surface,0);
        if(hr<0 && !index) {
            desc.ddsCaps.dwCaps=DDSCAPS_OFFSCREENPLAIN|DDSCAPS_VIDEOMEMORY;
            hr=dd->lpVtbl->CreateSurface(dd,&desc,&surface,0);
        }
        if(hr<0) {
            desc.ddsCaps.dwCaps=DDSCAPS_OFFSCREENPLAIN|DDSCAPS_SYSTEMMEMORY;
            hr=dd->lpVtbl->CreateSurface(dd,&desc,&surface,0);
        }
        if(hr>=0 && surface) {
            DDSURFACEDESC locked={0};locked.dwSize=sizeof(locked);
            hr=surface->lpVtbl->Lock(surface,0,&locked,DDLOCK_WAIT|DDLOCK_WRITEONLY,0);
            if(hr>=0) {
                valid=locked.lpSurface && locked.lPitch>=width*4;
                if(valid)for(LONG y=0;y<-height;++y)
                    copy((BYTE *)locked.lpSurface+y*locked.lPitch,pixels+y*width*4,(UINT)width*4);
                surface->lpVtbl->Unlock(surface,0);
            } else valid=FALSE;
            if(!valid) {surface->lpVtbl->Release(surface);surface=0;}
        } else {wo_render_event("startup_art_create_failed",(DWORD)hr);surface=0;}
    }
    VirtualFree(pixels,0,MEM_RELEASE);
    if(surface) {
        if(index==1) {
            if(startup_notice_hold)startup_notice_hold->lpVtbl->Release(startup_notice_hold);
            surface->lpVtbl->AddRef(surface);
            startup_notice_hold=surface;
        }
        startup_art[index].surface=surface;startup_art[index].width=(UINT)width;startup_art[index].height=(UINT)(-height);
        DWORD *info=(DWORD *)(game+0x4f57c0)+index*3;
        info[0]=(DWORD)width;info[1]=(DWORD)(-height);info[2]=1;
        wo_render_event(index?"startup_notice_width":"startup_title_width",(DWORD)width);
    }
    return surface;
}
static IDirectDrawSurface *__cdecl startup_load(const char *name,int index) {
    if(!old_startup_flush)return old_startup_load(name,index);
    if(index==0 || index==1) {
        if(index==1 && startup_notice_hold) {
            startup_notice_hold->lpVtbl->Release(startup_notice_hold);
            startup_notice_hold=0;
        }
        startup_art[index].surface=0;
        if(startup_name(name,index?"woxlcopy.ppm":"rstartxl.ppm")) {
            wo_render_event("startup_art_requested",(DWORD)index);
            IDirectDrawSurface *surface=startup_read_png((UINT)index);
            if(surface)return surface;
            wo_render_event("startup_art_fallback",(DWORD)index);
        }
    }
    return old_startup_load(name,index);
}
static int startup_surface(const ArtBlit *entry) {
    if(entry->operation!=1 || !entry->surface)return -1;
    for(UINT i=0;i<2;++i) {
        DWORD *info=(DWORD *)(game+0x4f57c0)+i*3;
        if(entry->surface==startup_art[i].surface && info[2] && info[0]==startup_art[i].width &&
           info[1]==startup_art[i].height && entry->surface==((IDirectDrawSurface **)(game+0xc7b10))[i])return (int)i;
    }
    return -1;
}
static void startup_draw(IDirectDrawSurface *target,UINT index) {
    LONG width=(LONG)*(float *)(game+0xaf0b4),height=(LONG)*(float *)(game+0xc8630);
    /* DDrawCompat virtualizes these system metrics after SetDisplayMode.
     * Reuse the physical desktop size captured before the game's mode switch,
     * just as the widescreen camera does, rather than querying640x480 here. */
    UINT display_w=startup_display_width,display_h=startup_display_height;
    if(width<=0 || height<=0 || !display_w || !display_h)return;
    RECT full;full.left=full.top=0;full.right=width;full.bottom=height;
    /* Mark the enhanced render target current before the high-resolution GPU
     * blit. This clear applies ONLY to a queued full-screen startup image. */
    void *viewport=*(void **)(game+0xc8c88);
    if(viewport) {
        typedef HRESULT (__stdcall *ClearFn)(void *,DWORD,const RECT *,DWORD);
        ((ClearFn)(*(void ***)viewport)[12])(viewport,1,&full,1);
    }
    DDBLTFX fx={0};fx.dwSize=sizeof(fx);fx.dwFillColor=0;
    target->lpVtbl->Blt(target,&full,0,0,DDBLT_COLORFILL|DDBLT_WAIT,&fx);
    StartupArt *art=&startup_art[index];
    ArtLayout layout=startup_layout(art->width,art->height,width,height,display_w,display_h,index==1);
    HRESULT hr=target->lpVtbl->Blt(target,&layout.destination,art->surface,&layout.source,DDBLT_WAIT,0);
    if(hr<0)wo_render_event("startup_art_blt_failed",(DWORD)hr);
    else if(startup_visible!=(int)index) {startup_visible=(int)index;wo_render_event("startup_art_visible",index);}
    if(hr>=0 && index==1)startup_notice_drawn=TRUE;
}
typedef struct StartupFadeBuf {
    TLVertex verts[4];
    D3DINSTRUCTION set_op;
    D3DSTATE set_states[11];
    D3DINSTRUCTION proc_op;
    D3DPROCESSVERTICES proc;
    D3DINSTRUCTION tri_op;
    D3DTRIANGLE tris[2];
    D3DINSTRUCTION restore_op;
    D3DSTATE restore_states[4];
    D3DINSTRUCTION exit_op;
} StartupFadeBuf;
_Static_assert(sizeof(StartupFadeBuf)==128+4+88+4+16+4+16+4+32+4,"D3D1 fade execute buffer layout");

static void startup_fade_release_hold(void) {
    if(!startup_notice_hold)return;
    startup_notice_hold->lpVtbl->Release(startup_notice_hold);
    startup_notice_hold=0;
    startup_art[1].surface=0;
}
static void startup_fade_set_state(D3DSTATE *st,D3DRENDERSTATETYPE type,DWORD value) {
    st->drstRenderStateType=type;
    st->dwArg[0]=value;
}
static IDirect3DExecuteBuffer *startup_fade_create_buffer(IDirect3DDevice *device,float width,float height) {
    D3DEXECUTEBUFFERDESC desc={0};desc.dwSize=sizeof(desc);
    desc.dwFlags=D3DDEB_BUFSIZE|D3DDEB_CAPS;
    desc.dwBufferSize=sizeof(StartupFadeBuf);
    desc.dwCaps=D3DDEBCAPS_SYSTEMMEMORY;
    IDirect3DExecuteBuffer *eb=0;
    if(device->lpVtbl->CreateExecuteBuffer(device,&desc,&eb,0)<0 || !eb)return 0;
    D3DEXECUTEBUFFERDESC locked={0};locked.dwSize=sizeof(locked);
    if(eb->lpVtbl->Lock(eb,&locked)<0 || !locked.lpData) {
        eb->lpVtbl->Release(eb);return 0;
    }
    StartupFadeBuf *b=(StartupFadeBuf *)locked.lpData;
    for(UINT i=0;i<sizeof(*b);++i)((BYTE *)b)[i]=0;
    const float xs[4]={0.0f,width,width,0.0f},ys[4]={0.0f,0.0f,height,height};
    for(UINT i=0;i<4;++i) {
        b->verts[i].x=xs[i];b->verts[i].y=ys[i];b->verts[i].z=0.0f;b->verts[i].rhw=1.0f;
        b->verts[i].color=0;b->verts[i].specular=0;b->verts[i].u=0.0f;b->verts[i].v=0.0f;
    }
    b->set_op.bOpcode=D3DOP_STATERENDER;b->set_op.bSize=sizeof(D3DSTATE);b->set_op.wCount=11;
    startup_fade_set_state(&b->set_states[0],D3DRENDERSTATE_TEXTUREHANDLE,0);
    startup_fade_set_state(&b->set_states[1],D3DRENDERSTATE_SHADEMODE,D3DSHADE_GOURAUD);
    startup_fade_set_state(&b->set_states[2],D3DRENDERSTATE_ZENABLE,FALSE);
    startup_fade_set_state(&b->set_states[3],D3DRENDERSTATE_ZWRITEENABLE,FALSE);
    startup_fade_set_state(&b->set_states[4],D3DRENDERSTATE_ALPHABLENDENABLE,TRUE);
    startup_fade_set_state(&b->set_states[5],D3DRENDERSTATE_SRCBLEND,D3DBLEND_SRCALPHA);
    startup_fade_set_state(&b->set_states[6],D3DRENDERSTATE_DESTBLEND,D3DBLEND_INVSRCALPHA);
    startup_fade_set_state(&b->set_states[7],D3DRENDERSTATE_ALPHATESTENABLE,FALSE);
    startup_fade_set_state(&b->set_states[8],D3DRENDERSTATE_COLORKEYENABLE,FALSE);
    startup_fade_set_state(&b->set_states[9],D3DRENDERSTATE_FOGENABLE,FALSE);
    startup_fade_set_state(&b->set_states[10],D3DRENDERSTATE_CULLMODE,D3DCULL_NONE);
    b->proc_op.bOpcode=D3DOP_PROCESSVERTICES;b->proc_op.bSize=sizeof(D3DPROCESSVERTICES);b->proc_op.wCount=1;
    b->proc.dwFlags=D3DPROCESSVERTICES_COPY;b->proc.wStart=0;b->proc.wDest=0;b->proc.dwCount=4;b->proc.dwReserved=0;
    b->tri_op.bOpcode=D3DOP_TRIANGLE;b->tri_op.bSize=sizeof(D3DTRIANGLE);b->tri_op.wCount=2;
    b->tris[0].v1=0;b->tris[0].v2=1;b->tris[0].v3=2;b->tris[0].wFlags=D3DTRIFLAG_EDGEENABLETRIANGLE;
    b->tris[1].v1=0;b->tris[1].v2=2;b->tris[1].v3=3;b->tris[1].wFlags=D3DTRIFLAG_EDGEENABLETRIANGLE;
    b->restore_op.bOpcode=D3DOP_STATERENDER;b->restore_op.bSize=sizeof(D3DSTATE);b->restore_op.wCount=4;
    startup_fade_set_state(&b->restore_states[0],D3DRENDERSTATE_ALPHABLENDENABLE,FALSE);
    startup_fade_set_state(&b->restore_states[1],D3DRENDERSTATE_ZENABLE,TRUE);
    startup_fade_set_state(&b->restore_states[2],D3DRENDERSTATE_ZWRITEENABLE,TRUE);
    startup_fade_set_state(&b->restore_states[3],D3DRENDERSTATE_CULLMODE,D3DCULL_CCW);
    b->exit_op.bOpcode=D3DOP_EXIT;b->exit_op.bSize=0;b->exit_op.wCount=0;
    eb->lpVtbl->Unlock(eb);
    D3DEXECUTEDATA data={0};data.dwSize=sizeof(data);
    data.dwVertexOffset=0;data.dwVertexCount=4;
    data.dwInstructionOffset=sizeof(b->verts);
    data.dwInstructionLength=sizeof(StartupFadeBuf)-sizeof(b->verts);
    if(eb->lpVtbl->SetExecuteData(eb,&data)<0) {
        eb->lpVtbl->Release(eb);return 0;
    }
    return eb;
}
static BOOL startup_fade_pump(void) {
    MSG msg;
    while(PeekMessageA(&msg,0,0,0,PM_REMOVE)) {
        if(msg.message==WM_QUIT){PostQuitMessage((int)msg.wParam);return FALSE;}
        TranslateMessage(&msg);DispatchMessageA(&msg);
    }
    return TRUE;
}
static void startup_fade_clear_black(IDirectDrawSurface *target,IDirectDrawSurface *primary,LONG width,LONG height) {
    RECT full={0,0,width,height};
    DDBLTFX fx={0};fx.dwSize=sizeof(fx);fx.dwFillColor=0;
    /* Clear and flip once for front buffer, then clear again so the back
     * buffer is also pure black when old_refresh_present flips right after. */
    target->lpVtbl->Blt(target,&full,0,0,DDBLT_COLORFILL|DDBLT_WAIT,&fx);
    primary->lpVtbl->Flip(primary,0,DDFLIP_WAIT);
    target->lpVtbl->Blt(target,&full,0,0,DDBLT_COLORFILL|DDBLT_WAIT,&fx);
}
/* Fade the splash notice smoothly to pure black directly inside the game's
 * D3D1/DDraw render pipeline (works identically in borderless, windowed and
 * exclusive fullscreen without layered-window Z-order conflicts). Leaves both
 * front and back buffers pure black while the game loads menus before intro. */
static void startup_fade_out_notice(void) {
    IDirectDrawSurface *surf=startup_notice_hold?startup_notice_hold:startup_art[1].surface;
    IDirectDrawSurface *target=*(IDirectDrawSurface **)(game+0xabd24);
    IDirectDrawSurface *primary=*(IDirectDrawSurface **)(game+0x8f8d8);
    LONG width=(LONG)*(float *)(game+0xaf0b4),height=(LONG)*(float *)(game+0xc8630);
    if(!surf || !target || !primary || width<=0 || height<=0) {
        startup_fade_release_hold();
        return;
    }
    /* Ensure startup_draw uses the live held surface. */
    startup_art[1].surface=surf;
    LARGE_INTEGER freq=refresh_frequency;
    if(freq.QuadPart<=0)QueryPerformanceFrequency(&freq);
    IDirect3DDevice *device=*(IDirect3DDevice **)(game+0xc8d10);
    IDirect3DViewport *viewport=*(IDirect3DViewport **)(game+0xc8c88);
    IDirect3DExecuteBuffer *eb=(device && viewport)?
        startup_fade_create_buffer(device,(float)width,(float)height):0;
    UINT frames=0;
    BOOL d3d_ok=FALSE;
    if(eb) {
        d3d_ok=TRUE;
        LARGE_INTEGER t0,now,frame_begin;QueryPerformanceCounter(&t0);
        for(;;) {
            QueryPerformanceCounter(&now);
            frame_begin=now;
            double ms=freq.QuadPart>0?(double)(now.QuadPart-t0.QuadPart)*1000.0/(double)freq.QuadPart:STARTUP_FADE_MS;
            double u=ms/STARTUP_FADE_MS;
            if(u>=1.0)break;
            if(u<0.0)u=0.0;
            double ease=u*u*(3.0-2.0*u);
            DWORD alpha=(DWORD)(ease*255.0+0.5);
            if(alpha>255)alpha=255;
            startup_draw(target,1);
            D3DEXECUTEBUFFERDESC locked={0};locked.dwSize=sizeof(locked);
            HRESULT hr=eb->lpVtbl->Lock(eb,&locked);
            if(hr>=0 && locked.lpData) {
                StartupFadeBuf *b=(StartupFadeBuf *)locked.lpData;
                DWORD color=alpha<<24;
                for(UINT i=0;i<4;++i)b->verts[i].color=color;
                eb->lpVtbl->Unlock(eb);
                hr=device->lpVtbl->BeginScene(device);
                if(hr>=0) {
                    HRESULT ex=device->lpVtbl->Execute(device,eb,viewport,D3DEXECUTE_UNCLIPPED);
                    HRESULT end=device->lpVtbl->EndScene(device);
                    if(ex<0 || end<0)hr=ex<0?ex:end;
                }
            }
            if(hr<0){d3d_ok=FALSE;break;}
            primary->lpVtbl->Flip(primary,0,DDFLIP_WAIT);
            ++frames;
            if(!startup_fade_pump())break;
            LARGE_INTEGER frame_end;QueryPerformanceCounter(&frame_end);
            double frame_ms=freq.QuadPart>0?(double)(frame_end.QuadPart-frame_begin.QuadPart)*1000.0/(double)freq.QuadPart:4.0;
            if(frame_ms<4.0)Sleep(1);
        }
        eb->lpVtbl->Release(eb);
    }
    if(!d3d_ok) {
        /* Fallback (e.g. non-D3D/software mode): darken the held 32-bit notice
         * surface in place and flip, timed over STARTUP_FADE_MS. */
        LARGE_INTEGER t0,now;QueryPerformanceCounter(&t0);
        for(UINT step=0;step<16;++step) {
            DDSURFACEDESC locked={0};locked.dwSize=sizeof(locked);
            if(surf->lpVtbl->Lock(surf,0,&locked,DDLOCK_WAIT,0)>=0 && locked.lpSurface) {
                UINT w=startup_art[1].width,h=startup_art[1].height;
                for(UINT y=0;y<h;++y) {
                    DWORD *row=(DWORD *)((BYTE *)locked.lpSurface+y*locked.lPitch);
                    for(UINT x=0;x<w;++x) {
                        DWORD px=row[x];
                        DWORD rb=((px&0x00ff00ffu)*204u)>>8;
                        DWORD g=((px&0x0000ff00u)*204u)>>8;
                        row[x]=(rb&0x00ff00ffu)|(g&0x0000ff00u);
                    }
                }
                surf->lpVtbl->Unlock(surf,0);
            }
            startup_draw(target,1);
            primary->lpVtbl->Flip(primary,0,DDFLIP_WAIT);
            ++frames;
            if(!startup_fade_pump())break;
            QueryPerformanceCounter(&now);
            double ms=freq.QuadPart>0?(double)(now.QuadPart-t0.QuadPart)*1000.0/(double)freq.QuadPart:STARTUP_FADE_MS;
            if(ms>=STARTUP_FADE_MS)break;
            Sleep(16);
        }
    }
    startup_fade_clear_black(target,primary,width,height);
    startup_notice_drawn=FALSE;
    startup_visible=-1;
    menu_profile_last.QuadPart=0;
    startup_fade_release_hold();
    wo_render_event("startup_fade_d3d",d3d_ok);
    wo_render_event("startup_fade_frames",frames);
}
/* Called for every presented frame. While the notice splash is on screen, the
 * prepared intro player initializes and prerolls in the background. When the
 * splash ends (or is skipped), stage the prepared player window and smoothly
 * fade the splash to pure black. Do NOT start video playback until the game
 * finishes loading its menus and enters movie_before_title(), avoiding the
 * ~350-400 ms CPU/GPU menu-load contention that caused startup hiccups. */
static void startup_present(void) {
    if(startup_notice_finished)return;
    if(startup_notice_drawn) {
        LARGE_INTEGER now;QueryPerformanceCounter(&now);
        if(!startup_notice_frames)startup_notice_first=now;
        ++startup_notice_frames;startup_notice_drawn=FALSE;
        if(startup_notice_frames>=2 && refresh_frequency.QuadPart>0) {
            double interval=(double)(now.QuadPart-startup_notice_first.QuadPart)/
                (double)refresh_frequency.QuadPart/(double)(startup_notice_frames-1);
            UINT lead=interval>0?(UINT)(0.1/interval)+1:10;
            if(lead<10)lead=10;
            if(startup_notice_frames+lead>=STARTUP_NOTICE_FRAMES)stage_prepared_intro();
        }
        return;
    }
    if(startup_notice_frames<STARTUP_NOTICE_MIN_FRAMES)return;
    startup_notice_finished=TRUE;
    wo_render_event("startup_notice_finished",startup_notice_frames);
    stage_prepared_intro();
    startup_fade_out_notice();
}
static void __cdecl startup_flush(int layer) {
    if(layer<0 || layer>1) {old_startup_flush(layer);return;}
    DWORD *count=(DWORD *)(game+0x4f57b0)+layer;
    ArtBlit *entries=(ArtBlit *)(game+0x4e1f30)+(UINT)layer*1000;
    BOOL found=FALSE;
    if(*count<=1000)for(UINT i=0;i<*count;++i)if(startup_surface(entries+i)>=0)found=TRUE;
    if(!found) {old_startup_flush(layer);return;}
    IDirectDrawSurface *target=*(IDirectDrawSurface **)(game+0xabd24);
    if(!target) {old_startup_flush(layer);return;}
    DDBLTFX fx={0};fx.dwSize=sizeof(fx);
    for(UINT i=*count;i>0;--i) {
        ArtBlit *entry=entries+i-1;int art=startup_surface(entry);
        if(art>=0)startup_draw(target,(UINT)art);
        else if(entry->operation==1)
            target->lpVtbl->Blt(target,&entry->destination,entry->surface,&entry->source,DDBLT_KEYSRC|DDBLT_ASYNC,&fx);
        else if(entry->operation==2) {
            fx.dwFillColor=(DWORD)entry->surface;
            target->lpVtbl->Blt(target,&entry->source,0,0,DDBLT_COLORFILL|DDBLT_ASYNC,&fx);
        }
    }
    *count=0;
}
static void initialize_startup_art(const WCHAR *root,UINT display_width,UINT display_height) {
    WCHAR hd[4];if(GetEnvironmentVariableW(L"WO2097_HD_ART",hd,4) && hd[0]==L'0')return;
    if(!display_width || !display_height)return;
    startup_display_width=display_width;startup_display_height=display_height;
    if(!equal(game+RVA_startup_load,entry_startup_load,sizeof(entry_startup_load)) ||
       !equal(game+RVA_startup_flush,entry_startup_flush,sizeof(entry_startup_flush)))return;
    UINT n=0;while(root[n] && n<MAX_PATH-40) {startup_directory[n]=root[n];++n;}
    if(root[n])return;
    const WCHAR *suffix=L"..\\assets\\auth\\";
    while((*((WCHAR *)startup_directory+n++)=*suffix++)) {}
    old_startup_load=(ArtLoadFn)hook(RVA_startup_load,entry_startup_load,sizeof(entry_startup_load),startup_load);
    old_startup_flush=(ArtFlushFn)hook(RVA_startup_flush,entry_startup_flush,sizeof(entry_startup_flush),startup_flush);
    wo_render_event("startup_physical_width",display_width);
    wo_render_event("startup_physical_height",display_height);
    wo_render_event("startup_art_patch",old_startup_load && old_startup_flush);
}
