#pragma once
#include <QJsonObject>
#include <memory>
#include <vector>

namespace MotionOcc { struct NativeMotionDocument; }
namespace MxMotionExt::ModalScene {
// 只显示原模态网格，不生成 CAD 实体，也不把三角面用于自动碰撞。
struct Surface {
    std::vector<double> points;
    std::vector<int> triangles;
};
using SurfacePtr=std::shared_ptr<const Surface>;
bool prepare(const MotionOcc::NativeMotionDocument& doc,QString& error);
SurfacePtr surface(const QJsonObject& files,const QJsonObject& definition);
void transform(const Surface& mesh,const QJsonObject& definition,std::vector<double>& points);
} // namespace MxMotionExt::ModalScene
