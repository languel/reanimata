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

	int mapX = (int)ox;
	int mapY = (int)oy;
	int mapW = std::max(1, (int)((worldMaxX - worldMinX) * s));
	int mapH = std::max(1, (int)((worldMaxY - worldMinY) * s));

	float camMinX, camMinY, camMaxX, camMaxY;
	editor->getCameraViewportWorldBounds(camMinX, camMinY, camMaxX, camMaxY);
	float camCenterX = (camMinX + camMaxX) * 0.5f;
	float camCenterY = (camMinY + camMaxY) * 0.5f;

	fl_color((Fl_Color)30);
	fl_rectf(mapX, mapY, mapW, mapH);
	fl_color(FL_DARK2);
	fl_rect(mapX, mapY, mapW, mapH);

	float visibleMinX = std::max(camMinX, worldMinX);
	float visibleMinY = std::max(camMinY, worldMinY);
	float visibleMaxX = std::min(camMaxX, worldMaxX);
	float visibleMaxY = std::min(camMaxY, worldMaxY);

	if (visibleMaxX > visibleMinX && visibleMaxY > visibleMinY)
	{
		int camX = clamp_draw_coord(ox + (visibleMinX - worldMinX) * s);
		int camY = clamp_draw_coord(oy + (visibleMinY - worldMinY) * s);
		int camRight = clamp_draw_coord(ox + (visibleMaxX - worldMinX) * s);
		int camBottom = clamp_draw_coord(oy + (visibleMaxY - worldMinY) * s);
		int camW = std::max(1, camRight - camX);
		int camH = std::max(1, camBottom - camY);
		fl_color(FL_YELLOW);
		fl_rect(camX, camY, camW, camH);
	}

	int targetX = (int)(ox + (camCenterX - worldMinX) * s);
	int targetY = (int)(oy + (camCenterY - worldMinY) * s);
	if (targetX >= mapX && targetX <= mapX + mapW &&
		targetY >= mapY && targetY <= mapY + mapH)
	{
		fl_line(targetX - 4, targetY, targetX + 4, targetY);
		fl_line(targetX, targetY - 4, targetX, targetY + 4);
	}

	fl_pop_clip();
}
