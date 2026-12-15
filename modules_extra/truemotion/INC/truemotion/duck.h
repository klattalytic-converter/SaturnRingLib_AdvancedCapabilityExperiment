/*******************************************************************************\
*                                                                               *
* duck.h - Duck TrueMotion S library interface (LIBHFB.A, LIBDXL.A)             *
*          Declarations taken from DUCKFILE.H, DUKSEGA.C/DUKPLAY.C/DUKAUDIO.C   *
*          and DOCS/DUCKAPI.TXT of the Duck Saturn SDK.                         *
*          Copyright (c) 1994,95, The Duck Corp. All rights reserved.           *
*          See README.md for the licence status.                                *
*                                                                               *
\*******************************************************************************/
#ifndef TRUEMOTION_DUCK_H
#define TRUEMOTION_DUCK_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tDKWAVEFORM
{
	unsigned short	wFormatTag;        /* format type */
	unsigned short	nChannels;         /* number of channels (i.e. mono, stereo...) */
	unsigned long	nSamplesPerSec;    /* sample rate */
	unsigned long	nAvgBytesPerSec;   /* for buffer estimation */
	unsigned short	nBlockAlign;       /* block size of data */
	unsigned short	wBitsPerSample;    /* Number of bits per sample of mono data */
	unsigned short	cbSize;            /* The count in bytes of the size of
									extra information (after cbSize) */
	unsigned short	wSamplesPerBlock;

} DKWAVEFORM;

#define DCK_DEFAULT_READSIZE 0
#define DCK_DEFAULT_BUFFSIZE 0

typedef unsigned long DUCK_HANDLE;

/* AVI/HFB streaming (LIBHFB.A) */
DKWAVEFORM *getAudioInfo(DUCK_HANDLE dckHnd,int *lNumChannels, int *lSamplesPerSec, int *lBytesPerSec, int *lwFormat);
void getFrameRates(DUCK_HANDLE dckHnd,int *lGlobalFrameRate, int *lGlobalBPF,int *prebuffer);
int getSamplesPerFrame(DUCK_HANDLE dckHnd);

int DKAVIFileOpen(const char *AVIFileName,DUCK_HANDLE *dckHnd, int bfrSize,int preload,int startFrame);
void DKAVIFileClose(DUCK_HANDLE dckHnd);

int getNextFrame(DUCK_HANDLE dckHnd,void **data,unsigned long *frameLength);
int getNextAudio(DUCK_HANDLE dckHnd, void **data,unsigned long *audioLength );

void releaseChunk(DUCK_HANDLE dckHnd,int chunkIndex,int cleanUp);
int fillBuffer(DUCK_HANDLE dckHnd, int maxToRead, int skip);

/* video decompression (LIBDXL.A) */
void *decodeFrame(void *data, unsigned long *width, unsigned long *height);
int setFrameBuffer(void *framedata);
void freeFrameBuffer(void);
void setDestInfo(unsigned long width, unsigned long height, unsigned long xoff, unsigned long yoff);
void dxFrame(unsigned char *comp,unsigned char *dest);

/* DK4BIT audio decompression (LIBDXL.A) */
int getNextStereoSample(DUCK_HANDLE duck,short *left,short *right,int numberOfSamples);
int getNextMonoSample(DUCK_HANDLE duck,short *dest,int numberOfSamples);
void resetStereo4Bit(DUCK_HANDLE duck);
void resetMono4Bit(DUCK_HANDLE duck);

#ifdef __cplusplus
}
#endif

#endif
