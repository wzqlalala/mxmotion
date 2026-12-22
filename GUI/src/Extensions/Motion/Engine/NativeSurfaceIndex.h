#pragma once
#pragma execution_character_set("utf-8")

#include <QFile>
#include <QFileInfo>
#include <QDateTime>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <algorithm>
#include <vector>

// 只索引同一层级模型中的显式节点和单元面。不追读文件引用，不把装配局部编号当成全局编号。
namespace MotionOcc {
struct NativeSurfaceIndex {
    QSet<QString> surfaces;
    QSet<QString> allNames;
    std::vector<int> nodes;
    int largestNode=0;
    QString path;
    qint64 size=0,modified=0;

    bool upToDate() const {
        const QFileInfo f(path);
        return f.exists() && f.size()==size && f.lastModified().toMSecsSinceEpoch()==modified;
    }

    bool hasNode(int id) const {
        return std::binary_search(nodes.begin(),nodes.end(),id);
    }
    bool conflict(int node) const {
        return hasNode(node) || allNames.contains(QString("MX_LOAD_UNION_%1").arg(node))
               || allNames.contains(QString("MX_LOAD_REF_%1").arg(node));
    }
};

inline bool indexNativeSurfaceModel(const QString& path,NativeSurfaceIndex& result,QString& error)
{
    result={};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {error=file.errorString();return false;}
    NativeSurfaceIndex index;
    index.path=QFileInfo(path).absoluteFilePath();
    index.size=file.size();
    index.modified=QFileInfo(file).lastModified().toMSecsSinceEpoch();
    bool nodeData=false;
    QString candidate;
    bool validSurface=false;
    int lineNumber=0;
    const QRegularExpression label(QStringLiteral("\\A[A-Z][A-Z0-9_-]{0,79}\\z"));
    const auto bad=[&](const QString& issue) {
        error=QStringLiteral("第 %1 行，%2").arg(lineNumber).arg(issue);
        return false;
    };
    const auto finish=[&] {
        if (validSurface && !candidate.isEmpty()) index.surfaces.insert(candidate);
        candidate.clear();
        validSurface=false;
    };
    QByteArray pending;
    while (!file.atEnd()) {
        auto line=file.readLine(16385);
        ++lineNumber;
        if (file.error()!=QFile::NoError) return bad(file.errorString());
        if (line.size()>=16384) return bad("行过长，请检查文件格式。");
        if (lineNumber==1 && line.startsWith("\xEF\xBB\xBF")) line.remove(0,3);
        line=line.trimmed();
        if (line.isEmpty() || line.startsWith("**")) continue;
        if (!pending.isEmpty()) {line=pending+line;pending.clear();}
        if (line.startsWith('*')) {
            finish();
            if (line.endsWith(',')) {
                if (line.size()>4096) return bad("关键字过长。");
                pending=line;
                continue;
            }
            auto fields=QString::fromLatin1(line).toUpper().split(',');
            const auto keyword=fields.takeFirst().remove(' ').remove('\t');
            nodeData=keyword=="*NODE";
            if (keyword=="*PART" || keyword=="*INSTANCE" || keyword=="*ASSEMBLY")
                return bad("请使用全局编号的单层网格文件。");
            if (keyword=="*INCLUDE" || keyword=="*NGEN" || keyword=="*NFILL" || keyword=="*NCOPY" ||
                keyword=="*NMAP" || keyword=="*SYSTEM" || keyword=="*PARAMETER")
                return bad("请展开外部引用和生成命令，并使用全局节点坐标。");
            QString name;
            bool element=true;
            for (const auto& f:fields) {
                const auto param=f.section('=',0,0).remove(' ').remove('\t');
                const auto value=f.section('=',1).trimmed();
                if (param=="INPUT" && (nodeData || keyword=="*SURFACE")) return bad("请展开外部数据。");
                if (param=="NAME" || param=="CONSTRAINTNAME") name=value;
                if (param=="TYPE" && value!="ELEMENT") element=false;
                if (param=="COMBINE" || param=="CROP") element=false;
            }
            if (!name.isEmpty() && label.match(name).hasMatch()) {
                if (keyword=="*SURFACE" && index.allNames.contains(name)) return bad("面名重复。");
                if (keyword=="*SURFACE" || keyword=="*COUPLING") index.allNames.insert(name);
                if (keyword=="*SURFACE" && element) candidate=name;
            }
        } else if (nodeData) {
            const int comma=line.indexOf(',');
            bool ok=false;
            const int id=line.left(comma).trimmed().toInt(&ok);
            if (!ok || id<1 || id>999999999 || comma<1) return bad("节点编号或节点数据无效。");
            index.nodes.push_back(id);
            index.largestNode=std::max(index.largestNode,id);
        } else if (!candidate.isEmpty()) {
            validSurface=true;
        }
    }
    if (file.error()!=QFile::NoError) return bad(file.errorString());
    if (!pending.isEmpty()) return bad("关键字续行不完整。");
    finish();
    if (index.surfaces.isEmpty()) {error=QStringLiteral("未读到有数据的单元承载面。");return false;}
    if (index.nodes.empty()) {error=QStringLiteral("没有可核对的显式节点编号。");return false;}
    std::sort(index.nodes.begin(),index.nodes.end());
    if (std::adjacent_find(index.nodes.begin(),index.nodes.end())!=index.nodes.end()) {
        error=QStringLiteral("结构文件中节点编号重复。");return false;
    }
    if (!index.upToDate()) {error=QStringLiteral("读取时网格已改变，请重新选择。");return false;}
    result=std::move(index);error.clear();
    return true;
}
} // namespace MotionOcc
