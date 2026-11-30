/* On the graphics card: what is there, times twice the light. */
static void test_scene_light_gpu(IDirectDraw7 *dd,IDirect3DDevice7 *device,IDirectDrawSurface7 *target,const DDSURFACEDESC2 *format){
    DDSURFACEDESC2 desc=*format;IDirectDrawSurface7 *texture=0;
    desc.ddpfPixelFormat.dwFlags=DDPF_RGB|DDPF_ALPHAPIXELS;desc.ddpfPixelFormat.dwRGBAlphaBitMask=0xff000000;
    material_check(dd->lpVtbl->CreateSurface(dd,&desc,&texture,0),417);
    static const DWORD lights[3]={0xff808080u,0xff402010u,0xffc0a0e0u};
    static BYTE input[64],output[512];static LitVertex tags[4];UINT length=0;
    for(UINT i=0;i<4;++i)tags[i].reserved=SCENE_LIGHT_TAG;
    length+=scene_test_state(input+length,1,42);length+=scene_test_triangle(input+length,0,1,2);length+=scene_test_triangle(input+length,1,3,2);
    static TLVertex vertices[4]={{0,0,.5f,1,0xffffffff,0,0,0},{64,0,.5f,1,0xffffffff,0,1,0},{0,64,.5f,1,0xffffffff,0,0,1},{64,64,.5f,1,0xffffffff,0,1,1}};
    lm_handle=77;
    for(UINT k=0;k<3;++k){
        DDSURFACEDESC2 lock={0};lock.dwSize=sizeof(lock);
        device->lpVtbl->SetTexture(device,0,0);
        material_check(texture->lpVtbl->Lock(texture,0,&lock,DDLOCK_WAIT,0),418);
        for(UINT y=0;y<2;++y)for(UINT x=0;x<2;++x)*(DWORD *)((BYTE *)lock.lpSurface+y*lock.lPitch+x*4)=lights[k];
        texture->lpVtbl->Unlock(texture,0);
        UINT written=rewrite_effect_material(input,length,output,sizeof(output),0,0,(const BYTE *)tags,4,FALSE);
        if(!written)ExitProcess(419);
        device->lpVtbl->Clear(device,0,0,D3DCLEAR_TARGET,0x00604878,1,0);
        ps1_gpu_execute(device,texture,output,written,vertices,4);
        DWORD got=material_pixel(target);
        for(UINT shift=0;shift<24;shift+=8){
            int want=(int)(2*((0x604878>>shift)&255)*((lights[k]>>shift)&255)/255),have=(int)((got>>shift)&255);
            if(want>255)want=255;
            if(have<want-3 || have>want+3)ExitProcess(420);
        }
    }
    lm_handle=0;
    device->lpVtbl->SetTexture(device,0,0);texture->lpVtbl->Release(texture);
}
