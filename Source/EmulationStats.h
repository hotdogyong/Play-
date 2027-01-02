#pragma once

#include <atomic>
#include "Types.h"

//Allows finding out what's taking time on the emulation thread. Measuring how long things take isn't possible since
//they happen thousands of times per frame, thus, we only keep track of what's being done and let another thread look at it.
class CEmulationStats
{
public:
	enum ACTIVITY : uint32
	{
		ACTIVITY_OTHER,
		ACTIVITY_WAIT, //Nothing to do until next frame
		ACTIVITY_GS_WAIT,
		ACTIVITY_EE,
		ACTIVITY_EE_OS,
		ACTIVITY_VU0,
		ACTIVITY_VU1,
		ACTIVITY_VU1_PACKET, //GS packets sent by VU1
		ACTIVITY_DMA,        //Includes everything VIF and GIF have to do
		ACTIVITY_IOP,
		ACTIVITY_SPU,
		ACTIVITY_BLOCK_CREATE,
		ACTIVITY_MAX,
	};

	enum COUNTER
	{
		COUNTER_EE_TICKS,
		COUNTER_EE_IDLE_TICKS,
		COUNTER_EE_BLOCKS,
		COUNTER_IOP_BLOCKS,
		COUNTER_VU_BLOCKS,
		COUNTER_VU1_PROGRAMS,
		COUNTER_MAX,
	};

	static ACTIVITY GetActivity()
	{
		return m_activity.load(std::memory_order_relaxed);
	}

	static void SetActivity(ACTIVITY activity)
	{
		m_activity.store(activity, std::memory_order_relaxed);
	}

	//Set while running code that was not translated ahead of time
	static bool IsInterpreting()
	{
		return m_interpreting.load(std::memory_order_relaxed);
	}

	static void SetInterpreting(bool interpreting)
	{
		m_interpreting.store(interpreting, std::memory_order_relaxed);
	}

	static void Add(COUNTER counter, uint32 value)
	{
		m_counters[counter].fetch_add(value, std::memory_order_relaxed);
	}

	//Returns what has been accumulated since the last call
	static uint32 Fetch(COUNTER counter)
	{
		return m_counters[counter].exchange(0, std::memory_order_relaxed);
	}

private:
	static inline std::atomic<ACTIVITY> m_activity = ACTIVITY_OTHER;
	static inline std::atomic<bool> m_interpreting = false;
	static inline std::atomic<uint32> m_counters[COUNTER_MAX];
};

class CEmulationActivityScope
{
public:
	CEmulationActivityScope(CEmulationStats::ACTIVITY activity)
	    : m_previousActivity(CEmulationStats::GetActivity())
	{
		CEmulationStats::SetActivity(activity);
	}

	CEmulationActivityScope(const CEmulationActivityScope&) = delete;
	CEmulationActivityScope& operator=(const CEmulationActivityScope&) = delete;

	~CEmulationActivityScope()
	{
		CEmulationStats::SetActivity(m_previousActivity);
	}

private:
	CEmulationStats::ACTIVITY m_previousActivity;
};
