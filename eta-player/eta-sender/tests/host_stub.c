/* linux/eta-send/main.c inside another program (ETA_SEND_HOST), as BAE Sender builds it on the Mac: all it may ask for.
 * make -C mac test-host only compiles this: it fails if main.c comes to need more. */
#include "source_drv.h"
#include <stdbool.h>
#include <stddef.h>
#include <time.h>
#include "player.h"
#define ETA_SEND_HOST 1
#define HOST "the Mac"
#define RATE_HINT "play another rate"
#define Sleep(ms) nanosleep(&(struct timespec){ (ms) / 1000, (long)((ms) % 1000) * 1000000 }, NULL)
void host_name(char *out, size_t cap);
bool host_heard(void);
const char *host_state_dir(void);
#define main eta_send_run
int eta_send_run(int argc, char **argv);
#include "../linux/eta-send/main.c"
