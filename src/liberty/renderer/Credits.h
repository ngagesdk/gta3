#pragma once

#ifdef GTA_NGAGE
// scroll position in pixels: ms/24 passes Q16's 32767 after 13 minutes, and the
// credits run longer than that, so the offsets stay integers
typedef int32 CreditScroll;
#else
typedef float CreditScroll;
#endif

class CCredits
{
	static bool bCreditsGoing;
	static uint32 CreditsStartTime;
public:
	static void Init(void);
	static void Start(void);
	static void Stop(void);
	static bool AreCreditsDone(void);
	static void Render(void);
	static void PrintCreditSpace(Real space, uint32 &line);
	static void PrintCreditText(Real scaleX, Real scaleY, wchar *text, uint32 &lineoffset, CreditScroll scrolloffset);
};
