#ifndef TRUEMOTION_TM_PLAYER_H
#define TRUEMOTION_TM_PLAYER_H

#include <stdint.h>

#ifndef TRUEMOTION_PCM_STREAM
#define TRUEMOTION_PCM_STREAM 6
#endif

#ifndef TRUEMOTION_PCM_RING
#define TRUEMOTION_PCM_RING 0x20000
#endif

#if (TRUEMOTION_PCM_RING) + 4 * 0xB000 > 0x80000 || ((TRUEMOTION_PCM_RING) & 0xF) != 0
#error "TRUEMOTION_PCM_RING must be 16-byte aligned and leave 0x2C000 bytes below the end of sound RAM (0x80000)"
#endif

#if TRUEMOTION_PCM_STREAM < 0 || TRUEMOTION_PCM_STREAM > 7
#error "TRUEMOTION_PCM_STREAM must be 0..7"
#endif

#if !defined(SRL_USE_SGL_SOUND_DRIVER) || SRL_USE_SGL_SOUND_DRIVER != 1
#error "truemotion needs the SGL sound driver: build with SRL_USE_SGL_SOUND_DRIVER = 1"
#endif

#if defined(SRL_SCSP_OWNER_AVR) || defined(SRL_SCSP_OWNER_CALYPONE) || defined(SRL_SCSP_OWNER_PONESOUND)
#error "truemotion uses the SGL sound driver; another module owns the SCSP"
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define TM_MAX_TARGETS 2
#define TM_PCM_RING_BYTES (4 * 0xB000)

typedef struct
{
    int32_t bufferSize;
    int32_t preload;
    int32_t pcmStream;
    uint32_t pcmRingOffset;
    int32_t pcmLevel;
    int32_t pcmPan;
    int32_t vblankHz;
} TmConfig;

typedef enum
{
    TM_STATE_CLOSED = 0,
    TM_STATE_OPEN,
    TM_STATE_PLAYING,
    TM_STATE_FINISHED
} TmState;

typedef enum
{
    TM_OK = 0,
    TM_ERR_NOT_FOUND = -1,
    TM_ERR_NO_MEMORY = -2,
    TM_ERR_FORMAT = -3,
    TM_ERR_STATE = -10,
    TM_ERR_PARAM = -11
} TmResult;

void tm_default_config(TmConfig *config);

int32_t tm_open(const char *name, const TmConfig *config, uint32_t *width, uint32_t *height);

int32_t tm_start(void *const *targets, int32_t count, uint32_t pitchWidth, uint32_t pitchHeight);

int32_t tm_update(void);

int32_t tm_display_target(void);

TmState tm_state(void);

uint32_t tm_frame(void);

int32_t tm_has_audio(void);

void tm_set_paused(int32_t pause);

void tm_close(void);

void tm_vblank(void);

int32_t tm_srl_change_dir(const char *name);

void tm_srl_attach_vblank(void);

#ifdef __cplusplus
}
#endif

#endif
