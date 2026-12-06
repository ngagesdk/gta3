#pragma once

#ifdef GTA_NGAGE
// docs/NGAGE_MEMORY.md: fewer peds and cars at once (pools in config.h)
#define DEFAULT_MAX_NUMBER_OF_PEDS 10.0f
#define DEFAULT_MAX_NUMBER_OF_CARS 8.0f
#else
#define DEFAULT_MAX_NUMBER_OF_PEDS 25.0f
#define DEFAULT_MAX_NUMBER_OF_CARS 12.0f
#endif

class CIniFile
{
public:
	static void LoadIniFile();

	static Real PedNumberMultiplier;
	static Real CarNumberMultiplier;
};
