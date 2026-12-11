// gta3_launcher.cpp - GTA3.app, the menu entry of the game on the N-Gage.
//
// The game itself is gta3.exe: a plain Symbian executable with its own
// window-server session and active scheduler (src/ngage/platform/
// ngshell_symbian.cpp), because CONE's event reading collides with the
// game's. Series 60 only lists applications (.app + .aif) in the menu, so
// this small Avkon application stands in for it: it starts gta3.exe from its
// own folder and exits.
//
// Compared with the toolchain's example launchers (projects/celeste,
// projects/template):
//   * gta3.exe is looked for next to GTA3.app, wherever the SIS put it
//     (C: or E:), not at a fixed E:\ path;
//   * the work is done once the application framework is fully constructed
//     (a CIdle callback after ConstructL), not in the AppUi's C++
//     constructor before BaseConstructL;
//   * the launcher does not block its thread on the game's process: a UI
//     thread that waits in User::WaitForRequest cannot answer the window
//     server or the view server, so the phone cannot close or switch it.
//     It exits as soon as the game runs;
//   * a second start while the game is running brings the running game to
//     the front (its window group is called "GTA3") instead of starting a
//     second copy, which would not fit in memory;
//   * a failure is shown in a note (which file, which error) instead of
//     exiting silently.
//
// Built with the Symbian GCC2 backend: every class here derives from SDK
// framework classes (ngage_gcc2_sources in launcher/CMakeLists.txt).
#include <e32base.h>
#include <e32std.h>
#include <f32file.h>
#include <w32std.h>
#include <coemain.h>
#include <eikon.hrh>
#include <avkon.hrh>
#include <eikenv.h>
#include <aknapp.h>
#include <akndoc.h>
#include <aknappui.h>

#ifndef GTA3_LAUNCHER_UID3
#error GTA3_LAUNCHER_UID3 must be defined (launcher/CMakeLists.txt)
#endif

static const TUid KUidGta3Launcher = { GTA3_LAUNCHER_UID3 };

_LIT(KGameExe, "gta3.exe");          // next to GTA3.app
_LIT(KGameWindowGroup, "GTA3");      // ngshell_symbian.cpp names the game's window group
_LIT(KNoteTitle, "GTA III");

// ---------------------------------------------------------------- AppUi

class CGta3AppUi : public CAknAppUi
{
public:
	void ConstructL();
	~CGta3AppUi();
	void HandleCommandL(TInt aCommand);

private:
	static TInt LaunchCallBack(TAny *aSelf);
	void LaunchL();
	TBool BringRunningGameToFront();
	void ShowStartError(const TDesC &aExe, TInt aError);

	CIdle *iLaunch;
};

void CGta3AppUi::ConstructL()
{
	BaseConstructL();
	// after the framework has finished starting the application: the active
	// scheduler is running then, so Exit() and the error note work normally
	iLaunch = CIdle::NewL(CActive::EPriorityStandard);
	iLaunch->Start(TCallBack(LaunchCallBack, this));
}

CGta3AppUi::~CGta3AppUi()
{
	delete iLaunch;
}

void CGta3AppUi::HandleCommandL(TInt aCommand)
{
	switch(aCommand) {
	case EEikCmdExit:
	case EAknSoftkeyExit:
	case EAknSoftkeyBack:
		Exit();
		break;
	default:
		break;
	}
}

TInt CGta3AppUi::LaunchCallBack(TAny *aSelf)
{
	CGta3AppUi *self = (CGta3AppUi *)aSelf;
	TRAPD(err, self->LaunchL());
	if(err != KErrNone)
		self->ShowStartError(KGameExe, err);
	self->Exit();   // leaves to the active scheduler, which closes the application
	return 0;       // not reached; a CIdle callback returning 0 is not called again
}

void CGta3AppUi::LaunchL()
{
	if(BringRunningGameToFront())
		return;

	// gta3.exe in the folder this application was installed to
	TParse parse;
	TFileName app = Application()->AppFullName();
	User::LeaveIfError(parse.Set(KGameExe, &app, NULL));
	TFileName exe = parse.FullName();

	RProcess game;
	TInt err = game.Create(exe, KNullDesC);
	if(err != KErrNone) {
		ShowStartError(exe, err);
		return;
	}
	game.Resume();   // the game's window group takes the front when it opens
	game.Close();    // the handle only: the game keeps running
}

TBool CGta3AppUi::BringRunningGameToFront()
{
	RWsSession &ws = iCoeEnv->WsSession();
	TInt id = ws.FindWindowGroupIdentifier(0, KGameWindowGroup);
	if(id <= 0)
		return EFalse;
	ws.SetWindowGroupOrdinalPosition(id, 0);
	return ETrue;
}

void CGta3AppUi::ShowStartError(const TDesC &aExe, TInt aError)
{
	TBuf<256> text;
	if(aError == KErrNotFound || aError == KErrPathNotFound)
		text.Format(_L("%S not found. Reinstall the game."), &aExe);
	else if(aError == KErrNoMemory)
		text.Copy(_L("Not enough memory to start the game. Close other applications and try again."));
	else
		text.Format(_L("Cannot start %S (error %d)."), &aExe, aError);
	TRAPD(ignore, iEikonEnv->InfoWinL(KNoteTitle, text));
	(void)ignore;
}

// ---------------------------------------------------------------- document, application

class CGta3Document : public CAknDocument
{
public:
	CGta3Document(CEikApplication &aApp) : CAknDocument(aApp) {}
	CEikAppUi *CreateAppUiL() { return new (ELeave) CGta3AppUi; }
};

class CGta3Application : public CAknApplication
{
public:
	TUid AppDllUid() const { return KUidGta3Launcher; }
protected:
	CApaDocument *CreateDocumentL() { return new (ELeave) CGta3Document(*this); }
};

// ---------------------------------------------------------------- DLL entry points

EXPORT_C CApaApplication *NewApplication()
{
	return new CGta3Application;
}

GLDEF_C TInt E32Dll(TDllReason)
{
	return KErrNone;
}
