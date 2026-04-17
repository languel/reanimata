/*
 Animata

 Copyright (C) 2007 Peter Nemeth, Gabor Papp, Bence Samu
 Kitchen Budapest, <http://animata.kibu.hu/>

 This file is part of Animata.

 Animata is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 Animata is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with Animata. If not, see <http://www.gnu.org/licenses/>.

*/

#include "Playback.h"
#include "animataUI.h"

#include <algorithm>

using namespace Animata;

namespace
{

const char *kSyphonServerName = "Reanimata Output";
const int kDefaultPreviewMaxWidth = 960;
const int kDefaultPreviewMaxHeight = 720;

int clampDisplayIndex(int displayIndex)
{
	int screenCount = Fl::screen_count();
	if (screenCount <= 0)
		return 0;
	if (displayIndex < 0)
		return 0;
	if (displayIndex >= screenCount)
		return screenCount - 1;

	return displayIndex;
}

float getOutputBackgroundAlpha()
{
	if (ui && ui->editorBox && ui->editorBox->getTransparentBackground())
		return 0.f;

	return 1.f;
}

}

/**
 * Creates a new playback window.
 * \param x \e x position of window.
 * \param y \e y position of window.
 * \param w Window width.
 * \param h Window height.
 * \param l Pointer to label string.
 */
Playback::Playback(int x, int y, int w, int h, const char* l) :
	Fl_Gl_Window(x, y, w, h, l)
{
	camera = new Camera();
	// rootLayer = NULL;
	allLayers = NULL;

	fullscreen = 0;
	decorated = true;
	outputDisplayIndex = clampDisplayIndex(Fl::screen_num(x, y, w, h));
	int displayX, displayY, displayW, displayH;
	Fl::screen_xywh(displayX, displayY, displayW, displayH, outputDisplayIndex);
	outputWindowX = x - displayX;
	outputWindowY = y - displayY;
	this->resizable(this);
	border(1);

	glContext = NULL;
	syphonOutput = new SyphonOutput();
}

/**
 * Destroys the window and frees up memory allocated by \a camera.
 */
Playback::~Playback()
{
	if (syphonOutput)
	{
		syphonOutput->stop();
		delete syphonOutput;
	}

	delete camera;
}

void Playback::syncCameraFromEditor(void)
{
	if (!ui || !ui->editorBox)
		return;

	Camera *editorCamera = ui->editorBox->getCamera();
	if (!editorCamera)
		return;

	camera->setTarget(editorCamera->getTarget());
	camera->setDistance(editorCamera->getDistance());
	camera->setFOV(editorCamera->getFOV());
}

void Playback::syncWindowPositionFromGeometry(int windowX, int windowY,
	int windowW, int windowH)
{
	if (fullscreen)
		return;

	outputDisplayIndex = clampDisplayIndex(Fl::screen_num(windowX, windowY,
		windowW, windowH));

	int displayX, displayY, displayW, displayH;
	getDisplayBounds(outputDisplayIndex, displayX, displayY, displayW, displayH);
	outputWindowX = windowX - displayX;
	outputWindowY = windowY - displayY;

	if (ui)
		ui->syncPlaybackWindowControls();
}

void Playback::getDisplayBounds(int displayIndex, int &x, int &y, int &w,
	int &h) const
{
	displayIndex = clampDisplayIndex(displayIndex);
	Fl::screen_xywh(x, y, w, h, displayIndex);
}

void Playback::computeWindowedGeometry(bool fitToOutput, int &targetX,
	int &targetY, int &targetW, int &targetH) const
{
	int displayX, displayY, displayW, displayH;
	getDisplayBounds(outputDisplayIndex, displayX, displayY, displayW, displayH);

	targetW = w();
	targetH = h();

	if (fitToOutput)
	{
		int outputWidth = ui && ui->editorBox ? ui->editorBox->getOutputWidth() : targetW;
		int outputHeight = ui && ui->editorBox ? ui->editorBox->getOutputHeight() : targetH;
		if (outputWidth > 0 && outputHeight > 0)
		{
			int workX, workY, workW, workH;
			Fl::screen_work_area(workX, workY, workW, workH, outputDisplayIndex);

			double scaleX = (double)std::min(kDefaultPreviewMaxWidth, workW) /
				(double)outputWidth;
			double scaleY = (double)std::min(kDefaultPreviewMaxHeight, workH) /
				(double)outputHeight;
			double scale = std::min(1.0, std::min(scaleX, scaleY));

			targetW = std::max(1, (int)(outputWidth * scale));
			targetH = std::max(1, (int)(outputHeight * scale));
		}
	}

	targetX = displayX + outputWindowX;
	targetY = displayY + outputWindowY;
}

void Playback::fitWindowToOutput(void)
{
	if (fullscreen)
		return;

	int targetX, targetY, targetW, targetH;
	computeWindowedGeometry(true, targetX, targetY, targetW, targetH);
	screen_num(outputDisplayIndex);
	resize(targetX, targetY, targetW, targetH);
}

void Playback::drawOutputFrame(int viewportWidth, int viewportHeight,
	int outputWidth, int outputHeight, float backgroundAlpha)
{
	syncCameraFromEditor();
	camera->setSize(viewportWidth, viewportHeight, outputWidth, outputHeight);

	glClearColor(0, 0, 0, backgroundAlpha);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	camera->setupModelView();

	if (allLayers)
	{
		vector<Layer *>::iterator l = allLayers->begin();
		for (; l < allLayers->end(); l++)
		{
			(*l)->drawWithoutRecursion(RENDER_FEEDBACK | RENDER_OUTPUT | RENDER_TEXTURE | RENDER_WIREFRAME);
		}
	}
}

/**
 * Draws the playback picture in the window.
 * Rendering is done in \a RENDER_PLAYBACK mode.
 */
void Playback::draw()
{
	if (!valid())
	{
		AnimataWindow::setupOpenGL();
	}

	// FIXME: somehow the context of the editorwindow has feedback on the
	// playbackwindow's context on windows
	// setting the viewport in the editorwindow causes to change it in the
	// playbackwindow too
	// camera->setupViewport();

	int outputWidth = ui && ui->editorBox ? ui->editorBox->getOutputWidth() : w();
	int outputHeight = ui && ui->editorBox ? ui->editorBox->getOutputHeight() : h();

	drawOutputFrame(w(), h(), outputWidth, outputHeight, getOutputBackgroundAlpha());
}

/**
 * Event handler for playback window.
 * Used for switching between fullscreen and windowed mode.
 */
int Playback::handle(int event)
{
	switch(event)
	{
		case FL_PUSH:
			if(Fl::event_button() == FL_LEFT_MOUSE)
				return 1;
			case FL_KEYUP:
				if(Fl::event_key() == 32)
				{
					setFullscreenEnabled(!fullscreen);
				}

			return 1;
			break;
		case FL_KEYDOWN:
			if(Fl::event_command() &&
				(Fl::event_key() == 'f' || Fl::event_key() == 'F'))
			{
				setFullscreenEnabled(!fullscreen);
				return 1;
			}
			// do not quit if esc is pressed
			if(Fl::event_key() == FL_Escape)
				return 1;
			break;
		default:
			break;
	}

	return Fl_Gl_Window::handle(event);
}

void Playback::resize(int x, int y, int w, int h)
{
	Fl_Gl_Window::resize(x, y, w, h);
	syncWindowPositionFromGeometry(x, y, w, h);
}

/**
 * Overrides Fl_Gl_Window::show() so it wont create a new opengl context every time.
 * \todo This function is not implemented.
 */
void Playback::show()
{
	// context should be recreated, because on win the old one wont be used
	// TODO: reuse the main window's context
	context(NULL);
	border(decorated ? 1 : 0);
	screen_num(outputDisplayIndex);
	fitWindowToOutput();

	Fl_Gl_Window::show();

	if (fullscreen)
	{
		fullscreen_screens(outputDisplayIndex, outputDisplayIndex,
			outputDisplayIndex, outputDisplayIndex);
		Fl_Window::fullscreen();
	}

	if (ui)
		ui->syncPlaybackWindowControls();
}

/**
 * Overrides Fl_Gl_Window::hide() so the opengl context wont be destroyed.
 * If the context is destroyed, the editor context also stops on Mac OSX.
 */
void Playback::hide()
{
//	ui->editorBox->getCamera()->setPicture(NULL);

	Fl_Window::hide();

	if (ui)
		ui->syncPlaybackWindowControls();
}

void Playback::setDisplayIndex(int displayIndex)
{
	outputDisplayIndex = clampDisplayIndex(displayIndex);

	if (fullscreen)
	{
		if (shown())
		{
			int targetX, targetY, targetW, targetH;
			computeWindowedGeometry(false, targetX, targetY, targetW, targetH);
			if (fullscreen_active())
				Fl_Window::fullscreen_off(targetX, targetY, targetW, targetH);
			screen_num(outputDisplayIndex);
			fullscreen_screens(outputDisplayIndex, outputDisplayIndex,
				outputDisplayIndex, outputDisplayIndex);
			Fl_Window::fullscreen();
		}
	}
	else
	{
		fitWindowToOutput();
	}
}

void Playback::setWindowOffset(int x, int y)
{
	outputWindowX = x;
	outputWindowY = y;

	if (!fullscreen)
	{
		int targetX, targetY, targetW, targetH;
		computeWindowedGeometry(false, targetX, targetY, targetW, targetH);
		screen_num(outputDisplayIndex);
		resize(targetX, targetY, targetW, targetH);
	}
}

void Playback::setDecorated(bool enabled)
{
	decorated = enabled ? true : false;
	border(decorated ? 1 : 0);

	if (shown() && !fullscreen)
		redraw();

	if (ui)
		ui->syncPlaybackWindowControls();
}

void Playback::setFullscreenEnabled(bool enabled)
{
	bool fullscreenEnabled = enabled ? true : false;
	if (fullscreenEnabled == fullscreen)
		return;

	fullscreen = fullscreenEnabled;

	if (ui && ui->outputFullscreenToggle)
		ui->outputFullscreenToggle->value(fullscreen ? 1 : 0);

	if (!shown())
	{
		if (ui)
			ui->syncPlaybackWindowControls();
		return;
	}

	if (fullscreen)
	{
		ox = x();
		oy = y();
		ow = w();
		oh = h();
		screen_num(outputDisplayIndex);
		fullscreen_screens(outputDisplayIndex, outputDisplayIndex,
			outputDisplayIndex, outputDisplayIndex);
		Fl_Window::fullscreen();
	}
	else if (fullscreen_active())
	{
		int targetX, targetY, targetW, targetH;
		computeWindowedGeometry(false, targetX, targetY, targetW, targetH);
		Fl_Window::fullscreen_off(targetX, targetY, targetW, targetH);
		border(decorated ? 1 : 0);
	}

	if (ui)
		ui->syncPlaybackWindowControls();
}

void Playback::publishSyphonFrame(GLContext glContext, int outputWidth, int outputHeight)
{
	if (!syphonOutput)
		return;

	if (!ui || !ui->settings.syphonEnabled)
	{
		syphonOutput->stop();
		return;
	}

	GLint previousMatrixMode = GL_MODELVIEW;
	glGetIntegerv(GL_MATRIX_MODE, &previousMatrixMode);

	glPushAttrib(GL_ALL_ATTRIB_BITS);
	glMatrixMode(GL_TEXTURE);
	glPushMatrix();
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();

	if (syphonOutput->beginFrame(glContext, outputWidth, outputHeight, kSyphonServerName))
	{
		drawOutputFrame(outputWidth, outputHeight, outputWidth, outputHeight,
			getOutputBackgroundAlpha());
		syphonOutput->endFrame();
	}

	glMatrixMode(GL_MODELVIEW);
	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glMatrixMode(GL_TEXTURE);
	glPopMatrix();
	glMatrixMode(previousMatrixMode);
	glPopAttrib();
}

void Playback::stopSyphon()
{
	if (syphonOutput)
		syphonOutput->stop();
}
