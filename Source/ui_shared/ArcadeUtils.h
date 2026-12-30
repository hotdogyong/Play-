#pragma once

#include <string>
#include "filesystem_def.h"

class CPS2VM;

namespace ArcadeUtils
{
	void RegisterArcadeMachines();
	void BootArcadeMachine(CPS2VM*, const fs::path&);

	//Checks if the files needed by an arcade machine seem to be present in the 'arcaderoms' directory
	bool HasArcadeMachineFiles(const fs::path& arcadeDefFilename, const fs::path& arcadeRomsPath);

	bool HasBarcodeReader();
	void SendBarcode(const std::string&);
}
