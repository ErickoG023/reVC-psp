#ifndef __GTA_INIFILE_H__
#define __GTA_INIFILE_H__

#if defined(PSP) && !defined(PSP_LITE)
#define DEFAULT_MAX_NUMBER_OF_PEDS 24.0f
#define DEFAULT_MAX_NUMBER_OF_PEDS_INTERIOR 40.0f
#define DEFAULT_MAX_NUMBER_OF_CARS 18.0f
#else
#define DEFAULT_MAX_NUMBER_OF_PEDS 25.0f
#define DEFAULT_MAX_NUMBER_OF_PEDS_INTERIOR 40.0f
#define DEFAULT_MAX_NUMBER_OF_CARS 12.0f
#endif

class CIniFile
{
public:
	static void LoadIniFile();

	static float PedNumberMultiplier;
	static float CarNumberMultiplier;
};

#endif // __GTA_INIFILE_H__
