/*
 Animata

 Copyright (C) 2007 Peter Nemeth, Gabor Papp, Bence Samu
 Kitchen Budapest, <http://animata.kibu.hu/>

 This file is part of Animata.
*/

#include "CameraMinimap.h"

#include <algorithm>

#include <FL/fl_draw.H>

#include "animata.h"

using namespace Animata;

namespace {

int clamp_draw_coord(float value)
{
	if (value < -30000.f)
		return -30000;
	if (value > 30000.f)
		return 30000;
	return (int)value;
}

} /* namespace */

CameraMinimap::CameraMinimap(int x, int y, int w, int h, const char *label) :
	Fl_Widget(x, y, w, h, label)
{
	editor = NULL;
	draggingViewport = false;
	dragStartWorldX = 0.f;
	dragStartWorldY = 0.f;
	dragStartTargetX = 0.f;
	dragStartTargetY = 0.f;
}

void CameraMinimap::setEditor(AnimataWindow *window)
{
	editor = window;
}

bool CameraMinimap::calculateMap(float &worldMinX, float &worldMinY,
	float &worldMaxX, float &worldMaxY, float &scale,
	float &originX, float &originY) const
{
	if (!editor)
		return false;

	editor->getWorldBounds(worldMinX, worldMinY, worldMaxX, worldMaxY);

	float camMinX, camMinY, camMaxX, camMaxY;
	editor->getCameraViewportWorldBounds(camMinX, camMinY, camMaxX, camMaxY);

	float outputMinX = 0.f;
	float outputMinY = 0.f;
	float outputMaxX = (float)editor->getOutputWidth();
	float outputMaxY = (float)editor->getOutputHeight();

	worldMinX = std::min(worldMinX, outputMinX);
	worldMinY = std::min(worldMinY, outputMinY);
	worldMaxX = std::max(worldMaxX, outputMaxX);
	worldMaxY = std::max(worldMaxY, outputMaxY);

	/* Keep the map anchored to the set/output. Only include the camera center,
	 * not the full camera extents, or a large viewport normalizes back to the
	 * full minimap and appears frozen. */
	float camCenterX = (camMinX + camMaxX) * 0.5f;
	float camCenterY = (camMinY + camMaxY) * 0.5f;
	worldMinX = std::min(worldMinX, camCenterX);
	worldMinY = std::min(worldMinY, camCenterY);
	worldMaxX = std::max(worldMaxX, camCenterX);
	worldMaxY = std::max(worldMaxY, camCenterY);

	float worldW = worldMaxX - worldMinX;
	float worldH = worldMaxY - worldMinY;
	if (worldW <= 0.f)
		worldW = 1.f;
	if (worldH <= 0.f)
		worldH = 1.f;

	int pad = 6;
	float sx = (float)(w() - pad * 2) / worldW;
	float sy = (float)(h() - pad * 2) / worldH;
	scale = std::min(sx, sy);
	if (scale <= 0.f)
		scale = 1.f;

	float drawW = worldW * scale;
	float drawH = worldH * scale;
	originX = x() + (w() - drawW) * 0.5f;
	originY = y() + (h() - drawH) * 0.5f;
	return true;
}

void CameraMinimap::screenToWorld(int screenX, int screenY, float &worldX,
	float &worldY) const
{
	float worldMinX, worldMinY, worldMaxX, worldMaxY, scale, originX, originY;
	if (!calculateMap(worldMinX, worldMinY, worldMaxX, worldMaxY,
		scale, originX, originY))
	{
		worldX = 0.f;
		worldY = 0.f;
		return;
	}

	worldX = worldMinX + ((float)screenX - originX) / scale;
	worldY = worldMinY + ((float)screenY - originY) / scale;
}

int CameraMinimap::handle(int event)
{
	if (!editor)
		return Fl_Widget::handle(event);

	switch (event)
	{
		case FL_PUSH:
			if (Fl::event_button() != FL_LEFT_MOUSE)
				return Fl_Widget::handle(event);
			screenToWorld(Fl::event_x(), Fl::event_y(),
				dragStartWorldX, dragStartWorldY);
			{
				Vector3D *target = editor->getCamera()->getTarget();
				dragStartTargetX = target->x;
				dragStartTargetY = target->y;
			}
			draggingViewport = true;
			return 1;

		case FL_DRAG:
			if (!draggingViewport)
				return Fl_Widget::handle(event);
			{
				float worldX, worldY;
				screenToWorld(Fl::event_x(), Fl::event_y(), worldX, worldY);
				Vector3D *target = editor->getCamera()->getTarget();
				editor->setCameraFromUI(
					dragStartTargetX + worldX - dragStartWorldX,
					dragStartTargetY + worldY - dragStartWorldY,
					target->z,
					editor->getCamera()->getDistance(),
					editor->getCamera()->getFOV());
			}
			return 1;

		case FL_RELEASE:
			if (draggingViewport)
			{
				draggingViewport = false;
				return 1;
			}
			break;
	}

	return Fl_Widget::handle(event);
}

void CameraMinimap::draw()
{
	fl_push_clip(x(), y(), w(), h());
	fl_color((Fl_Color)36);
	fl_rectf(x(), y(), w(), h());
	fl_color(FL_BLACK);
	fl_rect(x(), y(), w(), h());

	if (!editor)
	{
		fl_color(FL_BACKGROUND2_COLOR);
		fl_draw("no camera", x(), y(), w(), h(), FL_ALIGN_CENTER);
		fl_pop_clip();
		return;
	}

	float worldMinX, worldMinY, worldMaxX, worldMaxY, s, ox, oy;
	if (!calculateMap(worldMinX, worldMinY, worldMaxX, worldMaxY, s, ox, oy))
	{
		fl_pop_clip();
		return;
	}

	float camMinX, camMinY, camMaxX, camMaxY;
	editor->getCameraViewportWorldBounds(camMinX, camMinY, camMaxX, camMaxY);
	float camCenterX = (camMinX + camMaxX) * 0.5f;
	float camCenterY = (camMinY + camMaxY) * 0.5f;

	int outX = (int)(ox + (0.f - worldMinX) * s);
	int outY = (int)(oy + (0.f - worldMinY) * s);
	int outW = std::max(1, (int)(editor->getOutputWidth() * s));
	int outH = std::max(1, (int)(editor->getOutputHeight() * s));
	fl_color((Fl_Color)30);
	fl_rectf(outX, outY, outW, outH);
	fl_color(FL_DARK2);
	fl_rect(outX, outY, outW, outH);

	int camX = clamp_draw_coord(ox + (camMinX - worldMinX) * s);
	int camY = clamp_draw_coord(oy + (camMinY - worldMinY) * s);
	int camRight = clamp_draw_coord(ox + (camMaxX - worldMinX) * s);
	int camBottom = clamp_draw_coord(oy + (camMaxY - worldMinY) * s);
	int camW = std::max(1, camRight - camX);
	int camH = std::max(1, camBottom - camY);
	fl_color(FL_YELLOW);
	fl_rect(camX, camY, camW, camH);
	fl_line(camX, camY, camX + camW, camY + camH);
	fl_line(camX + camW, camY, camX, camY + camH);

	int targetX = (int)(ox + (camCenterX - worldMinX) * s);
	int targetY = (int)(oy + (camCenterY - worldMinY) * s);
	fl_line(targetX - 4, targetY, targetX + 4, targetY);
	fl_line(targetX, targetY - 4, targetX, targetY + 4);

	fl_pop_clip();
}
