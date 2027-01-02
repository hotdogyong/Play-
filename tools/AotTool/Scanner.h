#pragma once

#include "filesystem_def.h"
#include <vector>

//Finds blocks inside of a PS2 executable without running it and adds them to a blocks file
void ScanExecutable(const fs::path& elfPath, const std::vector<fs::path>& arcadeDefPaths, const fs::path& outputPath);

//Same thing for IOP modules. Images are modules as they are in memory once the game has loaded them, their file name
//is the address where they are (in hexadecimal).
void ScanIopImages(const std::vector<fs::path>& imagePaths, const fs::path& outputPath);
