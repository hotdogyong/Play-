#pragma once

#include <chrono>
#include <cstdio>
#include <string>
#include "filesystem_def.h"
#include "../ui_shared/EmulationSampler.h"

class CPS2VM;

//Writes what the emulator has been spending its time on to a file that can be looked at afterwards
class CPerfLog
{
public:
	CPerfLog(CPS2VM&, const fs::path&);
	~CPerfLog();

	CPerfLog(const CPerfLog&) = delete;
	CPerfLog& operator=(const CPerfLog&) = delete;

	//Adds a line with everything that happened since the last call
	void Update();

private:
	typedef std::chrono::steady_clock Clock;

	CEmulationSampler m_sampler;
	FILE* m_file = nullptr;
	std::string m_renderer;
	Clock::time_point m_lastUpdateTime;
};
