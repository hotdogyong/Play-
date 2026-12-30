#pragma once

#include <string>
#include "filesystem_def.h"

class CPS2VM;

namespace ArcadeUtils
{
	void RegisterArcadeMachines();
	void BootArcadeMachine(CPS2VM*, const fs::path&);

	//Loads an arcade machine without starting it. The virtual machine must already be paused.
	//This doesn't wait on the virtual machine's thread, so, it can be used from there.
	void LoadArcadeMachine(CPS2VM*, const fs::path&);

	//Checks if the files needed by an arcade machine seem to be present in the 'arcaderoms' directory
	bool HasArcadeMachineFiles(const fs::path& arcadeDefFilename, const fs::path& arcadeRomsPath);

	bool HasBarcodeReader();
	void SendBarcode(const std::string&);
	void InsertCoin();
}
