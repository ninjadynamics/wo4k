/* Original-game CD-audio adapter. No disc, driver, registry, or system changes.
 * Only the separately patched EXE imports this module. Other WinMM calls are
 * forwarded unchanged by wohd.def. Music files live beside it in Music/.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include "audio_api.h"
#include "music_play.h"

#define VIRTUAL_CD 0x2097
#define LAST_TRACK 25
/* The game names 13 tracks at most: its pause menu reads a 13-slot title
 * table directly, past which a hand-edited tracks.ini would crash it. */
#define NAMED_TRACKS 13
static HMODULE module;
static WCHAR root[MAX_PATH], files[LAST_TRACK+1][MAX_PATH];
static DWORD lengths[LAST_TRACK+1], starts[LAST_TRACK+1];
static DWORD startframes[LAST_TRACK+1];
static DWORD total, format=MCI_FORMAT_MSF, current, volume=0xffffffff;
static BOOL initialized, opened, player;
static HANDLE logfile=INVALID_HANDLE_VALUE;
void wo_render_initialize(BYTE *image,const WCHAR *root);
BOOL wo_dx_install(BYTE *image); /* dx5_ddraw.c: the Direct3D 11 renderer, with WO4K_RENDERER=d3d11 */
BOOL wo_render_active(void);

static void copyw(WCHAR *dst, const WCHAR *src) { while ((*dst++=*src++)) {} }
static UINT lenw(const WCHAR *s) { UINT n=0; while(s[n]) ++n; return n; }
static DWORD number(const WCHAR *s) { DWORD n=0; while(*s>=L'0'&&*s<=L'9') n=n*10+(*s++-L'0'); return n; }
static void appendnum(WCHAR *s,DWORD n) {
    WCHAR b[16]; UINT i=0,j=lenw(s);
    do { b[i++]=L'0'+n%10; n/=10; } while(n);
    while(i) s[j++]=b[--i]; s[j]=0;
}
/* Every line ends with t=<milliseconds since the game process was created>,
 * so startup phases can be lined up with Play's and the player's logs. */
static LARGE_INTEGER log_clock_base,log_clock_frequency;
static DWORD log_clock_offset_ms,log_clock_origin;
static void logclock_start(void) {
    FILETIME created,exited,kernel,user,now;
    QueryPerformanceFrequency(&log_clock_frequency);QueryPerformanceCounter(&log_clock_base);
    if(GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user)) {
        GetSystemTimeAsFileTime(&now);
        ULONGLONG from=((ULONGLONG)created.dwHighDateTime<<32)|created.dwLowDateTime;
        ULONGLONG to=((ULONGLONG)now.dwHighDateTime<<32)|now.dwLowDateTime;
        /* Doubles: this freestanding x86 DLL has no 64-bit division helpers. */
        if(to>from && to-from<(ULONGLONG)3600*10000000)log_clock_offset_ms=(DWORD)((double)(to-from)/10000.0);
        /* t=0 as UTC milliseconds since midnight, to line up with the
         * absolute times in the session and video logs. */
        SYSTEMTIME utc;
        if(FileTimeToSystemTime(&created,&utc))
            log_clock_origin=((utc.wHour*60u+utc.wMinute)*60u+utc.wSecond)*1000u+utc.wMilliseconds;
    }
}
static DWORD logclock_ms(void) {
    LARGE_INTEGER now;
    if(log_clock_frequency.QuadPart<=0)return 0;
    QueryPerformanceCounter(&now);
    double elapsed=(double)(now.QuadPart-log_clock_base.QuadPart)*1000.0/(double)log_clock_frequency.QuadPart;
    return log_clock_offset_ms+(elapsed>0?(DWORD)elapsed:0);
}
static UINT appenddecimal(char *line,UINT n,DWORD value) {
    char digits[16];UINT i=0;
    do {digits[i++]='0'+value%10; value/=10;} while(value);
    while(i) line[n++]=digits[--i];
    return n;
}
/* Lines are put together in memory and written by a thread of their own: each written by the
 * one it comes from took up to a tenth of a millisecond of a frame. What has not been written
 * is at a crash and at the end. */
#define LOG_ROOM 32768u
static char log_page[2][LOG_ROOM];
static UINT log_used,log_at;
static volatile LONG log_held,log_writing;
static HANDLE log_wake;
static BOOL log_take(volatile LONG *lock,BOOL must) { /* bounded: whoever has it may be gone */
    for(UINT i=0;InterlockedExchange(lock,1);++i) {
        if(!must && i>64)return FALSE;
        if(must && i>2000)return TRUE;
        Sleep(0);
    }
    return TRUE;
}
static void log_drain(BOOL must) {
    DWORD written;
    if(logfile==INVALID_HANDLE_VALUE || !log_take(&log_writing,must))return;
    log_take(&log_held,TRUE);
    UINT at=log_at,n=log_used;
    log_at^=1;log_used=0;
    InterlockedExchange(&log_held,0);
    if(n)WriteFile(logfile,log_page[at],n,&written,0);
    InterlockedExchange(&log_writing,0);
}
static DWORD WINAPI log_thread(void *unused) {
    DWORD_PTR own=0,all=0;
    (void)unused;
    for(;;) {
        if(GetProcessAffinityMask(GetCurrentProcess(),&own,&all) && own)SetThreadAffinityMask(GetCurrentThread(),own);
        if(WaitForSingleObject(log_wake,INFINITE)!=WAIT_OBJECT_0)return 0;
        Sleep(2); /* those of the same frame */
        log_drain(TRUE);
    }
}
static void logevent(const char *name,DWORD value) {
    char line[128]; DWORD n=0,written;
    while(*name && n<90) line[n++]=*name++;
    line[n++]=' ';
    n=appenddecimal(line,n,value);
    line[n++]=' ';line[n++]='t';line[n++]='=';
    n=appenddecimal(line,n,logclock_ms());
    line[n++]='\r'; line[n++]='\n';
    if(logfile==INVALID_HANDLE_VALUE)return;
    BOOL first=FALSE;
    if(log_wake && log_take(&log_held,FALSE)) {
        BOOL fits=log_used+n<=LOG_ROOM;
        if(fits) {
            first=!log_used;
            for(UINT i=0;i<n;++i)log_page[log_at][log_used++]=line[i];
        }
        InterlockedExchange(&log_held,0);
        if(fits){if(first)SetEvent(log_wake);return;}
        log_drain(TRUE);
    }
    if(log_wake)log_drain(TRUE); /* in their order */
    WriteFile(logfile,line,n,&written,0);
}
void wo_render_event(const char *name,DWORD value) {logevent(name,value);}
#include "crash_diagnostics.c"
#include "portable_paths.c"
#include "startup_launch.c"
#include "video_memory.c"
static MCIERROR send(const WCHAR *s,WCHAR *answer,UINT size) {
    LARGE_INTEGER begin,end,frequency;
    QueryPerformanceCounter(&begin);
    MCIERROR error=mciSendStringW(s,answer,size,0);
    QueryPerformanceCounter(&end);
    if(QueryPerformanceFrequency(&frequency) && frequency.QuadPart) {
        double us=(double)(end.QuadPart-begin.QuadPart)*1000000.0/frequency.QuadPart;
        if(us>=20000) {logevent("profile_music_mci_block_us",(DWORD)us);logevent("profile_music_command",(DWORD)s[0]);}
    }
    if(error) logevent("file_player_error",error);
    return error;
}
/* As a number: the word for it may be Windows' own language's. 0: unknown. (The music thread's.) */
static DWORD music_device_mode(void) {
    MCI_STATUS_PARMS status;
    status.dwCallback=status.dwReturn=0;status.dwItem=MCI_STATUS_MODE;status.dwTrack=0;
    MCIDEVICEID id=mciGetDeviceIDW(L"wo2097music");
    return id && !mciSendCommandA(id,MCI_STATUS,MCI_STATUS_ITEM|MCI_WAIT,(DWORD_PTR)&status)?(DWORD)status.dwReturn:0;
}
/* The music file is opened, played and asked about by a thread of its own: opening one held the game's
 * thread 50 to 100 ms, at a race's start as its load screen ended. The game is answered from what that
 * thread last found, or from what it has been asked to do since and has not done yet. */
#define MUSIC_QUEUE 32u
static WCHAR music_queue[MUSIC_QUEUE][MAX_PATH+96];
static UINT music_head,music_tail;           /* next to be done, next free (under music_lock) */
static CRITICAL_SECTION music_lock;
static HANDLE music_wake;
static volatile LONG music_asked;            /* asked for and not done yet */
static volatile DWORD music_mode_now,music_position_at; /* the mode, and the position (ms) as of music_seen */
static LARGE_INTEGER music_seen,music_ticks;
static void music_saw(DWORD mode,DWORD position) {
    music_mode_now=mode;music_position_at=position;QueryPerformanceCounter(&music_seen);
}
static DWORD music_mode(void) {return player?music_mode_now:0;}
static DWORD music_position(void) {
    DWORD at=music_position_at;
    if(music_mode_now==MCI_MODE_PLAY && music_ticks.QuadPart>0) {
        LARGE_INTEGER now;QueryPerformanceCounter(&now);
        at+=(DWORD)((double)(now.QuadPart-music_seen.QuadPart)*1000.0/(double)music_ticks.QuadPart);
    }
    return at;
}
/* (the game's thread) To be done by the music thread, in order; `mode` is what it will then be (0: as it is). */
static void music_post(const WCHAR *command,DWORD mode,BOOL from_start,DWORD position) {
    if(!music_wake) {send(command,0,0);if(mode)music_saw(mode,from_start?position:music_position());return;} /* (no thread) */
    for(UINT tries=0;;++tries) {
        EnterCriticalSection(&music_lock);
        if((music_tail+1u)%MUSIC_QUEUE!=music_head) break;
        LeaveCriticalSection(&music_lock);
        if(tries>500) {logevent("music_queue_full",1);return;} /* (the thread is stuck: dropped) */
        Sleep(1);
    }
    InterlockedIncrement(&music_asked);
    if(mode)music_saw(mode,from_start?position:music_position());
    copyw(music_queue[music_tail],command);music_tail=(music_tail+1u)%MUSIC_QUEUE;
    LeaveCriticalSection(&music_lock);
    SetEvent(music_wake);
}
static DWORD WINAPI music_run(void *unused) {
    (void)unused;
    static WCHAR command[MAX_PATH+96];
    WCHAR answer[40];
    BOOL open=FALSE;
    for(;;) {
        DWORD_PTR own=0,all=0;
        if(GetProcessAffinityMask(GetCurrentProcess(),&own,&all) && own)SetThreadAffinityMask(GetCurrentThread(),own); /* (DDrawCompat pins threads to one core) */
        WaitForSingleObject(music_wake,50);
        MSG message;
        while(PeekMessageW(&message,0,0,0,PM_REMOVE)) {TranslateMessage(&message);DispatchMessageW(&message);}
        for(;;) {
            EnterCriticalSection(&music_lock);
            if(music_head==music_tail) {LeaveCriticalSection(&music_lock);break;}
            copyw(command,music_queue[music_head]);music_head=(music_head+1u)%MUSIC_QUEUE;
            LeaveCriticalSection(&music_lock);
            MCIERROR error=send(command,0,0);
            if(command[0]==L'o')open=!error; else if(command[0]==L'c')open=FALSE;
            InterlockedDecrement(&music_asked);
        }
        /* What it is now, when nothing more is asked (or that would be put back by what is out of date). */
        if(music_asked)continue;
        DWORD mode=open?music_device_mode():0,position=0;
        if(open && !send(L"status wo2097music position",answer,40))position=number(answer);
        EnterCriticalSection(&music_lock);
        if(!music_asked) {static DWORD told=0xffffffffu;if(mode!=told) {told=mode;logevent("music_device_mode",mode);}music_saw(mode,position);}
        LeaveCriticalSection(&music_lock);
    }
}
static void music_start(void) {
    QueryPerformanceFrequency(&music_ticks);
    InitializeCriticalSection(&music_lock);
    HANDLE wake=CreateEventW(0,FALSE,FALSE,0);
    if(!wake)return;
    music_wake=wake;
    HANDLE thread=CreateThread(0,0,music_run,0,0,0);
    if(!thread) {music_wake=0;CloseHandle(wake);return;}
    CloseHandle(thread);
}
BOOL wo_audio_movie_pause(void) {
    BOOL playing=music_mode()==MCI_MODE_PLAY;
    if(playing)music_post(L"pause wo2097music",MCI_MODE_PAUSE,FALSE,0);
    return playing;
}
void wo_audio_movie_resume(BOOL playing) {if(playing && player)music_post(L"resume wo2097music",MCI_MODE_PLAY,FALSE,0);}
static BOOL resolve_root(void) {
    UINT n=GetModuleFileNameW(module,root,MAX_PATH);
    if(!n || n>=MAX_PATH-40) return FALSE;
    while(n && root[n-1]!=L'\\') --n;root[n]=0;
    return TRUE;
}
static void prepare_game_folder(void) {
    BYTE *image=(BYTE *)GetModuleHandleW(0);
    IMAGE_DOS_HEADER *dos=(IMAGE_DOS_HEADER *)image;
    IMAGE_NT_HEADERS32 *nt=(IMAGE_NT_HEADERS32 *)(image+dos->e_lfanew);
    /* Only the supported original-game image has these path buffers. */
    if(nt->OptionalHeader.Magic!=0x10b || nt->OptionalHeader.SizeOfImage!=0x7ee000) return;
    /* The debugger may place a breakpoint on the first WinMain byte. */
    if(image[0x5b8b1]!=0xec || image[0x5b8b2]!=0x48 || image[0x5b8b3]!=0x53) return;
    SetCurrentDirectoryW(root);
    logevent("dx_installed",wo_dx_install(image));
    WCHAR ddraw[MAX_PATH];copyw(ddraw,root);copyw(ddraw+lenw(ddraw),L"ddraw.dll");
    logevent("video_memory_lifted",video_memory_lift((BYTE *)GetModuleHandleW(ddraw)));
    logevent("startup_code_kept_executable",wo_startup_keep_code_executable(image));
    logevent("startup_arena_grown",wo_startup_grow_arena(image));
    wo_paths_initialize(image);
    WCHAR settings[MAX_PATH];copyw(settings,root);copyw(settings+lenw(settings),L"Wipeout2097.ini");
    wo_startup_install(image,settings);
}
static MCIERROR fileopen(UINT track) {
    WCHAR command[MAX_PATH+96];
    if(player) {music_post(L"close wo2097music",MCI_MODE_STOP,TRUE,0);player=FALSE;}
    if(track<2 || track>total || !files[track][0]) return MCIERR_OUTOFRANGE;
    copyw(command,L"open \""); copyw(command+lenw(command),files[track]);
    copyw(command+lenw(command),L"\" type mpegvideo alias wo2097music");
    music_post(command,MCI_MODE_STOP,TRUE,0); /* (the music thread opens it: an error is logged there) */
    player=TRUE;current=track;
    music_post(L"set wo2097music time format milliseconds",0,FALSE,0);
    return 0;
}
static void setvolume(void) {
    WCHAR command[80]; DWORD v=((volume&65535)+(volume>>16))/2;
    if(!player) return;
    copyw(command,L"setaudio wo2097music volume to ");
    appendnum(command,v*1000/65535);music_post(command,0,FALSE,0);
}
#include "music_library.c"
static void initialize(void) {
    if(initialized) return; initialized=TRUE;
    if(!resolve_root()) return;
    music_start();
    logevent("startup_setup_bypassed",wo_startup_bypassed);
    logevent("startup_sound_mode",wo_startup_sound_mode);
    audio_setting_path();
    UINT bank=wo_audio_pref(L"Soundtrack",0);
    if(!audio_load_bank(bank==1?1:0))audio_load_bank(0);
    wo_render_initialize((BYTE *)GetModuleHandleW(0),root);
    logevent("render_widescreen_test",wo_render_active());
    current=total?2:0;
}
static DWORD msf(DWORD ms) {
    DWORD frames=ms*75/1000;
    return (frames/(60*75))|((frames/75%60)<<8)|((frames%75)<<16);
}
static DWORD framemsf(DWORD frames) {return (frames/(60*75))|((frames/75%60)<<8)|((frames%75)<<16);}
static DWORD fromms(DWORD ms,UINT track,BOOL position) {
    if(format==MCI_FORMAT_MILLISECONDS) return ms;
    if(format==MCI_FORMAT_TMSF && position) return (track&255)|(msf(ms)<<8);
    return msf(ms);
}
static DWORD toms(DWORD value) {
    if(format==MCI_FORMAT_MILLISECONDS) return value;
    if(format==MCI_FORMAT_TMSF) value>>=8;
    return ((value&255)*60+((value>>8)&255))*1000+((value>>16)&255)*1000/75;
}
static UINT findtrack(DWORD absolute) {
    UINT i=total;
    while(i>1 && starts[i]>absolute) --i;
    return i;
}

MCIERROR WINAPI wo_mci(MCIDEVICEID id,UINT msg,DWORD_PTR flags,DWORD_PTR parameter) {
    MCI_STATUS_PARMS *status=(MCI_STATUS_PARMS *)parameter;
    MCI_PLAY_PARMS *play=(MCI_PLAY_PARMS *)parameter;
    WCHAR command[120];DWORD result=0,position=0;UINT track;
    if(msg==MCI_OPEN) {
        MCI_OPEN_PARMSA *p=(MCI_OPEN_PARMSA *)parameter;
        if(!p || !(flags&MCI_OPEN_TYPE_ID) || (UINT_PTR)p->lpstrDeviceType!=MCI_DEVTYPE_CD_AUDIO)
            return mciSendCommandA(id,msg,flags,parameter);
        initialize();opened=TRUE;p->wDeviceID=VIRTUAL_CD;logevent("virtual_cd_open",total);return 0;
    }
    if(id!=VIRTUAL_CD) return mciSendCommandA(id,msg,flags,parameter);
    if(msg==MCI_CLOSE) {if(player) music_post(L"close wo2097music",MCI_MODE_STOP,TRUE,0);player=FALSE;opened=FALSE;return 0;}
    if(!opened) return MCIERR_INVALID_DEVICE_ID;
    switch(msg) {
    case MCI_SET:
        if(flags&MCI_SET_TIME_FORMAT) {
            DWORD f=((MCI_SET_PARMS *)parameter)->dwTimeFormat;
            if(f!=MCI_FORMAT_MSF && f!=MCI_FORMAT_TMSF && f!=MCI_FORMAT_MILLISECONDS) return MCIERR_BAD_TIME_FORMAT;
            format=f;
        }
        return 0;
    case MCI_STATUS:
        if(!status) return MCIERR_NULL_PARAMETER_BLOCK;
        track=(flags&MCI_TRACK)?status->dwTrack:current;
        switch(status->dwItem) {
        case MCI_STATUS_NUMBER_OF_TRACKS: result=total;break;
        case MCI_CDA_STATUS_TYPE_TRACK: result=(track==1)?MCI_CDA_TRACK_OTHER:MCI_CDA_TRACK_AUDIO;break;
        case MCI_STATUS_LENGTH:
            if(flags&MCI_TRACK) {if(track<1||track>total)return MCIERR_OUTOFRANGE;result=lengths[track];}
            else if(total) result=starts[total]+lengths[total];
            result=fromms(result,track,FALSE);break;
        case MCI_STATUS_POSITION:
            if(flags&MCI_TRACK) {
                if(track<1||track>total)return MCIERR_OUTOFRANGE;
                result=format==MCI_FORMAT_TMSF?track:(format==MCI_FORMAT_MSF?framemsf(startframes[track]):starts[track]);
            } else {
                if(player) position=music_position();
                result=fromms(format==MCI_FORMAT_TMSF?position:starts[current]+position,current,TRUE);
            }break;
        case MCI_STATUS_MODE:
            result=music_mode();
            if(result!=MCI_MODE_PLAY && result!=MCI_MODE_PAUSE)result=MCI_MODE_STOP;
            break;
        case MCI_STATUS_MEDIA_PRESENT: case MCI_STATUS_READY: result=total?TRUE:FALSE;break;
        case MCI_STATUS_TIME_FORMAT: result=format;break;
        case MCI_STATUS_CURRENT_TRACK: result=current;break;
        default:return MCIERR_UNSUPPORTED_FUNCTION;
        }
        status->dwReturn=result;return 0;
    case MCI_PLAY:
        if(!total)return 0;
        track=current;
        switch(music_play_means((flags&MCI_FROM)!=0,player,(flags&MCI_FROM)?0:music_mode())) {
        case MUSIC_RESUME:
            music_post(L"resume wo2097music",MCI_MODE_PLAY,FALSE,0);
            logevent("music_resumed",track);
            setvolume();return 0;
        case MUSIC_LEAVE:return 0;
        }
        if(flags&MCI_FROM) {
            position=toms(play->dwFrom);
            if(format==MCI_FORMAT_TMSF) track=play->dwFrom&255;
            else {track=findtrack(position);position-=starts[track];}
        }
        logevent("play_track",track);
        result=fileopen(track);if(result)return result;
        setvolume();copyw(command,L"play wo2097music from ");appendnum(command,position);
        /* The original game's MCI_TO is the next track boundary. A file ends
         * there naturally. Do not notify the real CD driver or use its clock. */
        music_post(command,MCI_MODE_PLAY,TRUE,position);
        return 0;
    case MCI_STOP: logevent("music_stop",current);if(player)music_post(L"stop wo2097music",MCI_MODE_STOP,FALSE,0);return 0;
    case MCI_PAUSE:if(player)music_post(L"pause wo2097music",MCI_MODE_PAUSE,FALSE,0);return 0;
    case MCI_RESUME:if(player)music_post(L"resume wo2097music",MCI_MODE_PLAY,FALSE,0);return 0;
    default: logevent("unsupported_virtual_command",msg);return MCIERR_UNSUPPORTED_FUNCTION;
    }
}
UINT WINAPI wo_auxnum(void) {return 1;}
MMRESULT WINAPI wo_auxget(UINT id,LPDWORD value) {if(!value)return MMSYSERR_INVALPARAM;*value=volume;return 0;}
MMRESULT WINAPI wo_auxset(UINT id,DWORD value) {volume=value;setvolume();return 0;}
MMRESULT WINAPI wo_auxcaps(UINT_PTR id,LPAUXCAPSA caps,UINT size) {
    UINT i;BYTE *b=(BYTE *)caps;const char *name="WipEout local music";
    if(!caps || size<sizeof(*caps))return MMSYSERR_INVALPARAM;
    for(i=0;i<sizeof(*caps);++i)b[i]=0;
    for(i=0;name[i];++i)caps->szPname[i]=name[i];
    caps->wTechnology=AUXCAPS_CDAUDIO;caps->dwSupport=AUXCAPS_VOLUME|AUXCAPS_LRVOLUME;return 0;
}
BOOL WINAPI DllMain(HINSTANCE instance,DWORD reason,LPVOID reserved) {
    if(reason==DLL_PROCESS_ATTACH) {
        module=instance;logclock_start();
        /* Keep the game's short filename buffers safe. The EXE retains
         * relative roots and no longer changes CWD while assembling paths. */
        if(resolve_root()) {
            WCHAR path[MAX_PATH];UINT n=lenw(root);
            copyw(path,root);copyw(path+n,L"..\\logs\\game.log");
            logfile=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,0,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,0);
            if(logfile!=INVALID_HANDLE_VALUE) {
                static const char version[]="mod_version " WO_VERSION_STRING "\r\n";DWORD written;
                WriteFile(logfile,version,sizeof(version)-1,&written,0);
            }
            copyw(path+n,L"..\\logs\\game-crash.log");wo_crash_install(path);
            log_wake=CreateEventW(0,FALSE,FALSE,0);
            if(log_wake){HANDLE t=CreateThread(0,65536,log_thread,0,0,0);if(t)CloseHandle(t);else{CloseHandle(log_wake);log_wake=0;}}
            logevent("runtime_attached",1);
            logevent("clock_origin_utc_ms_of_day",log_clock_origin);
            prepare_game_folder();
        }
    } else if(reason==DLL_PROCESS_DETACH) {
        wo_crash_uninstall();
        log_drain(TRUE);
        if(logfile!=INVALID_HANDLE_VALUE)CloseHandle(logfile);
    }
    return TRUE;
}
BOOL wo_controller_present(void);
UINT WINAPI wo_joynum(void) {return joyGetNumDevs();}
MMRESULT WINAPI wo_joypos(UINT id,LPJOYINFOEX info) {return wo_controller_present()?JOYERR_UNPLUGGED:joyGetPosEx(id,info);}
MMRESULT WINAPI wo_joycaps(UINT_PTR id,LPJOYCAPSA caps,UINT size) {return joyGetDevCapsA(id,caps,size);}
MMRESULT WINAPI wo_timekill(UINT id) {return timeKillEvent(id);}
MMRESULT WINAPI wo_timecaps(LPTIMECAPS caps,UINT size) {return timeGetDevCaps(caps,size);}
MMRESULT WINAPI wo_timeset(UINT delay,UINT resolution,LPTIMECALLBACK callback,DWORD_PTR user,UINT flags) {return timeSetEvent(delay,resolution,callback,user,flags);}
DWORD WINAPI wo_timeget(void) {return timeGetTime();}
