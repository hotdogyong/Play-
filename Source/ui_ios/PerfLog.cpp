#include "PerfLog.h"
#include <ctime>
#include "AotLibrary.h"
#include "AppConfig.h"
#include "EmulationStats.h"
#include "PerfCounters.h"
#include "PreferenceDefs.h"
#include "gs/GSH_OpenGL/GSH_OpenGL.h"

static const char* const g_activityNames[CEmulationStats::ACTIVITY_MAX] =
    {
        "other",
        "wait",
        "gsWait",
        "ee",
        "eeOs",
        "vu0",
        "vu1",
        "vu1Packet",
        "dma",
        "iop",
        "spu",
        "blockCreate",
};

CPerfLog::CPerfLog(CPS2VM& virtualMachine, const fs::path& path)
    : m_sampler(virtualMachine)
    , m_lastUpdateTime(Clock::now())
{
	auto gsHandlerId = CAppConfig::GetInstance().GetPreferenceInteger(PREFERENCE_VIDEO_GS_HANDLER);
	m_renderer = (gsHandlerId == PREFERENCE_VALUE_VIDEO_GS_HANDLER_VULKAN) ? "vulkan" : "opengl";

	//Get rid of what was accumulated before game was started
	for(uint32 i = 0; i < CPerfCounters::COUNTER_MAX; i++)
	{
		CPerfCounters::Fetch(static_cast<CPerfCounters::COUNTER>(i));
	}
	for(uint32 i = 0; i < CEmulationStats::COUNTER_MAX; i++)
	{
		CEmulationStats::Fetch(static_cast<CEmulationStats::COUNTER>(i));
	}

	m_file = fopen(path.string().c_str(), "w");
	if(!m_file) return;
	fprintf(m_file, "time,frames,emulationMs,maxFrameMs,gsMs,gsWaitMs,compileCount,compileMs,shaderCount,shaderMs,pipelines,"
	                "presentMs,uploadMs,uploads,draws,fbSwitches,feedbackDraws,feedbackCopies,renderer,scale,"
	                "interpreted%%,blocksFound,blocksMissing,eeBlocks,iopBlocks,vuBlocks,vu1Programs");
	for(auto name : g_activityNames)
	{
		fprintf(m_file, ",%s%%", name);
	}
	fprintf(m_file, ",hotspots\n");
}

CPerfLog::~CPerfLog()
{
	if(m_file) fclose(m_file);
}

void CPerfLog::Update()
{
	auto samples = m_sampler.Fetch(6);
	auto emulation = CPerfCounters::Fetch(CPerfCounters::COUNTER_EMULATION);
	auto gs = CPerfCounters::Fetch(CPerfCounters::COUNTER_GS);
	auto gsWait = CPerfCounters::Fetch(CPerfCounters::COUNTER_GS_WAIT);
	auto compile = CPerfCounters::Fetch(CPerfCounters::COUNTER_BLOCK_COMPILE);
	auto shader = CPerfCounters::Fetch(CPerfCounters::COUNTER_SHADER_COMPILE);
	auto pipeline = CPerfCounters::Fetch(CPerfCounters::COUNTER_PIPELINE);
	auto present = CPerfCounters::Fetch(CPerfCounters::COUNTER_PRESENT);
	auto upload = CPerfCounters::Fetch(CPerfCounters::COUNTER_TEXTURE_UPLOAD);
	auto draw = CPerfCounters::Fetch(CPerfCounters::COUNTER_DRAW);
	auto framebufferSwitch = CPerfCounters::Fetch(CPerfCounters::COUNTER_FRAMEBUFFER_SWITCH);
	auto feedbackDraw = CPerfCounters::Fetch(CPerfCounters::COUNTER_FEEDBACK_DRAW);
	auto feedbackCopy = CPerfCounters::Fetch(CPerfCounters::COUNTER_FEEDBACK_COPY);
	uint32 eeBlocks = CEmulationStats::Fetch(CEmulationStats::COUNTER_EE_BLOCKS);
	uint32 iopBlocks = CEmulationStats::Fetch(CEmulationStats::COUNTER_IOP_BLOCKS);
	uint32 vuBlocks = CEmulationStats::Fetch(CEmulationStats::COUNTER_VU_BLOCKS);
	uint32 vu1Programs = CEmulationStats::Fetch(CEmulationStats::COUNTER_VU1_PROGRAMS);

	auto currentTime = Clock::now();
	double elapsed = std::chrono::duration<double>(currentTime - m_lastUpdateTime).count();
	m_lastUpdateTime = currentTime;

	uint32 sampleCount = 0;
	for(auto count : samples.activities)
	{
		sampleCount += count;
	}
	if(!m_file || (elapsed <= 0) || (sampleCount == 0)) return;

	char timeText[16] = {};
	auto wallTime = std::time(nullptr);
	std::strftime(timeText, sizeof(timeText), "%H:%M:%S", std::localtime(&wallTime));

	const auto toMs = [](uint32 time) { return static_cast<double>(time) / 1000.0; };
	const auto toPercent = [&](uint32 count) { return static_cast<double>(count) * 100.0 / static_cast<double>(sampleCount); };
	double frameCount = (emulation.count != 0) ? emulation.count : 1;

	uint32 blocksFound = 0;
	uint32 blocksMissing = 0;
#ifdef AOT_LIBRARY_ENABLED
	blocksFound = Aot::CLibrary::GetInstance().GetFoundBlockCount();
	blocksMissing = Aot::CLibrary::GetInstance().GetMissingBlockCount();
#endif

	//Times are for one frame, except for those of things that don't happen all the time
	fprintf(m_file, "%s,%.1f,%.1f,%.1f,%.1f,%.1f,%u,%.1f,%u,%.1f,%u,%.1f,%.1f,%.1f,%.0f,%.1f,%.1f,%.1f,%s,%d,%.1f,%u,%u,%u,%u,%u,%u",
	        timeText, emulation.count / elapsed, toMs(emulation.totalTime) / frameCount, toMs(emulation.maxTime),
	        toMs(gs.totalTime) / frameCount, toMs(gsWait.totalTime) / frameCount,
	        compile.count, toMs(compile.totalTime), shader.count, toMs(shader.totalTime), pipeline.count,
	        toMs(present.totalTime) / frameCount, toMs(upload.totalTime) / frameCount, upload.count / frameCount,
	        draw.count / frameCount, framebufferSwitch.count / frameCount, feedbackDraw.count / frameCount, feedbackCopy.count / frameCount,
	        m_renderer.c_str(), CAppConfig::GetInstance().GetPreferenceInteger(PREF_CGSH_OPENGL_RESOLUTION_FACTOR),
	        toPercent(samples.interpreted), blocksFound, blocksMissing, eeBlocks, iopBlocks, vuBlocks, vu1Programs);
	for(auto count : samples.activities)
	{
		fprintf(m_file, ",%.1f", toPercent(count));
	}
	fprintf(m_file, ",");
	for(const auto& hotspot : samples.hotspots)
	{
		fprintf(m_file, "%s:%08X=%.1f ", g_activityNames[hotspot.activity], hotspot.address, toPercent(hotspot.sampleCount));
	}
	fprintf(m_file, "\n");
	fflush(m_file);
}
