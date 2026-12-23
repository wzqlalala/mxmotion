#pragma once
#include "NativeMnfPreview.h"
#include "motion/utils/Parsermnf.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <stdexcept>

namespace MotionOcc {
// 选阶顺序决定初态、结果与矩阵列的对应关系。显式列表须与源端导出的阶次一致。
inline void applyMnfModeSelection(const QJsonObject& definition,motion::utils::MnfParseOptions& options)
{
    if (!definition.contains("sourceModeIds")) return;
    const auto list=definition["sourceModeIds"].toArray();
    if (list.isEmpty() || list.size()>4096) throw std::runtime_error("模态选阶列表为空或过长");
    QSet<int> seen;
    for (const auto& value:list) {
        const int id=value.toInt(-1);
        if (id<=0 || seen.contains(id)) throw std::runtime_error("保留的模态阶次无效或重复");
        seen.insert(id);options.mode_ids.push_back(id);
    }
}

// 使用另一份文件重新建模时，旧附件的选阶、筛选结果和拓扑均不再适用。
inline void clearMnfAttachmentInfo(QJsonObject& definition)
{
    if (!definition.contains("sourceModalDigest")) return;
    for (const auto* field:{"sourceModalDigest","sourceModalFile","sourceModeIds","sourceFrequenciesHz",
                             "sourceNodeCount","sourceMnfVersion","fallbackSurfaceTriangles"})
        definition.remove(field);
}
inline bool readMnfSelection(const QString& path,const QJsonObject& definition,RigidFlexResult& result,QString& error)
{
    if (!definition.contains("sourceModeIds")) return readMnfModePreview(path,result,error);
    try {
        motion::utils::MnfParseOptions options;
        options.include_all_nodes=true;
        options.include_surface_topology=true;
        options.include_quadratic_invariants=false;
        applyMnfModeSelection(definition,options);
        const auto data=motion::utils::MotionParserMnf().Parse(path.toUtf8().toStdString(),options);
        result=makeMnfModePreview(data);
        result.modalBasis.requestedCount=result.modeCount;
        error.clear();return true;
    } catch (const std::exception&) {
        error="所选振型与模态文件不一致，请核对保留阶次";return false;
    }
}
} // namespace MotionOcc
