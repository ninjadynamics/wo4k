/* A level's light, from what gives it (light_bake.c): the list of it, how it is shown, where
 * a face finds what is kept for it, and a whole level: a road past a lamp that has no
 * picture, with something between them. */
static void light_face_of(LmFace *f,const float p[4][3],UINT corners){
    rt_zero(f,sizeof(*f));
    f->corners=(BYTE)corners;f->w=9;f->h=7;
    for(UINT k=0;k<corners;++k)f->p[k]=rv3(p[k][0],p[k][1],p[k][2]);
    f->n=rv3_norm(rv3_cross(rv3_sub(f->p[1],f->p[0]),rv3_sub(f->p[2],f->p[0])));
}
/* A board and its bar through whole bakes: lit anew by day and by night, where the artists' paint
 * is followed, and on an object that is listed as an unpainted lamp. Where they meet they are as
 * bright as each other: no bake may tell them apart by the bar's being one texel. */
static __attribute__((noinline)) void test_light_bars(BYTE *image,BYTE *wall,LitVertex *wv){
    static const char *const lists[4]={
        "[nrace01] a\nsky 0.8 0.9 1.2\nhorizon 0.8 0.9 1.0\nsun 5 4.8 4\nlift 4\nhang 0\n",
        "[nrace01] a\nfill 0.06 0.06 0.06\nsky 0.02 0.02 0.03\nlift 1.5\n",
        "[nrace01] a\nfill 0.05 0.05 0.05\nsky 0.2 0.2 0.3\nmoon 0.4 0.4 0.5\nfollow 0.9\npaint 0.5\nraise 1.2\nleast 0.05\nform 1\ntint 0.2\nhang 0\n",
        "[nrace01] a\nfill 0.06 0.06 0.06\nsky 0.3 0.3 0.4\nhang 0\nplain wall 6 100\n"};
    static const char yaml[]="defaults:\n  rt_mode: night_local\n  exposure: 1.7\n",day[]="defaults:\n  rt_mode: day_full\n  sun_dir: [0.44, 1.0, 0.02]\n";
    static BYTE board[128],skeleton[80];static LitVertex v[8];static ShadowTriangle t[4];static ShadowList l[32];
    static const float at[8][3]={{-2200,-1500,3000},{-2200,-1500,4000},{-2200,-500,3000},{-2200,-500,4000},
        {-2200,-1500,4000},{-2200,-1500,4400},{-2200,-500,4000},{-2200,-500,4400}}; /* the picture; its bar */
    static const char name[]="nrace01.tga";
    static ShipPageSource keep_source;copy((BYTE *)&keep_source,(const BYTE *)&ship_page_source[3],sizeof(keep_source));
    WORD sets=*(WORD *)(image+0xc8620);
    DWORD wall_colour=0xffe02020u;
    *(WORD *)(image+0xc8620)=4;
    rt_zero(&ship_page_source[3],sizeof(ship_page_source[3]));
    for(UINT k=0;name[k];++k)ship_page_source[3].name[k]=name[k];
    ship_page_source[3].known=TRUE;ship_page_source[3].page=2;ship_page_source[3].pages=11;ship_page_small_state[3]=2;
    mat_rects=1;mat_read=TRUE;lb_read=TRUE;lb_anew=TRUE;lb_rays.hemi=64;lb_rays.lamp=4;lb_rays.sun=8;
    mat_rect[0]=(MatRect){.sheet=1,.page=2,.kind='S',.number=1,.x=64,.y=64,.w=64,.h=64};
    for(UINT k=0;k<4;++k){
        const char *text=lists[k],*profile=k?yaml:day;
        DWORD colour=k==3?0xffd0d0d0u:0xff5f5f5fu;
        light_quad(v,t,0,colour,at);light_quad(v+4,t+2,4,colour,at+4);
        light_object(board,skeleton,v,8,l,t,0,k==3?"wallboard":"gantry");
        l[0].count=0;l[3].count=4;l[3].triangles=t;
        for(UINT c=0;c<4;++c){v[c].u=(c&1?126.5f:65.5f)/256.0f;v[c].v=(c&2?126.5f:65.5f)/256.0f;v[4+c].u=v[4+c].v=73.5f/256.0f;}
        *(BYTE **)(wall+0x3c)=board;
        for(UINT c=0;c<4;++c)wv[c].color=wall_colour;
        lb_page[3]=VirtualAlloc(0,256*256*4,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);if(!lb_page[3])ExitProcess(806);
        for(UINT i=0;i<256*256*4;++i)lb_page[3][i]=255;
        UINT n=0;while(profile[n])++n;
        if(!scene_light_parse_yaml(profile,n))ExitProcess(806);
        n=0;while(text[n])++n;
        lb_parse(text,n);
        rt_baked_scn_head=0;rt_baked_valid=FALSE;++scene_yaml_gen;rt_prepare_track(1);
        if(!rt_baked_valid || !lb_valid || rt_scn_obj_count!=2)ExitProcess(807);
        if(lb_bars.bars<1)ExitProcess(808); /* it was looked at */
        if(lb_bars.off || lb_bars.worst>0.08f)ExitProcess(809+(int)k);
        if(k==3)for(UINT i=0;i<lb_lights;++i)if(lb_light[i].at.x<-1500)ExitProcess(813); /* nor is it a lamp */
        if(k==3 && (rt_scn_emissive[rt_scn_objs[1].orig_offset+4] || rt_scn_emissive[rt_scn_objs[1].orig_offset]))ExitProcess(814);
    }
    /* The check itself: a bar that is not as its picture is found out. */
    {
        static LmFace faces[2];LmFace *keep=lm_faces;UINT keep_scene=lm_scene_faces;float *keep_lit=lm_lit,*lit=(float *)VirtualAlloc(0,4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
        if(!lit)ExitProcess(806);
        for(UINT f=0;f<2;++f){rt_zero(faces+f,sizeof(LmFace));faces[f].object=1;faces[f].slot=3;faces[f].corners=4;faces[f].w=faces[f].h=2;faces[f].at=f*4;for(UINT c=0;c<4;++c)faces[f].v[c]=(WORD)(f*4+c);}
        lb_page[3]=(BYTE *)lit;lm_faces=faces;lm_scene_faces=2;lm_lit=lit;
        for(UINT i=0;i<24;++i)lit[i]=i<12?0.5f:0.49f;
        lb_check_bars(5);if(lb_bars.bars!=1 || lb_bars.off)ExitProcess(815);
        for(UINT i=12;i<24;++i)lit[i]=0.3f;
        lb_check_bars(5);if(lb_bars.off!=1 || lb_bars.object!=1 || lb_bars.worst<0.3f)ExitProcess(816);
        lb_page[3]=0;lm_faces=keep;lm_scene_faces=keep_scene;lm_lit=keep_lit;VirtualFree(lit,0,MEM_RELEASE);
    }
    *(BYTE **)(wall+0x3c)=0;*(WORD *)(image+0xc8620)=sets;
    for(UINT c=0;c<4;++c)wv[c].color=wall_colour;
    copy((BYTE *)&ship_page_source[3],(const BYTE *)&keep_source,sizeof(keep_source));ship_page_small_state[3]=0;
    lb_anew=FALSE;lb_sources=0;for(UINT i=0;i<SCENE_TRACK_SLOTS;++i)lb_track[i].listed=FALSE;
    lb_read=FALSE;mat_rects=0;mat_read=FALSE;lb_valid=FALSE;rt_baked_valid=FALSE;rt_baked_scn_head=0;
}
static void test_light_bake(BYTE *image,BYTE *wall,LitVertex *wv){
    /* The list. */
    {
        static const char list[]="# x\r\n[nrace01] one\r\nsky 0.5 0.25 1\r\nmoon 0.1 0.2 0.3\r\nlamp S16 14 200 # bright\r\nlamp R13 9 190 1 0.5 .25 keeps\r\nglow S3 1.5\r\npanes S8 2 85\r\nplain wall 6 100\r\nhang 0.5\r\nlift 2\r\nfollow 0.9\r\npaint 0.4\r\nraise 1.5\r\nleast 0.1\r\npale 0.2\r\nhalo 1.5\r\ndeep 1.25\r\nneon 0.75\r\nreach 800\r\npainted R14 0.6\r\n[nrace03] three\r\nfill 1 2 3\r\n";
        UINT n=0;while(list[n])++n;
        lb_parse(list,n);
        const LbTrack *t=lb_track+1;
        if(rt_fabs(t->follow-0.9f)>1e-4f || rt_fabs(t->paint-0.4f)>1e-4f || t->raise!=1.5f || rt_fabs(t->least-0.1f)>1e-4f || rt_fabs(t->pale-0.2f)>1e-4f || t->halo!=1.5f || t->deep!=1.25f || t->reach!=800 || t->neon!=0.75f || lb_track[2].neon || lb_track[2].reach || lb_track[2].pale || lb_track[2].halo!=1 || lb_track[2].deep!=1 || lb_track[2].paint!=0.5f || lb_track[2].follow || lb_source[5].how!=4 || lb_sources!=6 || !t->listed || lb_track[2].listed || !lb_track[3].listed || t->sky[0]!=0.5f || t->sky[2]!=1 || rt_fabs(t->sun[2]-0.3f)>1e-4f || t->hang!=0.5f || t->lift!=2 || t->flood!=1 || lb_track[3].fill[1]!=2)ExitProcess(520);
        if(lb_source[0].kind!='S' || lb_source[0].number!=16 || lb_source[0].power!=14 || lb_source[0].lo!=200 || lb_source[0].own || lb_source[0].how)ExitProcess(521);
        if(lb_source[1].kind!='R' || lb_source[1].number!=13 || !lb_source[1].own || !lb_source[1].keeps || lb_source[0].keeps || rt_fabs(lb_source[1].rgb[2]-0.25f)>1e-4f)ExitProcess(522);
        if(lb_source[2].how!=1 || lb_source[2].power!=1.5f || lb_source[3].how!=3 || lb_source[3].lo!=85 || lb_source[4].how!=2 || lb_source[4].lo!=100)ExitProcess(523);
        lb_sheet=1;
        if(lb_source_plain("WALL7")!=lb_source+4 || lb_source_plain("tower"))ExitProcess(524);
        lb_sheet=3;if(lb_source_plain("wall"))ExitProcess(525);
    }
    /* The painted colours: kept, the brighter where they are dark, and never made of nothing. */
    {
        static LbTrack t;const LbTrack *keep=lb_now;const SceneTrackProfile *prof=rt_ctx.prof;
        float green[3]={0.02f,0.40f,0.20f},black[3]={0,0,0},hue[3],want[3];
        rt_zero(&t,sizeof(t));t.lift=1;lb_now=&t;rt_ctx.prof=scene_profiles;
        lb_hue(green,hue);if(hue[0]!=1 || hue[1]!=1 || hue[2]!=1)ExitProcess(548); /* not followed: as listed */
        lb_want(black,want);if(want[0]<=0)ExitProcess(549);
        t.follow=1;t.paint=0.5f;t.raise=1;
        lb_hue(green,hue);if(rt_fabs(hue[1]-1)>0.01f || hue[0]>0.06f || rt_fabs(hue[2]-0.5f)>0.01f)ExitProcess(550); /* at its full strength */
        lb_hue(black,hue);if(hue[0] || hue[1] || hue[2])ExitProcess(551); /* off */
        lb_want(black,want);if(want[0] || want[1] || want[2])ExitProcess(552);
        t.least=0.1f;
        float low[3]={0.004f,0.03f,0.012f};lb_want(low,want);
        if(want[1]<=want[2] || want[2]<=want[0] || rt_fabs((want[0]+want[1]+want[2])/3-0.1f)>0.03f)ExitProcess(553); /* its own colour */
        lb_lift_shown=1;
        float dark[3]={0.02f,0.10f,0.05f},light[3]={0.18f,0.90f,0.45f};
        lb_stronger(dark);lb_stronger(light);lb_stronger(black);
        if(dark[1]/0.10f<light[1]/0.90f+0.3f || rt_fabs(dark[1]/dark[0]-5)>0.01f || black[1])ExitProcess(554);
        float as[3]={0.5f,0.1f,0},c[3]={0.4f,0.4f,0.4f};
        lb_painted_as(as,c);
        if(rt_fabs(c[0]-0.45f)>0.001f || rt_fabs(c[1]-0.09f)>0.001f || c[2]>0.001f)ExitProcess(555); /* of its colour, between the two */
        t.pale=0.2f;float soft[3]={0.4f,0.4f,0.4f};lb_painted_as(as,soft);
        if(rt_fabs(soft[0]-0.45f)>0.001f || rt_fabs(soft[2]-0.09f)>0.001f)ExitProcess(557); /* softened, as bright */
        t.pale=0;
        t.deep=1.9f;float dim[3]={0.2f,0.4f,0.1f},lit[3]={0.6f,1.2f,0.3f};lb_deeper(dim);lb_deeper(lit);
        if(dim[1]>=0.25f || dim[1]<0.15f || rt_fabs(dim[1]/dim[2]-4)>0.01f || lit[1]<=1.25f)ExitProcess(558); /* further apart, in their own colours */
        t.deep=1;
        float none[3]={0,0,0},d[3]={0.3f,0.2f,0.1f};
        lb_painted_as(none,d);if(rt_fabs(d[1]/d[0]-2.0f/3.0f)>0.01f || rt_fabs(d[0]-0.15f)>0.001f)ExitProcess(556); /* painted black: the light's own */
        static LbLight one;float was=lb_reach;
        lb_reach=0;if(lb_reached(&one,5000)!=1)ExitProcess(559); /* all the way */
        lb_reach=1.0f/500.0f;
        if(lb_reached(&one,10)<0.99f || rt_fabs(lb_reached(&one,500)-0.25f)>0.001f || lb_reached(&one,2000)>0.01f)ExitProcess(560);
        one.hung=1;if(lb_reached(&one,2000)!=1)ExitProcess(561); /* the road's own light is none of it */
        lb_reach=was;
        lb_now=keep;rt_ctx.prof=prof;
        /* Kept light, finer than it is kept: through what is kept, and straight where that is. */
        for(UINT n=2;n<9;++n)for(UINT k=0;k<=8*(n-1);++k){
            float at=(float)k/8.0f,w[4],sum=0,line=0;int from;
            lb_cubic(at,(int)n,&from,w);
            if(from<0 || from>(int)n-2)ExitProcess(562);
            for(int m=0;m<4;++m){
                if(w[m]!=0 && (from-1+m<0 || from-1+m>(int)n-1))ExitProcess(563); /* nothing past an end */
                sum+=w[m];line+=w[m]*(3.0f+2.0f*(float)(from-1+m));
            }
            if(rt_fabs(sum-1)>1e-5f || rt_fabs(line-(3.0f+2.0f*at))>1e-4f)ExitProcess(564);
            if(!(k&7) && rt_fabs(w[k/8==n-1?2:1]-1)>1e-5f)ExitProcess(565); /* the texel itself */
        }
        {
            float kept[256];
            for(UINT i2=0;i2<256;++i2){kept[i2]=lb_kept_light[i2];lb_kept_light[i2]=(float)(i2*i2);}
            if(lb_kept_at(10)!=100 || rt_fabs(lb_kept_at(10.5f)-110.5f)>1e-3f || lb_kept_at(255)!=65025 || lb_kept_at(900)!=65025 || lb_kept_at(-3))ExitProcess(566);
            for(UINT i2=0;i2<256;++i2)lb_kept_light[i2]=kept[i2];
        }
    }
    /* Shown: ever brighter, its hue kept, and one way the other's back. */
    {
        float before=0;
        for(UINT i=1;i<400;++i){
            float e[3]={(float)i*0.02f,(float)i*0.01f,(float)i*0.005f},c[3];
            lb_film(e,c);
            if(c[0]<=before || c[0]<=c[1] || c[1]<=c[2])ExitProcess(526);
            if(i>30 && c[0]-before>0.02f)ExitProcess(527); /* no step where it passes 1 */
            before=c[0];
            if(c[0]<0.95f && rt_fabs(lb_unfilm(light_pow(c[0],LB_GAMMA))/e[0]-1)>0.02f)ExitProcess(528);
        }
        if(before>1.7f || before<1.3f || rt_fabs(lb_root(4,0.5f)-2)>0.01f)ExitProcess(529);
    }
    /* A face finds its patch whatever corner it begins at, and its light lies the right way. */
    {
        static LbPatch kept[3];static int head[LB_CELLS+3];static BYTE px[64*32*4];
        static const float quad[4][3]={{100,50,-700},{900,50,-700},{100,50,-200},{900,50,-200}};
        static const float tri[4][3]={{-5000,0,0},{-4400,0,0},{-5000,0,900},{0,0,0}};
        const BYTE *keep_kept=lb_kept;
        for(UINT i=0;i<LB_CELLS;++i)head[i]=-1;
        lb_patch=kept;lb_patch_head=head;lb_patch_next=head+LB_CELLS;lb_kept_pixels=px;lb_kept_wide=64;lb_kept_high=32;
        for(UINT i=0;i<256;++i){float x=light_clamp(light_pow((float)i/255.0f,2.2f),0,0.985f);lb_kept_light[i]=x/(1-x);}
        for(UINT i=0;i<3;++i){
            const float (*p)[3]=i==1?tri:quad;LbPatch *k=kept+i;UINT c=i==1?3:4;float mid[3]={0,0,0};
            rt_zero(k,sizeof(*k));
            k->x=(WORD)(i*20);k->y=3;k->w=11;k->h=9;k->corners=(BYTE)c;k->road=i==2;
            for(UINT q=0;q<3;++q){k->p[q]=(int)p[0][q];for(UINT n=1;n<c;++n)k->d[n-1][q]=(SHORT)(p[n][q]-p[0][q]);for(UINT n=0;n<c;++n)mid[q]+=p[n][q]/(float)c;}
            UINT at=lb_cell(lb_floor(mid[0]/64),lb_floor(mid[1]/64),lb_floor(mid[2]/64));
            lb_patch_next[i]=head[at];head[at]=(int)i;
            for(UINT y=0;y<9;++y)for(UINT x=0;x<11;++x){BYTE *o=px+((3+y)*64+i*20+x)*4;o[2]=(BYTE)(x*20);o[1]=(BYTE)(y*25);o[0]=(BYTE)(40+i*50);}
        }
        static const BYTE turns[4][4]={{0,1,2,3},{3,2,1,0},{1,0,3,2},{2,3,0,1}},spins[3][3]={{0,1,2},{1,2,0},{2,0,1}};
        static float lit[9*7*3];float *keep_lit=lm_lit;LmFace *keep_faces=lm_faces;static LmFace face;
        lm_lit=lit;lm_faces=&face;
        for(UINT which=0;which<3;++which)for(UINT r=0;r<(which==1?3u:4u);++r){
            float p[4][3];UINT n=which==1?3:4;BYTE turn[4];
            for(UINT k=0;k<n;++k)for(UINT q=0;q<3;++q)p[k][q]=(which==1?tri:quad)[which==1?spins[r][k]:turns[r][k]][q]+(q==1?0.4f:-0.3f);
            light_face_of(&face,(const float (*)[3])p,n);face.object=which==2?0xffff:0;
            if(lb_patch_of(&face,turn)!=kept+which)ExitProcess(530);
            lb_face_kept(0,0);
            for(UINT k=0;k<n;++k){
                UINT c=which==1?spins[r][k]:turns[r][k],x=k&1?8:0,y=k>>1?6:0;const float *e=lit+(y*9+x)*3;
                if(rt_fabs(e[0]-lb_kept_light[c&1?200:0])>0.01f || rt_fabs(e[1]-lb_kept_light[c>>1?200:0])>0.01f || rt_fabs(e[2]-lb_kept_light[40+which*50])>0.001f)ExitProcess(531);
            }
        }
        {   /* another's face, or none's, finds nothing */
            BYTE turn[4];float p[4][3];
            for(UINT k=0;k<4;++k)for(UINT q=0;q<3;++q)p[k][q]=quad[k][q];
            p[3][0]+=40;light_face_of(&face,(const float (*)[3])p,4);if(lb_patch_of(&face,turn))ExitProcess(532);
            p[3][0]-=40;light_face_of(&face,(const float (*)[3])p,3);face.p[0].x+=9000;if(lb_patch_of(&face,turn))ExitProcess(533);
            lb_face_kept(0,0);if(lit[0]>=0)ExitProcess(534);
        }
        lm_lit=keep_lit;lm_faces=keep_faces;lb_patch=0;lb_patch_head=lb_patch_next=0;lb_kept_pixels=0;lb_kept=(BYTE *)keep_kept;
    }
    /* A level. The wall beside the road has no picture: listed, it is a lamp, and the road by it is lit in
     * its colour; with nothing that shines and nothing painted the road is as dark as the fill. */
    {
        static const char lamp[]="[nrace01] a\nfill 0.02 0.02 0.02\nhang 0\nplain wall 6 100\n",dark[]="[nrace01] a\nfill 0.02 0.02 0.02\nhang 0\n",hung[]="[nrace01] a\nfill 0.01 0.01 0.01\n";
        static const char yaml[]="defaults:\n  rt_mode: night_local\n  exposure: 1.7\n";
        UINT n=0;while(yaml[n])++n;
        if(!scene_light_parse_yaml(yaml,n))ExitProcess(535);
        mat_rects=1;mat_read=TRUE;lb_read=TRUE;lb_anew=TRUE;lb_rays.hemi=16;lb_rays.lamp=2;lb_rays.sun=4;
        mat_rect[0]=(MatRect){.sheet=9,.kind='S'};
        DWORD shown[3];float faraway[3];
        for(UINT k=0;k<3;++k){
            const char *t=k==0?dark:(k==1?lamp:hung);
            n=0;while(t[n])++n;
            lb_parse(t,n);
            rt_baked_valid=FALSE;++scene_yaml_gen;rt_prepare_track(1);
            if(!rt_baked_valid || !lb_valid || !lm_valid)ExitProcess(536);
            if(k==1 && (!lb_lights || lb_light[0].rgb[0]<=lb_light[0].rgb[1]*2))ExitProcess(537); /* as red as it is painted */
            if(k==0 && lb_lights)ExitProcess(538);
            if(k==2 && !lb_hung)ExitProcess(539); /* nothing lights a road that is painted as lit */
            shown[k]=rt_track_colors[RT_GRID_VERTS+12];
            faraway[k]=(float)(shown[k]>>16&255);
            for(UINT f=0;f<rt_ctx.face_count;++f){
                if(lm_road[f]<0)ExitProcess(540); /* all of the road has its light by the texel */
                for(UINT q=0;q<RT_GRID_VERTS;++q)if(rt_track_tags[f*RT_GRID_VERTS+q])ExitProcess(541);
            }
            if(!k){ /* (what is kept comes without what comes straight; a face with holes asks all the same) */
                float out[3];if(lb_dir)ExitProcess(546);
                for(UINT i=0;i<rt_tri_count;++i)lb_sends(i,rt_tris[i].ctr,rv3(0,-1,0),TRUE,out);
            }
            {   /* with it the road is as it was baked, and no lamps of its own making hang over it */
                TrackPoint pt;TrackLight li;rt_zero(&pt,sizeof(pt));rt_zero(&li,sizeof(li));
                pt.p=rv3(0,0,700);pt.n=rv3(0,1,0);pt.c[0]=0.3f;pt.c[1]=0.2f;pt.c[2]=0.1f;li.along=rv3(0,0,1);li.over=rv3(0,900,700);
                track_profile=scene_profiles+1;ref_handle=0;track_metal_share=1;track_eye=rv3(0,400,0);
                track_shade(&pt,&li,&li,0,1,1,0,1);
                if(pt.base[0]!=pt.c[0] || pt.base[1]!=pt.c[1] || pt.base[2]!=pt.c[2] || pt.over[0] || pt.sheen[0])ExitProcess(547);
            }
            if(k==1){ /* what moves finds the lamp, and not through what stands before it */
                RtVec3 d[6];float rgb[6][3];
                UINT got=lb_near_lamps(rv3(0,300,3000),6,d,rgb);
                if(!got || rgb[0][0]<=rgb[0][1] || d[0].x<=0)ExitProcess(542);
            }
        }
        if((shown[1]>>16&255)<(shown[0]>>16&255)+25 || (shown[1]>>16&255)<(shown[1]>>8&255)+20)ExitProcess(543);
        if(faraway[2]<faraway[0]+25)ExitProcess(544);
        (void)wall;(void)wv;(void)image;
        lb_anew=FALSE;lb_sources=0;for(UINT i=0;i<SCENE_TRACK_SLOTS;++i)lb_track[i].listed=FALSE;
        lb_read=FALSE;mat_rects=0;mat_read=FALSE;lb_valid=FALSE;rt_baked_valid=FALSE;
    }
    /* A board's bar is a texel of its picture all over a face: lit as the picture is. Plain is
     * what no page goes with, or has no picture there. */
    {
        static BYTE page[4];static LitVertex v[4];
        ShipPageSource keep_source;copy((BYTE *)&keep_source,(const BYTE *)&ship_page_source[3],sizeof(keep_source));
        LitVertex *keep_verts=rt_scn_objs[0].verts;BYTE *keep_page=lb_page[3],*keep_page4=lb_page[4];
        static LmFace face;rt_zero(&face,sizeof(face));
        rt_scn_objs[0].verts=v;face.corners=4;for(UINT k=0;k<4;++k)face.v[k]=(WORD)k;
        rt_zero(&ship_page_source[3],sizeof(ship_page_source[3]));
        static const char name[]="nrace01.tga";for(UINT k=0;name[k];++k)ship_page_source[3].name[k]=name[k];
        ship_page_source[3].known=TRUE;ship_page_source[3].page=2;ship_page_source[3].pages=11;
        mat_rects=1;mat_rect[0]=(MatRect){.sheet=(BYTE)track_page_slot("nrace01.tga"),.page=2,.kind='S',.number=1,.x=64,.y=64,.w=64,.h=64};
        lb_page[3]=page;face.slot=3;
        for(UINT k=0;k<4;++k){v[k].u=73.5f/256.0f;v[k].v=73.5f/256.0f;}
        if(lb_is_plain(&face))ExitProcess(798);
        for(UINT k=0;k<4;++k){v[k].u=(k&1?120.0f:70.0f)/256.0f;v[k].v=(k&2?120.0f:70.0f)/256.0f;}
        if(lb_is_plain(&face))ExitProcess(798); /* as the piece of it beside */
        for(UINT k=0;k<4;++k)v[k].u=v[k].v=10.0f/256.0f;
        if(!lb_is_plain(&face))ExitProcess(799); /* not on a picture */
        face.slot=4;lb_page[4]=0;for(UINT k=0;k<4;++k)v[k].u=v[k].v=0;
        if(!lb_is_plain(&face))ExitProcess(799);
        lb_page[3]=keep_page;lb_page[4]=keep_page4;rt_scn_objs[0].verts=keep_verts;mat_rects=0;
        copy((BYTE *)&ship_page_source[3],(const BYTE *)&keep_source,sizeof(keep_source));
    }
    /* The light that shapes: what is lit stays about as it was, what is not goes darker, and a
     * road only where a shadow falls; of it, inside, as much as is said. */
    {
        static const char list[]="[nrace06] x\r\nform 1.2\r\ntint 0.4\r\ndim 0.3\r\nwithin 0.5\r\nindoors 0.25\r\nkey 2\r\nhung 0.5\r\n[nrace07] y\r\nsky 1 1 1\r\n";
        UINT n=0;while(list[n])++n;
        lb_parse(list,n);
        const LbTrack *k=lb_track+6,*keep=lb_now;
        if(rt_fabs(k->form-1.2f)>1e-4f || rt_fabs(k->tint-0.4f)>1e-4f || rt_fabs(k->dim-0.3f)>1e-4f || rt_fabs(k->within-0.5f)>1e-4f || rt_fabs(k->indoors-0.25f)>1e-4f || k->key!=2 || rt_fabs(k->hung-0.5f)>1e-4f)ExitProcess(714);
        if(lb_track[7].form || lb_track[7].key!=1 || lb_track[7].indoors!=1)ExitProcess(715);
        for(float x=0.01f;x<30;x*=1.7f)if(rt_fabs(lb_exp(lb_ln(x))/x-1)>0.03f)ExitProcess(716);
        /* Kept: a patch of four by two, from shade to light, in red light. */
        static LbTrack now;static BYTE page[16*4*4];LbPatch p;LmFace f;LbFormPatch of={&p,{0,1,2,3}};
        rt_zero(&p,sizeof(p));rt_zero(&f,sizeof(f));
        p.x=2;p.y=1;p.w=4;p.h=2;p.corners=4;f.w=4;f.h=2;f.corners=4;for(UINT c=0;c<4;++c)f.opens[c]=1;
        lb_kept_wide=16;lb_kept_high=4;lb_form_kept=page;lb_formed=2;
        static const BYTE lum[4]={40,100,128,200};
        for(UINT y=0;y<2;++y)for(UINT x=0;x<4;++x){BYTE *o=page+((1+y)*16+2+x)*4;o[2]=lum[x];o[1]=192;o[0]=96;}
        copy((BYTE *)&now,(const BYTE *)k,sizeof(now));lb_now=&now;now.tint=0;
        float shown[4],last=0;
        for(UINT x=0;x<4;++x){float c[3]={0.5f,0.5f,0.5f};lb_shape(&f,&of,x,0,1,c);shown[x]=c[0];if(c[0]<=last || c[1]!=c[0])ExitProcess(717);last=c[0];}
        if(shown[0]>0.18f || shown[3]<0.5f || shown[3]>0.58f || rt_fabs(shown[2]-0.5f*0.7408f)>0.02f)ExitProcess(718); /* deep, and never overbright */
        {float c[3]={0.5f,0.5f,0.5f};now.tint=1;lb_shape(&f,&of,2,0,1,c);now.tint=0;if(c[0]<1.4f*c[2])ExitProcess(719);}
        {float c[3]={0.5f,0.5f,0.5f};f.object=0xffff;lb_shape(&f,&of,2,0,1,c);f.object=0;if(rt_fabs(c[0]-0.5f)>0.01f)ExitProcess(720);} /* a road in even light */
        {float c[3]={0.5f,0.5f,0.5f};lb_shape(&f,&of,0,0,0,c);if(rt_fabs(c[0]-0.5f)>1e-4f)ExitProcess(721);} /* a lamp itself */
        {float c[3]={0.5f,0.5f,0.5f};for(UINT q=0;q<4;++q)f.opens[q]=0;lb_shape(&f,&of,0,0,1,c);if(c[0]<=shown[0]+0.05f || c[0]>=0.5f)ExitProcess(722);} /* inside: a quarter of it */
        lb_form_kept=0;lb_formed=0;lb_kept_wide=lb_kept_high=0;lb_now=keep;
        lb_sources=0;for(UINT i=0;i<SCENE_TRACK_SLOTS;++i){lb_track[i].listed=FALSE;lb_track[i].form=0;}
        lb_read=FALSE;
    }
    /* The light alone: nothing that shines on it. */
    {
        static const char yaml[]="defaults:\n  rt_track_metal: 1\n  rt_scene_metal: 1\n  rt_frosting: false\ntracks:\n  vostok_island:\n    rt_frosting: true\n    rt_track_metal: 0.5\n";
        UINT n=0;while(yaml[n])++n;
        if(!scene_light_parse_yaml(yaml,n) || scene_profiles[0].rt_track_metal || scene_profiles[0].rt_scene_metal || scene_profiles[7].rt_track_metal!=0.5f || scene_profiles[7].rt_scene_metal!=1)ExitProcess(545);
    }
    test_light_bars(image,wall,wv);
}
