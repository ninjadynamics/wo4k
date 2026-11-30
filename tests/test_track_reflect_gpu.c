/* On the graphics card: the road's shine, in its layers (track_reflect.c), by the mod's own
 * rewriting. Two pictures, less what the clouds and the material keep back, the road's own
 * picture over them, and what water takes off. */
static const struct {DWORD handle;IDirectDrawSurface7 **surface;} *track_gpu_map;
static void track_gpu_execute(IDirect3DDevice7 *device,const BYTE *packet,UINT bytes,TLVertex *vertices,UINT count){
    material_check(device->lpVtbl->BeginScene(device),447);
    for(UINT at=0;at<bytes;){
        UINT op=packet[at],size=packet[at+1],n=*(const WORD *)(packet+at+2);
        if(op==8)for(UINT i=0;i<n;++i){
            UINT state=*(const DWORD *)(packet+at+4+i*8),value=*(const DWORD *)(packet+at+8+i*8);
            if(state==1){
                IDirectDrawSurface7 *found=0;
                for(UINT k=0;k<4;++k)if(track_gpu_map[k].handle==value)found=*track_gpu_map[k].surface;
                if(value && !found)ExitProcess(448);
                material_check(device->lpVtbl->SetTexture(device,0,found),449);
            }else if(state==21){ /* as D3D5: MODULATE takes the picture's alpha, MODULATEALPHA both */
                device->lpVtbl->SetTextureStageState(device,0,D3DTSS_COLOROP,D3DTOP_MODULATE);
                device->lpVtbl->SetTextureStageState(device,0,D3DTSS_COLORARG1,D3DTA_TEXTURE);
                device->lpVtbl->SetTextureStageState(device,0,D3DTSS_COLORARG2,D3DTA_DIFFUSE);
                device->lpVtbl->SetTextureStageState(device,0,D3DTSS_ALPHAOP,value==4?D3DTOP_MODULATE:D3DTOP_SELECTARG1);
                device->lpVtbl->SetTextureStageState(device,0,D3DTSS_ALPHAARG1,D3DTA_TEXTURE);
                device->lpVtbl->SetTextureStageState(device,0,D3DTSS_ALPHAARG2,D3DTA_DIFFUSE);
            }else if(state!=7 && state!=14 && state!=17 && state!=18)material_check(device->lpVtbl->SetRenderState(device,(D3DRENDERSTATETYPE)state,value),450);
        }
        if(op==3)for(UINT i=0;i<n;++i)
            material_check(device->lpVtbl->DrawIndexedPrimitive(device,D3DPT_TRIANGLELIST,D3DFVF_TLVERTEX,vertices,count,(WORD *)(packet+at+4+i*8),3,0),451);
        at+=4+size*n;
    }
    material_check(device->lpVtbl->EndScene(device),452);
}
static void test_track_reflect_gpu(IDirectDraw7 *dd,IDirect3DDevice7 *device,IDirectDrawSurface7 *target,const DDSURFACEDESC2 *format){
    DDSURFACEDESC2 desc=*format;static IDirectDrawSurface7 *texture[4];
    static const struct {DWORD handle;IDirectDrawSurface7 **surface;} map[4]={{78,texture},{79,texture+1},{80,texture+2},{42,texture+3}};
    /* what is mirrored; the clouds (alpha: kept back; colour: what water takes); what the material keeps back; the road's picture */
    static const DWORD colours[4]={0xffc08040u,0x60402010u,0xff80a0c0u,0xff604830u};
    desc.ddpfPixelFormat.dwFlags=DDPF_RGB|DDPF_ALPHAPIXELS;desc.ddpfPixelFormat.dwRGBAlphaBitMask=0xff000000;
    for(UINT k=0;k<4;++k){
        DDSURFACEDESC2 lock={0};lock.dwSize=sizeof(lock);
        material_check(dd->lpVtbl->CreateSurface(dd,&desc,texture+k,0),453);
        material_check(texture[k]->lpVtbl->Lock(texture[k],0,&lock,DDLOCK_WAIT,0),454);
        for(UINT y=0;y<2;++y)for(UINT x=0;x<2;++x)*(DWORD *)((BYTE *)lock.lpSurface+y*lock.lPitch+x*4)=colours[k];
        texture[k]->lpVtbl->Unlock(texture[k],0);
    }
    track_gpu_map=(const void *)map;
    device->lpVtbl->SetRenderState(device,D3DRENDERSTATE_COLORKEYENABLE,0);device->lpVtbl->SetRenderState(device,D3DRENDERSTATE_ALPHATESTENABLE,0);
    static const DWORD tag[6]={TRACK_MIRROR_TAG,TRACK_MIRROR2_TAG,TRACK_CLOUD_TAG,TRACK_GLOSS_TAG,RT_OVER_MID_TAG,TRACK_DAMP_TAG};
    static const DWORD shade[6]={0xff909090u,0xff303030u,0xb0000000u,0xff707070u,0xffd0d0d0u,0xff606060u};
    static LitVertex tags[24];static TLVertex vertices[24];static BYTE input[512],output[4096];
    ref_handle=78;cloud_handle=79;
    BYTE *had=game,*own=VirtualAlloc(0,0xd0000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE); /* its table of pages, for the material's */
    if(!own)ExitProcess(463);
    game=own;
    ((DWORD *)(game+0xc7910))[5]=42;mat_gloss[5].handle=80;
    for(UINT drawn=1;drawn<=6;++drawn){ /* with one layer more each time */
        UINT length=0;float want[3]={0x60/255.0f,0x48/255.0f,0x78/255.0f};
        length+=scene_test_state(input+length,1,42);
        for(UINT l=0;l<drawn;++l){
            for(UINT k=0;k<4;++k){
                tags[l*4+k].reserved=tag[l];
                vertices[l*4+k]=(TLVertex){(k&1)?64.0f:0,(k&2)?64.0f:0,.5f,1,shade[l],0,(k&1)?1.0f:0,(k&2)?1.0f:0};
            }
            length+=scene_test_triangle(input+length,l*4,l*4+1,l*4+2);length+=scene_test_triangle(input+length,l*4+1,l*4+3,l*4+2);
            DWORD c=colours[l<2?0:(l==2 || l==5?1:(l==3?2:3))];
            for(UINT q=0;q<3;++q){
                float src=(float)((c>>(16-q*8))&255)/255*(float)((shade[l]>>(16-q*8))&255)/255;
                if(l==0)want[q]=src;
                else if(l==1)want[q]+=src;
                else if(l==2)want[q]*=1-(float)(c>>24)/255*(float)(shade[l]>>24)/255;
                else if(l==4)want[q]=src+want[q]*(1-src);
                else want[q]*=1-src;
                if(want[q]>1)want[q]=1;
            }
        }
        UINT written=rewrite_effect_material(input,length,output,sizeof(output),0,0,(const BYTE *)tags,drawn*4,FALSE);
        if(!written)ExitProcess(455);
        device->lpVtbl->Clear(device,0,0,D3DCLEAR_TARGET,0x00604878,1,0);
        track_gpu_execute(device,output,written,vertices,drawn*4);
        DWORD got=material_pixel(target);
        for(UINT q=0;q<3;++q){
            int have=(int)((got>>(16-q*8))&255),expect=(int)(want[q]*255+0.5f);
            if(have<expect-4 || have>expect+4)ExitProcess(456+drawn);
        }
    }
    ref_handle=cloud_handle=0;mat_gloss[5].handle=0;game=had;VirtualFree(own,0,MEM_RELEASE);
    device->lpVtbl->SetRenderState(device,D3DRENDERSTATE_ALPHABLENDENABLE,0);
    device->lpVtbl->SetTexture(device,0,0);
    for(UINT k=0;k<4;++k)texture[k]->lpVtbl->Release(texture[k]);
}
