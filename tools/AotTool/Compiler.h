#pragma once

#include "AotLibrary.h"

//Translates blocks and writes what's needed by the assembler to build the library
void CompileBlocks(const Aot::BlockInfoMap&, const std::string& arch, const fs::path& outputPath);
