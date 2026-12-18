#include "DefaultGuiOperator.h"

#include <string_view>
#include <SDL3/SDL.h>
#include "TWin.h"
#include "intern/FTWin.h"
#include "intern/FTView.h"
#include "intern/FTScene.h"
#include "imgui/imgui.h"

namespace fv {

void DefaultGuiOperator::newFrame(TView *view, const Frame &frame)
{
  std::string file, error;
  bool dialogOpen;
  {
    std::lock_guard lock(_fileDialog->mutex);
    file.swap(_fileDialog->file);
    error = _fileDialog->error;
    dialogOpen = _fileDialog->open;
  }
  if (!file.empty())
    static_cast<FTView *>(view)->scene()->loadModel(file, 1.0f);

  ImGui::SetNextWindowSize(ImVec2(300, 200), ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowPos(ImVec2(16, 16), ImGuiCond_FirstUseEver);
  if (ImGui::Begin("Panel")) {
    const auto &win = static_cast<FTWin &>(_win);
    ImGui::Text("Render FPS: %.1f", win.renderFps());
    if (const double ms = win.gpuTime(); ms > 0) {
      ImGui::Text("GPU Time: %.3f ms", ms);
      ImGui::Text("GPU FPS (est.): %.1f", 1000.0 / ms);
    } else {
      ImGui::TextUnformatted("GPU Time: N/A\nGPU FPS (est.): N/A");
    }
    ImGui::BeginDisabled(dialogOpen);
    if (ImGui::Button("Open File")) {
      static const SDL_DialogFileFilter filters[] = {
        {"Model files", "gltf;glb;fbx;obj;ply;stl;dae;3ds;blend;off"},
        {"glTF", "gltf;glb"},
        {"FBX", "fbx"},
        {"Wavefront OBJ", "obj"},
        {"All files", "*"}
      };
      {
        std::lock_guard lock(_fileDialog->mutex);
        _fileDialog->open = true;
        _fileDialog->error.clear();
      }
      auto *state = new std::shared_ptr<FileDialog>(_fileDialog);
      SDL_ShowOpenFileDialog([](void *userdata, const char *const *files, int) {
        std::unique_ptr<std::shared_ptr<FileDialog>> state(static_cast<std::shared_ptr<FileDialog> *>(userdata));
        auto &dialog = **state;
        std::lock_guard lock(dialog.mutex);
        dialog.open = false;
        if (!files)
          dialog.error = SDL_GetError();
        else if (files[0])
          dialog.file = files[0];
      }, state, static_cast<FTWin &>(_win).window(), filters,
          static_cast<int>(sizeof(filters) / sizeof(filters[0])), nullptr, false);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Clear"))
      static_cast<FTView *>(view)->scene()->clearModels();
    if (!error.empty()) ImGui::TextWrapped("%s", error.c_str());
    if (ImGui::Button("Add Cube")) {
      constexpr std::string_view command = R"({"Name":"AddCube","Rad":5.0})";
      _win.handleCommand(command.data(), static_cast<int>(command.size()));
    }
    if (ImGui::Button("Add Sphere")) {
      constexpr std::string_view command = R"({"Name":"AddSphere","Rad":5.0})";
      _win.handleCommand(command.data(), static_cast<int>(command.size()));
    }
  }
  ImGui::End();
}

} // namespace fv
