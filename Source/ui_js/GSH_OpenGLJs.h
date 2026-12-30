#pragma once

#include <emscripten/threading.h>
#include "gs/GSH_OpenGL/GSH_OpenGL.h"

class CGSH_OpenGLJs : public CGSH_OpenGL
{
public:
	//Needs to match the size of the canvas in HTML file.
	static constexpr uint32 CANVAS_WIDTH = 640;
	static constexpr uint32 CANVAS_HEIGHT = 480;

	CGSH_OpenGLJs(EMSCRIPTEN_WEBGL_CONTEXT_HANDLE);
	virtual ~CGSH_OpenGLJs() = default;

	//Pass a null context to render from the GS thread, using a canvas that belongs to that thread.
	//In that case, finished frames are sent to 'Module.presentFrame' on the browser's main thread.
	static FactoryFunction GetFactoryFunction(EMSCRIPTEN_WEBGL_CONTEXT_HANDLE);

	static bool IsThreadedRenderingSupported();
	static void NotifyFramePresented();

	void InitializeImpl() override;
	void ReleaseImpl() override;
	void PresentBackbuffer() override;

private:
	void CreateThreadContext();

	EMSCRIPTEN_WEBGL_CONTEXT_HANDLE m_context = 0;
	bool m_hasThreadContext = false;
};
