/*
 * libcopro core: CD-Block commands and the job protocol. See copro.h for the big picture.
 *
 * How one CD-Block command works (the same for Sega's own commands and the extension's AB/AC/AD):
 *   1. Wait for CMOK: the CD-Block has answered the previous command. Mask interrupts.
 *   2. Clear CMOK (and any flag we will wait on) in HIRQ by writing a 0 into its bit.
 *   3. Write the command into CR1..CR4. Writing CR4 hands it to the SH-1.
 *   4. Wait for CMOK: the SH-1 has written its answer into CR1..CR4.
 *   5. Read CR1..CR4 and restore the interrupt mask. CR1's high byte is the status: 0xFF means
 *      rejected, bit 7 means "busy, try again", anything else is the drive status and the command
 *      was taken.
 */
#include "copro.h"

#define HIRQ_CMOK 0x0001
#define HIRQ_DRDY 0x0002
#define HIRQ_ESEL 0x0040
#define HIRQ_EHST 0x0080
#define HIRQ_MPED 0x0800

#define STATUS_WAIT_OR_REJECT 0x8000

#define CMD_GET_STATUS 0x0000
#define CMD_END_TRANSFER 0x0600
#define CMD_SET_FILTER_MODE 0x4400
#define CMD_SET_FILTER_CONNECTION 0x4600
#define CMD_GET_SECTOR_COUNT 0x5100
#define CMD_GET_SECTOR_DATA 0x6100
#define CMD_DELETE_SECTOR_DATA 0x6200
#define CMD_PUT_SECTOR_DATA 0x6400
#define CMD_MPEG_INIT 0x9300
#define CMD_JOB_SUBMIT 0xAB00
#define CMD_JOB_STATUS 0xAC00
#define CMD_IDENTIFY 0xAD00

#define FILTER_MODE_INIT 0x80
#define FILTER_CONNECT_TRUE 0x01
#define FILTER_NONE 0xFF

#define PARTITIONS 24
#define BUFFER_SECTORS 200
#define MODULE_MAX_BYTES 16384
#define PACKAGE_MIN_BYTES 16
#define PROBE_POLLS_SHIFT 4

#define OP_LOAD 1
#define JOB_DONE 3
#define JOB_FAILED 4
#define JOB_ID 1

static const copro_port_t *port;
static copro_backend_t backend = COPRO_NONE;
static uint8_t loaded_handle;
static const void *loaded_package;
static int job_open;
static uint32_t claimed;           /* bit n: copro_claim(n) was called */

copro_backend_t copro_backend(void)
{
        return backend;
}

static uint16_t read_hirq(void)
{
        return port->read_hirq(port->ctx);
}

static void clear_hirq(uint16_t flags)
{
        port->write_hirq(port->ctx, (uint16_t)~flags);
}

static void idle(void)
{
        if (port->idle)
                port->idle(port->ctx);
}

static uint32_t lock(void)
{
        return port->lock ? port->lock(port->ctx) : 0;
}

static void unlock(uint32_t state)
{
        if (port->unlock)
                port->unlock(port->ctx, state);
}

static int is_aligned(const void *p)
{
        return ((uintptr_t)p & 3) == 0;
}

static int wait_flags(uint16_t flags)
{
        uint32_t n;
        for (n = 0; n < port->wait_polls; n++) {
                if (read_hirq() & flags)
                        return COPRO_OK;
                idle();
        }
        return COPRO_E_TIMEOUT;
}

static int wait_flags_locked(uint16_t flags, uint32_t polls)
{
        uint32_t n;
        for (n = 0; n < polls; n++) {
                if (read_hirq() & flags)
                        return COPRO_OK;
        }
        return COPRO_E_TIMEOUT;
}

static int lock_when_ready(uint32_t *state)
{
        uint32_t n;
        for (n = 0; n < port->wait_polls; n++) {
                /* CMOK=1: the CD-Block is ready for a command. The test runs under the lock (interrupts
                 * masked on Saturn), so no ISR can send one between this test and our CR writes. */
                *state = lock();
                if (read_hirq() & HIRQ_CMOK)
                        return COPRO_OK;
                unlock(*state);
                idle();
        }
        return COPRO_E_TIMEOUT;
}

static int send_locked(const uint16_t cr[4], uint16_t clear, uint16_t answer[4], uint32_t polls)
{
        int r;
        /* Clear CMOK and the wait flags first: a stale flag would end the wait early. */
        clear_hirq(HIRQ_CMOK | clear);
        /* CR4 is written last; that write starts the command on the SH-1. */
        port->write_cr(port->ctx, cr);
        r = wait_flags_locked(HIRQ_CMOK, polls);
        if (r == COPRO_OK)
                port->read_cr(port->ctx, answer);
        return r;
}

static int exchange(const uint16_t cr[4], uint16_t clear, uint16_t answer[4], uint32_t polls)
{
        uint32_t state;
        int r = lock_when_ready(&state);
        if (r)
                return r;
        r = send_locked(cr, clear, answer, polls);
        unlock(state);
        return r;
}

/* An emulated CD-Block that ignores an unknown command never sets CMOK again, and SGL's CDC
 * library then refuses every later command. Every CD-Block answers 00 and sets CMOK. */
static int resync(void)
{
        static const uint16_t cmd[4] = { CMD_GET_STATUS, 0, 0, 0 };
        uint16_t a[4];
        /* No CMOK pre-check on purpose: resync only runs after the AD probe timed out. */
        uint32_t state = lock();
        int r = send_locked(cmd, 0, a, port->wait_polls);
        unlock(state);
        return r;
}

static int command(const uint16_t cr[4], uint16_t wait, uint16_t answer[4], uint32_t polls)
{
        uint16_t a[4];
        int r;

        if (!port)
                return COPRO_E_NO_SH1;
        r = exchange(cr, wait, a, polls);
        if (r)
                return r;
        if (answer) {
                answer[0] = a[0];
                answer[1] = a[1];
                answer[2] = a[2];
                answer[3] = a[3];
        }
        /* Bit 15 covers both reject (CR1 high byte 0xFF) and WAIT (bit 7 of the high byte). */
        if (a[0] & STATUS_WAIT_OR_REJECT)
                return COPRO_E_REJECTED;
        return wait ? wait_flags(wait) : COPRO_OK;
}

int copro_command(const uint16_t cr[4], uint16_t wait, uint16_t answer[4])
{
        return command(cr, wait, answer, port ? port->wait_polls : 0);
}

/* Stock firmware rejects AD at once and the extension answers at once. The short wait only
 * matters on CD-Blocks that ignore unknown commands. */
static int identify(copro_info_t *info)
{
        static const uint16_t cmd[4] = { CMD_IDENTIFY, 0, 0, 0 };
        uint16_t a[4];
        int r = command(cmd, 0, a, port->wait_polls >> PROBE_POLLS_SHIFT);
        if (r == COPRO_E_TIMEOUT)
                resync();
        if (r)
                return r;
        /* "DOSE" in CR3:CR4 and a protocol version the library knows. */
        if (a[2] != 0x444F || a[3] != 0x5345 || (a[0] & 0xFF) < 2)
                return COPRO_E_NO_SH1;
        /* CR1 low byte is the protocol version; CR2 is the activation count. */
        info->protocol = (uint8_t)(a[0] & 0xFF);
        info->activations = a[1];
        return COPRO_OK;
}

static int switch_firmware_on(void)
{
        static const uint16_t cmd[4] = { CMD_MPEG_INIT, 0x0001, 0, 0 };
        return copro_command(cmd, HIRQ_MPED, 0);
}

int copro_init(const copro_port_t *p, copro_info_t *info)
{
        copro_info_t dummy;
        int r;

        if (!info)
                info = &dummy;
        port = p;
        loaded_handle = 0;
        loaded_package = 0;
        job_open = 0;
        backend = info->backend = COPRO_NONE;
        info->protocol = 0;
        info->activations = 0;
        if (!port)
                return COPRO_E_NO_SH1;
        /* Already on (a second init, or a game that restarted)? */
        r = identify(info);
        /* 93 turns the installed firmware on; its end is signalled with MPED. Without the
         * extension the stock firmware rejects 93 (no MPEG card): no SH-1 to work with. If AD
         * got no answer at all, 93 is not sent. */
        if (r != COPRO_OK && r != COPRO_E_TIMEOUT && switch_firmware_on() == COPRO_OK)
                r = identify(info);
        if (r != COPRO_OK)
                return COPRO_E_NO_SH1;
        backend = info->backend = COPRO_SH1;
        return COPRO_OK;
}

/* 06: closes the data transfer. The CD-Block sets EHST when it is done, and EHST stays set:
 * SGL's CDC library only issues its next sector command while EHST is set. */
static int end_transfer(void)
{
        static const uint16_t cmd[4] = { CMD_END_TRANSFER, 0, 0, 0 };
        int r = copro_command(cmd, HIRQ_EHST, 0);
        /* The CD-Block only ever sets its flags; the Saturn clears them. A DRDY left set would tell
         * the next reader (a GFS or Yaul sector read) that its data is ready before it is. */
        clear_hirq(HIRQ_DRDY);
        return r;
}

static void write_zeros(uint32_t bytes)
{
        static const uint32_t zeros[16];
        while (bytes) {
                uint32_t n = bytes < sizeof zeros ? bytes : sizeof zeros;
                port->write_data(port->ctx, (const uint8_t *)zeros, n);
                bytes -= n;
        }
}

int copro_put(uint8_t partition, const void *data, uint32_t bytes)
{
        uint16_t cr[4];
        uint32_t sectors = (bytes + COPRO_SECTOR_BYTES - 1) / COPRO_SECTOR_BYTES;
        int r;

        if (partition >= PARTITIONS || sectors == 0 || sectors > BUFFER_SECTORS || (bytes & 3) ||
            !is_aligned(data))
                return COPRO_E_ARGUMENT;
        cr[0] = CMD_PUT_SECTOR_DATA;
        cr[1] = 0;
        cr[2] = (uint16_t)(partition << 8);   /* the filter; filter n feeds partition n */
        cr[3] = (uint16_t)sectors;
        /* The firmware answers, then sets DRDY when the data port is open, or EHST at once when
         * there are not enough free sectors. */
        r = copro_command(cr, HIRQ_DRDY | HIRQ_EHST, 0);
        if (r)
                return r;
        if (!(read_hirq() & HIRQ_DRDY)) {
                end_transfer();  /* the answer opened a transfer that nothing runs: close it */
                return COPRO_E_NO_SPACE;
        }
        port->write_data(port->ctx, (const uint8_t *)data, bytes);
        /* The firmware files a sector only once all 2048 bytes arrived: pad the last one. */
        write_zeros(sectors * COPRO_SECTOR_BYTES - bytes);
        return end_transfer();
}

int copro_get(uint8_t partition, uint16_t position, uint16_t sectors, void *data)
{
        uint16_t cr[4];
        int r;

        if (partition >= PARTITIONS || sectors == 0 || sectors > BUFFER_SECTORS || !is_aligned(data))
                return COPRO_E_ARGUMENT;
        cr[0] = CMD_GET_SECTOR_DATA;
        cr[1] = position;
        cr[2] = (uint16_t)(partition << 8);
        cr[3] = sectors;
        r = copro_command(cr, HIRQ_DRDY, 0);
        if (r)
                return r;
        port->read_data(port->ctx, (uint8_t *)data, (uint32_t)sectors * COPRO_SECTOR_BYTES);
        return end_transfer();
}

int copro_claim(uint8_t n)
{
        /* 44 with mode bit 7: initialise filter n (no frame range, no subheader test, mode 0),
         * so every sector passes. */
        uint16_t mode[4] = { CMD_SET_FILTER_MODE | FILTER_MODE_INIT, 0, 0, 0 };
        /* 46 with flag bit 0: connect filter n's "true" output to partition n. */
        uint16_t conn[4] = { CMD_SET_FILTER_CONNECTION | FILTER_CONNECT_TRUE, 0, 0, 0 };
        int r;

        if (n >= PARTITIONS)
                return COPRO_E_ARGUMENT;
        mode[2] = (uint16_t)(n << 8);
        conn[1] = (uint16_t)(n << 8 | FILTER_NONE);  /* CR2: partition, false output (ff = none) */
        conn[2] = (uint16_t)(n << 8);
        r = copro_command(mode, HIRQ_ESEL, 0);
        if (r == COPRO_OK)
                r = copro_command(conn, HIRQ_ESEL, 0);
        if (r == COPRO_OK)
                claimed |= 1u << n;
        return r;
}

int copro_claimed(uint8_t n)
{
        return n < PARTITIONS && (claimed & (1u << n)) != 0;
}

int copro_delete(uint8_t partition)
{
        uint16_t cr[4] = { CMD_DELETE_SECTOR_DATA, 0, 0, 0xFFFF };
        int n;
        if (partition >= PARTITIONS)
                return COPRO_E_ARGUMENT;
        /* The firmware rejects 62 on an empty partition, so an empty one counts as done. */
        n = copro_sectors(partition);
        if (n <= 0)
                return n;
        cr[2] = (uint16_t)(partition << 8);
        return copro_command(cr, HIRQ_EHST, 0);
}

int copro_sectors(uint8_t partition)
{
        uint16_t cr[4] = { CMD_GET_SECTOR_COUNT, 0, 0, 0 }, a[4];
        int r;
        if (partition >= PARTITIONS)
                return COPRO_E_ARGUMENT;
        cr[2] = (uint16_t)(partition << 8);
        r = copro_command(cr, 0, a);
        return r ? r : (int)a[3];
}

/* MPED is cleared here and set by the firmware when the job ends. */
static int start_job(uint8_t operation, uint32_t argument)
{
        uint16_t cr[4];
        int r;
        cr[0] = (uint16_t)(CMD_JOB_SUBMIT | operation);
        cr[1] = JOB_ID;
        cr[2] = (uint16_t)(argument >> 16);
        cr[3] = (uint16_t)argument;
        clear_hirq(HIRQ_MPED);
        r = copro_command(cr, 0, 0);
        if (r == COPRO_OK)
                job_open = 1;
        return r;
}

int copro_poll(uint32_t *result)
{
        static const uint16_t cmd[4] = { CMD_JOB_STATUS, 0, 0, 0 };
        uint16_t a[4];
        uint8_t state;
        int r;

        if (!job_open)
                return COPRO_E_ARGUMENT;
        /* MPED is read from HIRQ, which costs no command; AC is only sent once it is set. */
        if (!(read_hirq() & HIRQ_MPED))
                return COPRO_BUSY;
        r = copro_command(cmd, 0, a);
        if (r)
                return r;
        state = (uint8_t)a[0];
        if (a[1] != JOB_ID || (state != JOB_DONE && state != JOB_FAILED))
                return COPRO_BUSY; /* MPED from something else */
        job_open = 0;
        if (result)
                *result = (uint32_t)a[2] << 16 | a[3];
        return state == JOB_DONE ? COPRO_OK : COPRO_E_FAILED;
}

int copro_wait(uint32_t *result)
{
        uint32_t n;
        int r;
        if (!job_open)
                return COPRO_E_ARGUMENT;
        for (n = 0; n < port->wait_polls; n++) {
                r = copro_poll(result);
                if (r != COPRO_BUSY)
                        return r;
                idle();
        }
        return COPRO_E_TIMEOUT;
}

int copro_module_loaded(const copro_module_t *module)
{
        return loaded_package != 0 && module->package == loaded_package;
}

int copro_submit(const copro_module_t *module, uint32_t argument)
{
        if (backend != COPRO_SH1 || job_open || !module->handle || !copro_module_loaded(module) ||
            module->handle != loaded_handle)
                return COPRO_E_ARGUMENT;
        return start_job(module->handle, argument);
}

static uint32_t read_be32(const uint8_t *p)
{
        return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static int check_package(const void *package, uint32_t bytes)
{
        const uint8_t *p = (const uint8_t *)package;
        if (!p || !is_aligned(p) || bytes < PACKAGE_MIN_BYTES || bytes > MODULE_MAX_BYTES || (bytes & 3))
                return COPRO_E_ARGUMENT;
        if (p[0] != 'D' || p[1] != 'O' || p[2] != 'S' || p[3] != 'M' || read_be32(p + 8) != bytes)
                return COPRO_E_PACKAGE;
        return COPRO_OK;
}

static int upload(const copro_module_t *module, uint8_t scratch)
{
        int r = copro_claim(scratch);
        if (r == COPRO_OK)
                r = copro_delete(scratch);
        if (r == COPRO_OK)
                r = copro_put(scratch, module->package, module->bytes);
        return r;
}

int copro_module_load(copro_module_t *module, uint8_t scratch)
{
        uint32_t result = 0;
        int r;

        if (backend != COPRO_SH1)
                return COPRO_E_NO_SH1;
        if (module->handle && copro_module_loaded(module) && loaded_handle == module->handle)
                return COPRO_OK;
        if (job_open)
                return COPRO_E_ARGUMENT;
        r = check_package(module->package, module->bytes);
        if (r)
                return r;
        /* The upload overwrites whatever module the SH-1 holds, even if it fails half way. */
        module->handle = 0;
        loaded_handle = 0;
        loaded_package = 0;
        r = upload(module, scratch);
        if (r)
                return r;
        r = start_job(OP_LOAD, (uint32_t)scratch << 24);
        if (r == COPRO_OK)
                r = copro_wait(&result);
        copro_delete(scratch);
        if (r)
                return r;
        module->handle = (uint8_t)result;
        loaded_handle = module->handle;
        loaded_package = module->package;
        return COPRO_OK;
}

int copro_release(void)
{
        uint32_t result;
        int n, r = COPRO_OK;

        if (!port)
                return COPRO_OK;
        /* A job still running would file sectors into a partition after we empty it, so wait for
         * it to end first. (The SH-1 checks for a stop between passes; a job is a frame's work.) */
        if (job_open)
                r = copro_wait(&result);
        if (r == COPRO_E_FAILED)
                r = COPRO_OK;   /* it ended; how doesn't matter any more */
        for (n = 0; n < PARTITIONS; n++) {
                if (claimed & (1u << n)) {
                        int d = copro_delete((uint8_t)n);
                        if (d && r == COPRO_OK)
                                r = d;
                }
        }
        claimed = 0;
        return r;
}
