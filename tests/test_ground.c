/* Included by test_render_init.c: what nature made is lit as one round thing, whatever its faces
 * are, and nothing of its light ends at an edge. */
static void test_ground(void){
    static LmFace faces[3];
    static GroundPoint points[512];
    static int cells[GROUND_CELLS];
    static float value[3*24*24*GROUND_NODE],reach[12],level[24];
    static UINT first[3];static BYTE size[6];
    LmFace *keep=lm_faces;UINT keep_count=lm_face_count;
    float out[GROUND_NODE],other[GROUND_NODE];
    /* A roof: two slopes, that meet along x = 0; under it a floor that looks down. */
    const float a[4][3]={{0,0,-1500},{0,0,1500},{1500,-750,-1500},{1500,-750,1500}},b[4][3]={{0,0,1500},{0,0,-1500},{-1500,-750,1500},{-1500,-750,-1500}},c[4][3]={{-1500,-900,-1500},{1500,-900,-1500},{-1500,-900,1500},{1500,-900,1500}};
    lm_faces=faces;lm_face_count=3;
    light_face_of(faces,a,4);light_face_of(faces+1,b,4);light_face_of(faces+2,c,4);
    for(UINT i=0;i<3;++i){faces[i].round=1;faces[i].object=0;faces[i].w=13;faces[i].h=13;if((i<2)!=(faces[i].n.y>0))faces[i].n=rv3_mul(faces[i].n,-1);for(UINT k=0;k<4;++k)faces[i].cn[k]=i<2?rv3(0,1,0):faces[i].n;}
    if(ground_steps(faces[0].p[0],faces[0].p[1],faces[0].p[2],400.0f)!=8u || ground_steps(rv3(0,0,0),rv3(10,0,0),rv3(0,10,0),2000.0f)!=1u)ExitProcess(957);
    ground_point=points;ground_cell=cells;ground_points=0;
    for(UINT i=0;i<GROUND_CELLS;++i)cells[i]=-1;
    for(UINT i=0;i<3;++i){
        UINT n=ground_sample(faces+i,1800.0f,1.0f,1.0f,0);
        if(!n || ground_points+n>512u)ExitProcess(958);
        if(ground_sample(faces+i,1800.0f,i==0?1.4f:1.0f,i==0?1.77f:1.17f,points+ground_points)!=n)ExitProcess(958);
        float all=0;for(UINT k=0;k<n;++k)all+=points[ground_points+k].area;
        RtVec3 x=rv3_cross(rv3_sub(faces[i].p[1],faces[i].p[0]),rv3_sub(faces[i].p[2],faces[i].p[0]));
        if(rt_fabs(all/light_sqrt(rv3_dot(x,x))-1.0f)>0.01f)ExitProcess(959); /* the points are the face */
        ground_points+=n;
    }
    for(UINT i=0;i<ground_points;++i){UINT k=ground_at(ground_floor(points[i].at.x/GROUND_REACH),ground_floor(points[i].at.y/GROUND_REACH),ground_floor(points[i].at.z/GROUND_REACH));points[i].next=cells[k];cells[k]=(int)i;}
    /* At the ridge it faces up, for both; away from it, what the slope does; from below, down. */
    ground_about(rv3(0,0,0),rv3(0,1,0),1800.0f,out);
    if(rt_fabs(out[0])>0.02f || out[1]<0.99f)ExitProcess(960);
    if(out[3]<1.15f || out[3]>1.25f)ExitProcess(961);              /* the light of two pictures, halfway */
    if(out[4]<1.20f || out[4]>1.40f)ExitProcess(962);              /* and of their most, nearer the lesser */
    ground_about(rv3(1300,-650,0),rv3(0.44f,0.89f,0),900.0f,out);
    if(out[0]<0.40f || rt_fabs(out[0]-0.447f)>0.05f)ExitProcess(963);
    if(rt_fabs(out[4]-1.77f)>0.03f)ExitProcess(964);
    ground_about(rv3(0,-900,0),rv3(0,-1,0),1800.0f,other);
    if(other[1]>-0.99f || rt_fabs(other[4]-1.17f)>0.03f)ExitProcess(965); /* of what looks the other way, nothing */
    /* By its nodes, along the edge that two faces share: the same from both. */
    ground_first=first;ground_value=value;ground_reach=reach;ground_size=size;
    for(UINT i=0;i<3;++i){first[i]=i*24u*24u;size[i*2]=size[i*2+1]=9;for(UINT k=0;k<4;++k)reach[i*4+k]=1800.0f;}
    ground_face(0,0);ground_face(1,0);
    for(UINT k=0;k<=12;++k){
        float p[GROUND_NODE],q[GROUND_NODE];
        ground_texel(faces,k,0,p);ground_texel(faces+1,12u-k,0,q);
        for(UINT j=0;j<GROUND_NODE;++j)if(rt_fabs(p[j]-q[j])>0.02f)ExitProcess(966);
        RtVec3 n;
        if(!ground_normal(faces,k,0,&n) || rt_fabs(rv3_dot(n,n)-1.0f)>0.01f)ExitProcess(967);
    }
    faces[2].round=0;first[2]=0xffffffffu;if(ground_normal(faces+2,0,0,&(RtVec3){0,0,0}))ExitProcess(968); /* what is none has none */
    /* Levelled at a corner as far as it says, and not at all at the far ones. */
    ground_level=level;
    for(UINT i=0;i<24;++i)level[i]=1.0f;
    level[0]=0.8f;
    if(rt_fabs(ground_levelled(faces,0,0)-0.8f)>0.001f || rt_fabs(ground_levelled(faces,1,1)-1.0f)>0.001f || ground_levelled(faces,0.5f,0)<0.85f || ground_levelled(faces,0.5f,0)>0.95f)ExitProcess(969);
    if(ground_levelled(faces+2,0,0)!=1.0f)ExitProcess(970);
    ground_point=0;ground_cell=0;ground_first=0;ground_value=0;ground_reach=0;ground_size=0;ground_level=0;ground_points=0;
    lm_faces=keep;lm_face_count=keep_count;
    /* A corner's light past full is added, and the two come to what it is; that does not glow. */
    {
        static const float lit[3][3]={{0.5f,0.8f,1.0f},{1.7f,1.6f,1.2f},{2.6f,0.2f,1.0f}};
        for(UINT i=0;i<3;++i){
            DWORD full,past;
            lb_split(lit[i],&full,&past);
            for(UINT q=0;q<3;++q){
                float f=(float)(full>>(16-q*8)&255u)/255.0f,g=(float)(past>>(16-q*8)&255u)/255.0f,want=lit[i][q]>2.0f?2.0f:lit[i][q];
                if(rt_fabs(f+g-want)>0.005f || (lit[i][q]<=1.0f && g>0))ExitProcess(971);
            }
        }
        if(tag_kind(SCENE_PAST_TAG)!=tag_kind(PS1_ADD_VERTEX_TAG) || SCENE_PAST_TAG==PS1_ADD_VERTEX_TAG)ExitProcess(972);
        UINT keep_past=lb_pasts;int before=*(int *)(game+0x53f19c);
        lb_pasts=0;lb_past_draw(0,0);if(*(int *)(game+0x53f19c)!=before)ExitProcess(973); /* with none, none is queued */
        lb_past_forget();if(lb_pasts || lb_past_tris)ExitProcess(974);
        lb_pasts=keep_past;
    }
}
