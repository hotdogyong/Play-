#include <cstdio>
#include <sstream>
#include <emscripten.h>
#include <emscripten/bind.h>
#include "Ps2VmJs.h"
#include "GSH_OpenGLJs.h"
#include "sound/SH_OpenAL/SH_OpenALProxy.h"
#include "input/PH_GenericInput.h"
#include "InputProviderEmscripten.h"
#include "ui_shared/StatsManager.h"
#include "ui_shared/ArcadeUtils.h"
#include "DefaultAppConfig.h"
#include "PathUtils.h"
#include "PerfCounters.h"
#include "string_format.h"

CPs2VmJs* g_virtualMachine = nullptr;
CGSHandler::NewFrameEvent::Connection g_gsNewFrameConnection;
EMSCRIPTEN_WEBGL_CONTEXT_HANDLE g_context = 0;
std::shared_ptr<CInputProviderEmscripten> g_inputProvider;
CSH_OpenAL* g_soundHandler = nullptr;

int main(int argc, const char** argv)
{
	printf("Play! - Version %s\r\n", PLAY_VERSION);
	return 0;
}

EM_BOOL keyboardCallback(int eventType, const EmscriptenKeyboardEvent* keyEvent, void* userData)
{
	if(keyEvent->repeat)
	{
		return true;
	}
	switch(eventType)
	{
	case EMSCRIPTEN_EVENT_KEYDOWN:
		g_inputProvider->OnKeyDown(keyEvent->code);
		break;
	case EMSCRIPTEN_EVENT_KEYUP:
		g_inputProvider->OnKeyUp(keyEvent->code);
		break;
	}
	return true;
}

extern "C" void initVm()
{
	if(CGSH_OpenGLJs::IsThreadedRenderingSupported())
	{
		EM_ASM({
			const context = document.querySelector("#outputCanvas").getContext("bitmaprenderer");
			Module.presentFrame = (frame) => {
				context.transferFromImageBitmap(frame);
				Module.notifyFramePresented();
			};
		});
	}
	else
	{
		EmscriptenWebGLContextAttributes attr;
		emscripten_webgl_init_context_attributes(&attr);
		attr.majorVersion = 2;
		attr.minorVersion = 0;
		attr.alpha = false;
		g_context = emscripten_webgl_create_context("#outputCanvas", &attr);
		assert(g_context >= 0);
	}

	g_virtualMachine = new CPs2VmJs();
	g_virtualMachine->Initialize();
	g_virtualMachine->CreateGSHandler(CGSH_OpenGLJs::GetFactoryFunction(g_context));

	{
		CGSHandler::PRESENTATION_PARAMS presentationParams;
		presentationParams.mode = CGSHandler::PRESENTATION_MODE_FIT;
		presentationParams.windowWidth = CGSH_OpenGLJs::CANVAS_WIDTH;
		presentationParams.windowHeight = CGSH_OpenGLJs::CANVAS_HEIGHT;

		g_virtualMachine->m_ee->m_gs->SetPresentationParams(presentationParams);
	}

	{
		g_virtualMachine->CreatePadHandler(CPH_GenericInput::GetFactoryFunction());
		auto padHandler = static_cast<CPH_GenericInput*>(g_virtualMachine->GetPadHandler());
		auto& bindingManager = padHandler->GetBindingManager();

		g_inputProvider = std::make_shared<CInputProviderEmscripten>();
		bindingManager.RegisterInputProvider(g_inputProvider);

		bindingManager.SetSimpleBinding(0, PS2::CControllerInfo::START, CInputProviderEmscripten::MakeBindingTarget("Enter"));
		bindingManager.SetSimpleBinding(0, PS2::CControllerInfo::SELECT, CInputProviderEmscripten::MakeBindingTarget("Backspace"));
		bindingManager.SetSimpleBinding(0, PS2::CControllerInfo::DPAD_LEFT, CInputProviderEmscripten::MakeBindingTarget("ArrowLeft"));
		bindingManager.SetSimpleBinding(0, PS2::CControllerInfo::DPAD_RIGHT, CInputProviderEmscripten::MakeBindingTarget("ArrowRight"));
		bindingManager.SetSimpleBinding(0, PS2::CControllerInfo::DPAD_UP, CInputProviderEmscripten::MakeBindingTarget("ArrowUp"));
		bindingManager.SetSimpleBinding(0, PS2::CControllerInfo::DPAD_DOWN, CInputProviderEmscripten::MakeBindingTarget("ArrowDown"));
		bindingManager.SetSimpleBinding(0, PS2::CControllerInfo::SQUARE, CInputProviderEmscripten::MakeBindingTarget("KeyA"));
		bindingManager.SetSimpleBinding(0, PS2::CControllerInfo::CROSS, CInputProviderEmscripten::MakeBindingTarget("KeyZ"));
		bindingManager.SetSimpleBinding(0, PS2::CControllerInfo::TRIANGLE, CInputProviderEmscripten::MakeBindingTarget("KeyS"));
		bindingManager.SetSimpleBinding(0, PS2::CControllerInfo::CIRCLE, CInputProviderEmscripten::MakeBindingTarget("KeyX"));
		bindingManager.SetSimpleBinding(0, PS2::CControllerInfo::L1, CInputProviderEmscripten::MakeBindingTarget("Key1"));
		bindingManager.SetSimpleBinding(0, PS2::CControllerInfo::L2, CInputProviderEmscripten::MakeBindingTarget("Key2"));
		bindingManager.SetSimpleBinding(0, PS2::CControllerInfo::L3, CInputProviderEmscripten::MakeBindingTarget("Key3"));
		bindingManager.SetSimpleBinding(0, PS2::CControllerInfo::R1, CInputProviderEmscripten::MakeBindingTarget("Key8"));
		bindingManager.SetSimpleBinding(0, PS2::CControllerInfo::R2, CInputProviderEmscripten::MakeBindingTarget("Key9"));
		bindingManager.SetSimpleBinding(0, PS2::CControllerInfo::R3, CInputProviderEmscripten::MakeBindingTarget("Key0"));

		bindingManager.SetSimulatedAxisBinding(0, PS2::CControllerInfo::ANALOG_LEFT_X,
		                                       CInputProviderEmscripten::MakeBindingTarget("KeyF"),
		                                       CInputProviderEmscripten::MakeBindingTarget("KeyH"));
		bindingManager.SetSimulatedAxisBinding(0, PS2::CControllerInfo::ANALOG_LEFT_Y,
		                                       CInputProviderEmscripten::MakeBindingTarget("KeyT"),
		                                       CInputProviderEmscripten::MakeBindingTarget("KeyG"));

		bindingManager.SetSimulatedAxisBinding(0, PS2::CControllerInfo::ANALOG_RIGHT_X,
		                                       CInputProviderEmscripten::MakeBindingTarget("KeyJ"),
		                                       CInputProviderEmscripten::MakeBindingTarget("KeyL"));
		bindingManager.SetSimulatedAxisBinding(0, PS2::CControllerInfo::ANALOG_RIGHT_Y,
		                                       CInputProviderEmscripten::MakeBindingTarget("KeyI"),
		                                       CInputProviderEmscripten::MakeBindingTarget("KeyK"));

		bindingManager.SetSimpleBinding(1, PS2::CControllerInfo::DPAD_LEFT, CInputProviderEmscripten::MakeBindingTarget("Player2Left"));
		bindingManager.SetSimpleBinding(1, PS2::CControllerInfo::DPAD_RIGHT, CInputProviderEmscripten::MakeBindingTarget("Player2Right"));
	}

	{
		g_soundHandler = new CSH_OpenAL();
		g_virtualMachine->CreateSoundHandler(CSH_OpenALProxy::GetFactoryFunction(g_soundHandler));
	}

	g_gsNewFrameConnection = g_virtualMachine->GetGSHandler()->OnNewFrame.Connect(std::bind(&CStatsManager::OnGsNewFrame, &CStatsManager::GetInstance(), std::placeholders::_1));

	EMSCRIPTEN_RESULT result = EMSCRIPTEN_RESULT_SUCCESS;

	result = emscripten_set_keydown_callback("#outputCanvas", nullptr, false, &keyboardCallback);
	assert(result == EMSCRIPTEN_RESULT_SUCCESS);

	result = emscripten_set_keyup_callback("#outputCanvas", nullptr, false, &keyboardCallback);
	assert(result == EMSCRIPTEN_RESULT_SUCCESS);
}

void bootElf(std::string path)
{
	g_virtualMachine->BootElf(path);
}

void bootDiscImage(std::string path)
{
	g_virtualMachine->BootDiscImage(path);
}

void bootArcade(std::string arcadeDefFilename)
{
	g_virtualMachine->BootArcade(arcadeDefFilename);
}

void setKeyState(std::string code, bool pressed)
{
	if(pressed)
	{
		g_inputProvider->OnKeyDown(code.c_str());
	}
	else
	{
		g_inputProvider->OnKeyUp(code.c_str());
	}
}

void sendBarcode(std::string barcode)
{
	ArcadeUtils::SendBarcode(barcode);
}

void insertCoin()
{
	ArcadeUtils::InsertCoin();
}

std::string getArcadeSavesPath()
{
	auto path = CAppConfig::GetInstance().GetBasePath() / "arcadesaves";
	Framework::PathUtils::EnsurePathExists(path);
	return path.string();
}

//Everything that the GPU driver had to build so far, as a list of hexadecimal values separated by spaces
std::string getPipelines()
{
	auto gsHandler = static_cast<CGSH_OpenGLJs*>(g_virtualMachine->GetGSHandler());
	std::string result;
	for(auto pipelineKey : gsHandler->GetPipelineKeys())
	{
		if(!result.empty()) result += " ";
		result += string_format("%llx", pipelineKey);
	}
	return result;
}

void preparePipelines(std::string pipelines)
{
	CGSH_OpenGL::PipelineKeyArray pipelineKeys;
	std::stringstream stream(pipelines);
	uint64 pipelineKey = 0;
	while(stream >> std::hex >> pipelineKey)
	{
		pipelineKeys.push_back(pipelineKey);
	}
	auto gsHandler = static_cast<CGSH_OpenGLJs*>(g_virtualMachine->GetGSHandler());
	gsHandler->PreparePipelines(pipelineKeys);
}

//Returns what happened since the last call. Times are in milliseconds.
emscripten::val fetchPerfCounters()
{
	static const std::pair<const char*, CPerfCounters::COUNTER> counters[] =
	    {
	        {"emulation", CPerfCounters::COUNTER_EMULATION},
	        {"gs", CPerfCounters::COUNTER_GS},
	        {"gsWait", CPerfCounters::COUNTER_GS_WAIT},
	        {"blockCompile", CPerfCounters::COUNTER_BLOCK_COMPILE},
	        {"shaderCompile", CPerfCounters::COUNTER_SHADER_COMPILE},
	        {"pipeline", CPerfCounters::COUNTER_PIPELINE},
	        {"textureUpload", CPerfCounters::COUNTER_TEXTURE_UPLOAD},
	        {"discRead", CPerfCounters::COUNTER_DISC_READ},
	        {"droppedPresent", CPerfCounters::COUNTER_DROPPED_PRESENT},
	    };
	auto result = emscripten::val::object();
	for(const auto& [name, counter] : counters)
	{
		auto value = CPerfCounters::Fetch(counter);
		auto item = emscripten::val::object();
		item.set("count", value.count);
		item.set("time", static_cast<double>(value.totalTime) / 1000.0);
		item.set("maxTime", static_cast<double>(value.maxTime) / 1000.0);
		result.set(name, item);
	}
	return result;
}

int getDrawCalls()
{
	return CStatsManager::GetInstance().GetDrawCalls();
}

int getFrames()
{
	return CStatsManager::GetInstance().GetFrames();
}

void clearStats()
{
	CStatsManager::GetInstance().ClearStats();
}

EMSCRIPTEN_BINDINGS(Play)
{
	using namespace emscripten;

	function("bootElf", &bootElf);
	function("bootDiscImage", &bootDiscImage);
	function("bootArcade", &bootArcade);
	function("setKeyState", &setKeyState);
	function("sendBarcode", &sendBarcode);
	function("insertCoin", &insertCoin);
	function("getArcadeSavesPath", &getArcadeSavesPath);
	function("notifyFramePresented", &CGSH_OpenGLJs::NotifyFramePresented);
	function("getPipelines", &getPipelines);
	function("preparePipelines", &preparePipelines);
	function("fetchPerfCounters", &fetchPerfCounters);
	function("getDrawCalls", &getDrawCalls);
	function("getFrames", &getFrames);
	function("clearStats", &clearStats);
}
