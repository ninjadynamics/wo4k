/* Included by test_render_init.c: faces that meet are lit as one where they bend into each other,
 * wherever their corners lie, and a face is lit for the side that is seen. */
static void test_light_meet(void){
    static LmFace faces[5];
    static RtVec3 road[4];
    LmFace *keep=lm_faces;UINT keep_count=lm_face_count,keep_roads=rt_road_count,keep_wide=rt_wide_count;RtVec3 *keep_road=rt_road_ctrs;
    float keep_round=lm_round;
    lm_faces=faces;
    /* Two that share an edge, but for 3 units: on either side of a grid's line, and of the world's middle. */
    for(int shift=-20;shift<=20;++shift){
        float o=(float)shift;
        const float a[4][3]={{o,0,0},{1000,0,0},{o,0,1000},{0,0,0}},b[4][3]={{o-1.7f,1.7f,-1.7f},{o,0,1000},{-1000,0,o},{0,0,0}};
        light_face_of(faces,a,3);light_face_of(faces+1,b,3);lm_face_count=2;
        if(!lm_meet())ExitProcess(895);
        if(lm_spot[0]!=lm_spot[4] || lm_spot[2]!=lm_spot[5] || lm_spot[1]==lm_spot[4] || lm_spot[0]==lm_spot[2])ExitProcess(896);
        UINT n=0;for(int j=lm_head[lm_spot[4]];j>=0;j=lm_next[j])++n;
        VirtualFree(lm_head,0,MEM_RELEASE);
        if(n!=2)ExitProcess(896);
        faces[1].p[0].x-=8;
        if(!lm_meet())ExitProcess(895);
        if(lm_spot[0]==lm_spot[4])ExitProcess(897); /* that far apart they are two places */
        VirtualFree(lm_head,0,MEM_RELEASE);
    }
    /* Three in a row, each sixty degrees from the next: round, they are one at their corner, and
     * the first and the last too. With one that looks back they end where it is sharpest. */
    {
        static const float turn[5][2]={{0,1},{0.866f,0.5f},{0.866f,-0.5f},{-0.5f,-0.866f},{0,0}};
        const BYTE natural[5]={1,1,1,1,1};BYTE with[LM_MEET];RtVec3 sum[4];
        const UINT at[4]={0,1,2,3};
        lm_round=1;
        for(UINT i=0;i<4;++i){rt_zero(faces+i,sizeof(LmFace));faces[i].n=rv3(turn[i][0],turn[i][1],0);faces[i].rough=1;}
        for(UINT i=0;i<3;++i)if(lm_bends(i,at,3,natural,with,sum+i)!=3)ExitProcess(898);
        if(rv3_dot(sum[0],sum[2])<0.9999f || rv3_dot(sum[0],sum[1])<0.9999f)ExitProcess(899);
        for(UINT i=0;i<4;++i)lm_bends(i,at,4,natural,with,sum+i);
        for(UINT i=0;i<4;++i)if(rv3_dot(sum[i],faces[i].n)<0.14f)ExitProcess(900);
        for(UINT i=0;i<4;++i)for(UINT j=0;j<4;++j){ /* whoever is with one is with all of it */
            lm_bends(i,at,4,natural,with,sum);BOOL in=with[j];
            lm_bends(j,at,4,natural,with,sum+1);
            if(in!=with[i] || (in && rv3_dot(sum[0],sum[1])<0.9999f))ExitProcess(901);
        }
        lm_round=0; /* a box's walls keep their edges */
        if(lm_bends(0,at,3,natural,with,sum)!=1)ExitProcess(902);
    }
    /* A corner half along another's edge, which has no corner there, bends as the edge does. */
    {
        const float a[4][3]={{0,0,0},{2000,0,0},{0,0,2000},{0,0,0}},b[4][3]={{500,3,-2},{1000,0,-900},{0,0,0},{0,0,0}},w[4][3]={{500,0,0},{500,900,0},{900,900,0},{0,0,0}};
        const BYTE natural[3]={1,1,1},built[3]={1,0,0};
        light_face_of(faces,a,3);light_face_of(faces+1,b,3);light_face_of(faces+2,w,3);
        faces[0].n=faces[1].n=rv3(0,1,0);faces[2].n=rv3(0,0,-1);
        for(UINT i=0;i<3;++i)for(UINT k=0;k<3;++k)faces[i].cn[k]=faces[i].n;
        faces[0].cn[0]=rv3_norm(rv3(0.5f,1,0));faces[0].lift[0]=400;faces[0].opens[1]=1;
        lm_face_count=3;
        if(!lm_meet())ExitProcess(895);
        if(lm_tees(built)!=0)ExitProcess(912);
        if(!lm_tees(natural))ExitProcess(913);
        VirtualFree(lm_head,0,MEM_RELEASE);
        RtVec3 want=rv3_norm(rv3_add(rv3_mul(faces[0].cn[0],0.75f),rv3_mul(faces[0].cn[1],0.25f)));
        if(rv3_dot(faces[1].cn[0],want)<0.9999f || rt_fabs(faces[1].lift[0]-300)>1 || rt_fabs(faces[1].opens[0]-0.25f)>0.01f)ExitProcess(914);
        if(faces[1].cn[1].y<0.9999f || faces[1].cn[2].y<0.9999f || faces[2].cn[0].z>-0.9999f)ExitProcess(915); /* its others, and a wall that stands there, do not */
    }
    /* Along a common edge both faces of a round thing are lit from one place. */
    {
        const float a[4][3]={{0,0,0},{2000,0,0},{0,0,2000},{0,0,0}},b[4][3]={{2000,-900,2000},{0,0,2000},{2000,0,0},{0,0,0}};
        RtVec3 up=rv3_norm(rv3(0.25f,1,0.25f)),p,q,n,m;float c[3];
        light_face_of(faces,a,3);light_face_of(faces+1,b,3);
        for(UINT i=0;i<2;++i){faces[i].round=1;faces[i].object=0;faces[i].w=faces[i].h=9;if(faces[i].n.y<0)faces[i].n=rv3_mul(faces[i].n,-1);for(UINT k=0;k<3;++k)faces[i].cn[k]=up;}
        faces[0].cn[0]=rv3(0,1,0);faces[1].cn[0]=rv3_norm(rv3(1,1,1));
        for(UINT k=0;k<=8;++k){
            lb_texel_at(faces,8-k,k,&p,&n,c);lb_texel_at(faces+1,k,8-k,&q,&m,c);
            RtVec3 d=rv3_sub(p,q);
            if(rv3_dot(d,d)>60.0f*60.0f)ExitProcess(903); /* (each draws in from its edge a little) */
            if(rv3_dot(n,m)<0.9999f)ExitProcess(904);
        }
    }
    /* Sixteen ways to begin a texel's rays, no two alike, and the same for any face. */
    for(UINT k=0;k<16;++k){
        float u,v,w,x;
        lb_jitter(1,k&3,k>>2,&u,&v);
        if(u<0 || u>=1 || v<0 || v>=1)ExitProcess(905);
        lb_jitter(1,(k&3)+8,(k>>2)+4,&w,&x);if(u!=w || v!=x)ExitProcess(905);
        for(UINT j=0;j<k;++j){lb_jitter(1,j&3,j>>2,&w,&x);if(rt_fabs(u-w)<0.06f)ExitProcess(906);}
    }
    /* A road bends from piece to piece, and is one where they meet; its wall is another's. */
    {
        const float a[4][3]={{0,0,0},{1000,0,0},{0,0,1000},{1000,0,1000}},b[4][3]={{0,0,1000},{1000,0,1000},{0,170,2000},{1000,170,2000}},w[4][3]={{0,0,0},{0,1000,0},{0,0,1000},{0,1000,1000}};
        light_face_of(faces,a,4);light_face_of(faces+1,b,4);light_face_of(faces+2,w,4);
        faces[0].n=rv3(0,1,0);faces[1].n=rv3_norm(rv3(0,1,-0.17f));faces[2].n=rv3(1,0,0);
        for(UINT i=0;i<3;++i)faces[i].object=0xffff;
        lm_face_count=3;
        lb_road_bends();
        if(rv3_dot(faces[0].cn[2],faces[1].cn[0])<0.99999f || rv3_dot(faces[0].cn[3],faces[1].cn[1])<0.99999f || rv3_dot(faces[0].cn[2],faces[0].n)>0.9999f)ExitProcess(907);
        if(rv3_dot(faces[0].cn[0],faces[0].n)<0.99999f || rv3_dot(faces[1].cn[3],faces[1].n)<0.99999f || rv3_dot(faces[2].cn[2],faces[2].n)<0.99999f)ExitProcess(908);
    }
    /* Seen from below alone it is lit for that, whatever its fellows are seen from. */
    {
        const float a[4][3]={{-500,0,-500},{500,0,-500},{-500,0,500},{500,0,500}};
        float now[1]={1};
        light_face_of(faces,a,4);faces[0].n=rv3(0,1,0);faces[0].side=-0.5f;
        rt_wide_count=0;rt_road_ctrs=road;rt_road_count=4;
        for(UINT i=0;i<4;++i)road[i]=rv3(1000.0f*(float)i,-3000,0);
        lm_face_sure(0,now);if(now[0]>=0)ExitProcess(909);
        now[0]=-1;faces[0].side=-0.5f;lm_face_sure(0,now);if(now[0]!=-1)ExitProcess(910); /* that was known */
        road[0].y=road[1].y=2500; /* from either side: its fellows decide */
        now[0]=1;faces[0].side=-0.1f;lm_face_sure(0,now);if(now[0]!=1)ExitProcess(911);
    }
    /* A start that would be on a wall's other side stays on its own: none here, and nothing is in the way. */
    {
        RtVec3 from=rv3(0,1,0),to=rv3(0,40,0),got=lb_clear(from,to);
        rt_wide_count=0;
        if(got.y!=40 || LB_SKIP>2.0f)ExitProcess(948);
    }
    /* A cave without lamps is one that has none left, and is shut; corner by corner. */
    {
        const LbTrack *was=lb_now;static LbTrack here;UINT lights=lb_lights,first_of=lb_first;LbLight keep_light[3];
        const float a[4][3]={{-500,0,-500},{500,0,-500},{-500,0,500},{500,0,500}};
        float at[4];BYTE in[3]={0,1,1},lit[3];
        light_face_of(faces,a,4);for(UINT k=0;k<4;++k)faces[0].opens[k]=0;
        rt_zero(&here,sizeof(here));lb_now=&here;lb_lights=lb_first=0;
        if(lb_cave(faces,at) || at[0])ExitProcess(949);
        here.photo=1;if(lb_cave(faces,at)<0.999f || at[3]<0.999f)ExitProcess(950);
        faces[0].opens[0]=0.5f;if(lb_cave(faces,at)<0.999f || at[0] || at[1]<0.999f)ExitProcess(951);
        faces[0].opens[0]=0;
        if(lb_light){
            for(UINT k=0;k<3;++k)keep_light[k]=lb_light[k];
            lb_lights=lb_first=1;lb_light[0].at=rv3(3000,0,0);if(lb_cave(faces,at))ExitProcess(952);
            lb_light[0].at=rv3(12000,0,0);if(lb_cave(faces,at)<0.999f)ExitProcess(952);
            /* From a lamp that is drawn to the next, and on; not through the open. */
            lb_lights=3;lb_light[0].at=rv3(0,0,0);lb_light[1].at=rv3(4000,0,0);lb_light[2].at=rv3(8000,0,0);
            lb_lamps_lit(in,lit);if(!lit[0] || !lit[1] || !lit[2])ExitProcess(953);
            in[1]=0;lb_lamps_lit(in,lit);if(lit[1] || lit[2])ExitProcess(954);
            in[1]=1;lb_light[2].at=rv3(9500,0,0);lb_lamps_lit(in,lit);if(!lit[1] || lit[2])ExitProcess(955);
            lb_first=0;lb_lamps_lit(in,lit);if(lit[0] || lit[1])ExitProcess(956);
            for(UINT k=0;k<3;++k)lb_light[k]=keep_light[k];
        }
        lb_now=was;lb_lights=lights;lb_first=first_of;
    }
    lm_faces=keep;lm_face_count=keep_count;rt_road_count=keep_roads;rt_wide_count=keep_wide;rt_road_ctrs=keep_road;lm_round=keep_round;
}
