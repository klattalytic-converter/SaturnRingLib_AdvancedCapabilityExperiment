#ifndef TRUEMOTION_TM_INTERNAL_H
#define TRUEMOTION_TM_INTERNAL_H

#include <truemotion/duck.h>
#include <truemotion/tm_player.h>

#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif

extern DUCK_HANDLE duck_handle;
extern volatile int playing;
extern int playAudio;
extern volatile long *fPtr;

void tm_audio_configure(const TmConfig *config);
void duckAudioInitSW(void);
void duckAudioStart(void);
void duckAudioEnd(void);
void loadSamples(int SmplsPerFrame);
void loadAudio(int playing);
void resetFrameNum(void);
void pauseAudio(void);
void resumeAudio(void);

#endif
