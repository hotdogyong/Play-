#pragma once

#include <atomic>
#include <chrono>
#include "Types.h"

//Keeps track of the time spent in things that are known to slow down emulation.
//This is meant to be used for events that don't happen very often (ie.: not for every GS packet).
class CPerfCounters
{
public:
	enum COUNTER
	{
		COUNTER_EMULATION,       //Whole frames on the emulation thread, without the time spent limiting frame rate
		COUNTER_GS,              //Work done by the GS thread
		COUNTER_GS_WAIT,         //Emulation thread waiting for the GS thread
		COUNTER_BLOCK_COMPILE,   //Blocks that had to be recompiled
		COUNTER_SHADER_COMPILE,  //Shaders that had to be built
		COUNTER_PIPELINE,        //Combinations of shaders and states used for the first time
		COUNTER_TEXTURE_UPLOAD,  //Textures updated from GS memory
		COUNTER_DISC_READ,       //Emulation thread waiting for data coming from a disc image
		COUNTER_DROPPED_PRESENT, //Frames that were not presented because the previous ones are still pending
		COUNTER_PRESENT,         //GS thread handing over a frame to be displayed, can include waiting for the GPU
		COUNTER_DRAW,            //Draw calls
		COUNTER_FRAMEBUFFER_SWITCH,
		COUNTER_FEEDBACK_DRAW, //Draw calls that sample from the framebuffer they're drawing into
		COUNTER_FEEDBACK_COPY, //Copies made for these draw calls
		COUNTER_MAX,
	};

	typedef std::chrono::high_resolution_clock Clock;

	struct VALUE
	{
		uint32 count = 0;
		uint32 totalTime = 0; //In microseconds
		uint32 maxTime = 0;   //In microseconds
	};

	static void Add(COUNTER counter, Clock::duration duration = Clock::duration(0))
	{
		auto time = static_cast<uint32>(std::chrono::duration_cast<std::chrono::microseconds>(duration).count());
		auto& storage = m_storage[counter];
		storage.count++;
		storage.totalTime += time;
		if(storage.maxTime < time) storage.maxTime = time;
	}

	//Returns what has been accumulated since the last call
	static VALUE Fetch(COUNTER counter)
	{
		VALUE value;
		auto& storage = m_storage[counter];
		value.count = storage.count.exchange(0);
		value.totalTime = storage.totalTime.exchange(0);
		value.maxTime = storage.maxTime.exchange(0);
		return value;
	}

private:
	struct STORAGE
	{
		std::atomic<uint32> count;
		std::atomic<uint32> totalTime;
		std::atomic<uint32> maxTime;
	};

	static inline STORAGE m_storage[COUNTER_MAX];
};

class CPerfTimer
{
public:
	CPerfTimer(CPerfCounters::COUNTER counter)
	    : m_counter(counter)
	    , m_startTime(CPerfCounters::Clock::now())
	{
	}

	CPerfTimer(const CPerfTimer&) = delete;
	CPerfTimer& operator=(const CPerfTimer&) = delete;

	~CPerfTimer()
	{
		CPerfCounters::Add(m_counter, CPerfCounters::Clock::now() - m_startTime);
	}

private:
	CPerfCounters::COUNTER m_counter;
	CPerfCounters::Clock::time_point m_startTime;
};
