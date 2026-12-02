/* JSON-lines breadcrumbs in <mod root>\logs\record.log, like the movie
 * player's; the launcher attaches them to its diagnostics. */
#ifndef WO_RECORD_LOG_H
#define WO_RECORD_LOG_H

#include <stdbool.h>
#include <stdint.h>

/* Creates <mod root>\logs if needed and starts a new log. A log that cannot
 * be written is done without. NULL: no log (the probe prints instead). */
void record_log_open(const wchar_t *mod_root);
void record_log_text(const char *event, const wchar_t *text);
void record_log_number(const char *event, int64_t number);
/* A failed call: what was tried, and its result. */
void record_log_failed(const char *event, const char *what, long result);

#endif
