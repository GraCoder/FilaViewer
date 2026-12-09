/*
 * Copyright (C) 2015 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef FILAGUI_IMGUIHELPER_H_
#define FILAGUI_IMGUIHELPER_H_

#include <cstdint>
#include "FilaDef.h"
#include <vector>

#include <filament/Engine.h>
#include <filament/IndexBuffer.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/Texture.h>
#include <filament/TextureSampler.h>
#include <filament/VertexBuffer.h>
#include <filament/View.h>

#include <utils/Entity.h>

#include <SDL3/SDL_events.h>

struct ImDrawData;
struct ImGuiIO;
struct ImGuiContext;

namespace filagui {

class UTILS_PUBLIC ImGuiHelper
{
public:
  ImGuiHelper(filament::Engine *engine, filament::View *view, ImGuiContext *imGuiContext = nullptr);
  ~ImGuiHelper();

  void setDisplaySize(int width, int height, float scaleX = 1.0f, float scaleY = 1.0f, bool flipVertical = false);

  void beginFrame(const fv::Frame &frame);
  void endFrame();

  void processImGuiCommands(ImDrawData *commands, const ImGuiIO &io);
  void createAtlasTexture(filament::Engine *engine);

  filament::View *getView() const { return mView; }

public:
  bool keyDn(const SDL_KeyboardEvent &keyEvent);
  bool keyUp(const SDL_KeyboardEvent &keyEvent);
  bool inputText(const char *);
  bool mouseButtonDn(const SDL_MouseButtonEvent &buttonEvent);
  bool mouseButtonUp(const SDL_MouseButtonEvent &buttonEvent);
  bool mouseMove(const SDL_MouseMotionEvent &motionEvent);
  bool mouseWheel(const SDL_MouseWheelEvent &wheelEvent);

private:
  void createBuffers(int numRequiredBuffers);
  void populateVertexData(size_t bufferIndex, size_t vbSizeInBytes, void *vbData, size_t ibSizeInBytes, void *ibData);
  void createVertexBuffer(size_t bufferIndex, size_t capacity);
  void createIndexBuffer(size_t bufferIndex, size_t capacity);
  void syncThreads();

private:
  filament::Engine *mEngine;
  filament::View *mView;
  filament::Scene *mScene;
  filament::Material *mMaterial = nullptr;
  filament::Camera *mCamera = nullptr;
  std::vector<filament::VertexBuffer *> mVertexBuffers;
  std::vector<filament::IndexBuffer *> mIndexBuffers;
  std::vector<filament::MaterialInstance *> mMaterialInstances;
  utils::Entity _entity;
  utils::Entity mCameraEntity;
  filament::Texture *mTexture = nullptr;
  bool mHasSynced = false;
  ImGuiContext *mImGuiContext;
  filament::TextureSampler mSampler;
  bool mFlipVertical = false;

  bool _refresh = true;
  uint64_t _timeStamp = 0;
};

} // namespace filagui

#endif /* FILAGUI_IMGUIHELPER_H_ */
