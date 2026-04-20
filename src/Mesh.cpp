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

#include <stdio.h>
#include <iostream>
#include <algorithm>
#include <math.h>

#include "animata.h"
#include "animataUI.h"
#include "Primitives.h"
#include "Mesh.h"
#include "Subdiv.h"
#include "Transform.h"

#if defined(__APPLE__)
	#include <OPENGL/gl.h>
#else
	#include <GL/gl.h>
#endif

using namespace Animata;

struct TriangulationPoint
{
	int index;
	float x;
	float y;
};

struct AutoMeshPoint
{
	float x;
	float y;
};

static bool triangulationPointSortPredicate(const TriangulationPoint &a,
		const TriangulationPoint &b)
{
	if (a.x < b.x)
		return true;
	if (a.x > b.x)
		return false;
	if (a.y < b.y)
		return true;
	if (a.y > b.y)
		return false;
	return a.index < b.index;
}

static bool autoMeshPointSortPredicate(const AutoMeshPoint &a,
		const AutoMeshPoint &b)
{
	if (a.x < b.x)
		return true;
	if (a.x > b.x)
		return false;
	return a.y < b.y;
}

static float vertexDistanceSquared(Vertex *a, Vertex *b)
{
	float dx = a->coord.x - b->coord.x;
	float dy = a->coord.y - b->coord.y;
	return dx*dx + dy*dy;
}

static float pointSegmentDistanceSquared(float px, float py,
	float x0, float y0, float x1, float y1)
{
	float dx = x1 - x0;
	float dy = y1 - y0;
	float lengthSquared = dx*dx + dy*dy;
	if (lengthSquared <= 0.f)
	{
		float ox = px - x0;
		float oy = py - y0;
		return ox*ox + oy*oy;
	}

	float t = ((px - x0) * dx + (py - y0) * dy) / lengthSquared;
	if (t < 0.f)
		t = 0.f;
	else if (t > 1.f)
		t = 1.f;

	float x = x0 + t * dx;
	float y = y0 + t * dy;
	float ox = px - x;
	float oy = py - y;
	return ox*ox + oy*oy;
}

static bool edgeUsesVertices(MeshEdge *edge, Vertex *v0, Vertex *v1)
{
	return edge && (((edge->v[0] == v0) && (edge->v[1] == v1)) ||
		((edge->v[0] == v1) && (edge->v[1] == v0)));
}

static bool triangleWithinEdgeThreshold(Vertex *v0, Vertex *v1, Vertex *v2)
{
	if (!ui)
		return true;

	int threshold = ui->settings.triangulateAlphaThreshold;
	if (threshold <= 0)
		return true;

	float thresholdSquared = threshold * threshold;
	return vertexDistanceSquared(v0, v1) <= thresholdSquared &&
		vertexDistanceSquared(v1, v2) <= thresholdSquared &&
		vertexDistanceSquared(v2, v0) <= thresholdSquared;
}

static int triangulateAlphaThreshold(void)
{
	if (!ui)
		return 0;

	int threshold = ui->settings.triangulateAlphaThreshold;
	if (threshold < 0)
		return 0;
	if (threshold > 255)
		return 255;
	return threshold;
}

static float autoMeshHashNoise(int x, int y, int salt)
{
	unsigned int n = (unsigned int)x * 374761393u +
		(unsigned int)y * 668265263u + (unsigned int)salt * 2246822519u;
	n = (n ^ (n >> 13u)) * 1274126177u;
	n = n ^ (n >> 16u);
	return (float)(n & 0xffffu) / 65535.0f;
}

static bool autoMeshPointInside(Texture *texture, int x, int y, int threshold)
{
	return texture->getAlpha((float)x, (float)y) >= threshold;
}

static bool autoMeshMaskInside(const vector<unsigned char> &mask,
	int width, int height, int x, int y)
{
	if (x < 0 || x >= width || y < 0 || y >= height)
		return false;
	return mask[x + y * width] != 0;
}

static bool appendAutoMeshPoint(vector<AutoMeshPoint> &points,
	float x, float y, float minDistance)
{
	float minDistanceSquared = minDistance * minDistance;
	for (unsigned i = 0; i < points.size(); i++)
	{
		float dx = points[i].x - x;
		float dy = points[i].y - y;
		if (dx*dx + dy*dy < minDistanceSquared)
			return false;
	}

	AutoMeshPoint point;
	point.x = x;
	point.y = y;
	points.push_back(point);
	return true;
}

static void addAutoMeshHorizontalCrossings(const vector<unsigned char> &mask,
	int width, int height, vector<AutoMeshPoint> &points, int y,
	float minDistance)
{
	bool wasInside = false;
	for (int x = 0; x < width; x++)
	{
		bool inside = autoMeshMaskInside(mask, width, height, x, y);
		if (inside != wasInside)
			appendAutoMeshPoint(points, (float)x, (float)y, minDistance);
		wasInside = inside;
	}

	if (wasInside)
		appendAutoMeshPoint(points, (float)(width - 1), (float)y,
			minDistance);
}

static void addAutoMeshVerticalCrossings(const vector<unsigned char> &mask,
	int width, int height, vector<AutoMeshPoint> &points, int x,
	float minDistance)
{
	bool wasInside = false;
	for (int y = 0; y < height; y++)
	{
		bool inside = autoMeshMaskInside(mask, width, height, x, y);
		if (inside != wasInside)
			appendAutoMeshPoint(points, (float)x, (float)y, minDistance);
		wasInside = inside;
	}

	if (wasInside)
		appendAutoMeshPoint(points, (float)x, (float)(height - 1),
			minDistance);
}

static void buildAutoMeshMask(Texture *texture, int threshold,
	vector<unsigned char> &mask)
{
	int width = texture->width;
	int height = texture->height;
	mask.assign(width * height, 0);

	for (int y = 0; y < height; y++)
	{
		for (int x = 0; x < width; x++)
		{
			if (autoMeshPointInside(texture, x, y, threshold))
				mask[x + y * width] = 1;
		}
	}

	vector<int> stack;
	for (int x = 0; x < width; x++)
	{
		int top = x;
		int bottom = x + (height - 1) * width;
		if (mask[top] == 0)
		{
			mask[top] = 2;
			stack.push_back(top);
		}
		if (mask[bottom] == 0)
		{
			mask[bottom] = 2;
			stack.push_back(bottom);
		}
	}

	for (int y = 0; y < height; y++)
	{
		int left = y * width;
		int right = (width - 1) + y * width;
		if (mask[left] == 0)
		{
			mask[left] = 2;
			stack.push_back(left);
		}
		if (mask[right] == 0)
		{
			mask[right] = 2;
			stack.push_back(right);
		}
	}

	while (!stack.empty())
	{
		int index = stack.back();
		stack.pop_back();
		int x = index % width;
		int y = index / width;

		int neighbors[4][2] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}};
		for (int i = 0; i < 4; i++)
		{
			int nx = neighbors[i][0];
			int ny = neighbors[i][1];
			if (nx < 0 || nx >= width || ny < 0 || ny >= height)
				continue;

			int neighbor = nx + ny * width;
			if (mask[neighbor] == 0)
			{
				mask[neighbor] = 2;
				stack.push_back(neighbor);
			}
		}
	}

	for (unsigned i = 0; i < mask.size(); i++)
		mask[i] = mask[i] == 2 ? 0 : 1;
}

static int autoMeshDensity(void)
{
	int density = ui ? ui->settings.autoMeshDensity : 65;
	if (density < 1)
		return 1;
	if (density > 100)
		return 100;
	return density;
}

static float autoMeshSpacingForDensity(int density)
{
	float t = (float)(density - 1) / 99.0f;
	return 160.0f - t * 140.0f;
}

void MeshEdge::move(float dx, float dy)
{
	v[0]->coord.x += dx;
	v[0]->coord.y += dy;
	v[1]->coord.x += dx;
	v[1]->coord.y += dy;
}

/**
 * Creates a new default mesh without an attached texture.
 */
Mesh::Mesh()
{
	vertices = new vector<Vertex*>;
	edges = new vector<MeshEdge*>;
	faces = new vector<Face*>;

	attachedTexture = NULL;
	pVertex = NULL;
	pEdge = NULL;
	pFace = NULL;

	textureAlpha = 1.0f;
	triangulatePointIndices = NULL;
	autoMeshMaskX = 0.f;
	autoMeshMaskY = 0.f;
	autoMeshMaskScale = 1.f;
	autoMeshMaskWidth = 0;
	autoMeshMaskHeight = 0;
}

/**
 * Destroys the mesh and frees up all the memory allocated for it's vertices and faces.
 */
Mesh::~Mesh()
{
	if (vertices)
	{
		vector<Vertex *>::iterator v = vertices->begin();
		for (; v < vertices->end(); v++)
			delete *v;					// free vertices from memory
		vertices->clear();				// clear all vector elements
		delete vertices;
	}

	if (edges)
	{
		vector<MeshEdge *>::iterator e = edges->begin();
		for (; e < edges->end(); e++)
			delete *e;
		edges->clear();
		delete edges;
	}

	if (faces)
	{
		clearFaces();
		delete faces;
	}
}

/**
 * Creates new vertex at given position, and adds it to the mesh.
 * \param	x	\e x coordinate of the position
 * \param	y	\e y coordinate of the position
 * \retval Vertex* The newly created vertex.
 */
Vertex *Mesh::addVertex(float x, float y)
{
	Vector2D vector(x, y);
	Vertex *v = new Vertex(vector);
	vertices->push_back(v);
	return v;
}

/**
 * Creates a new edge based on the given vertices, and adds it to the mesh.
 * If there is already an edge between these vertices, or the vertices aren't
 * different, nothing happens.
 */
MeshEdge *Mesh::addEdge(Vertex *v0, Vertex *v1)
{
	if (!v0 || !v1 || v0 == v1)
		return NULL;

	for (unsigned i = 0; i < edges->size(); i++)
	{
		MeshEdge *edge = (*edges)[i];
		if (((edge->v[0] == v0) && (edge->v[1] == v1)) ||
			((edge->v[0] == v1) && (edge->v[1] == v0)))
		{
			return NULL;
		}
	}

	MeshEdge *edge = new MeshEdge(v0, v1);
	edges->push_back(edge);
	return edge;
}

/**
 * Creates a new face based on the given vertices, and adds it to the mesh.
 * If there is already a face in the same position, or the vertices aren't different, nothing happens.
 * If there is a texture attached to the mesh, texture coordinates will be added to the vertices also.
 * \param v0 First vertex of the face.
 * \param v1 Second vertex of the face.
 * \param v2 Third vertex of the face.
 */
void Mesh::addFace(Vertex *v0, Vertex *v1, Vertex *v2)
{
	// check if there are same vertices
	if (v0 == v1 || v1 == v2 || v2 == v0)
		return;
	// check if a previous face exists between these vertices
	for (unsigned i = 0; i < faces->size(); i++)
	{
		Face *face = (*faces)[i];
		if (((face->v[0] == v0) && (face->v[1] == v1) && (face->v[2] == v2)) ||
			((face->v[0] == v0) && (face->v[1] == v2) && (face->v[2] == v1)) ||
			((face->v[0] == v1) && (face->v[1] == v2) && (face->v[2] == v0)) ||
			((face->v[0] == v1) && (face->v[1] == v0) && (face->v[2] == v2)) ||
			((face->v[0] == v2) && (face->v[1] == v0) && (face->v[2] == v1)) ||
			((face->v[0] == v2) && (face->v[1] == v1) && (face->v[2] == v0)))
		{
			return;
		}
	}

	faces->push_back(new Face(v0, v1, v2));
	addEdge(v0, v1);
	addEdge(v1, v2);
	addEdge(v2, v0);

	/* if there's a texture attached add texture coordinates also */
	if (attachedTexture)
	{
		Face *face = faces->back();

		face->attachTexture(attachedTexture);
	}
}

/**
 * Deletes every face belonging to the mesh.
 */
void Mesh::clearFaces(void)
{
	vector<Face *>::iterator f = faces->begin();
	for (; f < faces->end(); f++)
		delete *f;				// free faces from memory
	faces->clear();				// clear all vector elements
}

void Mesh::clearGeometry(void)
{
	clearFaces();

	vector<MeshEdge *>::iterator e = edges->begin();
	for (; e < edges->end(); e++)
		delete *e;
	edges->clear();

	vector<Vertex *>::iterator v = vertices->begin();
	for (; v < vertices->end(); v++)
		delete *v;
	vertices->clear();

	pVertex = NULL;
	pEdge = NULL;
	pFace = NULL;
}

/**
 * Returns the number of selected vertices.
 * \retval int The number of selected vertices.
 */
int Mesh::getSelectedVerticesCount(void)
{
	int s = 0;
	for (unsigned i = 0; i < vertices->size(); i++)
	{
		if ((*vertices)[i]->selected)
			s++;
	}
	return s;
}

/**
 * Turns selected to true on the i.th vertex.
 * \param	i		The number of the vertex to select.
 * \param	type	Should be Selection::SELECT_VERTEX.
 */
void Mesh::select(unsigned i, int type)
{
	setSelection(i, type, true);
}

void Mesh::setSelection(unsigned i, int type, bool selected)
{
	switch(type)
	{
		case Selection::SELECT_VERTEX:
			if(i < vertices->size())
			{
				(*vertices)[i]->selected = selected;
			}
			break;
		case Selection::SELECT_EDGE:
			if(i < edges->size())
			{
				(*edges)[i]->selected = selected;
			}
			break;
		case Selection::SELECT_TRIANGLE:
			if(i < faces->size())
			{
				(*faces)[i]->selected = selected;
			}
			break;
	}
}

void Mesh::flipSelection(unsigned i, int type)
{
	switch(type)
	{
		case Selection::SELECT_VERTEX:
			if(i < vertices->size())
			{
				(*vertices)[i]->selected = !(*vertices)[i]->selected;
			}
			break;
		case Selection::SELECT_EDGE:
			if(i < edges->size())
			{
				(*edges)[i]->selected = !(*edges)[i]->selected;
			}
			break;
		case Selection::SELECT_TRIANGLE:
			if(i < faces->size())
			{
				(*faces)[i]->selected = !(*faces)[i]->selected;
			}
			break;
	}
}

/**
 * Turns selected to true on the i.th vertex if its in the given circle.
 * \param	i		The number of the vertex to select.
 * \param	type	Should be Selection::SELECT_VERTEX.
 * \param	xc		\e x coordinate of the circle's center.
 * \param	yc		\e y coordinate of the circle's center.
 * \param	r		Radius of the circle.
 */
void Mesh::circleSelect(unsigned i, int type, int xc, int yc, float r)
{
	switch (type)
	{
		case Selection::SELECT_VERTEX:
			if (i < vertices->size())
			{
				Vertex *v = (*vertices)[i];
				float dx = v->view.x - xc;
				float dy = v->view.y - yc;
				if (dx*dx + dy*dy <= r*r)
					v->selected = true;
			}
			break;
	}
}

void Mesh::triangulateSelected(void)
{
	int selectedCount = getSelectedVerticesCount();

	/* create an array of the selected points */
	Vector2D *points = new Vector2D[selectedCount + 3];
	triangulatePointIndices = new int[selectedCount + 3];
	vector<TriangulationPoint> triangulationPoints;

	int pCount = vertices->size();
	for (int i = 0; i < pCount; i++)
	{
		Vertex *v = (*vertices)[i];

		if (v->selected)
		{
			TriangulationPoint p;
			p.index = i;
			p.x = v->coord.x;
			p.y = v->coord.y;
			triangulationPoints.push_back(p);
		}
	}

	sort(triangulationPoints.begin(), triangulationPoints.end(),
			triangulationPointSortPredicate);

	for (int i = 0; i < selectedCount; i++)
	{
		points[i].x = triangulationPoints[i].x;
		points[i].y = triangulationPoints[i].y;
		triangulatePointIndices[i] = triangulationPoints[i].index;
	}

	/* delete faces of selected vertices */
	for (int s = 0; s < selectedCount; s++)
	{
		Vertex *v = (*vertices)[triangulatePointIndices[s]];
		for (int i = faces->size() - 1; i >= 0; i--)
		{
			Face *face = (*faces)[i];
			if ((face->v[0] == v) || (face->v[1] == v) || (face->v[2] == v))
			{
				vector<Face *>::iterator faceIter = faces->begin() + i;
				delete face;
				faces->erase(faceIter);
			}
		}
	}

	/* store number of old faces to sort only new ones */
	int oldFaceCount = faces->size();

	/* generate new faces */
	Subdivision *s = new Subdivision(selectedCount, points);

	for (int i = 0; i < selectedCount; i++)
	{
		s->insert_site(i);
	}
	s->get_faces(&Mesh::triangulateFaceProcSelected, this);
	s->kill();

	delete s;
	delete [] points;
	delete [] triangulatePointIndices;
	triangulatePointIndices = NULL;

	/* sort the new faces only */
	sortFaces(faces->begin() + oldFaceCount, faces->end());
}

void Mesh::triangulateAll(void)
{
	clearFaces();

	int pCount = vertices->size();
	if (pCount < 3)
		return;

	// make an array for pCount + 3 elements
	Vector2D *points = new Vector2D[pCount + 3];
	triangulatePointIndices = new int[pCount + 3];
	vector<TriangulationPoint> triangulationPoints;

	for (int i = 0; i < pCount; i++)
	{
		Vertex *v = (*vertices)[i];

		TriangulationPoint p;
		p.index = i;
		p.x = v->coord.x;
		p.y = v->coord.y;
		triangulationPoints.push_back(p);
	}

	sort(triangulationPoints.begin(), triangulationPoints.end(),
			triangulationPointSortPredicate);

	for (int i = 0; i < pCount; i++)
	{
		points[i].x = triangulationPoints[i].x;
		points[i].y = triangulationPoints[i].y;
		triangulatePointIndices[i] = triangulationPoints[i].index;
	}

	Subdivision *s = new Subdivision(pCount, points);

	for (int i = 0; i < pCount; i++)
	{
		s->insert_site(i);
	}
	s->get_faces(&Mesh::triangulateFaceProc, this);
	s->kill();

	delete s;
	delete [] points;
	delete [] triangulatePointIndices;
	triangulatePointIndices = NULL;

	sortFaces(); // sort all faces
}

/**
 * Triangulates vertices. Calculates triangulation for the selected vertices
 * or for all the vertices if no, or less then 3 vertices are selected.
 **/
void Mesh::triangulate(void)
{
	int p = getSelectedVerticesCount();
	if (p == 0)
		triangulateAll();
	else if (p >= 3)
		triangulateSelected();
}

bool Mesh::autoMesh(void)
{
	if (!attachedTexture)
		return false;

	Texture *texture = attachedTexture;
	int alphaThreshold = triangulateAlphaThreshold();
	if (alphaThreshold <= 0)
		alphaThreshold = 1;

	float scale = texture->getScale();
	if (scale <= 0.f)
		scale = 1.f;

	buildAutoMeshMask(texture, alphaThreshold, autoMeshMask);
	autoMeshMaskX = texture->x;
	autoMeshMaskY = texture->y;
	autoMeshMaskScale = scale;
	autoMeshMaskWidth = texture->width;
	autoMeshMaskHeight = texture->height;

	float spacingPixels = autoMeshSpacingForDensity(autoMeshDensity());

	int boundaryStep = (int)(spacingPixels * 0.5f);
	if (boundaryStep < 3)
		boundaryStep = 3;

	vector<AutoMeshPoint> points;
	float boundaryDistance = spacingPixels * 0.42f;
	float interiorDistance = spacingPixels * 0.72f;

	for (int y = 0; y < texture->height; y += boundaryStep)
		addAutoMeshHorizontalCrossings(autoMeshMask, texture->width,
			texture->height, points, y,
			boundaryDistance);
	if ((texture->height - 1) % boundaryStep != 0)
		addAutoMeshHorizontalCrossings(autoMeshMask, texture->width,
			texture->height, points, texture->height - 1, boundaryDistance);

	for (int x = 0; x < texture->width; x += boundaryStep)
		addAutoMeshVerticalCrossings(autoMeshMask, texture->width,
			texture->height, points, x,
			boundaryDistance);
	if ((texture->width - 1) % boundaryStep != 0)
		addAutoMeshVerticalCrossings(autoMeshMask, texture->width,
			texture->height, points, texture->width - 1, boundaryDistance);

	int cell = (int)spacingPixels;
	if (cell < 4)
		cell = 4;

	for (int y = 0, gy = 0; y < texture->height; y += cell, gy++)
	{
		for (int x = 0, gx = 0; x < texture->width; x += cell, gx++)
		{
			float jitterX = (autoMeshHashNoise(gx, gy, 17) - 0.5f) * 0.65f;
			float jitterY = (autoMeshHashNoise(gx, gy, 31) - 0.5f) * 0.65f;
			int px = x + (int)((0.5f + jitterX) * (float)cell);
			int py = y + (int)((0.5f + jitterY) * (float)cell);
			if (px < 0)
				px = 0;
			else if (px >= texture->width)
				px = texture->width - 1;
			if (py < 0)
				py = 0;
			else if (py >= texture->height)
				py = texture->height - 1;

			if (autoMeshMaskInside(autoMeshMask, texture->width,
				texture->height, px, py))
				appendAutoMeshPoint(points, (float)px, (float)py,
					interiorDistance);
		}
	}

	if (points.size() < 3)
	{
		autoMeshMask.clear();
		return false;
	}

	sort(points.begin(), points.end(), autoMeshPointSortPredicate);
	clearGeometry();
	for (unsigned i = 0; i < points.size(); i++)
	{
		float x = texture->x + points[i].x * scale;
		float y = texture->y + points[i].y * scale;
		addVertex(x, y);
	}

	Vector2D *subdivisionPoints = new Vector2D[points.size() + 3];
	for (unsigned i = 0; i < points.size(); i++)
	{
		subdivisionPoints[i].x = points[i].x;
		subdivisionPoints[i].y = points[i].y;
	}

	Subdivision *s = new Subdivision((int)points.size(), subdivisionPoints);
	for (unsigned i = 0; i < points.size(); i++)
		s->insert_site((int)i);
	s->get_faces(&Mesh::triangulateFaceProcAutoMesh, this);
	s->kill();

	delete s;
	delete [] subdivisionPoints;
	autoMeshMask.clear();

	sortFaces();
	clearSelection();
	return true;
}

bool Mesh::autoMeshMaskContains(float x, float y) const
{
	float tx = (x - autoMeshMaskX) / autoMeshMaskScale;
	float ty = (y - autoMeshMaskY) / autoMeshMaskScale;
	return autoMeshMaskInside(autoMeshMask, autoMeshMaskWidth,
		autoMeshMaskHeight, (int)floorf(tx), (int)floorf(ty));
}

void Mesh::triangulateFaceProcAutoMesh(int p0, int p1, int p2)
{
	Vertex *v0 = (*vertices)[p0];
	Vertex *v1 = (*vertices)[p1];
	Vertex *v2 = (*vertices)[p2];

	float cx = (v0->coord.x + v1->coord.x + v2->coord.x) / 3.0f;
	float cy = (v0->coord.y + v1->coord.y + v2->coord.y) / 3.0f;
	float m01x = (v0->coord.x + v1->coord.x) * 0.5f;
	float m01y = (v0->coord.y + v1->coord.y) * 0.5f;
	float m12x = (v1->coord.x + v2->coord.x) * 0.5f;
	float m12y = (v1->coord.y + v2->coord.y) * 0.5f;
	float m20x = (v2->coord.x + v0->coord.x) * 0.5f;
	float m20y = (v2->coord.y + v0->coord.y) * 0.5f;

	if (!autoMeshMaskContains(cx, cy) ||
		!autoMeshMaskContains(m01x, m01y) ||
		!autoMeshMaskContains(m12x, m12y) ||
		!autoMeshMaskContains(m20x, m20y))
	{
		return;
	}

	addFace(v0, v1, v2);
}

/**
 * Face callback procedure for triangulation called from the Subdivision
 * object.
 * \param p0 index of first triangle vertex
 * \param p1 index of second triangle vertex
 * \param p2 index of third triangle vertex
 **/
void Mesh::triangulateFaceProc(int p0, int p1, int p2)
{
	int i0 = triangulatePointIndices ? triangulatePointIndices[p0] : p0;
	int i1 = triangulatePointIndices ? triangulatePointIndices[p1] : p1;
	int i2 = triangulatePointIndices ? triangulatePointIndices[p2] : p2;
	Vertex *v0 = (*vertices)[i0];
	Vertex *v1 = (*vertices)[i1];
	Vertex *v2 = (*vertices)[i2];

	if (!triangleWithinEdgeThreshold(v0, v1, v2))
		return;

	if (attachedTexture)
	{
		// if triangle alpha is below the threshold reject the face
		Texture *t = attachedTexture;
		float scale = t->getScale();

		float t0x = t->width * ((v0->coord.x - t->x) / ((float)t->width * scale));
		float t0y = t->height * ((v0->coord.y - t->y) / ((float)t->height * scale));
		float t1x = t->width * ((v1->coord.x - t->x) / ((float)t->width * scale));
		float t1y = t->height * ((v1->coord.y - t->y) / ((float)t->height * scale));
		float t2x = t->width * ((v2->coord.x - t->x) / ((float)t->width * scale));
		float t2y = t->height * ((v2->coord.y - t->y) / ((float)t->height * scale));

		/*
		GLint viewport[4];
		glGetIntegerv(GL_VIEWPORT, viewport);

		float t0x = t->width * ((v0->coord.x - t->x) / ((float)t->width * scale));
		float t0y = t->height * ((viewport[3] -v0->coord.y - t->y) / ((float)t->height * scale));
		float t1x = t->width * ((v1->coord.x - t->x) / ((float)t->width * scale));
		float t1y = t->height * ((viewport[3] - v1->coord.y - t->y) / ((float)t->height * scale));
		float t2x = t->width * ((v2->coord.x - t->x) / ((float)t->width * scale));
		float t2y = t->height * ((viewport[3] - v2->coord.y - t->y) / ((float)t->height * scale));
		*/

		int alpha = attachedTexture->getTriangleAlpha(t0x, t0y,
				t1x, t1y, t2x, t2y, 4);
		if (alpha < triangulateAlphaThreshold())
			return;
	}

	addFace(v0, v1, v2);
}

/**
 * Face callback procedure for the triangulation of selected vertices called
 * from the Subdivision object.
 * \param p0 index of first triangle vertex from selected vertices
 * \param p1 index of second triangle vertex from selected vertices
 * \param p2 index of third triangle vertex from selected vertices
 **/
void Mesh::triangulateFaceProcSelected(int p0, int p1, int p2)
{
	/* translate selected point indices to original point indices */
	int i0 = triangulatePointIndices[p0];
	int i1 = triangulatePointIndices[p1];
	int i2 = triangulatePointIndices[p2];
	Vertex *v0 = (*vertices)[i0];
	Vertex *v1 = (*vertices)[i1];
	Vertex *v2 = (*vertices)[i2];

	if (!triangleWithinEdgeThreshold(v0, v1, v2))
		return;

	if (attachedTexture)
	{
		// if triangle alpha is below the threshold reject the face
		Texture *t = attachedTexture;
		float scale = t->getScale();

		float t0x = t->width * ((v0->coord.x - t->x) / ((float)t->width * scale));
		float t0y = t->height * ((v0->coord.y - t->y) / ((float)t->height * scale));
		float t1x = t->width * ((v1->coord.x - t->x) / ((float)t->width * scale));
		float t1y = t->height * ((v1->coord.y - t->y) / ((float)t->height * scale));
		float t2x = t->width * ((v2->coord.x - t->x) / ((float)t->width * scale));
		float t2y = t->height * ((v2->coord.y - t->y) / ((float)t->height * scale));

		/*
		GLint viewport[4];
		glGetIntegerv(GL_VIEWPORT, viewport);

		float t0x = t->width * ((v0->coord.x - t->x) / ((float)t->width * scale));
		float t0y = t->height * ((viewport[3] -v0->coord.y - t->y) / ((float)t->height * scale));
		float t1x = t->width * ((v1->coord.x - t->x) / ((float)t->width * scale));
		float t1y = t->height * ((viewport[3] - v1->coord.y - t->y) / ((float)t->height * scale));
		float t2x = t->width * ((v2->coord.x - t->x) / ((float)t->width * scale));
		float t2y = t->height * ((viewport[3] - v2->coord.y - t->y) / ((float)t->height * scale));
		*/

		int alpha = attachedTexture->getTriangleAlpha(t0x, t0y,
				t1x, t1y, t2x, t2y, 4);
		if (alpha < triangulateAlphaThreshold())
			return;
	}
	addFace(v0, v1, v2);
}

static bool triangleSortPredicate(Face *a, Face *b)
{
	Vector2D ac = a->center();
	Vector2D bc = b->center();

	if (ac.y < bc.y)
		return true;
	else if ((ac.y == bc.y) && (ac.x < ac.x))
		return true;
	else
		return false;
}

void Mesh::sortFaces(void)
{
	sort(faces->begin(), faces->end(), triangleSortPredicate);
}

void Mesh::sortFaces(vector<Face *>::iterator begin, vector<Face *>::iterator end)
{
	sort(begin, end, triangleSortPredicate);
}

/**
 * Finds the selected vertex.
 * \param ppv Pointer to the vertex pointer.
 * \return Returns a pointer and an iterator to it, or NULL if no vertex is found.
 */
vector<Vertex *>::iterator Mesh::getSelectedVertex(Vertex **ppv /* = NULL */)
{
	unsigned char hit = selector->getHitCount();
	SelectItem *selected = selector->getSelected();

	Vertex *selVertex = NULL;
	for (unsigned int i = 0; i < hit; i++)
	{
		if (selected->type == Selection::SELECT_VERTEX)
		{
			selVertex = (*vertices)[selected->name];
			break;
		}
		selected++;
	}

	if (selVertex && (ppv != NULL))
		*ppv = selVertex;

	return vertices->begin() + selected->name;
}

MeshEdge *Mesh::getFaceEdgeNear(Face *face, float x, float y,
	float radius) const
{
	if (!face)
		return NULL;

	float radiusSquared = radius * radius;
	MeshEdge *nearestEdge = NULL;
	float nearestDistance = radiusSquared;

	for (int side = 0; side < 3; side++)
	{
		Vertex *v0 = face->v[side];
		Vertex *v1 = face->v[(side + 1) % 3];
		float distance = pointSegmentDistanceSquared(x, y,
			v0->view.x, v0->view.y, v1->view.x, v1->view.y);
		if (distance > nearestDistance)
			continue;

		for (vector<MeshEdge *>::const_iterator i = edges->begin();
			i != edges->end(); ++i)
		{
			if (edgeUsesVertices(*i, v0, v1))
			{
				nearestDistance = distance;
				nearestEdge = *i;
				break;
			}
		}
	}

	return nearestEdge;
}

void Mesh::deleteFacesUsingEdge(MeshEdge *edge)
{
	if (!edge)
		return;

	for (int i = (int)faces->size() - 1; i >= 0; i--)
	{
		Face *face = (*faces)[i];
		bool usesEdge =
			(face->v[0] == edge->v[0] && face->v[1] == edge->v[1]) ||
			(face->v[1] == edge->v[0] && face->v[2] == edge->v[1]) ||
			(face->v[2] == edge->v[0] && face->v[0] == edge->v[1]) ||
			(face->v[0] == edge->v[1] && face->v[1] == edge->v[0]) ||
			(face->v[1] == edge->v[1] && face->v[2] == edge->v[0]) ||
			(face->v[2] == edge->v[1] && face->v[0] == edge->v[0]);

		if (usesEdge)
		{
			vector<Face *>::iterator faceIter = faces->begin() + i;
			delete face;
			faces->erase(faceIter);
		}
	}
}

/**
 * Deletes already selected vertices of the mesh.
 * If there are any faces belonging to this vertices, they gets also deleted.
 */
void Mesh::deleteSelectedVertex(void)
{
	vector<Vertex *>::iterator iter;
	Vertex *selVertex = NULL;

	iter = getSelectedVertex(&selVertex);

	if (selVertex == NULL) /* no vertex below the cursor */
		return;

	// checking vector elements backwards to be able to iterate and erase at
	// the same time
	for (int i = (int)faces->size() - 1; i >= 0; i--)
	{
		Face *face = (*faces)[i];

		if ((face->v[0] == selVertex) ||
			(face->v[1] == selVertex) ||
			(face->v[2] == selVertex))
		{
			vector<Face *>::iterator faceIter = faces->begin() + i;
			delete face;
			faces->erase(faceIter);
		}
	}

	for (int i = (int)edges->size() - 1; i >= 0; i--)
	{
		MeshEdge *edge = (*edges)[i];

		if ((edge->v[0] == selVertex) || (edge->v[1] == selVertex))
		{
			vector<MeshEdge *>::iterator edgeIter = edges->begin() + i;
			delete edge;
			edges->erase(edgeIter);
		}
	}

	//if (hit && selected->type == Selection::SELECT_VERTEX)
	{
		delete *iter;			// delete object
		vertices->erase(iter);	// remove it from the vector

		// current selection points to the next joint after the deleted one
		selector->clearSelection();
	}
}

void Mesh::deleteSelectedVertices(void)
{
	for (int i = (int)vertices->size() - 1; i >= 0; i--)
	{
		Vertex *selVertex = (*vertices)[i];
		if (!selVertex->selected)
			continue;

		for (int j = (int)faces->size() - 1; j >= 0; j--)
		{
			Face *face = (*faces)[j];
			if ((face->v[0] == selVertex) ||
				(face->v[1] == selVertex) ||
				(face->v[2] == selVertex))
			{
				vector<Face *>::iterator faceIter = faces->begin() + j;
				delete face;
				faces->erase(faceIter);
			}
		}

		for (int j = (int)edges->size() - 1; j >= 0; j--)
		{
			MeshEdge *edge = (*edges)[j];
			if ((edge->v[0] == selVertex) || (edge->v[1] == selVertex))
			{
				vector<MeshEdge *>::iterator edgeIter = edges->begin() + j;
				delete edge;
				edges->erase(edgeIter);
			}
		}

		vector<Vertex *>::iterator vertexIter = vertices->begin() + i;
		delete selVertex;
		vertices->erase(vertexIter);
	}

	selector->clearSelection();
}

void Mesh::deleteEdge(MeshEdge *e)
{
	if (!e)
		return;

	for (unsigned i = 0; i < edges->size(); i++)
	{
		MeshEdge *edge = (*edges)[i];
		if (edge == e)
		{
			deleteFacesUsingEdge(edge);
			vector<MeshEdge *>::iterator edgeIter = edges->begin() + i;
			delete edge;
			edges->erase(edgeIter);
			selector->clearSelection();
			break;
		}
	}
}

void Mesh::deleteSelectedEdges(void)
{
	for (int i = (int)edges->size() - 1; i >= 0; i--)
	{
		MeshEdge *edge = (*edges)[i];
		if (edge->selected)
		{
			deleteFacesUsingEdge(edge);
			vector<MeshEdge *>::iterator edgeIter = edges->begin() + i;
			delete edge;
			edges->erase(edgeIter);
		}
	}

	selector->clearSelection();
}

void Mesh::deleteSelectedFaces(void)
{
	for (int i = (int)faces->size() - 1; i >= 0; i--)
	{
		Face *face = (*faces)[i];
		if (face->selected)
		{
			vector<Face *>::iterator faceIter = faces->begin() + i;
			delete face;
			faces->erase(faceIter);
		}
	}

	selector->clearSelection();
}

void Mesh::deleteSelectedItems(void)
{
	deleteSelectedFaces();
	deleteSelectedEdges();
	deleteSelectedVertices();
}

/**
 * Removes the given face from the mesh.
 * \param	f	A pointer to the face to remove.
 */
void Mesh::deleteSelectedFace(Face *f)
{
	/* delete the face */
	vector<Face *>::iterator iter = faces->begin();
	for (unsigned i = 0; i < faces->size(); i++)
	{
		Face *face = (*faces)[i];
		if (face == f)
		{
			vector<Face *>::iterator faceIter = faces->begin() + i;
			delete face;
			faces->erase(faceIter);
			break;
		}
	}
	/* clear selection, because it contains a non-existing object */
	selector->clearSelection();
}

/**
 * Attaches a texture to the mesh.
 * Texture coordinates of the face's vertices gets also calculated.
 * \param	t	Texture to attach.
 */
void Mesh::attachTexture(Texture *t)
{
	attachedTexture = t;

	for (unsigned int i = 0; i < faces->size(); i++)
	{
		(*faces)[i]->attachTexture(attachedTexture);
	}
}

/**
 * Moves the already selected vertices by a given distance.
 * Also returns the number of moved vertices.
 * \param	dx	Distance in the \e x coordinate.
 * \param	dy	Distance in the \e y coordinate.
 * \retval	int	Number of the moved vertices.
 */
int Mesh::moveSelectedVertices(float dx, float dy)
{
	int movedVertices = 0;

	for (unsigned i = 0; i < vertices->size(); i++)
	{
		Vertex *v = (*vertices)[i];

		if (v->selected)
		{
			v->coord.x += dx;
			v->coord.y += dy;
			movedVertices++;
		}
	}

	/* return the number of vertices moved */
	return movedVertices;
}

int Mesh::moveSelectedEdges(float dx, float dy)
{
	int movedVertices = 0;
	vector<Vertex *> moved;

	for (unsigned i = 0; i < edges->size(); i++)
	{
		MeshEdge *edge = (*edges)[i];

		if (edge->selected)
		{
			for (unsigned j = 0; j < 2; j++)
			{
				Vertex *v = edge->v[j];
				if (find(moved.begin(), moved.end(), v) != moved.end())
					continue;

				v->coord.x += dx;
				v->coord.y += dy;
				moved.push_back(v);
				movedVertices++;
			}
		}
	}

	return movedVertices;
}

/**
 * Returns every selected vertex of the mesh in a newly allocated std::vector.
 * \retval	std::vector<Vertex *>	Vector of the selected vertices.
 */
vector<Vertex *> *Mesh::getSelectedVertices()
{
	vector<Vertex *> *selectedVertices = new vector<Vertex *>;

	for (unsigned i = 0; i < vertices->size(); i++)
	{
		Vertex *v = (*vertices)[i];

		if (v->selected)
		{
			selectedVertices->push_back(v);
		}
	}

	return selectedVertices;
}

/**
 * Sets the view coordinates of the vertices of this mesh.
 * Setting the transformation matrices by Transform::setMatrices() is neccesary before calling this,
 * because Transform::project() is used for non visible primitives. If any coordinate's value is Selection::OUT_OF_SCREEN,
 * Transform::project() tries to calculate the vertex's screen coordinate.
 * \param	coords	An array which holds the screen coordinates of the vertices. Three elements in a row will represent a vertex's
					screen coordinate. First one is the vertex's number, second and third is the \e x and \e y screen coordinate.
 * \param	size	Size of the \c coords array.
 **/
void Mesh::setVertexViewCoords(float *coords, unsigned int size)
{
	for(unsigned i = 0; i < size; i+=3)
	{
		unsigned n = (unsigned)coords[i];
		Vertex *v = (*vertices)[n];

		// vertex is out of screen lets do projection here
		if(i + 1 < size && coords[i + 1] == Selection::OUT_OF_SCREEN)
		{
			Vector3D view = Transform::project(v->coord.x, v->coord.y, 0);

			v->view.x = view.x;
			v->view.y = view.y;
		}
		else
		{
			v->view.x = coords[i + 1];
			v->view.y = coords[i + 2];
		}
	}
}

/**
 * Turns every vertex's selected flag to false.
 */
void Mesh::clearSelection(void)
{
	for (unsigned i = 0; i < vertices->size(); i++)
	{
		(*vertices)[i]->selected = false;
	}

	for (unsigned i = 0; i < edges->size(); i++)
	{
		(*edges)[i]->selected = false;
	}

	for (unsigned i = 0; i < faces->size(); i++)
	{
		(*faces)[i]->selected = false;
	}
}

/**
 * Draws the mesh.
 * Vertices, faces and faces with textures attached to the mesh get drawn
 * based on the actual AnimataSettings::display_elements.
 *
 * There are four drawing modes at this time, which can be combined by
 * bitwise or.
 *	- RENDER_FEEDBACK\n
 *		Only draws a point to every vertex of the mesh, to get their exact
 *		position that can be used to set their screen coordinates.
 *	- RENDER_WIREFRAME\n
 *		Draws vertex and face outlines.
 *	- RENDER_TEXTURE\n
 *		Draws textured faces if there is a texture attached to the mesh.
 *	- RENDER_OUTPUT\n
 *		Indicates that the drawing happens in the output window, there is no
 *		need for mouseOver for the primitives.
 *
 * \param	mode	In which mode to draw the mesh.
 * \param	active	Flag represents whether the mesh is on the active Layer.
 */
void Mesh::draw(int mode, int active)
{
	unsigned hit = 0;
	SelectItem *selected = NULL;

	if(selector->getPickLayer() && selector->getPickLayer()->getMesh() == this)
	{
		hit = selector->getHitCount();
		selected = selector->getSelected();
	}

	// select the first vertex from the selection buffer
	pVertex = NULL;
	pEdge = NULL;
	pFace = NULL;
	for (unsigned int i = 0; i < hit; i++)
	{
		if (selected->type == Selection::SELECT_VERTEX &&
			((ui->settings.mode == ANIMATA_MODE_MESH_SELECT) ||
			 (ui->settings.mode == ANIMATA_MODE_MESH_DELETE) ||
			 (ui->settings.mode == ANIMATA_MODE_CREATE_VERTEX) ||
			 (ui->settings.mode == ANIMATA_MODE_CREATE_EDGE) ||
			 (ui->settings.mode == ANIMATA_MODE_ATTACH_VERTICES) ||
			 (ui->settings.mode == ANIMATA_MODE_CREATE_TRIANGLE)))
		{
			// vertices are preferred to faces if they overlap
			pVertex = (*vertices)[selected->name];
			pEdge = NULL;
			pFace = NULL;
			break;
		}
		else
		if (selected->type == Selection::SELECT_EDGE &&
			((ui->settings.mode == ANIMATA_MODE_MESH_SELECT) ||
			 (ui->settings.mode == ANIMATA_MODE_MESH_DELETE)))
		{
			pEdge = (*edges)[selected->name];
			pFace = NULL;
		}
		else
		if (selected->type == Selection::SELECT_TRIANGLE &&
			((ui->settings.mode == ANIMATA_MODE_MESH_SELECT) ||
			 (ui->settings.mode == ANIMATA_MODE_MESH_DELETE)))
		{
			if (!pEdge)
				pFace = (*faces)[selected->name];
		}

		selected++;
	}

	if (attachedTexture && (mode & RENDER_TEXTURE) &&
		((!(mode & RENDER_OUTPUT) && ui->settings.display_elements & DISPLAY_EDITOR_TEXTURE) ||
		((mode & RENDER_OUTPUT) && ui->settings.display_elements & DISPLAY_OUTPUT_TEXTURE)))
	{
		glColor3f(1.f, 1.f, 1.f);
		glEnable(GL_TEXTURE_2D);
		glBindTexture(GL_TEXTURE_2D, attachedTexture->getGlResource());

		for (unsigned int i = 0; i < faces->size(); i++)
		{
			Face *face = (*faces)[i];

			glColor4f(1.f, 1.f, 1.f, textureAlpha);
			glBegin(GL_TRIANGLES);
				glTexCoord2f(face->v[0]->texCoord.x, face->v[0]->texCoord.y);
				glVertex2f(face->v[0]->view.x, face->v[0]->view.y);
				glTexCoord2f(face->v[1]->texCoord.x, face->v[1]->texCoord.y);
				glVertex2f(face->v[1]->view.x, face->v[1]->view.y);
				glTexCoord2f(face->v[2]->texCoord.x, face->v[2]->texCoord.y);
				glVertex2f(face->v[2]->view.x, face->v[2]->view.y);
			glEnd();
			glColor3f(1.f, 1.f, 1.f);
		}

		glDisable(GL_TEXTURE_2D);
	}

	if ((mode & RENDER_WIREFRAME) &&
		((!(mode & RENDER_OUTPUT) && ui->settings.display_elements & DISPLAY_EDITOR_TRIANGLE) ||
		((mode & RENDER_OUTPUT) && ui->settings.display_elements & DISPLAY_OUTPUT_TRIANGLE)))
	{
		glLoadName(Selection::SELECT_TRIANGLE);	// type of the primitive
		glPushName(0);							// id of the primitive

		for (unsigned int i = 0; i < faces->size(); i++)
		{
			Face *face = (*faces)[i];

			glLoadName(i);

			if(mode & RENDER_OUTPUT)
				Primitives::drawFace(face);
			else
				Primitives::drawFace(face, face == pFace, active);
		}
		glPopName();
	}

	if ((mode & RENDER_WIREFRAME) &&
		((!(mode & RENDER_OUTPUT) && ui->settings.display_elements & DISPLAY_EDITOR_TRIANGLE) ||
		((mode & RENDER_OUTPUT) && ui->settings.display_elements & DISPLAY_OUTPUT_TRIANGLE)))
	{
		glLoadName(Selection::SELECT_EDGE);
		glPushName(0);

		for (unsigned int i = 0; i < edges->size(); i++)
		{
			MeshEdge *edge = (*edges)[i];

			glLoadName(i);

			if(mode & RENDER_OUTPUT)
				Primitives::drawMeshEdge(edge);
			else
				Primitives::drawMeshEdge(edge, edge == pEdge, active);
		}
		glPopName();
	}

	if(mode & RENDER_FEEDBACK)
	{
		for(unsigned int i = 0; i < vertices->size(); i++)
		{
			Vertex *vertex = (*vertices)[i];

			glPassThrough(i);
			glBegin(GL_POINTS);
				glVertex2f(vertex->coord.x, vertex->coord.y);
			glEnd();
		}
	}
	else if ((mode & RENDER_WIREFRAME) &&
			 ((!(mode & RENDER_OUTPUT) && ui->settings.display_elements & DISPLAY_EDITOR_VERTEX) ||
			 ((mode & RENDER_OUTPUT) && ui->settings.display_elements & DISPLAY_OUTPUT_VERTEX)))
	{
		glLoadName(Selection::SELECT_VERTEX);	// type of the primitive
		glPushName(0);							// id of the primitive

		for(unsigned int i = 0; i < vertices->size(); i++)
		{
			Vertex *vertex = (*vertices)[i];

			glLoadName(i);

			if(mode & RENDER_OUTPUT)
				vertex->draw(false);
			else
				vertex->draw(vertex == pVertex, active);
		}

		glPopName();
	}

}
