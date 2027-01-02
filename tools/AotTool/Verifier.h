#pragma once

#include "AotLibrary.h"

//Executes blocks using both the library and the interpreter and compares results. Returns false if there are differences.
bool VerifyBlocks(const Aot::BlockInfoMap&, uint32 maxBlockCount);
