#include "MxMotionPackage.h"

#include <BinTools.hxx>
#include <Standard_Failure.hxx>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QtGui/private/qzipreader_p.h>
#include <QtGui/private/qzipwriter_p.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>

namespace MxMotionCore {
namespace {
using namespace MxGeo;
using Object = QJsonObject;
using Array = QJsonArray;
constexpr qint64 maxEntry = 512LL*1024*1024;
constexpr qint64 maxTotal = 2LL*1024*1024*1024;
constexpr int maxFiles = 32768;
const QString indexName = QStringLiteral("assembly/index.json");
const QString modelName = QStringLiteral("model.motion.json");

QString digest(const QByteArray& data) {
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

void require(bool ok, const QString& message = QStringLiteral("工程包中的装配数据不完整或存在无效引用。")) {
    if (!ok) throw message;
}

uint32_t id(const QJsonValue& v, bool zero = false) {
    const int i = v.toInt(-1);
    require(i >= (zero ? 0 : 1) && i < 0x7ffffffe);
    return uint32_t(i);
}
int bounded(const QJsonValue& value, int maximum) {
    const int n = value.toInt(-1);
    require(n >= 0 && n <= maximum);
    return n;
}
double number(const QJsonValue& v) {
    require(v.isDouble() && std::isfinite(v.toDouble()) && std::abs(v.toDouble()) <= 1.e30);
    return v.toDouble();
}
Array list(const QJsonValue& value) {
    require(value.isArray());
    return value.toArray();
}
Array xyz(QVector3D p) { return {p.x(), p.y(), p.z()}; }
QVector3D point(const QJsonValue& v) {
    const auto a = list(v);
    require(a.size() == 3);
    return {float(number(a[0])),float(number(a[1])),float(number(a[2]))};
}
Array matrix(const QMatrix4x4& m) {
    Array a;
    for (int r=0; r<4; ++r) for (int c=0; c<4; ++c) a.append(m(r,c));
    return a;
}
QMatrix4x4 pose(const QJsonValue& v) {
    auto a = list(v);
    require(a.size() == 16);
    QMatrix4x4 m;
    for (int i=0; i<16; ++i) m(i/4,i%4) = float(number(a[i]));
    require(m.isAffine() && std::isfinite(m.determinant()) && std::abs(m.determinant()) > 1e-9);
    return m;
}
Object material(const CadMaterialInfo& m) {
    return {{"id",int(m.materialId)},{"name",m.name},{"group",m.category},{"description",m.description},
            {"density",m.densityKgPerMm3},{"E",m.youngModulusMPa},{"nu",m.poissonRatio},{"yield",m.yieldStrengthMPa},
            {"damping",m.materialDamping},{"explicit",m.fromCadExplicit}};
}
CadMaterialInfo readMaterial(const Object& o) {
    CadMaterialInfo m;
    m.materialId=id(o["id"],true); m.name=o["name"].toString(); m.category=o["group"].toString();
    m.description=o["description"].toString(); m.densityKgPerMm3=number(o["density"]);
    m.youngModulusMPa=number(o["E"]); m.poissonRatio=number(o["nu"]); m.yieldStrengthMPa=number(o["yield"]);
    m.materialDamping=number(o["damping"]); m.fromCadExplicit=o["explicit"].toBool();
    return m;
}
Object datum(const DatumObject& d) {
    return {{"id",int(d.datumId)},{"type",int(d.kind)},{"name",d.name},{"planeMethod",int(d.planeMethod)},
            {"axisMethod",int(d.axisMethod)},{"visible",d.visible},{"origin",xyz(d.originWorld)},
            {"x",xyz(d.xAxis)},{"y",xyz(d.yAxis)},{"z",xyz(d.normalOrAxis)},{"offset",d.offsetMm},
            {"angle",d.angleDeg},{"width",d.halfWidthMm},{"height",d.halfHeightMm}};
}
DatumObject readDatum(const Object& o) {
    DatumObject d;
    d.datumId=id(o["id"]); d.kind=DatumKind(bounded(o["type"],2)); d.name=o["name"].toString();
    d.planeMethod=DatumPlaneMethod(bounded(o["planeMethod"],4)); d.axisMethod=DatumAxisMethod(bounded(o["axisMethod"],3));
    d.visible=o["visible"].toBool(); d.originWorld=point(o["origin"]); d.xAxis=point(o["x"]);
    d.yAxis=point(o["y"]); d.normalOrAxis=point(o["z"]); d.offsetMm=number(o["offset"]);
    d.angleDeg=number(o["angle"]); d.halfWidthMm=float(number(o["width"])); d.halfHeightMm=float(number(o["height"]));
    return d;
}
Object constraint(const AssemblyMateConstraint& m) {
    return {{"id",int(m.mateId)},{"type",int(m.kind)},{"name",m.name},{"moving",int(m.movingNodeId)},
            {"movingTopo",int(m.movingTopoKindRaw)},{"movingIndex",int(m.movingSubIndex)},
            {"movingPoint",xyz(m.movingLocalPoint)},{"movingAxis",xyz(m.movingLocalAxis)},
            {"reference",int(m.referenceNodeId)},{"referenceTopo",int(m.referenceTopoKindRaw)},
            {"referenceIndex",int(m.referenceSubIndex)},{"referencePoint",xyz(m.referenceLocalPoint)},
            {"referenceAxis",xyz(m.referenceLocalAxis)},{"datum",int(m.referenceDatumId)},
            {"value",m.offsetOrAngle},{"flip",m.flipAlignment},{"suppressed",m.suppressed},
            {"parameters",m.parameters},{"axial",m.axialOffsetEnabled},{"satisfied",m.satisfied},{"error",m.maxError}};
}
AssemblyMateConstraint readConstraint(const Object& o) {
    AssemblyMateConstraint m;
    m.mateId=id(o["id"]); m.kind=AssemblyMateKind(bounded(o["type"],int(AssemblyMateKind::EqualSpacing))); m.name=o["name"].toString();
    require(int(m.kind)!=8);
    if(o.contains("parameters")) {
        require(o["parameters"].isObject());
        m.parameters=o["parameters"].toObject();
    }
    m.movingNodeId=id(o["moving"]); m.movingTopoKindRaw=uint8_t(bounded(o["movingTopo"],7));
    m.movingSubIndex=id(o["movingIndex"],true); m.movingLocalPoint=point(o["movingPoint"]);
    m.movingLocalAxis=point(o["movingAxis"]); m.referenceNodeId=id(o["reference"],true);
    m.referenceTopoKindRaw=uint8_t(bounded(o["referenceTopo"],7)); m.referenceSubIndex=id(o["referenceIndex"],true);
    m.referenceLocalPoint=point(o["referencePoint"]); m.referenceLocalAxis=point(o["referenceAxis"]);
    m.referenceDatumId=id(o["datum"],true); m.offsetOrAngle=number(o["value"]); m.flipAlignment=o["flip"].toBool();
    m.suppressed=o["suppressed"].toBool(); m.axialOffsetEnabled=o["axial"].toBool();
    m.satisfied=o["satisfied"].toBool(); m.maxError=number(o["error"]);
    return m;
}

QByteArray readBytes(const QString& path) {
    QFile file(path);
    require(file.open(QIODevice::ReadOnly) && file.size() <= maxEntry, QStringLiteral("工程附件不存在或过大。%1").arg(QFileInfo(path).fileName()));
    const auto bytes = file.readAll();
    require(bytes.size() == file.size());
    return bytes;
}
void writeBytes(const QString& path, const QByteArray& data) {
    QFile file(path);
    require(data.size() <= maxEntry && file.open(QIODevice::WriteOnly) && file.write(data)==data.size() && file.flush(),
            QStringLiteral("工程附件写入失败，请检查磁盘空间和文件大小。%1").arg(QFileInfo(path).fileName()));
}
QString writeShape(const QDir& folder, const QString& key, const TopoDS_Shape& shape) {
    if (shape.IsNull()) return {};
    std::ostringstream stream(std::ios::binary);
    stream.imbue(std::locale::classic());
    BinTools::Write(shape, stream, false, false, BinTools_FormatVersion_CURRENT);
    require(stream.good() && stream.tellp()>0 && stream.tellp()<=maxEntry, QStringLiteral("几何数据写入失败或单件超过 512 MiB。"));
    const auto bytes = QByteArray::fromStdString(stream.str());
    writeBytes(folder.filePath("assembly/"+key+".binbrep"),bytes);
    return digest(bytes);
}
TopoDS_Shape readShape(const QDir& folder, const QString& key, const QString& hash) {
    if (hash.isEmpty()) return {};
    const auto bytes = readBytes(folder.filePath("assembly/"+key+".binbrep"));
    require(digest(bytes) == hash,QStringLiteral("工程包中几何文件校验未通过。%1").arg(key));
    std::istringstream stream(bytes.toStdString(),std::ios::binary);
    stream.imbue(std::locale::classic());
    TopoDS_Shape result;
    BinTools::Read(result,stream);
    require(!result.IsNull(),QStringLiteral("工程包中几何文件无法读取。%1").arg(key));
    return result;
}

Object feature(const QDir& folder, const PartFeatureRecord& f) {
    const auto key = "feature-" + QString::number(f.featureId);
    Array refs;
    for (const auto& r : f.topoRefs)
        refs.append(Object{{"topo",int(r.topoKindRaw)},{"index",int(r.fallbackSubIndex)},{"point",xyz(r.localAnchorPt)},
                           {"dir",xyz(r.localDirOrNormal)},{"radius",r.characteristicRadius}});
    // 跨工程仅保留特征截面和工具快照。原会话里的草图序号在新文档中没有身份含义。
    return {{"id",int(f.featureId)},{"type",int(f.kind)},{"name",f.name},{"suppressed",f.suppressed},
            {"pre",int(f.preFeatureProtoId)},{"result",int(f.resultProtoId)},
            {"parameters",Array{f.p1,f.p2,f.p3,f.p4,f.p5,f.p6}},{"modeA",f.modeA},{"modeB",f.modeB},
            {"flagA",f.flagA},{"flagB",f.flagB},{"origin",xyz(f.vecOrigin)},{"dir",xyz(f.vecDir)},{"aux",xyz(f.vecAux)},
            {"section",writeShape(folder,key+"-section",f.cachedSectionOrCurve)},
            {"tool",writeShape(folder,key+"-tool",f.cachedSpineOrTool)},{"refs",refs}};
}
PartFeatureRecord readFeature(const QDir& folder, const Object& o, uint32_t nodeId) {
    PartFeatureRecord f;
    f.featureId=id(o["id"]); f.targetNodeId=nodeId; f.kind=FeatureRecordKind(bounded(o["type"],int(FeatureRecordKind::BridgeSurface)));
    f.name=o["name"].toString(); f.suppressed=o["suppressed"].toBool(); f.preFeatureProtoId=id(o["pre"],true);
    f.resultProtoId=id(o["result"],true);
    auto p=list(o["parameters"]);
    require(p.size()==6);
    f.p1=number(p[0]); f.p2=number(p[1]); f.p3=number(p[2]); f.p4=number(p[3]); f.p5=number(p[4]); f.p6=number(p[5]);
    f.modeA=o["modeA"].toInt(); f.modeB=o["modeB"].toInt(); f.flagA=o["flagA"].toBool(); f.flagB=o["flagB"].toBool();
    f.vecOrigin=point(o["origin"]); f.vecDir=point(o["dir"]); f.vecAux=point(o["aux"]);
    const auto key = "feature-" + QString::number(f.featureId);
    f.cachedSectionOrCurve=readShape(folder,key+"-section",o["section"].toString());
    f.cachedSpineOrTool=readShape(folder,key+"-tool",o["tool"].toString());
    for (const auto& item : list(o["refs"])) {
        const auto r=item.toObject();
        f.topoRefs.push_back({uint8_t(bounded(r["topo"],7)),id(r["index"],true),point(r["point"]),point(r["dir"]),number(r["radius"])});
    }
    return f;
}

Object makeIndex(const QDir& folder, const MotionOcc::NativeMotionDocument& doc, const AssemblyDocumentSnapshot& snap) {
    Array parts, nodes, datums, mates, materials, bindings, timelines;
    QSet<uint32_t> used, leaf, instances;
    for (const auto& n : snap.nodes) {
        instances.insert(n.nodeId);
        if (!n.isSubAssembly) { used.insert(n.protoId); leaf.insert(n.nodeId); }
        nodes.append(Object{{"id",int(n.nodeId)},{"parent",int(n.parentNodeId)},{"assembly",n.isSubAssembly},{"part",int(n.protoId)},
                            {"name",n.name},{"pose",matrix(n.localTransform)},{"visible",n.visible},
                            {"color",n.colorOverride?n.colorOverride->name(QColor::HexArgb):QString()},
                            {"transparency",n.transparencyPercent},{"density",n.densityKgPerMm3},{"material",material(n.material)},
                            {"grounded",n.cadGrounded},{"source",n.cadSourceId}});
    }
    for (const auto& kv : snap.featureTimelines) {
        if (!leaf.contains(kv.first)) continue;
        const auto& t=kv.second;
        Array records;
        if (t.baseProtoId) used.insert(t.baseProtoId);
        for (const auto& f : t.features) {
            if (f.preFeatureProtoId) used.insert(f.preFeatureProtoId);
            if (f.resultProtoId) used.insert(f.resultProtoId);
            records.append(feature(folder,f));
        }
        timelines.append(Object{{"node",int(kv.first)},{"base",int(t.baseProtoId)},{"rollback",t.rollbackCount},{"records",records}});
    }
    for (const auto& p : snap.prototypes) {
        if (!used.remove(p.protoId)) continue; // 不打包删除或撤销后已无人引用的源几何。
        const auto& spec=p.primitiveSpec;
        require(!p.shape.IsNull());
        parts.append(Object{{"id",int(p.protoId)},{"name",p.name},{"color",p.defaultColor.name(QColor::HexArgb)},
                            {"primitive",int(spec.kind)},{"parameters",Array{spec.p1,spec.p2,spec.p3}},
                            {"hash",writeShape(folder,QString::number(p.protoId),p.shape)}});
    }
    require(used.isEmpty(),QStringLiteral("几何特征引用了已删除的原型，请修复后再导出。"));
    for (const auto& d : snap.datums) datums.append(datum(d));
    for (const auto& m : snap.assemblyMates) {
        require(instances.contains(m.movingNodeId) && (!m.referenceNodeId || instances.contains(m.referenceNodeId)),
                QStringLiteral("配合 %1 引用了已删除的零件。").arg(m.name));
        mates.append(constraint(m));
    }
    for (const auto& m : snap.materials) materials.append(material(m));
    for (auto it=doc.bodyPartBindings.cbegin(); it!=doc.bodyPartBindings.cend(); ++it) {
        if (it.value().isEmpty()) continue;
        require(!doc.entity("bodies",it.key()).isEmpty(),QStringLiteral("运动体 #%1 已不存在，请先修复零件关联。").arg(it.key()));
        Array ids;
        for (const int pid : it.value()) {
            require(leaf.contains(uint32_t(pid)),QStringLiteral("运动体 #%1 引用的零件 #%2 已不存在。").arg(it.key()).arg(pid));
            ids.append(pid);
        }
        bindings.append(Object{{"body",it.key()},{"nodes",ids}});
    }
    return {{"version",1},{"root",int(snap.rootNodeId)},{"parts",parts},{"nodes",nodes},{"datums",datums},
            {"materials",materials},{"mates",mates},{"bindings",bindings},{"timelines",timelines},
            {"nextNode",int(snap.nextNodeId)},{"nextPart",int(snap.nextProtoId)},{"nextDatum",int(snap.nextDatumId)},
            {"nextMate",int(snap.nextMateId)},{"nextMaterial",int(snap.nextMaterialId)},{"nextFeature",int(snap.nextFeatureId)}};
}

// 建立临时几何文档以重建拓扑索引及离散几何，全部验证通过后才替换工作区。
AssemblyDocumentSnapshot restoreIndex(const QDir& folder, const Object& index, MotionOcc::NativeMotionDocument& doc) {
    require(index["version"].toInt()==1);
    AssemblyDocumentSnapshot snap;
    snap.nextNodeId=id(index["nextNode"]); snap.nextProtoId=id(index["nextPart"]);
    snap.nextDatumId=id(index["nextDatum"]); snap.nextMateId=id(index["nextMate"]);
    snap.nextMaterialId=id(index["nextMaterial"]); snap.nextFeatureId=id(index["nextFeature"]);
    snap.rootNodeId=id(index["root"],true);
    QSet<uint32_t> parts, datums, mates, materials, features;
    for (const auto& value : list(index["parts"])) {
        const auto p=value.toObject();
        const auto pid=id(p["id"]);
        require(!parts.contains(pid));
        parts.insert(pid);
        const auto solid=readShape(folder,QString::number(pid),p["hash"].toString());
        const QColor color(p["color"].toString());
        require(!solid.IsNull() && color.isValid());
        MxAssemblyDocument builder;
        require(builder.addCustomShapePart(0,p["name"].toString(),solid,QMatrix4x4(),color)!=0);
        auto generated=builder.captureSnapshot();
        require(generated.prototypes.size()==1);
        auto& part=generated.prototypes.front();
        part.protoId=pid; part.name=p["name"].toString(); part.defaultColor=color;
        auto params=list(p["parameters"]);
        require(params.size()==3);
        part.primitiveSpec={PrimitiveKind(bounded(p["primitive"],int(PrimitiveKind::Torus))),number(params[0]),number(params[1]),number(params[2])};
        snap.prototypes.emplace_back(std::move(part));
    }
    QMap<uint32_t,int> positions;
    for (const auto& v : list(index["nodes"])) {
        const auto o=v.toObject();
        AssemblyNode n;
        n.nodeId=id(o["id"]); n.parentNodeId=id(o["parent"],true); n.isSubAssembly=o["assembly"].toBool();
        n.protoId=id(o["part"],true); n.name=o["name"].toString(); n.localTransform=pose(o["pose"]);
        n.visible=o["visible"].toBool(); n.transparencyPercent=bounded(o["transparency"],100);
        const auto color=o["color"].toString();
        if (!color.isEmpty()) { n.colorOverride=QColor(color); require(n.colorOverride->isValid()); }
        n.densityKgPerMm3=number(o["density"]); n.material=readMaterial(o["material"].toObject());
        n.cadGrounded=o["grounded"].toBool(); n.cadSourceId=o["source"].toString();
        require(!positions.contains(n.nodeId) && (n.isSubAssembly || parts.contains(n.protoId)));
        positions[n.nodeId]=int(snap.nodes.size());
        snap.nodes.emplace_back(std::move(n));
    }
    require(positions.isEmpty() ? !snap.rootNodeId : positions.contains(snap.rootNodeId));
    for (const auto& n : snap.nodes) {
        auto parent=n.parentNodeId;
        require((n.nodeId==snap.rootNodeId)==(parent==0));
        for (int depth=0; parent; ++depth) {
            require(depth<256 && positions.contains(parent),QStringLiteral("装配层级循环、过深或父组件缺失。"));
            auto& group=snap.nodes[positions.value(parent)];
            require(group.isSubAssembly);
            if (depth==0) group.childIds.push_back(n.nodeId);
            parent=group.parentNodeId;
        }
    }
    for (const auto& v : list(index["materials"])) {
        const auto m=readMaterial(v.toObject());
        require(!materials.contains(m.materialId)); materials.insert(m.materialId);
        snap.materials.push_back(m);
    }
    for (const auto& v : list(index["datums"])) {
        const auto d=readDatum(v.toObject());
        require(!datums.contains(d.datumId)); datums.insert(d.datumId);
        snap.nextDatumId=std::max(snap.nextDatumId,d.datumId+1);
        snap.datums.push_back(d);
    }
    for (const auto& v : list(index["mates"])) {
        const auto m=readConstraint(v.toObject());
        require(!mates.contains(m.mateId) && positions.contains(m.movingNodeId)
                && (m.kind==AssemblyMateKind::FixComponent || (m.referenceDatumId ? datums.contains(m.referenceDatumId)
                    : positions.contains(m.referenceNodeId) && m.referenceNodeId!=m.movingNodeId)));
        if(m.kind==AssemblyMateKind::Symmetry || m.kind==AssemblyMateKind::EqualSpacing) {
            if(m.parameters.value("thirdDatum").toInt()>0)
                require(datums.contains(id(m.parameters.value("thirdDatum"))) && !m.thirdNodeId());
            else require(positions.contains(id(m.parameters.value("third"))));
        }
        mates.insert(m.mateId);
        snap.nextMateId=std::max(snap.nextMateId,m.mateId+1);
        snap.assemblyMates.push_back(m);
    }

    for (const auto& v : list(index["timelines"])) {
        const auto o=v.toObject();
        const auto nid=id(o["node"]);
        require(positions.contains(nid) && !snap.featureTimelines.count(nid));
        auto& t=snap.featureTimelines[nid];
        t.baseProtoId=id(o["base"],true);
        require(!t.baseProtoId || parts.contains(t.baseProtoId));
        t.rollbackCount=o["rollback"].toInt(-1);
        for (const auto& record : list(o["records"])) {
            auto f=readFeature(folder,record.toObject(),nid);
            require(!features.contains(f.featureId) && (!f.preFeatureProtoId || parts.contains(f.preFeatureProtoId))
                    && (!f.resultProtoId || parts.contains(f.resultProtoId)));
            features.insert(f.featureId);
            snap.nextFeatureId=std::max(snap.nextFeatureId,f.featureId+1);
            t.features.push_back(std::move(f));
        }
        require(t.rollbackCount>=-1 && t.rollbackCount<=int(t.features.size()));
    }
    doc.bodyPartBindings.clear();
    for (const auto& v : list(index["bindings"])) {
        const auto o=v.toObject();
        const int bid=int(id(o["body"],true));
        require(!doc.bodyPartBindings.contains(bid) && !doc.entity("bodies",bid).isEmpty());
        auto& bound=doc.bodyPartBindings[bid];
        for (const auto& pid : list(o["nodes"])) {
            const auto nid=id(pid);
            require(positions.contains(nid) && !snap.nodes[positions.value(nid)].isSubAssembly && !bound.contains(int(nid)));
            bound.append(int(nid));
        }
    }
    return snap;
}

// 压缩包条目采用标准 CRC-32，文件长度相同也须核对内容。
quint32 entryChecksum(const QByteArray& bytes) {
    static const auto table=[] {
        std::array<quint32,256> data{};
        for (quint32 i=0;i<data.size();++i) {
            quint32 value=i;
            for(int b=0;b<8;++b) value=(value>>1)^((value&1u)?0xedb88320u:0u);
            data[i]=value;
        }
        return data;
    }();
    quint32 crc=0xffffffffu;
    for(unsigned char byte:bytes) crc=(crc>>8)^table[(crc^byte)&0xffu];
    return ~crc;
}
bool safeRelative(const QString& rel) {
    if (rel.isEmpty() || rel.contains(':') || rel.contains('\\') || rel.contains(QChar(0))
        || QDir::isAbsolutePath(rel) || QDir::cleanPath(rel)!=rel) return false;
    const auto segments=rel.split('/');
    static const QRegularExpression device(QStringLiteral("^(con|prn|aux|nul|com[0-9]|lpt[0-9])([.]|$)"),QRegularExpression::CaseInsensitiveOption);
    for (const auto& seg : segments)
        if (seg.isEmpty() || seg.endsWith('.') || seg.endsWith(' ') || device.match(seg).hasMatch()) return false;
    return true;
}
void checkAssets(const MotionOcc::NativeMotionDocument& doc, const QDir& folder) {
    const auto check=[&](const QString& name, const QString& attr) {
        for (const auto& v : doc.collection(name)) {
            const auto rel=v.toObject()[attr].toString();
            if (rel.isEmpty()) continue;
            require(safeRelative(rel) && QFileInfo(folder.filePath(rel)).isFile(),
                    QStringLiteral("工程附件不存在或路径无效。%1").arg(rel));
        }
    };
    check("importedMnfBodies","mnfFile");
    check("autoFlexBodies","meshFile");
}

void createArchive(const QDir& folder, const QString& staged, const QString& target) {
    QZipWriter zip(staged);
    require(zip.isWritable(),QStringLiteral("无法创建临时工程包。"));
    qint64 total=0;
    int count=0;
    QDirIterator items(folder.absolutePath(),QDir::Files | QDir::NoSymLinks,QDirIterator::Subdirectories);
    while (items.hasNext()) {
        const QString file=items.next();
        const auto rel=folder.relativeFilePath(file);
        total+=QFileInfo(file).size();
        require(++count<=maxFiles && total<=maxTotal && safeRelative(rel),
                QStringLiteral("工程包超出 2 GiB 或 32768 个附件，或存在无效文件名。"));
        zip.addFile(rel,readBytes(file));
        require(zip.status()==QZipWriter::NoError,QStringLiteral("压缩工程文件失败。%1").arg(rel));
    }
    zip.close();
    require(zip.status()==QZipWriter::NoError,QStringLiteral("写入压缩目录失败。"));
    QFile input(staged);
    QSaveFile dst(target);
    dst.setDirectWriteFallback(false);
    require(input.open(QIODevice::ReadOnly) && dst.open(QIODevice::WriteOnly),QStringLiteral("无法写入工程包。%1").arg(target));
    while (!input.atEnd()) {
        auto block=input.read(1024*1024);
        require(!block.isEmpty() && dst.write(block)==block.size(),QStringLiteral("写入工程包失败，请检查磁盘空间。"));
    }
    require(input.error()==QFile::NoError && input.pos()==input.size() && dst.commit(),QStringLiteral("保存工程包失败，原文件未替换。"));
}

template<class F> bool checked(QString& error, F task) {
    error.clear();
    try { task(); return true; }
    catch (const QString& message) { error=message; }
    catch (const Standard_Failure&) { error=QStringLiteral("工程包中的三维几何无法处理。"); }
    catch (const std::exception&) { error=QStringLiteral("无法处理工程数据，请检查文件及可用内存。"); }
    return false;
}
} // namespace

bool writeMotionPackage(const QString& file, const MotionOcc::NativeMotionDocument& document,
                        const MxGeo::MxAssemblyDocument& assembly, QString& error) {
    return checked(error,[&] {
        QTemporaryDir temp;
        require(temp.isValid(),QStringLiteral("无法创建临时工程目录。"));
        const QDir folder(temp.filePath("data"));
        require(folder.mkpath("assembly"));
        const auto descriptor=makeIndex(folder,document,assembly.captureSnapshot());
        const auto bytes=QJsonDocument(descriptor).toJson(QJsonDocument::Compact);
        writeBytes(folder.filePath(indexName),bytes);
        auto model=document;
        model.root["assemblyArchiveVersion"]=1;
        model.root["assemblyIndexHash"]=digest(bytes);
        QString reason;
        if (!MotionOcc::writeNativeMotionDocument(folder.filePath(modelName),model,reason,true)) throw reason;
        createArchive(folder,temp.filePath("package.zip"),file);
    });
}

bool readMotionPackageFolder(const QString& folder, MotionOcc::NativeMotionDocument& document,
                             MxGeo::AssemblyDocumentSnapshot& snapshot, QString& error) {
    return checked(error,[&] {
        require(document.root["assemblyArchiveVersion"].toInt()==1,QStringLiteral("装配工程包版本不受支持。"));
        const auto dir=QDir(folder);
        const auto bytes=readBytes(dir.filePath(indexName));
        require(digest(bytes)==document.root["assemblyIndexHash"].toString(),QStringLiteral("装配清单校验失败，未替换当前工程。"));
        checkAssets(document,dir);
        auto model=document;
        auto result=restoreIndex(dir,QJsonDocument::fromJson(bytes).object(),model);
        model.root.remove("assemblyArchiveVersion");
        model.root.remove("assemblyIndexHash");
        model.ownsTopologyCad=true;
        snapshot=std::move(result);
        document=std::move(model);
    });
}

bool extractMotionArchive(const QString& file, const QString& emptyFolder,
                          QSet<QString>& files, QString& modelPath, QString& error) {
    return checked(error,[&] {
        QZipReader zip(file);
        require(zip.isReadable(),QStringLiteral("无法打开工程或算例压缩包。%1").arg(file));
        const QDir folder(emptyFolder);
        require(folder.exists() && folder.isEmpty());
        QSet<QString> names;
        QStringList candidates;
        qint64 total=0;
        const auto entries=zip.fileInfoList();
        require(entries.size()<=maxFiles);
        for (const auto& entry : entries) {
            if (entry.isDir) continue;
            const QString path=entry.filePath;
            const auto lower=path.toCaseFolded();
            require(entry.isFile && !entry.isSymLink && safeRelative(path) && !names.contains(lower),
                    QStringLiteral("包内文件名重复或无效。%1").arg(path));
            names.insert(lower);
            require(entry.size>=0 && entry.size<=maxEntry && (total+=entry.size)<=maxTotal,
                    QStringLiteral("压缩包超过解压上限，单文件 512 MiB，合计 2 GiB。"));
            const QString dest=folder.filePath(path);
            require(QDir().mkpath(QFileInfo(dest).absolutePath()));
            auto bytes=zip.fileData(path);
            // 一些旧版文件以反斜杠记录目录。读取器列出规范化路径，却按包内原名查找内容。
            // 仅改变查找键，磁盘目标始终采用上面检查过的规范化相对路径。
            if(bytes.isEmpty() && entry.size>0 && path.contains('/'))
                bytes=zip.fileData(QString(path).replace('/','\\'));
            require(bytes.size()==entry.size && zip.status()==QZipReader::NoError,QStringLiteral("读取文件失败。%1").arg(path));
            require(entryChecksum(bytes)==entry.crc,QStringLiteral("包内文件校验失败。%1").arg(path));
            writeBytes(dest,bytes);
            files.insert(path);
            files.insert(QFileInfo(dest).fileName());
            if (lower.endsWith(".motion.json") || lower.endsWith(".mxmotion")) candidates.append(dest);
            else if (lower.endsWith(".json") && !lower.endsWith(".schema.json") && lower!=indexName) {
                const auto peek=QJsonDocument::fromJson(bytes).object();
                if (peek.contains("motionData") || peek.contains("format")) candidates.append(dest);
            }
        }
        zip.close();
        require(!candidates.isEmpty(),QStringLiteral("压缩包中未找到多体运动模型。"));
        if (files.contains(indexName)) {
            require(files.contains(modelName) && QFileInfo::exists(folder.filePath(modelName)));
            modelPath=folder.filePath(modelName);
        } else {
            const auto score=[](const QString& path) {
                const auto name=QFileInfo(path).fileName().toLower();
                if (name.endsWith(".mxmotion")) return 0;
                if (name.endsWith(".motion.json")) return name.startsWith("00_") ? 2 : 1;
                return 3;
            };
            std::sort(candidates.begin(),candidates.end(),[&](const QString& a,const QString& b) {
                return score(a)==score(b) ? a<b : score(a)<score(b);
            });
            modelPath=candidates.first();
        }
    });
}
} // namespace MxMotionCore
