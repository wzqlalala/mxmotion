#include "NativeFlexExchange.h"
#include "NativeFlexInterfaces.h"
#include "NativeFlexSettings.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QLocale>
#include <QSaveFile>
#include <QTextStream>
#include <Eigen/Geometry>
#include <cmath>
#include <algorithm>
#include <exception>
#include <set>

namespace MotionOcc {

QString FlexDeckSummary::description() const {
    return QString("固定接口模态模型 · %1 节点 · %2 四面体 · %3 组共 %4 个固定节点 · %5 kg · 最多 %6 阶%7")
        .arg(nodes).arg(cells).arg(ports).arg(fixed).arg(massKg,0,'g',9).arg(modes)
        .arg(upperHz>0?QString(" · 截止 %1 Hz").arg(upperHz):QString());
}

namespace {
QString integer(int v) {return QString::number(v).rightJustified(16,' ');}
QString real(double v) {
    const int precision=v<0?8:9;
    return QString::number(v,'E',precision).rightJustified(16,' ');
}
}

static bool processDeck(const NativeFlexGeometry& g,const QString& path,FlexDeckSummary& summary,QString& error,bool preview)
{
    error.clear(); summary={};
    auto fail=[&](const QString& reason) {error=reason;return false;};
    const auto format=QFileInfo(path).suffix().toLower();
    const bool bdf=format=="bdf";
    if (!preview && !bdf && format!="inp") return fail("请使用 .bdf 或 .inp 扩展名。");
    if (g.nodes.size()<12 || g.nodes.size()%3 || g.tetrahedra.size()<4 || g.tetrahedra.size()%4)
        return fail("此构件没有完整的四节点四面体体网格。请先完成网格剖分。");
    const int nn=int(g.nodes.size()/3), nt=int(g.tetrahedra.size()/4);
    if (nn>99999999 || nt>99999999) return fail("节点或单元编号超出八位整数范围。");
    if (!(g.youngModulus>0 && g.density>0 && g.poissonRatio>-1 && g.poissonRatio<.5) ||
        !std::isfinite(g.density) || !std::isfinite(g.youngModulus)) return fail("材料属性不完整或超出范围。");
    std::vector<int> ids;
    std::set<int> uniqueIds;
    const auto source=g.definition.value("mesh").toObject().value("nodeIds").toArray();
    if (!source.isEmpty() && source.size()!=nn) return fail("源网格编号与实际网格不一致，请检查网格来源。");
    for (int n=0;n<nn;++n) {
        const int id=source.isEmpty()?n+1:source.at(n).toInt();
        if (id<=0 || id>99999999 || !uniqueIds.insert(id).second) return fail("网格节点编号重复、非正或超过八位。");
        ids.push_back(id);
    }
    const auto point=[&](int node) {return Eigen::Vector3d(g.nodes[3*node],g.nodes[3*node+1],g.nodes[3*node+2]);};
    std::vector<int> cells=g.tetrahedra;
    std::vector<bool> active(nn,false);
    double volume=0;
    for (int i=0;i<nt;++i) {
        int* t=cells.data()+4*i;
        for (int k=0;k<4;++k) {
            if (t[k]<0 || t[k]>=nn) return fail(QString("第 %1 个四面体节点越界。").arg(i+1));
            active[t[k]]=true;
        }
        const auto p=point(t[0]);
        const double jac=(point(t[1])-p).cross(point(t[2])-p).dot(point(t[3])-p);
        if (!std::isfinite(jac) || std::abs(jac)<=1.e-14) return fail(QString("第 %1 个四面体无有效体积。").arg(i+1));
        if (jac<0) std::swap(t[1],t[2]);
        volume+=std::abs(jac)/6.;
    }
    if (std::find(active.begin(),active.end(),false)!=active.end()) return fail("网格含孤立节点，请清理后重试。");
    QStringList diagnostics;
    std::vector<std::vector<int>> groups;
    try {
        groups=resolveFlexAttachmentGroups(g,diagnostics);
    } catch(const std::exception& e) {
        return fail(QString::fromUtf8(e.what()));
    } catch(const QString& message) {
        return fail(message);
    }
    // 独立接口逐组承载力矩。只检查固定节点并集会掩盖缺组、重叠或单组共线。
    if(g.independentInterfaces) {
        if(!g.interfaceJointGroups.empty() && groups.size()!=g.interfaceJointGroups.size())
            return fail("实际节点组数与运动副接口组数不一致，请检查网格、连接半径或接口分组。");
        QJsonArray patches;
        for(const auto& group:groups) {
            QJsonArray patch;
            for(int n:group)patch.append(n);
            patches.append(patch);
        }
        const auto reason=validateInterfaceNodes(patches,g.nodes);
        if(!reason.isEmpty())return fail(reason);
    }
    std::set<int> fixed;
    for (const auto& group:groups) {
        if (group.empty()) return fail("存在空接口，请检查接口分组。");
        for (int n:group) {
            if (n<0 || n>=nn) return fail("接口节点不属于当前网格。");
            fixed.insert(n);
        }
    }
    if (fixed.size()<3) return fail("固定接口模态要求至少三个不共线的附着节点，请先指定接口。");
    const auto origin=point(*fixed.begin());
    Eigen::Vector3d base=Eigen::Vector3d::Zero();
    for (int n:fixed) if ((point(n)-origin).squaredNorm()>base.squaredNorm()) base=point(n)-origin;
    if (std::none_of(fixed.begin(),fixed.end(),[&](int n){return base.cross(point(n)-origin).norm()>1.e-10*base.squaredNorm();}))
        return fail("接口节点共线，固定边界无法消除刚体转动。");
    const int modes=std::min(g.definition.value("modeCount").toInt(6),3*(nn-int(fixed.size())));
    if (modes<=0) return fail("接口约束后没有可保留的模态。");
    const auto settings=NativeFlexSettings::read(g.definition);
    if (!std::isfinite(settings.cutoff) || settings.cutoff<0) return fail("截断频率无效。");
    // 使用 N、mm、s、t，E 从 mN/mm² 转换到 MPa，密度由 kg/mm³ 转换到 t/mm³。
    const double e=g.youngModulus*.001, rho=g.density*.001, nu=g.poissonRatio;
    if(preview) {
        summary={nn,nt,int(fixed.size()),int(groups.size()),modes,volume*g.density,settings.cutoff};
        return true;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return fail(file.errorString());
    QTextStream out(&file);
    out.setCodec("UTF-8");out.setLocale(QLocale::c());out.setRealNumberPrecision(16);
    const auto note=bdf?"$ ":"** ";
    out<<note<<"MX_UNITS=N,MM,S,TONNE\n"<<note<<"FIXED INTERFACE NORMAL MODES; BODY "<<g.bodyId<<"; FLEX "<<g.id<<"\n"
       <<note<<"MASS_KG="<<volume*g.density<<"; UNDAMPED; ALL INTERFACE TRANSLATIONS FIXED\n";
    out<<note<<"MX_MODES "<<modes<<' '<<settings.cutoff<<'\n';
    if (bdf) {
        out<<"SOL 103\nCEND\nTITLE = FIXED INTERFACE MODES\nSUBCASE 1\n  SPC = 7\n  METHOD = 10\n"
           // 请求外部计算保留逐节点振型。避免把全部分量同时打印到文本报告。
           <<"  DISPLACEMENT(PLOT) = ALL\nBEGIN BULK\nPARAM,POST,-1\nPARAM,COUPMASS,-1\n"
           <<"EIGRL*  "<<integer(10)<<QString(16,' ')<<(settings.cutoff>0?real(settings.cutoff):QString(16,' '))<<integer(modes)<<"\n"
           <<"*                                                       MASS\n"
           <<"MAT1*   "<<integer(1)<<real(e)<<QString(16,' ')<<real(nu)<<"\n*       "<<real(rho)<<"\n"
           <<"PSOLID,1,1\n";
    } else {
        out<<"*HEADING\nFixed interface normal modes\n*MATERIAL,NAME=MAT1\n*ELASTIC\n"<<e<<", "<<nu
           <<"\n*DENSITY\n"<<rho<<"\n*NODE,NSET=ALLNODES\n";
    }
    for (int n=0;n<nn;++n) {
        const auto p=point(n);
        if (bdf) out<<"GRID*   "<<integer(ids[n])<<integer(0)<<real(p.x())<<real(p.y())<<"\n*       "<<real(p.z())<<"\n";
        else out<<ids[n]<<", "<<p.x()<<", "<<p.y()<<", "<<p.z()<<"\n";
    }
    if (!bdf) out<<"*ELEMENT,TYPE=C3D4,ELSET=STRUCTURE\n";
    for (int i=0;i<nt;++i) {
        if (bdf) out<<"CTETRA,";
        out<<i+1;
        if (bdf) out<<",1";
        for (int j=0;j<4;++j) out<<','<<ids[cells[4*i+j]];
        out<<'\n';
    }
    if (!bdf) out<<"*SOLID SECTION,ELSET=STRUCTURE,MATERIAL=MAT1\n,\n";
    for (int i=0;i<int(groups.size());++i) {
        const auto& patch=groups[i];
        out<<note<<"MX_PORT "<<i+1;
        if (i<int(g.interfaceJointGroups.size())) for (int j:g.interfaceJointGroups[i]) out<<" J"<<j;
        out<<'\n';
        // 重开时按源节点号还原局部接口，不借用其他分析卡片中的约束。
        for (int k=0;k<int(patch.size());++k) {
            if (k%5==0) out<<note<<"MX_PATCH "<<i+1;
            out<<' '<<ids[patch[k]];
            if (k%5==4 || k+1==int(patch.size())) out<<'\n';
        }
        if (bdf) out<<"SET1,"<<1001+i;
        else out<<"*NSET,NSET=PORT_"<<i+1<<'\n';
        for (int k=0;k<int(patch.size());++k) {
            if (bdf) {
                // 自由格式每行八个数据字段。首行 SET ID 占一个，续行可写八个节点。
                // 不足八列就换行会在长集合内部留下空字段，部分外部求解器拒读。
                if (k%8==7) out<<"\n+";
                out<<',';
            } else if (k) out<<(k%8==0?"\n":",");
            out<<ids[patch[k]];
        }
        out<<'\n';
    }
    if (bdf) {
        for (int n:fixed) out<<"SPC1,7,123,"<<ids[n]<<'\n';
        out<<"ENDDATA\n";
    } else {
        out<<"*BOUNDARY\n";
        for (int n:fixed) out<<ids[n]<<",1,3,0.\n";
        out<<"*STEP\n*FREQUENCY\n"<<modes;
        if (settings.cutoff>0) out<<",,"<<settings.cutoff;
        out<<"\n*NODE FILE\nU\n*END STEP\n";
    }
    out.flush();
    if (out.status()!=QTextStream::Ok || !file.commit()) return fail(file.errorString());
    summary={nn,nt,int(fixed.size()),int(groups.size()),modes,volume*g.density,settings.cutoff};
    return true;
}

bool inspectFlexModalDeck(const NativeFlexGeometry& g,FlexDeckSummary& summary,QString& error)
{
    return processDeck(g,{},summary,error,true);
}

bool exportFlexModalDeck(const NativeFlexGeometry& g,const QString& path,FlexDeckSummary& summary,QString& error)
{
    return processDeck(g,path,summary,error,false);
}
}
