/* XPC services and messages (design item 37). SPDX-License-Identifier: MIT
 *
 * Every message is an XPC dictionary with key "type" (string). Replies are
 * dictionaries; a failed request gets "error" (string). */
#ifndef ETA_XPC_H
#define ETA_XPC_H

/* For the plug-in (listed in the driver's AudioServerPlugIn_MachServices). */
#define ETA_XPC_SERVICE        "com.etaaudio.etad"
/* For the eta command. status/histo_dump: anyone. pair_reset/play_*: root or admin. */
#define ETA_XPC_CLI_SERVICE    "com.etaaudio.etad.cli"

#define ETA_XPC_TYPE           "type"
#define ETA_XPC_ERROR          "error"

/* Plug-in -> etad. Reply: "shmem" (xpc_shmem of a eta_shm), "layout_version" (uint64). */
#define ETA_XPC_ATTACH         "attach"
#define ETA_XPC_SHMEM          "shmem"
#define ETA_XPC_LAYOUT         "layout_version"

/* eta -> etad. */
#define ETA_XPC_STATUS         "status"       /* reply: "json" (string): the status object, see docs/status-socket.md style */
#define ETA_XPC_HISTO_DUMP     "histo_dump"   /* reply: "csv" (string) */
#define ETA_XPC_PAIR_RESET     "pair_reset"   /* reply: empty on success */
#define ETA_XPC_PLAY_START     "play_start"   /* keys below; reply: empty on success */
#define ETA_XPC_PLAY_STOP      "play_stop"
#define ETA_XPC_UPDATE         "update"       /* "fd": an update file for the receiver; reply: empty once it starts. Then watch "update" in status */
#define ETA_XPC_P_ASK          "ask"          /* bool, update: start nothing; reply: "version", what the file would install, or the error */
#define ETA_XPC_VERSION        "version"
#define ETA_XPC_SWITCH         "switch"       /* "system": the receiver starts this other system on its card ("rx_other" in status); reply: empty once it starts. Then watch "switch" in status */
#define ETA_XPC_P_SYSTEM       "system"

/* play_start keys */
#define ETA_XPC_P_SOURCE       "source"       /* "testsignal" or "file" */
#define ETA_XPC_P_SEED         "seed"         /* uint64, testsignal */
#define ETA_XPC_P_FD           "fd"           /* xpc_fd, file: an open stereo PCM WAV. The CLI opens it as the user:
                                               * etad runs as _eta and macOS privacy rules keep it out of ~/Downloads etc. */
#define ETA_XPC_P_NAME         "name"         /* string, file: for status display */
#define ETA_XPC_P_FILES        "files"        /* array of dictionaries { fd, name }: the queue, in order (up to 200) */
#define ETA_XPC_P_START        "start"        /* uint64, files: the queue index to begin with (default 0) */
#define ETA_XPC_P_FORMAT       "format"       /* string S16|S24|S32, testsignal */
#define ETA_XPC_P_RATE         "rate"         /* uint64, testsignal */
#define ETA_XPC_P_SECONDS      "seconds"      /* double, 0 = until stopped or end of file */

#endif
