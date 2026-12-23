#include "NativeReducedAutoFlex.h"
#include "NativeFlexContactPorts.h"
#include "NativeFlexSettings.h"
#include "NativeMnfPreview.h"
#include "../UI/Panels/mMotionFlexBridge.h"
#include <algorithm>
#include "../UI/Panels/mMotionFlexMxExport.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QLockFile>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <set>
#include <limits>
#include <cmath>
#include <stdexcept>

namespace MotionOcc {
namespace {

[[noreturn]] void failCms(const QString& text)
{
    throw std::runtime_error(text.toStdString());
}

std::array<double, 3> jointPosition(const QJsonObject& joint)
{
    const auto origin = joint.value("origin");
    if (origin.isArray()) {
        const auto a = origin.toArray();
        return {a.at(0).toDouble(), a.at(1).toDouble(), a.at(2).toDouble()};
    }
    const auto o = origin.toObject();
    return {o.value("x").toDouble(), o.value("y").toDouble(), o.value("z").toDouble()};
}

bool stopped(const SolverCallbacks& callbacks)
{
    return callbacks.stopRequested && callbacks.stopRequested();
}

QString cachedCmsAsset(const mMotionFlexBridge::FlexInput& input, RigidFlexResult& preview,
                       const SolverCallbacks& callbacks, bool& cacheHit, std::vector<int>& masterIds)
{
    QTemporaryDir stage;
    if (!stage.isValid()) failCms(QStringLiteral("无法创建结构缩减临时目录。"));
    const QString deck = stage.filePath("body.mx");
    QString error;
    if (!mMotionFlexMxExport::exportPreparedMxForMnf(input, deck, &error, &masterIds)) failCms(error);
    const QDir solverDir(QCoreApplication::applicationDirPath() + "/mxlibi");
    const auto solver = solverDir.absoluteFilePath("MxSim.exe");
    if (!QFileInfo::exists(solver)) failCms(QStringLiteral("独立接口模态缩减需要结构求解器 %1。").arg(solver));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QFile inputFile(deck);
    if (!inputFile.open(QIODevice::ReadOnly) || !hash.addData(&inputFile))
        failCms(QStringLiteral("无法读取结构缩减输入文件。"));
    // 结构模块更新后重新缩减。同一输入的新建、保存和重开可复用已校验产物。
    for (const auto& module : solverDir.entryInfoList({"*.exe","*.dll"}, QDir::Files, QDir::Name)) {
        hash.addData(module.fileName().toUtf8());
        hash.addData(QByteArray::number(module.size()));
        hash.addData(QByteArray::number(module.lastModified().toMSecsSinceEpoch()));
    }
    const QDir cache(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/autoflex-cms");
    if (!cache.mkpath(".")) failCms(QStringLiteral("无法创建自动柔性体模态缓存目录。"));
    const auto path = cache.absoluteFilePath(QString::fromLatin1(hash.result().toHex()) + ".mnf");
    QLockFile lock(path + ".lock");
    lock.setStaleLockTime(0);
    while (!lock.tryLock(100)) {
        if (stopped(callbacks)) return {};
        if (lock.error() != QLockFile::LockFailedError)
            failCms(QStringLiteral("无法访问自动柔性体模态缓存。"));
    }
    if (stopped(callbacks)) return {};
    if (QFileInfo::exists(path) && readMnfModePreview(path, preview, error)) {
        cacheHit = true;
        return path;
    }
    QProcess process;
    process.setWorkingDirectory(stage.path());
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(solver, {"-i", QDir::toNativeSeparators(deck), "-t",
                           QString::number(qBound(1, QThread::idealThreadCount(), 8)), "-nosplash"});
    if (!process.waitForStarted(5000))
        failCms(QStringLiteral("无法启动结构缩减：%1").arg(process.errorString()));
    QByteArray tail;
    while (!process.waitForFinished(100)) {
        tail = (tail + process.readAll()).right(4096);
        if (stopped(callbacks)) {
            process.kill();
            process.waitForFinished();
            return {};
        }
    }
    if (stopped(callbacks)) return {};
    tail = (tail + process.readAll()).right(4096);
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        failCms(QStringLiteral("结构缩减失败（%1）：%2").arg(process.exitCode()).arg(QString::fromLocal8Bit(tail)));
    const auto files = QDir(stage.path()).entryInfoList({"*.mnf"}, QDir::Files);
    if (files.size() != 1 || !readMnfModePreview(files.front().absoluteFilePath(), preview, error))
        failCms(QStringLiteral("结构缩减未生成有效的 MNF：%1").arg(error));
    QFile generated(files.front().absoluteFilePath());
    QSaveFile saved(path);
    if (!generated.open(QIODevice::ReadOnly) || !saved.open(QIODevice::WriteOnly))
        failCms(QStringLiteral("无法保存模态缩减缓存。"));
    while (!generated.atEnd()) {
        if (stopped(callbacks)) return {};
        const auto block = generated.read(1024 * 1024);
        if (block.isEmpty() || saved.write(block) != block.size())
            failCms(QStringLiteral("写入模态缩减缓存失败。"));
    }
    if (!saved.commit()) failCms(QStringLiteral("无法提交模态缩减缓存。"));
    return path;
}

// 同轴共点的多副通过一个接口体传力，运动副本身不合并。旧工程的普通独立端口沿用原缩减方式。
bool inMemory(const NativeFlexGeometry& flex)
{
    const auto method=flex.definition.value("reductionMethod").toString();
    if(method=="InMemory")return true;
    if(method=="ExternalMnf")return false;
    return std::any_of(flex.interfaceJointGroups.begin(),flex.interfaceJointGroups.end(),
                       [](const auto& joints){return joints.size()>1;});
}

void prepareMemoryInterfaces(NativeFlexGeometry& flex, NativeMotionInput& work,QJsonObject& data,
                             QStringList& messages)
{
    auto patches=resolveFlexAttachmentGroups(flex,messages);
    if(patches.empty() || patches.size()!=flex.interfaceJointGroups.size())
        failCms("独立柔性接口的节点组数与连接组数不一致。");
    const auto original=std::find_if(work.bodies.begin(),work.bodies.end(),
                        [&](const auto& pb){return pb.body.id==flex.bodyId;});
    if(original==work.bodies.end())failCms("柔性体所属的运动体不存在。");
    auto bodies=data.value("bodies").toArray();
    auto joints=data.value("joints").toArray();
    int maxId=0;
    for(const auto& b:work.bodies) maxId=std::max(maxId,b.body.id);
    for(const auto& item:bodies) maxId=std::max(maxId,item.toObject()["id"].toInt());
    // 与统一工作台使用相同的边界体惯性正则项，节点的质量仍由缩减模型给出。
    const double mass=std::max(1.e-6,std::max(original->properties.massKg,1.e-4)*1.e-3/double(patches.size()));
    flex.attachGroups=std::move(patches);
    flex.attachPositions.clear();
    flex.interfaceBodyIds.clear();
    flex.independentInterfaces=flex.attachGroups.size()>1;
    if(!flex.independentInterfaces)return;
    flex.interfaceBodyIds.push_back(flex.bodyId);
    std::set<int> routed;
    for(size_t g=1;g<flex.attachGroups.size();++g) {
        const auto& nodes=flex.attachGroups[g];
        if(nodes.empty())failCms("独立柔性接口未匹配到节点。");
        Vector3d center{};
        for(int node:nodes) {
            if(node<0 || size_t(node)>=flex.nodes.size()/3)failCms("独立柔性接口节点超出网格范围。");
            for(int k=0;k<3;++k)center[k]+=flex.nodes[3*size_t(node)+k];
        }
        for(auto& x:center)x/=double(nodes.size());
        if(maxId==std::numeric_limits<int>::max())failCms("没有可用的柔性接口编号。");
        const int port=++maxId;
        PreparedBody body;
        body.body.id=port;
        body.body.name=QString("%1 · 接口 %2").arg(flex.definition.value("name").toString()).arg(g+1);
        body.body.fixed=false;
        body.properties.massKg=body.body.massKg=mass;
        body.properties.centerMm=center;
        body.properties.inertiaKgM2={1.e-8,1.e-8,1.e-8,0.,0.,0.};
        work.bodies.push_back(body);
        flex.interfaceBodyIds.push_back(port);
        bodies.append(QJsonObject{{"id",port},{"name",body.body.name},{"enabled",true},{"isFixed",false},
           {"isCustomMassProps",true},{"mass",mass},{"inertiaConvention","tensor"},
           {"centerOfMass",QJsonObject{{"x",center[0]},{"y",center[1]},{"z",center[2]}}},
           {"inertia",QJsonArray{.01,.01,.01,0.,0.,0.}}});
        for(int jid:flex.interfaceJointGroups[g]) {
            if(!routed.insert(jid).second)failCms("同一运动副重复分配到不同柔性接口。");
            bool found=false;
            for(int k=0;k<joints.size();++k) {
                auto j=joints.at(k).toObject();
                if(j.value("id").toInt(-1)!=jid || !j.value("enabled").toBool(true))continue;
                for(const auto* side:{"baseBodyId","actionBodyId"})if(j.value(side).toInt(-1)==flex.bodyId) {
                    j[side]=port;found=true;
                }
                joints[k]=j;break;
            }
            if(!found)failCms(QString("运动副 #%1 未关联到柔性体 #%2。").arg(jid).arg(flex.id));
        }
    }
    data["bodies"]=bodies;
    data["joints"]=joints;
    messages.append(QString("自动柔性体 %1 使用内存模态缩减，共 %2 组独立接口。").arg(flex.id).arg(flex.attachGroups.size()));
}

} // namespace

QJsonObject autoFlexJointBindings(const NativeFlexGeometry& flex, const std::vector<int>& masterIds)
{
    if (masterIds.size() != flex.interfaceJointGroups.size())
        failCms(QStringLiteral("自动柔性体 %1 的运动副接口数与结构缩减主节点数不一致。").arg(flex.id));
    QJsonObject bindings;
    for (size_t i = 0; i < masterIds.size(); ++i)
        for (const int joint : flex.interfaceJointGroups[i])
            bindings.insert(QString::number(joint), masterIds[i]);
    return bindings;
}

bool usesIndependentReduction(const NativeFlexGeometry& flex)
{
    return flex.definition.value("interfaceMode").toString() == QLatin1String("Independent");
}

mMotionFlexBridge::FlexInput makeAutoFlexCmsInput(const NativeFlexGeometry& source,
                                                  const NativeMotionDocument& doc)
{
    mMotionFlexBridge::FlexInput input;
    input.nodeCoords = source.nodes;
    input.tetIds = source.tetrahedra;
    const auto ids = source.definition.value("mesh").toObject().value("nodeIds").toArray();
    if (source.definition.value("meshFile").toString().isEmpty())
        for (const auto& id : ids) input.nodeGlobalIds.push_back(id.toInt());
    input.E = source.youngModulus / 1000;
    input.nu = source.poissonRatio;
    input.rho = source.density / 1000;
    input.modeCount = source.definition.value("modeCount").toInt(6);
    input.freqCutoff = NativeFlexSettings::read(source.definition).cutoff;
    QStringList messages;
    input.attachGroups = resolveFlexAttachmentGroups(source, messages);
    input.autoAttachPositions = source.attachPositions;
    if (input.autoAttachPositions.empty()) {
        for (const auto& v : doc.collection("joints")) {
            const auto j = v.toObject();
            if (j.value("actionBodyId").toInt(-1) != source.bodyId && j.value("baseBodyId").toInt(-1) != source.bodyId) continue;
            const auto p = jointPosition(j);
            input.autoAttachPositions.insert(input.autoAttachPositions.end(), p.begin(), p.end());
        }
    }
    return input;
}

bool prepareReducedAutoFlexInput(const NativeMotionInput& source, NativeMotionInput& prepared,
                                const SolverCallbacks& callbacks)
{
    if (!source.geometry || std::none_of(source.geometry->flexBodies.begin(), source.geometry->flexBodies.end(), usesIndependentReduction))
        return true;
    prepared = source;
    auto geometry = std::make_shared<NativeMotionGeometry>();
    geometry->bodyMeshes = source.geometry->bodyMeshes;
    geometry->joints = source.geometry->joints;
    geometry->preparedPressures = source.geometry->preparedPressures;
    geometry->diagnostics = source.geometry->diagnostics;
    auto data = prepared.document.root.value("motionData").toObject();
    auto imports = data.value("importedMnfBodies").toArray();
    std::set<int> ids;
    for (const auto& v : imports) ids.insert(v.toObject().value("id").toInt());
    int temporaryId = 0;
    for (const auto& flex : source.geometry->flexBodies) {
        if (!usesIndependentReduction(flex)) { geometry->flexBodies.push_back(flex); continue; }
        if (stopped(callbacks)) return false;
        validateContactPorts(source.document, flex.bodyId,
                             std::max(flex.interfaceJointGroups.size(), flex.attachGroups.size()));
        if(inMemory(flex)) {
            geometry->flexBodies.push_back(flex);
            prepareMemoryInterfaces(geometry->flexBodies.back(),prepared,data,geometry->diagnostics);
            continue;
        }
        RigidFlexResult preview;
        bool hit = false;
        std::vector<int> masterIds;
        const auto path = cachedCmsAsset(makeAutoFlexCmsInput(flex, source.document), preview, callbacks, hit, masterIds);
        if (path.isEmpty()) return false;
        std::set<int> nodeIds(preview.sourceNodeIds.begin(), preview.sourceNodeIds.end());
        for (int master : masterIds)
            if (!nodeIds.count(master)) failCms(QStringLiteral("结构缩减缺少接口主节点 %1。").arg(master));
        while (ids.count(temporaryId)) ++temporaryId;
        ids.insert(temporaryId);
        const auto damping = NativeFlexSettings::read(flex.definition);
        const QString modalAnalysisMode = flex.definition.value("modalAnalysisMode").toString(QStringLiteral("NormalModes"));
        QJsonObject row{{"id", temporaryId}, {"enabled", true},
                        {"targetBodyId", flex.bodyId}, {"name", flex.definition.value("name")},
                        {"mnfFile", path}, {"jointBindings", autoFlexJointBindings(flex, masterIds)},
                        {"quadraticInvariants", false},
                        {"modalAnalysisMode", modalAnalysisMode},
                        {"sourceAutoFlexId", flex.id}};
        damping.write(row, true);
        geometry->reducedAutoFlexSources.emplace(temporaryId, flex);
        imports.append(row);
        geometry->diagnostics.append(QStringLiteral("自动柔性体 %1：%2模态缩减（%3），%4 个接口组，%5 个广义主模态。")
            .arg(flex.id).arg(hit ? QStringLiteral("复用") : QStringLiteral("完成"))
            .arg(modalAnalysisMode == QLatin1String("ResidualVector") ? QStringLiteral("含残余矢量增广") : QStringLiteral("常规模态"))
            .arg(flex.interfaceJointGroups.size()).arg(preview.modalBasis.frequenciesHz.size()));
    }
    data["importedMnfBodies"] = imports;
    prepared.document.root["motionData"] = data;
    prepared.geometry = geometry;
    return true;
}

} // namespace MotionOcc
