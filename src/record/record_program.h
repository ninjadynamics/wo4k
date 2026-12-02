/* wo4k-video.exe --record: see record_program.c. */
#ifndef WO_RECORD_PROGRAM_H
#define WO_RECORD_PROGRAM_H

#include <wchar.h>

/* argv[0] is the program, or --record. Returns the exit code. */
int record_program(int argc, wchar_t **argv);

#endif
