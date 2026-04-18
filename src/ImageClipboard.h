#ifndef __IMAGECLIPBOARD_H__
#define __IMAGECLIPBOARD_H__

#include <string>
#include <vector>

namespace Animata
{

std::vector<std::string> getClipboardImagePaths(const char *sceneFilename);
std::vector<std::string> getDroppedImagePaths(const char *sceneFilename);

}

#endif
