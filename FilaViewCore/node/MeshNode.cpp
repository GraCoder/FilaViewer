#include "MeshNode.h"
#include "MeshAssimp.h"

namespace fv {

MeshNode::MeshNode()
  : Node()
{
}

MeshNode::~MeshNode() {}

void MeshNode::setSource(std::shared_ptr<MeshSource> source)
{
  _assimp = std::make_unique<MeshAssimp>(std::move(source));
}

void MeshNode::build(filament::Engine *engine, const filament::Material *basicmtl, const filament::Material *defmtl)
{
  _assimp->buildAssert(engine, basicmtl, defmtl);

  _entities.clear();
  for (auto ent : _assimp->renderables()) {
    _entities.push_back(ent.getId());
  }

  // if (sz) {
  //   auto &tcm = _engine->getTransformManager();
  //   auto ti = tcm.getInstance(_assimp->root());
  //   auto &mi = _assimp->min_bound();
  //   auto &ma = _assimp->max_bound();
  //   auto m = ma - mi;
  //   auto f = std::max({m.x, m.y, m.z});
  //   tcm.setTransform(ti, mat4::scaling(sz / f) * mat4::translation((mi + ma) / 2.0));
  // }
}

void MeshNode::release(filament::Engine *engine)
{
  Node::release(engine);

  _assimp.reset();
}

} // namespace fv
