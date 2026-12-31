#include "begin.h"
#include <sys/socket.h>
#ifndef SO_NOSIGPIPE   /* only the Mac has it; nothing here opens the socket */
#define SO_NOSIGPIPE 0
#endif
#include "mac/Daemon/status_sock.c"
char *c_reply_for(char *cmd) { return reply_for(cmd); }
