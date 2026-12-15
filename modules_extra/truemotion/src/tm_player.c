/*******************************************************************************\
*                                                                               *
* dukplay.c -   TrueMotion/S player code for Sega Saturn                        *
*               Copyright (c) 1994,95, The Duck Corp. All rights reserved.      * 
*                                                                               *
*                 modified by:       Eric Ameres                                *
*                 Version:      .982                                             *
*                 Edited:       03/07/95                                         *
					- switched entirely to new SOA and SOJ libs
					- support complete for new GNU and Hitachi tools
					- tools used for this build:
						gcc version cygnus-2.6.0-941014-SOA-950215
						SH SERIES C Compiler Ver. 2.0(Release05B)
                    - dukaudio.c - corrected problems with 16 bit PCM audio
					- added HIGH_Y color mode for interframe decompression
*                 Version:      .98                                             *
*                 Edited:       02/15/95                                        *
					- compiled with the new Hitachi libs and includes
					- new gnu stuff to follow... as we're updated by SOA
					- dukaudio.c streamlined, support for 16Bit PCM added
					- new gnu stuff to follow... as we're updated by SOA
					  overhead to the slave CPU, once running, the master 
					  handles CD I/O (little running overhead) and interrupt 
					  stuff (audio, sprite flipping, etc...)
					
*                 Version:      .97                                             *
*                 Edited:       01/25/95                                        *
					- added support for Hitachi tool set
					- implemented normal color interframe
					- added 4 bit duk4Bit (4:1 compressed 16 bit mono & stereo) audio
					- re-engineered main play loop to reflect new "no-skip" policy
					- added adaptive datarate fill buffer library 
					- correctly re-implemented triple screen buffering
*                 Edited:       12/07/94                                        *
					- added support for high resolution color
					- added 8 bit stereo support to dukaudio.c
					- fixed end of audio glitch in dukaudio.c                   
					- added support for non-integer frame rates
					- added dynamic sprite allocation
					- improved file open result checking
					- fixed "curtains"
*                                                                               *
*                 Author:       Eric Ameres                                     *
*                 Version:      .95                                             *
*                 Created:      10/24/94                                        *
/*
 * SRL port of the DKAVIFilePlay/playFrames logic as an open/start/update/close state machine.
 * Left out: SBL SPR_/SCL_ setup, the VDP1 command table and sprite-end interrupt (the caller draws the
 * target with SRL/SGL), pad handling, the slave CPU path (TWOPROC) and the VDP2 bitmap path.
 */
#include <stdint.h>
#include <stddef.h>
#include <truemotion/duck.h>
#include <truemotion/tm_player.h>
#include "tm_internal.h"

#define TM_SAFE_AGE 2
#define TM_MAX_TICKS_PER_UPDATE 8
#define TM_EOF_STALL_LIMIT 120

DUCK_HANDLE duck_handle;

typedef struct SPFRAME {
	int index;
	void *data;
	unsigned long width;
	unsigned long height;
	unsigned long length;
} spFrame;

static spFrame bg;
static volatile TmState tmState = TM_STATE_CLOSED;
static void *tmTargets[TM_MAX_TARGETS];
static int32_t tmTargetCount;
static int32_t displayTarget;
static int32_t backTarget;
static int backReady;
static int swapAge;
static int frameBufferSet;
static int fileEnded;
static int eofStall;
static volatile int paused;
static unsigned long currentFrame;
static unsigned long audioFrame;
static int spf;

void tm_default_config(TmConfig *config)
{
	config->bufferSize = 256 * 1024;
	config->preload = 128 * 1024;
	config->pcmStream = TRUEMOTION_PCM_STREAM;
	config->pcmRingOffset = TRUEMOTION_PCM_RING;
	config->pcmLevel = 7;
	config->pcmPan = 0;
#if defined(SRL_MODE_PAL)
	config->vblankHz = 50;
#else
	config->vblankHz = 60;
#endif
}

static void clearTarget(void *target, uint32_t pixels)
{
	volatile uint32_t *screen = (volatile uint32_t *)target;
	uint32_t x = pixels / 2;

	/* two RGB555 pixels per word; 0x8000 is black with the MSB set */
	while (x--) *(screen++) = 0x80008000;
}

static void finishPlayback(void)
{
	if (tmState == TM_STATE_PLAYING){
		playing = FALSE;
		duckAudioEnd();
	}
	tmState = TM_STATE_FINISHED;
}

int32_t tm_open(const char *name, const TmConfig *config, uint32_t *width, uint32_t *height)
{
	TmConfig defaults;
	int32_t result;

	if (tmState != TM_STATE_CLOSED) return TM_ERR_STATE;
	if (config == NULL){
		tm_default_config(&defaults);
		config = &defaults;
	}
	if (config->pcmStream < 0 || config->pcmStream > 7 ||
	    (config->pcmRingOffset & 0xF) != 0 ||
	    config->pcmRingOffset + TM_PCM_RING_BYTES > 0x80000 ||
	    (config->vblankHz != 50 && config->vblankHz != 60))
		return TM_ERR_PARAM;

	tm_audio_configure(config);
	playing = FALSE;
	paused = FALSE;
	frameBufferSet = 0;
	fileEnded = 0;
	eofStall = 0;

	/* open and buffer the avi file */
	result = DKAVIFileOpen(name, &duck_handle, config->bufferSize, config->preload, 0);
	if (result != 0) return (result < 0) ? result : TM_ERR_FORMAT;

	duckAudioInitSW();
	*fPtr = 0;

	/* get the first frame */
	bg.index = getNextFrame(duck_handle, &bg.data, &bg.length);
	if (bg.index < 0){
		DKAVIFileClose(duck_handle);
		return TM_ERR_FORMAT;
	}

	/* decode the frame to get the necessary sprite size and location */
	decodeFrame(bg.data, &bg.width, &bg.height);

	if (setFrameBuffer(bg.data) <= 0){
		DKAVIFileClose(duck_handle);
		return TM_ERR_NO_MEMORY;
	}
	frameBufferSet = 1;

	tmState = TM_STATE_OPEN;
	if (width != NULL) *width = bg.width;
	if (height != NULL) *height = bg.height;
	return TM_OK;
}

int32_t tm_start(void *const *targets, int32_t count, uint32_t pitchWidth, uint32_t pitchHeight)
{
	int32_t i;

	if (tmState != TM_STATE_OPEN) return TM_ERR_STATE;
	if (targets == NULL || count < 1 || count > TM_MAX_TARGETS ||
	    pitchWidth < bg.width || pitchHeight < bg.height)
		return TM_ERR_PARAM;

	for (i = 0; i < count; i++){
		if (targets[i] == NULL) return TM_ERR_PARAM;
		tmTargets[i] = targets[i];
		clearTarget(targets[i], pitchWidth * pitchHeight);
	}
	tmTargetCount = count;

	setDestInfo(pitchWidth, pitchHeight, (pitchWidth - bg.width) / 2, (pitchHeight - bg.height) / 2);

	audioFrame = currentFrame = 0;
	spf = getSamplesPerFrame(duck_handle);

	dxFrame((unsigned char *)bg.data, (unsigned char *)tmTargets[0]);
	releaseChunk(duck_handle, bg.index, 0);
	fillBuffer(duck_handle, DCK_DEFAULT_READSIZE, 0);
	displayTarget = 0;
	backReady = 0;
	swapAge = TM_SAFE_AGE;

	if (tmTargetCount > 1){
		bg.index = getNextFrame(duck_handle, &bg.data, &bg.length);
		if (bg.index >= 0){
			backTarget = 1;
			dxFrame((unsigned char *)bg.data, (unsigned char *)tmTargets[backTarget]);
			releaseChunk(duck_handle, bg.index, 0);
			fillBuffer(duck_handle, DCK_DEFAULT_READSIZE, 0);
			backReady = 1;
		}
	}

	/* fill in any gaps in the buffer (i.e. from the audio pre-buffering) */
	fillBuffer(duck_handle, 64 * 1024, 0);

	tmState = TM_STATE_PLAYING;
	duckAudioStart();
	return TM_OK;
}

static int decodeNext(void *target)
{
	bg.index = getNextFrame(duck_handle, &bg.data, &bg.length);
	if (bg.index < 0) return bg.index;

	eofStall = 0;
	decodeFrame(bg.data, &bg.width, &bg.height);
	dxFrame((unsigned char *)bg.data, (unsigned char *)target);
	releaseChunk(duck_handle, bg.index, 0);
	return 0;
}

/* ends playback on a -1 result, or once the file has ended and TM_EOF_STALL_LIMIT */
/* calls have passed without a new frame (eofStall resets in decodeNext) */
static int endIfNoMoreFrames(int result)
{
	if (result == -1 || (fileEnded && ++eofStall > TM_EOF_STALL_LIMIT)){
		finishPlayback();
		return 1;
	}
	return 0;
}

int32_t tm_update(void)
{
	unsigned long frameNow;
	int ticks = 0;
	int result;

	if (tmState != TM_STATE_PLAYING || paused) return tmState;

	frameNow = (unsigned long)*fPtr;

	/* once per frame tick: refill the movie buffer and load one frame worth of audio */
	while (audioFrame < frameNow && ticks++ < TM_MAX_TICKS_PER_UPDATE){
		audioFrame++;
		if (!fileEnded && fillBuffer(duck_handle, DCK_DEFAULT_READSIZE, 0) < 0) fileEnded = 1;
		if (playAudio) loadSamples(spf);
	}

	if (tmTargetCount == 1){
		if (currentFrame < frameNow){
			result = decodeNext(tmTargets[0]);
			if (result == 0) currentFrame++;
			else endIfNoMoreFrames(result);
		}
		return tmState;
	}

	/* after a swap the old display buffer waits TM_SAFE_AGE updates before it is decoded into again, */
	/* giving VDP1 time to finish drawing it */
	if (!backReady && swapAge >= TM_SAFE_AGE){
		backTarget = displayTarget ^ 1;
		result = decodeNext(tmTargets[backTarget]);
		if (result == 0) backReady = 1;
		else if (endIfNoMoreFrames(result)) return tmState;
	}

	if (backReady && currentFrame < frameNow){
		displayTarget = backTarget;
		backReady = 0;
		currentFrame++;
		swapAge = 0;
	}else if (swapAge < TM_SAFE_AGE){
		swapAge++;
	}

	return tmState;
}

void tm_set_paused(int32_t pause)
{
	if (tmState != TM_STATE_PLAYING || (pause != 0) == (paused != 0)) return;
	paused = (pause != 0);
	if (paused) pauseAudio();
	else resumeAudio();
}

int32_t tm_display_target(void)
{
	return displayTarget;
}

TmState tm_state(void)
{
	return tmState;
}

uint32_t tm_frame(void)
{
	return currentFrame;
}

int32_t tm_has_audio(void)
{
	return (tmState == TM_STATE_PLAYING || tmState == TM_STATE_FINISHED) ? playAudio : 0;
}

void tm_close(void)
{
	if (tmState == TM_STATE_CLOSED) return;

	if (frameBufferSet){
		freeFrameBuffer();
		frameBufferSet = 0;
	}
	finishPlayback();
	DKAVIFileClose(duck_handle);	/* close avi file and release (free) allocated buffers */
	tmState = TM_STATE_CLOSED;
	paused = FALSE;
}

void tm_vblank(void)
{
	if (tmState == TM_STATE_PLAYING && !paused) loadAudio(playing);
}
