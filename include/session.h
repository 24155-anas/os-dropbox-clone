#ifndef SESSION_H
#define SESSION_H

// Handles one client from first command until QUIT or disconnect.
// Does not close fd; the caller does.
void session_run(int fd);

#endif
