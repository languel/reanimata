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

#include <math.h>
#include <float.h>
#include <stdio.h>
#include <unistd.h>
#include <algorithm>
#include <filesystem>
#include <iterator>
#include <map>
#include <set>
#include <system_error>

#include "animata.h"
#include "animataUI.h"
#include "Transform.h"

AnimataUI *ui;

using namespace Animata;

namespace Animata
{
	Selection *selector;
}

namespace
{

void set_int_input_value(Fl_Int_Input *input, int value)
{
	if (!input)
		return;

	char buffer[32];
	snprintf(buffer, sizeof(buffer), "%d", value);
	input->value(buffer);
}

bool is_safe_relative_asset_path(const std::filesystem::path &path)
{
	if (path.empty() || path.is_absolute())
		return false;

	for (std::filesystem::path::const_iterator part = path.begin();
		part != path.end(); ++part)
	{
		if (*part == "..")
			return false;
	}

	return true;
}

}

AnimataSettings::AnimataSettings()
{
	mode = prevMode = ANIMATA_MODE_NONE;
	fps = 30;

	playSimulation = 1;
	iteration = 40;

	gravity = 0;
	gravityForce = 1;
	gravityX = 0;
	gravityY = 1;

	triangulateAlphaThreshold = 100;
	autoMeshDensity = 65;
	syphonEnabled = 0;
}

/**
 * Creates the application window.
 * \param x x-position of window
 * \param y y-position of window
 * \param w window width
 * \param h window height
 * \param l pointer to label string
 **/
AnimataWindow::AnimataWindow(int x, int y, int w, int h, const char* l) :
	Fl_Gl_Window(x, y, w, h, l)
{
	pthread_mutexattr_t mutexAttr;

	camera = new Camera();

	selector = new Selection();
	textureManager = new TextureManager();

	rootLayer = NULL; // FIXME: this is replaced by the vector of root layers

	allLayers = NULL;
	allBones = NULL;
	allJoints = NULL;
	oscJoints = NULL;

	pthread_mutexattr_init(&mutexAttr);
	pthread_mutexattr_settype(&mutexAttr, PTHREAD_MUTEX_RECURSIVE);
	pthread_mutex_init(&mutex, &mutexAttr);
	pthread_mutexattr_destroy(&mutexAttr);

	io = new IO();

	oscListener = new OSCListener();
	oscSender = new OSCSender(OSC_HOST);

	outputWidth = 1920;
	outputHeight = 1080;
	transparentBackground = 0;
	for (int i = 0; i < CAMERA_PRESET_COUNT; i++)
		cameraPresets[i] = CameraDocumentState();
	clipboardType = CLIPBOARD_NONE;
	historyTransactionActive = false;
	historyTransactionDepth = 0;
	restoringSnapshot = false;
	mouseHistoryTransactionActive = false;
	simulationResetPoseCaptured = false;
	lastPlaySimulationState = false;
	filename[0] = 0;
}

/**
 * Starts up animatawindow.
 * this method has to be called right after instantiation
 **/
void AnimataWindow::startup(void)
{
	/* the calls here require a valid AnimataUI pointer, *ui, so they cannot
	 * be in the constructor */
	oscListener->start();
	oscSender->start();
	newScene();
}

AnimataWindow::~AnimataWindow()
{
	delete oscListener;
	delete oscSender;

	cleanup();

	pthread_mutex_destroy(&mutex);

	delete selector;

	delete textureManager;
	delete io;

	delete camera;
}

void AnimataWindow::cleanup(void)
{
	lock();
	if (!allLayers)
	{
		unlock();
		return;
	}
	clearSceneData();
	filename[0] = 0; // empty filename
	unlock();
}

void AnimataWindow::clearSceneData(void)
{
	selector->cancelPickLayer();

	if (ui)
		ui->clearLayerTree();

	if (rootLayer)
	{
		delete rootLayer;
		rootLayer = NULL;
	}

	if (allLayers)
	{
		delete allLayers;
		allLayers = NULL;
	}

	if (allBones)
	{
		delete allBones;
		allBones = NULL;
	}

	if (allJoints)
	{
		delete allJoints;
		allJoints = NULL;
	}

	if (oscJoints)
	{
		delete oscJoints;
		oscJoints = NULL;
	}

	pointedVertex = pointedPrevVertex = pointedPrevPrevVertex = NULL;
	pointedEdge = NULL;
	pointedFace = NULL;
	pointedJoint = pointedPrevJoint = NULL;
	pointedBone = NULL;
	selectedTexture = NULL;
	cLayer = NULL;
	cMesh = NULL;
	cSkeleton = NULL;
	cMatrix = NULL;

	dragging = false;
	selectionDragging = false;
	selectionDragToggle = false;
	simulationResetPose = LayerPoseState();
	simulationResetPoseCaptured = false;
	lastPlaySimulationState = false;
}

void AnimataWindow::ensureSceneCollections(void)
{
	if (!allLayers)
		allLayers = new vector<Layer *>;
	if (!allBones)
		allBones = new vector<Bone *>;
	if (!allJoints)
		allJoints = new vector<Joint *>;
	if (!oscJoints)
		oscJoints = new vector<Joint *>;
}

void AnimataWindow::syncOutputUI(void)
{
	if (!ui)
		return;

	if (ui->outputWidthInput)
		set_int_input_value(ui->outputWidthInput, outputWidth);
	if (ui->outputHeightInput)
		set_int_input_value(ui->outputHeightInput, outputHeight);
	if (ui->output_transparent_background)
		ui->output_transparent_background->value(transparentBackground);
}

CameraDocumentState AnimataWindow::captureCameraState(void) const
{
	CameraDocumentState state;
	Vector3D *target = camera->getTarget();
	state.saved = 1;
	state.targetX = target->x;
	state.targetY = target->y;
	state.targetZ = target->z;
	state.distance = camera->getDistance();
	state.fov = camera->getFOV();
	return state;
}

void AnimataWindow::applyCameraState(const CameraDocumentState &state)
{
	if (!state.saved)
		return;

	float distance = state.distance;
	float fov = state.fov;
	if (distance < 1.f)
		distance = 1.f;
	if (fov < 1.f)
		fov = 1.f;
	if (fov > 179.f)
		fov = 179.f;

	Vector3D target(state.targetX, state.targetY, state.targetZ);
	camera->setTarget(&target);
	camera->setDistance(distance);
	camera->setFOV(fov);
	syncPlaybackCamera();
}

void AnimataWindow::syncPlaybackCamera(void)
{
	if (!ui || !ui->playback)
		return;

	ui->playback->getCamera()->setTarget(camera->getTarget());
	ui->playback->getCamera()->setDistance(camera->getDistance());
	ui->playback->getCamera()->setFOV(camera->getFOV());
}

void AnimataWindow::syncCameraUI(void)
{
	if (!ui)
		return;

	ui->syncCameraControls();
}

void AnimataWindow::refreshSceneUI(void)
{
	if (!rootLayer || !ui)
		return;

	ui->refreshLayerTree(rootLayer);
	ui->selectLayerNode(cLayer ? cLayer : rootLayer);
	setLayerUIPrefs(cLayer ? cLayer : rootLayer);
	syncOutputUI();
	syncCameraUI();
}

void AnimataWindow::centerCameraOnOutput(void)
{
	Vector3D target(outputWidth * 0.5f, outputHeight * 0.5f,
		camera->getTarget()->z);
	camera->setTarget(&target);
	syncPlaybackCamera();
	syncCameraUI();
	redraw();
}

void AnimataWindow::centerCameraOnScene(void)
{
	float minX, minY, maxX, maxY;
	getWorldBounds(minX, minY, maxX, maxY);

	Vector3D target(
		minX + (maxX - minX) * 0.5f,
		minY + (maxY - minY) * 0.5f,
		camera->getTarget()->z);
	camera->setTarget(&target);
	syncPlaybackCamera();
	syncCameraUI();
	redraw();
	if (ui && ui->playback)
		ui->playback->redraw();
}

void AnimataWindow::resetCamera(void)
{
	camera->setDistance(150.f);
	camera->setFOV(90.f);
	camera->setAspect(outputWidth, outputHeight);

	float minX, minY, maxX, maxY;
	if (getWorldBounds(minX, minY, maxX, maxY))
	{
		frameBounds(minX, minY, maxX, maxY);
		return;
	}

	Vector3D target(outputWidth * 0.5f, outputHeight * 0.5f, 0.f);
	camera->setTarget(&target);
	syncPlaybackCamera();
	syncCameraUI();
	redraw();
	if (ui && ui->playback)
		ui->playback->redraw();
}

void AnimataWindow::frameBounds(float minX, float minY, float maxX, float maxY)
{
	float width = maxX - minX;
	float height = maxY - minY;
	if (width < 1.f)
		width = 1.f;
	if (height < 1.f)
		height = 1.f;

	const float margin = 1.12f;
	width *= margin;
	height *= margin;

	float aspect = outputHeight > 0 ?
		(float)outputWidth / (float)outputHeight : 1.f;
	if (aspect <= 0.f)
		aspect = 1.f;

	float frameHeight = std::max(height, width / aspect);
	float fov = camera->getFOV();
	if (fov < 1.f)
		fov = 1.f;
	if (fov > 179.f)
		fov = 179.f;

	float fovRadians = (float)M_PI * fov / 180.f;
	float planeDistance = frameHeight / (2.f * tanf(fovRadians * 0.5f));
	if (planeDistance < 1.f)
		planeDistance = 1.f;

	Vector3D target(
		minX + (maxX - minX) * 0.5f,
		minY + (maxY - minY) * 0.5f,
		camera->getDistance() - planeDistance);
	camera->setTarget(&target);
	syncPlaybackCamera();
	syncCameraUI();
	redraw();
	if (ui && ui->playback)
		ui->playback->redraw();
}

void AnimataWindow::frameAll(void)
{
	float minX, minY, maxX, maxY;
	getWorldBounds(minX, minY, maxX, maxY);
	frameBounds(minX, minY, maxX, maxY);
}

void AnimataWindow::frameSelected(void)
{
	float minX, minY, maxX, maxY;
	if (getSelectionBounds(minX, minY, maxX, maxY))
		frameBounds(minX, minY, maxX, maxY);
	else
		frameAll();
}

void AnimataWindow::frameLegacySceneCamera(void)
{
	camera->setDistance(150.f);
	camera->setAspect(outputWidth, outputHeight);
	frameAll();
}

void AnimataWindow::setCameraFromUI(float targetX, float targetY, float targetZ,
	float distance, float fov)
{
	if (distance < 1.f)
		distance = 1.f;
	if (fov < 1.f)
		fov = 1.f;
	if (fov > 179.f)
		fov = 179.f;

	Vector3D target(targetX, targetY, targetZ);
	camera->setTarget(&target);
	camera->setDistance(distance);
	camera->setFOV(fov);
	syncPlaybackCamera();
	syncCameraUI();
	redraw();
	if (ui && ui->playback)
		ui->playback->redraw();
}

void AnimataWindow::captureCameraPreset(int slot)
{
	if (slot < 0 || slot >= CAMERA_PRESET_COUNT)
		return;

	beginHistoryGesture();
	cameraPresets[slot] = captureCameraState();
	endHistoryGesture();
	syncCameraUI();
}

void AnimataWindow::recallCameraPreset(int slot)
{
	if (slot < 0 || slot >= CAMERA_PRESET_COUNT || !cameraPresets[slot].saved)
		return;

	applyCameraState(cameraPresets[slot]);
	syncCameraUI();
	redraw();
	if (ui && ui->playback)
		ui->playback->redraw();
}

bool AnimataWindow::isCameraPresetSet(int slot) const
{
	return slot >= 0 && slot < CAMERA_PRESET_COUNT && cameraPresets[slot].saved;
}

void AnimataWindow::expandBounds(WorldBounds &bounds, float x, float y)
{
	if (!bounds.valid)
	{
		bounds.minX = bounds.maxX = x;
		bounds.minY = bounds.maxY = y;
		bounds.valid = true;
		return;
	}

	bounds.minX = std::min(bounds.minX, x);
	bounds.minY = std::min(bounds.minY, y);
	bounds.maxX = std::max(bounds.maxX, x);
	bounds.maxY = std::max(bounds.maxY, y);
}

void AnimataWindow::expandLayerBounds(WorldBounds &bounds, Layer *layer)
{
	if (!layer)
		return;

	Matrix *matrix = layer->getTransformationMatrix();
	Mesh *mesh = layer->getMesh();
	vector<Vertex *> *vertices = mesh->getVertices();
	for (vector<Vertex *>::iterator v = vertices->begin(); v < vertices->end(); v++)
	{
		float x = (*v)->coord.x;
		float y = (*v)->coord.y;
		expandBounds(bounds,
			matrix->f[0] * x + matrix->f[4] * y + matrix->f[12],
			matrix->f[1] * x + matrix->f[5] * y + matrix->f[13]);
	}

	Texture *texture = mesh->getAttachedTexture();
	if (texture)
	{
		float sx = texture->getWidth() * texture->getScale();
		float sy = texture->getHeight() * texture->getScale();
		float corners[4][2] = {
			{ texture->x, texture->y },
			{ texture->x + sx, texture->y },
			{ texture->x + sx, texture->y + sy },
			{ texture->x, texture->y + sy }
		};

		for (int i = 0; i < 4; i++)
		{
			float x = corners[i][0];
			float y = corners[i][1];
			expandBounds(bounds,
				matrix->f[0] * x + matrix->f[4] * y + matrix->f[12],
				matrix->f[1] * x + matrix->f[5] * y + matrix->f[13]);
		}
	}

	Skeleton *skeleton = layer->getSkeleton();
	vector<Joint *> *joints = skeleton->getJoints();
	for (vector<Joint *>::iterator j = joints->begin(); j < joints->end(); j++)
	{
		float x = (*j)->x;
		float y = (*j)->y;
		expandBounds(bounds,
			matrix->f[0] * x + matrix->f[4] * y + matrix->f[12],
			matrix->f[1] * x + matrix->f[5] * y + matrix->f[13]);
	}
}

void AnimataWindow::expandLayerSelectionBounds(WorldBounds &bounds, Layer *layer)
{
	if (!layer)
		return;

	Matrix *matrix = layer->getTransformationMatrix();
	Mesh *mesh = layer->getMesh();
	vector<Vertex *> *vertices = mesh->getVertices();
	for (vector<Vertex *>::iterator v = vertices->begin(); v < vertices->end(); v++)
	{
		if (!(*v)->selected)
			continue;

		float x = (*v)->coord.x;
		float y = (*v)->coord.y;
		expandBounds(bounds,
			matrix->f[0] * x + matrix->f[4] * y + matrix->f[12],
			matrix->f[1] * x + matrix->f[5] * y + matrix->f[13]);
	}

	vector<MeshEdge *> *edges = mesh->getEdges();
	for (vector<MeshEdge *>::iterator e = edges->begin(); e < edges->end(); e++)
	{
		if (!(*e)->selected)
			continue;
		for (int i = 0; i < 2; i++)
		{
			float x = (*e)->v[i]->coord.x;
			float y = (*e)->v[i]->coord.y;
			expandBounds(bounds,
				matrix->f[0] * x + matrix->f[4] * y + matrix->f[12],
				matrix->f[1] * x + matrix->f[5] * y + matrix->f[13]);
		}
	}

	vector<Face *> *faces = mesh->getFaces();
	for (vector<Face *>::iterator f = faces->begin(); f < faces->end(); f++)
	{
		if (!(*f)->selected)
			continue;
		for (int i = 0; i < 3; i++)
		{
			float x = (*f)->v[i]->coord.x;
			float y = (*f)->v[i]->coord.y;
			expandBounds(bounds,
				matrix->f[0] * x + matrix->f[4] * y + matrix->f[12],
				matrix->f[1] * x + matrix->f[5] * y + matrix->f[13]);
		}
	}

	Texture *texture = mesh->getAttachedTexture();
	if (texture && texture == selectedTexture)
	{
		float sx = texture->getWidth() * texture->getScale();
		float sy = texture->getHeight() * texture->getScale();
		float corners[4][2] = {
			{ texture->x, texture->y },
			{ texture->x + sx, texture->y },
			{ texture->x + sx, texture->y + sy },
			{ texture->x, texture->y + sy }
		};
		for (int i = 0; i < 4; i++)
		{
			float x = corners[i][0];
			float y = corners[i][1];
			expandBounds(bounds,
				matrix->f[0] * x + matrix->f[4] * y + matrix->f[12],
				matrix->f[1] * x + matrix->f[5] * y + matrix->f[13]);
		}
	}

	Skeleton *skeleton = layer->getSkeleton();
	vector<Joint *> *joints = skeleton->getJoints();
	for (vector<Joint *>::iterator j = joints->begin(); j < joints->end(); j++)
	{
		if (!(*j)->selected)
			continue;
		float x = (*j)->x;
		float y = (*j)->y;
		expandBounds(bounds,
			matrix->f[0] * x + matrix->f[4] * y + matrix->f[12],
			matrix->f[1] * x + matrix->f[5] * y + matrix->f[13]);
	}

	vector<Bone *> *bones = skeleton->getBones();
	for (vector<Bone *>::iterator b = bones->begin(); b < bones->end(); b++)
	{
		if (!(*b)->selected)
			continue;
		Joint *boneJoints[2] = { (*b)->j0, (*b)->j1 };
		for (int i = 0; i < 2; i++)
		{
			float x = boneJoints[i]->x;
			float y = boneJoints[i]->y;
			expandBounds(bounds,
				matrix->f[0] * x + matrix->f[4] * y + matrix->f[12],
				matrix->f[1] * x + matrix->f[5] * y + matrix->f[13]);
		}
	}
}

bool AnimataWindow::getSelectionBounds(float &minX, float &minY,
	float &maxX, float &maxY)
{
	WorldBounds bounds;
	bounds.valid = false;

	lock();
	if (rootLayer)
		rootLayer->calcTransformationMatrix();
	if (allLayers)
	{
		vector<Layer *>::iterator l = allLayers->begin();
		for (; l < allLayers->end(); l++)
			expandLayerSelectionBounds(bounds, *l);
	}
	unlock();

	if (!bounds.valid)
		return false;

	minX = bounds.minX;
	minY = bounds.minY;
	maxX = bounds.maxX;
	maxY = bounds.maxY;
	return true;
}

bool AnimataWindow::getWorldBounds(float &minX, float &minY,
	float &maxX, float &maxY)
{
	WorldBounds bounds;
	bounds.valid = false;

	lock();
	if (rootLayer)
		rootLayer->calcTransformationMatrix();
	if (allLayers)
	{
		vector<Layer *>::iterator l = allLayers->begin();
		for (; l < allLayers->end(); l++)
			expandLayerBounds(bounds, *l);
	}
	unlock();

	if (!bounds.valid)
	{
		minX = 0.f;
		minY = 0.f;
		maxX = outputWidth;
		maxY = outputHeight;
		return false;
	}

	minX = bounds.minX;
	minY = bounds.minY;
	maxX = bounds.maxX;
	maxY = bounds.maxY;
	return true;
}

void AnimataWindow::getCameraViewportWorldBounds(float &minX, float &minY,
	float &maxX, float &maxY) const
{
	Vector3D *target = camera->getTarget();
	float distance = camera->getDistance();
	float fov = camera->getFOV();
	float aspect = outputHeight > 0 ? (float)outputWidth / (float)outputHeight : 1.f;

	float scenePlaneDistance = distance - target->z;
	if (scenePlaneDistance < 1.f)
		scenePlaneDistance = 1.f;
	if (fov < 1.f)
		fov = 1.f;

	float heightAtTarget = 2.f * scenePlaneDistance * tanf((float)M_PI * fov / 360.f);
	float widthAtTarget = heightAtTarget * aspect;
	if (heightAtTarget <= 0.f || widthAtTarget <= 0.f)
	{
		widthAtTarget = outputWidth;
		heightAtTarget = outputHeight;
	}

	minX = target->x - widthAtTarget * 0.5f;
	maxX = target->x + widthAtTarget * 0.5f;
	minY = target->y - heightAtTarget * 0.5f;
	maxY = target->y + heightAtTarget * 0.5f;
}

void AnimataWindow::clearSceneSelection(void)
{
	if (!allLayers)
		return;

	vector<Layer *>::iterator l = allLayers->begin();
	for (; l < allLayers->end(); l++)
	{
		(*l)->getMesh()->clearSelection();
		(*l)->getSkeleton()->clearSelection();
	}
}

void AnimataWindow::cancelCurrentAction(void)
{
	if (pointedJoint)
		pointedJoint->dragged = false;
	if (pointedPrevJoint)
		pointedPrevJoint->dragged = false;

	pointedVertex = pointedPrevVertex = pointedPrevPrevVertex = NULL;
	pointedEdge = NULL;
	pointedFace = NULL;
	pointedJoint = pointedPrevJoint = NULL;
	pointedBone = NULL;
	selectedTexture = NULL;

	dragging = false;
	selectionDragging = false;
	selectionDragToggle = false;

	clearSceneSelection();
	selector->clearSelection();

	if (mouseHistoryTransactionActive)
	{
		endHistoryGesture();
		mouseHistoryTransactionActive = false;
	}

	redraw();
}

void AnimataWindow::toggleSimulation(void)
{
	ui->settings.playSimulation = ui->settings.playSimulation ? 0 : 1;
	if (ui->playSimulationToggle)
		ui->playSimulationToggle->value(ui->settings.playSimulation);
	redraw();
}

void AnimataWindow::captureSimulationResetPoseIfNeeded(void)
{
	if (!rootLayer || simulationResetPoseCaptured)
		return;

	rootLayer->capturePoseState(simulationResetPose, true);
	simulationResetPoseCaptured = true;
}

void AnimataWindow::resetSimulation(void)
{
	if (!rootLayer)
		return;

	beginHistoryGesture();

	if (simulationResetPoseCaptured)
		rootLayer->restorePoseState(simulationResetPose, true);
	else
		rootLayer->capturePoseState(simulationResetPose, true);

	ui->settings.playSimulation = 0;
	if (ui->playSimulationToggle)
		ui->playSimulationToggle->value(0);
	lastPlaySimulationState = false;
	simulationResetPoseCaptured = false;
	simulationResetPose = LayerPoseState();

	endHistoryGesture();
	redraw();
}

void AnimataWindow::setCurrentLayerResetPose(void)
{
	if (!cLayer)
		return;

	cLayer->setResetPose();
	redraw();
}

void AnimataWindow::resetCurrentLayerPose(void)
{
	if (!cLayer || !cLayer->hasResetPose())
		return;

	beginHistoryGesture();
	cLayer->resetToStoredPose();
	endHistoryGesture();
	redraw();
}

void AnimataWindow::toggleOutputFullscreen(void)
{
	if (!ui || !ui->playback)
		return;

	ui->playback->setFullscreenEnabled(!ui->playback->isFullscreenEnabled());
}

void AnimataWindow::deleteSelectedElements(void)
{
	beginHistoryGesture();

	if (!pointedEdge && pointedFace)
	{
		pointedEdge = cMesh->getFaceEdgeNear(pointedFace, mouseX,
			h() - mouseY, 8.f);
		if (pointedEdge)
			pointedFace = NULL;
	}

	bool hasSelectedElement = false;
	vector<Vertex *> *vertices = cMesh->getVertices();
	for (vector<Vertex *>::iterator i = vertices->begin();
		i != vertices->end(); ++i)
	{
		if ((*i)->selected)
		{
			hasSelectedElement = true;
			break;
		}
	}

	vector<MeshEdge *> *edges = cMesh->getEdges();
	for (vector<MeshEdge *>::iterator i = edges->begin();
		!hasSelectedElement && i != edges->end(); ++i)
	{
		if ((*i)->selected)
			hasSelectedElement = true;
	}

	vector<Face *> *faces = cMesh->getFaces();
	for (vector<Face *>::iterator i = faces->begin();
		!hasSelectedElement && i != faces->end(); ++i)
	{
		if ((*i)->selected)
			hasSelectedElement = true;
	}

	vector<Bone *> *bones = cSkeleton->getBones();
	for (vector<Bone *>::iterator i = bones->begin();
		!hasSelectedElement && i != bones->end(); ++i)
	{
		if ((*i)->selected)
			hasSelectedElement = true;
	}

	vector<Joint *> *joints = cSkeleton->getJoints();
	for (vector<Joint *>::iterator i = joints->begin();
		!hasSelectedElement && i != joints->end(); ++i)
	{
		if ((*i)->selected)
			hasSelectedElement = true;
	}

	if (!hasSelectedElement)
	{
		if (pointedVertex)
			pointedVertex->selected = true;
		else if (pointedEdge)
			pointedEdge->selected = true;
		else if (pointedFace)
			pointedFace->selected = true;
		else if (pointedJoint)
			pointedJoint->selected = true;
		else if (pointedBone)
			pointedBone->selected = true;
	}

	vector<Vertex *> *selectedVertices = cMesh->getSelectedVertices();
	for (unsigned i = 0; i < selectedVertices->size(); i++)
		cSkeleton->disattachSelectedVertex((*selectedVertices)[i]);
	delete selectedVertices;

	cMesh->deleteSelectedItems();

	for (int i = (int)bones->size() - 1; i >= 0; i--)
	{
		Bone *bone = (*bones)[i];
		if (!bone->selected)
			continue;

		deleteFromAllBones(bone);
		delete bone;
		bones->erase(bones->begin() + i);
	}

	for (int i = (int)joints->size() - 1; i >= 0; i--)
	{
		Joint *joint = (*joints)[i];
		if (!joint->selected)
			continue;

		for (int j = (int)bones->size() - 1; j >= 0; j--)
		{
			Bone *bone = (*bones)[j];
			if (bone->j0 == joint || bone->j1 == joint)
			{
				deleteFromAllBones(bone);
				delete bone;
				bones->erase(bones->begin() + j);
			}
		}

		deleteFromAllJoints(joint);
		delete joint;
		joints->erase(joints->begin() + i);
	}

	selector->clearSelection();
	pointedVertex = pointedPrevVertex = pointedPrevPrevVertex = NULL;
	pointedEdge = NULL;
	pointedFace = NULL;
	pointedJoint = pointedPrevJoint = NULL;
	pointedBone = NULL;

	endHistoryGesture();
	redraw();
}

void AnimataWindow::copyJointState(Joint *dst, Joint *src)
{
	if (!dst || !src)
		return;

	dst->setName(src->getName());
	dst->fixed = src->fixed;
	dst->selected = src->selected;
	dst->osc = src->osc;
	if (src->osc)
		addToOSCJoints(dst);
}

void AnimataWindow::copyBoneState(Bone *dst, Bone *src)
{
	if (!dst || !src)
		return;

	dst->setName(src->getName());
	dst->damp = src->damp;
	dst->setOrigSize(src->getOrigSize());
	dst->setLengthMult(src->getLengthMult());
	dst->setLengthMultMin(src->getLengthMultMin());
	dst->setLengthMultMax(src->getLengthMultMax());
	dst->setTempo(src->getTempo());
	dst->setTime(src->getTime());
	dst->setRadiusMult(src->getRadiusMult());
	dst->setFalloff(src->getFalloff());
	dst->selected = src->selected;
}

void AnimataWindow::addToAllLayers(Layer *l)
{
	lock();
	ensureSceneCollections();
	allLayers->push_back(l);
	sort(allLayers->begin(), allLayers->end(), Layer::zorder);
	unlock();
}

void AnimataWindow::addToAllBones(Bone *b)
{
	lock();
	ensureSceneCollections();
	allBones->push_back(b);
	unlock();
}

void AnimataWindow::addToAllJoints(Joint *j)
{
	lock();
	ensureSceneCollections();
	allJoints->push_back(j);
	unlock();
}

void AnimataWindow::addToOSCJoints(Joint *j)
{
	lock();
	ensureSceneCollections();
	if (std::find(oscJoints->begin(), oscJoints->end(), j) == oscJoints->end())
		oscJoints->push_back(j);
	unlock();
}

/**
 * Deletes layer from vector of all layers.
 * \param layer pointer to layer
 **/
void AnimataWindow::deleteFromAllLayers(Layer *layer)
{
	vector<Layer *>::iterator pos;

	lock();

	// find position of layer in vector
	pos = std::find(allLayers->begin(), allLayers->end(), layer);
	if (pos == allLayers->end()) // not a member
	{
		fprintf(stderr, "error deleting %s (%x)\n", layer->getName(), layer);
		unlock();
		return;
	}

	allLayers->erase(pos);
	unlock();
}

/**
 * Deletes bone from vector of all bones.
 * \param bone pointer to bone
 **/
void AnimataWindow::deleteFromAllBones(Bone *bone)
{
	vector<Bone *>::iterator pos;

	lock();

	// find position of bone in vector
	pos = std::find(allBones->begin(), allBones->end(), bone);
	if (pos == allBones->end()) // not a member
	{
		unlock();
		return;
	}

	allBones->erase(pos);
	unlock();
}

/**
 * Deletes joint from vector of all joints.
 * \param joint pointer to joint
 **/
void AnimataWindow::deleteFromAllJoints(Joint *joint)
{
	vector<Joint *>::iterator pos;

	lock();

	// find position of joint in vector
	pos = std::find(allJoints->begin(), allJoints->end(), joint);
	if (pos == allJoints->end()) // not a member
	{
		unlock();
		return;
	}

	allJoints->erase(pos);
	unlock();
}

/**
 * Deletes joint from vector of OSC joints.
 * \param joint pointer to joint
 **/
void AnimataWindow::deleteFromOSCJoints(Joint *joint)
{
	vector<Joint *>::iterator pos;

	lock();

	// find position of joint in vector
	pos = std::find(oscJoints->begin(), oscJoints->end(), joint);
	if (pos == oscJoints->end()) // not a member
	{
		unlock();
		return;
	}

	oscJoints->erase(pos);
	unlock();
}

void AnimataWindow::collectTextureFiles(Layer *layer,
	std::set<std::string> &textureFiles) const
{
	if (!layer)
		return;

	Mesh *mesh = layer->getMesh();
	if (mesh)
	{
		Texture *texture = mesh->getAttachedTexture();
		if (texture && texture->getFilename() && texture->getFilename()[0])
			textureFiles.insert(texture->getFilename());
	}

	vector<Layer *> *sublayers = layer->getLayers();
	if (!sublayers)
		return;

	for (vector<Layer *>::iterator i = sublayers->begin();
		i != sublayers->end(); ++i)
	{
		collectTextureFiles(*i, textureFiles);
	}
}

void AnimataWindow::consolidateAssetsForSave(const char *sceneFilename,
	std::map<std::string, std::string> &textureLocations) const
{
	if (!sceneFilename || !sceneFilename[0])
		return;

	namespace fs = std::filesystem;
	std::error_code ec;
	fs::path scenePath = fs::absolute(fs::path(sceneFilename), ec);
	if (ec)
	{
		ec.clear();
		scenePath = fs::path(sceneFilename);
	}

	fs::path destinationDir = scenePath.parent_path();
	if (destinationDir.empty())
		destinationDir = fs::current_path(ec);

	fs::path currentSceneDir = destinationDir;
	if (filename[0])
	{
		fs::path currentScenePath = fs::absolute(fs::path(filename), ec);
		if (!ec)
			currentSceneDir = currentScenePath.parent_path();
		ec.clear();
	}

	std::set<std::string> textureFiles;
	collectTextureFiles(rootLayer, textureFiles);

	std::map<std::string, std::string> destinationSources;
	for (std::set<std::string>::const_iterator i = textureFiles.begin();
		i != textureFiles.end(); ++i)
	{
		fs::path originalPath(*i);
		fs::path sourcePath = originalPath.is_absolute() ?
			originalPath : currentSceneDir / originalPath;
		fs::path source = fs::absolute(sourcePath, ec);
		if (ec)
		{
			ec.clear();
			source = sourcePath;
		}

		fs::path relative = source.lexically_relative(currentSceneDir);
		if (!is_safe_relative_asset_path(relative))
			relative = source.filename();
		if (relative.empty())
			continue;

		fs::path parent = relative.parent_path();
		std::string stem = relative.stem().string();
		std::string extension = relative.extension().string();
		fs::path destination;
		std::string destinationKey;
		int suffix = 2;
		for (;;)
		{
			destination = destinationDir / relative;
			destinationKey = destination.lexically_normal().string();

			bool collision = false;
			std::map<std::string, std::string>::iterator existing =
				destinationSources.find(destinationKey);
			if (existing != destinationSources.end() &&
				existing->second != source.string())
			{
				collision = true;
			}

			ec.clear();
			if (!collision && fs::exists(destination, ec))
			{
				ec.clear();
				if (!fs::equivalent(source, destination, ec))
					collision = true;
			}
			ec.clear();

			if (!collision)
				break;

			char suffixBuffer[32];
			snprintf(suffixBuffer, sizeof(suffixBuffer), "_%d", suffix++);
			relative = parent / (stem + suffixBuffer + extension);
		}

		bool copied = false;
		ec.clear();
		if (fs::equivalent(source, destination, ec))
		{
			copied = true;
		}
		else
		{
			ec.clear();
			fs::create_directories(destination.parent_path(), ec);
			if (!ec)
			{
				fs::copy_file(source, destination,
					fs::copy_options::overwrite_existing, ec);
				copied = !ec;
			}
		}

		if (copied)
		{
			destinationSources[destinationKey] = source.string();
			textureLocations[*i] = relative.generic_string();
		}
		else
		{
			fprintf(stderr, "error: could not copy texture asset '%s' to '%s': %s\n",
				source.string().c_str(), destination.string().c_str(),
				ec.message().c_str());
			ec.clear();
		}
	}
}

void AnimataWindow::saveScene(const char *filename, bool consolidateAssets)
{
	SceneDocumentState state = buildDocumentState();
	std::map<std::string, std::string> textureLocations;

	if (consolidateAssets)
		consolidateAssetsForSave(filename, textureLocations);

	io->save(filename, rootLayer, &state,
		consolidateAssets ? &textureLocations : NULL);
}

void AnimataWindow::loadScene(const char *filename)
{
	lock();
	clearSceneData();
	ensureSceneCollections();

	SceneDocumentState state;
	Layer *layer = io->load(filename, &state);

	if (layer)
	{
		normalizeOutputSize(state.outputWidth, state.outputHeight);
		rootLayer = layer;
		outputWidth = state.outputWidth;
		outputHeight = state.outputHeight;
			transparentBackground = state.transparentBackground;
			for (int i = 0; i < CAMERA_PRESET_COUNT; i++)
				cameraPresets[i] = state.cameraPresets[i];
			Layer *currentLayer = findLayerByPath(state.currentLayerPath);
			setCurrentLayer(currentLayer ? currentLayer : rootLayer);

		oscListener->setRootLayer(rootLayer);

		sort(allLayers->begin(), allLayers->end(), Layer::zorder);
		setFilename(filename);
	}
	else /* loading error */
	{
		delete allLayers;
		allLayers = NULL;
		delete allBones;
		allBones = NULL;
		delete allJoints;
		allJoints = NULL;
		delete oscJoints;
		oscJoints = NULL;
		newScene();
		unlock();
		return;
	}

	unlock();
	if (state.camera.saved)
		applyCameraState(state.camera);
	else
		frameLegacySceneCamera();
	refreshSceneUI();
	clearHistory();
}

/**
 * Imports scene to current layer.
 * \param filename filename to import from
 **/
void AnimataWindow::importScene(const char *filename)
{
	beginHistoryGesture();
	lock();
	Layer *layer = io->load(filename);
	/* if no error add the layer to the current layer's children */
	if (layer)
	{
		cLayer->addSublayer(layer);
		layer->calcTransformationMatrix();
		sort(allLayers->begin(), allLayers->end(), Layer::zorder);

		#if 0
		// set parent of imported root level layers to the current layer
		vector<Layer *>::iterator l = layers->begin();
		for (; l < layers->end(); l++)
		{
			(*l)->setParent(cLayer);
			// FIXME: this is an ugly hack to add root level layers
			// because these layers have parent NULL and parent->makeLayer
			// does not work
			allLayers->push_back(*l);
		}
		#endif
	}

	unlock();
	refreshSceneUI();
	endHistoryGesture();
}

void AnimataWindow::newScene(void)
{
	lock();
	clearSceneData();
	ensureSceneCollections();

	rootLayer = new Layer();

	cLayer = rootLayer; //->makeLayer();
	cMesh = cLayer->getMesh();
	cSkeleton = cLayer->getSkeleton();
	cMatrix = cLayer->getTransformationMatrix();

	oscListener->setRootLayer(rootLayer);

	// TODO: erasing image boxes
	unlock();
	filename[0] = 0;
	outputWidth = 1920;
	outputHeight = 1080;
	transparentBackground = 0;
	for (int i = 0; i < CAMERA_PRESET_COUNT; i++)
		cameraPresets[i] = CameraDocumentState();
	resetCamera();
	refreshSceneUI();
	clearHistory();
}

/// Sets filename of the scene.
void AnimataWindow::setFilename(const char *filename)
{
	strncpy(this->filename, filename, PATH_MAX);
	this->filename[PATH_MAX] = 0;
}

/// Calls the mesh triangulation routine.
void AnimataWindow::triangulate(void)
{
	beginHistoryGesture();
	cMesh->triangulate();
	pointedFace = NULL;
	endHistoryGesture();
}

void AnimataWindow::autoMesh(void)
{
	if (!cMesh)
		return;

	Texture *texture = cMesh->getAttachedTexture();
	if (!texture && textureManager)
		texture = textureManager->getActiveTexture();
	if (!texture)
		return;

	beginHistoryGesture();
	if (!cMesh->getAttachedTexture())
		cMesh->attachTexture(texture);

	bool meshChanged = cMesh->autoMesh();
	if (meshChanged && cSkeleton)
	{
		vector<Bone *> *bones = cSkeleton->getBones();
		for (unsigned i = 0; i < bones->size(); i++)
			(*bones)[i]->disattachVertices();
	}

	pointedVertex = NULL;
	pointedEdge = NULL;
	pointedFace = NULL;
	endHistoryGesture();
}

/**
 * Attaches selected vertices to current bone.
 **/
void AnimataWindow::attachVertices(void)
{
	beginHistoryGesture();
	cSkeleton->attachVertices(cMesh->getSelectedVertices());
	endHistoryGesture();
}

/**
 * Attaches selected vertices to the nearest selected natural bone.
 **/
void AnimataWindow::autoWeightVertices(void)
{
	beginHistoryGesture();
	vector<Vertex *> *selectedVertices = cMesh->getSelectedVertices();
	cSkeleton->autoWeightVertices(selectedVertices);
	delete selectedVertices;
	endHistoryGesture();
	redraw();
}

/**
 * Disattaches vertices from selected bones.
 **/
void AnimataWindow::disattachVertices(void)
{
	beginHistoryGesture();
	cSkeleton->disattachVertices();
	endHistoryGesture();
}

/**
 * Initializes opengl parameters.
 **/
void AnimataWindow::setupOpenGL()
{
	glShadeModel(GL_SMOOTH);
	glClearColor(0.1f, 0.1f, 0.1f, 0.0f);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
}

/// Draws the scene
void AnimataWindow::drawScene(void)
{
	camera->setupPerspective();
	camera->setupModelView();

	lock();
	vector<Layer *>::iterator l = allLayers->begin();
	for (; l < allLayers->end(); l++)
	{
		(*l)->calcTransformationMatrix();
	}
	unlock();

	textureManager->draw(RENDER_FEEDBACK | RENDER_TEXTURE);
	// rootLayer->draw(RENDER_FEEDBACK | RENDER_TEXTURE);
	// rootLayer->draw(RENDER_WIREFRAME);

	l = allLayers->begin();
	for (; l < allLayers->end(); l++)
	{
		(*l)->drawWithoutRecursion(RENDER_FEEDBACK | RENDER_TEXTURE);
	}

	l = allLayers->begin();
	for (; l < allLayers->end(); l++)
	{
		(*l)->drawWithoutRecursion(RENDER_WIREFRAME);
	}
}

void AnimataWindow::setupWindowOrtho(void)
{
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glOrtho(0, w(), 0, h(), -1, 1);
	glViewport(0, 0, w(), h());

	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
}

void AnimataWindow::drawOutputGuide(void)
{
	int left = camera->getViewportX();
	int bottom = camera->getViewportY();
	int right = left + camera->getPictureWidth();
	int top = bottom + camera->getPictureHeight();

	glColor4f(0.f, 0.f, 0.f, 0.45f);
	glBegin(GL_QUADS);
		glVertex2i(0, 0);
		glVertex2i(left, 0);
		glVertex2i(left, h());
		glVertex2i(0, h());

		glVertex2i(right, 0);
		glVertex2i(w(), 0);
		glVertex2i(w(), h());
		glVertex2i(right, h());

		glVertex2i(left, 0);
		glVertex2i(right, 0);
		glVertex2i(right, bottom);
		glVertex2i(left, bottom);

		glVertex2i(left, top);
		glVertex2i(right, top);
		glVertex2i(right, h());
		glVertex2i(left, h());
	glEnd();

	glColor4f(1.f, 1.f, 1.f, 0.65f);
	glBegin(GL_LINE_LOOP);
		glVertex2i(left, bottom);
		glVertex2i(right, bottom);
		glVertex2i(right, top);
		glVertex2i(left, top);
	glEnd();
}

/**
 * Draws the application window. Handles mode changes and primitive selection.
 **/
void AnimataWindow::draw()
{
	if (ui->settings.mode != ui->settings.prevMode)
	{
		if (pointedJoint)
			pointedJoint->dragged = false;
		if (pointedPrevJoint)
			pointedPrevJoint->dragged = false;

		pointedVertex = pointedPrevVertex = pointedPrevPrevVertex = NULL;
		pointedFace = NULL;
		pointedJoint = pointedPrevJoint = NULL;
		pointedBone = NULL;
		selectedTexture = NULL;

		/* show related preferences tabs at mode change */
		switch (ui->settings.mode)
		{
			case ANIMATA_MODE_CREATE_JOINT:
				ui->skeletonPrefTabs->value(ui->jointPrefs);
				break;
			case ANIMATA_MODE_CREATE_BONE:
				ui->skeletonPrefTabs->value(ui->bonePrefs);
				break;
			case ANIMATA_MODE_ATTACH_VERTICES:
				ui->skeletonPrefTabs->value(ui->attachVertices);
				break;
			default:
				ui->skeletonPrefTabs->value(ui->noPrefs);
				break;
		}
		ui->settings.prevMode = ui->settings.mode;
	}

	if (!valid())
	{
		setupOpenGL();

		// recalculate picture size in playback window
		ui->playback->invalidate();
	}

	camera->setSize(w(), h(), outputWidth, outputHeight);

	if (!rootLayer)
		return;

	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	/* run the spring model simulation on all bones of the skeleton */
	if (ui->settings.playSimulation == 1)
	{
		if (!lastPlaySimulationState)
		{
			simulationResetPose = LayerPoseState();
			simulationResetPoseCaptured = false;
		}
		captureSimulationResetPoseIfNeeded();
		rootLayer->simulate(ui->settings.iteration);
	}
	lastPlaySimulationState = ui->settings.playSimulation == 1;

	drawScene();

	ui->playback->publishSyphonFrame(context(), outputWidth, outputHeight);

	GLint previousMatrixMode = GL_MODELVIEW;
	glGetIntegerv(GL_MATRIX_MODE, &previousMatrixMode);

	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();

	setupWindowOrtho();
	drawOutputGuide();

	switch (ui->settings.mode)
	{
		// show hint line for edge creation
		case ANIMATA_MODE_CREATE_EDGE:
			if (pointedVertex)
			{
				Primitives::drawFaceWhileConnecting(pointedVertex->view.x, pointedVertex->view.y,
										mouseX, h() - mouseY);
			}
			break;
		// show hint line for triangle creation
		case ANIMATA_MODE_CREATE_TRIANGLE:
			if (pointedVertex)
			{
				Primitives::drawFaceWhileConnecting(pointedVertex->view.x, pointedVertex->view.y,
										mouseX, h() - mouseY);
			}
			if (pointedVertex && pointedPrevVertex)
			{
				Primitives::drawFaceWhileConnecting(pointedVertex->view.x, pointedVertex->view.y,
										pointedPrevVertex->view.x, pointedPrevVertex->view.y);

			}
			break;
		// show hint line for bone creation
		case ANIMATA_MODE_CREATE_BONE:
			if (pointedJoint)
			{
				Primitives::drawBoneWhileConnecting(pointedJoint->vx, pointedJoint->vy,
										mouseX, h() - mouseY);
			}
			break;
		default:
			break;
	}

	// multiple box-selection
	if (selectionDragging)
	{
		bool applySelection = !selectionDragToggle;

		// for vertex
		if (!pointedVertex && !pointedEdge && !pointedFace &&
				(ui->settings.mode == ANIMATA_MODE_MESH_SELECT
					|| ui->settings.mode == ANIMATA_MODE_ATTACH_VERTICES))
		{
			/* TODO: store selected vertices prior to dragging and clear only
			 * currently selected vertices */
			if (applySelection)
				cMesh->clearSelection();

			// drawSelectionBox(transDragMouse.x, transDragMouse.y, transMouse.x, transMouse.y);
			Primitives::drawSelectionBox(dragMouseX, h() - dragMouseY, mouseX, h() - mouseY);

			// use view coordinates as vertices are drawn on an ortho layer
			if (applySelection)
				selector->doSelect(cMesh, Selection::SELECT_VERTEX,
						dragMouseX, dragMouseY, mouseX, mouseY);

			/* circle selection
			float r = sqrt((mouseX - dragMouseX)*(mouseX - dragMouseX) +
				(mouseY - dragMouseY)*(mouseY - dragMouseY));
			drawSelectionCircle(dragMouseX, dragMouseY, r);
			selector->doCircleSelect(cMesh, Selection::SELECT_VERTEX,
				dragMouseX, dragMouseY, r);
			*/
		}
		// for joint
		else if (!pointedJoint && !pointedBone &&
			ui->settings.mode == ANIMATA_MODE_SKELETON_SELECT)
		{
			/* TODO: store selected joints prior to dragging and clear only
			 * currently selected joints */
			if (applySelection)
				cSkeleton->clearSelection();

			// drawSelectionBox(transDragMouse.x, transDragMouse.y, transMouse.x, transMouse.y);
			Primitives::drawSelectionBox(dragMouseX, h() - dragMouseY, mouseX, h() - mouseY);

			// use view coordinates as joints are drawn on an ortho layer
			if (applySelection)
				selector->doSelect(cSkeleton, Selection::SELECT_JOINT,
					dragMouseX, dragMouseY, mouseX, mouseY);
		}
	}

	glMatrixMode(GL_MODELVIEW);
	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glMatrixMode(previousMatrixMode);

	// The guide overlay renders in full-window ortho space, so restore the
	// camera viewport before the pick pass.
	camera->setupViewport();

	// call selection
	selector->doPick(camera, cLayer, textureManager, mouseX, mouseY);
}

/**
 * Handles vertex selection.
 **/
void AnimataWindow::selectVertices(void)
{
	if (pointedVertex)
	{
		// if SHIFT or CTRL is pressed flip the selection of the current vertex
		if (Fl::event_state(FL_SHIFT | FL_CTRL))
		{
			pointedVertex->flipSelection();
		}
		else
		// if there's a not selected vertex below the cursor select it,
		// and clear the selection if no SHIFT or CTRL is pressed
		if (!(pointedVertex->selected))
		{
			if (!Fl::event_state(FL_SHIFT | FL_CTRL))
				cMesh->clearSelection();
			pointedVertex->selected = true;
		}
	}
	else
	if (pointedEdge)
	{
		if (Fl::event_state(FL_SHIFT | FL_CTRL))
		{
			pointedEdge->selected = !pointedEdge->selected;
		}
		else if (!(pointedEdge->selected))
		{
			if (!Fl::event_state(FL_SHIFT | FL_CTRL))
				cMesh->clearSelection();
			pointedEdge->selected = true;
		}
	}
	else
	if (pointedFace)
	{
		if (Fl::event_state(FL_SHIFT | FL_CTRL))
		{
			pointedFace->selected = !pointedFace->selected;
		}
		else if (!(pointedFace->selected))
		{
			if (!Fl::event_state(FL_SHIFT | FL_CTRL))
				cMesh->clearSelection();
			pointedFace->selected = true;
		}
	}
	else
	// clear selection if there is nothing below the cursor or SHIFT
	// or CTRL are not pressed
	if (!Fl::event_state(FL_SHIFT | FL_CTRL))
	{
		cMesh->clearSelection();
	}
}

void AnimataWindow::setCurrentLayer(Layer *l)
{
	if (!l)
		return;

	cLayer = l;

	cSkeleton = cLayer->getSkeleton();
	cMesh = cLayer->getMesh();
	cMatrix = cLayer->getTransformationMatrix();
}

void AnimataWindow::setSelectedLayers(Layer *l, int num)
{
	Layer *layer = l;
	selectedLayers.clear();

	for (int i = 0; i < num; i++, layer++)
	{
		selectedLayers.push_back(layer);
	}
}

void AnimataWindow::normalizeOutputSize(int &width, int &height) const
{
	if (width < 1)
		width = 1;
	if (height < 1)
		height = 1;
}

SceneDocumentState AnimataWindow::buildDocumentState(void) const
{
	SceneDocumentState state;
	state.outputWidth = outputWidth;
	state.outputHeight = outputHeight;
	state.transparentBackground = transparentBackground;
	state.currentLayerPath = getCurrentLayerPath();
	state.camera = captureCameraState();
	for (int i = 0; i < CAMERA_PRESET_COUNT; i++)
		state.cameraPresets[i] = cameraPresets[i];
	return state;
}

std::vector<int> AnimataWindow::getCurrentLayerPath(void) const
{
	std::vector<int> path;
	Layer *layer = cLayer;

	while (layer && layer->getParent())
	{
		Layer *parent = layer->getParent();
		vector<Layer *> *siblings = parent->getLayers();
		for (unsigned i = 0; i < siblings->size(); i++)
		{
			if ((*siblings)[i] == layer)
			{
				path.insert(path.begin(), (int)i);
				break;
			}
		}
		layer = parent;
	}

	return path;
}

Layer *AnimataWindow::findLayerByPath(const std::vector<int> &path) const
{
	Layer *layer = rootLayer;
	for (unsigned i = 0; i < path.size(); i++)
	{
		if (!layer)
			return NULL;
		vector<Layer *> *children = layer->getLayers();
		if (path[i] < 0 || path[i] >= (int)children->size())
			return NULL;
		layer = (*children)[path[i]];
	}
	return layer;
}

std::string AnimataWindow::snapshotScene(bool absoluteTexturePaths)
{
	SceneDocumentState state = buildDocumentState();
	return io->saveToString(rootLayer, &state, absoluteTexturePaths);
}

void AnimataWindow::clearHistory(void)
{
	undoHistory.clear();
	redoHistory.clear();
	historyTransactionBefore.clear();
	historyTransactionActive = false;
	historyTransactionDepth = 0;
	mouseHistoryTransactionActive = false;
}

void AnimataWindow::pushUndoState(const std::string &snapshot)
{
	if (snapshot.empty())
		return;

	if (!undoHistory.empty() && undoHistory.back() == snapshot)
		return;

	undoHistory.push_back(snapshot);
	if (undoHistory.size() > 100)
		undoHistory.erase(undoHistory.begin());
}

void AnimataWindow::beginHistoryGesture(void)
{
	if (restoringSnapshot || !rootLayer)
		return;

	if (historyTransactionDepth == 0)
	{
		historyTransactionBefore = snapshotScene(true);
		historyTransactionActive = true;
	}

	historyTransactionDepth++;
}

void AnimataWindow::endHistoryGesture(void)
{
	if (!historyTransactionActive || historyTransactionDepth <= 0)
		return;

	historyTransactionDepth--;
	if (historyTransactionDepth > 0)
		return;

	std::string before = historyTransactionBefore;
	std::string after = snapshotScene(true);

	historyTransactionBefore.clear();
	historyTransactionActive = false;

	if (before != after)
	{
		pushUndoState(before);
		redoHistory.clear();
	}
}

bool AnimataWindow::restoreHistorySnapshot(const std::string &snapshot)
{
	lock();
	clearSceneData();
	ensureSceneCollections();
	unlock();

	SceneDocumentState state;
	Layer *layer = io->loadFromString(snapshot, &state);
	if (!layer)
		return false;

	normalizeOutputSize(state.outputWidth, state.outputHeight);

	lock();
	rootLayer = layer;
	outputWidth = state.outputWidth;
	outputHeight = state.outputHeight;
	transparentBackground = state.transparentBackground ? 1 : 0;
	for (int i = 0; i < CAMERA_PRESET_COUNT; i++)
		cameraPresets[i] = state.cameraPresets[i];
	Layer *currentLayer = findLayerByPath(state.currentLayerPath);
	setCurrentLayer(currentLayer ? currentLayer : rootLayer);
	oscListener->setRootLayer(rootLayer);
	sort(allLayers->begin(), allLayers->end(), Layer::zorder);
	unlock();

	refreshSceneUI();
	if (state.camera.saved)
		applyCameraState(state.camera);
	else
		frameLegacySceneCamera();
	if (ui)
	{
		ui->playback->redraw();
		ui->window->redraw();
	}

	return true;
}

void AnimataWindow::undo(void)
{
	if (undoHistory.empty())
		return;

	std::string currentSnapshot = snapshotScene(true);
	std::string targetSnapshot = undoHistory.back();
	undoHistory.pop_back();
	redoHistory.push_back(currentSnapshot);

	restoringSnapshot = true;
	bool restored = restoreHistorySnapshot(targetSnapshot);
	restoringSnapshot = false;

	if (!restored)
	{
		redoHistory.pop_back();
		pushUndoState(targetSnapshot);
	}
}

void AnimataWindow::redo(void)
{
	if (redoHistory.empty())
		return;

	std::string currentSnapshot = snapshotScene(true);
	std::string targetSnapshot = redoHistory.back();
	redoHistory.pop_back();
	pushUndoState(currentSnapshot);

	restoringSnapshot = true;
	bool restored = restoreHistorySnapshot(targetSnapshot);
	restoringSnapshot = false;

	if (!restored)
	{
		undoHistory.pop_back();
		redoHistory.push_back(targetSnapshot);
	}
}

bool AnimataWindow::isLayerClipboardMode(void) const
{
	if (!ui)
		return false;

	if (Fl::focus() == ui->layerTree)
		return true;

	return (ui->settings.mode >= ANIMATA_MODE_LAYER_MOVE) &&
		(ui->settings.mode <= ANIMATA_MODE_LAYER_DEPTH);
}

bool AnimataWindow::shouldTrackMouseGesture(void) const
{
	switch (ui->settings.mode)
	{
		case ANIMATA_MODE_CREATE_VERTEX:
		case ANIMATA_MODE_CREATE_EDGE:
		case ANIMATA_MODE_CREATE_TRIANGLE:
		case ANIMATA_MODE_TEXTURIZE:
		case ANIMATA_MODE_MESH_SELECT:
		case ANIMATA_MODE_MESH_DELETE:
		case ANIMATA_MODE_CREATE_JOINT:
		case ANIMATA_MODE_CREATE_BONE:
		case ANIMATA_MODE_ATTACH_VERTICES:
		case ANIMATA_MODE_SKELETON_SELECT:
		case ANIMATA_MODE_SKELETON_DELETE:
		case ANIMATA_MODE_TEXTURE_POSITION:
		case ANIMATA_MODE_TEXTURE_SCALE:
		case ANIMATA_MODE_LAYER_MOVE:
		case ANIMATA_MODE_LAYER_SCALE:
		case ANIMATA_MODE_LAYER_DEPTH:
			return true;
		default:
			break;
	}

	return false;
}

Layer *AnimataWindow::buildSelectionClipboardLayer(void)
{
	if (!ui)
		return NULL;

	bool includeMesh = false;
	bool includeSkeleton = false;
	bool preserveAttachments = false;

	switch (ui->settings.mode)
	{
		case ANIMATA_MODE_CREATE_VERTEX:
		case ANIMATA_MODE_CREATE_EDGE:
		case ANIMATA_MODE_CREATE_TRIANGLE:
		case ANIMATA_MODE_TEXTURIZE:
		case ANIMATA_MODE_MESH_SELECT:
		case ANIMATA_MODE_MESH_DELETE:
			includeMesh = true;
			break;
		case ANIMATA_MODE_CREATE_JOINT:
		case ANIMATA_MODE_CREATE_BONE:
		case ANIMATA_MODE_SKELETON_SELECT:
		case ANIMATA_MODE_SKELETON_DELETE:
			includeSkeleton = true;
			break;
		case ANIMATA_MODE_ATTACH_VERTICES:
			includeMesh = true;
			includeSkeleton = true;
			preserveAttachments = true;
			break;
		default:
			return NULL;
	}

	Layer *fragment = new Layer();
	fragment->setName("clipboard");
	Mesh *fragmentMesh = fragment->getMesh();
	Skeleton *fragmentSkeleton = fragment->getSkeleton();

	std::map<Vertex *, Vertex *> vertexMap;
	if (includeMesh)
	{
		if (cMesh->getAttachedTexture())
			fragmentMesh->setAttachedTexture(cMesh->getAttachedTexture());

		vector<Vertex *> *vertices = cMesh->getVertices();
		for (unsigned i = 0; i < vertices->size(); i++)
		{
			Vertex *vertex = (*vertices)[i];
			if (!vertex->selected)
				continue;

			Vertex *newVertex = fragmentMesh->addVertex(vertex->coord.x, vertex->coord.y);
			newVertex->texCoord = vertex->texCoord;
			newVertex->selected = true;
			vertexMap[vertex] = newVertex;
		}

		vector<Face *> *faces = cMesh->getFaces();
		for (unsigned i = 0; i < faces->size(); i++)
		{
			Face *face = (*faces)[i];
			if (vertexMap.count(face->v[0]) &&
				vertexMap.count(face->v[1]) &&
				vertexMap.count(face->v[2]))
			{
				fragmentMesh->addFace(vertexMap[face->v[0]],
					vertexMap[face->v[1]], vertexMap[face->v[2]]);
			}
		}

		vector<MeshEdge *> *edges = cMesh->getEdges();
		for (unsigned i = 0; i < edges->size(); i++)
		{
			MeshEdge *edge = (*edges)[i];
			if (vertexMap.count(edge->v[0]) &&
				vertexMap.count(edge->v[1]))
			{
				MeshEdge *newEdge = fragmentMesh->addEdge(vertexMap[edge->v[0]],
					vertexMap[edge->v[1]]);
				if (newEdge)
					newEdge->selected = edge->selected;
			}
		}
	}

	std::map<Joint *, Joint *> jointMap;
	if (includeSkeleton)
	{
		std::map<Joint *, bool> jointSelection;
		vector<Bone *> *bones = cSkeleton->getBones();
		for (unsigned i = 0; i < bones->size(); i++)
		{
			Bone *bone = (*bones)[i];
			if (!bone->selected)
				continue;
			jointSelection[bone->j0] = true;
			jointSelection[bone->j1] = true;
		}

		vector<Joint *> *joints = cSkeleton->getJoints();
		for (unsigned i = 0; i < joints->size(); i++)
		{
			Joint *joint = (*joints)[i];
			if (!joint->selected && !jointSelection.count(joint))
				continue;

			Joint *newJoint = fragmentSkeleton->addJoint(joint->x, joint->y);
			copyJointState(newJoint, joint);
			newJoint->selected = true;
			jointMap[joint] = newJoint;
		}

		for (unsigned i = 0; i < bones->size(); i++)
		{
			Bone *bone = (*bones)[i];
			if ((!bone->selected && (!jointMap.count(bone->j0) || !jointMap.count(bone->j1))) ||
				!jointMap.count(bone->j0) || !jointMap.count(bone->j1))
				continue;

			Bone *newBone = fragmentSkeleton->addBone(
				jointMap[bone->j0], jointMap[bone->j1]);
			if (!newBone)
				continue;

			copyBoneState(newBone, bone);
			newBone->selected = true;

			if (preserveAttachments && includeMesh)
			{
				float *dsts, *weights, *ca, *sa;
				vector<Vertex *> *attachedVertices =
					bone->getAttachedVertices(&dsts, &weights, &ca, &sa);
				int mappedCount = 0;
				for (unsigned j = 0; j < attachedVertices->size(); j++)
				{
					if (vertexMap.count((*attachedVertices)[j]))
						mappedCount++;
				}

				if (mappedCount > 0)
				{
					vector<Vertex *> *mappedVertices = new vector<Vertex *>;
					float *mappedDsts = new float[mappedCount];
					float *mappedWeights = new float[mappedCount];
					float *mappedCa = new float[mappedCount];
					float *mappedSa = new float[mappedCount];
					int mappedIndex = 0;

					for (unsigned j = 0; j < attachedVertices->size(); j++)
					{
						Vertex *attachedVertex = (*attachedVertices)[j];
						if (!vertexMap.count(attachedVertex))
							continue;

						mappedVertices->push_back(vertexMap[attachedVertex]);
						mappedDsts[mappedIndex] = dsts[j];
						mappedWeights[mappedIndex] = weights[j];
						mappedCa[mappedIndex] = ca[j];
						mappedSa[mappedIndex] = sa[j];
						mappedIndex++;
					}

					newBone->attachVertices(mappedVertices, mappedDsts,
						mappedWeights, mappedCa, mappedSa);
					delete mappedVertices;
				}
			}
		}
	}

	bool hasMeshContent = !fragmentMesh->getVertices()->empty();
	bool hasSkeletonContent = !fragmentSkeleton->getJoints()->empty() ||
		!fragmentSkeleton->getBones()->empty();
	if (!hasMeshContent && !hasSkeletonContent)
	{
		delete fragment;
		return NULL;
	}

	return fragment;
}

bool AnimataWindow::pasteClipboardLayer(void)
{
	SceneDocumentState state;
	Layer *layer = io->loadFromString(clipboardXml, &state);
	if (!layer)
		return false;

	clearSceneSelection();
	cLayer->addSublayer(layer);
	layer->move(20.f, 20.f);
	layer->calcTransformationMatrix();
	sort(allLayers->begin(), allLayers->end(), Layer::zorder);
	setCurrentLayer(layer);
	refreshSceneUI();
	return true;
}

bool AnimataWindow::pasteClipboardFragment(void)
{
	SceneDocumentState state;
	Layer *fragment = io->loadFromString(clipboardXml, &state);
	if (!fragment)
		return false;

	Mesh *fragmentMesh = fragment->getMesh();
	Skeleton *fragmentSkeleton = fragment->getSkeleton();

	clearSceneSelection();

	if (!cMesh->getAttachedTexture() && fragmentMesh->getAttachedTexture())
		cMesh->setAttachedTexture(fragmentMesh->getAttachedTexture());

	std::map<Vertex *, Vertex *> vertexMap;
	vector<Vertex *> *fragmentVertices = fragmentMesh->getVertices();
	for (unsigned i = 0; i < fragmentVertices->size(); i++)
	{
		Vertex *fragmentVertex = (*fragmentVertices)[i];
		Vertex *newVertex = cMesh->addVertex(fragmentVertex->coord.x + 20.f,
			fragmentVertex->coord.y + 20.f);
		newVertex->texCoord = fragmentVertex->texCoord;
		newVertex->selected = true;
		vertexMap[fragmentVertex] = newVertex;
	}

	vector<Face *> *fragmentFaces = fragmentMesh->getFaces();
	for (unsigned i = 0; i < fragmentFaces->size(); i++)
	{
		Face *face = (*fragmentFaces)[i];
		if (vertexMap.count(face->v[0]) &&
			vertexMap.count(face->v[1]) &&
			vertexMap.count(face->v[2]))
		{
			cMesh->addFace(vertexMap[face->v[0]], vertexMap[face->v[1]],
				vertexMap[face->v[2]]);
		}
	}

	vector<MeshEdge *> *fragmentEdges = fragmentMesh->getEdges();
	for (unsigned i = 0; i < fragmentEdges->size(); i++)
	{
		MeshEdge *edge = (*fragmentEdges)[i];
		if (vertexMap.count(edge->v[0]) &&
			vertexMap.count(edge->v[1]))
		{
			MeshEdge *newEdge = cMesh->addEdge(vertexMap[edge->v[0]],
				vertexMap[edge->v[1]]);
			if (newEdge)
				newEdge->selected = true;
		}
	}

	Joint *firstJoint = NULL;
	Bone *firstBone = NULL;
	std::map<Joint *, Joint *> jointMap;
	vector<Joint *> *fragmentJoints = fragmentSkeleton->getJoints();
	for (unsigned i = 0; i < fragmentJoints->size(); i++)
	{
		Joint *fragmentJoint = (*fragmentJoints)[i];
		Joint *newJoint = cSkeleton->addJoint(fragmentJoint->x + 20.f,
			fragmentJoint->y + 20.f);
		copyJointState(newJoint, fragmentJoint);
		newJoint->selected = true;
		if (!firstJoint)
			firstJoint = newJoint;
		jointMap[fragmentJoint] = newJoint;
	}

	vector<Bone *> *fragmentBones = fragmentSkeleton->getBones();
	for (unsigned i = 0; i < fragmentBones->size(); i++)
	{
		Bone *fragmentBone = (*fragmentBones)[i];
		if (!jointMap.count(fragmentBone->j0) || !jointMap.count(fragmentBone->j1))
			continue;

		Bone *newBone = cSkeleton->addBone(jointMap[fragmentBone->j0],
			jointMap[fragmentBone->j1]);
		if (!newBone)
			continue;

		copyBoneState(newBone, fragmentBone);
		newBone->selected = true;
		if (!firstBone)
			firstBone = newBone;

		float *dsts, *weights, *ca, *sa;
		vector<Vertex *> *attachedVertices =
			fragmentBone->getAttachedVertices(&dsts, &weights, &ca, &sa);
		int mappedCount = 0;
		for (unsigned j = 0; j < attachedVertices->size(); j++)
		{
			if (vertexMap.count((*attachedVertices)[j]))
				mappedCount++;
		}

		if (mappedCount > 0)
		{
			vector<Vertex *> *mappedVertices = new vector<Vertex *>;
			float *mappedDsts = new float[mappedCount];
			float *mappedWeights = new float[mappedCount];
			float *mappedCa = new float[mappedCount];
			float *mappedSa = new float[mappedCount];
			int mappedIndex = 0;

			for (unsigned j = 0; j < attachedVertices->size(); j++)
			{
				Vertex *attachedVertex = (*attachedVertices)[j];
				if (!vertexMap.count(attachedVertex))
					continue;

				mappedVertices->push_back(vertexMap[attachedVertex]);
				mappedDsts[mappedIndex] = dsts[j];
				mappedWeights[mappedIndex] = weights[j];
				mappedCa[mappedIndex] = ca[j];
				mappedSa[mappedIndex] = sa[j];
				mappedIndex++;
			}

			newBone->attachVertices(mappedVertices, mappedDsts,
				mappedWeights, mappedCa, mappedSa);
			delete mappedVertices;
		}
	}

	delete fragment;

	if (firstBone)
	{
		if (ui->settings.mode == ANIMATA_MODE_ATTACH_VERTICES)
			setAttachUIPrefs(firstBone);
		else
			setBoneUIPrefs(firstBone);
	}
	else if (firstJoint)
	{
		setJointUIPrefs(firstJoint);
	}

	refreshSceneUI();
	return !vertexMap.empty() || !jointMap.empty();
}

void AnimataWindow::copy(void)
{
	if (!cLayer)
		return;

	if (isLayerClipboardMode())
	{
		clipboardXml = io->saveToString(cLayer, NULL, true);
		clipboardType = CLIPBOARD_LAYER;
		return;
	}

	Layer *fragment = buildSelectionClipboardLayer();
	if (!fragment)
		return;

	clipboardXml = io->saveToString(fragment, NULL, true);
	clipboardType = CLIPBOARD_FRAGMENT;
	delete fragment;
}

void AnimataWindow::paste(void)
{
	if (!cLayer || clipboardType == CLIPBOARD_NONE || clipboardXml.empty())
		return;

	beginHistoryGesture();

	bool pasted = false;
	if (clipboardType == CLIPBOARD_LAYER)
		pasted = pasteClipboardLayer();
	else if (clipboardType == CLIPBOARD_FRAGMENT)
		pasted = pasteClipboardFragment();

	endHistoryGesture();

	if (pasted && ui)
	{
		ui->playback->redraw();
		ui->window->redraw();
	}
}

void AnimataWindow::setOutputSize(int width, int height)
{
	normalizeOutputSize(width, height);

	beginHistoryGesture();
	outputWidth = width;
	outputHeight = height;
	endHistoryGesture();

	syncOutputUI();
	syncCameraUI();
	if (ui)
	{
		ui->playback->fitWindowToOutput();
		ui->playback->redraw();
		ui->window->redraw();
	}
}

void AnimataWindow::setTransparentBackground(int enabled)
{
	beginHistoryGesture();
	transparentBackground = enabled ? 1 : 0;
	endHistoryGesture();

	syncOutputUI();
	if (ui)
	{
		ui->playback->redraw();
		ui->window->redraw();
	}
}

void AnimataWindow::beginSceneChange(void)
{
	beginHistoryGesture();
}

void AnimataWindow::endSceneChange(void)
{
	endHistoryGesture();
}

/**
 * Creates and sets the attached texture for the mesh on the current layer.
 * A texture will be allocated, and added to the TexureManager.
 * If it's required, the previously attached texture will be deleted.
 * \param box the imagebox as the source of the texture
 **/
void AnimataWindow::createAttachedTexture(ImageBox *box)
{
	if(cMesh->getAttachedTexture())
	{
		// do not create a new texture if its already attached
		if(!strcmp(cMesh->getAttachedTexture()->getFilename(), box->getFilename()))
			return;

		// deallocate the previously attached texture
		textureManager->removeTexture(cMesh->getAttachedTexture());
		cMesh->setAttachedTexture(NULL);
	}

	Texture *texture = textureManager->createTexture(box);
	cMesh->attachTexture(texture);
}

Vector2D AnimataWindow::transformMouseToWorld(int x, int y)
{
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	camera->setupModelView();
	glMultMatrixf(cMatrix->f);

	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	camera->setupPerspective();

	Transform::setMatrices();

	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glMatrixMode(GL_MODELVIEW);
	glPopMatrix();

	Vector3D o = Transform::unproject(x, y, 0);
	Vector3D v = Transform::unproject(x, y, 1);

	Vector3D d(v.x - o.x, v.y - o.y, v.z - o.z);
	d.normalize();

	// a simplified equation can be used instead of the general plane-line intersection
	// as all planes are paralell to the screen
//	Vector3D n(0.f, 0.f, -1.f);
//	float x = -n.x * o.x - n.y * o.y - n.z * o.z;
//	float y = n.x * d.x + n.y * d.y + n.z * d.z;
//	float t = x/y;

	float t = -o.z / d.z;

	Vector3D p = d * t;
	p.y += o.y;
	p.x += o.x + 0.5f;	// FIXME: why + 0.5 ???
	p.z += o.z;

	return Vector2D(p.x, p.y);
}

/*
Vector2D AnimataWindow::transformMouseToWorld(int x, int y)
{
	float wx = (x - cMatrix->f[12]) * (1 + cMatrix->f[14] / camera->getDistance()) / cMatrix->f[0];
	float wy = (y - cMatrix->f[13]) * (1 + cMatrix->f[14] / camera->getDistance()) / cMatrix->f[5];

	return Vector2D(wx, wy);
}
*/

void AnimataWindow::handleLeftMousePress(void)
{
	if (shouldTrackMouseGesture())
	{
		beginHistoryGesture();
		mouseHistoryTransactionActive = true;
	}

	prevMouseX = dragMouseX = mouseX = Fl::event_x();
	prevMouseY = dragMouseY = mouseY = Fl::event_y();
	selectionDragging = false;
	selectionDragToggle = Fl::event_state(FL_SHIFT | FL_CTRL);

	// transform the mouse coordinates based on the transformation of the current layer
	Vector2D p = transformMouseToWorld(mouseX, mouseY);
	transDragMouse.x = transMouse.x = p.x;
	transDragMouse.y = transMouse.y = p.y;

	pointedPrevPrevVertex = pointedPrevVertex;
	pointedPrevVertex = pointedVertex;
	pointedVertex = cMesh->getPointedVertex();

	pointedEdge = cMesh->getPointedEdge();
	pointedFace = cMesh->getPointedFace();
	if (!pointedEdge && pointedFace)
	{
		pointedEdge = cMesh->getFaceEdgeNear(pointedFace, mouseX,
			h() - mouseY, 8.f);
		if (pointedEdge)
			pointedFace = NULL;
	}

	pointedPrevJoint = pointedJoint;
	pointedJoint = cSkeleton->getPointedJoint();

	pointedBone = cSkeleton->getPointedBone();

	// only allow selection of a texture if no vertex is selected
	if (!pointedVertex)
	{
		selectedTexture = textureManager->getPointedTexture();
	}

	switch (ui->settings.mode)
	{
		case ANIMATA_MODE_CREATE_VERTEX:
			/* do not create a vertex if there is one below the cursor */
			if(!pointedVertex)
			{
				cMesh->addVertex((float)transMouse.x,
								 (float)transMouse.y);
			}
			break;

		case ANIMATA_MODE_MESH_SELECT:
			selectVertices();
			break;

		case ANIMATA_MODE_MESH_DELETE:
			if (pointedVertex)
			{
				Vertex *v;
				cMesh->getSelectedVertex(&v);
				cSkeleton->disattachSelectedVertex(v);

				cMesh->deleteSelectedVertex();
				pointedVertex = NULL;
			}
			else
			if (pointedEdge)
			{
				cMesh->deleteEdge(pointedEdge);
				pointedEdge = NULL;
			}
			else
			if (pointedFace)
			{
				cMesh->deleteSelectedFace(pointedFace);
				pointedFace = NULL;
			}
			break;

		case ANIMATA_MODE_CREATE_EDGE:
			if (pointedPrevVertex && pointedVertex)
			{
				MeshEdge *edge = cMesh->addEdge(pointedPrevVertex, pointedVertex);
				if (edge)
				{
					cMesh->clearSelection();
					edge->selected = true;
					pointedPrevVertex = NULL;
				}
			}
			break;

		case ANIMATA_MODE_CREATE_JOINT:
			{
				/* do not create a joint if there is one below the cursor */
				if (!pointedJoint)
				{
					Joint *j = cSkeleton->addJoint((float)transMouse.x,
												   (float)transMouse.y);
					cSkeleton->clearSelection();
					j->selected = true;

					setJointUIPrefs(j);
				}
			}
			break;

		case ANIMATA_MODE_CREATE_BONE:
			if (pointedPrevJoint && pointedJoint)
			{
				Bone *b = cSkeleton->addBone(pointedPrevJoint, pointedJoint);
				if (b)
				{
					cSkeleton->clearSelection();
					b->selected = true;

					setBoneUIPrefs(b);
				}
				pointedPrevJoint = NULL;
				//pointedJoint = NULL;
			}
			break;

		case ANIMATA_MODE_SKELETON_SELECT:
			if (pointedJoint)
			{
				/* if SHIFT or CTRL is pressed flip the selection of the current
				 * joint */
				if (Fl::event_state(FL_SHIFT | FL_CTRL))
				{
					pointedJoint->flipSelection();
				}
				else
				/* if there's a not selected joint below the cursor select it,
				 * and clear the selection if no SHIFT or CTRL is pressed */
				if (!(pointedJoint->selected))
				{
					if (!Fl::event_state(FL_SHIFT | FL_CTRL))
						cSkeleton->clearSelection();
					pointedJoint->selected = true;
				}
				setJointUIPrefs(pointedJoint);
			}
			else
			if (pointedBone)
			{
				if (Fl::event_state(FL_SHIFT | FL_CTRL))
				{
					pointedBone->flipSelection();
				}
				else
				if (!(pointedBone->selected))
				{
					if (!Fl::event_state(FL_SHIFT | FL_CTRL))
						cSkeleton->clearSelection();
					pointedBone->selected = true;
				}
				setBoneUIPrefs(pointedBone);
			}
			else if (!pointedBone & (!Fl::event_state(FL_SHIFT | FL_CTRL)))
			{
				cSkeleton->clearSelection();
			}
			break;

		case ANIMATA_MODE_ATTACH_VERTICES:
			selectVertices(); /* allow the selection of vertices also */
			/* prefer the selection of vertices to bones, do not allow
			 * the selection of bones when there's a vertex below the
			 * cursor */
			if (pointedBone && !pointedVertex)
			{
				if (!(pointedBone->selected))
				{
					cSkeleton->clearSelection();
					pointedBone->selected = true;

					cMesh->clearSelection();
					pointedBone->selectAttachedVertices();
				}
				setAttachUIPrefs(pointedBone);
			}
			break;

		case ANIMATA_MODE_SKELETON_DELETE:
			if (pointedJoint)
			{
				cSkeleton->deleteSelectedJoint();
				pointedJoint = NULL;
			}
			else
			if (pointedBone)
			{
				cSkeleton->deleteSelectedBone();
				pointedBone = NULL;
			}
			break;

		case ANIMATA_MODE_CREATE_TRIANGLE:
			if (pointedPrevPrevVertex && pointedPrevVertex && pointedVertex)
			{
				cMesh->addFace(pointedPrevPrevVertex, pointedPrevVertex, pointedVertex);
				pointedPrevVertex = pointedPrevPrevVertex = NULL;
			}
			break;

		default:
			break;
	}
}

void AnimataWindow::handleRightMousePress()
{
	prevMouseX = dragMouseX = mouseX = Fl::event_x();
	prevMouseY = dragMouseY = mouseY = Fl::event_y();
	selectionDragging = false;
	selectionDragToggle = false;

	// transform the mouse coordinates based on the transformation of the current layer
	Vector2D p = transformMouseToWorld(mouseX, mouseY);
	transDragMouse.x = transMouse.x = p.x;
	transDragMouse.y = transMouse.y = p.y;
}

void AnimataWindow::handleLeftMouseRelease()
{
	if (selectionDragging && selectionDragToggle)
	{
		make_current();

		if (!pointedVertex && !pointedEdge && !pointedFace &&
				(ui->settings.mode == ANIMATA_MODE_MESH_SELECT
					|| ui->settings.mode == ANIMATA_MODE_ATTACH_VERTICES))
		{
			selector->doToggleSelect(cMesh, Selection::SELECT_VERTEX,
					dragMouseX, dragMouseY, mouseX, mouseY);
		}
		else if (!pointedJoint && !pointedBone &&
			ui->settings.mode == ANIMATA_MODE_SKELETON_SELECT)
		{
			selector->doToggleSelect(cSkeleton, Selection::SELECT_JOINT,
				dragMouseX, dragMouseY, mouseX, mouseY);
		}
	}

	if ((ui->settings.mode == ANIMATA_MODE_MESH_SELECT) && (pointedVertex || pointedEdge || pointedFace))
	{
		pointedVertex = NULL;
		pointedEdge = NULL;
		pointedFace = NULL;
	}

	selectedTexture = NULL;

	switch (ui->settings.mode)
	{
		case ANIMATA_MODE_CREATE_VERTEX:
			break;
		case ANIMATA_MODE_CREATE_EDGE:
			break;
		case ANIMATA_MODE_CREATE_TRIANGLE:
			break;
		case ANIMATA_MODE_TEXTURIZE:
			if (Texture *t = textureManager->getPointedTexture())
				cMesh->attachTexture(t);
			break;
		case ANIMATA_MODE_MESH_SELECT:
			pointedEdge = NULL;
			pointedFace = NULL;
			break;
		case ANIMATA_MODE_MESH_DELETE:
			break;
		case ANIMATA_MODE_CREATE_JOINT:
			break;
		case ANIMATA_MODE_CREATE_BONE:
			break;
		case ANIMATA_MODE_ATTACH_VERTICES:
			glColor3f(1, 0, 1);
			break;
		case ANIMATA_MODE_SKELETON_SELECT:
			if (pointedJoint)
			{
				/* if there was no dragging select the current joint and
				 * clear the selection if no SHIFT or CTRL is pressed */
				if (!dragging)
				{
					if (!selectionDragToggle)
						cSkeleton->clearSelection();
					/* select the current joint if toggle was not active,
					 * because the selection has been flipped already on
					 * mouse button press */
					if (!selectionDragToggle)
						pointedJoint->selected = true;
				}
				else
				{
					/* after dragging clear the drag attribute of joints */
					cSkeleton->endMoveSelectedJoints();
				}
				pointedJoint = NULL;
			}
			if (pointedBone)
			{
				if (!dragging)
				{
					if (!selectionDragToggle)
						cSkeleton->clearSelection();
					if (!selectionDragToggle)
						pointedBone->selected = true;
				}
				else
				{
					cSkeleton->endMoveSelectedBones();
				}
				pointedBone = NULL;
			}
			break;
		case ANIMATA_MODE_SKELETON_DELETE:
			break;
		case ANIMATA_MODE_NONE:
			glColor3f(1, 1, 1);
			break;
		default:
			glColor3f(1, 0, 0);
			break;
	}

	dragging = false;
	selectionDragging = false;
	selectionDragToggle = false;

	if (mouseHistoryTransactionActive)
	{
		endHistoryGesture();
		mouseHistoryTransactionActive = false;
	}
}

void AnimataWindow::handleRightMouseRelease()
{
	dragging = false;
	selectionDragging = false;
	selectionDragToggle = false;
}

void AnimataWindow::handleMouseMotion(void)
{
	mouseX = Fl::event_x();
	mouseY = Fl::event_y();

	// transform the mouse coordinates based on the transformation of the current layer
	Vector2D p = transformMouseToWorld(mouseX, mouseY);
	transMouse.x = p.x;
	transMouse.y = p.y;
}

void AnimataWindow::handleMouseDrag(void)
{
	mouseX = Fl::event_x();
	mouseY = Fl::event_y();

	dragging = true;
	selectionDragging = Fl::event_button1();
	Vector2D dragTrans = transformMouseToWorld(dragMouseX, dragMouseY);

	// transform the mouse coordinates based on the transformation of the current layer
	Vector2D p1 = transformMouseToWorld(mouseX, mouseY);
	Vector2D p2 = transformMouseToWorld(prevMouseX, prevMouseY);

	transMouse.x = p1.x;
	transMouse.y = p1.y;

	Vector2D viewDist(mouseX - prevMouseX, mouseY - prevMouseY);
	Vector2D worldDist(p1.x - p2.x, p1.y - p2.y);

	if (Fl::event_button3())
	{
		Vector3D *target = camera->getTarget();
		Vector3D cameraTarget(target->x - worldDist.x, target->y - worldDist.y, target->z);
		camera->setTarget(&cameraTarget);
		syncPlaybackCamera();
		syncCameraUI();
	}
	else if (Fl::event_button1())
	switch (ui->settings.mode)
	{
		case ANIMATA_MODE_MESH_SELECT:
			if (pointedVertex && pointedVertex->selected)
			{
				cMesh->moveSelectedVertices(worldDist.x, worldDist.y);
			}
			else if (pointedEdge && pointedEdge->selected)
			{
				cMesh->moveSelectedEdges(worldDist.x, worldDist.y);
			}
			else if (pointedFace)
			{
				pointedFace->move(worldDist.x, worldDist.y);
			}
			break;

		case ANIMATA_MODE_SKELETON_SELECT:
			/* if the joint below the cursor is selected drag the selected
			 * joints */
			if (pointedJoint && pointedJoint->selected)
			{
				cSkeleton->moveSelectedJoints(worldDist.x, worldDist.y);
				setJointUIPrefs(pointedJoint);
			}
			else
			if (pointedBone && pointedBone->selected)
			{
				cSkeleton->moveSelectedBones(worldDist.x, worldDist.y);
				setBoneUIPrefs(pointedBone);
			}
			break;

			case ANIMATA_MODE_TEXTURE_POSITION:
				{
				Texture *texture = selectedTexture ?
					selectedTexture : textureManager->getActiveTexture();
				if (texture)
				{
					texture->x += worldDist.x;
					texture->y += worldDist.y;
					cMesh->attachTexture(texture);
				}
				break;
				}

			case ANIMATA_MODE_LAYER_MOVE:
				// FIXME: scale shouldn't alter distance when moving layers
				cLayer->move(worldDist.x * cLayer->getScale(), worldDist.y * cLayer->getScale());
				break;

			case ANIMATA_MODE_TEXTURE_SCALE:
				{
				Texture *texture = selectedTexture ?
					selectedTexture : textureManager->getActiveTexture();
				if(texture)
				{
					// the scale center has to be transformed into the texture coordinate space
					float scale = texture->getScale();
					if (scale <= 0.f)
						scale = 1.f;
					texture->scaleAroundPoint(texture->getScale() + (float)(viewDist.y) / 100.f,
						(transDragMouse.x - texture->x) / scale,
						(transDragMouse.y - texture->y) / scale);
					cMesh->attachTexture(texture);
				}
				break;
				}

			case ANIMATA_MODE_LAYER_SCALE:
				// the scale center has to be transformed into the layer coordinate space
			/*
			cLayer->scaleAroundPoint(cLayer->getScale() + (float)(viewDist.y) / 100.f,
											(dragMouseX - cLayer->getX()) / cLayer->getScale(),
											(dragMouseY - cLayer->getY()) / cLayer->getScale());
			*/
			cLayer->scaleAroundPoint(cLayer->getScale() + (float)(viewDist.y) / 100.f, dragTrans.x, dragTrans.y);
			break;

		case ANIMATA_MODE_LAYER_DEPTH:
			cLayer->depth(viewDist.y);
			sort(allLayers->begin(), allLayers->end(), Layer::zorder);
			break;

		default:
			break;
	}

	prevMouseX = mouseX;
	prevMouseY = mouseY;
}

void AnimataWindow::handleMouseWheel(void)
{
	Vector3D target(camera->getTarget());

	target.z += Fl::event_dy();
	camera->setTarget(&target);
	syncPlaybackCamera();
	syncCameraUI();
}

/**
 * Event handler.
 **/
int AnimataWindow::handle(int event)
{
	switch (event)
	{
		case FL_MOVE:
			handleMouseMotion();
			return 1;
		case FL_DRAG:
			handleMouseDrag();
			return 1;
		case FL_PUSH:
			take_focus();
			if(Fl::event_button() == FL_LEFT_MOUSE)
			{
				handleLeftMousePress();
				return 1;
			}
			if(Fl::event_button() == FL_RIGHT_MOUSE)
			{
				handleRightMousePress();
				return 1;
			}
			break;
		case FL_RELEASE:
			if(Fl::event_button() == FL_LEFT_MOUSE)
			{
				handleLeftMouseRelease();
				return 1;
			}
			if(Fl::event_button() == FL_RIGHT_MOUSE)
			{
				handleRightMouseRelease();
				return 1;
			}
			break;
		case FL_MOUSEWHEEL:
			handleMouseWheel();
			return 1;
		case FL_FOCUS:
			return 1;
		case FL_UNFOCUS:
			return 1;
		case FL_KEYDOWN:
			// FIXME: if window looses its focus, it wont get any keyboard event
			// should the main parent window check for keyboard events?
			{
				int key = Fl::event_key();
				if(key == FL_Escape)
				{
					cancelCurrentAction();
					return 1;
				}
				if(key == FL_Delete || key == FL_BackSpace)
				{
					deleteSelectedElements();
					return 1;
				}
				if(!Fl::event_command() && (key == 'f' || key == 'F'))
				{
					if (Fl::event_state(FL_SHIFT))
						frameAll();
					else
						frameSelected();
					return 1;
				}
				if((Fl::event_state(FL_ALT) && (key == 'p' || key == 'P')) ||
					(Fl::event_command() && (key == FL_Enter || key == FL_KP_Enter)))
				{
					toggleSimulation();
					return 1;
				}
				if(Fl::event_command() && (key == 'f' || key == 'F'))
				{
					toggleOutputFullscreen();
					return 1;
				}
			}
			if (Fl::event_command())
			{
				switch (Fl::event_key())
				{
					case 'z':
					case 'Z':
						if (Fl::event_state(FL_SHIFT))
							redo();
						else
							undo();
						return 1;
					case 'c':
					case 'C':
						copy();
						return 1;
					case 'v':
					case 'V':
						paste();
						return 1;
					default:
						break;
				}
			}
			break;
		default:
			break;
	}

	return Fl_Gl_Window::handle(event);
}

/**
 * Sets joint preferences on the user interface.
 * \param j pointer to the joint below the cursor
 **/
void AnimataWindow::setJointUIPrefs(Joint *j)
{
	ui->jointName->value(j->getName());
	ui->jointX->value(j->x);
	ui->jointY->value(j->y);
	ui->jointFixed->value(j->fixed);
	ui->jointOSC->value(j->osc);
	// TODO: check if tab switching is needed
	ui->skeletonPrefTabs->value(ui->jointPrefs);
}

/**
 * Sets joint parameters from the user interface.
 * \param prefParam parameter to set
 * \param value parameter value cast to (void *)
 **/
void AnimataWindow::setJointPrefsFromUI(enum ANIMATA_PREFERENCES prefParam, void *value)
{
	beginHistoryGesture();
	cSkeleton->setSelectedJointParameters(prefParam, value);
	endHistoryGesture();

	if (prefParam == PREFS_JOINT_OSC && allJoints)
	{
		vector<Joint *>::iterator j = allJoints->begin();
		for (; j < allJoints->end(); j++)
		{
			if ((*j)->selected)
			{
				setJointUIPrefs(*j);
				break;
			}
		}
	}

}

/**
 * Sets bone preferences on the user interface.
 * \param b pointer to bone below the cursor
 **/
void AnimataWindow::setBoneUIPrefs(Bone *b)
{
	ui->boneStiffness->value(b->damp);
	ui->boneName->value(b->getName());
	ui->boneLengthMult->value(b->getLengthMult());
	ui->boneLengthMultMin->value(b->getLengthMultMin());
	ui->boneLengthMultMax->value(b->getLengthMultMax());
	ui->boneTempo->value(b->getTempo());
	// TODO: check if tab switching is needed
	ui->skeletonPrefTabs->value(ui->bonePrefs);
}

/**
 * Sets bone parameters from the user interface.
 * \param name name of bone
 * \param stiffness bone stiffness
 * \param lengthMult bone length multiplier
 **/
void AnimataWindow::setBonePrefsFromUI(const char *name, float stiffness, float lengthMult)
{
	beginHistoryGesture();
	cSkeleton->setSelectedBoneParameters(name, stiffness, lengthMult);
	endHistoryGesture();
}

/**
 * Sets bone length multiplier minimum for selected bone.
 * \param p multiplier value
 **/
void AnimataWindow::setBoneLengthMultMin(float p)
{
	beginHistoryGesture();
	cSkeleton->setSelectedBoneLengthMultMin(p);
	endHistoryGesture();
}

/**
 * Sets bone length multiplier maximum for selected bone.
 * \param p multiplier value
 **/
void AnimataWindow::setBoneLengthMultMax(float p)
{
	beginHistoryGesture();
	cSkeleton->setSelectedBoneLengthMultMax(p);
	endHistoryGesture();
}

/**
 * Sets bone tempo for selected bone.
 * \param p tempo value
 **/
void AnimataWindow::setBoneTempo(float p)
{
	beginHistoryGesture();
	cSkeleton->setSelectedBoneTempo(p);
	endHistoryGesture();
}

/**
 * Sets attach preferences from the user interface.
 * \param area bone range
 * \param falloff bone strength falloff for attached vertices
 **/
void AnimataWindow::setAttachPrefsFromUI(float area /* = FLT_MAX*/, float falloff /* = FLT_MAX */)
{
	beginHistoryGesture();
	cSkeleton->setSelectedBoneParameters(NULL, FLT_EPSILON, -1, area, falloff);
	cSkeleton->selectVerticesInRange(cMesh);
	endHistoryGesture();
}

/**
 * Sets attach preferences on the user interface.
 * \param b pointer to the bone below the cursor
 **/
void AnimataWindow::setAttachUIPrefs(Bone *b)
{
	ui->attachArea->value(b->getRadiusMult());
	cSkeleton->selectVerticesInRange(cMesh);
	ui->attachFalloff->value(b->getFalloff());
	// TODO: check if tab switching is needed
	ui->skeletonPrefTabs->value(ui->attachVertices);
}

/**
 * Sets layer preferences from the user interface.
 * \param prefParam parameter to set
 * \param value parameter value cast to (void *)
 **/
void AnimataWindow::setLayerPrefsFromUI(enum ANIMATA_PREFERENCES prefParam, void *value)
{
	// vector<Layer *>::iterator l = selectedLayers.begin();
	beginHistoryGesture();

	switch (prefParam)
	{
		case PREFS_LAYER_NAME:
			/*
			for (; l < selectedLayers.end(); l++)
				(*l)->setName(*((const char **)value));
			*/
			cLayer->setName(*((const char **)value));
			break;
		case PREFS_LAYER_ALPHA:
			/*
			for (; l < selectedLayers.end(); l++)
				(*l)->setAlpha(*((float *)value));
			*/
			cLayer->setAlpha(*((float *)value));
			break;
		case PREFS_LAYER_VISIBILITY:
			/*
			for (; l < selectedLayers.end(); l++)
				(*l)->setVisibility(*((int *)value));
			*/
			cLayer->setVisibility(*((int *)value));
			break;
		default:
			break;
	}

	endHistoryGesture();
}

/**
 * Sets layer preferences on the user interface.
 * \param l pointer to layer
 **/
void AnimataWindow::setLayerUIPrefs(Layer *l)
{
	// how is it possible that ui is NULL sometimes???
	if (ui)
	{
		ui->layerName->value(l->getName());
		ui->layerAlpha->value(l->getAlpha());
		ui->layerVisible->value(l->getVisibility());;
	}
}

/**
 * Locks shared resources.
 **/
void AnimataWindow::lock(void)
{
	pthread_mutex_lock(&mutex);
}

/**
 * Unlocks shared resources.
 **/
void AnimataWindow::unlock(void)
{
	pthread_mutex_unlock(&mutex);
}

void timerCallback(void *v)
{
	ui->editorBox->lock();
	ui->editorBox->redraw();
	ui->playback->redraw();
	ui->editorBox->unlock();

	usleep(1);
	Fl::repeat_timeout(1.0/ui->settings.fps, timerCallback);
}

void loadFileAtStartup(void *filename)
{
	ui->editorBox->loadScene((char *)filename);
}

void init(void)
{
	Fl::add_timeout(1.0, timerCallback);
}

int main(int argc, char **argv)
{
	ui = new AnimataUI();
	ui->editorBox->startup();
	ui->show();
	/* make window cover the whole screen */
	//ui->resize(0, 0, Fl::w(), Fl::h());

	init();

	/* load file if there's a command line argument */
	if (argc > 1)
	{
		/* FIXME: loading file after fltk's mainloop has started, so opengl
		 * gets initialised, otherwise textures can't be uploaded */
		Fl::add_timeout(0.1, loadFileAtStartup, argv[1]);
	}

	Fl::run();

	delete ui;

	return 0;
}
