#pragma once

#include <array>
#include <map>
#include <mutex>
#include <thread>
#include <vector>
#include "EmulationStats.h"

class CPS2VM;

//Regularly checks what the emulation thread is doing to find out where time is spent.
class CEmulationSampler
{
public:
	struct HOTSPOT
	{
		CEmulationStats::ACTIVITY activity;
		uint32 address;
		uint32 sampleCount;
	};

	struct SAMPLES
	{
		std::array<uint32, CEmulationStats::ACTIVITY_MAX> activities = {};
		std::vector<HOTSPOT> hotspots;
	};

	CEmulationSampler(CPS2VM&);

	//Returns what has been accumulated since the last call
	SAMPLES Fetch(size_t hotspotCount);

private:
	typedef std::pair<CEmulationStats::ACTIVITY, uint32> HotspotKey;

	void ThreadProc();

	CPS2VM& m_virtualMachine;

	std::mutex m_mutex;
	std::array<uint32, CEmulationStats::ACTIVITY_MAX> m_activities = {};
	std::map<HotspotKey, uint32> m_hotspots;

	std::thread m_thread;
};
