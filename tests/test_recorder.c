/* Included by test_render_init.c: the recorder's command line, and a recorder
 * that is not there. */
static BOOL recorder_test_has(const WCHAR *text,const WCHAR *part){
    for(;*text;++text){UINT n=0;while(part[n] && text[n]==part[n])++n;if(!part[n])return TRUE;}
    return FALSE;
}
static void test_recorder(void){
    static WCHAR kept[MAX_PATH],command[MAX_PATH*4],executable[MAX_PATH];
    for(UINT i=0;i<MAX_PATH;++i)kept[i]=movie_root[i];
    const WCHAR *root=L"C:\\no such folder\\wobble\\";UINT n=0;while((movie_root[n]=root[n]))++n;
    record_stop=(HANDLE)(UINT_PTR)88;
    n=0;while((executable[n]=root[n]))++n;
    if(!record_command(command,MAX_PATH*4,executable,(HWND)(UINT_PTR)4660))ExitProcess(841);
    if(!recorder_test_has(command,L"\"C:\\no such folder\\wobble\\\" --record --game-root \"C:\\no such folder\\wobble\\.\" --game-pid ") ||
       !recorder_test_has(command,L" --window 4660 --stop-event 88"))ExitProcess(842);
    if(record_command(command,40,executable,0))ExitProcess(843); /* it does not fit */
    /* A recorder that is not there: off again, and nothing left behind. */
    record_stop=CreateEventW(0,TRUE,FALSE,0);record_state=RECORD_STARTING;
    record_launch(0);
    if(record_state!=RECORD_OFF || record_stop || record_process)ExitProcess(844);
    for(UINT i=0;i<MAX_PATH;++i)movie_root[i]=kept[i];
}
