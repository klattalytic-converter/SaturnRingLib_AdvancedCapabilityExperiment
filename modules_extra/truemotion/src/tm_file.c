/*******************************************************************************\
*                                                                              *
* dukfile.c -   file management code for SegaSaturn TrueMotion/S player        *
*               Copyright (c) 1994,95, The Duck Corp. All rights reserved.     * 
*                                                                              *
*                 written by:       Eric Ameres                                *
*                 Version:      .985                                           *
*                 Created:       03/07/95                                      *
*                                                                              *
********************************************************************************/
/*
 * SRL port: no GFS_Init (SRL::Cd owns GFS), directories change through SRL::Cd::ChangeDir,
 * '/' is accepted as well as '\', and a leading separator starts at the root directory.
 */
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <sega_gfs.h>
#include <truemotion/tm_player.h>

#define dkSectSize 2048
#define BF_BYTES dkSectSize

#define TM_PATH_SEPARATORS "\\/"

#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#endif

static uint32_t duckBuf[2048/4];
static uint8_t *duckBPtr = (uint8_t *)duckBuf;
static int numInBlock,nextToGet;
static int32_t tfid,fn,fsize,atr;

/* used when the parser wants to read index before beginning streaming */
void gooseCD(GfsHn gfs,int size)
{
	GFS_CdMovePickup(gfs);
	GFS_NwCdRead(gfs,size >>11);
    GFS_NwExecOne(gfs); /* really kickoff the cd read */
}       

/* once playback is really underway, start the CD streaming */	
static void duckCdRead(GfsHn gfs)
{   
	/* 4 sectors per transfer while streaming; duck_open sets 1 before playback */
	GFS_SetTransPara(gfs,4);
	GFS_SetTmode(gfs,GFS_TMODE_SCU);
	GFS_CdMovePickup(gfs);
	if (GFS_NwCdRead(gfs,440000)) return;
    GFS_NwExecOne(gfs); /* really kickoff the cd read */                        
}   

static int tm_name_has(int32_t fid, const char *ext)
{
	const char *name = (const char *)GFS_IdToName(fid);

	return (name != NULL && strstr(name, ext) != NULL);
}

/* up to 32 tries for a name containing ext; PLAYALL.DUK and PLAYALL.AVI share this scan */
static int32_t tm_find_next(int32_t fid, const char *ext)
{
	int tries;

	for (tries = 0; tries < 32; tries++){
		if (tm_name_has(fid, ext)) return fid;
		if (fid++ > 32) fid = 0;
	}
	return -1;
}

/* open the named file */
GfsHn duck_open(const char *fname)
{
	static int32_t fid = 0;
	GfsHn gfs;
	const char *nextSect = fname;
	char dirname[16];
	size_t len;

	/* cache-through alias: GFS in SCU mode fills duckBuf behind the cache */
	duckBPtr = (uint8_t *)((uint32_t)duckBuf | 0x20000000);
	nextToGet = numInBlock = 0;

/****** descend into the proper directory *****/
    if (*nextSect == '\\' || *nextSect == '/'){
	nextSect++;
	if (tm_srl_change_dir(NULL) < 0) return (GfsHn)-1;
    }
    while(strcspn(nextSect,TM_PATH_SEPARATORS) != strlen(nextSect)){ 
		len = strcspn(nextSect,TM_PATH_SEPARATORS);
		if (len >= sizeof(dirname)) return (GfsHn)-1;
		strncpy(dirname,nextSect,len);
		dirname[len] = 0;            
		nextSect += len + 1;
		if (tm_srl_change_dir(dirname) < 0) return (GfsHn)-1;
    }
/******* allows playing of all DUK or AVI files in the current directory *******/    
    if (!strcmp(nextSect,"PLAYALL.DUK") || !strcmp(nextSect,"PLAYALL.AVI")){
		fid = tm_find_next(fid, strchr(nextSect, '.'));
		if (fid < 0){
			fid = 0;
			return (GfsHn)-1;
		}
	}else 
/****** if not the special case, then check for a normal file *****/	
	if ((fid = GFS_NameToId((int8_t *)nextSect)) < 0){
		fid = 0;
		return (GfsHn)-1;                       
	}     

	if ((gfs = GFS_Open(fid)) == NULL){
		fid = 0;                
		return (GfsHn)-1;
	}
    fid++;
    GFS_GetFileInfo(gfs,&tfid,&fn,&fsize,&atr);
    
	GFS_CdMovePickup(gfs);
	GFS_SetTransPara(gfs,1);
    GFS_SetTmode(gfs,GFS_TMODE_SCU);
    GFS_NwExecOne(gfs); /* really kickoff the cd read */
	return gfs;
}

/* close a file */
void duck_close(GfsHn gfs)
{   
	GFS_NwStop(gfs);        /* stop access to file */                             
    GFS_Close(gfs);
}

/* read a number of bytes from a file */
long duck_read(GfsHn ghndl,uint8_t *buf, uint32_t nbytes)
{   
	int32_t backUp;
	int totalRead = 0;
	int numRead=0,desired=0;        
	    
    if (!nbytes) return 0;
    
    /****************************************************************************
	first, check to see if any bytes already waiting in short read buffer
    ****************************************************************************/
    
	if (nextToGet != numInBlock){
		int amountToGet = nbytes;
		
		if (amountToGet >= (numInBlock - nextToGet))
			amountToGet = (numInBlock - nextToGet);
	
		if (buf != NULL){       
			memcpy(buf,&duckBPtr[nextToGet],amountToGet);
			buf += amountToGet;
		}                                  
		totalRead = amountToGet;
		nextToGet += amountToGet;
		nbytes -= amountToGet;
	}               
    
    /*****************************************************************************
	next, read any full sectors requested directly into the specified buffer
    *****************************************************************************/
	
	if (nbytes >= dkSectSize){
		int bytesNeeded;
		
		desired = bytesNeeded = (nbytes>>11)<<11;
		
					     
		if (buf == NULL){
			GFS_Seek(ghndl, bytesNeeded >> 11, GFS_SEEK_CUR);
			numRead = bytesNeeded;
		}else{
										     
			backUp = GFS_Tell(ghndl);               
									
			numRead = GFS_Fread(ghndl, bytesNeeded >> 11, buf, bytesNeeded);
			
			if (numRead < 0) return numRead;
			while (numRead != bytesNeeded){
				if (GFS_IsEof(ghndl)) break;
				
				GFS_Seek(ghndl, backUp, GFS_SEEK_SET);                  
				numRead = GFS_Fread(ghndl, bytesNeeded >> 11, buf, bytesNeeded);
				if (numRead < 0) return numRead;
			} 
			buf += numRead;
		}
		totalRead += numRead;
		nbytes -= numRead;
	}
	
    /*************************************************************
	if we need any more bytes, we have to read a sector into 
	the short buffer and hand back the requested number
    *************************************************************/
	
	if (nbytes > 0){                                                                  
		backUp = GFS_Tell(ghndl);                               
		numInBlock = GFS_Fread(ghndl, 1, duckBPtr, dkSectSize);
	
		if (numInBlock < 0) return numInBlock;
		while (numInBlock != dkSectSize){
			if (GFS_IsEof(ghndl)) break;
			
			GFS_Seek(ghndl, backUp, GFS_SEEK_SET);                  
			numInBlock = GFS_Fread(ghndl, 1, duckBPtr, dkSectSize);
			if (numInBlock < 0) return numInBlock;
		}
		if ((uint32_t)numInBlock < nbytes) nbytes = numInBlock;
		
		if (buf != NULL)
			memcpy(buf,duckBPtr,nbytes);
			
		nextToGet = nbytes;
		totalRead += nbytes;
	}
	return totalRead;
}

/* seek to a certain location within the file */
/* only supports seek from beginning of file or current location */

long duck_seek(GfsHn gHndl,long offs, int origin)
{       
	if (origin == SEEK_SET){
		GFS_NwStop(gHndl);        /* stop access to file */                             
    	while(!GFS_NwIsComplete(gHndl));
		
    	GFS_Seek(gHndl, offs>>11, GFS_SEEK_SET);
	    while(!GFS_NwIsComplete(gHndl));
		
		duckCdRead(gHndl);
					   
		nextToGet = numInBlock = 0;
		
		if (offs % dkSectSize)
			duck_read(gHndl,NULL, offs % dkSectSize);
			
		return offs;
	}else if (origin == SEEK_CUR){                               
	    duck_read(gHndl, NULL, offs);                
		return ((GFS_Seek(gHndl, 0, GFS_SEEK_CUR) - 1) << 11) + nextToGet;
	}
	return -1;
}
