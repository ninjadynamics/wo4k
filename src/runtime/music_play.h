/* What a PLAY command means for the music file (wohd.c). With FROM it is a
 * song from there on. Without, a CD drive plays on from where it is: the game
 * pauses the music with its race and sends that to continue. */
#ifndef WO_MUSIC_PLAY_H
#define WO_MUSIC_PLAY_H
enum {MUSIC_OPEN,MUSIC_RESUME,MUSIC_LEAVE};
static UINT music_play_means(BOOL from,BOOL open,DWORD mode) {
    if(from || !open)return MUSIC_OPEN;
    if(mode==MCI_MODE_PAUSE)return MUSIC_RESUME;
    return mode==MCI_MODE_PLAY?MUSIC_LEAVE:MUSIC_OPEN; /* (another song was chosen meanwhile; or it has ended) */
}
#endif
