/* Included by render_patch.c. Tab, in a race: the game stands still and a camera of its own
 * flies through it; Tab again and it goes on from where it was, as if nothing had been. The
 * mouse looks (smoothed over some thirty milliseconds: steady, not floaty), W A S D fly along
 * the view, E and Q up and down, Shift four times as fast, Ctrl four times as slow, the wheel
 * sets the speed. The world alone is drawn, nothing of the HUD.
 *
 * The game's camera is two transforms: one that takes the world to where the camera is, and
 * one that turns it. While no tick of the game runs nobody else writes them, so they are put
 * where the free one is before each picture, and back at the end. The whole track is queued
 * every frame and what shows is worked out from these, so there is nothing more to it. */
typedef struct FreeCamera {
    float at[3],yaw,pitch,roll;      /* where, in the game's units (Y down) */
    float yaw_to,pitch_to;           /* where the mouse has it look */
    float velocity[3],speed;
    float mirror[2];                 /* the game camera's handedness */
    float axes[9];                   /* its right, down and ahead, in the world */
} FreeCamera;
#define FREE_SPEED 9000.0f           /* units a second; a track's section is some 1500 */
#define FREE_LOOK 0.0023f            /* radians for a count of the mouse */
static FreeCamera free_camera;
static struct {BYTE *camera,*root;SHORT turn[9];LONG at[3];float before[3],now[3];WORD dirty[2];} free_kept;
static volatile LONG free_mouse[3];  /* counts across, down, and of the wheel, not taken yet */
static BOOL free_tab_down;
static float free_exp(float x) { /* e to a power of nothing or less */
    if(x<-20)return 0;
    float y=1+x*(1.0f/256);
    for(UINT i=0;i<8;++i)y*=y;
    return y<0?0:y;
}
static void free_camera_axes(FreeCamera *c) {
    float cy,sy,cp,sp,cr,sr;
    refresh_sincos(c->yaw,&sy,&cy);refresh_sincos(c->pitch,&sp,&cp);refresh_sincos(c->roll,&sr,&cr);
    const float ahead[3]={sy*cp,sp,cy*cp},right[3]={cy,0,-sy},down[3]={-sp*sy,cp,-sp*cy};
    for(UINT i=0;i<3;++i) {
        c->axes[i]=(right[i]*cr+down[i]*sr)*c->mirror[0];
        c->axes[3+i]=(down[i]*cr-right[i]*sr)*c->mirror[1];
        c->axes[6+i]=ahead[i];
    }
}
/* From a camera of the game's: the same view, leaning as it leans. */
static void free_camera_from(FreeCamera *c,const float *axes,const float *at) {
    float p=light_clamp(axes[7],-0.9999f,0.9999f);
    c->yaw=c->yaw_to=refresh_atan2(axes[6],axes[8]);
    c->pitch=refresh_atan2(p,light_sqrt(1-p*p));
    c->pitch_to=c->pitch;
    float cy,sy,cp,sp;refresh_sincos(c->yaw,&sy,&cy);refresh_sincos(c->pitch,&sp,&cp);
    const float right[3]={cy,0,-sy},down[3]={-sp*sy,cp,-sp*cy};
    float rr=0,rd=0,dr=0,dd=0;
    for(UINT i=0;i<3;++i){rr+=axes[i]*right[i];rd+=axes[i]*down[i];dr+=axes[3+i]*right[i];dd+=axes[3+i]*down[i];}
    c->mirror[0]=rr>=0?1.0f:-1.0f;c->mirror[1]=dd>=0?1.0f:-1.0f;
    c->roll=refresh_atan2(rd*c->mirror[0],rr*c->mirror[0]);
    (void)dr;
    for(UINT i=0;i<3;++i){c->at[i]=at[i];c->velocity[i]=0;}
    if(c->speed<=0)c->speed=FREE_SPEED;
    free_camera_axes(c);
}
/* A picture on: ahead, side and lift -1 to 1, quick how many times the speed. */
static void free_camera_step(FreeCamera *c,float seconds,float ahead,float side,float lift,float quick,const LONG *mouse) {
    if(seconds<0)seconds=0;
    if(seconds>0.1f)seconds=0.1f;
    for(LONG n=mouse[2]/120;n>0 && c->speed<150000;--n)c->speed*=1.25f;
    for(LONG n=mouse[2]/120;n<0 && c->speed>200;++n)c->speed*=0.8f;
    c->yaw_to+=(float)mouse[0]*FREE_LOOK*c->mirror[0];
    c->pitch_to=light_clamp(c->pitch_to+(float)mouse[1]*FREE_LOOK*c->mirror[1],-1.55f,1.55f);
    float look=1-free_exp(-seconds/0.030f),move=1-free_exp(-seconds/0.060f);
    c->yaw+=(c->yaw_to-c->yaw)*look;c->pitch+=(c->pitch_to-c->pitch)*look;
    c->roll*=free_exp(-seconds/0.150f); /* upright, by and by */
    free_camera_axes(c);
    float want[3],length=0,cy,sy;
    refresh_sincos(c->yaw,&sy,&cy);
    const float right[3]={cy*c->mirror[0],0,-sy*c->mirror[0]};
    for(UINT i=0;i<3;++i) {
        want[i]=c->axes[6+i]*ahead+right[i]*side-(i==1?lift*c->mirror[1]:0);
        length+=want[i]*want[i];
    }
    length=length>0?c->speed*quick/light_sqrt(length):0;
    for(UINT i=0;i<3;++i) {
        c->velocity[i]+=(want[i]*length-c->velocity[i])*move;
        c->at[i]+=c->velocity[i]*seconds;
    }
}
/* Windows' own counts of the mouse, whatever the display is told to be. */
static HWND free_mouse_window;
static LRESULT CALLBACK free_mouse_message(HWND window,UINT message,WPARAM w,LPARAM l) {
    if(message==WM_INPUT && free_camera_on) {
        RAWINPUT in;UINT size=sizeof(in);
        if(GetRawInputData((HRAWINPUT)l,RID_INPUT,&in,&size,sizeof(RAWINPUTHEADER))!=(UINT)-1 && in.header.dwType==RIM_TYPEMOUSE) {
            if(!(in.data.mouse.usFlags&MOUSE_MOVE_ABSOLUTE)) {
                __atomic_fetch_add(&free_mouse[0],in.data.mouse.lLastX,__ATOMIC_RELAXED);
                __atomic_fetch_add(&free_mouse[1],in.data.mouse.lLastY,__ATOMIC_RELAXED);
            }
            if(in.data.mouse.usButtonFlags&RI_MOUSE_WHEEL)__atomic_fetch_add(&free_mouse[2],(LONG)(SHORT)in.data.mouse.usButtonData,__ATOMIC_RELAXED);
        }
    }
    if(message==WM_APP) {
        RAWINPUTDEVICE device={1,2,w?RIDEV_INPUTSINK:RIDEV_REMOVE,w?window:0};
        wo_render_event("free_camera_mouse",RegisterRawInputDevices(&device,1,sizeof(device))?(DWORD)w:99);
        return 0;
    }
    return DefWindowProcW(window,message,w,l);
}
static DWORD WINAPI free_mouse_thread(void *unused) {
    WNDCLASSW kind;for(UINT i=0;i<sizeof(kind);++i)((BYTE *)&kind)[i]=0;
    kind.lpfnWndProc=free_mouse_message;kind.lpszClassName=L"WO4KFreeCamera";
    if(!RegisterClassW(&kind))return 1;
    HWND window=CreateWindowExW(0,L"WO4KFreeCamera",0,0,0,0,0,0,HWND_MESSAGE,0,0,0);
    if(!window)return 1;
    __atomic_store_n(&free_mouse_window,window,__ATOMIC_RELEASE);
    if(free_camera_on)PostMessageW(window,WM_APP,1,0);
    MSG message;
    while(GetMessageW(&message,0,0,0)>0)DispatchMessageW(&message);
    return 0;
}
static void free_mouse_wanted(BOOL wanted) {
    static BOOL asked;
    for(UINT i=0;i<3;++i)__atomic_store_n(&free_mouse[i],0,__ATOMIC_RELAXED);
    HWND window=__atomic_load_n(&free_mouse_window,__ATOMIC_ACQUIRE);
    if(window){PostMessageW(window,WM_APP,wanted?1:0,0);return;}
    if(!wanted || asked)return;
    asked=TRUE;
    HANDLE thread=CreateThread(0,0,free_mouse_thread,0,0,0);
    if(thread)CloseHandle(thread);
}
/* The game's twelve keys, as the player has them. */
static BOOL free_key_taken(DWORD scan) {
    for(UINT i=0;i<12;++i)if(((const DWORD *)(game+0x65c370))[i]==scan)return TRUE;
    return FALSE;
}
static BOOL free_camera_possible(void) {
    BYTE *camera=refresh_camera();
    return refresh_active && refresh_race && refresh_pose_valid && *(DWORD *)(game+0x8c98c) && !*(DWORD *)(game+0x89cb0) && !scene_light_capture &&
        camera && *(BYTE **)(camera+0x44) && !free_key_taken(0x0f);
}
static void free_camera_put(void) {
    BYTE *camera=free_kept.camera,*root=free_kept.root;
    for(UINT i=0;i<3;++i) {
        ((LONG *)(camera+0x14))[i]=motion_round(-free_camera.at[i]);
        camera_previous[i]=camera_current[i]=-free_camera.at[i];
    }
    for(UINT i=0;i<9;++i)((SHORT *)root)[i]=(SHORT)motion_round(light_clamp(free_camera.axes[i]*4096.0f,-32767.0f,32767.0f));
    *(WORD *)(camera+0x40)=*(WORD *)(root+0x40)=1;
}
static void free_camera_begin(void) {
    BYTE *camera=refresh_camera(),*root=*(BYTE **)(camera+0x44);
    float m[16],at[3],axes[9];
    if(!precise_transform(m,root,0))return;
    for(UINT i=0;i<3;++i) {
        at[i]=-(camera_previous[i]+(camera_current[i]-camera_previous[i])*refresh_alpha);
        for(UINT k=0;k<3;++k)axes[k*3+i]=m[i*4+k];
        free_kept.at[i]=((const LONG *)(camera+0x14))[i];
        free_kept.before[i]=camera_previous[i];free_kept.now[i]=camera_current[i];
    }
    copy((BYTE *)free_kept.turn,root,sizeof(free_kept.turn));
    free_kept.camera=camera;free_kept.root=root;
    free_kept.dirty[0]=*(WORD *)(camera+0x40);free_kept.dirty[1]=*(WORD *)(root+0x40);
    free_camera_from(&free_camera,axes,at);
    free_camera_on=TRUE;
    free_mouse_wanted(TRUE);
    wo_render_event("free_camera",1);
}
static void free_camera_end(void) {
    if(!free_camera_on)return;
    free_camera_on=FALSE;
    for(UINT i=0;i<3;++i) {
        ((LONG *)(free_kept.camera+0x14))[i]=free_kept.at[i];
        camera_previous[i]=free_kept.before[i];camera_current[i]=free_kept.now[i];
    }
    copy(free_kept.root,(const BYTE *)free_kept.turn,sizeof(free_kept.turn));
    *(WORD *)(free_kept.camera+0x40)=*(WORD *)(free_kept.root+0x40)=1;
    free_mouse_wanted(FALSE);
    /* What was pressed meanwhile is not the game's: its keyboard begins anew. */
    void **device=*(void ***)(game+0x518e78);
    if(device)((KeyboardAcquireFn)((void **)*device)[8])(device); /* Unacquire */
    keyboard_follow_focus(FALSE);
    wo_render_event("free_camera",0);
}
static float free_key(int key,int other) {
    return (GetAsyncKeyState(key)&0x8000) || (other && (GetAsyncKeyState(other)&0x8000))?1.0f:0.0f;
}
/* Before every picture of a race: how much time the game may have of it. */
static double free_camera_frame(double seconds) {
    DWORD process=0;GetWindowThreadProcessId(GetForegroundWindow(),&process);
    BOOL front=process==GetCurrentProcessId();
    BOOL tab=front && (GetAsyncKeyState(VK_TAB)&0x8000) && !(GetAsyncKeyState(VK_MENU)&0x8000);
    if(tab && !free_tab_down) {
        if(free_camera_on)free_camera_end();
        else if(free_camera_possible())free_camera_begin();
    }
    free_tab_down=tab;
    { /* (tests: WO2097_FREECAM "x,y,z,heading,up;..." as screenshots give them, from 8 s on, each for 3 s) */
        static int poses=-1;static float pose[8][5];static DWORD start;static BOOL shots_alone;
        if(poses<0) {
            WCHAR any[4];shots_alone=GetEnvironmentVariableW(L"WO2097_RACESHOOT",any,4)>0; /* (race shots with no poses: the camera stays the race's) */
            WCHAR w[400];char t[400];DWORD n=GetEnvironmentVariableW(L"WO2097_FREECAM",w,400);poses=0;for(DWORD k=0;k<n&&k<399;++k)t[k]=(char)w[k];if(n<400)t[n]=0;
            if(n>0&&n<sizeof(t)) {
                const char *p=t;
                while(*p&&poses<8) {
                    for(UINT k=0;k<5;++k){float v=0,sg=1;while(*p==' '||*p==',')++p;if(*p=='-'){sg=-1;++p;}while(*p>='0'&&*p<='9')v=v*10+(float)(*p++-'0');pose[poses][k]=v*sg;}
                    ++poses;while(*p&&*p!=';')++p;if(*p==';')++p;
                }
            }
        }
        if((poses>0||shots_alone)&&refresh_race) {
            if(!start)start=GetTickCount();
            DWORD ms=GetTickCount()-start;
            { /* (tests: WO2097_RACESHOOT "ms,ms,..." live race shots before freecam) */
                static int rshots=-1,rdone;static DWORD rshot[8];
                if(rshots<0) {
                    WCHAR rw[128];DWORD rn=GetEnvironmentVariableW(L"WO2097_RACESHOOT",rw,128);rshots=0;
                    for(DWORD k=0;k<rn&&k<127&&rshots<8;) {
                        while(k<rn&&(rw[k]==L' '||rw[k]==L','))++k;
                        DWORD v=0;BOOL any=FALSE;
                        while(k<rn&&rw[k]>=L'0'&&rw[k]<=L'9'){v=v*10+(DWORD)(rw[k++]-L'0');any=TRUE;}
                        if(any)rshot[rshots++]=v;else ++k;
                    }
                }
                if(rdone<rshots&&ms>=rshot[rdone]&&!shot_busy&&!free_camera_on){shot_take();++rdone;}
            }
            int at=poses<=0||ms<8000u?-1:(int)((ms-8000u)/3000u);
            if(at>=poses&&free_camera_on){free_camera_end();poses=0;}
            else if(at>=0&&at<poses) {
                if(!free_camera_on&&free_camera_possible())free_camera_begin();
                if(free_camera_on) {
                    for(UINT i=0;i<3;++i){free_camera.at[i]=-pose[at][i];free_camera.velocity[i]=0;}
                    free_camera.yaw=free_camera.yaw_to=pose[at][3]*(3.14159265f/180.0f);
                    free_camera.pitch=free_camera.pitch_to=-pose[at][4]*(3.14159265f/180.0f);
                    free_camera.roll=0;free_camera_axes(&free_camera);
                    { static int shot=-1; if(shot!=at&&(ms-8000u)%3000u>1500u&&!shot_busy){shot_take();shot=at;} } /* (one picture of each) */
                }
            }
        }
    }
    if(!free_camera_on)return seconds;
    LONG mouse[3];
    for(UINT i=0;i<3;++i)mouse[i]=i<2?__atomic_exchange_n(&free_mouse[i],0,__ATOMIC_RELAXED):__atomic_load_n(&free_mouse[i],__ATOMIC_RELAXED);
    __atomic_fetch_sub(&free_mouse[2],mouse[2]/120*120,__ATOMIC_RELAXED); /* a fine wheel's parts of a notch add up */
    if(!front)mouse[0]=mouse[1]=mouse[2]=0;
    float ahead=0,side=0,lift=0,quick=1;
    if(front) {
        ahead=free_key('W',VK_UP)-free_key('S',VK_DOWN);
        side=free_key('D',VK_RIGHT)-free_key('A',VK_LEFT);
        lift=free_key('E',VK_PRIOR)-free_key('Q',VK_NEXT);
        quick=(free_key(VK_SHIFT,0)>0?4.0f:1.0f)*(free_key(VK_CONTROL,0)>0?0.25f:1.0f);
    }
    free_camera_step(&free_camera,(float)seconds,ahead,side,lift,quick,mouse);
    free_camera_put();
    ((void (__cdecl *)(void))(game+0x8400))(); /* its engines are silent, as in its pause */
    return 0;
}
/* Its two transforms as they are drawn: in full precision, and never between two ticks. */
static BOOL free_camera_matrix(float *matrix,const BYTE *skeleton,BOOL track) {
    if(!free_camera_on)return FALSE;
    if(skeleton==free_kept.camera)return TRUE;
    if(skeleton!=free_kept.root)return FALSE;
    for(UINT r=0;r<3;++r)for(UINT k=0;k<3;++k)matrix[r*4+k]=free_camera.axes[k*3+r];
    if(track) { /* its points were taken from the camera's place in whole units */
        float rest[3];
        for(UINT i=0;i<3;++i)rest[i]=(-free_camera.at[i]-(float)((const LONG *)(free_kept.camera+0x14))[i])*(1.0f/4096.0f);
        for(UINT i=0;i<3;++i)matrix[12+i]+=rest[0]*matrix[i]+rest[1]*matrix[4+i]+rest[2]*matrix[8+i];
    }
    return TRUE;
}
/* For a screenshot's description: where it looks. */
static void free_camera_look(int *heading,int *pitch) {
    *heading=motion_round(free_camera.yaw*(180.0f/3.14159265f));*heading=((*heading%360)+360)%360;
    *pitch=motion_round(free_camera.pitch*(-180.0f/3.14159265f));
}
