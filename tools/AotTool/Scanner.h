#pragma once

#include "filesystem_def.h"
#include <vector>

//Finds blocks inside of a PS2 executable without running it and adds them to a blocks file
void ScanExecutable(const fs::path& elfPath, const std::vector<fs::path>& arcadeDefPaths, const fs::path& outputPath);
