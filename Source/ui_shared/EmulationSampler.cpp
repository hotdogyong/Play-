#include "EmulationSampler.h"
#include <algorithm>
#include <chrono>
#include "PS2VM.h"

CEmulationSampler::CEmulationSampler(CPS2VM& virtualMachine)
    : m_virtualMachine(virtualMachine)
{
	m_thread = std::thread([this]() { ThreadProc(); });
}

CEmulationSampler::~CEmulationSampler()
{
	m_running = false;
	m_thread.join();
}

CEmulationSampler::SAMPLES CEmulationSampler::Fetch(size_t hotspotCount)
{
	SAMPLES samples;
	{
		std::lock_guard lock(m_mutex);
		samples.activities = m_activities;
		samples.interpreted = m_interpreted;
		for(const auto& [key, sampleCount] : m_hotspots)
		{
			samples.hotspots.push_back({key.first, key.second, sampleCount});
		}
		m_activities = {};
		m_interpreted = 0;
		m_hotspots.clear();
	}
	hotspotCount = std::min(hotspotCount, samples.hotspots.size());
	std::partial_sort(samples.hotspots.begin(), samples.hotspots.begin() + hotspotCount, samples.hotspots.end(),
	                  [](const HOTSPOT& hotspot1, const HOTSPOT& hotspot2) { return hotspot1.sampleCount > hotspot2.sampleCount; });
	samples.hotspots.resize(hotspotCount);
	return samples;
}

void CEmulationSampler::ThreadProc()
{
	//Contexts are used by the emulation thread while we look at them, but program counters are the only thing we need
	//and it doesn't matter if the values are a bit outdated.
	const auto getAddress = [](const CMIPS& context) { return *const_cast<const volatile uint32*>(&context.m_State.nPC); };

	while(m_running)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(1));

		auto activity = CEmulationStats::GetActivity();
		std::lock_guard lock(m_mutex);
		m_activities[activity]++;
		if(CEmulationStats::IsInterpreting()) m_interpreted++;
		switch(activity)
		{
		case CEmulationStats::ACTIVITY_EE:
		case CEmulationStats::ACTIVITY_EE_OS:
			m_hotspots[std::make_pair(activity, getAddress(m_virtualMachine.m_ee->m_EE))]++;
			break;
		case CEmulationStats::ACTIVITY_VU1:
			m_hotspots[std::make_pair(activity, getAddress(m_virtualMachine.m_ee->m_VU1))]++;
			break;
		case CEmulationStats::ACTIVITY_IOP:
			m_hotspots[std::make_pair(activity, getAddress(m_virtualMachine.m_iop->m_cpu))]++;
			break;
		default:
			break;
		}
	}
}
