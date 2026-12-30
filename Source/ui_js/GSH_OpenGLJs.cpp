#include "GSH_OpenGLJs.h"
#include <atomic>
#include <stdexcept>
#include <emscripten.h>
#include "PerfCounters.h"

//Frames sent to the browser's main thread that haven't been presented yet
static std::atomic<int32> g_pendingFrameCount = 0;
constexpr int32 MAX_PENDING_FRAMES = 2;

CGSH_OpenGLJs::CGSH_OpenGLJs(EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context)
    : m_context(context)
{
}

CGSH_OpenGL::FactoryFunction CGSH_OpenGLJs::GetFactoryFunction(EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context)
{
	return [context]() { return new CGSH_OpenGLJs(context); };
}

bool CGSH_OpenGLJs::IsThreadedRenderingSupported()
{
	return EM_ASM_INT({
		       try
		       {
			       return (new OffscreenCanvas(1, 1)).getContext("webgl2") ? 1 : 0;
		       }
		       catch(error)
		       {
			       return 0;
		       }
	       }) != 0;
}

void CGSH_OpenGLJs::NotifyFramePresented()
{
	g_pendingFrameCount--;
}

void CGSH_OpenGLJs::CreateThreadContext()
{
	//A context that belongs to another thread requires a round trip to that thread for most of the GL calls.
	//Having our own is a lot faster and doesn't prevent the browser's main thread from doing its work.
	EM_ASM({
		specialHTMLTargets["!gs"] = new OffscreenCanvas($0, $1);
	},
	       CANVAS_WIDTH, CANVAS_HEIGHT);

	EmscriptenWebGLContextAttributes attr;
	emscripten_webgl_init_context_attributes(&attr);
	attr.majorVersion = 2;
	attr.minorVersion = 0;
	attr.alpha = false;
	attr.depth = false;
	attr.antialias = false;
	attr.proxyContextToMainThread = EMSCRIPTEN_WEBGL_CONTEXT_PROXY_DISALLOW;
	attr.renderViaOffscreenBackBuffer = false;
	m_context = emscripten_webgl_create_context("!gs", &attr);
	if(m_context <= 0)
	{
		throw std::runtime_error("Failed to create WebGL context.");
	}
	m_hasThreadContext = true;
}

void CGSH_OpenGLJs::InitializeImpl()
{
	if(m_context == 0)
	{
		//The browser's main thread is waiting for this function to complete, but some browsers need
		//that thread to create a context. Do that right after instead, before any other GS call is made.
		SendGSCall([this]() {
			CreateThreadContext();
			emscripten_webgl_make_context_current(m_context);
			CGSH_OpenGL::InitializeImpl();
		});
		return;
	}
	emscripten_webgl_make_context_current(m_context);
	CGSH_OpenGL::InitializeImpl();
}

void CGSH_OpenGLJs::ReleaseImpl()
{
	CGSH_OpenGL::ReleaseImpl();
	if(m_hasThreadContext)
	{
		emscripten_webgl_destroy_context(m_context);
		m_context = 0;
		m_hasThreadContext = false;
	}
}

void CGSH_OpenGLJs::PresentBackbuffer()
{
	if(!m_hasThreadContext) return;

	//Skip this frame if the main thread is late
	if(g_pendingFrameCount >= MAX_PENDING_FRAMES)
	{
		CPerfCounters::Add(CPerfCounters::COUNTER_DROPPED_PRESENT);
		return;
	}
	g_pendingFrameCount++;

	EM_ASM({
		const frame = specialHTMLTargets["!gs"].transferToImageBitmap();
		postMessage({cmd : "callHandler", handler : "presentFrame", args : [frame]}, [frame]);
	});
}
