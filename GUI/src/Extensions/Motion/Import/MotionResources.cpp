#include "MotionMapping_p.h"
#include <QFile>

namespace MxMotionExt::Migration {
bool validStepData(const QByteArray& content,QString& why)
{
    const auto first=content.left(1024).trimmed(),last=content.right(2048).trimmed();
    if (content.isEmpty() || content.size()>maxBytes ||
        !first.startsWith("ISO-10303-21;") || !last.endsWith("END-ISO-10303-21;") || content.contains('\0')) {
        why=QStringLiteral("STEP 头部或结尾不完整，无法使用此几何");return false;
    }
    // 只接收自包含的交换文件，不能通过外部项目引用再访问其他位置。
    const auto upper=content.toUpper();
    if (upper.contains("EXTERNALLY_DEFINED_ITEM") || upper.contains("DOCUMENT_FILE(") ||
        upper.contains("EXTERNAL_SOURCE(") || upper.contains("REFERENCE;")) {
        why=QStringLiteral("几何含外部引用，请另存为自包含的实体文件");return false;
    }
    return true;
}

namespace {
bool readStep(const QString& path,QJsonObject& part,InputFile& source,QString& why,qint64& remaining)
{
    QFile file(path);
    const QFileInfo info(file);
    const auto format=info.suffix().toLower();
    if ((format!="step" && format!="stp") || !info.isFile() || !file.open(QIODevice::ReadOnly)) {
        why=QStringLiteral("请选择可读的 STEP 实体文件");return false;
    }
    if (file.size()<=0 || file.size()>remaining) {
        why=QStringLiteral("几何为空或全部嵌入文件合计超过 32 MB，请分模型处理");return false;
    }
    auto content=file.read(remaining+1);
    if (file.error()!=QFile::NoError || content.size()!=file.size() || content.size()>remaining) {
        why=QStringLiteral("文件正在变化或读取不完整，请重新选择");return false;
    }
    if (!validStepData(content,why)) return false;
    remaining-=content.size();
    source={info.canonicalFilePath(),QCryptographicHash::hash(content,QCryptographicHash::Sha256),info.fileName()};
    part={{"file",source.label},{"digest",QString::fromLatin1(source.digest.toHex())},
          {"step",QString::fromLatin1(content.toBase64())}};
    return true;
}
} // namespace

void Mapper::linkGeometry()
{
    QVector<Entry*> resources;
    QMap<QString,QString> candidates;
    QSet<QString> surface;
    for (auto* row:rows) {
        if (row->type=="CAD_RESOURCE") resources<<row;
        if (row->type=="STYLE" && !field(*row,"GEOMETRY_NAME").isEmpty()) {
            auto key=modelPath(field(*row,"GEOMETRY_NAME"),modelName);
            const auto name=normalized(key);
            if (parts.contains(normalized(key.section('.',0,-2))) && !shapes.contains(name))
                candidates[name]=key;
        }
        if (row->type=="CONTACT" && command) {
            for (auto attr:{"I_GEOMETRY_NAME","J_GEOMETRY_NAME"}) {
                auto key=modelPath(field(*row,attr),modelName);
                const auto name=normalized(key);
                if (name.isEmpty() || shapes.contains(name)) continue;
                if (parts.contains(normalized(key.section('.',0,-2)))) {
                    surface.insert(name);
                    candidates[name]=key;
                }
            }
        }
    }
    if (resources.isEmpty() && surface.isEmpty()) return;
    if (resources.size()>1) {
        for (auto* r:resources) r->issue(QStringLiteral("多份几何的来源需分别确认，请拆分子模型后导入"));
        return;
    }
    if (candidates.isEmpty() || candidates.size()>5000) {
        for (auto* r:resources) r->issue(QStringLiteral("几何与部件缺少可核对的从属关系，请按部件导出"));
        return;
    }
    auto* descriptor=resources.isEmpty()?nullptr:resources.first();
    qint64 available=maxBytes;
    QSet<QString> assigned;
    int unresolved=0;
    for (auto it=candidates.constBegin();it!=candidates.constEnd();++it) {
        const auto& key=it.key();
        const auto& label=it.value();
        const auto owner=normalized(label.section('.',0,-2));
        const auto body=parts.value(owner);
        const auto handles=options.geometryOverrides.value(key);
        auto saved=options.storedSolids.value(key).toArray();
        QJsonObject info{{"key",key},{"label",label},{"body",body.key},{"contact",surface.contains(key)}};
        QStringList summary;
        QString error;
        if (saved.isEmpty()) for (const auto& path:handles) {
            QJsonObject piece;
            InputFile source;
            if (!readStep(path,piece,source,error,available)) break;
            const auto unique=source.path.toLower();
            if (assigned.contains(unique)) {error=QStringLiteral("同一实体文件已用于另一位置，请按装配实例分别导出");break;}
            assigned.insert(unique);
            out.inputs.append(source);
            saved.append(piece);
        }
        for (const auto& part:saved) summary << part.toObject().value("file").toString();
        if (saved.isEmpty() && error.isEmpty()) error=QStringLiteral("未指定三维实体");
        info["files"]=QJsonArray::fromStringList(summary);
        info["error"]=error;
        out.geometryLinks.append(info);
        if (!error.isEmpty()) {
            if (descriptor && !handles.isEmpty())
                descriptor->issue(shortName(body.key)+"  "+error);
            ++unresolved;
            continue;
        }
        const int id=visual.size();
        Shape bound;
        bound.source=descriptor;
        bound.kind="STEP";bound.body=body.id;
        shapes.insert(key,bound);
        partShapes[body.id] << key;
        const auto name=shortName(label);
        visual.append(QJsonObject{{"id",id},{"name",name},{"kind","STEP"},{"bodyId",body.id},{"binding",key},
            {"pieces",saved}});
        if (!body.startRotation.isIdentity(1.e-13) || body.startShift.squaredNorm()>1.e-20) {
            auto attached=visual.at(id).toObject();
            attached["initialTransform"]=QJsonObject{{"rotation",quaternion(body.startRotation)},{"shift",point(body.startShift)}};
            visual[id]=attached;
        }
        if (descriptor) descriptor->bind("shapes",id);
    }
    if (unresolved>0 && descriptor)
        descriptor->issue(QStringLiteral("有 %1 个外形未绑定，请用“关联几何”选择装配位置下的 STEP 实体").arg(unresolved));
    if (!unresolved && descriptor) descriptor->issue(
        QStringLiteral("采用已确认的装配位置实体，提交前检查实体完整性。原始特征树不随实体恢复"),false);
}
} // namespace MxMotionExt::Migration
