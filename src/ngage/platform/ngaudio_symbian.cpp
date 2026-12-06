// ngaudio_symbian.cpp - ngaudio.h on CMdaAudioOutputStream (device build).
// Compiled with GCC2 (Symbian classes). PC counterpart: src/host/ngaudio_sdl.cpp.
//
// Low-latency scheme (after Nokia's AudioLatency example, MIT licence): the
// samples still buffered are samplesWritten - rate*Position()/1e6 (Position
// is in microseconds). Only top up to the latency target: at least
// target/8 per write (otherwise check again in target/8 ms), at most
// target/2. A write completes in MaoscBufferCopied, which checks again.
// After an underflow (MaoscPlayComplete with KErrUnderflow) the stream
// restarts and Position() starts from zero again.
#include <e32base.h>
#include <mda/common/audio.h>
#include <mda/client/utility.h>
#include <mda/common/resource.h>
#include <mdaaudiooutputstream.h>
extern "C" {
#include "ngaudio.h"
}

class CNgAudio : public CActive, public MMdaAudioOutputStreamCallback
{
public:
	CNgAudio(int rate, int latencyMs, ngaudio_fill_fn fill, void *user);
	~CNgAudio();
	void ConstructL();
	int Underflows() const { return iUnderflows; }
	void SetVolumePercent(int percent);

private:
	void RunL();
	void DoCancel();
	void MaoscOpenComplete(TInt aError);
	void MaoscBufferCopied(TInt aError, const TDesC8 &aBuffer);
	void MaoscPlayComplete(TInt aError);
	void Pump();
	void SetProperties();

	enum TState { EIdle, EOpening, EPlaying, EWriting, EFailed };
	TState iState;
	CMdaAudioOutputStream *iStream;
	TMdaAudioDataSettings iSettings;
	RTimer iTimer;
	TBool iTimerOpen;
	TInt16 *iBuffer;
	TPtr8 iDes;
	TInt iRate, iLatencyMs, iTarget, iMinWrite, iMaxWrite;
	TInt iWritten, iBase;      // samples written; samples played before the last restart
	TInt iUnderflows;
	TInt iVolumePercent;
	ngaudio_fill_fn iFill;
	void *iUser;
};

CNgAudio::CNgAudio(int rate, int latencyMs, ngaudio_fill_fn fill, void *user)
	: CActive(EPriorityHigh), iState(EIdle), iStream(NULL), iTimerOpen(EFalse), iBuffer(NULL),
	  iDes(NULL, 0), iRate(rate), iLatencyMs(latencyMs), iWritten(0), iBase(0), iUnderflows(0),
	  iVolumePercent(NGAUDIO_DEFAULT_VOLUME), iFill(fill), iUser(user)
{
	iTarget = rate * latencyMs / 1000;
	iMinWrite = iTarget / 8;
	iMaxWrite = iTarget / 2;
}

CNgAudio::~CNgAudio()
{
	Cancel();
	if(iStream && (iState == EPlaying || iState == EWriting)) iStream->Stop();
	delete iStream;
	delete [] iBuffer;
	if(iTimerOpen) iTimer.Close();
}

void CNgAudio::ConstructL()
{
	CActiveScheduler::Add(this);
	User::LeaveIfError(iTimer.CreateLocal());
	iTimerOpen = ETrue;
	iBuffer = new (ELeave) TInt16[iMaxWrite > 0 ? iMaxWrite : 1];
	iStream = CMdaAudioOutputStream::NewL(*this);
	iStream->Open(&iSettings);
	iState = EOpening;
}

void CNgAudio::SetProperties()
{
	iStream->SetAudioPropertiesL(iRate == 16000 ? TMdaAudioDataSettings::ESampleRate16000Hz
	                                            : TMdaAudioDataSettings::ESampleRate8000Hz,
	                             TMdaAudioDataSettings::EChannelsMono);
	// set directly: during open completion the state is not "playing" yet
	iStream->SetVolume(iStream->MaxVolume() * iVolumePercent / 100);
}

void CNgAudio::Pump()
{
	if(iState != EPlaying) return;              // opening, failed, or a write in flight
	TInt64 us = iStream->Position().Int64();
	TInt played = iBase + (TInt)((us * TInt64(iRate) / TInt64(1000000)).GetTInt());
	TInt buffered = iWritten - played;
	if(buffered < 0) buffered = 0;
	TInt want = iTarget - buffered;
	if(want < iMinWrite) {
		if(!IsActive()) {
			iTimer.After(iStatus, iLatencyMs * 1000 / 8);
			SetActive();
		}
		return;
	}
	if(want > iMaxWrite) want = iMaxWrite;
	iFill(iBuffer, want, iUser);
	iDes.Set((TUint8 *)iBuffer, 2 * want, 2 * want);
	TRAPD(err, iStream->WriteL(iDes));
	if(err != KErrNone) { iState = EFailed; return; }
	iState = EWriting;
	iWritten += want;
}

void CNgAudio::RunL()
{
	if(iStatus.Int() == KErrNone) Pump();
}

void CNgAudio::DoCancel()
{
	iTimer.Cancel();
}

void CNgAudio::MaoscOpenComplete(TInt aError)
{
	if(aError != KErrNone) { iState = EFailed; return; }
	TRAPD(err, SetProperties());
	if(err != KErrNone) { iState = EFailed; return; }
	iState = EPlaying;
	Pump();
}

void CNgAudio::MaoscBufferCopied(TInt aError, const TDesC8 &)
{
	if(aError == KErrAbort) return;              // stream stopped
	if(aError == KErrUnderflow) iUnderflows++;
	else if(aError != KErrNone) { iState = EFailed; return; }
	if(iState == EWriting) iState = EPlaying;
	Pump();
}

void CNgAudio::MaoscPlayComplete(TInt aError)
{
	if(aError != KErrUnderflow) { iState = EFailed; return; }
	// ran dry: restart; Position() counts from zero again
	iUnderflows++;
	iBase = iWritten;
	iStream->Stop();
	Cancel();
	TRAPD(err, SetProperties());
	if(err != KErrNone) { iState = EFailed; return; }
	iState = EPlaying;
	Pump();
}

void CNgAudio::SetVolumePercent(int percent)
{
	iVolumePercent = percent < 0 ? 0 : percent > 100 ? 100 : percent;
	if(iStream && (iState == EPlaying || iState == EWriting))
		iStream->SetVolume(iStream->MaxVolume() * iVolumePercent / 100);
}

static CNgAudio *g_audio;
static int g_volumePercent = NGAUDIO_DEFAULT_VOLUME;

extern "C" int ngaudio_open(int rate, int latency_ms, ngaudio_fill_fn fill, void *user)
{
	if(g_audio || !fill || (rate != 8000 && rate != 16000)) return -1;
	CNgAudio *a = new CNgAudio(rate, latency_ms, fill, user);
	if(!a) return -1;
	a->SetVolumePercent(g_volumePercent);
	TRAPD(err, a->ConstructL());
	if(err != KErrNone) { delete a; return err; }
	g_audio = a;
	return 0;
}

extern "C" void ngaudio_close(void)
{
	delete g_audio;
	g_audio = NULL;
}

extern "C" void ngaudio_set_volume(int percent)
{
	g_volumePercent = percent;
	if(g_audio) g_audio->SetVolumePercent(percent);
}

extern "C" void ngaudio_lock(void) {}
extern "C" void ngaudio_unlock(void) {}
extern "C" int ngaudio_underflows(void) { return g_audio ? g_audio->Underflows() : 0; }
