#pragma once
#include "NativeCableEdge.h"
#include "MotionCableRouteDrag.h"
#include <QJsonObject>
#include <QList>
#include <QPointer>
#include <functional>

class QVBoxLayout;
namespace MechMainWindow { class mPointPickerWidget; class mDirectionSelectorWidget; }

namespace MxMotionExt {
// 由宿主统一结束拾取并提交修改。回调仅携带真实修改前后的记录，避免覆盖树上的重命名。
using CableFocus = std::function<void(int)>;
using CableRead = std::function<QJsonObject()>;
using CableUpdate = std::function<void(const QJsonObject&,const QJsonObject&)>;
struct CableEdgeAccess {
    CableRoutingView routing;
    std::function<QString(int,int,MotionOcc::CableEdge::Path&)> read;
    std::function<QString(const QJsonObject&)> verify;
    std::function<void(const MotionOcc::CableEdge::Path&)> mark;
};
void buildCableEditor(const QString& group,const QJsonObject& original,const QJsonObject& data,
                      QVBoxLayout* layout,
                      QList<QPointer<MechMainWindow::mPointPickerWidget>>& points,
                      QList<QPointer<MechMainWindow::mDirectionSelectorWidget>>& directions,
                      CableUpdate update,CableFocus focus,CableRead readProject,CableEdgeAccess edge);
}
