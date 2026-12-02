/* Included by test_render_init.c: the free camera begins where the game's is, flies and turns
 * smoothly, gives the game no time meanwhile, and leaves everything as it was. */
static BOOL free_near(const float *a,const float *b,UINT n,float by){for(UINT i=0;i<n;++i)if(a[i]-b[i]>by || b[i]-a[i]>by)return FALSE;return TRUE;}
static void test_free_camera(BYTE *image){
    static BYTE camera[128],root[128],saved[128],saved_root[128];
    BOOL was_active=refresh_active,was_race=refresh_race,was_pose=refresh_pose_valid,was_rotations=rotations_active;
    DWORD was_view=*(DWORD *)(image+0x8c98c),was_paused=*(DWORD *)(image+0x89cb0),was_key=*(DWORD *)(image+0x65c370);
    BYTE *was_camera=*(BYTE **)(image+0x517bf0);void **was_device=*(void ***)(image+0x518e78);float was_alpha=refresh_alpha;
    float was_previous[3],was_current[3];for(UINT i=0;i<3;++i){was_previous[i]=camera_previous[i];was_current[i]=camera_current[i];}
    refresh_active=refresh_race=refresh_pose_valid=TRUE;rotations_active=FALSE;refresh_alpha=0.5f;*(void ***)(image+0x518e78)=0;
    *(DWORD *)(image+0x8c98c)=1;*(DWORD *)(image+0x89cb0)=0;*(BYTE **)(image+0x517bf0)=camera;
    for(UINT i=0;i<12;++i)((DWORD *)(image+0x65c370))[i]=0x10+i;
    rt_zero(camera,sizeof(camera));rt_zero(root,sizeof(root));
    ((SHORT *)camera)[0]=((SHORT *)camera)[4]=((SHORT *)camera)[8]=4096;
    *(BYTE **)(camera+0x44)=root;
    /* Looking 40 degrees round and 10 down, leaning by 6. */
    FreeCamera was;rt_zero(&was,sizeof(was));was.mirror[0]=was.mirror[1]=1;was.yaw=0.698f;was.pitch=0.1745f;was.roll=0.105f;free_camera_axes(&was);
    for(UINT i=0;i<9;++i)((SHORT *)root)[i]=(SHORT)motion_round(was.axes[i]*4096);
    const float from[3]={-53795,275,-30790};
    for(UINT i=0;i<3;++i){((LONG *)(camera+0x14))[i]=(LONG)-from[i];camera_previous[i]=-from[i]-100;camera_current[i]=-from[i]+100;}
    copy(saved,camera,128);copy(saved_root,root,128);
    float before[16],after[16];
    if(!free_camera_possible())ExitProcess(858);
    *(DWORD *)(image+0x65c370+20)=0x0f;if(free_camera_possible())ExitProcess(859); /* the player's own key */
    *(DWORD *)(image+0x65c370+20)=0x15;
    *(DWORD *)(image+0x89cb0)=1;if(free_camera_possible())ExitProcess(860); /* paused */
    *(DWORD *)(image+0x89cb0)=0;
    if(!precise_transform(before,camera,0))ExitProcess(861);
    free_mouse_window=(HWND)1; /* (no thread in the test) */
    free_camera.speed=0;free_camera_begin();
    if(!free_camera_on || free_camera.speed!=FREE_SPEED)ExitProcess(862);
    free_camera_put();
    if(!precise_transform(after,camera,0) || !free_near(before,after,12,0.0006f) || !free_near(before+12,after+12,3,0.006f))ExitProcess(863); /* the same view */
    /* Upright after a second, still looking the same way, and nowhere else. */
    const LONG still[3]={0,0,0};
    for(UINT i=0;i<60;++i)free_camera_step(&free_camera,1.0f/60,0,0,0,1,still);
    if(free_camera.roll>0.01f || free_camera.roll<-0.01f || !free_near(free_camera.at,from,3,0.5f) ||
       !free_near(&free_camera.yaw,&was.yaw,1,0.002f) || !free_near(&free_camera.pitch,&was.pitch,1,0.002f))ExitProcess(864);
    /* Ahead: up to speed within a third of a second, and as fast to a stop. */
    for(UINT i=0;i<20;++i)free_camera_step(&free_camera,1.0f/60,1,0,0,1,still);
    float along=0;for(UINT i=0;i<3;++i)along+=free_camera.velocity[i]*free_camera.axes[6+i];
    if(along<FREE_SPEED*0.97f || along>FREE_SPEED*1.001f)ExitProcess(865);
    for(UINT i=0;i<30;++i)free_camera_step(&free_camera,1.0f/60,0,0,0,1,still);
    along=0;for(UINT i=0;i<3;++i)along+=free_camera.velocity[i]*free_camera.axes[6+i];
    if(along>FREE_SPEED*0.002f)ExitProcess(866);
    /* Up is up (Y is down), right is the right of the picture. */
    float y=free_camera.at[1];for(UINT i=0;i<10;++i)free_camera_step(&free_camera,1.0f/60,0,0,1,1,still);
    if(free_camera.at[1]>=y)ExitProcess(867);
    for(UINT i=0;i<60;++i)free_camera_step(&free_camera,1.0f/60,0,0,0,1,still);
    for(UINT i=0;i<10;++i)free_camera_step(&free_camera,1.0f/60,0,1,0,1,still);
    float aside=0;for(UINT i=0;i<3;++i)aside+=free_camera.velocity[i]*free_camera.axes[i];
    if(aside<FREE_SPEED*0.9f)ExitProcess(868);
    /* The mouse: not at once, and all of it within a fifth of a second; the same at any rate. */
    float yaw=free_camera.yaw;const LONG moved[3]={100,-50,0};
    free_camera_step(&free_camera,1.0f/165,0,0,0,1,moved);
    float first=free_camera.yaw-yaw;
    if(first<100*FREE_LOOK*0.1f || first>100*FREE_LOOK*0.3f)ExitProcess(869);
    for(UINT i=0;i<33;++i)free_camera_step(&free_camera,1.0f/165,0,0,0,1,still);
    if(free_camera.yaw-yaw<100*FREE_LOOK*0.99f || free_camera.yaw-yaw>100*FREE_LOOK*1.001f || free_camera.pitch>was.pitch-50*FREE_LOOK*0.98f)ExitProcess(870);
    const LONG lots[3]={0,100000,0};free_camera_step(&free_camera,0.1f,0,0,0,1,lots);
    if(free_camera.pitch_to>1.56f)ExitProcess(871);
    const LONG notch[3]={0,0,240};free_camera_step(&free_camera,0.01f,0,0,0,1,notch);
    if(free_camera.speed<FREE_SPEED*1.55f || free_camera.speed>FREE_SPEED*1.57f)ExitProcess(872);
    /* Its matrices: in full precision, the track's made up for whole units. */
    free_camera.at[0]=-1000.25f;free_camera.at[1]=20.4f;free_camera.at[2]=77.1f;free_camera_put();
    float plain[16]={0},road[16]={0};
    if(!free_camera_matrix(plain,root,FALSE) || !free_camera_matrix(road,root,TRUE) || !free_camera_matrix(plain,camera,FALSE) ||
       free_camera_matrix(plain,root+64,FALSE))ExitProcess(873);
    float off=0;for(UINT i=0;i<3;++i)off+=road[12+i]*road[12+i]*4096*4096;
    if(off<0.2f || off>0.75f || plain[12]!=0 || !free_near(road,plain,3,0))ExitProcess(874);
    if(!precise_transform(after,camera,0))ExitProcess(875);
    /* The place itself is in the middle of the picture. */
    float eye[3];for(UINT k=0;k<3;++k)eye[k]=(free_camera.at[0]*after[k]+free_camera.at[1]*after[4+k]+free_camera.at[2]*after[8+k])/4096+after[12+k];
    const float nought[3]={0,0,0};if(!free_near(eye,nought,3,0.0005f))ExitProcess(876);
    /* Back, to the last bit (but for being looked at anew). */
    free_camera_end();
    *(WORD *)(camera+0x40)=*(WORD *)(saved+0x40);*(WORD *)(root+0x40)=*(WORD *)(saved_root+0x40);
    if(free_camera_on || !equal(camera,saved,128) || !equal(root,saved_root,128) || camera_previous[0]!=-from[0]-100 || camera_current[2]!=-from[2]+100)ExitProcess(877);
    if(free_camera_matrix(plain,root,FALSE))ExitProcess(878);
    int heading,pitch;free_camera.yaw=-0.5236f;free_camera.pitch=-0.35f;free_camera_look(&heading,&pitch);
    if(heading!=330 || pitch!=20)ExitProcess(879);
    free_mouse_window=0;free_camera.speed=0;keyboard_unfocused=FALSE;
    refresh_active=was_active;refresh_race=was_race;refresh_pose_valid=was_pose;rotations_active=was_rotations;refresh_alpha=was_alpha;
    *(DWORD *)(image+0x8c98c)=was_view;*(DWORD *)(image+0x89cb0)=was_paused;*(DWORD *)(image+0x65c370)=was_key;
    *(BYTE **)(image+0x517bf0)=was_camera;*(void ***)(image+0x518e78)=was_device;
    for(UINT i=0;i<3;++i){camera_previous[i]=was_previous[i];camera_current[i]=was_current[i];}
}
