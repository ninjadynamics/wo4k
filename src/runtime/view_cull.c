/* What the race's camera can see. The whole track is queued, every frame; what lies
 * wholly outside the view cannot show, so it is left out before it is copied, lit,
 * transformed and clipped. Tests are of spheres round things, a little generous. */
typedef struct ViewCull { float cam[16], x, xr, y, yr, water[4]; DWORD serial; BOOL valid, mirrors; } ViewCull; /* camera space: |x| <= z * x */
static ViewCull view_cull;
static BOOL view_cull_off; /* for the tests */
static BOOL water_plane(const float *cam,float *plane); /* track_puddles.c: in camera space */
static BOOL precise_transform(float *out,const BYTE *skeleton,UINT depth);
static float light_sqrt(float x);
static DWORD ui_present_serial;
static void view_cull_begin(const BYTE *camera) {
    view_cull.serial=ui_present_serial+1u;
    const float *view=(const float *)(game+0x8b210);
    view_cull.valid=FALSE;
    float vx=view[0]<0?-view[0]:view[0],vy=view[5]<0?-view[5]:view[5];
    if(view_cull_off || !camera || !*(DWORD *)(game+0x8c98c) || vx<1 || vy<1 || view[10]<1 || view[14]!=0 ||
       view[1]!=0 || view[2]!=0 || view[4]!=0 || view[6]!=0 || view[8]!=0 || view[9]!=0 || projection_x<0.05f)return;
    if(!precise_transform(view_cull.cam,camera,0))return;
    view_cull.x=view[10]/(2*vx*projection_x)*1.04f;
    view_cull.y=view[10]/(2*vy)*1.04f;
    view_cull.xr=light_sqrt(1+view_cull.x*view_cull.x);
    view_cull.yr=light_sqrt(1+view_cull.y*view_cull.y);
    view_cull.mirrors=water_plane(view_cull.cam,view_cull.water);
    view_cull.valid=TRUE;
}
/* For what may be drawn before the track is. */
static void view_cull_now(void) {if(view_cull.serial!=ui_present_serial+1u)view_cull_begin(refresh_camera());}
/* A sphere in camera space (units of 4096), and a hand's breadth: TRUE when it cannot show. */
static BOOL view_misses(float x,float y,float z,float r) {
    if(!view_cull.valid)return FALSE;
    r=r*1.02f+0.05f;
    float ax=x<0?-x:x,ay=y<0?-y:y;
    if(!(z < -r || ax-view_cull.x*z>r*view_cull.xr || ay-view_cull.y*z>r*view_cull.yr))return FALSE;
    if(!view_cull.mirrors)return TRUE;
    /* In the water, which shows what is over the view. */
    const float *w=view_cull.water;
    float k=2*(x*w[0]+y*w[1]+z*w[2]+w[3]);
    x-=k*w[0];y-=k*w[1];z-=k*w[2];
    if(x<0)x=-x;
    if(y<0)y=-y;
    return z < -r || x-view_cull.x*z>r*view_cull.xr || y-view_cull.y*z>r*view_cull.yr;
}
/* The same for a place in the world (game units, Y down). */
static BOOL view_misses_world(const float *at,float r) {
    const float *m=view_cull.cam;
    float p[3]={at[0]*(1.0f/4096),at[1]*(1.0f/4096),at[2]*(1.0f/4096)};
    return view_misses(p[0]*m[0]+p[1]*m[4]+p[2]*m[8]+m[12],p[0]*m[1]+p[1]*m[5]+p[2]*m[9]+m[13],
                       p[0]*m[2]+p[1]*m[6]+p[2]*m[10]+m[14],r*(1.0f/4096));
}

/* --- Models --- the sphere round a queued model's points and sprites, kept by model. */
typedef struct ModelBounds { const void *verts,*sprites; UINT count,sprite_count; float at[3],r; } ModelBounds;
static ModelBounds model_bounds[1024];
static void view_cull_forget(void) {for(UINT i=0;i<1024;++i)model_bounds[i].verts=model_bounds[i].sprites=0;}
static const ModelBounds *view_bounds(const BYTE *entry) {
    const float *v=*(const float *const *)(entry+0x48); /* eight to a vertex */
    const BYTE *sprites=*(const BYTE *const *)(entry+0x44);
    UINT count=*(const UINT *)(entry+0x4c),n=*(const UINT *)(entry+0x40);
    if(!sprites)n=0;
    if(!v)count=0;
    if((!count && !n) || n>4096 || count>65535)return 0;
    UINT h=(((UINT)(UINT_PTR)v>>5)^((UINT)(UINT_PTR)sprites>>4)*31u)*2654435761u>>22;
    ModelBounds *b=0;
    for(UINT i=0;i<8;++i) {
        ModelBounds *e=model_bounds+((h+i)&1023);
        if((e->verts || e->sprites) && e->verts==v && e->sprites==sprites && e->count==count && e->sprite_count==n)return e;
        if(!b && !e->verts && !e->sprites)b=e;
    }
    if(!b)b=model_bounds+h;
    float lo[3]={1e9f,1e9f,1e9f},hi[3]={-1e9f,-1e9f,-1e9f},wide=0;
    for(UINT i=0;i<count;++i)for(UINT q=0;q<3;++q) {
        float x=v[i*8+q];
        if(x<lo[q])lo[q]=x;
        if(x>hi[q])hi[q]=x;
    }
    for(UINT i=0;i<n;++i) {
        const SHORT *s=(const SHORT *)(sprites+i*32);
        float width=(float)s[8]*(float)s[10]*(4.0f/256/4096),height=(float)s[9]*(float)s[11]*(1.0f/256/4096);
        if(width<0)width=-width;
        if(height<0)height=-height;
        if(width+height>wide)wide=width+height;
        for(UINT q=0;q<3;++q) {
            float x=(float)s[q]*(1.0f/4096);
            if(x<lo[q])lo[q]=x;
            if(x>hi[q])hi[q]=x;
        }
    }
    float r=0;
    for(UINT q=0;q<3;++q){b->at[q]=0.5f*(lo[q]+hi[q]);r+=(hi[q]-lo[q])*(hi[q]-lo[q])*0.25f;}
    b->verts=v;b->sprites=sprites;b->count=count;b->sprite_count=n;
    b->r=light_sqrt(r)+wide;
    return b;
}
/* Is a queued model, at its queued matrix, wholly out of view? `wide`: were it so many times as large. */
static BOOL view_misses_entry_by(const BYTE *entry,float wide) {
    if(!view_cull.valid)return FALSE;
    const ModelBounds *b=view_bounds(entry);
    if(!b)return FALSE;
    const float *m=(const float *)entry;
    float scale=0;
    for(UINT row=0;row<3;++row) {
        float s=m[row*4]*m[row*4]+m[row*4+1]*m[row*4+1]+m[row*4+2]*m[row*4+2];
        if(s>scale)scale=s;
    }
    return view_misses(b->at[0]*m[0]+b->at[1]*m[4]+b->at[2]*m[8]+m[12],b->at[0]*m[1]+b->at[1]*m[5]+b->at[2]*m[9]+m[13],
                       b->at[0]*m[2]+b->at[1]*m[6]+b->at[2]*m[10]+m[14],b->r*light_sqrt(scale)*1.01f*wide);
}
static BOOL view_misses_entry(const BYTE *entry) {return view_misses_entry_by(entry,1);}

/* --- Track sections --- */
#define VIEW_SECTIONS 1024u
static struct { const BYTE *track,*sections; UINT count; } view_track;
static float view_section[VIEW_SECTIONS][4]; /* centre and radius, as the game has them */
static BYTE view_section_drawn[VIEW_SECTIONS];
static void view_track_begin(const BYTE *track) {
    const BYTE *sections=*(const BYTE *const *)(track+0x14),*faces=*(const BYTE *const *)(track+0x10);
    const LONG *points=*(const LONG *const *)(track+0xc);
    UINT count=*(const UINT *)(track+8),vertices=*(const UINT *)track,face_count=*(const UINT *)(track+4);
    if(view_track.track==track && view_track.sections==sections && view_track.count==count)return;
    view_track.track=track;view_track.sections=sections;view_track.count=count;
    for(UINT i=0;i<VIEW_SECTIONS;++i){view_section[i][3]=-1;view_section_drawn[i]=0;}
    if(!sections || !faces || !points || count>VIEW_SECTIONS)return;
    for(UINT s=0;s<count;++s) {
        UINT first=*(const WORD *)(sections+s*156+0x8e),n=*(const WORD *)(sections+s*156+0x90);
        float lo[3]={1e9f,1e9f,1e9f},hi[3]={-1e9f,-1e9f,-1e9f},r=0;
        BOOL ok=n && first+n<=face_count;
        for(UINT f=first;ok && f<first+n;++f)for(UINT k=0;k<4;++k) {
            UINT v=((const WORD *)(faces+f*20))[k];
            if(v>=vertices){ok=FALSE;break;}
            for(UINT q=0;q<3;++q) {
                float x=(float)points[v*4+q];
                if(x<lo[q])lo[q]=x;
                if(x>hi[q])hi[q]=x;
            }
        }
        if(!ok)continue;
        for(UINT q=0;q<3;++q){view_section[s][q]=0.5f*(lo[q]+hi[q]);r+=(hi[q]-lo[q])*(hi[q]-lo[q])*0.25f;}
        view_section[s][3]=light_sqrt(r);
    }
}
/* Every section is drawn a few times first: what the ships mirror is read off its tiles then. */
static BOOL view_misses_section(UINT s) {
    if(!view_cull.valid || s>=VIEW_SECTIONS || view_section[s][3]<0)return FALSE;
    if(view_section_drawn[s]<4){++view_section_drawn[s];return FALSE;}
    return view_misses_world(view_section[s],view_section[s][3]+300.0f);
}
