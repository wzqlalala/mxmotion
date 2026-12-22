#pragma once
#include <QString>
#include <QMatrix4x4>
#include <cstdint>
namespace MxUi {
class MxMainWindow;
void openComponentPlacement(MxMainWindow* window);
QString previewGizmoPlacement(MxMainWindow*,uint32_t,const QMatrix4x4& target);
QString commitGizmoPlacement(MxMainWindow*,uint32_t,const QMatrix4x4& start,const QMatrix4x4& final);
}
