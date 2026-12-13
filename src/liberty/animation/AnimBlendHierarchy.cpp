#include "common.h"

#include "AnimBlendSequence.h"
#include "AnimBlendHierarchy.h"

CAnimBlendHierarchy::CAnimBlendHierarchy(void)
{
	sequences = nil;
	numSequences = 0;
	totalLength = 0.0f;
}

void
CAnimBlendHierarchy::Shutdown(void)
{
	RemoveAnimSequences();
}

void
CAnimBlendHierarchy::SetName(char *name)
{
	strncpy(this->name, name, 24);
}

void
CAnimBlendHierarchy::CalcTotalTime(void)
{
	int i, j;
	totalLength = 0.0f;

	for(i = 0; i < numSequences; i++){
#ifdef FIX_BUGS
		if(sequences[i].numFrames == 0)
			continue;
#endif
		Real seqTime = (Real)(sequences[i].GetEndTime());
		totalLength = Max(totalLength, seqTime);
	}
}

void
CAnimBlendHierarchy::RemoveAnimSequences(void)
{
#ifdef GTA_NGAGE
	// one key frame block and one name block per animation (CAnimManager::LoadAnimFile):
	// the first sequence with key frames starts the one, the first sequence's name the other
	for(int i = 0; i < numSequences; i++)
		if(sequences[i].keyFrames){
			RwFree(sequences[i].keyFrames);
			break;
		}
	NgFreeSequenceNames();
#endif
	delete[] sequences;
	sequences = nil;	// FIX: the destructor deleted a removed cutscene animation again at exit
	numSequences = 0;
}

#ifdef GTA_NGAGE
void
CAnimBlendHierarchy::NgFreeSequenceNames(void)
{
	if(numSequences > 0 && sequences[0].name)
		RwFree(sequences[0].name);
	for(int i = 0; i < numSequences; i++)
		sequences[i].name = nil;
}
#endif

#ifdef USE_CUSTOM_ALLOCATOR
void
CAnimBlendHierarchy::MoveMemory(bool onlyone)
{
	int i;
	for(i = 0; i < numSequences; i++)
		if(sequences[i].MoveMemory() && onlyone)
			return;
}
#endif
