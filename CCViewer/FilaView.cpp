#define NOMINMAX
#include <Windows.h>

#include <QWidget>
#include <QFileDialog>

#include "FilaView/TWin.h"
#include "FilaView.h"


FilaView::FilaView()
{
  // setAttribute(Qt::WA_OpaquePaintEvent);
  // setAttribute(Qt::WA_NoSystemBackground);
}

void FilaView::showEvent(QShowEvent *event)
{
  QWidget::showEvent(event);

  if (!_win) {
    _win = dynamic_cast<fv::TWin *>(IWin::create(nullptr, false));
    _nativeWin = _win->exec(true);

    SetParent(HWND(_nativeWin), (HWND)winId());
    ShowWindow(HWND(_nativeWin), SW_SHOW);
  }

  moveWindow();
}

void FilaView::resizeEvent(QResizeEvent *event)
{
  QWidget::resizeEvent(event);
  if (_win) {
    moveWindow();
  }
}

void FilaView::closeEvent(QCloseEvent *event)
{
  QWidget::closeEvent(event);
  if (_win) {
    IWin::destroy(_win);
    _win = nullptr;
    _nativeWin = 0;
  }
}

void FilaView::sltOpenFile() 
{
  auto f = QFileDialog::getOpenFileName();
  if (f.isEmpty())
    return;

  _win->loadModel(f.toLocal8Bit().data(), 2.0f);
}

void FilaView::moveWindow()
{
  HWND hwnd = (HWND)_nativeWin;
  QPoint pt;
  // auto pt = mapToGlobal(QPoint(0, 0));
  MoveWindow(hwnd, pt.x(), pt.y(), width(), height(), TRUE);
}
