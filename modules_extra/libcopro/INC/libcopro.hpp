/*
 * libcopro for SaturnRingLib: C++ classes over the libcopro C library.
 *
 * What it does. A modchipped Saturn booting a burned CD that carries libcopro's disc extension
 * has a spare CPU: the 20 MHz SH-1 inside the CD drive unit (the CD-Block). This module lets your
 * SRL game hand that SH-1 work, while both SH-2s keep running your game:
 *
 *   Copro::System        finds the SH-1 firmware (call Init() once at start-up)
 *   Copro::Physics       balls in a tilting box, stepped on the SH-1 (the physics demo's module)
 *   Copro::Echo          sound echoes: rays bounced off your walls, delays/levels/pan back
 *   Copro::Renderer3D    the R3D software renderer: env-mapped, transparent and 2D-sprite scenes
 *                        rendered into an image the SH-2 shows as one VDP1 sprite
 *   Copro::Geometry      the GEO engine: the SH-1 writes finished VDP1 commands for your models
 *   Copro::Overlay       (with SRL) two VDP1 textures R3D renders into in turn, drawn with Scene2D
 *
 * The pattern is the same everywhere: Start() a job, keep running your game, call Update() once a
 * frame until it returns true, then read the result. Nothing here waits for the SH-1.
 *
 * Only one SH-1 module is loaded at a time (the slot is 16 KB). Each class loads its own module
 * when its job starts, so switching between, say, Physics and Echo every frame would upload a
 * module every frame. Use one per scene, or keep jobs of one kind together.
 *
 * The CD-Block is shared with SRL's file loading (SGL's GFS). Don't start or poll a job while a
 * file is being read, and keep libcopro on partitions 16 to 23 (the defaults here): GFS uses the
 * low numbers.
 *
 * The disc needs the extension: see this module's README.md (COPRO.ENC on the disc and two fields
 * in the disc header). Without it, or in an emulator with high-level CD-Block emulation,
 * System::Init() returns false and nothing else runs: there is no SH-2 fallback.
 */
#pragma once

#include <stdint.h>
#include <string.h>

#include "copro.h"
#include "copro_geo.h"
#include "copro_r3d.h"
#include "echo.h"
#include "fluid.h"
#include "bench_core.h"
#include "phys.h"

extern "C" {
extern const uint8_t physics_module_package[];
extern const uint32_t physics_module_package_bytes;
extern const uint8_t fluid_module_package[];
extern const uint32_t fluid_module_package_bytes;
extern const uint8_t bench_module_package[];
extern const uint32_t bench_module_package_bytes;
extern const uint8_t audio_module_package[];
extern const uint32_t audio_module_package_bytes;
extern const uint8_t r3d_module_package[];
extern const uint32_t r3d_module_package_bytes;
extern const uint8_t geo_module_package[];
extern const uint32_t geo_module_package_bytes;
}

namespace Copro
{
    /** @brief Buffer partitions the classes use by default (GFS takes the low numbers) */
    struct Partitions
    {
        static constexpr uint8_t JobIn = 16;      ///< a Physics or Echo job's input record
        static constexpr uint8_t JobOut = 17;     ///< its result
        static constexpr uint8_t Scratch = 18;    ///< used while a module uploads
        static constexpr uint8_t Resident = 19;   ///< first partition for your R3D/GEO data (19, 20, ...)
    };

    /** @brief Finding the SH-1 firmware */
    class System final
    {
    public:
        /** @brief Looks for the firmware on the real CD-Block and turns it on.
         * @return true when the SH-1 answered; false without a modchip/extension (or in HLE emulators) */
        static bool Init()
        {
            return InitWithPort(copro_saturn_port());
        }

        /** @brief Init() through another transport (tests drive an emulator this way) */
        static bool InitWithPort(const copro_port_t* port)
        {
            copro_info_t info;
            if (copro_init(port, &info) != COPRO_OK || info.backend != COPRO_SH1)
                return false;
            protocol = info.protocol;
            ready = true;
            return true;
        }

        /** @brief true after a successful Init() */
        static bool IsReady() { return ready; }

        /** @brief The firmware's protocol version (2 for the current one) */
        static uint8_t Protocol() { return protocol; }

        /** @brief Hands the CD-Block's buffer back to your game's file loading: waits for a running
         * job, then empties every partition libcopro claimed. Call it before loading a level. */
        static void Release()
        {
            if (ready)
                copro_release();
        }

    private:
        inline static bool ready = false;
        inline static uint8_t protocol = 0;
    };

    /** @brief A job channel: one SH-1 module, one input record, one result sector.
     *
     * Physics and Echo are built on this. You can use it for your own module too: package it with
     * tools/package_module.py, then Start() with your record and Update() until it returns true. */
    class Job
    {
    public:
        Job(const uint8_t* package, uint32_t bytes, uint8_t in = Partitions::JobIn,
            uint8_t out = Partitions::JobOut, uint8_t scratch = Partitions::Scratch)
            : in(in), out(out), scratch(scratch)
        {
            module.package = package;
            module.bytes = bytes;
            module.handle = 0;
        }

        /** @brief Sends `bytes` of `record` and starts the module on it. false if the SH-1 is busy,
         * missing, or the record didn't go up. */
        bool Start(const void* record, uint32_t bytes)
        {
            if (!System::IsReady() || running)
                return false;
            if (!copro_claimed(in) || !copro_claimed(out))
            {
                if (copro_claim(in) != COPRO_OK || copro_claim(out) != COPRO_OK)
                    return false;
            }
            if (copro_module_load(&module, scratch) != COPRO_OK ||
                copro_delete(in) != COPRO_OK || copro_delete(out) != COPRO_OK ||
                copro_put(in, record, bytes) != COPRO_OK ||
                copro_submit(&module, (uint32_t)in << 24 | (uint32_t)out << 16) != COPRO_OK)
                return false;
            running = true;
            return true;
        }

        /** @brief Checks the job. When it has finished, copies up to `bytes` of the result into
         * `result` and returns true (once per job). */
        bool Update(void* result, uint32_t bytes)
        {
            uint32_t word = 0;
            int r;
            if (!running)
                return false;
            r = copro_poll(&word);
            if (!copro_job_ended(r))
                return false;
            running = false;
            status = word;
            if (r != COPRO_OK || copro_get(out, 0, 1, sector) != COPRO_OK)
            {
                failed = true;
                return false;
            }
            failed = false;
            memcpy(result, sector, bytes < COPRO_SECTOR_BYTES ? bytes : COPRO_SECTOR_BYTES);
            return true;
        }

        /** @brief For a module that files no result sector (the result word is all it answers):
         * true once the job has finished. Status() then holds the word, or LastFailed() is true. */
        bool Finished()
        {
            uint32_t word = 0;
            int r;
            if (!running)
                return false;
            r = copro_poll(&word);
            if (!copro_job_ended(r))
                return false;
            running = false;
            status = word;
            failed = (r != COPRO_OK);
            return !failed;
        }

        bool IsRunning() const { return running; }
        /** @brief true when the next Start() has to upload this job's module (another one is on
         * the SH-1, or none yet). Loading a module clears its variables on the SH-1. */
        bool WillLoad() const { return !copro_module_loaded(&module); }
        bool LastFailed() const { return failed; }
        /** @brief The last job's result word (each module documents its own) */
        uint32_t Status() const { return status; }

    private:
        copro_module_t module;
        uint8_t in, out, scratch;
        bool running = false, failed = false;
        uint32_t status = 0;
        uint8_t sector[COPRO_SECTOR_BYTES] __attribute__((aligned(4)));
    };

    /** @brief Balls in a box, simulated on the SH-1 (sh1/physics). The SH-1 keeps the balls
     * between jobs, so each frame you only send settings (tilt, gravity, a kick). Loading another
     * module (Echo, R3D...) wipes them: the next Step() then starts again from the last Reset().
     *
     * @code
     * Copro::Physics physics;
     * physics.SetBox(216, 144, 160, 112);
     * physics.AddBall(-80, 0, 0x900, 0, 10);   // x, y, vx, vy (Q8 px/frame), radius
     * physics.Reset();
     * // every frame:
     * if (physics.Update()) { for (int i = 0; i < physics.Result().count; i++) draw(physics.Result().balls[i]); }
     * physics.Step();   // starts the next frame unless the last one is still running
     * @endcode */
    class Physics
    {
    public:
        Physics() : job(physics_module_package, physics_module_package_bytes)
        {
            memset(&in, 0, sizeof in);
            memset(&out, 0, sizeof out);
            in.magic = PHYS_MAGIC_IN;
            in.restitution = 218;
            in.friction = 3;
            in.substeps = 4;
            in.gravity = 90;
        }

        /** @brief Box inside size and where its centre is on screen, whole pixels */
        void SetBox(int16_t width, int16_t height, int16_t centreX, int16_t centreY)
        {
            in.box_w = width;
            in.box_h = height;
            in.cx = centreX;
            in.cy = centreY;
        }

        /** @brief tilt: 1/1024 turn, clockwise. gravity: Q8 px per frame per frame, down the screen */
        void SetTilt(int16_t tilt) { in.tilt = tilt; }
        void SetGravity(int16_t gravity) { in.gravity = gravity; }
        /** @brief restitution Q8 (256 = perfectly bouncy), friction Q8, substeps 1..8 */
        void SetMaterial(uint16_t restitution, uint16_t friction, uint16_t substeps)
        {
            in.restitution = restitution;
            in.friction = friction;
            in.substeps = substeps;
        }

        /** @brief Queues a ball for the next Reset() (up to PHYS_MAX_BALLS) */
        bool AddBall(int16_t x, int16_t y, int16_t vx, int16_t vy, uint16_t radius)
        {
            if (pending >= PHYS_MAX_BALLS)
                return false;
            in.balls[pending++] = { x, y, vx, vy, radius, 0 };
            return true;
        }

        /** @brief Replaces the SH-1's balls with the queued ones on the next Step() */
        void Reset()
        {
            in.command = PHYS_RESET;
            in.count = pending;
            resetCount = pending;
            pending = 0;
        }

        /** @brief Adds a velocity (Q8 px per frame, screen axes) to every ball, or to ball `only`
         * (0-based) when given, on the next Step() */
        void Kick(int16_t vx, int16_t vy, int only = -1)
        {
            in.kick_x = vx;
            in.kick_y = vy;
            in.kick_ball = (uint16_t)(only + 1);
        }

        /** @brief Starts one simulated frame. Returns false while the last one is still running
         * (call again next frame; nothing is lost). */
        bool Step()
        {
            if (job.WillLoad() && resetCount)
            {
                in.command = PHYS_RESET;    // fresh module, empty world: send the balls again
                in.count = resetCount;
            }
            if (!job.Start(&in, sizeof in))
                return false;
            in.command = PHYS_STEP;         // a reset or a kick is sent once
            in.kick_x = in.kick_y = 0;
            in.kick_ball = 0;
            return true;
        }

        /** @brief true once per finished frame; Result() then holds it */
        bool Update() { return job.Update(&out, sizeof out); }

        /** @brief Positions, sprite corners and impacts of the last finished frame */
        const phys_out& Result() const { return out; }

    private:
        Job job;
        phys_in in;
        phys_out out;
        uint16_t pending = 0, resetCount = 0;
    };

    /** @brief A tiltable box of water simulated on the SH-1 (sh1/fluid): up to 128 particles that fall,
     * push each other apart, slow each other down and stop at the box's walls. Tilt the box and the
     * water flows; the SH-1 answers with screen positions you draw as sprites.
     *
     * @code
     * Copro::Fluid water;
     * water.SetBox(160, 118);                // centre of the box on screen
     * water.Fill(96);                        // pour 96 particles in
     * // every frame:
     * water.SetTilt(tilt);                   // 1/1024 turn
     * if (water.Update()) { for (int i = 0; i < water.Result().count; i++) draw(water.Result().p[i]); }
     * water.Step();
     * @endcode */
    class Fluid
    {
    public:
        Fluid() : job(fluid_module_package, fluid_module_package_bytes)
        {
            memset(&in, 0, sizeof in);
            memset(&out, 0, sizeof out);
            in.magic = FLUID_MAGIC_IN;
            in.cx = 160;
            in.cy = 112;
            in.iterations = 2;
            in.substeps = 1;
        }

        /** @brief Where the centre of the box is on screen (the box is FLUID_BOX_W x FLUID_BOX_H pixels) */
        void SetBox(int16_t centreX, int16_t centreY)
        {
            in.cx = centreX;
            in.cy = centreY;
        }

        /** @brief Box angle in 1/1024 turn. Gravity stays down the screen, so the water runs downhill. */
        void SetTilt(int16_t tilt) { in.tilt = tilt; }

        /** @brief Quality: neighbour passes per step (1 to 4) and steps per frame (1 or 2). More is
         * smoother and slower. */
        void SetQuality(uint8_t iterations, uint8_t substeps)
        {
            in.iterations = iterations;
            in.substeps = substeps;
        }

        /** @brief Refills the box with `count` particles (8 to FLUID_MAX) on the next Step() */
        void Fill(uint16_t count)
        {
            in.command = 1;
            in.count = count;
            fillCount = count;
        }

        /** @brief Shakes the water on the next Step(); strength 20 to 60 is a good range */
        void Shake(int16_t strength) { in.kick = strength; }

        /** @brief Starts one frame. false while the last one is running (call again next frame). */
        bool Step()
        {
            if (job.WillLoad() && fillCount)
            {
                in.command = 1;             // fresh module, empty box: pour the water again
                in.count = fillCount;
            }
            in.seed = (uint16_t)++seed;
            if (!job.Start(&in, sizeof in))
                return false;
            in.command = 0;                 // a refill or a shake is sent once
            in.kick = 0;
            return true;
        }

        /** @brief true once per finished frame; Result() then holds it */
        bool Update() { return job.Update(&out, sizeof out); }

        /** @brief Particle positions (screen pixels), the box corners and how hard the water hit the walls */
        const fluid_out& Result() const { return out; }

    private:
        Job job;
        fluid_in in;
        fluid_out out;
        uint16_t fillCount = 0, seed = 0;
    };

    /** @brief The benchmark kernel on the SH-1 (sh1/bench): transforms BENCH_VERTICES vertices by a
     * matrix `reps` times and returns a checksum. Compile sh1/bench/bench_core.c into your own code to
     * run the same kernel on an SH-2 and compare (see docs/DEMOS.md, the benchmark demo). */
    class Bench
    {
    public:
        Bench() : job(bench_module_package, bench_module_package_bytes)
        {
            memset(&in, 0, sizeof in);
            in.count = BENCH_VERTICES;
            in.reps = 1;
            const int16_t identity[9] = { 4096, 0, 0, 0, 4096, 0, 0, 0, 4096 };
            for (int i = 0; i < 9; i++)
                in.matrix[i] = identity[i];
        }

        /** @brief The vertices (x, y, z as int16, BENCH_VERTICES * 3 values) and the Q12 matrix */
        void SetData(const int16_t* vertices, const int16_t* matrix3x3)
        {
            for (int i = 0; i < BENCH_VERTICES * 3; i++)
                in.vertex[i] = vertices[i];
            for (int i = 0; i < 9; i++)
                in.matrix[i] = matrix3x3[i];
        }

        /** @brief Starts a run of `reps` passes over the vertices. false while one is running. */
        bool Start(uint16_t reps)
        {
            in.reps = reps;
            return job.Start(&in, sizeof in);
        }

        /** @brief true once the run is finished; Checksum() then holds its result */
        bool Update()
        {
            if (!job.Finished())
                return false;
            checksum = job.Status();
            return true;
        }

        uint32_t Checksum() const { return checksum; }

    private:
        Job job;
        bench_in in;
        uint32_t checksum = 0;
    };

    /** @brief Sound echoes traced on the SH-1 (sh1/audio): a flat plan of walls, a sound and a
     * listener. Each echo comes back with its path length (delay), gain and pan; play your sample
     * once per echo with SRL::Sound at that delay.
     *
     * Delays: the demo uses one pixel = a quarter metre, so length * 0.729 ms. */
    class Echo
    {
    public:
        Echo() : job(audio_module_package, audio_module_package_bytes)
        {
            memset(&in, 0, sizeof in);
            memset(&out, 0, sizeof out);
            in.magic = ECHO_MAGIC_IN;
            in.rays = 128;
            in.bounces = 4;
            in.absorb = 235;
            in.ear_radius = 10;
            in.merge = 6;
        }

        /** @brief Your walls, whole pixels (up to ECHO_MAX_WALLS) */
        bool SetWalls(const echo_wall* walls, uint16_t count)
        {
            if (count < 1 || count > ECHO_MAX_WALLS)
                return false;
            for (uint16_t i = 0; i < count; i++)
                in.wall[i] = walls[i];
            in.walls = count;
            return true;
        }

        /** @brief rays 8..128, bounces 0..6, absorb Q8 = energy a wall keeps per bounce */
        void SetQuality(uint16_t rays, uint16_t bounces, uint16_t absorb)
        {
            in.rays = rays;
            in.bounces = bounces;
            in.absorb = absorb;
        }

        /** @brief Starts tracing from the sound at (sx, sy) to the listener at (lx, ly) */
        bool Trace(int16_t sx, int16_t sy, int16_t lx, int16_t ly)
        {
            in.src_x = sx;
            in.src_y = sy;
            in.ear_x = lx;
            in.ear_y = ly;
            return job.Start(&in, sizeof in);
        }

        bool Update() { return job.Update(&out, sizeof out); }
        bool IsRunning() const { return job.IsRunning(); }

        /** @brief Echoes sorted by delay (taps), and up to 32 ray paths to draw */
        const echo_out& Result() const { return out; }

    private:
        Job job;
        echo_in in;
        echo_out out;
    };

    /** @brief The R3D renderer (sh1/r3d). Upload your resident data once (materials, meshes,
     * textures, colour tables: tools/r3d.py builds them), then each frame build a frame record
     * with Frame() and r3d_frame_* calls, and Start() it into an image.
     *
     * @code
     * Copro::Renderer3D r3d;
     * r3d.Init();
     * r3d.Resident(19, materials, sizeof materials);   // ... meshes 20, textures 21, CLUTs 22
     * r3d_frame_t* f = r3d.Frame(128, 112);
     * r3d_frame_materials(f, 19, 0);
     * r3d_frame_mesh(f, 20, 0, 0, matrix);
     * r3d.Start(image, sizeof image);
     * // later frames: if (r3d.Update()) show the image
     * @endcode */
    class Renderer3D
    {
    public:
        /** @brief Uploads R3D. Its own partitions default to 21 to 23: keep resident data below */
        bool Init()
        {
            return System::IsReady() && copro_r3d_init(&r, r3d_module_package, r3d_module_package_bytes) == COPRO_OK;
        }

        bool Resident(uint8_t partition, const void* data, uint32_t bytes)
        {
            return copro_r3d_resident(&r, partition, data, bytes) == COPRO_OK;
        }

        /** @brief Starts a new frame record: RGB555 image of width x height, focal length in pixels */
        r3d_frame_t* Frame(uint16_t width, uint16_t height, int16_t focal = 150, int16_t nearZ = 20, uint8_t zshift = 8)
        {
            r3d_frame_begin(&frame, record, width, height, R3D_FORMAT_RGB555, focal, width / 2, height / 2, nearZ, zshift);
            return &frame;
        }

        /** @brief Sends the frame record; the finished image goes to `image` (it may point straight
         * into VDP1 VRAM, see Overlay) */
        bool Start(void* image, uint32_t imageBytes)
        {
            if (r3d_frame_end(&frame) != 0)
                return false;
            return copro_r3d_begin(&r, record, image, imageBytes) == COPRO_OK;
        }

        /** @brief COPRO_BUSY while the SH-1 works, COPRO_OK when the image is complete (once),
         * a negative error if the job failed, COPRO_E_ARGUMENT when nothing is running */
        int Poll() { return copro_r3d_poll(&r); }

        /** @brief true once the image is complete */
        bool Update() { return Poll() == COPRO_OK; }

        /** @brief The last job's result word: primitives drawn and warnings (see r3d.h) */
        uint32_t Status() const { return r.result; }

        copro_r3d_t* Raw() { return &r; }

    private:
        copro_r3d_t r;
        r3d_frame_t frame;
        uint8_t record[COPRO_SECTOR_BYTES] __attribute__((aligned(4)));
    };

    /** @brief The GEO engine (sh1/geo): the SH-1 transforms, lights and sorts your meshes and
     * writes finished VDP1 commands. Use the C functions through Raw() for the frame (geo.h). */
    class Geometry
    {
    public:
        bool Init()
        {
            return System::IsReady() && copro_geo_init(&g, geo_module_package, geo_module_package_bytes) == COPRO_OK;
        }
        bool Resident(uint8_t partition, const void* data, uint32_t bytes)
        {
            return copro_geo_resident(&g, partition, data, bytes) == COPRO_OK;
        }
        bool Start(const geo_frame* frame, void* vdp1Destination)
        {
            return copro_geo_begin(&g, frame, vdp1Destination) == COPRO_OK;
        }
        /** @brief true once the VDP1 commands are in place */
        bool Update() { return copro_geo_poll(&g) == COPRO_OK; }
        copro_geo_t* Raw() { return &g; }

    private:
        copro_geo_t g;
    };
}

#if __has_include(<srl.hpp>)
#include <srl.hpp>

namespace Copro
{
    /** @brief An R3D image shown through SRL: two RGB555 VDP1 textures, the SH-1 renders into one
     * while the other is on screen, so the picture never tears. R3D writes the image straight into
     * VDP1 VRAM; the SH-2 only draws one sprite.
     *
     * @code
     * Copro::Overlay overlay;
     * overlay.Init(128, 112);
     * // every frame:
     * if (overlay.Ready(renderer)) { build the frame with renderer.Frame(128, 112); overlay.Render(renderer); }
     * overlay.Draw(SRL::Math::Types::Vector3D(0.0, 0.0, 500.0), SRL::Math::Types::Vector2D(2.0, 2.0));
     * @endcode */
    class Overlay
    {
    public:
        bool Init(uint16_t width, uint16_t height)
        {
            w = width;
            h = height;
            for (int i = 0; i < 2; i++)
            {
                texture[i] = SRL::VDP1::TryAllocateTexture(width, height, SRL::CRAM::TextureColorMode::RGB555, 0);
                if (texture[i] < 0)
                    return false;
                memset(SRL::VDP1::Textures[texture[i]].GetData(), 0, (uint32_t)width * height * 2);
            }
            return true;
        }

        /** @brief true when the SH-1 is free for the next image (and swaps in the finished one) */
        bool Ready(Renderer3D& renderer)
        {
            if (rendering)
            {
                int r = renderer.Poll();
                if (r == COPRO_BUSY)
                    return false;
                rendering = false;
                if (r == COPRO_OK)
                    front ^= 1;     // a failed image is dropped; the old one stays on screen
            }
            return true;
        }

        /** @brief Starts the frame record built with renderer.Frame(w, h) into the hidden texture */
        bool Render(Renderer3D& renderer)
        {
            if (rendering)
                return false;
            rendering = renderer.Start(SRL::VDP1::Textures[texture[front ^ 1]].GetData(), (uint32_t)w * h * 2);
            return rendering;
        }

        /** @brief Draws the newest finished image */
        void Draw(const SRL::Math::Types::Vector3D& location, const SRL::Math::Types::Vector2D& scale)
        {
            // texture -1 means Init failed or was not called; passing it would draw texture 65535.
            if (texture[front] < 0)
                return;
            SRL::Scene2D::DrawSprite((uint16_t)texture[front], location, scale);
        }

    private:
        int32_t texture[2] = { -1, -1 };
        uint16_t w = 0, h = 0;
        int front = 0;
        bool rendering = false;
    };
}
#endif
