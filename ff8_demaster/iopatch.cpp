#include "coreHeader.h"

#include <string>

#include "config.h"
#include "engine_file_open.h"

// ============================================================
// DIRECT_IO: THE MODS' FILES IN PLACE OF THE ARCHIVES' (engine_file_open.h, game_files.h)
// Asked for every file the engine opens; a name no mod has is left to the engine, which reads its archive. LastFilePath
// keeps the name either way: the texture code tells by it which file the engine opened last.
// ============================================================
static const wchar_t* __cdecl FindModFile(const char* const name, uint64_t& size)
{
	static std::wstring path; // kept while the engine opens it
	LastFilePath = name;
	if (!demaster::gameFiles.FindMod(name, path, size))
	{
		OutputDebug("%s: %s, %s\n", "directIO_fopenReroute", name, "not a mod's");
		return nullptr;
	}
	OutputDebug("%s: %s\n", "directIO_fopenReroute", name);
	return path.c_str();
}

void ApplyDirectIO()
{
	OutputDebug("Applying DIRECT_IO\n");
	const demaster::engine_file_open::Sites sites{
		GetAddressBase(IOFUNC1), GetAddressBase(IOFUNC6), GetAddressBase(IOFUNC2), GetAddressBase(IOFUNC3)};
	if (!demaster::engine_file_open::Install(sites, &FindModFile))
	{
		OutputDebug("DIRECT_IO: the engine's file routine is not the one this build knows. Not applying patch\n");
		DIRECT_IO = FALSE;
	}
}
