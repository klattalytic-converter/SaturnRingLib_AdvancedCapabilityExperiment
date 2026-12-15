//pcm_sys.c
//this file is compiled separately
//hopefully somewhat portable
//
#include <calypone/pcmsys.h>
#include "calypone_srl.h"

static const int logtbl[] = {
/* 0 */		0,
/* 1 */		1,
/* 2 */		2, 2,
/* 4 */		3, 3, 3, 3,
/* 8 */		4, 4, 4, 4, 4, 4, 4, 4,
/* 16 */	5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5,
/* 32 */	6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6,
			6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6,
/* 64 */	7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,
			7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,
			7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,
			7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,
/* 128 */	8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
			8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
			8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
			8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
			8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
			8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
			8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
			8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8
	};

#define PCM_MSK1(a)				((a)&0x0001)
#define PCM_MSK3(a)				((a)&0x0007)
#define PCM_MSK4(a)				((a)&0x000F)
#define PCM_MSK5(a)				((a)&0x001F)
#define PCM_MSK10(a)			((a)&0x03FF)

#define PCM_SCSP_FREQUENCY					(44100L)

#define PCM_CALC_OCT(smpling_rate) 											\
		((int)logtbl[PCM_SCSP_FREQUENCY / ((smpling_rate) + 1)])

#define PCM_CALC_SHIFT_FREQ(oct)											\
		(PCM_SCSP_FREQUENCY >> (oct))

#define PCM_CALC_FNS(smpling_rate, shift_freq)								\
		((((smpling_rate) - (shift_freq)) << 10) / (shift_freq))

#define PCM_SET_PITCH_WORD(oct, fns)										\
		((int)((PCM_MSK4(-(oct)) << 11) | PCM_MSK10(fns)))

#define SCSP_MEM4MB_MVOL	((volatile unsigned short *)(SNDRAM + 0x100400))
#define DRV_FILE_NAME		"SDRV.BIN"
#define DRV_MAX_SIZE		((SNDPRG - SNDRAM) + DRV_SYS_END)
#define DRV_REPLY_FRAMES	(300)
#define SMPC_QUEUE_FRAMES	(2)
#define DSP_REGS			(SNDRAM + 0x100700)
#define DSP_MPRO_OFFSET		(0x100)
#define DSP_COEF_MADRS_WORDS	(64 + 32)
// KRS 0xF: key rate scaling off, so envelope rates do not follow pitch.
#define ENV_KRS_OFF			(0xF << 10)
#define DSP_MPRO_STEPS		(128)
#define DSP_MPRO_MRD		(1 << 13)
#define DSP_MPRO_MWT		(1 << 14)

	sysComPara * m68k_com = (sysComPara *)((SNDPRG + DRV_SYS_END) | 0x20000000);
	static unsigned int * scsp_loading_start = (unsigned int*)(0x408 + DRV_SYS_END + 0x20); //Local loading address for sound data, is DRV_SYS_END ahead of the SNDPRG, and ahead of the communication data
	unsigned int * scsp_load;
	volatile unsigned short * master_volume = SCSP_MEM4MB_MVOL;
	unsigned short driver_master_volume = 0;
	short numberPCMs = 0;

static volatile bool drv_running = false;
static void	smpc_sound_command(bool sound_on)
{
	bool failed = sound_on ? slSoundOnWait() : slSoundOffWait();
	if(!failed) return;

	if(sound_on) slSoundOn(); else slSoundOff();
	for(int frame = 0; frame < SMPC_QUEUE_FRAMES; frame++) calypone_srl_synchronize();
}
static bool vblank_hooked = false;
static void (*stream_vblank_handler)(void) = NULL;

static short adx_coef_tbl[8][2] =
{
	{ADX_768_COEF_1,   ADX_768_COEF_2},
	{ADX_1152_COEF_1, ADX_1152_COEF_2},
	{ADX_1536_COEF_1, ADX_1536_COEF_2},
	{ADX_2304_COEF_1, ADX_2304_COEF_2},
	{ADX_640_COEF_1,   ADX_640_COEF_2},
	{ADX_960_COEF_1,   ADX_960_COEF_2},
	{ADX_1280_COEF_1, ADX_1280_COEF_2},
	{ADX_1920_COEF_1, ADX_1920_COEF_2}
};

static bool fits_in_sound_ram(unsigned int bytes)
{
	return ((unsigned int)scsp_load + bytes) <= pcm_sample_limit();
}

static int32_t cd_file_size(const char * filename, int32_t * fid)
{
	int32_t file_size = -1;

	*fid = GFS_NameToId((int8_t *)filename);
	if(*fid < 0) return -1;

	GfsHn gfs = GFS_Open(*fid);
	if(gfs == NULL) return -1;

	GFS_GetFileInfo(gfs, NULL, NULL, &file_size, NULL);
	GFS_Close(gfs);
	return file_size;
}

//MVOL is a 4-bit number; values 0-15 are valid.
//If the value is higher than 15, this will just cap it at 15.
void	set_master_volume(unsigned short volume)
{
	volume = (volume >= 0xF) ? 0xF : volume;
	*master_volume = 0x200 | (volume & 0xF);
	driver_master_volume = volume;
}

// Shared by the pcm_* setters.
static bool valid_pcm(short pcmNumber)
{
	return pcmNumber >= 0 && pcmNumber < PCM_CTRL_MAX && drv_running;
}

void	pcm_play(short pcmNumber, char ctrlType, unsigned char volume)
{
	if(!valid_pcm(pcmNumber)) return;
	m68k_com->pcmCtrl[pcmNumber].sh2_permit = 1;
	m68k_com->pcmCtrl[pcmNumber].volume = volume;
	m68k_com->pcmCtrl[pcmNumber].loopType = ctrlType;
}

void	pcm_parameter_change(short pcmNumber, unsigned char volume, unsigned char pan)
{
	if(!valid_pcm(pcmNumber)) return;
	m68k_com->pcmCtrl[pcmNumber].volume = volume;
	m68k_com->pcmCtrl[pcmNumber].pan = pan;
}

void	pcm_cease(short pcmNumber)
{
	if(!valid_pcm(pcmNumber)) return;
	if(m68k_com->pcmCtrl[pcmNumber].loopType <= 0) //If it is a volatile or protected sound, the expected control method is to mute the sound and let it end itself.
	{												//Protected sounds have a permission state of "until they end".
	m68k_com->pcmCtrl[pcmNumber].volume = 0;
	} else {
	m68k_com->pcmCtrl[pcmNumber].sh2_permit = 0; //If it is a looping sound, the control method is to command it to stop.
	}
}

void	pcm_clear_slot_parameters(short pcmNumber)
{
	if(!valid_pcm(pcmNumber)) return;
	volatile _PCM_CTRL * ctrl = &m68k_com->pcmCtrl[pcmNumber];
	ctrl->attack_decay = 0;
	ctrl->release = 0;
	ctrl->fm = 0;
	ctrl->lfo = 0;
	ctrl->dsp_send = 0;
	ctrl->key_bits = 0;
}

void	pcm_set_envelope(short pcmNumber, unsigned char attack_rate, unsigned char decay1_rate, unsigned char decay2_rate,
						unsigned char decay_level, unsigned char release_rate)
{
	if(!valid_pcm(pcmNumber)) return;
	m68k_com->pcmCtrl[pcmNumber].attack_decay = ((decay2_rate & 0x1F) << 11) | ((decay1_rate & 0x1F) << 6) | (attack_rate & 0x1F);
	m68k_com->pcmCtrl[pcmNumber].release = ENV_KRS_OFF | ((decay_level & 0x1F) << 5) | (release_rate & 0x1F);
}

void	pcm_set_lfo(short pcmNumber, unsigned char frequency, unsigned char pitch_wave, unsigned char pitch_depth,
						unsigned char amplitude_wave, unsigned char amplitude_depth)
{
	if(!valid_pcm(pcmNumber)) return;
	m68k_com->pcmCtrl[pcmNumber].lfo = ((frequency & 0x1F) << 10) | ((pitch_wave & 3) << 8) | ((pitch_depth & 7) << 5) |
						((amplitude_wave & 3) << 3) | (amplitude_depth & 7);
}

void	pcm_set_fm(short pcmNumber, unsigned char level, unsigned char x_select, unsigned char y_select)
{
	if(!valid_pcm(pcmNumber)) return;
	m68k_com->pcmCtrl[pcmNumber].fm = ((level & 0xF) << 12) | ((x_select & 0x3F) << 6) | (y_select & 0x3F);
}

void	pcm_set_source(short pcmNumber, unsigned char source, unsigned char bit_invert)
{
	if(!valid_pcm(pcmNumber)) return;
	m68k_com->pcmCtrl[pcmNumber].key_bits = ((bit_invert & 3) << 9) | ((source & 3) << 7);
}

void	pcm_set_dsp_send(short pcmNumber, unsigned char mixer_input, unsigned char level)
{
	if(!valid_pcm(pcmNumber)) return;
	m68k_com->pcmCtrl[pcmNumber].dsp_send = ((mixer_input & 0xF) << 3) | (level & 7);
}

void	dsp_set_effect_level(short output, unsigned char level, unsigned char pan)
{
	if(output < 0 || output >= DSP_EFFECT_OUTPUTS || !drv_running) return;
	m68k_com->effect_levels[output] = ((level & 7) << 5) | (pan & 0x1F);
}

static unsigned int sample_limit = (unsigned int)(PCMEND - SNDRAM);

unsigned int	pcm_sample_limit(void)
{
	return sample_limit;
}

short	pcm_reserve_top(unsigned int sound_ram_offset)
{
	// Only moves the end down, and never below what is already loaded.
	if(sound_ram_offset > (unsigned int)(PCMEND - SNDRAM) || sound_ram_offset < (unsigned int)scsp_load) return SDRV_ERR_MEMORY;
	sample_limit = sound_ram_offset;
	return SDRV_OK;
}

short	load_dsp_effect(const char * filename)
{
#ifdef SRL_SCSP_DSP_OWNER_AVR
	// avr owns the DSP program; calypone's effect loader would overwrite it.
	(void)filename;
	return SDRV_ERR_DSP_OWNER;
#endif
	if(!drv_running) return SDRV_ERR_PARAM;

	int32_t local_name;
	if(cd_file_size(filename, &local_name) != DSP_IMAGE_BYTES) return SDRV_ERR_FILE;

	unsigned short * image = (unsigned short *)calypone_srl_alloc(DSP_IMAGE_BYTES);
	if(image == NULL) return SDRV_ERR_MEMORY;

	if(GFS_Load(local_name, 0, image, DSP_IMAGE_BYTES) < DSP_IMAGE_BYTES)
	{
		calypone_srl_free(image);
		return SDRV_ERR_FILE;
	}

	const unsigned short * program = &image[DSP_MPRO_OFFSET / 2];
	for(int step = 0; step < DSP_MPRO_STEPS; step++)
	{
		// MWT/MRD would use the DSP ring, which RBC leaves unset, so such programs are refused.
		if(program[step * 4 + 2] & (DSP_MPRO_MRD | DSP_MPRO_MWT))
		{
			calypone_srl_free(image);
			return SDRV_ERR_DSP_MEMORY;
		}
	}

	// COEF 0x700, MADRS 0x780, MPRO 0x800. MPRO is cleared first, so a half-written program runs only a few samples.
	volatile unsigned short * dsp = (volatile unsigned short *)DSP_REGS;
	for(int i = DSP_MPRO_OFFSET / 2; i < DSP_IMAGE_BYTES / 2; i++) dsp[i] = 0;
	for(int i = 0; i < DSP_COEF_MADRS_WORDS; i++) dsp[i] = image[i];
	for(int i = DSP_MPRO_OFFSET / 2; i < DSP_IMAGE_BYTES / 2; i++) dsp[i] = image[i];

	calypone_srl_free(image);
	return SDRV_OK;
}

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
// Pass -1 to this function to clear all PCMs.
void	pcm_reset(short highest_pcm_number_to_keep)
{
	//For clearing all sounds, input is negative
	if(highest_pcm_number_to_keep < 0) {
		scsp_load = scsp_loading_start;
		numberPCMs = 0;
		return;
	}
	if(highest_pcm_number_to_keep >= PCM_CTRL_MAX || !drv_running) return;

	numberPCMs = highest_pcm_number_to_keep+1;
	scsp_load = (unsigned int *)((unsigned int)(m68k_com->pcmCtrl[highest_pcm_number_to_keep].hiAddrBits<<16) | (int)(m68k_com->pcmCtrl[highest_pcm_number_to_keep].loAddrBits));
	if(m68k_com->pcmCtrl[highest_pcm_number_to_keep].bitDepth == 2)
	{ //If this is an ADX sound, offset the loading pointer by # of frames by 18. Address includes 18-byte header offset.
		scsp_load = (unsigned int *)((unsigned int)scsp_load + (m68k_com->pcmCtrl[highest_pcm_number_to_keep].playsize * 18));
	} else if(m68k_com->pcmCtrl[highest_pcm_number_to_keep].bitDepth == 1)
	{ //If this is an 8-bit PCM, offset the loading pointer by the playsize, exactly (one byte samples).
		scsp_load = (unsigned int *)((unsigned int)scsp_load + m68k_com->pcmCtrl[highest_pcm_number_to_keep].playsize);
	} else if(m68k_com->pcmCtrl[highest_pcm_number_to_keep].bitDepth == 0)
	{ //If this is a 16-bit PCM, offset the loading pointer by the playsize, shifted left once (two byte samples).
		scsp_load = (unsigned int *)((unsigned int)scsp_load + (m68k_com->pcmCtrl[highest_pcm_number_to_keep].playsize<<1));
	}
	scsp_load = (unsigned int *)(((unsigned int)scsp_load + 3) & ~3);
}

void    cd_init(void)
{
	calypone_srl_cd_init();
}

//////////////////////////////////////////////////////////////////////////////

static short	load_driver_binary(const char * filename, int master_adx_frequency)
{
	int32_t local_name;
	int32_t file_size = cd_file_size(filename, &local_name);
	if(file_size <= 0 || file_size > DRV_MAX_SIZE) return SDRV_ERR_FILE;

	// Volatile loading buffer
	// This memory is not permanently used, its just a place to temporarily store the driver binary
	int32_t buffer_size = (file_size + 3) & ~3;
	void * buffer = calypone_srl_alloc(buffer_size);
	if(buffer == NULL) return SDRV_ERR_MEMORY;
	((uint32_t *)buffer)[(buffer_size >> 2) - 1] = 0;

	if(GFS_Load(local_name, 0, buffer, file_size) < file_size)
	{
		calypone_srl_free(buffer);
		return SDRV_ERR_FILE;
	}

	//The immediacy of these commands is important.
	//As per SEGA technical bulletin 51, the Sound CPU is not to be turned off for more than 0.5 seconds.
	// Turn off Sound CPU
	smpc_sound_command(false);
	// Clear Sound Ram
	for (int i = 0; i < 0x80000; i+=4){
		*(volatile unsigned int *)(SNDRAM + i) = 0x00000000;
	}
	//Set max master volume + 4mbit memory
	set_master_volume(0xF);
	//Copy the driver binary (code) over to sound RAM. The binary includes the vector table information.
	slDMACopy(buffer, (void*)SNDRAM, buffer_size);
	slDMAWait();
	//Set the ADX coefficients for the driver to use, if one was selected.
	m68k_com->drv_adx_coef_1 = adx_coef_tbl[master_adx_frequency][0];
	m68k_com->drv_adx_coef_2 = adx_coef_tbl[master_adx_frequency][1];

	// Turn on Sound CPU again
	smpc_sound_command(true);
	//
	calypone_srl_free(buffer);
	return SDRV_OK;
}

static void		pcmsys_vblank(void)
{
	if(!drv_running) return;
	if(stream_vblank_handler != NULL) stream_vblank_handler();
	sdrv_vblank_rq();
}

void			pcmsys_set_stream_vblank(void (*handler)(void))
{
	stream_vblank_handler = handler;
}

bool			sdrv_running(void)
{
	return drv_running;
}

short			load_drv(int master_adx_frequency)
{
	if(master_adx_frequency < ADX_MASTER_768 || master_adx_frequency > ADX_PAL_1920) return SDRV_ERR_PARAM;
	drv_running = false;

	// Make sure SCSP is set to 512k mode
	// 0x02 in the low byte is MEM4MB, bit 9 of the 16-bit register at 0x25B00400.
	*(volatile unsigned char *)(0x25B00400) = 0x02;


	// Copy driver over
	short result = load_driver_binary(DRV_FILE_NAME, master_adx_frequency);
	if(result != SDRV_OK) return result;

	// 68K writes 0xFFFF after its structs reset and 0x7777 after the ADX tables.
	// Any non-zero value ends this wait, so load_drv can return before the tables are built.
	for(int frame = 0; m68k_com->start == 0; frame++)
	{
		if(frame >= DRV_REPLY_FRAMES) return SDRV_ERR_NO_REPLY;
		calypone_srl_synchronize();
	}

	scsp_load = scsp_loading_start; // Re-set loading pointer.
	//Additionally, reset the number of PCMs.
	numberPCMs = 0;

	drv_running = true;
	if(!vblank_hooked)
	{
		calypone_srl_add_vblank(pcmsys_vblank);
		vblank_hooked = true;
	}
	return SDRV_OK;
}

short			calculate_bytes_per_blank(int sampleRate, bool is8Bit, bool isPAL)
{
	int frameCount = (isPAL == true) ? 50 : 60;
	int sampleSize = (is8Bit == true) ? 8 : 16;
	return ((sampleRate * sampleSize)>>3)/frameCount;

}

short			convert_bitrate_to_pitchword(short sampleRate)
{

	int octr;
	int shiftr;
	int fnsr;

	octr = PCM_CALC_OCT(sampleRate);
	shiftr = PCM_CALC_SHIFT_FREQ(octr);
	fnsr = PCM_CALC_FNS(sampleRate, shiftr);

	return PCM_SET_PITCH_WORD(octr, fnsr);
}

static unsigned int	round_up_4(unsigned int bytes)
{
	return (bytes + 3) & ~3u;
}

// Fill the next PCM control slot for a sound already sitting at scsp_load, and advance scsp_load.
static short	register_pcm(int32_t file_size, unsigned int playsize, int sampleRate, bool is8Bit)
{
	volatile _PCM_CTRL * ctrl = &m68k_com->pcmCtrl[numberPCMs];
	ctrl->hiAddrBits = (unsigned short)( (unsigned int)scsp_load >> 16);
	ctrl->loAddrBits = (unsigned short)( (unsigned int)scsp_load & 0xFFFF);

	ctrl->pitchword = convert_bitrate_to_pitchword(sampleRate);
	ctrl->playsize = (unsigned short)playsize;
	ctrl->bytes_per_blank = calculate_bytes_per_blank(sampleRate, is8Bit, PCM_SYS_REGION);
	ctrl->bitDepth = is8Bit ? PCM_TYPE_8BIT : PCM_TYPE_16BIT;
	ctrl->loopType = 0; //Initialize as non-looping
	// volume 0 is TL=255 (silent) until pcm_play sets it.
	ctrl->volume = 0;

	pcm_clear_slot_parameters(numberPCMs);
	numberPCMs++; //Increment pcm #
	// Integer add: a pointer += would scale the sound-RAM offset by 4.
	scsp_load = (unsigned int *)((unsigned int )scsp_load + file_size);
	return (numberPCMs-1); //Return the PCM # this sound recieved
}

static short	load_pcm_file(const char * filename, int sampleRate, bool is8Bit)
{
	if(!drv_running) return -1;
	if( (int)scsp_load > 0x7F800) return -1; //Illegal PCM data address, exit
	if( numberPCMs >= PCM_CTRL_MAX) return -1; //Maximum number of PCMs reached, exit

	int32_t local_name;
	int32_t file_size = cd_file_size(filename, &local_name);
	if(file_size <= 0) return -1;

	int32_t max_size = is8Bit ? (64 * 1024) : (128 * 1024);
	if(file_size > max_size) return -1; //PCM size too large for general-purpose playback [could still work with timed execution & offets]

	file_size = (int32_t)round_up_4((unsigned int)file_size);
	unsigned int playsize = is8Bit ? (unsigned int)file_size : (unsigned int)file_size >> 1;
	if(playsize > 0xFFFF || !fits_in_sound_ram(file_size)) return -1;

	if(GFS_Load(local_name, 0, (void *)((unsigned int)scsp_load + SNDRAM), file_size) < 0) return -1;

	return register_pcm(file_size, playsize, sampleRate, is8Bit);
}

short			load_16bit_pcm(const char * filename, int sampleRate)
{
	return load_pcm_file(filename, sampleRate, false);
}

short			load_8bit_pcm(const char * filename, int sampleRate)
{
	return load_pcm_file(filename, sampleRate, true);
}

short			load_pcm_memory(const void * data, int size, int sampleRate, bool is8Bit)
{
	if(!drv_running || data == 0 || size <= 0) return -1;
	if( (int)scsp_load > 0x7F800) return -1; //Illegal PCM data address, exit
	if( numberPCMs >= PCM_CTRL_MAX) return -1; //Maximum number of PCMs reached, exit

	int32_t max_size = is8Bit ? (64 * 1024) : (128 * 1024);
	if(size > max_size) return -1; //Same limit as load_8bit_pcm and load_16bit_pcm

	int32_t file_size = (int32_t)round_up_4((unsigned int)size);
	unsigned int playsize = is8Bit ? (unsigned int)file_size : (unsigned int)file_size >> 1;
	if(playsize > 0xFFFF || !fits_in_sound_ram(file_size)) return -1;

	// data must be 4-byte aligned and readable up to file_size bytes; sound RAM is written in 32-bit words
	const uint32_t * src = (const uint32_t *)data;
	volatile uint32_t * dst = (volatile uint32_t *)((unsigned int)scsp_load + SNDRAM);
	for(int32_t i = 0; i < (file_size >> 2); i++) dst[i] = src[i];

	return register_pcm(file_size, playsize, sampleRate, is8Bit);
}

// Recursive function to return gcd of a and b
static short gcd(short a, short b)
{
    if (a == 0)
        return b;
    return gcd(b % a, a);
}

// Function to return LCM of two numbers
// Used specifically to find the buffer size for ADX sound effects
short lcm(short a, short b)
{
    return (a / gcd(a, b)) * b;
}

short		load_adx(const char * filename)
{
	static adx_header adx;

	if(!drv_running) return -1;
	if( (int)scsp_load > 0x7F800) return -1; //Illegal PCM data address, exit
	if( numberPCMs >= PCM_CTRL_MAX) return -1; //Maximum number of PCMs reached, exit

	int32_t local_name = GFS_NameToId((int8_t *)filename);
	if(local_name < 0) return -1;

//////////////////////////
// Step 1: Load the size of the header from the file to the header's location
//////////////////////////
	if(GFS_Load(local_name, 0, (void *)&adx, sizeof(adx_header)) < (int32_t)sizeof(adx_header)) return -1;
//////////////////////////
// Step 2: Check the data we just loaded and make sure it's an ADX file.
// If the data does not match what the decompression routine expects, this function will return -1.
//////////////////////////
	if(adx.one_half != 32768 || adx.block_size != 18 || adx.bit_depth != 4 || adx.channels != 1) return -1;
//////////////////////////
// Step 3: Parse the data in the header to the sound driver PCM control struct.
// Special things for ADX is the playsize is actually the # of ADX frames, not the number of samples.
// We expect a block size of 16, so each frame has 16 bytes of sample data which is 32 samples.
//////////////////////////
	short bpb = calculate_bytes_per_blank((int)adx.sample_rate, false, PCM_SYS_REGION); //Iniitalize as max volume
	if(bpb != 768 && bpb != 512 && bpb != 384 && bpb != 256 && bpb != 192 && bpb != 128)
	{
		return -2;
	}
/////////////////////////
// Step 4: Load the compressed ADX data to sound RAM, header first, then (sample_ct / 32) frames of 18 bytes.
// We divide the sample count by 32 to retrieve the ADX frame count. We multiply by 18, as that is the size of an ADX 'frame'.
/////////////////////////
	unsigned int data_offset = adx.offset2data + 4;
	unsigned int number_of_bytes_to_load = data_offset + (adx.sample_ct / 32) * 18;
	number_of_bytes_to_load = round_up_4(number_of_bytes_to_load);
	if((adx.sample_ct / 32) > 0xFFFF || !fits_in_sound_ram(number_of_bytes_to_load)) return -1;
	if(GFS_Load(local_name, 0, (void *)((unsigned int)scsp_load + SNDRAM), number_of_bytes_to_load) < 0) return -1;

	// Because we ""dumbly"" load the header to sound RAM, let's give the used pointer the offset.
	unsigned int working_address = (unsigned int)(scsp_load) + data_offset;
	m68k_com->pcmCtrl[numberPCMs].hiAddrBits = (unsigned short)( (unsigned int)working_address >> 16);
	m68k_com->pcmCtrl[numberPCMs].loAddrBits = (unsigned short)( (unsigned int)working_address & 0xFFFF);
	m68k_com->pcmCtrl[numberPCMs].pitchword = convert_bitrate_to_pitchword(adx.sample_rate);
	m68k_com->pcmCtrl[numberPCMs].playsize = (adx.sample_ct / 32);
	m68k_com->pcmCtrl[numberPCMs].bytes_per_blank = bpb;
	unsigned short big_dct_sz = (bpb >= 256) ? lcm(bpb, bpb + 64)<<1 : 5376; // Dirty fix for ultra low bitrate
	m68k_com->pcmCtrl[numberPCMs].decompression_size = (big_dct_sz > (adx.sample_ct<<1)) ? adx.sample_ct<<1 : big_dct_sz;
	m68k_com->pcmCtrl[numberPCMs].bitDepth = PCM_TYPE_ADX; //Select ADX type
	m68k_com->pcmCtrl[numberPCMs].loopType = PCM_SEMI; //Initialize as semi-protected.
	m68k_com->pcmCtrl[numberPCMs].volume = 0; //Iniitalize as max volume
	pcm_clear_slot_parameters(numberPCMs);
	numberPCMs++;

	// Integer add: a pointer += would scale the sound-RAM offset by 4.
	scsp_load = (unsigned int *)((unsigned int )scsp_load + number_of_bytes_to_load);
	return (numberPCMs-1); //Return the PCM # this sound recieved
}

void		sdrv_vblank_rq(void)
{
	m68k_com->start = 1;
}

////////////////////////////////////////////////////////////////////////////////
// Redbook Support
// These are mostly CDC commands.
// credit to: ndiddy, ReyeMe, CyberWarriorX [iapetus]
////////////////////////////////////////////////////////////////////////////////

void CDDA_SetVolume(int vol)
{
	//Step 1: Remove the volume bits from the value (isolate the pan)
	unsigned char newvol = m68k_com->cdda_left_channel_vol_pan & 0x1F;
	//Step 2: Apply the volume to the correct bits
	newvol |= ((vol & 0x7)<<5);
	//Step 3: Apply value back to left channel
	m68k_com->cdda_left_channel_vol_pan = newvol;
	//Step 4: Repeat for right channel
	newvol = m68k_com->cdda_right_channel_vol_pan & 0x1F;
	//Step 5: Apply the volume to the correct bits
	newvol |= ((vol & 0x7)<<5);
	//Step 6: Apply value back to right channel
	m68k_com->cdda_right_channel_vol_pan = newvol;
}

//	To see what this does and how to use it, refer to the SCSP manual.
//	Warning: Use without reading the manual may break your CD audio.
void CDDA_SetChannelVolPan(unsigned char left_channel, unsigned char right_channel)
{
	m68k_com->cdda_left_channel_vol_pan = left_channel;
	m68k_com->cdda_right_channel_vol_pan = right_channel;
}

void CDDA_Play(int fromTrack, int toTrack, bool loop)
{
    CdcPly ply;
    CDC_PLY_STYPE(&ply) = CDC_PTYPE_TNO; // track number
    CDC_PLY_STNO(&ply) = fromTrack;
    CDC_PLY_SIDX(&ply) = 1;
    CDC_PLY_ETYPE(&ply) = CDC_PTYPE_TNO;
    CDC_PLY_ETNO(&ply) = toTrack;
    CDC_PLY_EIDX(&ply) = 1;

    if (loop)
    {
        CDC_PLY_PMODE(&ply) = CDC_PM_DFL | 0xf; // 0xf = infinite repetitions
    }
    else
    {
        CDC_PLY_PMODE(&ply) = CDC_PM_DFL;
    }

    CDC_CdPlay(&ply);
}

void CDDA_PlaySingle(int track, bool loop)
{
    CDDA_Play(track, track, loop);
}

void CDDA_Stop(void)
{
    CdcPos poswk;
    CDC_POS_PTYPE(&poswk) = CDC_PTYPE_DFL;
    CDC_CdSeek(&poswk);
}

