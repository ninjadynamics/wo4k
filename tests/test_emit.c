/* emit_patch.c, and the layers of a list (shadow_patch.c). */
static void test_emit(BYTE *image) {
    static float point[40][8];static BYTE entries[3*96],buffer[64*32],frame[0x80];
    static int entry_of[40],made[40];static const float *source[40];static WORD out[64*4],in[64*4];
    static const UINT at[4]={0x1bc05,0x1bc10,0x1bc2c,0x1bc60};
    DWORD kept[4],protection;void *table[4]={entry_of,made,(void *)source,entries};
    if(!VirtualProtect(image+0x1bc00,0x80,PAGE_READWRITE,&protection))ExitProcess(700);
    for(UINT i=0;i<4;++i){kept[i]=*(DWORD *)(image+at[i]);*(void **)(image+at[i])=table[i];}
    DWORD kept_n=*(DWORD *)(image+0x631d50),kept_out=*(DWORD *)(image+0x631d54),kept_buffer=*(DWORD *)(image+0x53f190);
    for(UINT i=0;i<40;++i){for(UINT k=0;k<8;++k)point[i][k]=(float)(i*8+k);entry_of[i]=(int)(i/20);made[i]=-1;source[i]=point[i];}
    for(UINT e=0;e<3;++e){float *m=(float *)(entries+e*96);for(UINT k=0;k<16;++k)m[k]=k%5==0?(float)(e+1):0;m[12]=(float)(e*100+1);m[13]=2;m[14]=3;}
    *(DWORD *)(entries+96+0x58)=1;entries[96+0x5c]=0x11;entries[96+0x5d]=0x22;entries[96+0x5e]=0x33;
    for(UINT i=0;i<30;++i){in[i*4]=(WORD)(i<8?i:20+i%8);in[i*4+1]=(WORD)(in[i*4]+1);in[i*4+2]=(WORD)(in[i*4]+2);in[i*4+3]=9;}
    UINT list=5;
    *(int *)(frame+0x3c)=30;*(const WORD **)(frame+0x10)=in;*(UINT **)(frame+0x18)=&list;*(int *)(frame+0x30)=0;
    *(int *)(image+0x631d50)=2;*(WORD **)(image+0x631d54)=out;*(BYTE **)(image+0x53f190)=buffer;
    emit_triangles(frame);
    /* All of them; each point once, after the two there were, where its entry has it. */
    if(*(int *)(frame+0x30)!=30 || list!=35 || *(const WORD **)(frame+0x10)!=in+30*4 || *(WORD **)(image+0x631d54)!=out+30*4)ExitProcess(701);
    if(*(int *)(image+0x631d50)!=22 || made[0]!=2 || made[9]!=11 || made[20]<0 || made[10]!=-1 || made[39]!=-1)ExitProcess(702);
    for(UINT i=0;i<30;++i){if(out[i*4+3]!=0x700)ExitProcess(703);for(UINT k=0;k<3;++k)if(out[i*4+k]!=(WORD)made[in[i*4+k]])ExitProcess(703);}
    for(UINT i=0;i<10;++i){const float *v=(const float *)(buffer+made[i]*32);if(v[0]!=point[i][0]+1 || v[1]!=point[i][1]+2 || v[2]!=point[i][2]+3 || v[3]!=point[i][3] || v[4]!=point[i][4] || v[7]!=point[i][7])ExitProcess(704);}
    {const float *v=(const float *)(buffer+made[21]*32);const BYTE *c=(const BYTE *)(v+4);
     if(v[0]!=point[21][0]*2+101 || v[1]!=point[21][1]*2+2 || v[6]!=point[21][6] || c[2]!=0x11 || c[1]!=0x22 || c[0]!=0x33 || c[3]!=((const BYTE *)(point[21]+4))[3])ExitProcess(705);}
    /* Full: it stops at a whole triangle, and says where. */
    *(int *)(frame+0x30)=0;*(const WORD **)(frame+0x10)=in;*(int *)(image+0x631d50)=EMIT_MOST+1;*(WORD **)(image+0x631d54)=out;list=0;
    emit_triangles(frame);
    if(*(int *)(frame+0x30) || list || *(const WORD **)(frame+0x10)!=in || *(WORD **)(image+0x631d54)!=out)ExitProcess(706);
    for(UINT i=0;i<4;++i)*(DWORD *)(image+at[i])=kept[i];
    *(DWORD *)(image+0x631d50)=kept_n;*(DWORD *)(image+0x631d54)=kept_out;*(DWORD *)(image+0x53f190)=kept_buffer;
    VirtualProtect(image+0x1bc00,0x80,protection,&protection);
}
static void test_layers(void) {
    static LitVertex v[40];static BYTE in[512],out[4096];
    static const DWORD tag[10]={TRACK_MIRROR_TAG,TRACK_CLOUD_TAG,RT_OVER_SHADE_TAG,SCENE_LIGHT_TAG,TRACK_DAMP_TAG,SHIP_DENT_TAG,SHIP_BUMP_TAG,0,SHIP_METAL_TAG,SCENE_MIRROR_TAG};
    static const UINT as[10]={KIND_MIRROR,KIND_CLOUD,KIND_OVER,KIND_LIGHT,KIND_DAMP,KIND_DENT,KIND_BUMP,KIND_NONE,11,KIND_SHEEN};
    /* The points of ten kinds, three of each; two sections of the road, as the game lists them. */
    for(UINT i=0;i<30;++i){for(UINT k=0;k<sizeof(LitVertex)/4;++k)((DWORD *)(v+i))[k]=0;v[i].reserved=tag[i/3];}
    static const BYTE order[18]={0,1,2,7,3,4,5,6,9, 0,1,2,7,3,4,5,6,9};
    WORD t[18][4];
    for(UINT i=0;i<18;++i){for(UINT k=0;k<3;++k)t[i][k]=(WORD)(order[i]*3+k);t[i][3]=(WORD)(i+1);} /* who it is */
    vertex_kinds_begin((const BYTE *)v,30);
    for(UINT i=0;i<10;++i){WORD one[4]={(WORD)(i*3),(WORD)(i*3+1),(WORD)(i*3+2),0};if(effect_triangle_kind((const BYTE *)one,(const BYTE *)v,30,FALSE)!=as[i])ExitProcess(707);}
    const BYTE *g=group_layers((const BYTE *)t,18,(const BYTE *)v,30);
    static const WORD wanted[18]={4,13, 1,10, 2,11, 3,12, 5,14, 6,15, 7,16, 8,17, 9,18}; /* plain, mirrored, cloud, road, light, wet, dents, bumps, sheen; the first section's first */
    if(!g)ExitProcess(708);
    for(UINT i=0;i<18;++i)if(((const WORD *)(g+i*8))[3]!=wanted[i])ExitProcess(709);
    if(group_layers(g,18,(const BYTE *)v,30) || group_layers((const BYTE *)t,1,(const BYTE *)v,30))ExitProcess(710); /* so already */
    t[5][0]=8*3;t[5][1]=8*3+1;t[5][2]=8*3+2; /* a ship's metal, of which nothing is said: as it was */
    if(group_layers((const BYTE *)t,18,(const BYTE *)v,30))ExitProcess(711);
    t[5][0]=4*3;t[5][1]=4*3+1;t[5][2]=4*3+2;
    /* And drawn: a run to a layer where it may be, one for each as they come where not. */
    for(UINT pass=0;pass<2;++pass) {
        UINT n=0,runs=0,seen=0;
        in[n]=9;in[n+1]=16;*(WORD *)(in+n+2)=1;n+=4;for(UINT i=0;i<16;++i)in[n++]=0;
        in[n]=8;in[n+1]=8;*(WORD *)(in+n+2)=1;*(DWORD *)(in+n+4)=1;*(DWORD *)(in+n+8)=77;n+=12;
        in[n]=3;in[n+1]=8;*(WORD *)(in+n+2)=18;copy(in+n+4,(const BYTE *)t,sizeof(t));n+=4+sizeof(t);
        DWORD kept[6]={lm_handle,cloud_handle,rough_handle,ref_handle,0,0};
        lm_handle=1;cloud_handle=2;rough_handle=3;
        layers_grouped=pass==0;
        UINT m=rewrite_effect_material(in,n,out,sizeof(out),0,0,(const BYTE *)v,30,FALSE);
        layers_grouped=FALSE;lm_handle=kept[0];cloud_handle=kept[1];rough_handle=kept[2];
        for(UINT i=0;i<m;i+=4u+out[i+1]*(UINT)*(const WORD *)(out+i+2))if(out[i]==3){++runs;seen+=*(const WORD *)(out+i+2);}
        if(!m || seen>18 || (pass==0 && runs>9) || (pass==1 && runs<=9))ExitProcess(712+pass);
    }
    vertex_kinds_clear((BYTE *)v);
}
