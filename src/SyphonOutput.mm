#include "SyphonOutput.h"

#if defined(ANIMATA_USE_SYPHON) && defined(__APPLE__)

#import <Cocoa/Cocoa.h>
#import <OpenGL/OpenGL.h>
#include <FL/platform.H>
#import <Syphon/SyphonOpenGLServer.h>

namespace Animata
{

struct SyphonOutput::Impl
{
	void *server;
	CGLContextObj context;
	bool frameBound;

	Impl() : server(NULL), context(NULL), frameBound(false) {}
};

namespace
{

static CGLContextObj getCGLContext(GLContext glContext)
{
	if (glContext == NULL)
		return NULL;

	NSOpenGLContext *nsContext = fl_mac_glcontext(glContext);
	if (nsContext == nil)
		return NULL;

	return [nsContext CGLContextObj];
}

static SyphonOpenGLServer *getServer(void *server)
{
	return (SyphonOpenGLServer *)server;
}

static NSString *getServerName(const char *serverName)
{
	if (serverName == NULL || serverName[0] == 0)
		return @"Reanimata Output";

	return [NSString stringWithUTF8String:serverName];
}

} /* namespace */

SyphonOutput::SyphonOutput()
{
	impl = new Impl();
}

SyphonOutput::~SyphonOutput()
{
	stop();
	delete impl;
}

bool SyphonOutput::beginFrame(GLContext glContext, int width, int height, const char *serverName)
{
	if (width <= 0 || height <= 0 || impl == NULL)
		return false;

	@autoreleasepool
	{
		CGLContextObj currentContext = getCGLContext(glContext);
		if (currentContext == NULL)
			return false;

		SyphonOpenGLServer *server = getServer(impl->server);
		NSString *name = getServerName(serverName);

		if (server == nil || impl->context != currentContext)
		{
			stop();

			server = [[SyphonOpenGLServer alloc] initWithName:name context:currentContext options:nil];
			if (server == nil)
				return false;

			impl->server = (void *)server;
			impl->context = currentContext;
		}
		else if (![[server name] isEqualToString:name])
		{
			[server setName:name];
		}

		CGLLockContext(currentContext);
		if (![server bindToDrawFrameOfSize:NSMakeSize(width, height)])
		{
			CGLUnlockContext(currentContext);
			return false;
		}

		impl->frameBound = true;
		return true;
	}
}

void SyphonOutput::endFrame()
{
	if (impl == NULL || !impl->frameBound)
		return;

	@autoreleasepool
	{
		SyphonOpenGLServer *server = getServer(impl->server);
		if (server != nil)
			[server unbindAndPublish];

		if (impl->context != NULL)
			CGLUnlockContext(impl->context);

		impl->frameBound = false;
	}
}

void SyphonOutput::stop()
{
	if (impl == NULL)
		return;

	@autoreleasepool
	{
		SyphonOpenGLServer *server = getServer(impl->server);

		if (impl->frameBound)
		{
			if (server != nil)
				[server unbindAndPublish];
			if (impl->context != NULL)
				CGLUnlockContext(impl->context);
			impl->frameBound = false;
		}

		if (impl->server != NULL)
		{
			SyphonOpenGLServer *ownedServer = (SyphonOpenGLServer *)impl->server;
			[ownedServer stop];
			[ownedServer release];
			impl->server = NULL;
		}

		impl->context = NULL;
	}
}

} /* namespace Animata */

#endif
