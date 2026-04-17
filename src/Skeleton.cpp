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

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "animata.h"
#include "animataUI.h"
#include "Primitives.h"
#include "Skeleton.h"
#include "Transform.h"

using namespace Animata;

namespace
{
float pointSegmentDistanceSq(Vertex *v, Bone *b)
{
	float x = v->coord.x;
	float y = v->coord.y;
	float x0 = b->j0->x;
	float y0 = b->j0->y;
	float x1 = b->j1->x;
	float y1 = b->j1->y;
	float dx = x1 - x0;
	float dy = y1 - y0;
	float lenSq = dx * dx + dy * dy;
	float t = 0.0f;
	if (lenSq > FLT_EPSILON)
	{
		t = ((x - x0) * dx + (y - y0) * dy) / lenSq;
		if (t < 0.0f)
			t = 0.0f;
		else if (t > 1.0f)
			t = 1.0f;
	}

	float px = x0 + dx * t;
	float py = y0 + dy * t;
	float vx = x - px;
	float vy = y - py;
	return vx * vx + vy * vy;
}
}

/**
 * Creates a skeleton with no joints and bones.
 **/
Skeleton::Skeleton()
{
	joints = new vector<Joint*>;
	pJoint = NULL;

	bones = new vector<Bone *>;
	pBone = NULL;
}

/**
 * Destroys the skeleton and frees allocated memory.
 **/
Skeleton::~Skeleton()
{
	if (joints)
	{
		vector<Joint *>::iterator j = joints->begin();
		for (; j < joints->end(); j++)
			delete *j;	/* free joints from memory */
		joints->clear(); /* clear all vector elements */
		delete joints;
	}

	if (bones)
	{
		vector<Bone *>::iterator b = bones->begin();
		for (; b < bones->end(); b++)
			delete *b;	/* free bones from memory */
		bones->clear(); /* clear all vector elements */
		delete bones;
	}
}

/**
 * Adds a new joint to the skeleton.
 * \param x x-coordinate of the joint
 * \param y y-coordinate of the joint
 * \return pointer to the new joint
 **/
Joint *Skeleton::addJoint(float x, float y)
{
	Joint *j = new Joint(x, y);
	joints->push_back(j);

	/* add to vector of all joints */
	if (ui) // FIXME: ui should not be NULL!
		ui->editorBox->addToAllJoints(j);
	return j;
}

/**
 * Creates a new bone.
 * \param j0 pointer to one joint
 * \param j1 pointer to the other joint
 * \return pointer to the new bone
 **/
Bone *Skeleton::addBone(Joint *j0, Joint *j1)
{
	if (j0 == j1)
		return NULL;

	/* check if a previous bone exists between these two joints */
	for (unsigned i = 0; i < bones->size(); i++)
	{
		Bone *bone = (*bones)[i];
		if (((bone->j0 == j0) && (bone->j1 == j1)) ||
			((bone->j0 == j1) && (bone->j1 == j0)))
		{
			return NULL;
		}
	}

	/* make a new bone */
	Bone *b = new Bone(j0, j1);
	bones->push_back(b);

	/* add to vector of all bones */
	if (ui) // FIXME: ui should not be NULL!
		ui->editorBox->addToAllBones(b);
	return b;
}

bool Skeleton::jointNameExists(const char *name, Joint *ignore) const
{
	if (!name || !*name)
		return false;

	vector<Joint *> *searchJoints = joints;
	if (ui && ui->editorBox && ui->editorBox->getAllJoints())
		searchJoints = ui->editorBox->getAllJoints();

	for (unsigned i = 0; i < searchJoints->size(); i++)
	{
		Joint *joint = (*searchJoints)[i];
		if (joint && joint != ignore && strcmp(joint->getName(), name) == 0)
			return true;
	}

	return false;
}

void Skeleton::assignDefaultOSCJointName(Joint *joint)
{
	if (!joint || joint->getName()[0] != 0)
		return;

	char name[16];
	for (int i = 1; i < 1000000; i++)
	{
		if (i < 100)
			snprintf(name, sizeof(name), "j%02d", i);
		else
			snprintf(name, sizeof(name), "j%d", i);

		if (!jointNameExists(name, joint))
		{
			joint->setName(name);
			return;
		}
	}
}

/**
 * Moves selected joints.
 * \param dx x distance to move by
 * \param dy y distance to move by
 * \return number of joints moved
 **/
int Skeleton::moveSelectedJoints(float dx, float dy)
{
	int movedJoints = 0;

	for (unsigned i = 0; i < joints->size(); i++)
	{
		Joint *j = (*joints)[i];

		if (j->selected)
		{
			j->drag(dx, dy);
			movedJoints++;
		}
	}
	/* return the number of joints moved */
	return movedJoints;
}

/**
 * Called when the dragging of selected joints has ended.
 **/
void Skeleton::endMoveSelectedJoints(void)
{
	for (unsigned i = 0; i < joints->size(); i++)
		(*joints)[i]->dragged = false;
}

/**
 * Moves selected bones.
 * \param dx x distance to move by
 * \param dy y distance to move by
 * \return number of bones moved
 **/
int Skeleton::moveSelectedBones(float dx, float dy)
{
	int movedBones = 0;

	/* timeStamp to prevent joints moved twice if they belong to
	 * multiple bones */
	static int timeStamp = 0;

	for (unsigned i = 0; i < bones->size(); i++)
	{
		Bone *b = (*bones)[i];

		if (b->selected)
		{
			b->drag(dx, dy, timeStamp);
			movedBones++;
		}
	}

	timeStamp++;
	/* return the number of bones moved */
	return movedBones;
}

/**
 * Called when the dragging of selected bones has ended.
 **/
void Skeleton::endMoveSelectedBones(void)
{
	for (unsigned i = 0; i < bones->size(); i++)
		(*bones)[i]->release();
}

/**
 * Sets the parameters of the selected joint.
 * \param prefParam parameter to set
 * \param value parameter value cast to (void *)
 **/
void Skeleton::setSelectedJointParameters(enum ANIMATA_PREFERENCES prefParam, void *value)
{
	for (unsigned i = 0; i < joints->size(); i++)
	{
		Joint *j = (*joints)[i];

		if (j->selected)
		{
			switch (prefParam)
			{
				case PREFS_JOINT_NAME:
					j->setName(*((const char **)value));
					break;
				case PREFS_JOINT_X:
					j->x = *((float *)value);
					break;
				case PREFS_JOINT_Y:
					j->y = *((float *)value);
					break;
				case PREFS_JOINT_FIXED:
					j->fixed = *((int *)value);
					break;
				case PREFS_JOINT_OSC:
					{
						int osc = *((int *)value);
						j->osc = osc;
						// add or remove the joint from the vector of joints
						// needed to be sent via OSC
						if (osc)
						{
							assignDefaultOSCJointName(j);
							ui->editorBox->addToOSCJoints(j);
						}
						else
						{
							ui->editorBox->deleteFromOSCJoints(j);
						}
						break;
					}
				default:
					break;
			}
		}
	}
}

/**
 * Sets the parameters of the selected bone.
 * \param str set name if it is not NULL
 * \param s set stiffness if it is bigger than zero
 * \param lm set length multiplier if it bigger or equal to zero
 * \param aRad set vertex attachment radius if it is not FLT_MAX
 * \param falloff set falloff if it is not FLT_MAX
 **/
void Skeleton::setSelectedBoneParameters(const char *str, float s, float lm, float aRad,
		float falloff)
{
	for (unsigned i = 0; i < bones->size(); i++)
	{
		Bone *b = (*bones)[i];

		if (b->selected)
		{
			if (s > FLT_EPSILON)
				b->damp = s;
			if (str)
				b->setName(str);
			if (lm >= 0)
				b->setLengthMult(lm);
			if (aRad < FLT_MAX)
				b->setRadiusMult(aRad);
			if (falloff < FLT_MAX)
			{
				b->setFalloff(falloff); // set new falloff value
				// calculate new weights of attached vertices
				// FIXME: should be calculated when the attach
				// button is pressed
				b->recalculateWeights();
			}
		}
	}
}

/**
 * Sets minimum bone length multiplier of selected bones.
 * \param p multiplier value
 **/
void Skeleton::setSelectedBoneLengthMultMin(float p)
{
	for (unsigned i = 0; i < bones->size(); i++)
	{
		Bone *b = (*bones)[i];

		if (b->selected)
		{
			b->setLengthMultMin(p);
		}
	}
}

/**
 * Sets maximum bone length multiplier of selected bones.
 * \param p multiplier value
 **/
void Skeleton::setSelectedBoneLengthMultMax(float p)
{
	for (unsigned i = 0; i < bones->size(); i++)
	{
		Bone *b = (*bones)[i];

		if (b->selected)
		{
			b->setLengthMultMax(p);
		}
	}
}

/**
 * Sets tempo of selected bones.
 * \param p tempo
 **/
void Skeleton::setSelectedBoneTempo(float p)
{
	for (unsigned i = 0; i < bones->size(); i++)
	{
		Bone *b = (*bones)[i];

		if (b->selected)
		{
			b->setTempo(p);
		}
	}
}

/**
 * Deletes the selected joint.
 **/
void Skeleton::deleteSelectedJoint(void)
{
	unsigned char hit = selector->getHitCount();
	SelectItem *selected = selector->getSelected();

	/* select the joint from the selection buffer */
	Joint *selJoint = NULL;
	for (unsigned int i = 0; i < hit; i++)
	{
		if (selected->type == Selection::SELECT_JOINT)
		{
			selJoint = (*joints)[selected->name];
			break;
		}
		selected++;
	}

	if (selJoint == NULL) /* no joint below the cursor */
		return;

	/* if the selected joint is part of a bone, delete it -
	 * checking vector elements backwards to be able to iterate and erase
	 * at the same time */
	for (int i = bones->size() - 1; i >= 0; i--)
	{
		Bone *bone = (*bones)[i];
		if ((bone->j0 == selJoint) ||
			(bone->j1 == selJoint))
		{
			vector<Bone *>::iterator boneIter = bones->begin() + i;
			delete bone;
			bones->erase(boneIter);
		}
	}

	/* delete the joint */
	vector<Joint *>::iterator iter = joints->begin() + selected->name;
	/* delete the joint from vector of all joints */
	if (ui) // FIXME: ui should not be NULL
		ui->editorBox->deleteFromAllJoints(*iter);
	delete *iter; /* delete object */
	joints->erase(iter); /* remove it from the vector */
	/* current selection points to the next joint after the deleted one */
	selector->clearSelection();
}

/**
 * Deletes the selected bone.
 **/
void Skeleton::deleteSelectedBone(void)
{
	unsigned hit = selector->getHitCount();
	SelectItem *selected = selector->getSelected();

	/* select the bone from the selection buffer */
	Bone *selBone = NULL;
	for (unsigned int i = 0; i < hit; i++)
	{
		if (selected->type == Selection::SELECT_BONE)
		{
			selBone = (*bones)[selected->name];
			break;
		}
		selected++;
	}

	if (selBone == NULL) /* no bone below the cursor */
		return;

	/* delete the bone and references to it*/
	vector<Bone *>::iterator iter = bones->begin() + selected->name;
	/* delete the bone from vector of all bones */
	if (ui) // FIXME: ui should not be NULL
		ui->editorBox->deleteFromAllBones(*iter);
	delete *iter; /* delete object */
	bones->erase(iter); /* remove it from the vector */
	/* clear selection, because it contains a non-existing object */
	selector->clearSelection();

}

/**
 * Clears the selection of bones and joints.
 **/
void Skeleton::clearSelection(void)
{
	for (unsigned i = 0; i < joints->size(); i++)
	{
		(*joints)[i]->selected = false;
	}

	for (unsigned i = 0; i < bones->size(); i++)
	{
		(*bones)[i]->selected = false;
	}
}

/**
 * Attaches vertices to the selected bone.
 * \param verts pointer to the vertices vector holding the vertices to
 * be attached
 **/
void Skeleton::attachVertices(vector<Vertex *> *verts)
{
	Bone *selectedBone = NULL;

	int s = 0;
	for (unsigned i = 0; i < bones->size(); i++)
	{
		if ((*bones)[i]->selected)
		{
			selectedBone = (*bones)[i];
			s++;
		}
	}

	if (s == 1)
	{
		selectedBone->attachVertices(verts);
		delete verts;
	}
}

/**
 * Attaches selected vertices to their nearest selected or selected-joint bone.
 * \param verts pointer to the vertices vector holding the vertices to attach
 * \retval int Number of vertices assigned to a bone.
 **/
int Skeleton::autoWeightVertices(vector<Vertex *> *verts)
{
	if (!verts || verts->empty())
		return 0;

	vector<Bone *> candidateBones;
	for (unsigned i = 0; i < bones->size(); i++)
	{
		Bone *b = (*bones)[i];
		if (b->selected)
			candidateBones.push_back(b);
	}

	if (candidateBones.empty())
	{
		for (unsigned i = 0; i < bones->size(); i++)
		{
			Bone *b = (*bones)[i];
			if (b->j0->selected && b->j1->selected)
				candidateBones.push_back(b);
		}
	}

	if (candidateBones.empty())
	{
		for (unsigned i = 0; i < bones->size(); i++)
		{
			Bone *b = (*bones)[i];
			if (b->j0->selected || b->j1->selected)
				candidateBones.push_back(b);
		}
	}

	if (candidateBones.empty())
		return 0;

	for (unsigned i = 0; i < candidateBones.size(); i++)
	{
		for (unsigned j = 0; j < verts->size(); j++)
		{
			Vertex *v = (*verts)[j];
			if (v && v->selected)
				candidateBones[i]->disattachVertex(v);
		}
	}

	vector<vector<Vertex *> > verticesByBone(candidateBones.size());
	int assignedCount = 0;
	for (unsigned i = 0; i < verts->size(); i++)
	{
		Vertex *v = (*verts)[i];
		if (!v || !v->selected)
			continue;

		float bestDistSq = FLT_MAX;
		int bestBoneIndex = -1;
		for (unsigned j = 0; j < candidateBones.size(); j++)
		{
			float distSq = pointSegmentDistanceSq(v, candidateBones[j]);
			if (distSq < bestDistSq)
			{
				bestDistSq = distSq;
				bestBoneIndex = (int)j;
			}
		}

		if (bestBoneIndex >= 0)
		{
			verticesByBone[bestBoneIndex].push_back(v);
			assignedCount++;
		}
	}

	for (unsigned i = 0; i < candidateBones.size(); i++)
	{
		if (!verticesByBone[i].empty())
			candidateBones[i]->attachVertices(&verticesByBone[i]);
	}

	return assignedCount;
}

/**
 * Select vertices in bone range
 * if there are no attached vertices use circle selection
 * otherwise select attached vertices
 * \param mesh pointer to mesh
 **/
void Skeleton::selectVerticesInRange(Mesh *mesh)
{
	mesh->clearSelection();
	for (unsigned i = 0; i < bones->size(); i++)
	{
		Bone *b = (*bones)[i];

		/* select vertices in selection circle only if there are no vertices
		 * attached */
		if (b->selected)
		{
			if (b->getAttachedVerticesCount() == 0)
			{
				// selection happens in screen coordinate system, just like the drawSelectionBox in animata.cpp
				// so get the view radius as in Bone.draw()
				Vector2D v = b->getCenter();
				// float r = b->getRadius();
				float r = b->getViewRadius();
				selector->doCircleSelect(mesh, Selection::SELECT_VERTEX,
						(int)v.x, (int)v.y, (int)r);
			}
			else
			{
				b->selectAttachedVertices();
			}
		}
	}
}

/**
 * Disattaches vertices from bone.
 **/
void Skeleton::disattachVertices(void)
{
	for (unsigned i = 0; i < bones->size(); i++)
	{
		Bone *b = (*bones)[i];
		if (b->selected)
		{
			float *dsts, *weights, *ca, *sa;
			vector<Vertex *> *attachedVertices =
				b->getAttachedVertices(&dsts, &weights, &ca, &sa);
			vector<Vertex *> verticesToDetach;

			for (unsigned j = 0; j < attachedVertices->size(); j++)
			{
				Vertex *v = (*attachedVertices)[j];
				if (v->selected)
					verticesToDetach.push_back(v);
			}

			for (unsigned j = 0; j < verticesToDetach.size(); j++)
				b->disattachVertex(verticesToDetach[j]);
		}
	}
}

/**
 * Disattaches the given vertex.
 * \param v pointer to vertex
 **/
void Skeleton::disattachSelectedVertex(Vertex *v)
{
	if (v == NULL) /* no vertex below the cursor */
		return;

	for (unsigned i = 0; i < bones->size(); i++)
	{
		(*bones)[i]->disattachVertex(v);
	}
}

/**
 * Sets the view coordinates of the joints of this skeleton.
 * Setting the transformation matrices by Transform::setMatrices() is neccesary before calling this,
 * because Transform::project() is used for non visible primitives.
 **/
void Skeleton::setJointViewCoords(float *coords, unsigned int size)
{
	for(unsigned i = 0; i < size; i+=3)
	{
		unsigned n = (unsigned)coords[i];
		Joint *j = (*joints)[n];

		// joint is out of screen lets do projection here
		if(i + 1 < size && coords[i + 1] == Selection::OUT_OF_SCREEN)
		{
			Vector3D view = Transform::project(j->x, j->y, 0);

			j->vx = view.x;
			j->vy = view.y;
		}
		else
		{
			j->vx = coords[i + 1];
			j->vy = coords[i + 2];
		}
	}
}

/**
 * Draws the skeleton.
 * \param mode bitmask of RENDER_WIREFRAME, RENDER_FEEDBACK or RENDER_OUTPUT, determines
 *		how the primitives are drawn.
 * \param active active state
 **/
void Skeleton::draw(int mode, int active)
{
	unsigned hit = 0;
	SelectItem *selected = NULL;

	if(selector->getPickLayer() && selector->getPickLayer()->getSkeleton() == this)
	{
		hit = selector->getHitCount();
		selected = selector->getSelected();
	}

	// select objects from the selection buffer
	pJoint = NULL;
	pBone = NULL;
	for (unsigned int i = 0; i < hit; i++)
	{
		if (selected->type == Selection::SELECT_JOINT &&
			((ui->settings.mode == ANIMATA_MODE_CREATE_JOINT) ||
			 (ui->settings.mode == ANIMATA_MODE_SKELETON_SELECT) ||
			 (ui->settings.mode == ANIMATA_MODE_SKELETON_DELETE) ||
			 (ui->settings.mode == ANIMATA_MODE_CREATE_BONE)))
		{
			/* joints are prefered to bones if they overlap */
			pJoint = (*joints)[selected->name];
			pBone = NULL;
			break;
		}
		else
		if (selected->type == Selection::SELECT_BONE &&
				(ui->settings.mode != ANIMATA_MODE_CREATE_BONE))
		{
			pBone = (*bones)[selected->name];
		}

		selected++;
	}

	if ((mode & RENDER_WIREFRAME) &&
		((!(mode & RENDER_OUTPUT) && ui->settings.display_elements & DISPLAY_EDITOR_BONE) ||
		((mode & RENDER_OUTPUT) && ui->settings.display_elements & DISPLAY_OUTPUT_BONE)))
	{
		glLoadName(Selection::SELECT_BONE);	/* type of primitive */
		glPushName(0);						/* id of primitive */

		for (unsigned i = 0; i < bones->size(); i++)
		{
			Bone *bone = (*bones)[i];

			glLoadName(i);

			if(mode & RENDER_OUTPUT)
				bone->draw(false);
			else
				bone->draw(bone == pBone, active);
		}

		glPopName();
	}

	if(mode & RENDER_FEEDBACK)
	{
		for (unsigned i = 0; i < joints->size(); i++)
		{
			Joint *joint = (*joints)[i];

			glPassThrough(i);
			glBegin(GL_POINTS);
				glVertex2f(joint->x, joint->y);
			glEnd();
		}
	}
	else if ((mode & RENDER_WIREFRAME) &&
			 ((!(mode & RENDER_OUTPUT) && ui->settings.display_elements & DISPLAY_EDITOR_JOINT) ||
			 ((mode & RENDER_OUTPUT) && ui->settings.display_elements & DISPLAY_OUTPUT_JOINT)))
	{
		glLoadName(Selection::SELECT_JOINT);	/* type of primitive */
		glPushName(0);							/* id of primitive */

		for (unsigned i = 0; i < joints->size(); i++)
		{
			Joint *joint = (*joints)[i];

			glLoadName(i);

			if(mode & RENDER_OUTPUT)
				joint->draw(false);
			else
				joint->draw(joint == pJoint, active);
		}

		glPopName();
	}
}

/**
 * Selects skeleton primitives.
 * \param i primitive index
 * \param type primitive type (Selection::SELECT_JOINT)
 **/
void Skeleton::select(unsigned i, int type)
{
	setSelection(i, type, true);
}

void Skeleton::setSelection(unsigned i, int type, bool selected)
{
	switch (type)
	{
		case Selection::SELECT_JOINT:
			if (i < joints->size())
			{
				(*joints)[i]->selected = selected;
			}
			break;
		case Selection::SELECT_BONE:
			if (i < bones->size())
			{
				(*bones)[i]->selected = selected;
			}
			break;
	}
}

void Skeleton::flipSelection(unsigned i, int type)
{
	switch (type)
	{
		case Selection::SELECT_JOINT:
			if (i < joints->size())
			{
				(*joints)[i]->selected = !(*joints)[i]->selected;
			}
			break;
		case Selection::SELECT_BONE:
			if (i < bones->size())
			{
				(*bones)[i]->selected = !(*bones)[i]->selected;
			}
			break;
	}
}

/**
 * Not implemented.
 **/
void Skeleton::circleSelect(unsigned i, int type, int xc, int yc, float r)
{
}

/**
 * Runs the simulation on joints and bones
 * \param times number of times to run the simulation
 **/
void Skeleton::simulate(int times /* = 1 */)
{
	for (int t = 0; t < times; t++)
	{
		for (unsigned i = 0; i < joints->size(); i++)
		{
			((*joints)[i])->simulate();
		}
		for (unsigned i = 0; i < bones->size(); i++)
		{
			((*bones)[i])->simulate();
			((*bones)[i])->translateVertices();
		}
	}
}
