/*
 * libcopro: run work on the Sega Saturn's CD-Block SH-1 from your game's SH-2 code.
 *
 * What it is, for a beginner. Inside the Saturn's CD drive unit sits a third CPU, a 20 MHz Hitachi
 * SH-1, running Sega's CD firmware. When a game runs from a burned CD on a modchipped console,
 * the disc can carry a small firmware extension (the "disc extension") that the CD-Block loads at
 * boot. libcopro's extension adds three commands to the CD-Block (AB submit a job, AC ask how it
 * went, AD who are you) and a slot for one "module" of SH-1 code. Your game:
 *
 *   1. copro_init()          finds the extension and turns it on
 *   2. copro_module_load()   uploads a module (for example R3D, the overlay renderer)
 *   3. copro_put()           puts input data into the CD-Block's buffer
 *   4. copro_submit()        starts a job; the SH-1 works while your SH-2s do other things
 *   5. copro_poll()          later, checks whether it has finished
 *   6. copro_get()           fetches the results
 *
 * The CD-Block's buffer is split into 24 "partitions" (numbered 0..23), 200 sectors of 2048 bytes
 * shared between them. Data goes in through a "filter"; libcopro always uses filter n for
 * partition n. After a CD-Block reset filter n feeds partition n, but a CD library (SGL's GFS,
 * Yaul's cd-block) may rewire filters for its own reads, so call copro_claim(n) once for every
 * number you use: it sets filter n to "let everything through" and feeds it into partition n.
 * Pick numbers your game's CD loading does not use: GFS hands out low numbers first, so libcopro's
 * examples use 16..23.
 *
 * Without an SH-1 (no modchip, an emulator in high-level CD-Block mode, or a drive emulator that
 * replaces the CD-Block) copro_init() returns COPRO_E_NO_SH1. libcopro has no SH-2 version of any
 * module: the work stays on the SH-1, and the SH-2 only sends commands and moves data.
 *
 * The CD-Block is shared. Never call libcopro while another library has a CD-Block command in
 * flight (for example in the middle of a GFS file read). Call it from your main loop between
 * loads. Commands block for at most a few hundred microseconds; jobs run in the background.
 * Call it from one CPU only (the master SH-2) and never from an interrupt handler.
 */
#ifndef LIBCOPRO_H
#define LIBCOPRO_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define COPRO_SECTOR_BYTES 2048

/* Return codes. Negative is an error. */
#define COPRO_OK 0
#define COPRO_BUSY 1          /* copro_poll(): the job is still running */
#define COPRO_E_NO_SH1 -1     /* no resident firmware answered */
#define COPRO_E_TIMEOUT -2    /* the CD-Block did not answer in time */
#define COPRO_E_REJECTED -3   /* the CD-Block refused the command */
#define COPRO_E_FAILED -4     /* the job ended failed: see the result's high byte */
#define COPRO_E_ARGUMENT -5   /* bad argument (partition, size) */
#define COPRO_E_NO_SPACE -6   /* no free buffer sectors for a put */
#define COPRO_E_PACKAGE -7    /* not a module package (magic or length field wrong) */

typedef enum {
        COPRO_NONE = 0,  /* copro_init() not called */
        COPRO_SH1        /* the resident firmware answered: jobs run on the CD-Block SH-1 */
} copro_backend_t;

/* The transport: how the library reaches the CD-Block's registers. copro_saturn_port() is the
 * real hardware. Tests swap in one that drives an emulator. Byte buffers are passed as is: on the
 * Saturn, memory order is the CD-Block's order (big-endian). */
typedef struct copro_port {
        void (*write_cr)(void *ctx, const uint16_t cr[4]);   /* CR1..CR4, CR4 last */
        void (*read_cr)(void *ctx, uint16_t cr[4]);
        uint16_t (*read_hirq)(void *ctx);
        void (*write_hirq)(void *ctx, uint16_t value);       /* 0 bits clear flags, 1 bits keep */
        void (*write_data)(void *ctx, const uint8_t *bytes, uint32_t count); /* count % 4 == 0 */
        void (*read_data)(void *ctx, uint8_t *bytes, uint32_t count);        /* bytes 4-aligned */
        void (*idle)(void *ctx);                              /* called while waiting */
        void *ctx;
        uint32_t wait_polls;                                  /* polls before COPRO_E_TIMEOUT */
        uint32_t (*lock)(void *ctx);                          /* optional: mask interrupts */
        void (*unlock)(void *ctx, uint32_t state);            /* optional: restore lock()'s state */
} copro_port_t;

/* The Saturn's own CD-Block registers (0x25890000) and data port (0x25818000). */
const copro_port_t *copro_saturn_port(void);

typedef struct {
        copro_backend_t backend;
        uint8_t protocol;       /* the resident firmware's protocol version (AD) */
        uint16_t activations;   /* times the firmware was turned on since it was installed */
} copro_info_t;

/* Finds the resident firmware: AD, and if it does not answer, 93 to turn it on and AD again.
 * Returns COPRO_OK (info->backend COPRO_SH1), or COPRO_E_NO_SH1 when no firmware answers. */
int copro_init(const copro_port_t *port, copro_info_t *info);
copro_backend_t copro_backend(void);

/* A module: its package (image plus CRC, see tools/package.py) and, once loaded, its handle. Only
 * one module fits on the SH-1 at a time; loading another replaces it, and copro_module_load()
 * skips the upload when the module is already the loaded one. */
typedef struct {
        const void *package;    /* 4-byte aligned */
        uint32_t bytes;
        uint8_t handle;         /* set by copro_module_load(), 0 = not loaded */
} copro_module_t;

/* 1 when `module`'s package is the one the SH-1 holds now (loaded by copro_module_load()). */
int copro_module_loaded(const copro_module_t *module);

/* Uploads and loads a module through partition `scratch` (claimed, left empty afterwards).
 * The package must start with "DOSM" and its length field must equal `bytes`
 * (COPRO_E_PACKAGE otherwise). */
int copro_module_load(copro_module_t *module, uint8_t scratch);

/* 44 + 46: makes filter n pass every sector into partition n (see the top of this file). */
int copro_claim(uint8_t n);

/* 1 when copro_claim(n) succeeded since the last copro_release(). */
int copro_claimed(uint8_t n);

/* Ends a stretch of libcopro use (leaving a demo, changing level): waits for a running job to
 * end, then empties every partition copro_claim() claimed, so the CD-Block's buffer is all free
 * for the game's own CD reads. The module stays loaded on the SH-1. */
int copro_release(void);

/* 64: puts bytes through filter `partition` into partition `partition`. A last partial sector is
 * padded with zeros. data 4-byte aligned, bytes a multiple of 4, at most 200 sectors (the whole
 * buffer). */
int copro_put(uint8_t partition, const void *data, uint32_t bytes);

/* 61: gets `sectors` sectors from `position` of `partition` into data (4-byte aligned). */
int copro_get(uint8_t partition, uint16_t position, uint16_t sectors, void *data);

/* 62: deletes every sector of `partition`. */
int copro_delete(uint8_t partition);

/* 51: how many sectors `partition` holds, or a negative error. */
int copro_sectors(uint8_t partition);

/* AB: starts a job of the module with a 32-bit argument (its meaning is the module's). One job at
 * a time, and only for the module loaded last (COPRO_E_ARGUMENT otherwise). Returns at once. */
int copro_submit(const copro_module_t *module, uint32_t argument);

/* Checks the job without waiting: COPRO_BUSY, COPRO_OK (done, *result set) or COPRO_E_FAILED
 * (*result = reason << 24 | detail). Other errors leave the job running: poll again later. */
int copro_poll(uint32_t *result);

/* OK and FAILED close the job; ARGUMENT means no job was open.
   TIMEOUT and REJECTED leave it open. */
/* 1 when copro_poll()'s return value means the job is over (or no job was running). */
static inline int copro_job_ended(int poll_result)
{
        return poll_result == COPRO_OK || poll_result == COPRO_E_FAILED || poll_result == COPRO_E_ARGUMENT;
}

/* Waits for the job: copro_poll() until it is not busy. */
int copro_wait(uint32_t *result);

/* Low level: sends a command and reads the answer. wait_flags (HIRQ bits) are waited for too.
 * Waits for CMOK before it writes CR1..CR4. A WAIT or REJECT status gives COPRO_E_REJECTED. */
int copro_command(const uint16_t cr[4], uint16_t wait_flags, uint16_t answer[4]);

#ifdef __cplusplus
}
#endif

#endif
