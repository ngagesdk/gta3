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
//
// A request larger than NG_CD_PIECE sectors is read in pieces: the first in
// CdStreamRead, one more each time CdStreamGetStatus is asked (STREAM_READING
// until the last), so one big model no longer holds a frame for 150 ms (a
// 110 K read took 141-157 ms). Streaming asks a channel's status once per
// frame it serves it. CdStreamSync reads what is left at once.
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
// the slowest read in the window and its size (NgPerf: frame stutters)
int32 gNgCdWorstMs, gNgCdWorstSectors;

char gCdImageNames[MAX_CDIMAGES+1][64];

#ifdef __SYMBIAN32__
// The image is read with RFile (ngshell_file_*): one file server request per
// read, straight into the streaming buffer. ESTLIB's fseek + fread managed
// about 300 K/s on the device.
typedef void ImgFile;
extern "C" char *getcwd(char *buf, size_t size);	// ESTLIB (sys/unistd.h)
#else
typedef FILE ImgFile;
#endif
static ImgFile *gImgFiles[MAX_CDIMAGES];
static int32 gNumImages;
static int32 gNumChannels;
static int32 lastPosnRead;

struct CdChannel
{
	int32 nStatus;	// result of the last read, handed out once
	bool bResult;	// a result is waiting to be collected
	// the rest of a request read in pieces (size 0: none)
	uint8 *pending;
	uint32 pendingOffset, pendingSize;
};
enum { NG_CD_PIECE = 16 };	// sectors (32 K, ~45 ms on the device) per piece
static CdChannel gChannels[MAX_CDCHANNELS];

#ifdef FLUSHABLE_STREAMING
bool flushStream[MAX_CDCHANNELS];
#endif

static ImgFile *
OpenImage(const char *path)
{
#ifdef __SYMBIAN32__
	// RFile wants a full path: the game's folder is ESTLIB's working directory
	char full[256];
	full[0] = '\0';
	if(path[0] == '\0' || path[1] != ':') {
		if(getcwd(full, sizeof(full) - 64) == nil) full[0] = '\0';
		size_t n = strlen(full);
		if(n > 0 && full[n-1] != '\\' && full[n-1] != '/') { full[n++] = '\\'; full[n] = '\0'; }
	}
	strncat(full, path, sizeof(full) - strlen(full) - 1);
	for(char *c = full; *c; c++)
		if(*c == '/') *c = '\\';
	return ngshell_file_open(full);
#else
	FILE *f = fopen(path, "rb");
#ifndef _WIN32
	if(f == nil) {	// Linux/macOS: case-sensitive file systems, backslashes
		char *real = casepath(path, false);
		if(real) { f = fopen(real, "rb"); free(real); }
	}
#endif
	return f;
#endif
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
	ImgFile *f = gImgFiles[0];
	if(f == nil) return 0;
#ifdef __SYMBIAN32__
	long size = ngshell_file_size(f);
	return size < 0 ? 0 : (uint32)size;
#else
	long pos = ftell(f);
	fseek(f, 0, SEEK_END);
	long size = ftell(f);
	fseek(f, pos, SEEK_SET);
	return size < 0 ? 0 : (uint32)size;
#endif
}

void
CdStreamShutdown(void)
{
	CdStreamRemoveImages();
	gNumChannels = 0;
}

// One piece of a request: size sectors at offset (image index in the top byte).
static bool
ReadSectors(void *buffer, uint32 offset, uint32 size)
{
	uint32 index = _GET_INDEX(offset);
	ImgFile *f = index < MAX_CDIMAGES ? gImgFiles[index] : nil;
	if(f == nil)
		return false;
	uint32 start = ngshell_ms();
#ifdef __SYMBIAN32__
	int bytes = (int)(size * CDSTREAM_SECTOR_SIZE);
	bool ok = ngshell_file_read_at(f, (unsigned long)_GET_OFFSET(offset) * CDSTREAM_SECTOR_SIZE, buffer, bytes) == bytes;
#else
	bool ok = fseek(f, (long)_GET_OFFSET(offset) * CDSTREAM_SECTOR_SIZE, SEEK_SET) == 0 &&
	          fread(buffer, CDSTREAM_SECTOR_SIZE, size, f) == size;
#endif
	int32 took = (int32)(ngshell_ms() - start);
	gNgCdMs += took;
	if(took > gNgCdWorstMs) { gNgCdWorstMs = took; gNgCdWorstSectors = (int32)size; }
	gNgCdReads++;
	gNgCdSectors += size;
	return ok;
}

// The next piece of a request read in pieces; the result once it is all in.
static void
ReadPiece(CdChannel *ch)
{
	uint32 n = ch->pendingSize < NG_CD_PIECE ? ch->pendingSize : NG_CD_PIECE;
	bool ok = ReadSectors(ch->pending, ch->pendingOffset, n);
	ch->pending += n * CDSTREAM_SECTOR_SIZE;
	ch->pendingOffset += n;
	ch->pendingSize -= n;
	if(!ok){
		ch->pendingSize = 0;	// the rest is not read: the request failed
		ch->nStatus = STREAM_ERROR;
	}
	if(ch->pendingSize == 0)
		ch->bResult = true;
}

int32
CdStreamRead(int32 channel, void *buffer, uint32 offset, uint32 size)
{
	ASSERT(channel < gNumChannels);
	ASSERT(buffer != nil);
	lastPosnRead = size + offset;

	CdChannel *ch = &gChannels[channel];
	uint32 index = _GET_INDEX(offset);
	if(index >= MAX_CDIMAGES || gImgFiles[index] == nil)
		return STREAM_NONE;

	// a new request replaces what is left of an earlier one
	ch->pending = (uint8*)buffer;
	ch->pendingOffset = offset;
	ch->pendingSize = size;
	ch->nStatus = STREAM_NONE;
	ch->bResult = false;
	ReadPiece(ch);
	return STREAM_SUCCESS;
}

int32
CdStreamGetStatus(int32 channel)
{
	ASSERT(channel < gNumChannels);
	CdChannel *ch = &gChannels[channel];
	if(ch->pendingSize != 0){
		ReadPiece(ch);
		if(ch->pendingSize != 0)
			return STREAM_READING;
	}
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
	while(ch->pendingSize != 0)
		ReadPiece(ch);
	ch->bResult = false;
	return ch->nStatus;
}

bool
CdStreamAddImage(char const *path)
{
	ASSERT(path != nil);
	if(gNumImages >= MAX_CDIMAGES)
		return false;
	ImgFile *f = OpenImage(path);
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
#ifdef __SYMBIAN32__
		if(gImgFiles[i]) ngshell_file_close(gImgFiles[i]);
#else
		if(gImgFiles[i]) fclose(gImgFiles[i]);
#endif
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
