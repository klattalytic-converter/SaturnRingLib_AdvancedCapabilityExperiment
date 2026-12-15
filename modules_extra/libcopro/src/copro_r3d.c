/*
 * copro_r3d: the SH-2 side of the R3D overlay renderer. See copro_r3d.h for the overview.
 */
#include "copro_r3d.h"
#include "r3d_core.h"     /* R3D_SCRATCH_BLOCKS: the scratch sectors a job borrows (no code from it) */

enum { IDLE, RUNNING };

/* Big-endian stores: the record must read the same on the SH-1 whatever CPU wrote it (the tests
 * build frames on a PC). */
static void put16(uint8_t *p, uint16_t v)
{
        p[0] = (uint8_t)(v >> 8);
        p[1] = (uint8_t)v;
}

static void put32(uint8_t *p, uint32_t v)
{
        put16(p, (uint16_t)(v >> 16));
        put16(p + 2, (uint16_t)v);
}

static uint16_t get16(const uint8_t *p)
{
        return (uint16_t)(p[0] << 8 | p[1]);
}

uint32_t copro_r3d_image_bytes(uint16_t width, uint16_t height, uint8_t format)
{
        uint32_t row = (uint32_t)width * (format == R3D_FORMAT_INDEX8 ? 1 : 2);
        uint32_t rows, sectors;
        if (row == 0 || row > R3D_SECTOR_BYTES)
                return 0;
        rows = R3D_SECTOR_BYTES / row;           /* rows that fit in one sector */
        sectors = (height + rows - 1) / rows;
        return sectors * R3D_SECTOR_BYTES;
}

int copro_r3d_init(copro_r3d_t *r, const void *package, uint32_t bytes)
{
        int e;

        r->module.package = package;
        r->module.bytes = bytes;
        r->module.handle = 0;
        r->input = 22;
        r->output = 23;
        r->scratch = 21;
        r->state = IDLE;
        r->image = 0;
        r->image_bytes = 0;
        r->sectors = 0;
        r->result = 0;
        if (copro_backend() != COPRO_SH1)
                return COPRO_E_NO_SH1;
        /* Filters 21..23 pass everything into partitions 21..23, then the module goes up. */
        if ((e = copro_claim(r->scratch)) || (e = copro_claim(r->input)) || (e = copro_claim(r->output)))
                return e;
        return copro_module_load(&r->module, r->scratch);
}

int copro_r3d_resident(copro_r3d_t *r, uint8_t partition, const void *data, uint32_t bytes)
{
        int e;
        (void)r;
        if (partition >= 24 || bytes == 0)
                return COPRO_E_ARGUMENT;
        if ((e = copro_claim(partition)) || (e = copro_delete(partition)))
                return e;
        return copro_put(partition, data, bytes);
}

int copro_r3d_begin(copro_r3d_t *r, const void *frame, void *image, uint32_t image_bytes)
{
        const uint8_t *h = (const uint8_t *)frame;
        uint32_t need, argument;
        int e;

        if (r->state == RUNNING || ((uintptr_t)image & 3))
                return COPRO_E_ARGUMENT;  /* one frame at a time: poll the last one first */
        need = copro_r3d_image_bytes(get16(h + R3D_FH_WIDTH), get16(h + R3D_FH_HEIGHT), h[R3D_FH_FORMAT]);
        if (need == 0 || need > image_bytes)
                return COPRO_E_ARGUMENT;
        r->image = (uint8_t *)image;
        r->image_bytes = image_bytes;
        r->sectors = (uint16_t)(need / R3D_SECTOR_BYTES);
        r->result = 0;
        /* Empty the input and output partitions, put the frame record, start the job. The job's
         * limit is the image sectors plus the R3D_SCRATCH_BLOCKS (8) scratch sectors R3D borrows while it draws. */
        if ((e = copro_delete(r->input)) || (e = copro_delete(r->output)) ||
            (e = copro_put(r->input, frame, R3D_SECTOR_BYTES)))
                return e;
        argument = (uint32_t)r->input << 24 | (uint32_t)r->output << 16 | (uint32_t)(r->sectors + R3D_SCRATCH_BLOCKS);
        e = copro_submit(&r->module, argument);
        if (e == COPRO_OK)
                r->state = RUNNING;
        return e;
}

static int fetch_image(copro_r3d_t *r, int e)
{
        r->state = IDLE;
        if (e != COPRO_OK)
                return e;
        /* Done: the image is r->sectors sectors at the start of the output partition. */
        if ((r->result & 0xFF) != r->sectors)
                return COPRO_E_FAILED;
        /* copro_get fills the image with 32-bit data-port reads, so it must be 4-byte aligned. */
        e = copro_get(r->output, 0, r->sectors, r->image);
        copro_delete(r->output);
        copro_delete(r->input);
        return e;
}

int copro_r3d_poll(copro_r3d_t *r)
{
        int e;

        if (r->state != RUNNING)
                return COPRO_E_ARGUMENT;
        e = copro_poll(&r->result);
        return copro_job_ended(e) ? fetch_image(r, e) : e;
}

int copro_r3d_wait(copro_r3d_t *r)
{
        int e;

        if (r->state != RUNNING)
                return COPRO_E_ARGUMENT;
        e = copro_wait(&r->result);
        return copro_job_ended(e) ? fetch_image(r, e) : e;
}

/* ---- Frame record builder ---- */

void r3d_frame_begin(r3d_frame_t *f, void *sector, uint16_t width, uint16_t height, uint8_t format,
                     int16_t focal, int16_t cx, int16_t cy, int16_t near_z, uint8_t zshift)
{
        uint8_t *p = (uint8_t *)sector;
        int i;
        for (i = 0; i < R3D_SECTOR_BYTES; i++)
                p[i] = 0;
        put32(p + R3D_FH_MAGIC, R3D_FRAME_MAGIC);
        put16(p + R3D_FH_WIDTH, width);
        put16(p + R3D_FH_HEIGHT, height);
        p[R3D_FH_FORMAT] = format;
        put16(p + R3D_FH_FOCAL, (uint16_t)focal);
        put16(p + R3D_FH_CX, (uint16_t)cx);
        put16(p + R3D_FH_CY, (uint16_t)cy);
        put16(p + R3D_FH_NEAR, (uint16_t)near_z);
        p[R3D_FH_ZSHIFT] = zshift;
        f->p = p;
        f->used = R3D_FH_BYTES;
        f->commands = 0;
        f->full = 0;
}

void r3d_frame_wireframe(r3d_frame_t *f, uint16_t color)
{
        f->p[R3D_FH_FLAGS] |= R3D_FRAME_WIREFRAME;
        put16(f->p + R3D_FH_WIRE, color);
}

void r3d_frame_clear(r3d_frame_t *f, uint16_t color)
{
        f->p[R3D_FH_FLAGS] |= R3D_FRAME_CLEAR_COLOR;
        put16(f->p + R3D_FH_CLEAR, color);
}

/* Opens a command of `bytes` bytes (a multiple of 4): op, size in words. Returns its start, or 0
 * when it does not fit. */
static uint8_t *command(r3d_frame_t *f, uint8_t op, uint32_t bytes)
{
        uint8_t *c;
        if (bytes > 1020 || f->used + bytes > R3D_SECTOR_BYTES) {
                f->full = 1;
                return 0;
        }
        c = f->p + f->used;
        c[0] = op;
        c[1] = (uint8_t)(bytes / 4);
        f->used = (uint16_t)(f->used + bytes);
        f->commands++;
        return c;
}

int r3d_frame_materials(r3d_frame_t *f, uint8_t partition, uint16_t position)
{
        uint8_t *c = command(f, R3D_OP_MATERIALS, R3D_MATERIALS_BYTES);
        if (!c)
                return -1;
        c[2] = partition;
        put16(c + 4, position);
        return 0;
}

int r3d_frame_light(r3d_frame_t *f, int16_t lx, int16_t ly, int16_t lz, int16_t ambient)
{
        uint8_t *c = command(f, R3D_OP_LIGHT, R3D_LIGHT_BYTES);
        if (!c)
                return -1;
        put16(c + 4, (uint16_t)lx);
        put16(c + 6, (uint16_t)ly);
        put16(c + 8, (uint16_t)lz);
        put16(c + 10, (uint16_t)ambient);
        return 0;
}

int r3d_frame_mesh(r3d_frame_t *f, uint8_t partition, uint16_t position, uint8_t material_base,
                   const int16_t m[12])
{
        uint8_t *c = command(f, R3D_OP_MESH, R3D_MESH_BYTES);
        int i;
        if (!c)
                return -1;
        c[2] = partition;
        c[3] = material_base;
        for (i = 0; i < 12; i++)
                put16(c + 4 + 2 * i, (uint16_t)m[i]);
        put16(c + 28, position);
        return 0;
}

/* A command holds a 4-byte header (op, size, u16 count) and then its records. */
#define SPHERES_PER_COMMAND ((1020 - 4) / R3D_SPHERE_BYTES)
#define PRIMS2D_PER_COMMAND ((1020 - 4) / R3D_PRIM2D_BYTES)

int r3d_frame_spheres(r3d_frame_t *f, const r3d_sphere_t *s, uint16_t count)
{
        while (count) {
                uint16_t n = count < SPHERES_PER_COMMAND ? count : SPHERES_PER_COMMAND, i;
                uint8_t *c = command(f, R3D_OP_SPHERES, 4u + (uint32_t)n * R3D_SPHERE_BYTES);
                if (!c)
                        return -1;
                put16(c + 2, n);
                for (i = 0; i < n; i++, s++) {
                        uint8_t *e = c + 4 + i * R3D_SPHERE_BYTES;
                        put16(e, (uint16_t)s->x);
                        put16(e + 2, (uint16_t)s->y);
                        put16(e + 4, (uint16_t)s->z);
                        put16(e + 6, (uint16_t)s->radius);
                        e[8] = s->material;
                }
                count = (uint16_t)(count - n);
        }
        return 0;
}

int r3d_frame_prims2d(r3d_frame_t *f, const r3d_prim2d_t *p, uint16_t count)
{
        while (count) {
                uint16_t n = count < PRIMS2D_PER_COMMAND ? count : PRIMS2D_PER_COMMAND, i;
                uint8_t *c = command(f, R3D_OP_PRIMS2D, 4u + (uint32_t)n * R3D_PRIM2D_BYTES);
                if (!c)
                        return -1;
                put16(c + 2, n);
                for (i = 0; i < n; i++, p++) {
                        uint8_t *e = c + 4 + i * R3D_PRIM2D_BYTES;
                        int k;
                        for (k = 0; k < 4; k++) {
                                /* A triangle repeats its last corner as the fourth. */
                                int src = (k < p->corners) ? k : p->corners - 1;
                                put16(e + 8 * k, (uint16_t)p->corner[src].x);
                                put16(e + 8 * k + 2, (uint16_t)p->corner[src].y);
                                e[8 * k + 4] = p->corner[src].u;
                                e[8 * k + 5] = p->corner[src].v;
                                e[8 * k + 6] = p->corner[src].shade;
                        }
                        put16(e + 32, p->depth);
                        e[34] = p->material;
                        e[35] = p->corners;
                }
                count = (uint16_t)(count - n);
        }
        return 0;
}

int r3d_frame_end(r3d_frame_t *f)
{
        put16(f->p + R3D_FH_COMMANDS, f->commands);
        return f->full ? -1 : 0;
}

void r3d_matrix_from_fixed(const int32_t m16[12], int16_t out[12])
{
        int row, col;
        for (row = 0; row < 3; row++) {
                for (col = 0; col < 3; col++)
                        out[row * 4 + col] = (int16_t)(m16[row * 4 + col] >> 4);   /* 16.16 -> Q12 */
                out[row * 4 + 3] = (int16_t)(m16[row * 4 + 3] >> 16);             /* whole units */
        }
}
