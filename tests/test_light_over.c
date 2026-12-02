/* Included by test_render_init.c: a round thing's flat face does not stand in its own sun. */
static void test_light_over(void){
    static LmFace f;
    const float p[4][3]={{0,0,0},{4000,0,0},{0,0,4000},{0,0,0}};
    RtVec3 was=rt_ctx.sun_dir,at=rv3(1000,2,1000),n=rv3(0,1,0);
    light_face_of(&f,p,3);f.n=rv3(0,1,0);
    rt_ctx.sun_dir=rv3_norm(rv3(1,-0.13f,0)); /* below its plane by seven degrees */
    float b=lm_bulge(&f);
    if(b<840 || b>855 || b/0.13f<3000)ExitProcess(889); /* 0.3 of a face of 8,000,000: a ray is past it before it is down to it */
    rt_ctx.sun_dir=rv3_norm(rv3(1,0.6f,0));
    if(lm_bulge(&f))ExitProcess(890); /* it faces the sun: what touches it throws its shadow on it */
    rt_ctx.sun_dir=rv3_norm(rv3(1,0.15f,0));b=lm_bulge(&f);
    if(b<300 || b>600)ExitProcess(891); /* by and by */
    f.p[1]=rv3(400000,0,0);rt_ctx.sun_dir=rv3_norm(rv3(1,-0.13f,0));
    if(lm_bulge(&f)>1501)ExitProcess(892);
    /* Over a texel as over its corners, and not over a flat thing's. */
    f.lift[0]=800;f.lift[1]=0;f.lift[2]=400;
    RtVec3 o=lb_over(&f,0,0,at,n);if(o.y!=at.y)ExitProcess(893);
    f.round=1;
    o=lb_over(&f,0,0,at,n);if(o.y-at.y<799 || o.y-at.y>801)ExitProcess(893);
    o=lb_over(&f,8,0,at,n);if(o.y-at.y>1)ExitProcess(893);
    o=lb_over(&f,0,6,at,n);if(o.y-at.y<399 || o.y-at.y>401)ExitProcess(894);
    o=lb_over(&f,4,0,at,n);if(o.y-at.y<399 || o.y-at.y>401)ExitProcess(894);
    rt_ctx.sun_dir=was;
}
