#include "MotionModalScene.h"
#include "NativeMnfAssets.h"
#include "NativeMnfSelection.h"
#include <QCache>
#include <QMutex>
#include <QMutexLocker>
#include <Eigen/Geometry>
#include <cmath>

namespace MxMotionExt::ModalScene {
namespace {
// 几何与参考位姿分开保存，避免改安装角时重复解析。工作线程预读，缓存不持有模型对象。
QMutex cacheLock;
QCache<QString,SurfacePtr> surfaces(96*1024);
SurfacePtr cached(const QString& name)
{
    QMutexLocker guard(&cacheLock);
    const auto* item=surfaces.object(name);
    return item?*item:SurfacePtr{};
}
SurfacePtr parse(const QString& name,const QString& path,const QJsonObject& def,QString& error)
{
    MotionOcc::RigidFlexResult preview;
    if (!MotionOcc::readMnfSelection(path,def,preview,error)) return {};
    auto data=std::make_shared<Surface>();
    data->points=std::move(preview.referenceNodes);
    data->triangles=std::move(preview.surfaceTriangles);
    if (data->points.empty() || data->points.size()%3 || data->triangles.size()%3) {
        error="柔性体表面拓扑不完整，请核对模态文件";return {};
    }
    for (const auto id:data->triangles) if (id<0 || size_t(id)>=data->points.size()/3) {
        error="模态表面包含失效节点，请核对模态文件";return {};
    }
    const auto bytes=data->points.size()*sizeof(double)+data->triangles.size()*sizeof(int);
    if (bytes>96*1024*1024) {error="模态表面过大，请减少导出的显示节点";return {};}
    QMutexLocker guard(&cacheLock);
    surfaces.insert(name,new SurfacePtr(data),int(bytes/1024)+1);
    return data;
}
} // namespace
bool prepare(const MotionOcc::NativeMotionDocument& doc,QString& error)
{
    for (const auto& item:doc.collection("importedMnfBodies")) {
        const auto def=item.toObject();
        const auto name=def["mnfFile"].toString();
        if (!def["enabled"].toBool(true) || !MotionOcc::NativeMnfAssets::contains(doc.root,name)) continue;
        // 即使表面命中缓存也须检查本次选阶，不能让同一文件的旧设置掩盖错误。
        if (!parse(name,doc.assetPath(name),def,error)) return false;
    }
    return true;
}

SurfacePtr surface(const QJsonObject& files,const QJsonObject& def)
{
    const auto name=def["mnfFile"].toString();
    if (!files.contains(name) || name!="modal-"+def["sourceModalDigest"].toString()+".mnf") return {};
    if (auto mesh=cached(name)) return mesh;
    // 切换视口时若几何缓存已淘汰，仅从原工程核验后的附件恢复。
    const auto text=files.value(name).toString();
    if (text.isEmpty() || text.size()>4*((MotionOcc::NativeMnfAssets::maxBytes+2)/3)) return {};
    const auto bytes=QByteArray::fromBase64(text.toLatin1());
    if (MotionOcc::NativeMnfAssets::fileName(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256))!=name) return {};
    QTemporaryDir work;
    QFile file(work.filePath("shape.mnf"));
    if (!work.isValid() || !file.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
        file.write(bytes)!=bytes.size() || !file.flush()) return {};
    file.close();
    QString error;
    return parse(name,file.fileName(),def,error);
}

void transform(const Surface& mesh,const QJsonObject& def,std::vector<double>& points)
{
    using Vec=Eigen::Vector3d;
    const auto p=def["referenceTranslationMm"].toArray(),ang=def["referenceEuler321Deg"].toArray();
    if (p.size()!=3 || ang.size()!=3) return;
    const Vec origin(p[0].toDouble(),p[1].toDouble(),p[2].toDouble());
    constexpr double rad=.01745329251994329577;
    const Eigen::Matrix3d rotation=(Eigen::AngleAxisd(ang[2].toDouble()*rad,Vec::UnitZ())*
        Eigen::AngleAxisd(ang[1].toDouble()*rad,Vec::UnitY())*
        Eigen::AngleAxisd(ang[0].toDouble()*rad,Vec::UnitX())).toRotationMatrix();
    points.resize(mesh.points.size());
    for (size_t i=0;i<points.size();i+=3) {
        const Eigen::Map<const Vec> local(mesh.points.data()+i);
        Eigen::Map<Vec> world(points.data()+i);
        world=origin+rotation*local;
    }
}
} // namespace MxMotionExt::ModalScene
