// CdStreamNgage.cpp - CD image streaming for the N-Gage (GTA_NGAGE), device and
// its PC build.
//
// The device has no threads to spare for streaming (the game, audio and
// window events share one active scheduler), so a request is read
// synchronously inside CdStreamRead with stdio and its result handed out
// through the usual status handshake: CdStreamGetStatus returns the result
// once (STREAM_NONE = data ready, STREAM_ERROR = read failed), CdStreamSync
// returns it as well. Offsets and sizes are in 2 KB sectors; the image index
// is in the top byte of the offset (_GET_INDEX/_GET_OFFSET), as on PC.
#ifdef GTA_NGAGE
#include "common.h"
#include "crossplatform.h"
#include "CdStream.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ngshell.h"

// Reads from the image and the time they took, for the perf lines (NgPerf.cpp)
int32 gNgCdReads, gNgCdSectors, gNgCdMs;

char gCdImageNames[MAX_CDIMAGES+1][64];

static FILE *gImgFiles[MAX_CDIMAGES];
static int32 gNumImages;
static int32 gNumChannels;
static int32 lastPosnRead;

struct CdChannel
{
	int32 nStatus;	// result of the last read, handed out once
	bool bResult;	// a result is waiting to be collected
};
static CdChannel gChannels[MAX_CDCHANNELS];

#ifdef FLUSHABLE_STREAMING
bool flushStream[MAX_CDCHANNELS];
#endif

static FILE *
OpenImage(const char *path)
{
#ifdef __SYMBIAN32__
	FILE *f = fcaseopen(path, "rb");
#else
	FILE *f = fopen(path, "rb");
#endif
#if !defined(__SYMBIAN32__) && !defined(_WIN32)
	if(f == nil) {	// Linux/macOS: case-sensitive file systems, backslashes
		char *real = casepath(path, false);
		if(real) { f = fopen(real, "rb"); free(real); }
	}
#endif
	return f;
}

void
CdStreamInitThread(void)
{
}

void
CdStreamInit(int32 numChannels)
{
	if(numChannels > MAX_CDCHANNELS) numChannels = MAX_CDCHANNELS;
	gNumChannels = numChannels;
	memset(gChannels, 0, sizeof(gChannels));
	gNumImages = 0;
	lastPosnRead = 0;
}

uint32
GetGTA3ImgSize(void)
{
	FILE *f = gImgFiles[0];
	if(f == nil) return 0;
	long pos = ftell(f);
	fseek(f, 0, SEEK_END);
	long size = ftell(f);
	fseek(f, pos, SEEK_SET);
	return size < 0 ? 0 : (uint32)size;
}

void
CdStreamShutdown(void)
{
	CdStreamRemoveImages();
	gNumChannels = 0;
}

int32
CdStreamRead(int32 channel, void *buffer, uint32 offset, uint32 size)
{
	ASSERT(channel < gNumChannels);
	ASSERT(buffer != nil);
	lastPosnRead = size + offset;

	CdChannel *ch = &gChannels[channel];
	uint32 index = _GET_INDEX(offset);
	FILE *f = index < MAX_CDIMAGES ? gImgFiles[index] : nil;
	if(f == nil)
		return STREAM_NONE;

	uint32 start = ngshell_ms();
	bool ok = fseek(f, (long)_GET_OFFSET(offset) * CDSTREAM_SECTOR_SIZE, SEEK_SET) == 0 &&
	          fread(buffer, CDSTREAM_SECTOR_SIZE, size, f) == size;
	gNgCdMs += ngshell_ms() - start;
	gNgCdReads++;
	gNgCdSectors += size;
	ch->nStatus = ok ? STREAM_NONE : STREAM_ERROR;
	ch->bResult = true;
	return STREAM_SUCCESS;
}

int32
CdStreamGetStatus(int32 channel)
{
	ASSERT(channel < gNumChannels);
	CdChannel *ch = &gChannels[channel];
	if(ch->bResult) {
		ch->bResult = false;
		return ch->nStatus;
	}
	return STREAM_NONE;
}

int32
CdStreamGetLastPosn(void)
{
	return lastPosnRead;
}

int32
CdStreamSync(int32 channel)
{
	ASSERT(channel < gNumChannels);
	CdChannel *ch = &gChannels[channel];
#ifdef FLUSHABLE_STREAMING
	flushStream[channel] = false;
#endif
	ch->bResult = false;	// reads are already complete
	return ch->nStatus;
}

bool
CdStreamAddImage(char const *path)
{
	ASSERT(path != nil);
	if(gNumImages >= MAX_CDIMAGES)
		return false;
	FILE *f = OpenImage(path);
	if(f == nil)
		return false;
	gImgFiles[gNumImages] = f;
	strncpy(gCdImageNames[gNumImages], path, sizeof(gCdImageNames[0]) - 1);
	gCdImageNames[gNumImages][sizeof(gCdImageNames[0]) - 1] = '\0';
	gNumImages++;
	return true;
}

char *
CdStreamGetImageName(int32 cd)
{
	ASSERT(cd < MAX_CDIMAGES);
	return gImgFiles[cd] ? gCdImageNames[cd] : nil;
}

void
CdStreamRemoveImages(void)
{
	for(int32 i = 0; i < gNumChannels; i++)
		CdStreamSync(i);
	for(int32 i = 0; i < gNumImages; i++) {
		if(gImgFiles[i]) fclose(gImgFiles[i]);
		gImgFiles[i] = nil;
	}
	gNumImages = 0;
}

int32
CdStreamGetNumImages(void)
{
	return gNumImages;
}

void
CdStreamDiscardAudioRead(int fd)
{
}

#endif // GTA_NGAGE
