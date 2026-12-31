#include "FrameLimiter.h"
#include <cassert>
#include <thread>
#include "PerfCounters.h"
#include "EmulationStats.h"

//Maximum delay that we'll try to catch up
constexpr auto MAX_LATENESS = std::chrono::milliseconds(50);

CFrameLimiter::CFrameLimiter()
{
#ifdef _WIN32
	timeBeginPeriod(1);
	m_timer = CreateWaitableTimer(NULL, TRUE, NULL);
#endif
}

CFrameLimiter::~CFrameLimiter()
{
#ifdef _WIN32
	CloseHandle(m_timer);
	timeEndPeriod(1);
#endif
}

void CFrameLimiter::BeginFrame()
{
	assert(!m_frameStarted);
	m_frameStartTime = std::chrono::high_resolution_clock::now();
	m_frameStarted = true;
}

void CFrameLimiter::EndFrame()
{
	assert(m_frameStarted);

	auto currentTime = std::chrono::high_resolution_clock::now();
	CPerfCounters::Add(CPerfCounters::COUNTER_EMULATION, currentTime - m_frameStartTime);

	if(m_minFrameDuration.count() != 0)
	{
		//Frames are scheduled using absolute times. If we only computed how much time we need to wait from
		//the duration of the current frame, inaccuracies from the sleep functions would accumulate and we'd always
		//be running a bit slower than expected. This also allows catching up when a frame takes a bit too long.
		m_nextFrameTime += m_minFrameDuration;
		if((m_nextFrameTime + MAX_LATENESS) < currentTime)
		{
			//Too late to catch up
			m_nextFrameTime = currentTime;
		}

		if(currentTime < m_nextFrameTime)
		{
			CEmulationActivityScope activityScope(CEmulationStats::ACTIVITY_WAIT);
#ifdef _WIN32
			{
				auto delay = std::chrono::duration_cast<std::chrono::microseconds>(m_nextFrameTime - currentTime);
				LARGE_INTEGER ft = {};
				ft.QuadPart = -static_cast<int64>(delay.count() * 10);
				SetWaitableTimer(m_timer, &ft, 0, NULL, NULL, 0);
				WaitForSingleObject(m_timer, INFINITE);
			}
#elif defined(__APPLE__) || defined(__EMSCRIPTEN__)
			//Sleeping for the whole delay on some platforms doesn't provide a good enough resolution
			while(currentTime < m_nextFrameTime)
			{
				std::this_thread::sleep_for(std::chrono::microseconds(250));
				currentTime = std::chrono::high_resolution_clock::now();
			}
#else
			std::this_thread::sleep_until(m_nextFrameTime);
#endif
		}
	}
	m_frameStarted = false;
}

void CFrameLimiter::SetFrameRate(uint32 fps)
{
	if(fps == 0)
	{
		m_minFrameDuration = std::chrono::microseconds(0);
	}
	else
	{
		m_minFrameDuration = std::chrono::microseconds(1000000 / fps);
	}
}
