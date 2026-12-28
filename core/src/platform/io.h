/*
 * io.h - what an app calls instead of platform_present and
 * platform_wait_event: the same, written to the system trace (trace.h) when
 * it is on.
 */
#ifndef MB_PLATFORM_IO_H
#define MB_PLATFORM_IO_H

#include "platform.h"

/* The first picture shown also says that a new version of the app works
 * (apps/sync/packaging/trial.sh). */
void io_present(const Canvas *c, Rect r, RefreshMode mode);
bool io_wait_event(Event *ev, int timeout_ms);

#endif
