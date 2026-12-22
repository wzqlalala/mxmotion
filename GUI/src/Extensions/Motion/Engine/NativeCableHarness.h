#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCableRouteShape.h"
#include "NativeMotionCables.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace MotionOcc {
namespace Harness {
inline int elements(const QJsonObject& line) { return line.value("elementCount").toInt(10); }
inline bool active(const QJsonObject& line) { return line.value("enabled").toBool(true); }
inline bool hasLinks(const QJsonObject& line) {
    return line.contains("harnessBranch") || line.contains("harnessGuides") || line.contains("cableContacts");
}
inline bool refersTo(const QJsonObject& line,int id) {
    if (id<0) return false;
    if (line.value("harnessBranch").toObject().value("mainId").toInt(-1)==id) return true;
    for (const auto& c:line.value("cableContacts").toArray())
        if (c.toObject().value("otherId").toInt(-1)==id) return true;
    return false;
}
inline bool coupled(const QJsonObject& line,const QJsonArray& lines) {
    if (line.contains("harnessBranch") || !line.value("harnessGuides").toArray().isEmpty() ||
        !line.value("cableContacts").toArray().isEmpty()) return true;
    for (const auto& v:lines)
        if (active(v.toObject()) && refersTo(v.toObject(),line.value("id").toInt(-1))) return true;
    return false;
}

inline QString title(const QJsonObject& line) {
    const auto s=line.value("name").toString().trimmed();
    return s.isEmpty()?QStringLiteral("线缆 #%1").arg(line.value("id").toInt(-1)):s;
}
inline QJsonObject point(const motion::MotionVector<>& p) {
    return {{"x",p.x()},{"y",p.y()},{"z",p.z()}};
}
inline bool vector(const QJsonValue& value,motion::MotionVector<>& out) {
    const auto v=value.toObject();
    if (!v.value("x").isDouble() || !v.value("y").isDouble() || !v.value("z").isDouble()) return false;
    out=motion::MotionVector<>(v.value("x").toDouble(),v.value("y").toDouble(),v.value("z").toDouble());
    return std::isfinite(out.Length());
}

// 安装采样与求解共用，路径控制点编号不能替代有限元节点编号。
struct Installation {
    std::vector<motion::MotionVector<>> nodes;
    QSet<int> fixed;
    bool free(int i) const {return i>=0 && i<int(nodes.size()) && !fixed.contains(i);}
};
inline Installation installation(const QJsonObject& line) {
    Installation data;
    const int n=elements(line);
    if (n<2 || n>64) return data;
    std::vector<std::pair<int,int>> clamps;
    try {
        data.nodes=motion::fea::sampleCablePath(cablePathDefinition(line),n+1,nullptr,&clamps);
    } catch (const std::exception&) {return {};}
    if (data.nodes.size()!=std::size_t(n+1)) return {};
    if (line.value("endConditionI")!="Free") data.fixed.insert(0);
    if (line.value("endConditionJ")!="Free") data.fixed.insert(n);
    for (const auto& c:clamps) data.fixed.insert(c.second);
    return data;
}

inline double contactRadiusMm(const QJsonObject& line) {
    if (line.value("sectionMode")=="DirectRigidity") return .5*line.value("inspectionDiameter").toDouble();
    if (line.value("sectionMode")=="Rectangular") return 0.;
    return .5*line.value("outerDiameter").toDouble();
}

inline QString guideIssue(const QJsonObject& g) {
    const auto mode=g.value("mode").toString();
    if (mode!="Slide" && mode!="Pivot" && mode!="Clamp")
        return QStringLiteral("请选择直线导向、铰接或固接。");
    motion::MotionVector<> axis;
    if ((mode=="Slide" || g.contains("axis")) && (!vector(g.value("axis"),axis) || !(axis.Length()>1.e-10)))
        return QStringLiteral("请指定有效的导向轴。");
    return {};
}

inline QString contactIssue(const QJsonObject& p) {
    auto valid=[&](const char* key,bool positive) {
        const auto v=p.value(key);
        return v.isDouble() && std::isfinite(v.toDouble()) && (positive?v.toDouble()>0.:v.toDouble()>=0.);
    };
    if (p.contains("enabled") && !p.value("enabled").isBool()) return QStringLiteral("接触开关需要布尔值。");
    if (!valid("stiffness",true)) return QStringLiteral("接触刚度应大于零。");
    if (!valid("damping",false)) return QStringLiteral("接触阻尼应为非负数。");
    if (!valid("ramp",true)) return QStringLiteral("阻尼渐入深度应大于零。");
    if (p.contains("friction") && !valid("friction",false)) return QStringLiteral("滑动摩擦系数应为非负数。");
    if ((p.value("friction").toDouble()>0. || p.contains("transitionSpeed")) && !valid("transitionSpeed",true))
        return QStringLiteral("摩擦过渡速度应大于零。");
    return {};
}

// 导入、属性应用和内存工程直接批算均走这一入口。允许编辑器用草稿替换当前线验证。
inline QString issue(const QJsonArray& lines,const QJsonArray& bodies,const QJsonObject& draft={}) {
    QHash<int,QJsonObject> lineById;
    QList<int> order;
    bool any=false;
    const int change=draft.value("id").toInt(-1);
    for (const auto& v:lines) {
        QJsonObject l=v.toObject();
        const int id=l.value("id").toInt(-1);
        if (id>=0 && id==change) l=draft;
        any=any || hasLinks(l);
        lineById.insert(id,l);
        order.push_back(id);
    }
    if (change>=0 && !lineById.contains(change)) {
        any=any || hasLinks(draft);
        lineById.insert(change,draft);
        order.push_back(change);
    }
    if (!any) return {};
    QSet<int> supports;
    supports.insert(-1);
    for (const auto& v:bodies) {
        const auto b=v.toObject();
        if (active(b)) supports.insert(b.value("id").toInt(-2));
    }
    QHash<int,int> parent;
    std::set<std::pair<int,int>> pairs;
    for (const int id:order) {
        const auto line=lineById.value(id);
        if (!hasLinks(line)) continue;
        const auto error=[&](const QString& message){return title(line)+QStringLiteral("，")+message;};
        if (active(line) && line.value("dynamicStart")=="Equilibrium")
            return error("参与线束连接或线间接触时，请将动力学初态设为安装姿态。");
        if ((line.contains("harnessBranch") || line.contains("harnessGuides")) && line.value("formulation")=="ANCFCable")
            return error("分支和导向夹具需要共旋梁。");
        if (line.contains("harnessGuides") && !line.value("harnessGuides").isArray())
            return error("导向夹具应为列表。");
        const auto guides=line.value("harnessGuides").toArray();
        if (!guides.isEmpty()) {
            const auto path=installation(line);
            QSet<int> used;
            for (int i=0;i<guides.size();++i) {
                const auto g=guides.at(i).toObject();
                const int node=g.value("node").toInt(-1);
                const auto msg=[&](const QString& why){return error(QStringLiteral("夹具 %1，%2").arg(i+1).arg(why));};
                const auto why=guideIssue(g);
                if (!why.isEmpty()) return msg(why);
                if (g.value("elementCount").toInt(-1)!=elements(line))
                    return msg("离散数量已改变，请重新选择夹持节点。");
                if (!path.free(node) || used.contains(node))
                    return msg("节点无效或已夹持，请选择未约束的节点。");
                if (!supports.contains(g.value("bodyId").toInt(-2)))
                    return msg("找不到可用的支承运动体。");
                used.insert(node);
            }
        }
        if (line.contains("harnessBranch")) {
            const auto br=line.value("harnessBranch").toObject();
            const int ref=br.value("mainId").toInt(-1);
            const auto main=lineById.value(ref);
            if (ref<0 || ref==id || main.isEmpty() || (active(line) && !active(main)))
                return error("请指定另一条可用的主线。");
            if (main.value("formulation")=="ANCFCable") return error("主线需要共旋梁。");
            if (active(line) && main.value("dynamicStart")=="Equilibrium")
                return error("请将主线的动力学初态设为安装姿态。");
            const auto end=br.value("end").toString();
            if ((end!="I" && end!="J") || (br.value("mode")!="Pivot" && br.value("mode")!="Weld"))
                return error("请检查分支端和连接方式。");
            if (line.value("endCondition"+end)!="Free")
                return error("分支端已有安装约束。请重新连接支线。");
            for (const auto& g:guides) if (g.toObject().value("node").toInt(-1)==(end=="I"?0:elements(line)))
                return error("分支端不能同时作为导向夹持点。");
            const int k=br.value("mainNode").toInt(-1);
            if (br.value("mainElements").toInt(-1)!=elements(main) || k<=0 || k>=elements(main))
                return error("主线离散已变化或节点无效，请重选主线内点。");
            const auto path=installation(main);
            if (!path.free(k)) return error("主线该处已有夹持约束，请重选分支点。");
            for (const auto& g:main.value("harnessGuides").toArray()) if (g.toObject().value("node").toInt(-1)==k)
                return error("主线节点已用作导向夹具。");
            motion::MotionVector<> pt;
            if (!vector(line.value("local"+end),pt) || !((pt-path.nodes[k]).Length()<1.e-7))
                return error("支线端与主线节点不重合。请在分支中重新对齐。");
            parent.insert(id,ref);
        }
        if (line.contains("cableContacts") && !line.value("cableContacts").isArray())
            return error("线间接触应为列表。");
        const auto contacts=line.value("cableContacts").toArray();
        for (int i=0;i<contacts.size();++i) {
            const auto c=contacts.at(i).toObject();
            const int ref=c.value("otherId").toInt(-1);
            const auto other=lineById.value(ref);
            const auto msg=[&](const QString& why){return error(QStringLiteral("接触 %1，%2").arg(i+1).arg(why));};
            if (ref<0 || other.isEmpty() || (active(line) && !active(other))) return msg("请选择可用的另一条线或自身。");
            if (!pairs.emplace(std::min(id,ref),std::max(id,ref)).second) return msg("两条线之间已设置接触，请勿重复。");
            if (ref==id && elements(line)<3) return msg("自身接触至少需要三个单元。");
            if (active(line) && other.value("dynamicStart")=="Equilibrium") return msg("请将另一条线的动力学初态设为安装姿态。");
            if (!(contactRadiusMm(line)>0.) || !(contactRadiusMm(other)>0.))
                return msg("请选择圆截面，或为直接输入刚度的线缆设置检查外径。");
            if (c.value("friction").toDouble()>0. && (line.value("formulation")=="ANCFCable" || other.value("formulation")=="ANCFCable"))
                return msg("滑动摩擦仅适用于两条共旋梁。");
            const auto why=contactIssue(c);
            if (!why.isEmpty()) return msg(why);
        }
    }
    QSet<int> done;
    for (int i:order) {
        QSet<int> seen;
        while (parent.contains(i) && !done.contains(i)) {
            if (seen.contains(i)) return title(lineById.value(i))+"，主线与支线形成循环连接。";
            seen.insert(i);
            i=parent.value(i);
        }
        done.unite(seen);
    }
    for (const auto& pair:pairs) {
        const int a=pair.first,b=pair.second;
        const auto brA=lineById.value(a).value("harnessBranch").toObject();
        const auto brB=lineById.value(b).value("harnessBranch").toObject();
        if (a!=b && (parent.value(a,-1)==b || parent.value(b,-1)==a ||
            (parent.contains(a) && parent.value(a)==parent.value(b,-1) && brA.value("mainNode")==brB.value("mainNode"))))
            return title(lineById.value(a))+" 与 "+title(lineById.value(b))+" 共享分支点，请移除这两条线之间的接触。";
    }
    return {};
}
} // namespace Harness
} // namespace MotionOcc
