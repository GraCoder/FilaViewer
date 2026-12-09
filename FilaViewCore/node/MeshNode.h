#pragma once

#include <string>
#include <vector>

#include <filament/Engine.h>
#include <filament/Material.h>

#include "node/node.h"

class MeshAssimp;
class MeshSource;

namespace fv {

class MeshNode : public Node {
public:
  MeshNode();

  ~MeshNode();
  void setSource(std::shared_ptr<MeshSource> source);
  void build(filament::Engine *engine, const filament::Material *basicmtl, const filament::Material *defmtl);

  void release(filament::Engine *engine) override;

private:

  std::unique_ptr<MeshAssimp> _assimp;
};

} // namespace fv
