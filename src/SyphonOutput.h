#ifndef __SYPHONOUTPUT_H__
#define __SYPHONOUTPUT_H__

#include <FL/Fl_Gl_Window.H>

namespace Animata
{

class SyphonOutput
{
	public:
		SyphonOutput();
		~SyphonOutput();

		bool beginFrame(GLContext glContext, int width, int height, const char *serverName);
		void endFrame();
		void stop();

	private:
#if defined(ANIMATA_USE_SYPHON) && defined(__APPLE__)
		struct Impl;
		Impl *impl;
#endif
};

#if !defined(ANIMATA_USE_SYPHON) || !defined(__APPLE__)
inline SyphonOutput::SyphonOutput() {}
inline SyphonOutput::~SyphonOutput() {}
inline bool SyphonOutput::beginFrame(GLContext, int, int, const char *) { return false; }
inline void SyphonOutput::endFrame() {}
inline void SyphonOutput::stop() {}
#endif

} /* namespace Animata */

#endif
