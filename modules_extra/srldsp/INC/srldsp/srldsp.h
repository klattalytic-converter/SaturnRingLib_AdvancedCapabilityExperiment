// Image type used by the headers that srldspc generates. Plain C, no hardware access.
#ifndef SRLDSP_H
#define SRLDSP_H

#ifdef __cplusplus
extern "C" {
#endif

#define SRLDSP_TARGET_SCSP 1
#define SRLDSP_TARGET_SCU  2

typedef struct SrlDspImage {
    const char *name;                // source file name without extension
    unsigned char target;            // SRLDSP_TARGET_*
    unsigned short size;             // bytes in data
    const unsigned char *data;       // SCSP: a 1344-byte EXB image (avrEffectFromExb, calypone load_dsp_effect)
} SrlDspImage;

#ifdef __cplusplus
}
#endif

#endif
