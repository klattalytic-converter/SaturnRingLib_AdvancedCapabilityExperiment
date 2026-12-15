/*******************************************************************************\
*                                                                               *
* dukaudio.c -   TrueMotion/S audio interface and playback code for Sega Saturn *
*                Copyright (c) 1994, The Duck Corp. All rights reserved.        * 
*                                                                               *
*                 Editor:       Eric Ameres                                     *
*                 Version:      .96                                             *
*                 Edited:       12/07/94                                        *
					- added 8 bit stereo support
					- fixed end of audio glitch
					- added support for non-integer frame rates
*                                                                                                                                                               *
*                 Author:       Eric Ameres                                     *
*                 Version:      .95                                             *
*                 Created:      10/94                                           *
*                                                                               *
\*******************************************************************************/
/*
 * SRL port: the SGL sound driver loaded by SRL::Core::Initialize plays the movie audio. The SBL driver,
 * map and duckAudioInitHW are gone; PCM stream, ring offset, level and pan come from TmConfig.
 */
#include <stdint.h>
#include <stddef.h>
#include <sega_snd.h>
#include <truemotion/duck.h>
#include <truemotion/tm_player.h>
#include "tm_internal.h"

#define BUFSIZE 0xB000


volatile int playing = FALSE;
int playAudio = TRUE;
volatile long frameNum = 0,*fPtr = &frameNum;
    
unsigned long targetSample,totalSamples,targetFrameSample;
int GlobalFrameRate,GlobalBPF;
int NumChannels,SamplesPerSec,BytesPerSec,wFormat;

static short samplesPerFPS[] = {
	0,
	22050,11025,7350,5513,4410,
	3675, 3150, 2756,2450,2205,
	2005, 1838, 1696,1575,1470,
	1378, 1297, 1225,1161,1102,
	1050, 1002,  959, 919,882,
	848,   817,  788, 760,735 };

static unsigned char modFPS[] = {
	0,
	0,0,0,0,0,0,0,0,0,0,
	0,0,0,0,0,0,0,0,0,2,
	0,0,0,0,0,0,0,0,0,0
	};

int aChunkIndex;                                     
static int lastpos = 0;
static uint32_t tm_pcm_base = 0x25A00000 + TRUEMOTION_PCM_RING;
static int tm_pcm_stream = TRUEMOTION_PCM_STREAM;
static int tm_pcm_level = 7;
static int tm_pcm_pan = 0;
static int tm_vblank_hz = 60;           
	
                                  
static void loadPCMData(uint8_t *data,int length,int format)
{	
	int j;
	register int numToGet;
	
	j = lastpos % BUFSIZE; 
	lastpos += length;
	
	if (format < 2){ /* The 8 bit version */
		register uint8_t *outData8Left = (uint8_t *)tm_pcm_base;
		register uint8_t *outData8Right = (uint8_t *)(tm_pcm_base + BUFSIZE);
        
		outData8Left += j;	 
		outData8Right += j;
	
		do{
			if (length + j > BUFSIZE)
				numToGet = BUFSIZE - j;
			else
				numToGet = length;			
			
			length -= numToGet;	
	        
			switch(format){
				case 0:	/* 8 bit mono to 8 bit mono */
					if (data != NULL)
						while(numToGet--) *outData8Left++ = *data++ - 128;
					else
						while(numToGet--) *outData8Left++  = 0;						
					break;
				case 1: /* 8 bit stereo to 8 bit stereo */
					if (data != NULL){
						while(numToGet--){      
							*outData8Left++ = *data++ - 128;
							*outData8Right++ = *data++ - 128;
						}
					}else
						while(numToGet--) *outData8Right = *outData8Left++  = 0;						
					break;
			}
			outData8Left = (uint8_t *)tm_pcm_base; outData8Right = (uint8_t *)(tm_pcm_base + BUFSIZE);
			j=0;
		}while(length > 0);
	}else{ /* Do the 16 bit version */
		register uint16_t *outData16Left = (uint16_t *)tm_pcm_base;
		register uint16_t *outData16Right = (uint16_t *)(tm_pcm_base + (BUFSIZE*2));
	    register uint16_t temp;
	    
		outData16Left += j;
		outData16Right += j;	
		do{
			if (length + j > BUFSIZE)
				numToGet = BUFSIZE - j;
			else
				numToGet = length;			
			
			length -= numToGet;	
	        
			switch(format){                                 
			
				case 2: /* 16 bit mono to 16 bit stereo */
					if (data != NULL){ 
						while(numToGet--){               
							temp = (uint16_t)*data++;
							temp |= (uint16_t)*data++ << 8; 
							*outData16Left++ = temp;
						}
					}else
						while(numToGet--) *outData16Left++  = 0;						
					break;
				case 3: /* pure 16 bit stereo */
					if (data != NULL){ 
						while(numToGet--){                
							temp = (uint16_t)*data++;
							temp |= (uint16_t)*data++ << 8; 	
							*outData16Left++ = temp;
							temp = (uint16_t)*data++;     
							temp |= (uint16_t)*data++ << 8;
							*outData16Right++ = temp;
						}
					}else
						while(numToGet--) *outData16Right = *outData16Left++  = 0;						
					break;
			}                                               
			outData16Left = (uint16_t *)tm_pcm_base; outData16Right = (uint16_t *)(tm_pcm_base + (BUFSIZE*2));
			j=0;
		}while(length > 0);
	}
}
static void loadDUKData(DUCK_HANDLE dckPtr, int length,int format)
{	
	int j,numToGet,numGotten = 0;
	uint16_t *outData16Left = (uint16_t *)tm_pcm_base,*outData16Right = (uint16_t *)(tm_pcm_base + (BUFSIZE*2));

	j = lastpos % BUFSIZE; 
	
	outData16Left += j;	 
	outData16Right += j;	 
		
	do{
		if (length + j > BUFSIZE)
			numToGet = BUFSIZE - j;
		else
			numToGet = length;			
		
		length -= numToGet;	

       	if (NumChannels == 2){
			numGotten += getNextStereoSample(dckPtr,(short *)outData16Left,(short *)outData16Right,numToGet);
		}else
			numGotten += getNextMonoSample(dckPtr,(short *)outData16Left,numToGet);

		outData16Left = (uint16_t *)tm_pcm_base; outData16Right = (uint16_t *)(tm_pcm_base + (BUFSIZE*2));
		j=0;
	}while(length > 0);
	
	lastpos += numGotten;	
}

void loadSamples(int SmplsPerFrame)
{
    static uint8_t *aData = NULL;
    static unsigned long chunkSamples;
	static int bps[] = {1,2,2,4};	
    int format;

	
	if (wFormat != 1){
		loadDUKData(duck_handle, SmplsPerFrame,wFormat);
		return;
	}
	
	if((BytesPerSec/NumChannels) == SamplesPerSec)
		format = 0;
	else
		format = 2;
	
	format += NumChannels-1;
	
	/* PCM audio needs no decompression, just load it to the buffer */
	do{
	    if (aChunkIndex < 0){          
	    	aChunkIndex = getNextAudio(duck_handle,(void **)&aData,&chunkSamples);
			if (aChunkIndex < 0){
				if (aChunkIndex == -1){
					chunkSamples = 2000; /* arbitrary number of empty samples */
					aData = NULL;
				}
				else return;
			}
			chunkSamples /= bps[format];
		}
		if (chunkSamples <= (unsigned long)SmplsPerFrame){           
			loadPCMData(aData,chunkSamples,format);
			SmplsPerFrame -= chunkSamples;
			releaseChunk(duck_handle,aChunkIndex,0);
			aChunkIndex = -1;
		}else{                                          
			loadPCMData(aData,SmplsPerFrame,format);  
			chunkSamples -= SmplsPerFrame;
			if (aData != NULL) aData += SmplsPerFrame*bps[format];
			SmplsPerFrame = 0;
		}
	}while (SmplsPerFrame > 0);
	

}   

void resetFrameNum(void)
{
	targetFrameSample = GlobalBPF;
	
	if (SamplesPerSec == 44100)    
		targetFrameSample += GlobalBPF;
		
	targetSample = totalSamples = 0;
	
	*fPtr = 0;                                           
}

SndPcmPlayAdr my_pcm_adr;
static uint8_t last_radr;   

/* loadAudio keeps time and transfers audio to the sound processor's buffer*/

void loadAudio(int playing)
{
    static int tick = 0;
    uint8_t radr;

	if (!playing){
		resetFrameNum();
		return;
	}

	/* 22050/60 = 367.5 samples per frame, so 367 and 368 alternate */
	/* at 50 Hz (PAL): 44100/50 = 882 samples, 22050/50 = 441 */
	if (tm_vblank_hz == 50)
		totalSamples += (SamplesPerSec == 44100) ? 882 : 441;
	else if (SamplesPerSec == 44100)
		totalSamples += 735;
	else
		totalSamples += 367 + (tick ^= 1);

    if (playAudio){
	    /* based on where it reports the play counter to be (4K sample granular),
	       correct for drift between the video and audio subsystems, this keeps the 
	       video in sync with the audio, Tom Miley at Sega mentioned how the audio 
	       rates may drift with loading */
		SND_GetPcmPlayAdr(&my_pcm_adr, tm_pcm_stream);
		radr = SND_PCM_RADR(my_pcm_adr);
		if (radr != last_radr){
			last_radr = radr;
			/* only place totalSamples follows real playback; elsewhere it is estimated per frame */
			targetSample += 0x1000;
			totalSamples = targetSample;
		}
	}

	/**** now see if we need to update the frame counter ****/
    while (totalSamples >= targetFrameSample){
    
		targetFrameSample += GlobalBPF;
	
	    if (SamplesPerSec == 44100)	/* do it again if running at 44K */    
			targetFrameSample += GlobalBPF;
		
		(*fPtr)++;
		/* the tables have entries for 0..30 fps; a higher rate would index past them */
		if (GlobalFrameRate > 0 && GlobalFrameRate < (int)sizeof(modFPS) && modFPS[GlobalFrameRate] && (GlobalBPF == samplesPerFPS[GlobalFrameRate])){
		    targetFrameSample += !((*fPtr) % modFPS[GlobalFrameRate]);
		    
		    if (SamplesPerSec == 44100)  /* do it again if running at 44K */
		    	targetFrameSample += !((*fPtr) % modFPS[GlobalFrameRate]);	    	          
		}
	}
}

void tm_audio_configure(const TmConfig *config)
{
	tm_pcm_base = 0x25A00000 + config->pcmRingOffset;
	tm_pcm_stream = config->pcmStream;
	tm_pcm_level = config->pcmLevel;
	tm_pcm_pan = config->pcmPan;
	tm_vblank_hz = config->vblankHz;
}

/* main sound kickoff routine  */
         
int prebuffer = 0;
         
void duckAudioInitSW(void)
{

    getFrameRates(duck_handle, &GlobalFrameRate, &GlobalBPF, &prebuffer);    

	aChunkIndex = -1;
	lastpos = 0;
	
    playAudio = (getAudioInfo(duck_handle, &NumChannels, &SamplesPerSec, &BytesPerSec, &wFormat) != NULL);
    
	if (playAudio){
		if (wFormat > 1){
			resetStereo4Bit(duck_handle);
			resetMono4Bit(duck_handle);
		}
	    loadSamples(prebuffer);	/* get prebuffered samples */
	}
}

SndPcmChgPrm pcm_chg;
SndPcmStartPrm pcm_start;

void pauseAudio(void)
{
	if (playAudio) SND_StopPcm(tm_pcm_stream);
}

void resumeAudio(void)
{
	/* SND_StartPcm plays from the ring start (SADR) but lastpos is not reset here, */
	/* so the write position and the play position may be offset after a resume */
	if (playAudio) SND_StartPcm(&pcm_start, &pcm_chg);
}

void duckAudioStart(void)
{
    
	if (playAudio){
		/* fill in the PCM start and change structures */
	    
	    if((BytesPerSec/SamplesPerSec) == NumChannels) 
			SND_PRM_MODE(pcm_start) = SND_MD_8;
		else 
			SND_PRM_MODE(pcm_start) = SND_MD_16;
	    
	    if (NumChannels == 2)
			SND_PRM_MODE(pcm_start) |= SND_MD_STEREO;
	    else                           
			SND_PRM_MODE(pcm_start) |= SND_MD_MONO;
	    
	    if (wFormat > 1){
			if (NumChannels == 1)
				SND_PRM_MODE(pcm_start) = SND_MD_16 | SND_MD_MONO;
		    else
		    	SND_PRM_MODE(pcm_start) = SND_MD_16 | SND_MD_STEREO;	    
		}                                                                   

	    /* SADR counts 16-byte units from sound RAM 0x25A00000 */
	    /* each channel holds BUFSIZE samples; R follows L at BUFSIZE bytes (8-bit) */
	    /* or at 2*BUFSIZE bytes (16-bit), see loadPCMData */
	    SND_PRM_SADR(pcm_start) = (uint16_t)((tm_pcm_base - 0x25A00000) >> 4);
	    SND_PRM_SIZE(pcm_start) = BUFSIZE;   /* ~36k buffer x2 */
		SND_PRM_NUM(pcm_chg) = tm_pcm_stream;
		SND_PRM_LEV(pcm_chg) = tm_pcm_level;
		SND_PRM_PAN(pcm_chg) = tm_pcm_pan;
		SND_PRM_PICH(pcm_chg) = (SamplesPerSec == 44100) ? 0 : 0x7800; /* set play speed 22 or 44 khz*/
		SND_L_EFCT_IN(pcm_chg) = 0;
		SND_L_EFCT_LEV(pcm_chg) = 0;
		SND_R_EFCT_IN(pcm_chg) = 0;
		SND_R_EFCT_LEV(pcm_chg) =  0;
	    
	    /* get this show on the road with the SND_StartPcm command */
		SND_StartPcm(&pcm_start, &pcm_chg);
		SND_GetPcmPlayAdr(&my_pcm_adr, tm_pcm_stream);
		last_radr = SND_PCM_RADR(my_pcm_adr);
	}
	
	resetFrameNum();
	playing = TRUE;
}
void duckAudioEnd(void)
{

	if (playAudio) SND_StopPcm(tm_pcm_stream);
	
	aChunkIndex = -1;
	lastpos = 0;
}
