/* Included by render_patch.c. F12 begins and ends a video of the game. The
 * recorder is a program of its own (src/record, in wo4k-video.exe beside the
 * game): here are only the key, its start and its end. The game runs as fast as
 * ever meanwhile. (It was held to the video's sixty frames a second: at 165 Hz
 * they are three refreshes apart, three, three and two, and neither the game
 * nor the video moved evenly.) */
enum {RECORD_OFF,RECORD_STARTING,RECORD_ON,RECORD_ENDING};
static volatile LONG record_state;
static HANDLE record_process,record_stop;
static BOOL record_key_down;
static BOOL record_command(WCHAR *command,UINT capacity,const WCHAR *executable,HWND window) {
    command[0]=0;
    return movie_append(command,capacity,L"\"") && movie_append(command,capacity,executable) &&
        movie_append(command,capacity,L"\" --record --game-root \"") && movie_append(command,capacity,movie_root) &&
        /* Extra dot prevents a quoted trailing backslash escaping the quote. */
        movie_append(command,capacity,L".\" --game-pid ") && movie_append_number(command,capacity,GetCurrentProcessId()) &&
        movie_append(command,capacity,L" --window ") && movie_append_number(command,capacity,(DWORD)(UINT_PTR)window) &&
        movie_append(command,capacity,L" --stop-event ") && movie_append_number(command,capacity,(DWORD)(UINT_PTR)record_stop);
}
/* In a thread of its own: a program's start takes longer than a frame. */
static DWORD WINAPI record_launch(void *window) {
    WCHAR executable[MAX_PATH],command[MAX_PATH*4];
    STARTUPINFOEXW startup={0};startup.StartupInfo.cb=sizeof(startup);
    startup.StartupInfo.dwFlags=STARTF_FORCEOFFFEEDBACK;
    ULONG_PTR storage[32];PROCESS_INFORMATION child={0};BOOL started=FALSE;
    if(record_stop && movie_root[0] && movie_executable(executable) && record_command(command,MAX_PATH*4,executable,(HWND)window) &&
       movie_handle_list(&startup,storage,sizeof(storage),&record_stop,1)) {
        started=CreateProcessW(executable,command,0,0,TRUE,EXTENDED_STARTUPINFO_PRESENT,0,movie_root,&startup.StartupInfo,&child);
        DeleteProcThreadAttributeList(startup.lpAttributeList);
    }
    if(started) {
        CloseHandle(child.hThread);record_process=child.hProcess;
        wo_render_event("recording_started",child.dwProcessId);
        __atomic_store_n(&record_state,RECORD_ON,__ATOMIC_RELEASE);
    } else {
        if(record_stop){CloseHandle(record_stop);record_stop=0;}
        wo_render_event("recording_not_started",0);
        __atomic_store_n(&record_state,RECORD_OFF,__ATOMIC_RELEASE);
    }
    return 0;
}
static void record_toggle(void) {
    LONG state=__atomic_load_n(&record_state,__ATOMIC_ACQUIRE);
    if(state==RECORD_ON) {
        SetEvent(record_stop);
        wo_render_event("recording_stopped",0);
        __atomic_store_n(&record_state,RECORD_ENDING,__ATOMIC_RELEASE);
    } else if(state==RECORD_OFF) {
        SECURITY_ATTRIBUTES inherit={sizeof(inherit),0,TRUE};
        record_stop=CreateEventW(&inherit,TRUE,FALSE,0);
        __atomic_store_n(&record_state,RECORD_STARTING,__ATOMIC_RELEASE);
        HANDLE thread=CreateThread(0,0,record_launch,cursor_window,0,0);
        if(thread)CloseHandle(thread);
        else {
            if(record_stop){CloseHandle(record_stop);record_stop=0;}
            __atomic_store_n(&record_state,RECORD_OFF,__ATOMIC_RELEASE);
        }
    } /* while it starts or writes its file's end, the key waits */
}
/* After every present. It ends by itself too: no room on the disk, nothing to
 * record with. */
static void recorder_poll(void) {
    LONG state=__atomic_load_n(&record_state,__ATOMIC_ACQUIRE);
    if((state==RECORD_ON || state==RECORD_ENDING) && WaitForSingleObject(record_process,0)==WAIT_OBJECT_0) {
        DWORD code=0;GetExitCodeProcess(record_process,&code);
        CloseHandle(record_process);CloseHandle(record_stop);record_process=record_stop=0;
        wo_render_event("recording_ended",code);
        __atomic_store_n(&record_state,RECORD_OFF,__ATOMIC_RELEASE);
    }
    BOOL down=(GetAsyncKeyState(VK_F12)&0x8000)!=0;
    if(down && !record_key_down) {
        DWORD foreground=0;GetWindowThreadProcessId(GetForegroundWindow(),&foreground);
        if(foreground==GetCurrentProcessId())record_toggle();
    }
    record_key_down=down;
}
