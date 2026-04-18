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

#ifndef __IO_H__
#define __IO_H__

#include <map>
#include <vector>
#include <string>
#include "tinyxml.h"
#include "Layer.h"

#define QUERY_CRITICAL_ATTR(t, name, outValue) \
		if (t->QueryValueAttribute(name, &outValue) != TIXML_SUCCESS) \
			continue;

#define QUERY_ATTR(t, name, outValue, defaultValue) \
		if (t->QueryValueAttribute(name, &outValue) != TIXML_SUCCESS) \
			outValue = defaultValue;

using namespace std;

namespace Animata
{

static const int CAMERA_PRESET_COUNT = 16;

struct CameraDocumentState
{
	int saved;
	float targetX;
	float targetY;
	float targetZ;
	float distance;
	float fov;

	CameraDocumentState();
};

struct SceneDocumentState
{
	int outputWidth;
	int outputHeight;
	int transparentBackground;
	std::vector<int> currentLayerPath;
	CameraDocumentState camera;
	CameraDocumentState cameraPresets[CAMERA_PRESET_COUNT];

	SceneDocumentState();
};

/// Class to save and load animata scenes.
class IO
{
	private:
		void saveLayer(TiXmlElement *parent, Layer *layer, bool absoluteTexturePaths,
			const std::map<std::string, std::string> *textureLocations);
		void saveLayers(TiXmlElement *parent, vector<Layer *> *layers,
			bool absoluteTexturePaths,
			const std::map<std::string, std::string> *textureLocations);
		void saveTexture(TiXmlElement *parent, Texture *t, bool absoluteTexturePaths,
			const std::map<std::string, std::string> *textureLocations);
		void saveMesh(TiXmlElement *parent, Mesh *m);
		void saveEdges(TiXmlElement *parent, vector<MeshEdge *> *edges,
				vector<Vertex *> *vertices);
		void saveFaces(TiXmlElement *parent, vector<Face *> *faces,
				vector<Vertex *> *vertices);
		void saveSkeleton(TiXmlElement *parent, Skeleton *s, Mesh *m);
		void saveBones(TiXmlElement *parent, vector<Bone *> *bones,
				vector<Joint *> *joints, vector<Vertex *> *vertices);
			void saveSettings(TiXmlElement *parent, const SceneDocumentState *state);
			void saveCurrentLayer(TiXmlElement *parent, const SceneDocumentState *state);
			void saveCamera(TiXmlElement *parent, const SceneDocumentState *state);
			void saveCameraPresets(TiXmlElement *parent, const SceneDocumentState *state);
			void buildDocument(TiXmlDocument *doc, Layer *rootLayer,
				const SceneDocumentState *state, bool absoluteTexturePaths,
				const std::map<std::string, std::string> *textureLocations = NULL);
			void loadSettings(TiXmlNode *parent, SceneDocumentState *state);
			void loadCurrentLayerPath(TiXmlNode *parent, SceneDocumentState *state);
			void loadCamera(TiXmlNode *parent, SceneDocumentState *state);
			void loadCameraPresets(TiXmlNode *parent, SceneDocumentState *state);
			Layer *loadDocument(TiXmlDocument *doc, SceneDocumentState *state);

		Layer *loadLayer(TiXmlNode *layerNode, Layer *layerParent = NULL);
		void loadLayers(TiXmlNode *parent, vector<Layer *> *layers,
					Layer *layerParent);
		void loadMesh(TiXmlNode *parent, Mesh *mesh);
		void loadTexture(TiXmlNode *textureNode, Mesh *mesh);
		void loadSkeleton(TiXmlNode *parent, Skeleton *skeleton, Mesh *m);

		const char *filepath; ///< absolute filename to load from

	public:
		/// Saves scene specified by its root layer using the given filename.
		void save(const char *filename, Layer *rootLayer,
			const SceneDocumentState *state = NULL,
			const std::map<std::string, std::string> *textureLocations = NULL);

		/// Loads scene.
		Layer *load(const char *filename, SceneDocumentState *state = NULL);

		/// Serializes a scene to an in-memory XML string.
		std::string saveToString(Layer *rootLayer,
			const SceneDocumentState *state = NULL,
			bool absoluteTexturePaths = false);

		/// Loads a scene from an in-memory XML string.
		Layer *loadFromString(const std::string &xml,
			SceneDocumentState *state = NULL);
};

} /* namespace Animata */

#endif
