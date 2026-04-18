/*
 Animata

 Copyright (C) 2007 Peter Nemeth, Gabor Papp, Bence Samu
 Kitchen Budapest, <http://animata.kibu.hu/>

 This file is part of Animata.
*/

#ifndef __CAMERAMINIMAP_H__
#define __CAMERAMINIMAP_H__

#include <FL/Fl_Widget.H>

namespace Animata
{

class AnimataWindow;

class CameraMinimap : public Fl_Widget
{
	private:
		AnimataWindow *editor;

		bool calculateMap(float &worldMinX, float &worldMinY,
			float &worldMaxX, float &worldMaxY, float &scale,
			float &originX, float &originY) const;

	public:
		CameraMinimap(int x, int y, int w, int h, const char *label = 0);

		void setEditor(AnimataWindow *window);
		void draw();
};

} /* namespace Animata */

#endif
