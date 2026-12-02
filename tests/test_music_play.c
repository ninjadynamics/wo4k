/* Included by test_render_init.c: pausing a race and going on with it does
 * not begin its song again. */
#include <mmsystem.h>
#include "../src/runtime/music_play.h"
static void test_music_play(void){
    /* A song, from where the game says: whatever there is now. */
    if(music_play_means(TRUE,FALSE,0)!=MUSIC_OPEN || music_play_means(TRUE,TRUE,MCI_MODE_PLAY)!=MUSIC_OPEN ||
       music_play_means(TRUE,TRUE,MCI_MODE_PAUSE)!=MUSIC_OPEN)ExitProcess(854);
    /* On with it: from where it was. */
    if(music_play_means(FALSE,TRUE,MCI_MODE_PAUSE)!=MUSIC_RESUME)ExitProcess(855);
    /* Another was chosen in the pause menu, and plays already. */
    if(music_play_means(FALSE,TRUE,MCI_MODE_PLAY)!=MUSIC_LEAVE)ExitProcess(856);
    /* None open, or it has ended, or nobody knows. */
    if(music_play_means(FALSE,FALSE,MCI_MODE_PAUSE)!=MUSIC_OPEN || music_play_means(FALSE,TRUE,MCI_MODE_STOP)!=MUSIC_OPEN ||
       music_play_means(FALSE,TRUE,0)!=MUSIC_OPEN)ExitProcess(857);
}
