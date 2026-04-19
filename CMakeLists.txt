cmake_minimum_required(VERSION 3.20)

project(Reanimata VERSION 0.004 LANGUAGES CXX)

if(APPLE)
  enable_language(OBJCXX)
endif()

set(ANIMATA_ENABLE_SYPHON_DEFAULT OFF)
if(APPLE AND EXISTS "${CMAKE_SOURCE_DIR}/third_party/Syphon-Framework/SyphonOpenGLServer.h")
  set(ANIMATA_ENABLE_SYPHON_DEFAULT ON)
endif()
option(ANIMATA_ENABLE_SYPHON "Enable Syphon output on macOS" ${ANIMATA_ENABLE_SYPHON_DEFAULT})

if(APPLE AND ANIMATA_ENABLE_SYPHON)
  enable_language(C)
  enable_language(OBJC)
  enable_language(OBJCXX)
endif()

if(APPLE AND NOT DEFINED CMAKE_OSX_ARCHITECTURES)
  set(CMAKE_OSX_ARCHITECTURES arm64 CACHE STRING "Build archs for macOS" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)

set(ANIMATA_SOURCES
  src/animata.cpp
  src/Vector2D.cpp
  src/Vertex.cpp
  src/Face.cpp
  src/Mesh.cpp
  src/Texture.cpp
  src/TextureManager.cpp
  src/ImageBox.cpp
  src/Joint.cpp
  src/Selection.cpp
  src/Skeleton.cpp
  src/Bone.cpp
  src/Primitives.cpp
  src/Layer.cpp
  src/QuadEdge.cpp
  src/Subdiv.cpp
  src/Vector3D.cpp
  src/Camera.cpp
  src/CameraMinimap.cpp
  src/Matrix.cpp
  src/OSCManager.cpp
  src/Playback.cpp
  src/IO.cpp
  src/Transform.cpp
  src/animataUI.cpp
  src/libs/FLU/Flu_Tree_Browser.cpp
  src/libs/FLU/flu_pixmaps.cpp
  src/libs/FLU/FluSimpleString.cpp
  src/libs/tinyxml/tinyxml.cpp
  src/libs/tinyxml/tinystr.cpp
  src/libs/tinyxml/tinyxmlerror.cpp
  src/libs/tinyxml/tinyxmlparser.cpp
  src/libs/oscpack/osc/OscOutboundPacketStream.cpp
  src/libs/oscpack/osc/OscPrintReceivedElements.cpp
  src/libs/oscpack/osc/OscReceivedElements.cpp
  src/libs/oscpack/osc/OscTypes.cpp
  src/libs/oscpack/ip/IpEndpointName.cpp
  src/libs/oscpack/ip/posix/NetworkingUtils.cpp
  src/libs/oscpack/ip/posix/UdpSocket.cpp
)

if(APPLE)
  list(APPEND ANIMATA_SOURCES src/ImageClipboardMac.mm)
else()
  list(APPEND ANIMATA_SOURCES src/ImageClipboard.cpp)
endif()

set(ANIMATA_HEADERS
  src/Face.h
  src/Selection.h
  src/Vector2D.h
  src/TextureManager.h
  src/Vector3D.h
  src/Primitives.h
  src/OSCManager.h
  src/Texture.h
  src/IO.h
  src/Transform.h
  src/Mesh.h
  src/Subdiv.h
  src/Matrix.h
  src/Joint.h
  src/Preferences.h
  src/animataUI.h
  src/QuadEdge.h
  src/Layer.h
  src/Camera.h
  src/CameraMinimap.h
  src/Bone.h
  src/Drawable.h
  src/ImageBox.h
  src/ImageClipboard.h
  src/Vertex.h
  src/animata.h
  src/Playback.h
  src/SyphonCompatPrefix.h
  src/SyphonOutput.h
  src/Skeleton.h
)

if(APPLE AND ANIMATA_ENABLE_SYPHON)
  set(ANIMATA_SYPHON_SOURCE_DIR "${CMAKE_SOURCE_DIR}/third_party/Syphon-Framework" CACHE PATH "Path to the Syphon-Framework source checkout")
  if(NOT EXISTS "${ANIMATA_SYPHON_SOURCE_DIR}/SyphonOpenGLServer.h")
    message(FATAL_ERROR "Syphon sources were not found at ${ANIMATA_SYPHON_SOURCE_DIR}. Run: git submodule update --init --recursive")
  endif()

  set(ANIMATA_SYPHON_INCLUDE_DIR "${CMAKE_BINARY_DIR}/generated/syphon-include")
  file(MAKE_DIRECTORY "${ANIMATA_SYPHON_INCLUDE_DIR}")
  if(EXISTS "${ANIMATA_SYPHON_INCLUDE_DIR}/Syphon" OR IS_SYMLINK "${ANIMATA_SYPHON_INCLUDE_DIR}/Syphon")
    file(REMOVE_RECURSE "${ANIMATA_SYPHON_INCLUDE_DIR}/Syphon")
  endif()
  file(CREATE_LINK "${ANIMATA_SYPHON_SOURCE_DIR}" "${ANIMATA_SYPHON_INCLUDE_DIR}/Syphon" SYMBOLIC)

  set(ANIMATA_SYPHON_OBJC_SOURCES
    third_party/Syphon-Framework/SyphonCFMessageReceiver.m
    third_party/Syphon-Framework/SyphonCFMessageSender.m
    third_party/Syphon-Framework/SyphonClient.m
    third_party/Syphon-Framework/SyphonClientBase.m
    third_party/Syphon-Framework/SyphonClientConnectionManager.m
    third_party/Syphon-Framework/SyphonGLShader.m
    third_party/Syphon-Framework/SyphonGLVertices.m
    third_party/Syphon-Framework/SyphonIOSurfaceImageCore.m
    third_party/Syphon-Framework/SyphonIOSurfaceImageLegacy.m
    third_party/Syphon-Framework/SyphonImage.m
    third_party/Syphon-Framework/SyphonImageBase.m
    third_party/Syphon-Framework/SyphonMessageQueue.m
    third_party/Syphon-Framework/SyphonMessageReceiver.m
    third_party/Syphon-Framework/SyphonMessageSender.m
    third_party/Syphon-Framework/SyphonMessaging.m
    third_party/Syphon-Framework/SyphonOpenGLClient.m
    third_party/Syphon-Framework/SyphonOpenGLImage.m
    third_party/Syphon-Framework/SyphonOpenGLServer.m
    third_party/Syphon-Framework/SyphonPrivate.m
    third_party/Syphon-Framework/SyphonServer.m
    third_party/Syphon-Framework/SyphonServerBase.m
    third_party/Syphon-Framework/SyphonServerConnectionManager.m
    third_party/Syphon-Framework/SyphonServerDirectory.m
    third_party/Syphon-Framework/SyphonServerGLShader.m
    third_party/Syphon-Framework/SyphonServerGLVertices.m
    third_party/Syphon-Framework/SyphonServerRendererCoreGL.m
    third_party/Syphon-Framework/SyphonServerRendererGL.m
    third_party/Syphon-Framework/SyphonServerRendererLegacyGL.m
  )
  set(ANIMATA_SYPHON_C_SOURCES
    third_party/Syphon-Framework/SyphonCGL.c
    third_party/Syphon-Framework/SyphonDispatch.c
    third_party/Syphon-Framework/SyphonOpenGLFunctions.c
  )
  set(ANIMATA_SYPHON_OBJCXX_SOURCES
    src/SyphonOutput.mm
  )

  set_source_files_properties(
    ${ANIMATA_SYPHON_OBJC_SOURCES}
    PROPERTIES
      COMPILE_FLAGS "-fobjc-arc -include ${CMAKE_SOURCE_DIR}/src/SyphonCompatPrefix.h"
  )
  set_source_files_properties(
    ${ANIMATA_SYPHON_OBJCXX_SOURCES}
    PROPERTIES
      COMPILE_FLAGS "-include ${CMAKE_SOURCE_DIR}/src/SyphonCompatPrefix.h"
  )

  list(APPEND ANIMATA_SOURCES
    ${ANIMATA_SYPHON_OBJCXX_SOURCES}
    ${ANIMATA_SYPHON_OBJC_SOURCES}
    ${ANIMATA_SYPHON_C_SOURCES}
  )
endif()

find_package(FLTK REQUIRED)

if(FLTK_FOUND AND NOT TARGET fltk::fltk)
  add_library(fltk::fltk INTERFACE IMPORTED)
  set_target_properties(
    fltk::fltk
    PROPERTIES
      INTERFACE_INCLUDE_DIRECTORIES "${FLTK_INCLUDE_DIR}"
      INTERFACE_LINK_LIBRARIES "${FLTK_LIBRARIES}"
  )
endif()

add_executable(animata MACOSX_BUNDLE ${ANIMATA_SOURCES} ${ANIMATA_HEADERS})

target_include_directories(
  animata
  PRIVATE
    ${FLTK_INCLUDE_DIR}
    src
    src/libs
    src/libs/tinyxml
    src/libs/oscpack
)

if(APPLE AND ANIMATA_ENABLE_SYPHON)
  target_include_directories(
    animata
    PRIVATE
      ${ANIMATA_SYPHON_SOURCE_DIR}
      ${ANIMATA_SYPHON_INCLUDE_DIR}
  )
endif()

target_compile_definitions(
  animata
  PRIVATE
    TIXML_USE_STL
    OSC_HOST_LITTLE_ENDIAN
    ANIMATA_MAJOR_VERSION=0
    ANIMATA_MINOR_VERSION=4
    DEBUG=1
    $<$<PLATFORM_ID:Darwin>:GL_SILENCE_DEPRECATION>
)

if(APPLE AND ANIMATA_ENABLE_SYPHON)
  target_compile_definitions(
    animata
    PRIVATE
      ANIMATA_USE_SYPHON=1
      SYPHON_CORE_SHARE=1
  )
endif()

target_compile_options(
  animata
  PRIVATE
    -Wall
    -Wno-unknown-pragmas
    -Wno-long-long
    -Wno-format
)

target_link_libraries(animata PRIVATE ${FLTK_LIBRARIES})

if(APPLE)
  find_library(COCOA_FRAMEWORK Cocoa REQUIRED)
  target_link_libraries(animata PRIVATE ${COCOA_FRAMEWORK})
  set_source_files_properties(src/ImageClipboardMac.mm PROPERTIES
    COMPILE_FLAGS "-fobjc-arc")
endif()

if(APPLE AND ANIMATA_ENABLE_SYPHON)
  find_library(FOUNDATION_FRAMEWORK Foundation REQUIRED)
  find_library(OPENGL_FRAMEWORK OpenGL REQUIRED)
  find_library(IOSURFACE_FRAMEWORK IOSurface REQUIRED)
  target_link_libraries(animata PRIVATE ${FOUNDATION_FRAMEWORK} ${OPENGL_FRAMEWORK} ${IOSURFACE_FRAMEWORK})
endif()

if(APPLE)
  set_target_properties(
    animata
    PROPERTIES
      OUTPUT_NAME Reanimata
      MACOSX_BUNDLE_BUNDLE_NAME Reanimata
      MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.languel.reanimata"
      MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/cmake/Info.plist.in"
  )

  target_sources(animata PRIVATE data/macos/animata.icns)
  set_source_files_properties(
    data/macos/animata.icns
    PROPERTIES
      MACOSX_PACKAGE_LOCATION Resources
  )

  set_target_properties(
    animata
    PROPERTIES
      XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "io.github.languel.reanimata"
  )

  add_custom_command(
    TARGET animata
    POST_BUILD
    COMMAND
      "${CMAKE_COMMAND}"
      "-DREANIMATA_APP=$<TARGET_BUNDLE_DIR:animata>"
      "-DREANIMATA_SIGN_AD_HOC=ON"
      -P "${CMAKE_BINARY_DIR}/FixBundle.cmake"
    COMMENT "Bundling FLTK dylibs into Reanimata.app"
    VERBATIM
  )

  install(TARGETS animata BUNDLE DESTINATION .)
endif()

if(APPLE)
  set(
    ANIMATA_BUNDLE_SEARCH_DIRS
    "/opt/homebrew/lib"
    "/opt/homebrew/opt/fltk/lib"
    "/usr/local/lib"
    "/usr/local/opt/fltk/lib"
  )
  configure_file(
    "${CMAKE_SOURCE_DIR}/cmake/FixBundle.cmake.in"
    "${CMAKE_BINARY_DIR}/FixBundle.cmake"
    @ONLY
  )
  install(CODE "include(\"${CMAKE_BINARY_DIR}/FixBundle.cmake\")")
endif()
