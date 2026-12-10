#pragma once

#ifdef GTA_NGAGE
// docs/NGAGE_MEMORY.md: fewer peds and cars at once (pools in config.h).
// NGAGE_MAX_PEDS / NGAGE_MAX_CARS (config.h) are the final caps: the N-Gage
// multipliers are 1 (IniFile.cpp). Was 10*0.6 = 6 peds and 8*0.6 = 4 cars.
#define DEFAULT_MAX_NUMBER_OF_PEDS NGAGE_MAX_PEDS
#define DEFAULT_MAX_NUMBER_OF_CARS NGAGE_MAX_CARS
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
