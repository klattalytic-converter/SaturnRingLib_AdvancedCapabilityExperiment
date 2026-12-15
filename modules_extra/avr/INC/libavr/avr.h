#ifndef LIBAVR_AVR_H
#define LIBAVR_AVR_H

// Engine 2 (default) needs no 68K: only the SCSP DSP and a window of sound RAM. Engine 1 is the old design with its own
// 68K timer program; it needs the 68K, all of sound RAM and the SCSP DSP.
#ifndef AVR_ENGINE
#define AVR_ENGINE 2
#endif

#if AVR_ENGINE == 1
#if defined(SRL_USE_SGL_SOUND_DRIVER) && SRL_USE_SGL_SOUND_DRIVER == 1
#error "libavr needs the 68K, sound RAM and SCSP DSP; build with SRL_USE_SGL_SOUND_DRIVER = 0"
#endif
#if defined(SRL_SCSP_OWNER_CALYPONE) || defined(SRL_SCSP_OWNER_PONESOUND)
#error "libavr and another SCSP owner module both load a 68K program; enable only one"
#endif
#endif

#include "libavr/avr_types.h"
#include "libavr/avr_mesh.h"
#include "libavr/avr_dsp_user.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AVR_MAX_BUFFERS  8
#define AVR_MAX_STREAMS  5

typedef struct AvrBuffer AvrBuffer;

typedef struct {
    int nStreams;
    int nVerts[AVR_MAX_STREAMS];
    int16_t *outXyz[3];
    int outOffset[AVR_MAX_STREAMS];
} AvrBufferDesc;

struct AvrBuffer {
    int nStreams;
    int nVerts[AVR_MAX_STREAMS];
    int16_t *outXyz[3];
    int outOffset[AVR_MAX_STREAMS];

    int slen;
    int totalVerts;
    uint32_t sramOffset;

    uint16_t baseMadrs[32];

    int active;
    int uploaded;
};

int avrInit(void);
void avrShutdown(void);
void avrReset(void);
void avrRepairVectors(void);

#if AVR_ENGINE == 2
// Diagnostic: how often avrBegin had to repeat the start write since avrInit (a write lost against the DSP's own).
int avrStartRetries(void);

// Byte offset in sound RAM of avr's 128 KB window (AVR_WINDOW_BASE). With calypone: pcm_reserve_top(avrWindowBase()) before
// loading samples keeps its samples out of the window.
uint32_t avrWindowBase(void);
#endif
int avrCreateBuffer(AvrBuffer *buf, const AvrBufferDesc *desc);
void avrDestroyBuffer(AvrBuffer *buf);
void avrUploadStream(AvrBuffer *buf, int stream, const vertex_aos_t *verts, int n);
int avrBegin(AvrBuffer *buf, const int16_t *const matrices[AVR_MAX_STREAMS]);
int avrBeginUniform(AvrBuffer *buf, const int16_t *matrix);
int avrWait(AvrBuffer *buf);
void avrPerspectiveDivide(int16_t *xs, int16_t *ys, const int16_t *zs,
                          int n, int16_t focal, int16_t z_near);

#ifdef __cplusplus
}
#endif

#endif
