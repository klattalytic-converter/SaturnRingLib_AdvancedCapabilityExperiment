//
//pcmsys.h
//
#ifndef __PCMSYS_H__
# define __PCMSYS_H__

#if defined(SRL_USE_SGL_SOUND_DRIVER) && SRL_USE_SGL_SOUND_DRIVER == 1
#error "calypone loads its own 68K driver and clears sound RAM; build with SRL_USE_SGL_SOUND_DRIVER = 0"
#endif
#if defined(SRL_SCSP_OWNER_AVR)
#error "calypone and avr both load a 68K program; enable only one"
#endif
#if !defined(SRL_SCSP_OWNER_CALYPONE)
#error "add calypone to MODULES_EXTRA in the project makefile"
#endif

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#include <sgl.h>
#include <sega_gfs.h>
#include <sega_cdc.h>

//////////////////////////////////////////////////////////////////////////////
//Address mapping shorthand
#define MAP_TO_SCSP(sh2map_snd_adr) ((sh2map_snd_adr - SNDRAM))
//////////////////////////////////////////////////////////////////////////////
//No Touchy Sound Ram Start!
#define SNDRAM  (631242752)
// 1KB here is reserved for interrupts
#define SNDPRG (SNDRAM + 0x408)
//Also the end of sound RAM
#define PCMEND	(SNDRAM + 0x7F000)
//////////////////////////////////////////////////////////////////////////////
#define DRV_SYS_END (49 * 1024) //System defined safe end of driver's address space (must match 68k/main.c)
#define PCM_CTRL_MAX (93)
//////////////////////////////////////////////////////////////////////////////
#define	PCM_ALT_LOOP	(3)
#define PCM_RVS_LOOP	(2)
#define PCM_FWD_LOOP	(1)
#define PCM_VOLATILE	(0)
#define PCM_PROTECTED	(-1)
#define PCM_SEMI		(-2)
#define ADX_STREAM		(-3)
//////////////////////////////////////////////////////////////////////////////
#define PCM_TYPE_ADX (2) // 4-bit (compressed audio)
#define PCM_TYPE_8BIT (1) // 8-bit
#define PCM_TYPE_16BIT (0) // 16-bit
//////////////////////////////////////////////////////////////////////////////
#ifndef PCM_SYS_REGION
	#if defined(SRL_MODE_PAL)
		#define PCM_SYS_REGION	(1)
	#else
		#define PCM_SYS_REGION	(0) //0 for NTSC, 1 for PAL
	#endif
#endif
//////////////////////////////////////////////////////////////////////////////
#define PCM_PAN_LEFT	(1<<4)
#define PCM_PAN_RIGHT	(0)
//////////////////////////////////////////////////////////////////////////////
#define ADX_MASTER_768 (0)
#define ADX_MASTER_1152 (1)
#define ADX_MASTER_1536 (2)
#define ADX_MASTER_2304 (3)
/* 7.68 Data */
#define ADX_768_COEF_1 (4401)
#define ADX_768_COEF_2 (-1183)
/* 11.52 data */
#define ADX_1152_COEF_1 (5386)
#define ADX_1152_COEF_2 (-1771)
/* 15.36 data */
#define ADX_1536_COEF_1 (5972)
#define ADX_1536_COEF_2 (-2187)
/* 23.04 data */
#define ADX_2304_COEF_1 (6631)
#define ADX_2304_COEF_2 (-2685)
//////////////////////////////////////////////////////////////////////////////
// 6400 Hz for PAL
#define ADX_PAL_640 (4)
#define ADX_640_COEF_1 (3915)
#define ADX_640_COEF_2 (-936)
// 9600 Hz for PAL
#define ADX_PAL_960 (5)
#define ADX_960_COEF_1 (4963)
#define ADX_960_COEF_2 (-1504)
// 12800 Hz for PAL
#define ADX_PAL_1280 (6)
#define ADX_1280_COEF_1 (5612)
#define ADX_1280_COEF_2 (-1923)
// 19200 Hz for PAL
#define ADX_PAL_1920 (7)
#define ADX_1920_COEF_1 (6359)
#define ADX_1920_COEF_2 (-2469)
//////////////////////////////////////////////////////////////////////////////
#define SDRV_OK				(0)
#define SDRV_ERR_PARAM		(-1)
#define SDRV_ERR_FILE		(-2)
#define SDRV_ERR_MEMORY		(-3)
#define SDRV_ERR_NO_REPLY	(-4)
#define SDRV_ERR_DSP_MEMORY	(-5)
#define SDRV_ERR_DSP_OWNER	(-6)
//////////////////////////////////////////////////////////////////////////////
// SCSP features carried over from Tethys
#define DSP_EFFECT_OUTPUTS	(16)
#define DSP_IMAGE_BYTES		(1280)

#define PCM_LFO_SAW			(0)
#define PCM_LFO_SQUARE		(1)
#define PCM_LFO_TRIANGLE	(2)
#define PCM_LFO_NOISE		(3)

#define PCM_SOURCE_SAMPLE	(0)
#define PCM_SOURCE_NOISE	(1)
#define PCM_SOURCE_SILENCE	(2)

typedef struct {
	char loopType; //[0,1,2,3] No loop, normal loop, reverse loop, alternating loop
	unsigned char bitDepth; //0, 1, or 2; 0 is 16-bit, 1 is 8-bit, 2 is ADX
	unsigned short hiAddrBits; //bits 19-16 of...
	unsigned short loAddrBits; //Two 16-bit chunks that when combined, form the start address of the sound.
	unsigned short LSA; //The # of samples forward from the start address to return to after loop.
	unsigned short playsize; //The # of samples to play before the sound shall loop. **Otherwise used as the length of the sound.** Do not leave at 0!
						//8 bit PCM is 1 byte per sample. 16 bit PCM is 2 bytes per sample. Therefore an 8bit PCM is a maximum of 64KB, and 16bit is 128KB.
	unsigned short pitchword; //the OCT & FNS word to use in the ICSR, verbatim.
	unsigned char pan; //Direct pan setting
	unsigned char volume; //TL setting (note: volume entered is computed with (255-volume) entered into the TL register; TL is a non-linear scale)
	unsigned short bytes_per_blank; //Bytes the PCM will play every time the driver is run (vblank)
	unsigned short decompression_size; //Size of the buffer used for an ADX sound effect. Specifically sized by Master SH2.
	unsigned char sh2_permit; //Does the SH2 permit this command? If TRUE, run the command. If FALSE, key its ICSR OFF.
	char icsr_target; //Which explicit ICSR is this to land in? Can be controlled by SH2 or by driver.
	// Slot parameters carried over from Tethys (c) 2024 Teuthida, MIT licence. 0 keeps ponèSound's behaviour.
	unsigned short attack_decay; //Slot word 0x08: D2R, D1R, EGHOLD, AR. 0 = AR 31 only.
	unsigned short release; //Slot word 0x0A: LPSLNK, KRS, DL, RR. 0 = RR 31 only.
	unsigned short fm; //Slot word 0x0E: MDL, MDXSL, MDYSL.
	unsigned short lfo; //Slot word 0x12: LFORE, LFOF, PLFOWS, PLFOS, ALFOWS, ALFOS.
	unsigned short dsp_send; //Slot word 0x14: ISEL, IMXL.
	unsigned short key_bits; //Slot word 0x00: SBCTL, SSCTL.
} _PCM_CTRL; //Driver Local Command Struct

typedef struct {
	volatile unsigned int adx_stream_length; //Length of the ADX stream (in ADX frames)
	volatile unsigned short start; //System Start Boolean
	volatile char	adx_buffer_pass[2]; //Booleans
	volatile short drv_adx_coef_1; //The (signed!) coefficient 1 the driver will use to build ADX multiplication tables.
	volatile short drv_adx_coef_2; //The (signed!) coefficient 2 the driver will use to build ADX multiplication tables.
	volatile _PCM_CTRL * pcmCtrl;
	volatile unsigned char cdda_left_channel_vol_pan; // Redbook left channel volume & pan.
	volatile unsigned char cdda_right_channel_vol_pan; // Redbook right channel volume & pan.
	volatile unsigned char effect_levels[DSP_EFFECT_OUTPUTS]; // EFSDL << 5 | EFPAN of DSP outputs EFREG 0-15
} sysComPara;


typedef struct {
	unsigned short one_half; //[this is 32768 or 0x8000]
	short offset2data;
	unsigned char format; //[this is 3]
	unsigned char block_size; //[this is 18]
	unsigned char bit_depth; //[this is 4]
	unsigned char channels; //[this should be 1]
	unsigned int sample_rate;
	unsigned int sample_ct;
	unsigned short hp_cutoff; //[this should be 500]
	unsigned char loop;
	unsigned char illegal; //[Boolean, 0 for false, 1 for true]
} adx_header;

//

//
extern	sysComPara * m68k_com;
extern	unsigned int * scsp_load;
extern volatile unsigned short * master_volume;
extern unsigned short driver_master_volume;
extern short numberPCMs;

//
// System functions shared for pcmstm.c/h
//
short			convert_bitrate_to_pitchword(short sampleRate);
short			calculate_bytes_per_blank(int sampleRate, bool is8Bit, bool isPAL);
short 			lcm(short a, short b);
void			cd_init(void);

short	load_16bit_pcm(const char * filename, int sampleRate);
short	load_8bit_pcm(const char * filename, int sampleRate);
short	load_adx(const char * filename);
short	load_pcm_memory(const void * data, int size, int sampleRate, bool is8Bit); //data: 4-byte aligned, readable up to size rounded up to 4
short	load_drv(int master_adx_frequency);
bool	sdrv_running(void);

void	set_master_volume(unsigned short volume);
void	pcm_play(short pcmNumber, char ctrlType, unsigned char volume);
void	pcm_parameter_change(short pcmNumber, unsigned char volume, unsigned char pan);
void	pcm_cease(short pcmNumber);

//
// SCSP slot features carried over from Tethys. Each call changes how the sound starts the next time it plays
// (looping sounds pick the change up every frame). A newly loaded sound starts with all of them off.
//
void	pcm_set_envelope(short pcmNumber, unsigned char attack_rate, unsigned char decay1_rate, unsigned char decay2_rate,
						unsigned char decay_level, unsigned char release_rate);
void	pcm_set_lfo(short pcmNumber, unsigned char frequency, unsigned char pitch_wave, unsigned char pitch_depth,
						unsigned char amplitude_wave, unsigned char amplitude_depth);
void	pcm_set_fm(short pcmNumber, unsigned char level, unsigned char x_select, unsigned char y_select);
void	pcm_set_source(short pcmNumber, unsigned char source, unsigned char bit_invert);
void	pcm_set_dsp_send(short pcmNumber, unsigned char mixer_input, unsigned char level);
void	pcm_clear_slot_parameters(short pcmNumber);

//
// SCSP DSP (Tethys effect images: 1280 bytes = COEF, MADRS and MPRO from 0x25B00700 to 0x25B00BFF)
//
short	load_dsp_effect(const char * filename);

// Sound RAM above `sound_ram_offset` is left alone, for example for avr's window (avrWindowBase()). Call it before loading
// samples. Fails with SDRV_ERR_MEMORY if samples already reach that far. pcm_sample_limit() is the current end.
short	pcm_reserve_top(unsigned int sound_ram_offset);
unsigned int	pcm_sample_limit(void);
void	dsp_set_effect_level(short output, unsigned char level, unsigned char pan);

//
// Usage:
// Intended as the "level reset" function.
// Does not soft or hard reset driver. To do that, re-load the driver binary (run load_drv again).
// This instead resets the loading pointer and number of PCMs to a specific PCM number.
// In use with proper sequence of asset loading, a certain number of sound assets can be retained in sound memory, with others discarded.
//
// The argument "highest_pcm_number_to_keep" is the latest sequentially loaded PCM in sound RAM that signals the point at which:
// Any PCM number loaded earlier than this will be kept in memory and its number still valid to play the sound.
// Any PCM number loaded later than this will be ignored in memory when loading new sounds, but the number is still valid to play sound.
void	pcm_reset(short default_pcm_count);

void	sdrv_vblank_rq(void);

//
// Redbook support
// Credit: ndiddy, ReyeMe, CyberWarriorX [Iapetus]
//

void CDDA_SetVolume(int vol);
void CDDA_SetChannelVolPan(unsigned char left_channel, unsigned char right_channel);
void CDDA_Play(int fromTrack, int toTrack, bool loop);
void CDDA_PlaySingle(int track, bool loop);
void CDDA_Stop(void);

#ifdef __cplusplus
}
#endif

#endif
