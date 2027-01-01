/* ETA update files (.update): read, check and compare. Layout: docs/update.md; sending one: SPEC 7.5.
 * SPDX-License-Identifier: MIT
 *
 * Shared by the receivers and the sender. Nothing here allocates, does I/O or keeps state.
 * Uses third_party/monocypher (Ed25519) and third_party/sha-2. Signing is tools/eta-mkupdate.c. */
#ifndef ETA_UPDATE_H
#define ETA_UPDATE_H

#include <stddef.h>
#include <stdint.h>

#define ETA_UPD_MAGIC   "ETAUPD\0\1"   /* 8 bytes; the last is the format version */
#define ETA_UPD_HDR     180            /* the header fits one TLV; the system file follows it at once */
#define ETA_UPD_SIGNED  116            /* the signature covers the bytes before it */
#define ETA_UPD_NAME    16             /* system, board: NUL-padded, so at most 15 characters */
#define ETA_UPD_VER     32             /* version: at most 31 */
#define ETA_UPD_KEY     32             /* an Ed25519 public key */

/* Why an update is refused. Functions return 0, or one of these negated; UPDATE_RESULT carries them (SPEC 7.5).
 * From ETA_UPD_ETRIAL on, only the receiver itself can tell. */
enum {
    ETA_UPD_EHEADER = 1,   /* not an update file, damaged, or a format this program doesn't know */
    ETA_UPD_EKEY,          /* signed with a key that isn't in the list */
    ETA_UPD_ESIGNATURE,    /* the signature is wrong */
    ETA_UPD_ESYSTEM,       /* for another system */
    ETA_UPD_EBOARD,        /* for another board */
    ETA_UPD_EOLDER,        /* older than the running version, or the same */
    ETA_UPD_ESIZE,         /* larger than the place for it */
    ETA_UPD_EDATA,         /* the system file's length or SHA-256 isn't the header's */
    ETA_UPD_ETRIAL,        /* the receiver is itself on trial */
    ETA_UPD_EBUSY,         /* a stream is open, or another computer is updating */
    ETA_UPD_ENOTBEGUN,     /* piece or end without a begin, or given up: begin again */
    ETA_UPD_EWRITE,        /* the card can't be written or read back */
};

/* What UPDATE_STEP and UPDATE_RESULT carry (SPEC 7.5) */
enum { ETA_UPD_BEGIN = 1, ETA_UPD_PIECE, ETA_UPD_END, ETA_UPD_KEEP, ETA_UPD_SWITCH };             /* UPDATE_STEP; SWITCH: revision 1.20 */
enum { ETA_UPD_RECEIVING = 1, ETA_UPD_WRITING, ETA_UPD_WRITTEN, ETA_UPD_KEPT, ETA_UPD_REFUSED };   /* UPDATE_RESULT */
#define ETA_UPD_PIECE_MAX 1275

typedef struct {
    char     system[ETA_UPD_NAME], board[ETA_UPD_NAME], version[ETA_UPD_VER];   /* NUL-terminated */
    uint32_t length;       /* of the system file; never 0 */
    uint8_t  sha256[32];   /* of the system file */
    uint8_t  key_id[8];    /* the public key's first 8 bytes */
} eta_update;

/* Reads a header; len must be ETA_UPD_HDR. It checks the form only: until eta_update_verify, anyone
 * may have written what u says. 0 or -ETA_UPD_EHEADER; on failure u is all zero. */
int eta_update_parse(const uint8_t *buf, size_t len, eta_update *u);

/* The same, and the signature must be right by one of nkeys public keys. It works on a copy of buf, so
 * memory that another program can still change is safe: use u afterwards, never buf again.
 * An all-zero key (a slot not filled in) never matches: it would accept forgeries. */
int eta_update_verify(const uint8_t *buf, size_t len, const uint8_t (*keys)[ETA_UPD_KEY], size_t nkeys, eta_update *u);

/* Is u for this system and board, newer than the running version, and at most max bytes?
 * board NULL or max 0: not checked (the sender doesn't know them). */
int eta_update_allowed(const eta_update *u, const char *system, const char *board, const char *running, uint32_t max);

/* Is this the system file u describes: its length and SHA-256? For a file read in parts, use sha-256.h. */
int eta_update_data(const eta_update *u, const uint8_t *data, size_t len);

/* Versions: "1.2.0", "1.3.0-beta.1". Three numbers, then for a pre-release a word of a-z and a number.
 * No leading zeros, at most 9 digits each. Sets *order to -1, 0 or 1 as a is older than, the same as or
 * newer than b. A pre-release is older than its release. 0, or -1 (and *order 0) if either is malformed. */
int eta_version_compare(const char *a, const char *b, int *order);

/* CAPS SYSTEM, "beta-os 1.2.0": untrusted and not NUL-terminated. 0, or -1 if malformed (both then empty). */
int eta_system_parse(const uint8_t *val, size_t len, char system[ETA_UPD_NAME], char version[ETA_UPD_VER]);

/* Writes the ETA_UPD_SIGNED bytes for u into buf. -ETA_UPD_EHEADER if u wouldn't parse. For the signing tool. */
int eta_update_write(uint8_t buf[ETA_UPD_HDR], const eta_update *u);

#endif
