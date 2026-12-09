#include "IWin.h"
#include "FTScene.h"
#include "FTView.h"
#include "FTWin.h"

int IWin::loadModel(const char *file, float sz)
{
  auto scene = static_cast<fv::FTWin *>(this)->view(0)->scene();
  return scene->loadModel(file, sz);
}

void IWin::showModel(int id, bool b) 
{
  auto scene = static_cast<fv::FTWin *>(this)->view(0)->scene();
  return scene->showModel(id, b);
}

void IWin::registPick(void (*fun)(unsigned int))
{
  static_cast<fv::FTWin *>(this)->registPick(fun);
}
