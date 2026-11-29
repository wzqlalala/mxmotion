#include "mPost3DResult.h"

//视口命名协议（仅头文件纯函数；初始视口显示名接管见 slot_finishedImportFiles 尾部）
#include "mPostViewportNaming.h"

#include <QFormLayout>
#include <QCoreApplication>
#include <QDir>
#include <QApplication>
#include <QCollator>
#include <QRadioButton>
#include <QElapsedTimer>
#include <QFile>
#include <QDateTime>
#include <QDoubleValidator>
#include <QListWidget>
#include <QStyle>
#include <iostream>
#include <fstream>
#include <algorithm>
#include <array>
#include <cmath>

#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"
#include "mDockLayoutManager.h"
#include "mViewTreeFunction.h"

//MxFunctions
#include "mGlobalSignals.h"
#include "mContainerOperation.h"
#include "mAppConfiguration.h"
#include "mCommonFunctions.h"   // S5：G5 台账寻址助手（PostCommon）

//BasicData
#include "mPhysicalFieldEnum.h"
#include "mCaseBase.h"
#include "mCaseManager.h"

//Post
#include "mIMxdbFile1.h"
#include "mPostBridgeAttach.h"   // X1 1d-D: V2 render-session dispatch (attachPostModelDispatch)
#include "mPostEnumType.h"          // X1 件3：oneCaseInfo 工况信息迁入存续头（_caseInfos 全型消费）
// P4-b 活跃组 T2a 换源引入：工况/帧名/派生/变量元数据族改吃 q（PostCorpusQuery）
#include "mIMxdbFileNewChain.h"          // findPostCorpusQuery（db 键发放面）
#include "PostBridge/PostCorpusQuery.h"  // q 薄壳查询接口（帧/派生族）
#include "mPostCorpusUiHelpers.h"        // qCaseGroups/qFrameDisplayName/qFirstVariableEntry 等共享件
#include "mMxdbThread.h"
// 2026-11 native 重启：商软五格式导入线程（corpus 会话登记形态）
#include "NativeReadersIO/mIONativeFile.h"
#include "CameraManager.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/view/REBUILD_PostRend.h"
#include "mxr/view/REBUILD_PostRender.h"
#include "mxr/view/REBUILD_PostModelRender.h"
#include "mxr/view/mPostFrameText.h"
#include <InteractionCore/InteractionSystem.h>
#include <InteractionCore/Dialog/Legend/CLegendEditorWidget.h>
#include "PostViewportWidget.h"
#include "mxr/view/REBUILD_PostOneFrameRender.h"

//（mPostSlider 已迁移共享库为 MxFunctions::mSlider——V1.3 云图面板收敛）
#include "mPostRealtimeAnimWidget.h"

//v1.4（anim-tab-v13）QToolBar 化：工具栏壳=mCenterMainWindow::initAnimToolBar 预创建，
//经 MechCommon::animToolBarProvider 取壳回挂（provider 通道先例=viewDisplayBarProvider，
//mCenterMainWindow.cpp:112-114 注册/mDockLayoutManager 消费）；原 ADS dock 承载
//（CDockManager 落位+CDockWidget 包裹）随形态退役
#include "mCenterWindowProvider.h"
#include <QToolBar>		//壳挂载/取用（addWidget/show）
#include <QHideEvent>	//面板退出瞬时态收口（§9 契约）
#include <QTimer>		//v1.4 初值同步延迟一拍（壳/视图树完成同步）
#include "../PreData/PickCommonFunction.h"   //UpdatePostWidgetHighlight（拾取武装态清缓冲高亮）
#include <QScreen>
#include <QGuiApplication>


//窗口
#include "mPostInfoHub.h"
#include "mPostValueProvider.h"
#include <QDateTime>      //P5-2 审计修复：装载中提示时间窗限频
#include "mPostDeformation.h"
#include "mPostVectorPlot.h"   // refreshVectorPlotIfActive（向量图跟随切帧/重绘）
#include "mPostSectionCut.h"   // refreshSectionCutIfActive（截面剖切跟随切帧/重绘/变形系数）
#include "mPostPartScopeField.h"
#include "mPostDisplayMenuFunction.h"   // applyModelColorMode（2026-11-23 模型颜色渲染：清除渲染按当前模式恢复）
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mModelData.h"
#include "mOtherFunction.h"



using namespace MxFunctions;
using namespace MIOFile;
using namespace MechCommon;
using namespace PostCommon;
using namespace PostData;
using namespace MechPreData;

namespace
{
    struct PerfTimer
    {
        QElapsedTimer timer;
        QByteArray name;
        PerfTimer(const char* n) : name(n) { timer.start(); qDebug() << "[Enter]" << name.constData(); }
        ~PerfTimer() { qDebug() << "[Exit]" << name.constData() << "took" << timer.elapsed() << "ms"; }
    };

    // S6 切变量全链诊断埋点：slot_showCloud 总闸表（RAII）——入口构造、所有 return
    // 路径（早退/兜底/正常尾）析构统一落总耗时；纯计时输出，零行为改动
    struct CloudSwitchTimer
    {
        QElapsedTimer timer;
        QString var;
        explicit CloudSwitchTimer(const QString& v) : var(v) { timer.start(); }
        ~CloudSwitchTimer()
        {
            qDebug() << "[CloudSwitch] total=" << timer.elapsed() << "ms var=" << var;
        }
    };

    // mxdb 新旧分支读数据失败的历史行为是静默（切变量无图例无颜色变化无从排查），
    // 统一落输出窗口；文案口径与 slot_showCloud native 分支一致
    void report3DReadFailure(int frame, const QString& varstr, const QString& compostr,
        const QString& postPathName)
    {
        const bool isChinese = MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
        mGlobalSignals::getInstance()->outputMessageSig(2,
            isChinese ? QStringLiteral("读取结果分量失败：帧%1，变量%2，分量%3（%4），详见调试日志")
                            .arg(frame).arg(varstr).arg(compostr).arg(postPathName)
                      : QStringLiteral("Failed to read result component: frame %1, variable %2, component %3 (%4); see the debug log for details")
                            .arg(frame).arg(varstr).arg(compostr).arg(postPathName),
            true);
    }

    // S6 读数缓存命中复核（段c）：镜像 mPostDataBase::addResultValue 的
    // _resultVarNames 登记格式（varName[+" "compoName]，mPostDataBase.cpp:1943-1950），
    // 库写侧登记格式若改动须同步此处
    QString expectedResultVarName(const QString& varstr, const QString& compostr)
    {
        const QString varName = varstr.trimmed();
        const QString compoName = compostr.trimmed();
        QString resultName = varName;
        if (!varName.isEmpty() && !compoName.isEmpty()
            && !compoName.contains(varName, Qt::CaseInsensitive))
            resultName = varName + QStringLiteral(" ") + compoName;
        return resultName;
    }

    // ===== P4-b 活跃组 T2a 换源件：工况/帧名/派生/变量元数据族 =====
    // 口径：q（postbridge::PostCorpusQuery，经 findPostCorpusQuery(filename) 领句柄）就绪
    // 时走 q 读；q 空（native/vtk 语料、201/202 旧格式单文件链、未导入——这些路径
    // 无桥会话登记）回落旧 db 直读保行为（中稳组 T3/T4 兜底先例）。探针只在
    // q 生效分支挂，旧值=同一 db 的兜底读，MXPANEL_SHADOW 未开时实参不求值。
    // 帧名约定：q 元数据不携带旧链 _frameName，共享件口径=帧名取工况内 1 起序号
    //（mPostCorpusUiHelpers.h 头注）；经典多文件链标准文件名后缀（xxx_1.mxdb 取
    // "1"）在通常命名下同为工况内序号，非常规命名的差异记 known-diff。
    // X1 件 2 终态：db 侧已退役（会话登记按名直查），以下函数只走 q 路径，
    // q 无会话时按各自默认值返回
    QStringList q3AllCaseNames(const QString& postName)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            QStringList cases;
            for (const auto& g : PostWindow::qCaseGroups(*q))
                cases << g.first;
            return cases;
        }
        return {};
    }

    QStringList q3DerivedCaseNames(const QString& postName)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            QStringList names;
            for (const auto& n : q->derivedCaseNames())
                names << QString::fromStdString(n);
            return names;
        }
        return {};
    }

    // 派生工况名下的活跃派生帧显示名（帧号升序；isDerivedFrame 精确判定 v1.4
    // 口径，元数据 caseName 匹配）。withTime=true 出"帧名:Time = 科学计数3位"
    // 完整显示串，false 只出帧名（工况内 1 起序号——与文件帧"工况内序号"规则
    // 一致，派生帧不进 qCaseGroups，qFrameDisplayName 对其退化为帧号字符串）。
    QStringList q3DerivedCaseFrameDisplayNames(const postbridge::PostCorpusQuery& q,
        const QString& cname, bool withTime)
    {
        QStringList names;
        int index = 0;
        for (int f : q.frames().ids())
        {
            if (!q.isDerivedFrame(f))
                continue;
            const postbridge::FrameMetadata* md = q.frames().metadata(f);
            if (md == nullptr || QString::fromStdString(md->caseName) != cname)
                continue;
            ++index;
            names << (withTime
                ? (QString::number(index) + QStringLiteral(":Time = ")
                    + QString::number(md->timeOrFreqValue, 'E', 3))
                : QString::number(index));
        }
        return names;
    }

    // 帧名文本→派生帧号（工况内 1 起序号比对；q3DerivedCaseFrameDisplayNames
    // 的逆查）。查无=-1。
    int q3DerivedCaseFrameNumByName(const postbridge::PostCorpusQuery& q,
        const QString& cname, const QString& frameName)
    {
        int index = 0;
        for (int f : q.frames().ids())
        {
            if (!q.isDerivedFrame(f))
                continue;
            const postbridge::FrameMetadata* md = q.frames().metadata(f);
            if (md == nullptr || QString::fromStdString(md->caseName) != cname)
                continue;
            ++index;
            if (QString::number(index) == frameName)
                return f;
        }
        return -1;
    }

    QStringList q3CaseFrameNames(const QString& postName, const QString& cname)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            QStringList fnames;
            for (const auto& g : PostWindow::qCaseGroups(*q))
            {
                if (g.first != cname) continue;
                for (int f : g.second)
                    fnames << PostWindow::qFrameDisplayName(*q, f);
            }
            //派生工况帧：工况分组只收文件帧，切到派生工况（步序列/包络物化）时
            //帧表经此补齐（帧名=组内 1 起序号，时间串 qFrameDisplayName 同款拼法）
            fnames << q3DerivedCaseFrameDisplayNames(*q, cname, true);
            return fnames;
        }
        return {};
    }

    QStringList q3CaseFrameShortNames(const QString& postName, const QString& cname)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            QStringList names;
            for (const auto& g : PostWindow::qCaseGroups(*q))
            {
                if (g.first != cname) continue;
                for (int f : g.second)
                    names << PostWindow::qFrameDisplayName(*q, f).section(':', 0, 0);
            }
            names << q3DerivedCaseFrameDisplayNames(*q, cname, false);
            return names;
        }
        return {};
    }

    // 旧口语义（mPostDataBase.cpp:494）：全帧表按帧号升序找"工况名+帧名"都匹配的
    // 首帧，返回帧号；查无=-1。q 侧等价反查：工况分组内显示名前缀（=帧名）比对，
    // 派生工况帧（分组不收）经派生帧行同规则补查。
    int q3FrameNumByCaseAndFrameName(const QString& postName, const QString& caseName, const QString& frameName)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            int hit = -1;
            for (const auto& g : PostWindow::qCaseGroups(*q))
            {
                if (g.first != caseName) continue;
                for (int f : g.second)
                {
                    if (PostWindow::qFrameDisplayName(*q, f).section(':', 0, 0) == frameName)
                    {
                        hit = f;
                        break;
                    }
                }
                if (hit > 0) break;
            }
            if (hit <= 0)
                hit = q3DerivedCaseFrameNumByName(*q, caseName, frameName);
            return hit;
        }
        return -1;
    }

    QString q3CaseNameByFrameNum(const QString& postName, int frame)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const postbridge::FrameMetadata* md = q->frames().metadata(frame);
            const QString name = (md != nullptr) ? QString::fromStdString(md->caseName) : QString();
            return name;
        }
        return {};
    }

    QString q3FrameNameByFrameNum(const QString& postName, int frame)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            // 元数据缺帧=查无此帧，旧口同判返回空串；在册帧取显示名前缀（=帧名）
            const postbridge::FrameMetadata* md = q->frames().metadata(frame);
            const QString name = (md != nullptr)
                ? PostWindow::qFrameDisplayName(*q, frame).section(':', 0, 0) : QString();
            return name;
        }
        return {};
    }

    QList<int> q3FrameIds(const QString& postName)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            QList<int> ids;
            for (int f : q->frames().ids())
                ids << f;
            return ids;
        }
        return {};
    }

    // G1 登记态读侧：某帧当前登记变量名（db 复合名格式）。共享件
    // qRegisteredResultVarName（mPostCorpusUiHelpers）的领取+探针包装：q 就绪
    // 读 valueSelectionFor 登记拼名，q 空回落 db->getResultVarNameByFrameID。
    // 消费族=读数缓存命中门/派生守卫/查询面板等值判定（V2 补登记两处例外：
    // 名字源保持 db 直读——那是 db 名向 corpus 的搬运，读 q 尚未登记的空值
    // 会把空名登记进去）。
    QString q3ResultVarNameByFrameID(const QString& postName, int frame)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const QString name = PostWindow::qRegisteredResultVarName(q.get(), frame);
            return name;
        }
        return {};
    }

    // 总帧数=活跃帧全集大小（含派生帧，R 节口径），所以取 ids().size() 而不是
    // 文件帧数 frames().count()——旧 getTotalFrameCount 同为 getFrameIds().size()。
    int q3TotalFrameCount(const QString& postName)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const int count = static_cast<int>(q->frames().ids().size());
            return count;
        }
        return 0;
    }

    double q3FrameTime(const QString& postName, int frame)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            // 旧口帧不在库返回 0.0（mPostDataBase.cpp:1601），q 侧元数据缺帧同判 0.0
            const postbridge::FrameMetadata* md = q->frames().metadata(frame);
            const double t = (md != nullptr) ? md->timeOrFreqValue : 0.0;
            return t;
        }
        return 0.0;
    }

    // 【2026-11-23 用户口径回退】q3FrameAxisIsFrequency 随模态频率轴读数（Hz 直显）
    // 退役整体删除：帧元数据 timeOrFreqType 判定无消费方

    bool q3IsDerivedFrame(const QString& postName, int frame)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const bool derived = q->isDerivedFrame(frame);
            return derived;
        }
        return false;
    }

    // 该帧变量名表：q=该帧元数据 variables 的文件序全量条目；旧口=该帧 _frameVars
    // 同序名表。两侧同源（元数据即 _frameVars 搬运产物），known-diff 见报告（R3
    // 聚合序差条目：跨帧聚合口径的 getAllVariableNames 与 frames().variableNames()
    // 仅序可能不同——本口是单帧口径，内容序一致）。
    QStringList q3VariableNamesByFrame(const QString& postName, int frame)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            QStringList vnames;
            const postbridge::FrameMetadata* md = q->frames().metadata(frame);
            if (md != nullptr)
            {
                for (const auto& v : md->variables)
                    vnames << QString::fromStdString(v.name);
            }
            return vnames;
        }
        return {};
    }

    // 以下变量四口都是"全帧扫描、首帧命中"取数（旧口逐口同构，帧锚口径收成
    // helpers qFirstVariableEntry）；查无变量旧口返回缺省 0/空表/false，q 侧同判。
    int q3VariableType(const QString& postName, const QString& var)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const postbridge::FrameVariableMetadata* entry = PostWindow::qFirstVariableEntry(*q, var);
            const int type = (entry != nullptr) ? entry->varType : 0;
            return type;
        }
        return 0;
    }

    // 文件 isMag 原值（求解器"计算矢量模"显式矢量标注；变形/向量图变量过滤的
    // 命名解耦通道，2026-11-25）。查无变量=0。
    int q3VariableIsMag(const QString& postName, const QString& var)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const postbridge::FrameVariableMetadata* entry = PostWindow::qFirstVariableEntry(*q, var);
            return (entry != nullptr && entry->isMag) ? 1 : 0;
        }
        return 0;
    }

    QStringList q3VariableCompos(const QString& postName, const QString& var)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            QStringList cnames;
            const postbridge::FrameVariableMetadata* entry = PostWindow::qFirstVariableEntry(*q, var);
            if (entry != nullptr)
                cnames = PostWindow::qCompoNamesOf(*entry);
            return cnames;
        }
        return {};
    }

    // 层表：旧口=_varLayerNames+_varLayerNames1 并集去重（toSet 序不定）；q 侧
    // helpers qLayerNamesOf 只摊平 layerNames（与 layerNames1 内容通常一致）。两侧
    // 内容一致、顺序可能不同——探针红如实记 known-diff（中稳组 T1 同款）。
    QStringList q3VariableLayer(const QString& postName, const QString& var)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            QStringList lnames;
            const postbridge::FrameVariableMetadata* entry = PostWindow::qFirstVariableEntry(*q, var);
            if (entry != nullptr)
                lnames = PostWindow::qLayerNamesOf(*entry);
            return lnames;
        }
        return {};
    }

    bool q3IsVarCompoComplex(const QString& postName, const QString& var, const QString& compo)
    {
        //判定规则抽成共享件 qCompoComplexEffective（2026-11-25 派生工况全变量
        //物化：显示链的复部下拉可用性与引擎取值的复部模式同用一条规则）
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const postbridge::FrameVariableMetadata* entry = PostWindow::qFirstVariableEntry(*q, var);
            return entry != nullptr && PostWindow::qCompoComplexEffective(*entry, compo);
        }
        return false;
    }

    // 派生帧值块读口（q v1.10 derivedValueInfo 的领取+转调；名字去首尾空白——值块
    // 的变量/分量名是物化时 trim 过的）：非派生帧/查无=false，info 不动
    bool q3DerivedValueInfo(const QString& postName, int frame, const QString& var,
        const QString& compo, postbridge::PostCorpusQuery::DerivedValueInfo* info)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        return q && q->valid()
            && q->derivedValueInfo(frame, var.trimmed().toStdString(), compo.trimmed().toStdString(), *info);
    }

    // 复部模式文本是否"实部"（空、"实部"、"Real" 同义——值层 complexPart 接受集）
    bool q3ComplexTextIsReal(const QString& text)
    {
        const QString t = text.trimmed();
        return t.isEmpty() || t == QStringLiteral("实部") || t == QStringLiteral("Real");
    }

    /*
     * 派生帧切变量的守卫与登记（slot_showCloud 与切帧读数链两处同款）。
     * 派生帧的值在内存值块里（2026-11-25 线性叠加/包络全变量物化后一帧多块，
     * 块身份=变量+分量；步序列/标量运算仍只有生成变量一块）：
     *  - 帧上登记的就是请求的变量：放行；
     *  - 不等但帧上有这个块：补登记（与图例身份治愈同参）并失效渲染侧该帧的
     *    值缓存，放行——值随登记由 valuesFor 从值块装出，不读文件；
     *  - 不等且没有这个块：输出窗提示后拦截（调用方保持当前画面）。
     * 全变量物化时每个变量只取生成时云图选的那一个层/复部（记在块上），请求的
     * 层/复部与之不同时给"不生效"提示，不拦截。
     * registeredName=该帧当前登记的变量名（q3ResultVarNameByFrameID）。
     */
    bool guardDerivedFrameVariable(const QString& postName, int frame, const QString& varstr,
        const QString& compostr, const QString& layerstr, const QString& complexstr,
        bool complexSelectable, const QString& coordinateName, const QString& registeredName)
    {
        const bool isChinese = MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
        const QString label = expectedResultVarName(varstr, compostr);
        const bool registered = registeredName == label;
        postbridge::PostCorpusQuery::DerivedValueInfo info;
        const bool present = q3DerivedValueInfo(postName, frame, varstr, compostr, &info);
        if (!registered && !present)
        {
            mGlobalSignals::getInstance()->outputMessageSig(2,
                isChinese ? QStringLiteral("派生工况没有「%1」的结果数据，无法切换。").arg(label)
                          : QStringLiteral("The derived case has no data of \"%1\"; cannot switch to it.").arg(label),
                true);
            return false;
        }
        if (!registered)
        {
            //用值块自己的名字登记：块匹配是字符串全等，下拉文本带空白时也能命中
            registerPostBridgeValueSelection(postName, frame, QString::fromStdString(info.variable),
                QString::fromStdString(info.component), layerstr, complexstr, info.varType, coordinateName);
            invalidatePostRenderValueCaches(postName, frame);
        }
        if (present)
        {
            //块上记了层名才比对（步序列/标量运算的块不记层）
            const QString blockLayer = QString::fromStdString(info.layer);
            if (!blockLayer.isEmpty() && layerstr != blockLayer)
                mGlobalSignals::getInstance()->outputMessageSig(2,
                    isChinese ? QStringLiteral("派生工况的「%1」按层「%2」生成，切换层对它不生效。").arg(label, blockLayer)
                              : QStringLiteral("Derived case \"%1\" was generated with layer \"%2\"; switching layer has no effect on it.").arg(label, blockLayer),
                    true);
            const QString blockMode = QString::fromStdString(info.complexPart);
            if (complexSelectable && !complexstr.isEmpty()
                && !(complexstr == blockMode || (q3ComplexTextIsReal(complexstr) && q3ComplexTextIsReal(blockMode))))
                mGlobalSignals::getInstance()->outputMessageSig(2,
                    isChinese ? (blockMode.isEmpty()
                            ? QStringLiteral("派生工况的「%1」按实部生成，切换复部对它不生效。").arg(label)
                            : QStringLiteral("派生工况的「%1」按复部「%2」生成，切换复部对它不生效。").arg(label, blockMode))
                              : (blockMode.isEmpty()
                            ? QStringLiteral("Derived case \"%1\" was generated with the real part; switching complex part has no effect on it.").arg(label)
                            : QStringLiteral("Derived case \"%1\" was generated with complex part \"%2\"; switching complex part has no effect on it.").arg(label, blockMode)),
                    true);
        }
        return true;
    }

    // ===== P4-b 活跃组 T2b 换源件：值读/墙/拓扑几何/失效单元族 =====
    // 口径与上段 T2a 相同：q 就绪走 q 读，q 空（native/vtk 语料、旧格式单文件链）
    // 回落旧 db 直读保行为；探针只在 q 生效分支挂，旧值=同一 db 的兜底读，
    // MXPANEL_SHADOW 未开时实参不求值。值族域口径：q 的值行键与旧 _resultDatas
    // 同域（节点域=连续号、单元域=真实单元号）；行值 q 侧 float 承载、旧链
    // double（R3 口径 1e-6 容差内，中稳组先例）。
    // 拓扑族兜底需要帧模型句柄（mPostModelData*），句柄由调用方传 nullptr 安全。

    // QVector3D 摊平成数值表进探针（宏实参里不能用花括号初始化——逗号会切开
    // 宏参数表；动画面板同款）
    QVector<double> q3ProbeVec3(const QVector3D& v)
    {
        QVector<double> out;
        out.append(v.x());
        out.append(v.y());
        out.append(v.z());
        return out;
    }

    // V2CellType 到单元维数的映射（旧 getDimOfCellType 的 q 侧等价表；桥映射
    // 无档案的 Invalid 按旧 default 分支给 0）
    int q3V2CellDim(postbridge::V2CellType type)
    {
        switch (type)
        {
        case postbridge::V2CellType::Vertex:
            return 0;
        case postbridge::V2CellType::Line:
            return 1;
        case postbridge::V2CellType::Triangle:
        case postbridge::V2CellType::Quad:
        case postbridge::V2CellType::QuadraticTriangle:
        case postbridge::V2CellType::QuadraticQuad:
            return 2;
        case postbridge::V2CellType::Tetra:
        case postbridge::V2CellType::QuadraticTetra:
        case postbridge::V2CellType::Pyramid:
        case postbridge::V2CellType::QuadraticPyramid:
        case postbridge::V2CellType::Wedge:
        case postbridge::V2CellType::QuadraticWedge:
        case postbridge::V2CellType::Hexahedron:
        case postbridge::V2CellType::QuadraticHexahedron:
            return 3;
        default:
            return 0;
        }
    }

    // 帧值装载域类型（0 节点/1 单元；未装载=-1）：q=登记值面的 varType，
    // 与旧 _resultTypes 同源（测量工具/结果路径面板同款先例）
    int q3FrameResultType(const QString& postName, int frame)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const int type = q->value(frame).varType();
            return type;
        }
        return -1;
    }

    // 帧结果值表（键域=值域 id：节点连续号/单元真实号）：q=登记值面 rows
    //（读云数据时 mIMxdbFile1 逐帧登记，逐帧最值/回看循环里每帧都有登记）；
    // flag 出参=值域类型（q varType 与旧 _resultTypes 同源）。行值 float 承载
    // 与旧 double 在 1e-6 相对容差内同值（R3 口径）。
    QHash<int, double> q3ResultDataByFrameID(const QString& postName, int frame, int& flag)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const auto view = q->value(frame);
            flag = view.varType();
            QHash<int, double> values;
            for (const auto& row : view.rows())
                values.insert(row.first, double(row.second));
            int flagOld = -1;
            return values;
        }
        return {};
    }

    // 帧最值对：旧 getMaxMinByFrameID 返回 <max,min> 且未登记帧缺省 (0,0)；
    // q 的 minMax 返回 {min,max}，这里翻回旧序、未装载翻回 (0,0) 保序等价
    QPair<double, double> q3MaxMinByFrame(const QString& postName, int frame)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            std::pair<float, float> mm{ 0.0f, 0.0f };
            QPair<double, double> out(0, 0);
            if (q->value(frame).minMax(mm))
                out = qMakePair(double(mm.second), double(mm.first));
            return out;
        }
        return QPair<double, double>(0, 0);
    }

    // 单元节点双层值表形状串（外层单元数/内层总行数）——eleNode 换源探针的
    // 比对值：双层表逐值比对探针不支持，形状+行数对结构分歧足够敏感（值由
    // q 口双精度原值承载，与旧链同算式，值漂移风险在 PSB 侧测试钉）
    QString q3EleNodeTableShape(const QHash<int, QHash<int, double>>& table)
    {
        int inner = 0;
        for (auto it = table.cbegin(); it != table.cend(); ++it)
            inner += it.value().size();
        return QString("%1/%2").arg(table.size()).arg(inner);
    }

    // P4-b 收口批 G2 换源：单元节点值表（eleNodeVals，拾取值标签 PostElementNode
    // 模式的取值面）改吃 q v1.6 角点双层口——共享件在 MIOFile::
    // qEleNodeResultDataByFrameID（q 就绪走 elementNodeAt 按登记变量/分量整帧
    // 读，空态回落 db 保旧格式与标量运算等链的写回产物）。G1 批曾在此留守
    // db 直读（当时 PSB 无双层口，g1 报告 known-gap 有记录），本批由 v1.6
    // 接管；showValue/eraseValue 两处同用。
    QHash<int, QHash<int, double>> q3EleNodeResultDataByFrameID(const QString& postName, int frame)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const QHash<int, QHash<int, double>> fromQ =
                MIOFile::qEleNodeResultDataByFrameID(postName, frame);
            return fromQ;
        }
        return {};
    }

    // 帧失效单元集：q=metadata(frame)->failedElementIds（搬运层 B8 与旧
    // setLoseElems 同源，动画面板同款）；兜底内部自取帧模型句柄
    std::set<int> q3LoseElems(const QString& postName, int frame)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const postbridge::FrameMetadata* md = q->frames().metadata(frame);
            const std::set<int> lose = (md != nullptr)
                ? std::set<int>(md->failedElementIds.begin(), md->failedElementIds.end())
                : std::set<int>{};
            return lose;
        }
        return {};
    }

    // 单元总数：q 无整库计数小口，按旧 getElementAmount 口径（各部件单元数
    // 之和）用 parts(frame) 枚举逐部件 elementIds 求和（导出面板同款先例）
    int q3ElementAmount(const QString& postName, int frame)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            int eleamount = 0;
            for (int partId : q->parts(frame))
                eleamount += static_cast<int>(q->part(frame, partId).elementIds().size());
            return eleamount;
        }
        return 0;
    }

    // 帧模型就绪判定：旧=帧模型句柄非空（导入期装载成功的帧才注册）；q=帧
    // 在册（元数据可查）。q 元数据在册面与旧帧表同源（文件帧+活跃派生帧）
    bool q3FrameModelReady(const QString& postName, int frame)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const bool ready = (q->frames().metadata(frame) != nullptr);
            return ready;
        }
        return false;
    }

    // 部件号表：q=parts(frame)（目录序）；旧 getAllPartsIDs 为部件注册序
    QVector<int> q3AllPartsIds(const QString& postName, int frame)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            QVector<int> partIds;
            for (int pid : q->parts(frame))
                partIds.append(pid);
            return partIds;
        }
        return {};
    }

    // 部件节点真实号表：q=part().nodeIds()（真实号，目录序）；旧 getNodeRealIds
    // 返回 QSet::toList()（无序表）。两侧集合同源、顺序不同——STL 导出按真实号
    // 建节点索引表，节点出现顺序只影响导出文件的节点编号次序，不影响几何。
    // 探针按升序摊平比对集合内容。
    QList<int> q3NodeRealIdsOfPart(const QString& postName, int frame, int partId)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const std::vector<int> ids = q->part(frame, partId).nodeIds();
            QList<int> realIds;
            for (int rid : ids)
                realIds.append(rid);
            return realIds;
        }
        return {};
    }

    // 真实号→连续号：q=node().continuousId（查不到=-1）；旧 nodeidmap.value
    // 查不到缺省 0——拾取点都是有效节点，该缺省分支不可达，差异不构成行为面
    int q3ContinuousId(const QString& postName, int realId)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const int cId = q->node(realId).continuousId();
            return cId;
        }
        return -1;
    }

    // 连续号→真实号：q=realIdOf（越界/负号=-1）；旧 _nodedata.ids 直接下标
    //（越界即崩），q 侧守卫返回 -1 由调用方按查无处理，正常号段逐位一致
    int q3RealIdOf(const QString& postName, int continuousId)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const int rid = q->realIdOf(continuousId);
            return rid;
        }
        return -1;
    }

    // P3：GUI 坐标系名 → 值层登记名（全局坐标系=Global；用户系名原样——
    // 登记层按活跃定义携带内联几何，见 mPostBridgeAttach）
    QString q3BridgeCoordinateName(const QString& guiName)
    {
        return (guiName.isEmpty() || guiName == QString::fromUtf8("全局坐标系"))
            ? QString("Global") : guiName;
    }

    // T7 云图"使用跟踪坐标"可用性判定（refreshTrackingCoordGate 与登记调用点
    // 共用）：委托 hub trackCoordApplicable（2026-11-21 向量图批起单源——
    // 云图/向量图两面板与读链旋转门共用同一判定）
    bool q3TrackCoordApplicable(const QString& guiName)
    {
        return PostWindow::mPostInfoHub::getInstance()->trackCoordApplicable(guiName);
    }

    // T7 跟踪维度读缓存身份段（slot_showCloud/slot_changedFrame 的 _readIdentity
    // 与全帧值域缓存键共用）：开关位 + 锚点集指纹（FNV-1a，count 前缀）——勾/
    // 撤勾或换拾取部件必换身份重读，防旧值缓存命中
    QString q3TrackScopeSignature(bool trackActive, const QList<int>& trackNodeIds)
    {
        if (!trackActive)
            return QStringLiteral("trk0");
        qulonglong h = 1469598103934665603ull;
        for (int id : trackNodeIds)
        {
            const qulonglong v = static_cast<qulonglong>(id);
            for (int b = 0; b < 4; ++b)
            {
                h ^= (v >> (8 * b)) & 0xff;
                h *= 1099511628211ull;
            }
        }
        return QStringLiteral("trk1.%1.%2").arg(trackNodeIds.size()).arg(h, 0, 16);
    }

    // 节点坐标（入参=连续号）：q=node(realId).position（初始坐标，与旧
    // nodeposF/nodeposD 同源）；Vec3 double→QVector3D float 与旧链同折法
    QVector3D q3Coordinates(const QString& postName, int frame, int continuousId)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const int realId = q->realIdOf(continuousId);
            QVector3D pos;
            if (realId >= 0)
            {
                MxPostStruct::Vec3 out;
                if (q->node(realId).position(frame, out))
                    pos = QVector3D(float(out.x), float(out.y), float(out.z));
            }
            return pos;
        }
        return {};
    }

    // 节点初始坐标（入参=真实号，STL 导出链 getVectorById 的 q 对应物）
    QVector3D q3VectorById(const QString& postName, int frame, int realId)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            QVector3D pos;
            MxPostStruct::Vec3 out;
            if (q->node(realId).position(frame, out))
                pos = QVector3D(float(out.x), float(out.y), float(out.z));
            return pos;
        }
        return {};
    }

    // 单元→部件反查表（真实单元号→部件号）：q 无直接口，扫 parts(frame) 逐部件
    // elementIds 建整表（O(总单元数) 一次成型）；旧口逐查 cell_rid_to_cid。
    // 失效单元循环里逐单元反查用整表，避免逐查整表扫描退化为平方级
    QHash<int, int> q3ElePartMap(const QString& postName, int frame)
    {
        QHash<int, int> map;
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            for (int partId : q->parts(frame))
                for (int rid : q->part(frame, partId).elementIds())
                    if (!map.contains(rid))
                        map.insert(rid, partId);   // 首部件命中（旧口遍历序首现同判）
            return map;
        }
        return map;
    }

    // 单元→部件单查（拾取类少量查询直用；批量循环请改用 q3ElePartMap 整表）
    int q3PartIdByEleId(const QString& postName, int frame, int eleRid)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            int hit = -1;
            for (int partId : q->parts(frame))
            {
                for (int rid : q->part(frame, partId).elementIds())
                {
                    if (rid == eleRid)
                    {
                        hit = partId;
                        break;
                    }
                }
                if (hit >= 0)
                    break;
            }
            return hit;
        }
        return -1;
    }

    // 单元节点连续号表（旧 getElementNodeId 同域同序：按行节点序取连续号；
    // 行查无=空表）
    QList<int> q3ElementNodeIds(const QString& postName, int frame,
        int partId, int eleRid)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            QList<int> nodes;
            for (const auto& row : q->part(frame, partId).elements())
            {
                if (row.rid != eleRid)
                    continue;
                for (int c : row.nodes)
                    nodes.append(c);
                break;
            }
            return nodes;
        }
        return {};
    }

    // 整帧位移表（键=连续号，STL 导出链 getAllDisplacementDataR 对应物）：
    // q=node().displacement 逐节点摊平（corpus 位移缓存惰性装载一次）；旧表
    // 只含读入映射过的行、缺行 .value() 缺省 (0,0,0)，q 侧全表零行同值等价
    QHash<int, QVector3D> q3AllDisplacementDataR(const QString& postName, int frame)
    {
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (q && q->valid())
        {
            const int nodeCount = q->nodeCount();
            QHash<int, QVector3D> map;
            for (int cId = 0; cId < nodeCount; ++cId)
            {
                const int realId = q->realIdOf(cId);
                if (realId < 0)
                    continue;
                const MxPostStruct::Vec3 d = q->node(realId).displacement(frame);
                map.insert(cId, QVector3D(float(d.x), float(d.y), float(d.z)));
            }
            return map;
        }
        return {};
    }

    // 墙注册表名表（显隐重放块消费）：旧链墙名恒为 "rigidwall_<id>"（动画面板
    // T0 核实的换算规则），q 侧按 id 键一一对应还原
    // X1 步骤 2（裁定④）：墙注册/显示链随旧桥退役（渲染侧 appendRigidWallData
    // 口与墙渲染器整链删除，V2 态墙显示本就恒空）——墙名源恒空表；墙修正批
    // 从 corpus metadata 重建后在此重接（q.rigidWalls() 名源先例见 git 历史）
    QStringList q3RigidWallNames(const QString& postName)
    {
        Q_UNUSED(postName);
        return {};
    }

    // X1 步骤 2（裁定④）：墙注册口随渲染侧 appendRigidWallData 虚口退役——
    // 墙对象构造/挂代理链整体消亡（V2 态墙显示恒空=现状逐位一致）；墙修正批
    // 从 corpus metadata 重建渲染链后在此重接（构造先例=q.rigidWalls() 五族
    // switch，git 历史本函数）
    void q3AppendRigidWallDatas(const QString& postName,
        mxr::IPostRendQueryDataProxy* queryProxy)
    {
        Q_UNUSED(postName);
        Q_UNUSED(queryProxy);
    }
}

using namespace CaseData;
namespace PostWindow
{
    mPost3DResultPanel::mPost3DResultPanel(QWidget* parent) : mPanelBase(parent)
    {
        _curPostRend = nullptr;
        _animDeletePending = true;	//v1.4 单动源互斥一次性旗（首次播放放行消费）
        _animBarAction = nullptr;

        //v1.4 前后处理上下文显隐（开放问题 6 结论：前处理隐藏/后处理常显）：
        //边沿=currentViewportChanged 增量刷新；初值=构造期求值一次（T-2/J-02：
        //信号无重放面板构造晚于最后一次激活即漏、同 ID 激活去重早退不发、
        //restoreLayout 的 center->restoreState 会把上一会话"可见"写回——只靠边沿必漏）
        connect(MechPreData::mViewportModelManager::getInstance(),
            &MechPreData::mViewportModelManager::currentViewportChanged,
            this, &mPost3DResultPanel::slot_viewportContextChanged);
        QTimer::singleShot(0, this, &mPost3DResultPanel::slot_viewportContextChanged);	//初值延迟一拍（壳/视图树完成同步）

        _mainLayout = new QVBoxLayout(this);


        /********************操作条********************/
        QWidget* actionBar = new QWidget(this);
        QHBoxLayout* actionBarLayout = new QHBoxLayout(actionBar);
        actionBarLayout->setContentsMargins(4, 4, 4, 2);
        actionBarLayout->setSpacing(6);
        _btnSavePreset = new QPushButton("缓存云图");
        _btnClearRendering = new QPushButton("清除渲染");
        _btnClearRendering->setEnabled(false);
        //V1.3：应用渲染=原型 symmetry-execute 恒主色（用户拍板删"待应用高亮"增强，
        //样式统一取共享库 mPrimaryButton/令牌，不再本地 QSS）
        _btnApplyRendering = new MxFunctions::mPrimaryButton("应用渲染");
        _btnApplyRendering->setObjectName("cloudApplyRendering");	//ui-shot 点分驱动用（变量选择是延迟应用，走查"改下拉→应用渲染"链）
        //三按钮等宽且允许随窄栏压缩（全局 QSS 的 width:80 与文字宽不再是硬下限）
        for (QPushButton* btn : { _btnSavePreset, _btnClearRendering, _btnApplyRendering })
        {
            btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            actionBarLayout->addWidget(btn, 1);
        }
        _mainLayout->addWidget(actionBar);

        /********************云图变量********************/
        _changeFold = new FoldSection("云图变量", this);
        _comboCase = new QComboBox();
        _comboFrame = new QComboBox();
        _comboFrame->setObjectName("comboFrame");	//ui-shot 点分驱动用（切帧）
        _btnFirstFrame = new QPushButton("");
        _btnPreFrame = new QPushButton("");
        _btnNextFrame = new QPushButton("");
        _btnLastFrame = new QPushButton("");
        _btnFirstFrame->setIcon(QIcon(":/mMainWidgets/Icon/post/diyizheng.png"));
        _btnPreFrame->setIcon(QIcon(":/mMainWidgets/Icon/post/shangyizheng.png"));
        _btnNextFrame->setIcon(QIcon(":/mMainWidgets/Icon/post/xiayizheng.png"));
        _btnLastFrame->setIcon(QIcon(":/mMainWidgets/Icon/post/zuihouyizheng.png"));
        //帧导航按钮行：四钮均分填满字段列（与上方帧下拉框左右对齐）。
        //空文字按钮仍受全局 QSS QPushButton{width:80px} 支配（minHint=82px/个，
        //四钮一行约 368px 布局最小宽），窄参数栏下会把面板顶出可视区出现水平滚动条——
        //显式最小宽 26px 覆盖（布局取显式值），实测整行最小宽回落至 144px
        //实时动画 v1.2（用户拍板）：云图界面不放"实时动画"开关按钮（原帧导航行第 5 位
        //"实时动画" checkable 按钮及其 toggled 接线已删），浮层改按帧数自动显隐
        //（多帧→挂载+使能/单帧→停播+禁用，见 updateRealtimeAnimEnabled）
        //实时动画 v1.1：录制发起广播（录制入口在引擎链 RecordAnimation/RecordScreen 调用前发射）
        //→ 播放中的浮层按 v1 停止语义让路自停（录制×实时互斥正向；hub 单例与面板同生命周期）
        connect(mPostInfoHub::getInstance(), &mPostInfoHub::recordingStarted,
            this, &mPost3DResultPanel::slot_realtimeRecordingStarted);
        QWidget* frameNavRow = new QWidget();
        QHBoxLayout* frameNavLayout = new QHBoxLayout(frameNavRow);
        frameNavLayout->setContentsMargins(0, 0, 0, 0);
        frameNavLayout->setSpacing(6);
        for (QPushButton* btn : { _btnFirstFrame, _btnPreFrame, _btnNextFrame, _btnLastFrame })
        {
            btn->setMinimumSize(QSize(26, 24));
            //行内并列导航钮：豁免 mountToHost 的 52px 下限适配（R50 mxBtnNoMinCap
            //同款，理由同注释上方——显式 26 下限四等分字段列，被规范值抬到 52 后
            //帧导航行最小宽 226，窄栏下把表单顶出折叠块右缘）
            btn->setProperty("mxBtnNoMinCap", true);
            frameNavLayout->addWidget(btn, 1);
        }
        _comboVariable = new QComboBox();
        _comboVariable->setObjectName("comboVariable");	//ui-shot 点分驱动用（切变量）
        _comboComponent = new QComboBox();
        _comboComponent->setObjectName("comboComponent");	//ui-shot 点分驱动用（切分量）
        _comboComplex = new QComboBox();
        _comboComplex->addItems({ "实部", "虚部", "幅值", "相位" });
        _comboLayer = new QComboBox();

        //工况
        _changeFold->addRow(new PanelLabel("工况"), _comboCase);
        //帧（PanelLabel 统一标签列宽；QLabel 会缩成文字宽破坏列对齐——V1.3 对照轮修正）
        _changeFold->addRow(new PanelLabel("帧"), _comboFrame);
        //帧切换按钮（均分行容器，左右缘与上方帧下拉框字段列对齐）
        _changeFold->addRow(new PanelLabel(""), frameNavRow);
        //变量
        _changeFold->addRow(new PanelLabel("变量"), _comboVariable);
        //分量
        _changeFold->addRow(new PanelLabel("分量"), _comboComponent);
        //层（顺序对齐原型：分量→层→复数）
        _changeFold->addRow(new PanelLabel("层"), _comboLayer);
        //复数
        _changeFold->addRow(new PanelLabel("复数"), _comboComplex);
        //使用角点数据（渲染TODO→2026-11-21 全链接入：结构探测门控
        // refreshCornerDataGate——mxdb 角点变量名集/native element_nodal 场可勾；
        //勾选=不平均角点云图，登记携带角点态、值层双层口装载、渲染 ft==2 逐角着色）
        _checkCornerData = new QCheckBox("使用角点数据");
        _checkCornerData->setEnabled(false);   //初建无变量上下文，首过门控再放开
        //变形系数（内联快捷输入 + 齿轮跳转变形控制面板；等值面接管共享组时隐藏本半区，同原型）
        auto lableDeform = new QLabel("变形系数");
        _editInlineDeformCoef = new QLineEdit();
        _editInlineDeformCoef->setText(MxFunctions::mNumberToString(1, 'f', 6));
        _editInlineDeformCoef->setValidator(new QDoubleValidator(this));
        _btnOpenDeformation = new QToolButton();
        _btnOpenDeformation->setIcon(QIcon(":/mMainWidgets/Icon/function/shezhi.svg"));
        _btnOpenDeformation->setToolTip("打开变形控制");
        _btnOpenDeformation->setFixedSize(QSize(26, 26));
        _deformCoefRow = new QWidget();
        QHBoxLayout* deformCoefLayout = new QHBoxLayout(_deformCoefRow);
        deformCoefLayout->setContentsMargins(0, 0, 0, 0);
        deformCoefLayout->setSpacing(MxFunctions::UiMetrics::rowGap());
        deformCoefLayout->addWidget(lableDeform, 0);
        deformCoefLayout->addWidget(_editInlineDeformCoef, 1);
        deformCoefLayout->addWidget(_btnOpenDeformation, 0);
        //组尾双列区（原型 tail-check-composite）：角点数据 | 变形系数 两等分通栏
        _variableTailRow = new QWidget();
        QHBoxLayout* variableTailLayout = new QHBoxLayout(_variableTailRow);
        variableTailLayout->setContentsMargins(0, 0, 0, 0);
        variableTailLayout->setSpacing(MxFunctions::UiMetrics::rowGap());
        variableTailLayout->addWidget(_checkCornerData, 1);
        variableTailLayout->addWidget(_deformCoefRow, 1);
        _changeFold->addRow(_variableTailRow, static_cast<QWidget*>(nullptr));
        //窄参数栏自适应：字段（帧下拉+四个导航按钮等）放不下时自动换行到标签下方，
        //宽栏仍两列——本组与对象及坐标系/数据处理为云图/等值面共享分组，两面板同生效
    /*    _changeFold->layout()->setRowWrapPolicy(QFormLayout::WrapLongRows);*/

        _changeFold->refreshLayout();
        m_foldWidgets.append(_changeFold);
        _mainLayout->addWidget(_changeFold);

        /********************对象及坐标系********************/
        //本折叠组字段渲染端暂未对接，先落UI并持久化到 guidata（TODO）
        _objectFold = new FoldSection("对象及坐标系", this);

        //对象选择：mPost 拾取栈拾取条（2026-11-18 由 mObjectPickComposite 复合行替换，
        //PostWindow.md 修改记录留档）——[类型下拉 | 拾取条] 单行并排（用户拍板）。
        //拾取条内建：点击条体激活拾取/再点停止（deactivatePick 开关语义）、详情弹窗
        //（分组+逐项删/按类型整删）、清空钮；激活/失活的视口过滤器与工具栏白名单由
        //slot_objectPickActiveChanged 收口，收割/高亮/重入回显由控制器自管。
        //_btnObjectScope 仍为隐形文案控制器（提供"所有X"本地化默认文案+guidata 持久化
        //口径，范围选项弹窗自该行下线，不再可达）
        _objectTypeCombo = new QComboBox(this);
        _objectTypeCombo->addItems({ "单元", "部件" });
        //V1.3 默认对象类型=部件（原型 renderObjectType value=part checked）
        _objectTypeCombo->setCurrentIndex(1);
        //CBBlue 颜色块对齐前处理拾取控件参考样式（点面接触同款蓝竖条；后处理 v1 高亮
        //走共享容器暂不同色，色块当前为视觉标识，临时高亮层接入后与视口高亮同色）
        _objectPickController = mPostGeneralPickUp::createPickWidget(CBBlue, this);
        _objectPickController->setSelectSetBtnVisible(false);         //后处理无集合语义
        _objectPickController->setKeepHighlightOnDeactivate(false);   //对齐原口径：解除拾取即清视口高亮
        _objectPickController->setAllowedTypes([this]() {
            //激活时按当前类型发工具栏白名单（0=单元/1=部件）
            QSet<MxFunctions::PickDataType> types;
            types.insert(_objectTypeCombo && _objectTypeCombo->currentIndex() == 0
                ? MxFunctions::PickDataType::Element : MxFunctions::PickDataType::Part);
            return types;
            });
        _btnObjectScope = new mPostPartScopeField(this);
        _btnObjectScope->hide();	//V1.3 起仅作范围状态/弹窗控制器，不再呈现字段按钮
        //类型与范围控制器同步（默认部件；构造期 scopeTextChanged 未连接，显式设默认文案）
        _btnObjectScope->setObjectType(_objectTypeCombo->currentIndex() == 0 ? 0 : 1);
        _objectPickController->setDefultTip(_btnObjectScope->scopeText());
        _objectFold->addRow(new PanelLabel("对象选择"), _objectTypeCombo, _objectPickController->widget());

        //坐标系 + 快速新建坐标系按钮（V1.3 已启用；用户拍板：优先接现有链路，无可接时提示待接入）
        _comboCoordSystem = new QComboBox();
        _comboCoordSystem->addItem("全局坐标系");
        _btnCoordAdd = new QToolButton();
        _btnCoordAdd->setText("＋");
        _btnCoordAdd->setToolTip("快速新建坐标系");
        _btnCoordAdd->setFixedSize(QSize(26, 26));
        QWidget* coordRow = new QWidget();
        QHBoxLayout* coordLayout = new QHBoxLayout(coordRow);
        coordLayout->setContentsMargins(0, 0, 0, 0);
        coordLayout->setSpacing(0);
        coordLayout->addWidget(_comboCoordSystem, 1);
        coordLayout->addWidget(_btnCoordAdd);
        _objectFold->addRow(new PanelLabel("坐标系"), coordRow);

        //P3：选中写 guidata（此前下拉无接线，选中不持久化）；坐标系记录增删改名/类型切换
        //经全局信号联动刷新候选（保持当前选中）
        connect(_comboCoordSystem, &QComboBox::currentTextChanged, this, [this](const QString& text) {
            REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
            if (postRend == nullptr) return;
            if (mPostGUIData* gd = getCVM->getGUIDataByPostRender(postRend))
            {
                gd->_renderCoordSystem = text;
                // P3：选择同步桥登记层（定义随行/清除）+ 延迟应用（分量切换 markCloudDirty 同口径）
                mPostInfoHub::getInstance()->syncActiveCoordinateToBridge(text);
                // A1：柱/球系切换 → 分量下拉显示名按新系类型重映射（查询名不变）
                const QString keepQuery = componentQueryText(_comboComponent->currentText());
                _comboComponent->blockSignals(true);
                _comboComponent->clear();
                QStringList remapCompos;
                remapCompos.reserve(gd->_cloudCompos.size());
                for (const QString& cn : gd->_cloudCompos)
                    remapCompos << componentDisplayText(cn);
                _comboComponent->addItems(remapCompos);
                _comboComponent->setCurrentText(componentDisplayText(keepQuery));
                _comboComponent->blockSignals(false);
                markCloudDirty();
                // T7：跟踪坐标门随坐标系选择刷新（直角系才可勾；程序性撤勾经
                // toggled 槽清 guidata+再标脏）
                refreshTrackingCoordGate();
            }
            });
        connect(MechCommon::mMechGlobalSignals::getInstance(),
            &MechCommon::mMechGlobalSignals::createUpdateCoordinateSig,
            this, [this](bool, int) {
                refreshCoordSystemCandidates(false);
                // T7：记录可被编辑改类型（同名直角→柱/球），候选刷新不动选中
                // 文本时 currentTextChanged 不发——门在此兜底刷新
                refreshTrackingCoordGate();
            });

        //组尾双列区（原型 coordinate-flags tail-check-composite）：使用跟踪坐标 | 边中点值
        _checkTrackingCoord = new QCheckBox("使用跟踪坐标");
        _checkMidsideValues = new QCheckBox("边中点值");
        _checkMidsideValues->setChecked(true);
        _checkMidsideValues->setEnabled(false);
        _coordTailRow = new QWidget();
        QHBoxLayout* coordTailLayout = new QHBoxLayout(_coordTailRow);
        coordTailLayout->setContentsMargins(0, 0, 0, 0);
        coordTailLayout->setSpacing(MxFunctions::UiMetrics::rowGap());
        coordTailLayout->addWidget(_checkTrackingCoord, 1);
        coordTailLayout->addWidget(_checkMidsideValues, 1);
        _objectFold->addRow(_coordTailRow, static_cast<QWidget*>(nullptr));

        _objectFold->refreshLayout();
        m_foldWidgets.append(_objectFold);
        _mainLayout->addWidget(_objectFold);

        /********************数据处理********************/
        _planishFold = new FoldSection("数据处理", this);

        //数据磨平：方式下拉 + 跨部件复选 同行，同原型（细分档位渲染端暂仅支持两态映射：无→默认，其余→磨平）
        _comboSmoothMethod = new QComboBox();
        _comboSmoothMethod->addItems({ "无", "简单磨平", "最大值", "最小值", "高级磨平", "差值磨平", "角点最大值", "角点最小值", "角点极值" });
        _checkAcrossParts = new QCheckBox("跨部件");
        _checkAcrossParts->setEnabled(false);
        QWidget* smoothRow = new QWidget();
        QHBoxLayout* smoothLayout = new QHBoxLayout(smoothRow);
        smoothLayout->setContentsMargins(0, 0, 0, 0);
        smoothLayout->setSpacing(4);
        smoothLayout->addWidget(_comboSmoothMethod, 1);
        smoothLayout->addWidget(_checkAcrossParts, 1);
        _planishFold->addRow(new PanelLabel("数据磨平"), smoothRow);

        //高级磨平变化率行（仅磨平方式=高级磨平时显示，渲染TODO）
        _checkVariationEnabled = new QCheckBox("变化率<");
        _editVariationLimit = new QLineEdit();
        _editVariationLimit->setText("0");
        _editVariationLimit->setValidator(new QDoubleValidator(this));
        _editVariationLimit->setEnabled(false);
        _variationRow = new QWidget();
        QHBoxLayout* variationLayout = new QHBoxLayout(_variationRow);
        variationLayout->setContentsMargins(0, 0, 0, 0);
        variationLayout->setSpacing(4);
        variationLayout->addWidget(_checkVariationEnabled);
        variationLayout->addWidget(_editVariationLimit, 1);
        variationLayout->addWidget(new QLabel("%"));
        _planishFold->addRow(new PanelLabel("高级磨平"), _variationRow);
        _planishFold->setRowVisible(_variationRow, false);

        //数值过滤：V1.3 三段拼接行 [左输入|无/大于/小于/之间|右输入]（原型 vp-range-filter；
        //禁用规则控件内置：大于→仅左、小于→仅右、之间→双启、无→双禁，禁用保值；
        //"等于"按原型删除——后端 EQUAL 分支保留兼容旧会话数据）
        _filterRow = new MxFunctions::mValueFilterRow(this);
        _filterRow->leftEdit()->setValidator(new QDoubleValidator(this));
        _filterRow->rightEdit()->setValidator(new QDoubleValidator(this));
        _filterRow->setLeftText(MxFunctions::mNumberToString(0, 'f', 6));
        _filterRow->setRightText(MxFunctions::mNumberToString(0, 'f', 6));
        _planishFold->addRow(new PanelLabel("数值过滤"), _filterRow);
        _planishFold->layout()->setRowWrapPolicy(QFormLayout::WrapLongRows);

        _planishFold->refreshLayout();
        m_foldWidgets.append(_planishFold);
        _mainLayout->addWidget(_planishFold);

        /********************图例（V1.3 更名，原"图例和标签"；信息标签行用户定案保留）********************/
        FoldSection* rangeFold = new FoldSection("图例", this);
        _comboRangeMode = new QComboBox();
        _comboRangeMode->setObjectName("comboRangeMode");	//ui-shot 点分驱动用（切图例模式）
        _comboRangeMode->addItems({ "所有部件", "显示部件" });
        //最大/最小值行=图例边界行（输入+复位+显隐，库 mLegendBoundRow；
        //复位恢复当前帧原始值域、眼睛独立控制极值显隐——语义沿用原三联行）
        _legendMax = new MxFunctions::mLegendBoundRow(this);
        _legendMin = new MxFunctions::mLegendBoundRow(this);
        _legendMax->lineEdit()->setText(MxFunctions::mNumberToString(0, 'f', 12));
        _legendMin->lineEdit()->setText(MxFunctions::mNumberToString(0, 'f', 12));
        _legendMax->lineEdit()->setObjectName("editLegendMax");	//ui-shot 文本驱动/自动化定位（沿用旧名）
        _legendMin->lineEdit()->setObjectName("editLegendMin");
        _legendMax->setTooltips("刷新最大值", "最大值：当前隐藏，点击显示", "最大值：当前显示，点击隐藏");
        _legendMin->setTooltips("刷新最小值", "最小值：当前隐藏，点击显示", "最小值：当前显示，点击隐藏");
        //图标沿用旧资源（用户定案）：复位=reset.png；眼睛=xianshi(On)/quxiao(Off) 双态
        //（业务 qrc 资源经控件图标注入口传入，库不持有业务资源）
        const QIcon resetIcon(QStringLiteral(":/mMainWidgets/Icon/post/reset.png"));
        QIcon eyeIcon;
        eyeIcon.addFile(QStringLiteral(":/mMainWidgets/Icon/post/xianshi.svg"), QSize(), QIcon::Normal, QIcon::On);   //选中态=显示
        eyeIcon.addFile(QStringLiteral(":/mMainWidgets/Icon/post/quxiao.svg"), QSize(), QIcon::Normal, QIcon::Off);  //未选中态=隐藏
        for (MxFunctions::mLegendBoundRow* row : { _legendMax, _legendMin })
        {
            row->setResetIcon(resetIcon);
            row->setEyeIcon(eyeIcon);
        }
        connect(_legendMax->lineEdit(), &QLineEdit::returnPressed, this, &mPost3DResultPanel::slot_editValueChanged);
        connect(_legendMin->lineEdit(), &QLineEdit::returnPressed, this, &mPost3DResultPanel::slot_editValueChanged);
        connect(_legendMax, &MxFunctions::mLegendBoundRow::resetClicked, this, &mPost3DResultPanel::slot_resetMostValue);
        connect(_legendMin, &MxFunctions::mLegendBoundRow::resetClicked, this, &mPost3DResultPanel::slot_resetMostValue);
        connect(_legendMax, &MxFunctions::mLegendBoundRow::visibilityToggled, this, &mPost3DResultPanel::slot_setPositionVisible);
        connect(_legendMin, &MxFunctions::mLegendBoundRow::visibilityToggled, this, &mPost3DResultPanel::slot_setPositionVisible);

        //模式
        rangeFold->addRow(new PanelLabel("模式"), _comboRangeMode);
        //图例范围：共框单选组（原型 mirror-planes，逐帧/全程/手动，各项带说明 tooltip；
        //逐帧=HyperView Dynamic Scale 默认，全程=Fixed Scale，手动=锁定上下限）
        _legendRangeChoice = new MxFunctions::mChoiceGroup({ "逐帧", "全程", "手动" }, this);
        _legendRangeChoice->setObjectName("legendRangeChoice");	//ui-shot 点分驱动用（切图例范围模式）
        _legendRangeChoice->setOptionTooltips({
            QString("当前帧的数值范围"), QString("当前工况整个分析过程的数值范围"),
            QString("手动设置最大值和最小值") });
        rangeFold->addRow(new PanelLabel("图例范围"), _legendRangeChoice);
        //最大值/最小值
        rangeFold->addRow(new PanelLabel("最大值"), _legendMax);
        rangeFold->addRow(new PanelLabel("最小值"), _legendMin);
        refreshLegendBoundEditState();	//初始逐帧档=不可编辑（含复位；眼睛独立）
        /********************样式（并入图例）********************/
        //插值阶数（V1.3 拆三行：阶数独立行；平滑方式/分布方式各为二选一单选组，原型 vp-contour-binary）
        //2026-11-20 用户定案：界面隐藏阶数行。控件保留为隐形取值器（默认 9；
        //guidata 往返/setDefaultDiscreteOrder/slot_discreteOrder 链路原样），仅不再
        //入表单——沿用向量图 _btnObjectScope 隐形控制器口径（挂父对象接管所有权
        //+显式 hide，防无布局子件随面板显示）
        _spinOrder = new QSpinBox(this);
        _spinOrder->hide();
        _spinOrder->setMinimum(2);
        _spinOrder->setMaximum(30);
        _spinOrder->setSingleStep(1);
        _spinOrder->setValue(9);
        connect(_spinOrder, SIGNAL(valueChanged(int)), this, SLOT(slot_discreteOrder(int)));

        _interpSmoothChoice = new MxFunctions::mChoiceGroup({ "平滑", "离散" }, this);
        connect(_interpSmoothChoice, &MxFunctions::mChoiceGroup::currentTextChanged,
            this, &mPost3DResultPanel::slot_discreteCombox);
        rangeFold->addRow(new PanelLabel("平滑方式"), _interpSmoothChoice);

        _interpSpacingChoice = new MxFunctions::mChoiceGroup({ "等差", "等比" }, this);
        connect(_interpSpacingChoice, &MxFunctions::mChoiceGroup::currentTextChanged,
            this, &mPost3DResultPanel::slot_discreteTypeComboBox);
        rangeFold->addRow(new PanelLabel("分布方式"), _interpSpacingChoice);

        //渲染图例
        _btnShow = new QPushButton("隐藏");
        _btnReset = new QPushButton("复位");
        _btnCustom = new QPushButton("自定义");
        connect(_btnShow, SIGNAL(clicked()), this, SLOT(slot_showOrHideColorBar()));
        connect(_btnReset, SIGNAL(clicked()), this, SLOT(slot_resetColorBar()));
        connect(_btnCustom, SIGNAL(clicked()), this, SLOT(slot_customColorBar()));
        //父对象必须留空：此处误传面板本体会令 QLayout 试图装成面板顶层布局（面板已有
        //_mainLayout → 构造期告警 already has a layout）；无父布局经 addRow 加入表单时所有权移交
        QHBoxLayout* renderHb = new QHBoxLayout();
        renderHb->setContentsMargins(0, 0, 0, 0);
        renderHb->setSpacing(0);
        //三按钮等分且允许随窄栏压缩（同操作条）：全局 QSS 的 width:80 使三钮一行
        //最小宽约 246px，窄参数栏字段列放不下时"自定义"被折叠块右缘裁掉
        for (QPushButton* btn : { _btnShow, _btnReset, _btnCustom })
        {
            btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            //三字文案（自定义）+边距硬下限：窄栏等分压缩或分布异常低于 52 时文字被裁
            //（2026-10-26 三报实证：dock~306 时第三按钮被压至 ~42px，"自定义"文字出不全）
            btn->setMinimumWidth(52);
            renderHb->addWidget(btn, 1);
        }
        rangeFold->addRow(new PanelLabel("渲染图例"), renderHb);

        //信息标签（隐藏/复位为独立动作；自定义打开注释面板——模型/工况/帧号/时间/文件
        //字段选择与字体配置在注释面板，避免两处写右上角文本互相覆盖。
        //V1.3 原型删了该行，用户定案功能保留——见差异表裁定表）
        _btnLabelHide = new QPushButton("隐藏");
        _btnLabelReset = new QPushButton("复位");
        _btnLabelCustom = new QPushButton("自定义");
        //同渲染图例行：父对象留空（误传面板本体=构造期 already has a layout 告警）
        QHBoxLayout* lableHb = new QHBoxLayout();
        lableHb->setContentsMargins(0, 0, 0, 0);
        lableHb->setSpacing(0);
        //同渲染图例行：三按钮等分、可随窄栏压缩
        for (QPushButton* btn : { _btnLabelHide, _btnLabelReset, _btnLabelCustom })
        {
            btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            btn->setMinimumWidth(52);   //同渲染图例行
            lableHb->addWidget(btn, 1);
        }
        rangeFold->addRow(new PanelLabel("信息标签"), lableHb);

        rangeFold->refreshLayout();
        m_foldWidgets.append(rangeFold);
        _mainLayout->addWidget(rangeFold);

        /********************信息********************/
        _infoFold = new FoldSection("信息", this);
        _infoFold->installEventFilter(this);

        _labelCase = new QLabel();
        _labelCase->setText("1");
        _labelTotalFrame = new QLabel();
        _labelTotalFrame->setText("1");
        _labelMax = new QLabel();
        _labelMax->setText("1");
        _labelMin = new QLabel();
        _labelMin->setText("1");
        //工况数
        _infoFold->addRow(new PanelLabel("工况数"), _labelCase);
        //总帧数
        _infoFold->addRow(new PanelLabel("总帧数"), _labelTotalFrame);
        //默认最大值
        _infoFold->addRow(new PanelLabel("默认最大值"), _labelMax);
        //默认最小值
        _infoFold->addRow(new PanelLabel("默认最小值"), _labelMin);

        // ===== 光源设置（V1.3：入口移至面板底部折叠组外整行，原型 contour-light-entry）=====
        initLightWidget(this);

        _infoFold->refreshLayout();
        m_foldWidgets.append(_infoFold);
        _mainLayout->addWidget(_infoFold);

        //光源入口（原型 advanced-options-button：光源设置靠左 + › 靠右 space-between，
        //hover/展开=selected 底+focus 描边；checkable 与弹窗开合联动）
        _btnLight = new QPushButton(QStringLiteral("光源设置"), this);
        _btnLight->setObjectName("cloudLightEntry");
        _btnLight->setCheckable(true);
        _btnLight->setCursor(Qt::PointingHandCursor);
        _btnLight->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
        _btnLight->setStyleSheet(
            "QPushButton{text-align:left;padding-left:" + QString::number(MxFunctions::UiMetrics::menuItemInset()) +
            "px;border:1px solid " + MxFunctions::UiPalette::borderHex() + ";border-radius:" +
            QString::number(MxFunctions::UiMetrics::zoneRadius()) + "px;background:" +
            MxFunctions::UiPalette::surfaceHex() + ";color:" + MxFunctions::UiPalette::textHex() +
            ";font-size:" + QString::number(MxFunctions::UiMetrics::bodyFontSize()) + "px;}"
            "QPushButton:hover, QPushButton:checked{background:" + MxFunctions::UiPalette::selectedHex() +
            ";border-color:" + MxFunctions::UiPalette::focusHex() + ";}");
        //右缘"›"箭头（子 QLabel 透明鼠标事件，布局 stretch 推到右端；原型 DOM 第二 span）
        auto* lightArrow = new QLabel(QString::fromUtf8("›"), _btnLight);
        lightArrow->setAttribute(Qt::WA_TransparentForMouseEvents);
        lightArrow->setStyleSheet("QLabel{background:transparent;color:" +
            MxFunctions::UiPalette::textHex() + ";font-size:" +
            QString::number(MxFunctions::UiMetrics::bodyFontSize()) + "px;}");
        auto* lightEntryLayout = new QHBoxLayout(_btnLight);
        lightEntryLayout->setContentsMargins(MxFunctions::UiMetrics::menuItemInset(), 0,
            MxFunctions::UiMetrics::menuItemInset(), 0);
        lightEntryLayout->addStretch();
        lightEntryLayout->addWidget(lightArrow);
        connect(_btnLight, &QPushButton::toggled, this, &mPost3DResultPanel::slot_toggleLightPopup);
        _mainLayout->addWidget(_btnLight);
        _mainLayout->addStretch();


        //窄参数栏自适应：QComboBox 默认 minimumSizeHint 取最长条目文字宽（Qt 对非可编辑
        //组合框的最小宽即内容宽，不可压缩），长工况名/变量名会把面板最小宽度顶高，窄栏下
        //共享分组行右侧被裁切——改为最小内容长度策略后可压缩到省略显示，宽度仍随布局伸展
        const QList<QComboBox*> shrinkableCombos = findChildren<QComboBox*>();
        for (QComboBox* combo : shrinkableCombos)
        {
            combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            combo->setMinimumContentsLength(4);
        }
        //插值阶数行两下拉已换共框单选组（mChoiceGroup）：自绘控件 minimumSizeHint=sizeHint
        //不可压缩，窄参数栏字段列放不下时整组被折叠块右缘裁掉——改 Ignored 允许随列宽
        //收缩（选项文字窄态走省略，宽栏外观不变）；图例范围三选一组同款处理
        for (MxFunctions::mChoiceGroup* choice : { _legendRangeChoice, _interpSmoothChoice, _interpSpacingChoice })
            choice->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        //窄参数栏自适应：QLineEdit 的 minimumSizeHint 随文本长度增长（图例和标签
        //最大/最小值行实证：22 字符科学计数法数值把输入框 hint 顶到 ~169px，行
        //最小宽 ~221px 超出字段列，重置/显隐按钮组被顶出折叠块右缘）——水平策略
        //统一 Ignored 后输入框可压缩（文本在框内滚动不再外溢）；微调框/下拉的
        //内部输入框由父控件自管几何，跳过
        for (QLineEdit* edit : findChildren<QLineEdit*>())
        {
            QWidget* pw = edit->parentWidget();
            if (qobject_cast<QAbstractSpinBox*>(pw) != nullptr || qobject_cast<QComboBox*>(pw) != nullptr)
                continue;
            edit->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }
        //窄参数栏自适应（对象及坐标系/数据处理等分组，2026-10-26 四报）：QCheckBox
        //默认水平策略不可压缩、范围字段按钮受全局 QSS width:80 支配——窄栏下行最小
        //宽超出字段列时整行被折叠块右缘裁掉（"边中点值"复选框/"所有部件"字段按钮/
        //坐标系下拉+"＋"按钮实证）。统一 Ignored + 自身文字宽下限（同图例和标签分组
        //手法）：任何分布下文字完整，行最小宽不超 dock 最小字段列
        for (QCheckBox* check : findChildren<QCheckBox*>())
        {
            check->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            check->setMinimumWidth(check->minimumSizeHint().width());
        }
        //（V1.3 起范围字段按钮退居隐形控制器，不再参与行宽；对象选择复合行/过滤行
        //内部子件自管几何，无需此处适配）

        //connect
        connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::create3DResultViewport, this, &mPost3DResultPanel::slot_create3DResultViewport);
        connect(this, SIGNAL(finishedReadPostFileSig(const QString&)), this, SLOT(slot_finishedImportFiles(const QString&)));
        connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::updateResultInfoGUI, this, &mPost3DResultPanel::updateResultInfoGUI);
        connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::updatePostViewName, this, &mPost3DResultPanel::setCurViewName);
        connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::changedFrame, this, &mPost3DResultPanel::slot_changedFrame);

        //【FR-09 二期（cloud-panel-frame-sync）】停机同步旁听（与云图菜单构造函数两条
        //旁听 mPostCloudMenuWidget.cpp:94-118 逐字对称）：postCloudFrameChanged 覆盖四停机点
        //——暂停/手动停止（mPostAnimation Q3-B 补发）、浮层停机（宿主 P2-2 补发+改动点 5
        //显式自调）、非循环自然播完（渲染库 playTick 停机补发→探测器链转发）、删除动画
        //（用户交互链）。播放中（任一动源）到达的逐帧通知按 FR-07/FR-08 冻结口径忽略；
        //停机后到达自调 updateResultInfoGUI 完成一次性完整回填=解除冻结+恢复逐操作刷新。
        //旁听内置迷你收敛段（对称复刻云图菜单失步收敛段判据）：预生成停机时镜像链只写
        //_cloudFrame 不写索引（面板侧失步对应物），先以会话 currentFrame 经帧名映射对齐
        //guidata->_cloudFrameIndex/_cloudFrame 再回填（浮层路径两帧字段逐 tick 新鲜，收敛
        //幂等 no-op）——自收敛设计使面板正确性不依赖两面板 connect 次序（01 §6.10 同批收敛）
        connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::postCloudFrameChanged, this,
            [this](int)
        {
            REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
            if (postRend == nullptr || postRend->getPostRender() == nullptr) return;
            if (postRend->getPostRender()->playbackState() == mxr::PlaybackState::Playing) return;
            if (isRealtimeAnimPlaying()) return;
            auto postRender = postRend->getPostRender();
            mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
            if (guidata != nullptr
                && postRender->displayMode() != mxr::DisplayMode::ParametricAnimation
                && _comboFrame->count() > 0)
            {
                const int sessionFi = postRender->currentFrame();
                if (sessionFi > 0)
                {
                    for (int i = 0; i < _comboFrame->count(); ++i)
                    {
                        const QString itemText = _comboFrame->itemText(i);
                        const QString itemFrameName = itemText.contains(":") ? itemText.split(":").at(0) : itemText;
                        if (q3FrameNumByCaseAndFrameName(postRend->getPostDataName(), guidata->_cloudCase, itemFrameName) == sessionFi)
                        {
                            if (i != guidata->_cloudFrameIndex)
                                guidata->_cloudFrameIndex = i;
                            break;
                        }
                    }
                    if (sessionFi != guidata->_cloudFrame)
                        guidata->_cloudFrame = sessionFi;
                }
            }
            updateResultInfoGUI();
        });
        //【FR-09 二期④】删除动画停机旁证：updateAnimationMenuGUI 在 stop 完成、会话当前帧
        //仍可读的时点到达（帧表保留可读）；viewname 过滤+双播放态守卫对称，非播放态自调
        //updateResultInfoGUI（生成完成自动播放起点到达时 state==Playing 被守卫跳过）
        connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::updateAnimationMenuGUI, this,
            [this](QString viewname)
        {
            if (viewname != _curViewName) return;
            //【引擎合一】删除动画链停机（会话已 Stopped）：浮层引擎态复位，
            //isPlaying 归假使下方闸放行 updateResultInfoGUI 解冻。
            //【unify-anim-playback】收口形态无关：参数化引擎档同链（enginePlayback 门）
            if (_realtimeAnimWidget != nullptr && _realtimeAnimWidget->enginePlayback())
                _realtimeAnimWidget->pausePlayback();
            REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
            if (postRend == nullptr || postRend->getPostRender() == nullptr) return;
            if (postRend->getPostRender()->playbackState() == mxr::PlaybackState::Playing) return;
            if (isRealtimeAnimPlaying()) return;
            updateResultInfoGUI();
        });

        connect(_btnPreFrame, &QPushButton::clicked, this, &mPost3DResultPanel::slot_changeFrame);
        connect(_btnFirstFrame, &QPushButton::clicked, this, &mPost3DResultPanel::slot_changeFrame);
        connect(_btnNextFrame, &QPushButton::clicked, this, &mPost3DResultPanel::slot_changeFrame);
        connect(_btnLastFrame, &QPushButton::clicked, this, &mPost3DResultPanel::slot_changeFrame);

        connect(_comboCase, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_chooseCase(const QString&)));
        connect(_comboFrame, SIGNAL(currentTextChanged(const QString&)), this, SLOT(slot_chooseFrame(const QString&)));
        connect(_comboVariable, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_chooseVariable(const QString&)));
        connect(_comboComponent, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_chooseCompo(const QString&)));
        connect(_comboLayer, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_chooseLayer(const QString&)));
        connect(_comboComplex, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_chooseComplex(const QString&)));
        connect(_comboRangeMode, SIGNAL(activated(int)), this, SLOT(slot_chooseRangeType(int)));
        connect(_comboSmoothMethod, SIGNAL(currentIndexChanged(int)), this, SLOT(slot_chooseSmoothMethod(int)));

        //操作条
        connect(_btnSavePreset, &QPushButton::clicked, this, &mPost3DResultPanel::slot_saveCloudPreset);
        connect(_btnClearRendering, &QPushButton::clicked, this, &mPost3DResultPanel::slot_clearRendering);
        connect(_btnApplyRendering, &QPushButton::clicked, this, &mPost3DResultPanel::slot_applyRendering);

        //内联变形系数 + 齿轮
        connect(_editInlineDeformCoef, SIGNAL(returnPressed()), this, SLOT(slot_applyInlineDeformation()));
        connect(_btnOpenDeformation, &QToolButton::clicked, this, &mPost3DResultPanel::slot_openDeformation);

        //对象及坐标系（渲染TODO，仅持久化；2026-11-18 拾取栈接线）
        connect(_objectTypeCombo, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_chooseObjectType(const QString&)));
        //拾取激活/失活收口：视口拾取过滤器按对象类型直设（勿用 activePickSig——该信号
        //只同步前处理工具栏按钮组，对后处理视口不生效）；失活恢复工具栏全部拾取类型
        connect(_objectPickController, &mPostPickWidgetController::pickActiveChanged,
            this, &mPost3DResultPanel::slot_objectPickActiveChanged);
        //范围文本变化（点选/回填/类型切换/语言）→ 拾取条空态默认文案（原型 renderObjectLabel）
        connect(_btnObjectScope, &mPostPartScopeField::scopeTextChanged, this, [this](const QString& text) {
            if (_objectPickController != nullptr)
                _objectPickController->setDefultTip(text);
            });
        //快速新建坐标系：接模型页同款全局信号（树侧槽现阶段提示"功能开发中"，
        //链路就绪后自动升级，用户拍板口径：优先接现有链路）
        connect(_btnCoordAdd, &QToolButton::clicked, this, []() {
            mMechGlobalSignals::getInstance()->clickPostCoordinateCreateSig(0);   //0=直角
            });
        connect(_checkCornerData, &QCheckBox::toggled, this, [this](bool checked) {
            REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
            if (postRend == nullptr) return;
            mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
            if (guidata == nullptr) return;
            guidata->_useCornerData = checked;
            //2026-11-21 接入：角点态改变读数身份与值装载口径，延迟到"应用渲染"
            //生效（对齐分量/层/磨平的 markCloudDirty 口径；可用性门的程序性撤勾
            //同样经此回默认显示）
            markCloudDirty();
            });
        connect(_checkTrackingCoord, &QCheckBox::toggled, this, [this](bool checked) {
            REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
            if (postRend == nullptr) return;
            mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
            if (guidata == nullptr) return;
            guidata->_useTrackingCoord = checked;
            //2026-11-21 接入：跟踪态改变值层坐标系口径（静态→随动），延迟到
            //"应用渲染"生效（对齐角点数据 markCloudDirty 口径；可用性门的
            //程序性撤勾同样经此回静态系显示）
            markCloudDirty();
            //等值面接管期自动触发（2026-11-21 跟踪坐标向量图批）：共享组被等值面
            //持有时，云图操作条（"应用渲染"按钮）不可达——直接整幅重绘源视口云图
            //走权威链（登记+失效+图例同步+cloudRedrawnSig 等值面重提取），勾完拖
            //阈值滑块立即是新坐标系下的值。接管态判据=对象组已 reparent 出本面板
            //（takeSharedSections 的 insertWidget 会改 parentWidget）
            if (_objectFold != nullptr && _objectFold->parentWidget() != this)
                drawCloudMapIfApplied();   //云图未应用时保持模型颜色显示（不冒云图）
            });

        //数据处理
        connect(_checkVariationEnabled, &QCheckBox::toggled, this, &mPost3DResultPanel::slot_variationToggled);
        connect(_checkAcrossParts, &QCheckBox::toggled, this, [this](bool checked) {
            REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
            if (postRend == nullptr) return;
            mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
            if (guidata == nullptr) return;
            guidata->_smoothAcrossParts = checked;   //渲染TODO：跨部件磨平
            });
        connect(_editVariationLimit, &QLineEdit::editingFinished, this, [this]() {
            bool ok = false;
            double value = _editVariationLimit->text().toDouble(&ok);
            if (!ok) return;   //校验器外的空串/非法输入不落库
            REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
            if (postRend == nullptr) return;
            mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
            if (guidata == nullptr) return;
            guidata->_smoothVariationLimit = value;   //渲染TODO：高级磨平
            });
        //数值过滤（V1.3 三段行）：模式切换/回车均只记脏，点"应用渲染"经 dispatchCloudFilter
        //按当前模式/左右值统一下发（启用规则控件内置）
        connect(_filterRow, &MxFunctions::mValueFilterRow::modeChanged, this, [this](int mode) {
            Q_UNUSED(mode);
            markCloudDirty();
            });
        connect(_filterRow->leftEdit(), &QLineEdit::returnPressed, this, &mPost3DResultPanel::markCloudDirty);
        connect(_filterRow->rightEdit(), &QLineEdit::returnPressed, this, &mPost3DResultPanel::markCloudDirty);

        //图例范围（渲染TODO，仅持久化）
        connect(_legendRangeChoice, &MxFunctions::mChoiceGroup::currentIndexChanged, this, &mPost3DResultPanel::slot_chooseLegendRange);

        //信息标签（隐藏/复位为独立动作；自定义打开注释面板；用户定案保留）
        connect(_btnLabelHide, &QPushButton::clicked, this, &mPost3DResultPanel::slot_labelHide);
        connect(_btnLabelReset, &QPushButton::clicked, this, &mPost3DResultPanel::slot_labelReset);
        connect(_btnLabelCustom, &QPushButton::clicked, this, &mPost3DResultPanel::slot_labelCustom);
        //（原 this->setMinimumWidth(300) 已删，2026-11-27 云图窄栏裁切排查：与
        //"Info dock 最小宽 280 + 本面板窄栏自适应"现行设计矛盾——面板最小宽钉
        //300 后 dock 拖到 280~300 区间整幅右缘被裁 0~20px；下限回归内容最小宽，
        //由 dock 侧 280 兜底）

    }

    //v1.4 保险收尾（面板 hub 单例正常不析构，本函数纯防御）：先断四路信号防删除期
    //回环，再关设置弹窗、从工具栏壳摘除内容件（壳归主窗口所有不删）并回收控件条
    mPost3DResultPanel::~mPost3DResultPanel()
    {
        if (_realtimeAnimWidget == nullptr)
            return;
        //FR-13：面板析构退出未变形档——恢复既定系数防视口滞留置零态（QPointer 失效
        //时自动跳过；恢复后武装已清）
        if (_undeformedArmedRend != nullptr)
            restoreRealtimeDeformedShape(_undeformedArmedRend.data());
        _realtimeAnimWidget->closeSettingsPopup();
        if (_animBarAction != nullptr)
        {
            if (QWidget* bar = _realtimeAnimWidget->parentWidget())
            {
                if (auto* toolBar = qobject_cast<QToolBar*>(bar))
                    toolBar->removeAction(_animBarAction);
            }
            _animBarAction = nullptr;
        }
        _realtimeAnimWidget->deleteLater();
        _realtimeAnimWidget.clear();
    }

    //v1.4：面板退出瞬时态收口（§9 契约——宿主 setMainWidget 切换面板时触发，等值面/
    //切面图接管共享组等场景）：关闭设置弹窗防悬挂；播放链不动（切面板不切上下文，
    //与等值面接管共享组既定口径一致）
    void mPost3DResultPanel::initLightWidget(QWidget* parent)
    {
        //V1.3 光源弹窗（原型 lightSettingsPopup）：宽 300 锚定入口；标题栏"光源设置"+×；
        //光源位置 跟随/固定（XYZ 仅固定启用，三段拼接）；环境光/漫反射光/镜面光 三滑杆
        //（原型 0~1 步 0.01 默认 0.3——实现沿用 0~10 档 ÷10 与 guidata 既有存储刻度，见差异表）；
        //强度滑杆按原型删除（shiness 用 guidata 存量值下发，渲染行为不变）；
        //Qt::Popup 形态与对象范围弹窗同族（外点/Esc 自动关闭，无底部按钮）
        _lightWidget = new QWidget(parent, Qt::Popup | Qt::FramelessWindowHint);
        _lightWidget->setObjectName("LightWidget");
        _lightWidget->setAttribute(Qt::WA_StyledBackground, true);
        _lightWidget->setStyleSheet(QString(
            "QWidget#LightWidget{background:%1;border:1px solid %2;border-radius:%3px;}")
            .arg(MxFunctions::UiPalette::surfaceHex(), MxFunctions::UiPalette::borderHex())
            .arg(MxFunctions::UiMetrics::zoneRadius()));

        QVBoxLayout* outer = new QVBoxLayout(_lightWidget);
        outer->setContentsMargins(1, 1, 1, 1);
        outer->setSpacing(0);

        //标题栏 + 关闭钮（原型 picker-popup-header）
        auto* titleBar = new QWidget(_lightWidget);
        titleBar->setObjectName("LightWidgetTitleBar");
        titleBar->setFixedHeight(32);
        titleBar->setStyleSheet("QWidget#LightWidgetTitleBar{background:" +
            MxFunctions::UiPalette::headerHex() + ";}");
        QHBoxLayout* titleLayout = new QHBoxLayout(titleBar);
        titleLayout->setContentsMargins(10, 5, 10, 5);
        titleLayout->setSpacing(3);
        QLabel* titleLabel = new QLabel(QStringLiteral("光源设置"), titleBar);
        titleLabel->setStyleSheet(QString("QLabel{color:%1;font-size:%2px;font-weight:600;background:transparent;}")
            .arg(MxFunctions::UiPalette::textHex()).arg(MxFunctions::UiMetrics::bodyFontSize()));
        QToolButton* closeBtn = new QToolButton(titleBar);
        closeBtn->setIcon(QIcon(QStringLiteral(":/mMainWidgets/Icon/close3x.png")));
        closeBtn->setIconSize(QSize(22, 22));
        closeBtn->setToolTip(QStringLiteral("关闭光源设置"));
        closeBtn->setStyleSheet(
            "QToolButton{background:transparent;border:none;}"
            "QToolButton:hover{background:" + MxFunctions::UiPalette::hoverHex() + ";border-radius:2px;}");
        connect(closeBtn, &QToolButton::clicked, this, [this]() { slot_toggleLightPopup(false); });
        titleLayout->addWidget(titleLabel, 1);
        titleLayout->addWidget(closeBtn);
        outer->addWidget(titleBar);

        // ===== 内容区（原型 light-settings-body：grid gap 10 padding 8） =====
        const QString fieldFrame = QString(
            "QComboBox,QLineEdit{background:%1;border:1px solid %2;border-radius:%3px;color:%4;font-size:%5px;padding:0 6px;}"
            "QComboBox::drop-down{border:0;background:transparent;}"
            "QComboBox QAbstractItemView{background:%1;color:%4;selection-background-color:%6;selection-color:%4;}"
            "QLineEdit:disabled{color:%7;}")
            .arg(MxFunctions::UiPalette::surfaceHex(), MxFunctions::UiPalette::borderHex())
            .arg(MxFunctions::UiMetrics::zoneRadius()).arg(MxFunctions::UiPalette::textHex())
            .arg(MxFunctions::UiMetrics::bodyFontSize())
            .arg(MxFunctions::UiPalette::selectedHex(), MxFunctions::UiPalette::disabledHex());

        QGridLayout* grid = new QGridLayout();
        grid->setContentsMargins(10, 10, 10, 10);
        grid->setHorizontalSpacing(8);
        grid->setVerticalSpacing(10);
        grid->setColumnStretch(2, 1);
        int r = 0;

        //光源位置行：[光源位置][跟随/固定][X|Y|Z 三段拼接（仅固定启用）]
        QLabel* lbPos = new QLabel(QStringLiteral("光源位置"), _lightWidget);
        _comboLightPos = new QComboBox(_lightWidget);
        _comboLightPos->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
        _comboLightPos->setStyleSheet(fieldFrame);
        _comboLightPos->addItems({ QStringLiteral("跟随"), QStringLiteral("固定") });   //V1.3：原"自定义"更名"固定"
        connect(_comboLightPos, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_setLightIsDependentCamera(const QString&)));

        _lineEditX = new QLineEdit(QStringLiteral("0"), _lightWidget);
        _lineEditY = new QLineEdit(QStringLiteral("0"), _lightWidget);
        _lineEditZ = new QLineEdit(QStringLiteral("0"), _lightWidget);
        QWidget* wCoord = new QWidget(_lightWidget);
        QHBoxLayout* coordLay = new QHBoxLayout(wCoord);
        coordLay->setContentsMargins(0, 0, 0, 0);
        coordLay->setSpacing(0);
        const int cr = MxFunctions::UiMetrics::zoneRadius();
        const int ctrlH = MxFunctions::UiMetrics::controlHeight();
        for (int i = 0; i < 3; ++i)
        {
            QLineEdit* edit = (i == 0) ? _lineEditX : (i == 1) ? _lineEditY : _lineEditZ;
            edit->setFixedHeight(ctrlH);
            //三段拼接：首左圆角/末右圆角/中间去左边框（原型 .light-coordinate）
            const QString radius = (i == 0) ? QString("%1px 0 0 %1px").arg(cr)
                : (i == 2) ? QString("0 %1px %1px 0").arg(cr) : QString("0px");
            edit->setStyleSheet(QString(
                "QLineEdit{background:%1;border:1px solid %2;border-left-width:%3;border-radius:%4;color:%5;font-size:%6px;padding:0 6px;}"
                "QLineEdit:disabled{color:%7;}")
                .arg(MxFunctions::UiPalette::surfaceHex(), MxFunctions::UiPalette::borderHex())
                .arg(i == 0 ? 1 : 0).arg(radius)
                .arg(MxFunctions::UiPalette::textHex()).arg(MxFunctions::UiMetrics::bodyFontSize())
                .arg(MxFunctions::UiPalette::disabledHex()));
            edit->setValidator(new QRegularExpressionValidator(
                //任意实数：负号/小数点/科学计数法（1.5、-0.25、3e-2 均可；回填 'g' 格
                //式可能带 e 记法，键入中间态靠 PartialMatch 放行）
                QRegularExpression(QStringLiteral("^-?[0-9]*\\.?[0-9]*([eE][-+]?[0-9]*)?$")), edit));
            connect(edit, SIGNAL(returnPressed()), this, SLOT(slot_setLightPosition()));
            edit->setEnabled(false);   //默认"跟随"，坐标框禁用（仅固定启用）
            coordLay->addWidget(edit, 1);
        }
        grid->addWidget(lbPos, r, 0);
        grid->addWidget(_comboLightPos, r, 1);
        grid->addWidget(wCoord, r, 2);
        r++;

        //三滑杆行（环境光/漫反射光/镜面光）：[标签][0][滑杆][1]（原型 range-composite 只读上下限）
        struct LightRow { const char* label; };
        const LightRow rows[] = { { "环境光" }, { "漫反射光" }, { "镜面光" } };
        MxFunctions::mSlider** sliderSlots[] = { &_sliderAmbient, &_sliderDiffuse, &_sliderMirror };
        for (int i = 0; i < 3; ++i)
        {
            MxFunctions::mSlider* slider = new MxFunctions::mSlider(Qt::Horizontal);
            *sliderSlots[i] = slider;
            slider->setRange(0, 10);   //0~10 档 ÷10 = 0~1（guidata 既有刻度）
            slider->setValue(3);       //原型默认 0.3
            slider->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            connect(slider, SIGNAL(valueChanged(int)), this, SLOT(slot_setLightParameters(int)));

            QLabel* lbSlider = new QLabel(QString::fromUtf8(rows[i].label), _lightWidget);
            QLabel* lbLo = new QLabel(QStringLiteral("0"), _lightWidget);
            QLabel* lbHi = new QLabel(QStringLiteral("1"), _lightWidget);
            for (QLabel* lb : { lbSlider, lbLo, lbHi })
                lb->setStyleSheet(QString("QLabel{background:transparent;color:%1;font-size:%2px;}")
                    .arg(lb == lbSlider ? MxFunctions::UiPalette::textHex() : MxFunctions::UiPalette::mutedHex())
                    .arg(MxFunctions::UiMetrics::bodyFontSize()));
            grid->addWidget(lbSlider, r, 0);
            grid->addWidget(lbLo, r, 1, Qt::AlignRight | Qt::AlignVCenter);
            grid->addWidget(slider, r, 2);
            grid->addWidget(lbHi, r, 3, Qt::AlignLeft | Qt::AlignVCenter);
            r++;
        }

        outer->addLayout(grid);
        //原型定宽 300（高度随内容自适应；滑杆 Expanding 不约束 hint，必须钉宽防撑宽）
        _lightWidget->setFixedWidth(300);
        _lightWidget->adjustSize();
        _lightWidget->hide();
    }

    bool mPost3DResultPanel::new3DResultPanel(bool isRead, int caseid, QStringList paths,
        const QString& modelFilePath, bool notifyScanHint)
    {
        //读取结果文件
        if (isRead)
        {
            //通过分析工况创建（目录扫描分支无显式伴随网格概念，维持自动探测）
            if (caseid != -1)
            {
                _caseId = caseid;
                //mCaseBase* caseBase = getCVM->getModelData()->getManager<mCaseManager>(Physical_Case).getCaseData(_caseId);
                //if (caseBase == nullptr)        return false;
                //_mxdbDirPath = caseBase->getSolveDir();
                return readPostResultFile();
            }
            //直接导入结果文件
            else
            {
                _caseId = caseid;
                return filterFiles(paths, modelFilePath, notifyScanHint);
            }
        }
        else
        {
            //根据已有数据创建三维结果节点和视口
            MechCommon::mMechGlobalSignals::getInstance()->create3DResultSig();

            if (_curPostRend == nullptr) return false;

            REBUILD_PostRend* postRend = _curPostRend;
            if (postRend == nullptr) return false;
            // X1 件2：caseid→库名映射随 db 库族退役无源（旧 getPostDatabase(int) 语义）。
            // 有名键的活链走导入收尾侧（slot_postResultImported 按名登记）；本分支保持
            // 1d-D 以来的既成行为：库不可得即按失败返回。
            return false;
        }
        return true;
    }

    void mPost3DResultPanel::update3DResultViewport(int caseId, QStringList viewports)
    {
        _isUpdateResult = true;
        _updateViewNames = viewports;
        _caseId = caseId;

        readPostResultFile();
    }

    int mPost3DResultPanel::currentCoordinateType() const
    {
        //当前渲染坐标系类型：按 guidata 选中名查面板记录（全局/未定义/直角=0）
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return 0;
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return 0;
        const QString csName = guidata->_renderCoordSystem;
        if (csName.isEmpty() || csName == QString::fromUtf8("全局坐标系"))
            return 0;
        double origin[3];
        double axes[9];
        int typeIdx = 0;
        return mPostInfoHub::getInstance()->coordinateDefinitionByName(csName, origin, axes, typeIdx)
            ? typeIdx : 0;
    }

    //色表标题统一出口：云图三条绘制链（slot_showCloud/slot_setMostValue/
    //slot_changedFrame）与向量图 apply/clear 共用。仲裁口径=谁接管色条谁署名：
    //向量图数值着色档（arrowType==1，引擎 applyVectorRangeSnapshotInternal 同
    //条件接管色条数值域）期间标题写向量变量+分量后缀（着色值=矢量模或所选
    //分量值——2026-11-26 分量批，Mag=模长旧行为；分量显示名走 A1 共享映射，
    //坐标系类型按传入 guidata 解析，不依赖云图面板 _curViewName）；自定义通道
    //色为纯色箭头不接管色条，标题维持云图变量
    void mPost3DResultPanel::applyColorTableTitle(mxr::REBUILD_PostRender* postRender, MechPreData::mPostGUIData* guidata)
    {
        if (postRender == nullptr || guidata == nullptr)
            return;
        QString title;
        if (guidata->_vectorPlotActive && guidata->_vectorPlotArrowType == 1
            && !guidata->_vectorPlotVarName.isEmpty())
        {
            int coordType = 0;
            const QString csName = guidata->_renderCoordSystem;
            if (!csName.isEmpty() && csName != QString::fromUtf8("全局坐标系"))
            {
                double origin[3];
                double axes[9];
                int typeIdx = 0;
                if (mPostInfoHub::getInstance()->coordinateDefinitionByName(csName, origin, axes, typeIdx))
                    coordType = typeIdx;
            }
            title = guidata->_vectorPlotVarName + QStringLiteral(" - ")
                + componentDisplayTextByCoordType(guidata->_vectorPlotCompoName, coordType);
        }
        else
        {
            title = guidata->_cloudVarName;
            if (!guidata->_cloudCompo.isEmpty())
                title += " - " + componentDisplayText(guidata->_cloudCompo);
            if (!guidata->_cloudLayerName.isEmpty())
                title += " : " + guidata->_cloudLayerName;
        }
        postRender->getColorTableWindow()->SetTitle(0, "MxSim");
        postRender->getColorTableWindow()->SetTitle(1, title.toStdString().c_str());
    }

    QString mPost3DResultPanel::componentDisplayText(const QString& queryName) const
    {
        //A1：仅映射文件分量名（值层 gate 集）；Mag/Mises/Pressure 等其余名原样
        //（2026-11-26 映射表提升 mPostCorpusUiHelpers 共享件，向量图分量行同源，此处薄委托）
        return componentDisplayTextByCoordType(queryName, currentCoordinateType());
    }

    QString mPost3DResultPanel::componentQueryText(const QString& displayName) const
    {
        //A1 反查：按当前系类型逆向（非映射名/Mag 等原样返回；映射表内无歧义）
        const int t = currentCoordinateType();
        if (t == 1) {
            if (displayName == "R") return "X";
            if (displayName == "T") return "Y";
            if (displayName == "RR") return "XX";
            if (displayName == "TT") return "YY";
            if (displayName == "RT") return "XY";
            if (displayName == "TZ") return "YZ";
            if (displayName == "RZ") return "XZ";
        } else if (t == 2) {
            if (displayName == "R") return "X";
            if (displayName == "T") return "Y";
            if (displayName == "P") return "Z";
            if (displayName == "RR") return "XX";
            if (displayName == "TT") return "YY";
            if (displayName == "PP") return "ZZ";
            if (displayName == "RT") return "XY";
            if (displayName == "TP") return "YZ";
            if (displayName == "RP") return "XZ";
        }
        return displayName;
    }

    void mPost3DResultPanel::refreshCoordSystemCandidates(bool restoreFromGuidata)
    {
        //P3：候选=全局+用户坐标系记录（hub 单一源=坐标系面板会话记录）；
        //restore 按持久值恢复选中，联动刷新保持当前选中（候选消失回全局）
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        mPostGUIData* guidata = (postRend != nullptr) ? getCVM->getGUIDataByPostRender(postRend) : nullptr;
        const QString persisted = (restoreFromGuidata && guidata != nullptr)
            ? guidata->_renderCoordSystem : QString();
        const QString selected = mPostInfoHub::fillCoordSystemCombo(_comboCoordSystem, persisted);

        //候选快照与选中同步 guidata（会话持久；值未变等值写）
        if (guidata != nullptr)
        {
            guidata->_cloudCoordinateNames = mPostInfoHub::getInstance()->coordinateCandidateNames();
            guidata->_renderCoordSystem = selected;
        }
        // P3：记录联动刷新后活跃定义复核（轴系编辑/改名后定义随行更新）
        mPostInfoHub::getInstance()->syncActiveCoordinateToBridge(selected);
    }

    void mPost3DResultPanel::update3DResultPanel(QString viewname)
    {
        REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderByViewName(viewname);
        if (rebuildPostRend == nullptr)
        {
            return;
        }

        auto  postRender = rebuildPostRend->getPostRender();
        if (postRender == nullptr)
        {
            return;
        }

        QString postName = rebuildPostRend->getPostDataName();

        //获取GUI数据
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(rebuildPostRend);
        if (guidata == nullptr)
        {
            return;
        }

        //同步面板当前视口为本次刷新目标：下方 slot_chooseCase/chooseFrame 级联
        //按 _curViewName 查渲染器（正常交互里两者一致；会话恢复批量应用时
        //_curViewName 停留在回放绑定视口，不同步会使全部视口的工况/帧/变量
        //级联打到同一视口，其余视口无数据呈空白）
        //R2 Q-LIFE-1 审计修复：本函数是 _curViewName 第 4 写者，此前直写无浮层守卫
        //——导入/会话恢复级联对视口 B 调用时（浮层挂 A 播放中），下一 tick 按 B 取
        //渲染器驱 B 切帧全链（B 被误驱、A 冻结），与 P3-1 同类旁路。守卫统一走
        //switchViewGuard：异名即关浮层+按钮归位；同名（导入到当前视口）零动作，
        //浮层存活+setFrameCount 动态刷新的既有行为不变
        switchViewGuard(viewname);
        _curViewName = viewname;
        _curPostRend = rebuildPostRend;
        // S6 v1.2 播放快速路径配套：新结果数据落地本视口（首次导入/更新导入/
        // 会话恢复/应用到视口，统一收口于本函数）——复位 slot_chooseVariable
        // 七元组身份缓存，强制随后级联（slot_chooseCase→slot_chooseFrame→
        // slot_chooseVariable）首跑走完整路径：分量/层列表按新库重建+数据纪元
        // bump。否则同视口换文件且各下拉文本与旧身份巧合同名时，播放快速路径
        // 会误判"身份未变"跳过列表重建，guidata 分量/层列表滞留旧文件内容。
        // P1-1 判别式本身未动：真实身份变化照旧 bump；本复位语义即"数据纪元
        // 已变"，与 notifyDataChanged 注释口径（值数据将变化→置待重验）一致
        _lastChooseVarIdentity.clear();

        //获取所有工况（分析工况在前 + 派生工况拼接在后——D5 修订：派生工况进
        //当前视口下拉；getAllCaseNames 排除派生，其余消费方零感知）
        // 数据源=我们的 q 链（q3AllCaseNames/q3DerivedCaseNames，T 系换源）；
        // 行为=团队的空工况过滤（团队进账：新版格式无变量的初始帧 caseName 为空，
        // 不滤会以空串进工况下拉，帧名"1"与首个结果帧在 getFrameNumByCaseAndFrameName
        // 撞车导致切首帧变量表被解析到初始帧只剩 SolidColor）——q3 返回值与旧
        // getAllCaseNames 同形，空串过滤对其同样成立
        QStringList cnames = q3AllCaseNames(postName);
        cnames.removeAll(QString());
        const QStringList derivedCnames = q3DerivedCaseNames(postName);
        for (const QString& derived : derivedCnames)
        {
            if (!cnames.contains(derived))
                cnames.append(derived);
        }
        _comboCase->blockSignals(true);
        _comboCase->clear();
        _comboCase->addItems(cnames);
        if (!cnames.isEmpty())
            _comboCase->setCurrentIndex(0);
        _comboCase->blockSignals(false);
        guidata->_cloudCases = cnames;
        // 由于 addItems/setCurrentIndex 在信号阻塞期间完成，currentIndexChanged 不会触发，
        // 这里手动触发工况选择，使后续帧、变量级联刷新。
        if (!cnames.isEmpty())
            slot_chooseCase(cnames.first());
        //导入/新建/批量恢复后首显（时序同旧版：级联→绘制→FitView）。2026-11-23
        //模型颜色工具栏批：有无历史云图变量都经 drawCloudMap 同一入口——
        //_cloudRenderApplied 为真（会话恢复用户已应用的云图）=恢复云图；为假
        //（新导入，或存量会话 SolidColor 旧值）=slot_showCloud 的 plainModelColor
        //判据分流为模型颜色显示（仍走完整绑帧链几何上屏，按工具栏当前模式着色；
        //旧版此步默认选中 SolidColor 伪变量等价于此）。云图由用户点"应用渲染"/
        //选变量再出
        drawCloudMap();

        //更新三维结果菜单栏
        MechCommon::mMechGlobalSignals::getInstance()->update3DResultMenu(viewname);
        MechCommon::mMechGlobalSignals::getInstance()->updateResultMenuGUI();

        rebuildPostRend->FitView();
        // R5 缺陷修复：纯异步链下帧实例多未就绪，FitView 因包围盒空早退（与
        // mBaseRend.cpp:813 aabb.valid() 同判据）——未生效则置挂起旗标，由
        // slot_showCloud 就绪主链尾部补偿一次（只补导入首显，防切帧跳相机）
        if (!rebuildPostRend->getAABBOfView().valid())
        {
            guidata->_pendingFitView = true;
        }
        rebuildPostRend->updatePaint();
    }

    void mPost3DResultPanel::selectCaseByName(const QString& viewname, const QString& caseName)
    {
        REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderByViewName(viewname);
        if (rebuildPostRend == nullptr)
        {
            return;
        }

        QString postName = rebuildPostRend->getPostDataName();

        //获取GUI数据
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(rebuildPostRend);
        if (guidata == nullptr)
        {
            return;
        }

        //工况列表 = 分析工况 + 派生工况（口径同 update3DResultPanel 填充点）
        QStringList cnames = q3AllCaseNames(postName);
        const QStringList derivedCnames = q3DerivedCaseNames(postName);
        for (const QString& derived : derivedCnames)
        {
            if (!cnames.contains(derived))
                cnames.append(derived);
        }
        if (!cnames.contains(caseName))
            return;

        //同步面板当前视口（同 update3DResultPanel 的守卫口径）；派生帧物化=新结果
        //数据落地，复位变量身份缓存强制级联走完整路径
        switchViewGuard(viewname);
        _curViewName = viewname;
        _curPostRend = rebuildPostRend;
        _lastChooseVarIdentity.clear();

        _comboCase->blockSignals(true);
        _comboCase->clear();
        _comboCase->addItems(cnames);
        _comboCase->setCurrentText(caseName);
        _comboCase->blockSignals(false);
        guidata->_cloudCases = cnames;
        //重灌在信号阻塞下完成，手动触发工况级联：帧表/变量重建→标准绘制链接管
        slot_chooseCase(caseName);
    }

    bool mPost3DResultPanel::applyCloudSelection(const QString& viewname, const QString& caseName,
        const QString& frameName, const QString& varName,
        const QString& compoName, const QString& layerName,
        const QString& complexName, bool markMaxMin)
    {
        //工况级联（内含视口守卫/帧表重建/首帧标准链；caseName 无效时不动作，
        //靠下拉回读判失败——selectCaseByName 自身静默返回）
        selectCaseByName(viewname, caseName);
        if (_comboCase->currentText() != caseName)
        {
            mGlobalSignals::getInstance()->outputMessageSig(
                QString("applyCloudSelection：工况 %1 不在当前结果中").arg(caseName), true);
            return false;
        }

        //帧：按显示名":"前缀（工况内 1 起序号）匹配；空=保持级联后的首帧
        if (!frameName.isEmpty())
        {
            const QString wantToken = frameName.contains(":") ? frameName.split(":").at(0) : frameName;
            int frameIdx = -1;
            for (int i = 0; i < _comboFrame->count(); ++i)
            {
                const QString t = _comboFrame->itemText(i);
                const QString token = t.contains(":") ? t.split(":").at(0) : t;
                if (token == wantToken) { frameIdx = i; break; }
            }
            if (frameIdx < 0)
            {
                mGlobalSignals::getInstance()->outputMessageSig(
                    QString("applyCloudSelection：帧 %1 不在工况 %2 帧表内").arg(frameName, caseName), true);
                return false;
            }
            _comboFrame->blockSignals(true);
            _comboFrame->setCurrentIndex(frameIdx);
            _comboFrame->blockSignals(false);
            slot_chooseFrame(_comboFrame->itemText(frameIdx));
        }

        //变量：查无即失败（后续分量/层列表都挂在它上）；空=保持现状
        if (!varName.isEmpty())
        {
            const int varIdx = _comboVariable->findText(varName);
            if (varIdx < 0)
            {
                mGlobalSignals::getInstance()->outputMessageSig(
                    QString("applyCloudSelection：变量 %1 不在当前帧变量表内").arg(varName), true);
                return false;
            }
            _comboVariable->blockSignals(true);
            _comboVariable->setCurrentIndex(varIdx);
            _comboVariable->blockSignals(false);
            slot_chooseVariable(varName);
        }

        //分量/层/复数：blockSignals 选中后手动触发对应槽（槽内"记脏"，统一由
        //应用渲染收口）；查无保持变量默认选择不算失败（仍是有效云图）
        auto driveCombo = [this](QComboBox* combo, const QString& text,
            void (mPost3DResultPanel::* chooseSlot)(const QString&)) {
            if (text.isEmpty() || combo->findText(text) < 0)
                return;
            const int idx = combo->findText(text);
            combo->blockSignals(true);
            combo->setCurrentIndex(idx);
            combo->blockSignals(false);
            (this->*chooseSlot)(text);
        };
        driveCombo(_comboComponent, compoName, &mPost3DResultPanel::slot_chooseCompo);
        driveCombo(_comboLayer, layerName, &mPost3DResultPanel::slot_chooseLayer);
        driveCombo(_comboComplex, complexName, &mPost3DResultPanel::slot_chooseComplex);

        //图例最值标注（Max/Min 两侧分头发下发+持久化，口径同 slot_setPositionVisible，
        //后者依赖 sender() 区分行只能在此独立实现）
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend != nullptr)
        {
            if (auto postRender = postRend->getPostRender())
            {
                mxr::MinMaxLabelParams mmMax;
                mmMax.updateMask = mxr::MinMaxLabelParams::Mask_Max;
                mmMax.maxVisible = markMaxMin;
                PostCommon::ensureUpdateSceneObject(postRender.get(), mmMax);
                mxr::MinMaxLabelParams mmMin;
                mmMin.updateMask = mxr::MinMaxLabelParams::Mask_Min;
                mmMin.minVisible = markMaxMin;
                PostCommon::ensureUpdateSceneObject(postRender.get(), mmMin);
            }
            if (mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend))
            {
                guidata->_cloudShowMaxLine = markMaxMin;
                guidata->_cloudShowMinLine = markMaxMin;
            }
        }

        slot_applyRendering();
        return true;
    }

    bool mPost3DResultPanel::readPostResultFile()
    {
        if (_mxdbDirPath == nullptr)
        {
            mGlobalSignals::getInstance()->outputMessageSig(QString("未找到结果文件路径！"), true);
            return false;
        }

        QDir resultDir(_mxdbDirPath);
        if (!resultDir.exists())
        {
            mGlobalSignals::getInstance()->outputMessageSig(QString("未找到结果文件"), true);
            return false;
        }

        //获取文件夹下的所有结果文件
        resultDir.setFilter(QDir::Files | QDir::NoSymLinks);
        QStringList nameFilters;
        nameFilters << "*.mxdb" << "*.mxdb0" << "*.op2" << "*.rst" << "*.rth" << "*.odb" << "*.h3d" << "d3plot"
                    << "*.vtk" << "*.vtp" << "*.vtu" << "*.vtm" << "*.pvtp" << "*.pvtu";
        resultDir.setNameFilters(nameFilters);

        // 获取所有文件
        QStringList allResultFiles;
        QStringList fileList = resultDir.entryList();
        for (const QString& fileName : fileList)
        {
            QString fullPath = resultDir.absoluteFilePath(fileName);
            allResultFiles.append(fullPath);
        }

        if (allResultFiles.size() < 1)
        {
            mGlobalSignals::getInstance()->outputMessageSig(QString("未找到结果文件！"), true);
            return false;
        }

        //筛选新旧格式文件读取
        return filterFiles(allResultFiles);
    }

    bool mPost3DResultPanel::filterFiles(const QStringList paths, const QString& modelFilePath,
        bool notifyScanHint)
    {
        // vtk 系文件自动成组（多选 = 帧序列，文件名自然排序为帧序），与其余格式
        // 混选互不干扰：其余文件仍走 native/mxdb 原有分类逻辑
        QStringList vtkFiles;
        QStringList others;
        for (const QString& name : paths)
        {
            if (name.trimmed().isEmpty())
                continue;
            if (isVtkResultFile(name))
                vtkFiles.append(name.trimmed());
            else
                others.append(name);
        }
        const bool vtkOk = vtkFiles.isEmpty() ? true : importVtkFile(vtkFiles);
        if (others.isEmpty())
            return vtkOk;

        QHash<unsigned int, int> versions{};
        versions.insert(0xA1B1C202, 0);
        versions.insert(0xA1B1C201, 0);
        // 新版记录式格式（v07.mxdb 规范，单文件多工况多帧，无 .mxdb0）
        versions.insert(0xA1B1C601, 0);
        versions.insert(0xA1B1C602, 0);

        // 原生求解器结果分类（原 mIONativeFile::tryGetNativeSelection 规则收拢）：
        // 唯一 native 文件 + 可选唯一 .bdf 伴随网格；d3plot01..NN 族续文件忽略
        //（主文件会带全族）；多 native/多 bdf = 分类失败落后续分支。
        QString nativeFile;
        QString bdfFile;
        bool nativeSelection = false;
        bool nativeSelectionFailed = false;
        for (const QString& name : others)
        {
            if (name.trimmed().isEmpty())
                continue;
            const QFileInfo fileInfo(name.trimmed());
            const QString fileName = fileInfo.fileName();
            const bool isD3plotFamily = fileName.size() >= 7 && fileName.size() <= 9
                && fileName.left(6).compare(QStringLiteral("d3plot"), Qt::CaseInsensitive) == 0
                && std::all_of(fileName.mid(6).cbegin(), fileName.mid(6).cend(),
                    [](const QChar& c) { return c.isDigit(); });
            if (isNativeResultFile(name))
            {
                if (!nativeFile.isEmpty())
                    nativeSelectionFailed = true;
                else
                    nativeFile = QDir::cleanPath(fileInfo.absoluteFilePath());
            }
            else if (isD3plotFamily)
            {
                // 族续文件忽略
            }
            else if (fileInfo.suffix().compare(QStringLiteral("bdf"), Qt::CaseInsensitive) == 0
                || fileInfo.suffix().compare(QStringLiteral("nas"), Qt::CaseInsensitive) == 0)
            {
                if (!bdfFile.isEmpty())
                    nativeSelectionFailed = true;
                else
                    bdfFile = QDir::cleanPath(fileInfo.absoluteFilePath());
            }
        }
        nativeSelection = !nativeSelectionFailed && !nativeFile.isEmpty();
        if (nativeSelection)
        {
            //显式传入的伴随网格优先于paths里多选的.bdf（服务接口modelFilePath透传）
            const QString effectiveBdf = modelFilePath.isEmpty()
                ? bdfFile
                : QDir::cleanPath(QFileInfo(modelFilePath).absoluteFilePath());
            return importNativeFile(nativeFile, effectiveBdf) && vtkOk;
        }

        std::ifstream readf;
        //统计新格式文件
        for (auto name : others)
        {
            if (name.trimmed() == "")
                continue;
            readf.open(name.trimmed().toLocal8Bit(), ios::in | ios::binary);
            if (!readf.is_open())
            {
                continue;
            }

            readf.seekg(0);
            unsigned int v;
            readf.read((char*)&v, sizeof(unsigned int));

            if (versions.constFind(v) != versions.cend())
            {
                versions[v]++;
            }

            readf.close();
        }

        //所选文件没有新格式文件
        if (versions[0xA1B1C202] == 0 && versions[0xA1B1C201] == 0
            && versions[0xA1B1C601] == 0 && versions[0xA1B1C602] == 0)
        {
            return importOldFile(others) && vtkOk;
        }
        else if ((versions[0xA1B1C202] == 1 || versions[0xA1B1C201] == 1
            || versions[0xA1B1C601] == 1 || versions[0xA1B1C602] == 1) && others.size() == 1)//所选文件只有一个新格式文件
        {
            return importNewFile(others[0], notifyScanHint) && vtkOk;
        }
        return false;
    }

    void mPost3DResultPanel::importRepeatModel(QString modelName)
    {
        //QString postName = modelName;
        ////新建视口并存储数据图
        //REBUILD_PostRend* postRend = _curPostRend;
        //if (postRend == nullptr)
        //	return;
        //QString oldName = postRend->getPostDataName();
        //QPointer<mPostDataBase> dp = postDbByName(oldName);
        //if (dp != nullptr)
        //{
        //	if (postRend != nullptr)
        //	{
        //		oldName = postRend->getPostDataName();
        //		QPointer<mPostDataBase> dp = postDbByName(oldName);
        //		if (dp != nullptr)
        //		{
        //			if (oldName != postName)
        //			{
        //				int count = mViewportManager::getInstance()->getRepeatModelViewCount(oldName);
        //				if (count <= 1)
        //				{
        //					//删除数据库
        //					getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).deletePostDatabase(oldName);
        //				}
        //				else
        //				{
        //					//清除该视图对应的模型数据库中变化的数据
        //					getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).deleteViewData(postRend->getViewportName(), oldName);
        //				}
        //			}
        //			QString viewName = postRend->getViewportName();
        //			PostCommon::CameraManager::getInstance().removeObserver(postRend);
        //			postRend = mViewportManager::getInstance()->clearViewport3D(postRend);
        //		}
        //	}
        //}
        //else
        //{
        //	mSubWindow* msWindow = mViewportManager::getInstance()->getSubWindowFromViewportREBUILD(postRend);
        //	mViewportManager::getInstance()->activeSub(msWindow);
        //}

        //_curPostRend = postRend;
        //postRend->setPostDataName(postName);
        //auto postrender = postRend->getPostRender();

        //if (postrender != nullptr)
        //{

        //	auto postRender = postRend->getPostRender();
        //	connect(postRender.get(), &mxr::REBUILD_PostRender::finishedPickSig, mViewportManager::getInstance(), &mViewportManager::finishedPickSigManger);
        //	connect(postRender.get(), &mxr::REBUILD_PostRender::updateAnimationPanelSig, mViewportManager::getInstance(), &mViewportManager::updateAnimationPanelSigManger);
        //	connect(postRender.get(), &mxr::REBUILD_PostRender::finishedDragSig, mViewportManager::getInstance(), &mViewportManager::finishedDragSigManger);

        //}

        //QPointer<mPostDataBase> modeldb = postDbByName(postName);
        //int frameId = 1;
        //QString viewName = postRend->getViewportName();

        ////设置当前视图对应的部件的显隐、颜色数据以及部件包含的单元的显隐、选中数据
        //auto model = modeldb->getModelData(frameId);
        //if (model == nullptr)
        //	return;
        //model->setCurViewPartData(postRend->getViewportName());

        ////重构渲染面
        //mPostParseMesh* parse = new mPostParseMesh(this);
        //parse->ParseMesh(model);
        //delete parse;
        //parse = nullptr;

        //QString str = postName + "_##_" + viewName;
        ////读取后处理文件完成
        //emit finishedReadPostFileSig(str);

        //// 没导入完成前禁止鼠标操作
        //QApplication::restoreOverrideCursor();
    }

    bool mPost3DResultPanel::importNativeFile(const QString& filename,
        const QString& explicitBdfFile)
    {
        // 2026-11 native 重启（0.3.13 适配，X1 断供解除）：read_result 工作线程 →
        // PostSourceBridge 商软桥 → corpus 会话三登记（NativeReadersIO/mIONativeFile，
        // 镜像 importNewFile 的线程编排；旧 mPost* 写者形态不复活——00 决策 J2）。
        QApplication::setOverrideCursor(QCursor(Qt::WaitCursor));
        auto* nativeImport = new MIOFile::mIONativeFile(filename, explicitBdfFile, this);
        //捕获宿主模型（同 _mxdbThreadOwner：失败分支按捕获ID操作，防切模型漂移）
        _nativeImportOwner.insert(nativeImport, getCVM->getModelData()->getModelDataID());
        connect(nativeImport, &MIOFile::mIONativeFile::finished,
                this, &mPost3DResultPanel::slot_nativeImportFinished);
        nativeImport->start();
        return true;
    }

    void mPost3DResultPanel::slot_nativeImportFinished()
    {
        // 编排口径同 slot_mxdbThreadFinished：失败发归属失败通知；成功发
        // finishedReadPostFileSig(postname) 驱动下游树/面板（值面全部经
        // findPostCorpusQuery/帧表登记处消费）
        auto* nativeImport = qobject_cast<MIOFile::mIONativeFile*>(sender());
        if (nativeImport == nullptr)
        {
            QApplication::restoreOverrideCursor();
            return;
        }
        if (!nativeImport->isReadSuccess())
        {
            const int ownerID = _nativeImportOwner.value(nativeImport, -1);
            _nativeImportOwner.remove(nativeImport);
            nativeImport->exit();
            nativeImport->wait();
            nativeImport->deleteLater();
            QApplication::restoreOverrideCursor();
            emit MechCommon::mMechGlobalSignals::getInstance()->postResultImportFailedSig(ownerID);
            return;
        }
        const QString postname = nativeImport->getModelName();
        _finishedImportOwnerID = _nativeImportOwner.value(nativeImport, -1);
        _nativeImportOwner.remove(nativeImport);
        nativeImport->exit();
        nativeImport->wait();
        nativeImport->deleteLater();

        QString str = postname;
        //读取后处理文件完成
        emit finishedReadPostFileSig(str);
        mGlobalSignals::getInstance()->setProgressBarValue(100);
        QApplication::restoreOverrideCursor();
    }

    bool mPost3DResultPanel::importVtkFile(const QStringList& filenames)
    {
        // X1 断供窗口（P4-b 收口批）：VTK 结果导入链（mIOVtkFile/VtkDataBuilder）
        // 随 mPost* 退役整体下线，入口保留报错（口径同 importNativeFile）。
        // W3/W4 恢复点见 x1-report.md §四。
        Q_UNUSED(filenames);
        const bool isChinese = MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
        mGlobalSignals::getInstance()->outputMessageSig(2, isChinese
            ? QStringLiteral("VTK 结果文件导入暂不可用，将在后续版本恢复。")
            : QStringLiteral("VTK result file import is temporarily unavailable and will be restored in a later version."),
            true);
        return false;
    }

    bool mPost3DResultPanel::importNewFile(const QString& filename, bool notifyScanHint)
    {
        QApplication::setOverrideCursor(QCursor(Qt::WaitCursor));
        //重导同文件：摘除池内旧 reader（其句柄/内部态随旧导入失效，沿用只会读取失败）
        if (MIOFile::mMxdbThread* pooled = _mxdbNewReaderPool.take(filename))
            pooled->deleteLater();
        //if (db != nullptr)
        //{
        //	QFileInfo file(filename);
        //	QString modelName = file.baseName();
        //	//导入重复模型
        //	importRepeatModel(modelName);
        //	return;
        //}

        // X1 1d-C：db 建库登记段（new mPostDataBase+addPhysicalFieldP）随
        // session-only 化删除——导入产物只进会话登记表（桥会话/帧表/集合），
        // 名键=mPathName+baseName 由导入器收尾自推。
        mMxdbThread* mxdbImport = new mMxdbThread(filename);
        //新版格式大文件扫描提示开关：仅用户手动导入提示（会话恢复的自动导入静默）
        mxdbImport->setNotifyScanHint(notifyScanHint);
        //捕获宿主模型（同 _nativeReaderOwner：失败分支按捕获ID操作，防切模型漂移）
        _mxdbThreadOwner.insert(mxdbImport, getCVM->getModelData()->getModelDataID());
        connect(mxdbImport, &mMxdbThread::finished, this, &mPost3DResultPanel::slot_mxdbThreadFinished);
        mxdbImport->start();
        return true;
    }

    bool mPost3DResultPanel::importOldFile(const QStringList& filenames)
    {
        return this->openPostFileNames(filenames);
    }

    bool mPost3DResultPanel::openPostFileNames(const QStringList& names)
    {
        if (names.size() < 1)
        {
            return false;
        }
        /**********************整理选中的文件*************************/
        //按照名称筛选分类
        QMultiHash<QString, QString> postframefiles;
        QHash<QString, QString> postinitfile;

        //判断是否选中
        bool isSelect = false;
        QFileInfoList fileInfos;
        for (auto name : names)
        {
            //获取选中文件中的mxdb0文件
            if (name.contains(".mxdb0"))
            {
                QFileInfo iniinfo(name);
                fileInfos.append(iniinfo);
                isSelect = true;
            }
        }

        if (!isSelect)
        {
            //获取当前文件夹下所有的mxdb0文件
            QFileInfo initinfo(names.at(0));
            QDir filedir = initinfo.absoluteDir();
            QStringList db0filter = QStringList{ QString("*.mxdb0") };
            fileInfos = filedir.entryInfoList(db0filter, QDir::Files, QDir::Time | QDir::Reversed);
        }

        for (QFileInfo finfo : fileInfos)
        {
            postinitfile.insert(finfo.completeBaseName(), finfo.absoluteFilePath());
        }
        //提取所有选中的mxdb文件
        QStringList initnames = postinitfile.keys();
        const bool hasEmptyInit = initnames.contains(QString());
        for (QString filename : names)
        {
            QFileInfo finfo(filename);
            QString fsuffix = finfo.suffix();
            QString fname = finfo.completeBaseName();
            if (fsuffix != "mxdb")
                continue;
            QString bestInit;
            int bestLen = -1;
            for (QString initname : initnames)
            {
                if (initname.isEmpty())
                    continue;
                int nbyte = initname.size();
                if (nbyte + 1 <= fname.size() && fname.left(nbyte) == initname && fname.at(nbyte) == "_")
                {
                    if (nbyte > bestLen)
                    {
                        bestLen = nbyte;
                        bestInit = initname;
                    }
                }
            }
            if (!bestInit.isEmpty())
            {
                postframefiles.insert(bestInit, filename);
            }
            else if (hasEmptyInit && initnames.size() == 1)
            {
                postframefiles.insert(QString(), filename);
            }
        }
        QStringList postnames = postframefiles.uniqueKeys();

        if (postnames.size() <= 0)
        {
            if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
            {
                mGlobalSignals::getInstance()->outputMessageSig("结果文件没有帧文件或者初始构型文件！");
            }
            else if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 1)
            {
                mGlobalSignals::getInstance()->outputMessageSig(2, QString("The result file does not have a frame file or initial configuration file!"), true);
            }
            return false;
        }

        for (QString pname : postnames)
        {
            QStringList framefiles = postframefiles.values(pname);
            if (framefiles.size() < 1)
            {
                if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
                {
                    mGlobalSignals::getInstance()->outputMessageSig(2, QString("结果 %1 没有帧文件！").arg(pname), true);
                }
                else if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 1)
                {
                    mGlobalSignals::getInstance()->outputMessageSig(2, QString("Result %1 no frame file!").arg(pname), true);
                }
                continue;
            }
            //若没有选择初始构型文件，则自动获取
            QString initfile = postinitfile.value(pname);
            if (initfile.isEmpty())
            {
                if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
                {
                    mGlobalSignals::getInstance()->outputMessageSig(2, QString("结果 %1 没有初始构型文件！").arg(pname), true);
                }
                else if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 1)
                {
                    mGlobalSignals::getInstance()->outputMessageSig(2, QString("Result %1 no initial configuration file available!").arg(pname), true);
                }
                continue;
            }
            //对帧文件进行排序
            QCollator collator;
            collator.setNumericMode(true);
            std::sort(framefiles.begin(), framefiles.end(), [&collator](const QString& str1, const QString& str2) {
                return collator.compare(str1, str2) < 0;
                });

            //重导同结果：摘除老格式池内旧 reader（库查找已落空，沿用只会读取失败）
            if (MIOFile::mIMxdbFile1* pooled = _mxdbOldReaderPool.take(initfile))
                pooled->deleteLater();
            QFileInfo inifinfo(initfile);
            //QString dbName = inifinfo.baseName();
            //QPointer<mPostDataBase> db = postDbByName(dbName);
            //if (db != nullptr)
            //{
            //	importRepeatModel(dbName);
            //	return;
            //}

            QString inifname = inifinfo.completeBaseName();
            if (inifname.isEmpty())
                inifname = inifinfo.dir().dirName();
            // X1 1d-C：db 建库登记段（new mPostDataBase+setFile+addPhysicalFieldP）
            // 随 session-only 化删除——导入产物只进会话登记表，名键=初始帧路径
            // +completeBaseName（与旧建库名规则同源）由导入器收尾自推。
            //记录 postName -> 初始帧文件，供后续按需读取判断产品线使用
            _postInitFiles.insert(pname, initfile);
            //读取文件
            mIMxdbFile1* mxdbThread1 = new mIMxdbFile1(initfile, framefiles);
            //捕获宿主模型（同 _nativeReaderOwner；整组文件同宿主，逐线程登记）
            _mxdbOldThreadOwner.insert(mxdbThread1, getCVM->getModelData()->getModelDataID());
            connect(mxdbThread1, SIGNAL(readFileSuccessSig(const QString&)), this, SLOT(slot_readFileSuccess(const QString&)));
            // 这个信号和槽函数是有边界的，不会影响到其他的slot_mxdbThreadFinished
            connect(mxdbThread1, SIGNAL(finishedImportAllMxDbFileSig()), this, SLOT(slot_mxdbOldThreadFinished()));
            mxdbThread1->start();
        }
        return true;
    }

    void mPost3DResultPanel::getLongestInitFileName(QStringList& ininames)
    {
        if (ininames.isEmpty())
        {
            return;
        }

        int maxLength = 0;
        foreach(const QString & str, ininames)
        {
            maxLength = qMax(maxLength, str.length());
        }

        QStringList filteredList;
        foreach(const QString & str, ininames)
        {
            if (str.length() == maxLength)
            {
                filteredList.append(str);
            }
        }
        ininames = filteredList;
    }

    void mPost3DResultPanel::updateInformation()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;
        QString postname = postRend->getPostDataName();


        //获取GUI数据
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr)
            return;

        int totalcase = q3AllCaseNames(postname).size();
        int totalframe = q3TotalFrameCount(postname);
        _labelCase->setText(MxFunctions::mNumberToString(totalcase));
        _labelTotalFrame->setText(MxFunctions::mNumberToString(totalframe));
        _labelMax->setText(MxFunctions::mNumberToString(guidata->_cloudMaxValue));
        _labelMin->setText(MxFunctions::mNumberToString(guidata->_cloudMinValue));
    }

    int mPost3DResultPanel::saveCloudPresetSnapshot()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return -1;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return -1;

        MechPreData::CloudPresetSnapshot snapshot;
        snapshot._presetName = QString("云图缓存_%1").arg(guidata->_cloudPresets.size() + 1);
        //变量组与范围值取面板当前状态：guidata 仅在绘制时提交（slot_showCloud），
        //未重新应用渲染前是旧值（曾出现切换分量后缓存仍是旧分量的问题）
        snapshot._cloudCase = _comboCase->currentText();
        snapshot._cloudFrame = _comboFrame->currentText();
        snapshot._cloudVarName = _comboVariable->currentText();
        snapshot._cloudCompo = componentQueryText(_comboComponent->currentText());   // A1：快照存查询名
        snapshot._cloudLayerName = _comboLayer->currentText();
        snapshot._cloudComplex = _comboComplex->currentText();
        //角点数据取面板当前状态（变量组同口径；仅角点变量可勾，回放经门控）
        snapshot._useCornerData = _checkCornerData->isChecked();
        snapshot._smoothMethod = _comboSmoothMethod->currentText();
        //数据处理组其余两项取面板当前状态（与变量组同口径；跨部件 guidata 仅在交互时同步）
        snapshot._smoothAcrossParts = _checkAcrossParts->isChecked();
        snapshot._smoothVariationEnabled = _checkVariationEnabled->isChecked();
        snapshot._smoothVariationLimit = _editVariationLimit->text().toDouble();
        snapshot._rangeMode = _comboRangeMode->currentText();
        snapshot._cloudMaxValue = _legendMax->lineEdit()->text().toDouble();
        snapshot._cloudMinValue = _legendMin->lineEdit()->text().toDouble();
        //离散由各自控件交互即时提交 guidata，直接读取即可
        snapshot._cloudDiscrete = guidata->_cloudDiscrete;
        snapshot._cloudDiscreteNum = guidata->_cloudDiscreteNum;
        snapshot._cloudIsEquivariance = guidata->_cloudIsEquivariance;
        //——对象及坐标系——
        snapshot._cloudCoordinate = guidata->_cloudCoordinate;
        snapshot._currentCoordinateName = guidata->_currentCoordinateName;
        snapshot._renderCoordSystem = guidata->_renderCoordSystem;
        //——图例与显隐标注——
        snapshot._legendRange = guidata->_legendRange;
        snapshot._cloudShowMax = guidata->_cloudShowMax;
        snapshot._cloudShowMin = guidata->_cloudShowMin;
        snapshot._cloudShowMaxLine = guidata->_cloudShowMaxLine;
        snapshot._cloudShowMinLine = guidata->_cloudShowMinLine;

        guidata->_cloudPresets.append(snapshot);
        return guidata->_cloudPresets.size() - 1;
    }

    bool mPost3DResultPanel::eventFilter(QObject* obj, QEvent* ev)
    {
        //信息组收起时联动关闭光源弹窗（面板级互斥，原型 closeLightSettings 时机之一）
        if (obj == _infoFold && ev->type() == QEvent::Hide && _lightWidget != nullptr)
            _lightWidget->hide();
        //光源弹窗隐藏（外点/Esc/关闭钮）→ 归位入口钮 checked 态（屏蔽回路触发）
        if (obj == _lightWidget && ev->type() == QEvent::Hide && _btnLight != nullptr
            && _btnLight->isChecked())
        {
            _btnLight->blockSignals(true);
            _btnLight->setChecked(false);
            _btnLight->blockSignals(false);
        }
        return QWidget::eventFilter(obj, ev);
    }

    void mPost3DResultPanel::hideEvent(QHideEvent* event)
    {
        //面板退出（宿主 setMainWidget 切换面板触发，见技能 §9）：退出全部瞬时态——
        //拾取态、光源弹窗；已拾取数据与面板参数保留（拾取条弹窗为 Qt::Popup，
        //随宿主隐藏自动关闭，防悬挂双保险同旧清单弹窗口径）
        mPanelBase::hideEvent(event);
        //拾取控件收口：失活（清视口过滤器/高亮/工具栏白名单由 pickActiveChanged 链收口）
        //并置隐藏态拒绝再激活；面板重显由 showEvent 对称恢复。
        //守卫：折叠组已被等值面面板接管（拾取条物理在其布局内）时只失活不隐藏——
        //setPickWidgetVisible(false) 的显式隐藏跨 reparent 保持，会把外借中的拾取条
        //藏死且本面板 showEvent 在等值面激活期间不会发生（当前挂载时序为"先切面板
        //后接管"，此守卫不触发，纯防时序变化；接管期的恢复/收口由等值面侧调用
        //setSharedObjectPickVisible/deactivateSharedObjectPick 承担）
        if (_objectPickController != nullptr)
        {
            if (_objectFold != nullptr && _objectFold->parentWidget() != this)
                deactivateSharedObjectPick();
            else
                _objectPickController->setPickWidgetVisible(false);
        }
        if (_lightWidget != nullptr && _lightWidget->isVisible())
            _lightWidget->close();
        //v1.4 动画设置弹窗随面板退出收口（防悬挂；原独立 hideEvent 实现并入此处）
        if (_realtimeAnimWidget != nullptr)
            _realtimeAnimWidget->closeSettingsPopup();
    }

    void mPost3DResultPanel::showEvent(QShowEvent* event)
    {
        mPanelBase::showEvent(event);
        //隐藏期 setPickWidgetVisible(false) 的对称恢复（控件可再激活；
        //已拾取数据保留在控件数据模型，条体显示随数据自动恢复）
        if (_objectPickController != nullptr)
            _objectPickController->setPickWidgetVisible(true);
    }

    void mPost3DResultPanel::slot_saveCloudPreset()
    {
        int presetIndex = saveCloudPresetSnapshot();
        if (presetIndex < 0) return;

        //树上在"云图"根下登记缓存节点（接收端仅缓存界面参数、不新建视口，2026-11-05
        //去视口化；恢复＝单击缓存节点回填重绘，或回填后点"应用渲染"）
        MechCommon::mMechGlobalSignals::getInstance()->createCloudPresetSig(_curViewName, presetIndex);
    }

    void mPost3DResultPanel::slot_clearRendering()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        auto postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);

        //清除云图着色，按"模型颜色"工具栏当前模式恢复显示（2026-11-23 起替代
        //固定 ShowSolidColor：按部件/按材料/按属性三态，覆盖表下发+重传+回纯色
        //模式均在 applyModelColorMode 内）；不删缓存节点、不清工作参数
        if (guidata != nullptr)
            mPostDisplayMenuFunction::getInstance()->applyModelColorMode(
                postRend, postRender.get(), guidata);
        else
            postRender->updateAllModelOperate(ShowSolidColor);   // guidata 缺失兜底（老行为）
        if (guidata != nullptr)
            guidata->_cloudRenderApplied = false;
        _btnClearRendering->setEnabled(false);
    }

    void mPost3DResultPanel::slot_applyRendering()
    {
        //应用前校验：视口/数据就绪，工况、帧、变量有效（帧号换算同 slot_showCloud）
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        mPostGUIData* guidata = (postRend != nullptr) ? getCVM->getGUIDataByPostRender(postRend) : nullptr;
        QString postName = (postRend != nullptr) ? postRend->getPostDataName() : QString();
        if (postRend == nullptr || guidata == nullptr || postName.isEmpty())
        {
            mGlobalSignals::getInstance()->outputMessageSig(QString("云图数据未就绪，无法应用渲染！"), true);
            return;
        }
        if (_comboCase->currentText().isEmpty() || _comboFrame->currentText().isEmpty() || _comboVariable->currentText().isEmpty())
        {
            mGlobalSignals::getInstance()->outputMessageSig(QString("请先选择云图的工况、帧与变量！"), true);
            return;
        }
        QString fName = _comboFrame->currentText();
        if (fName.contains(":")) fName = fName.split(":").at(0);
        int fi = q3FrameNumByCaseAndFrameName(postName, _comboCase->currentText(), fName);
        if (fi <= 0 || !q3FrameModelReady(postName, fi))
        {
            mGlobalSignals::getInstance()->outputMessageSig(QString("当前帧没有结果数据，无法应用渲染！"), true);
            return;
        }

        guidata->_cloudRenderApplied = true;
        _btnClearRendering->setEnabled(true);

        //上下限/范围类待提交：整幅重绘前经 slot_setMostValue 落库（图例范围"手动"档
        //锁定值域=guidata._cloudMaxValue/MinValue 由此写入；逐帧/全程档绘制时按模式重算）
        if (_rangeEditPending)
        {
            slot_setMostValue(true);
            _rangeEditPending = false;
        }

        //离散三件套待下发：仅在用户改动/回填恢复过后重放（先重放到渲染会话再整幅
        //重绘；帧切换不重放，渲染会话自带状态）
        if (_discreteEditPending)
        {
            if (auto postRender = postRend->getPostRender())
                applyDiscreteSettings(postRender.get(), guidata);
            _discreteEditPending = false;
        }

        drawCloudMap();

        //数值过滤随应用统一下发（模式/过滤值取当前面板；边界取重绘后图例值域）
        dispatchCloudFilter();
    }

    void mPost3DResultPanel::slot_openDeformation()
    {
        //经总线打开变形控制面板（hub 接收端调度）
        MechCommon::mMechGlobalSignals::getInstance()->clickDeformationSig();
    }

    void mPost3DResultPanel::slot_applyInlineDeformation()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;
        if (postRend->getViewportName() != _curViewName)
            return;

        auto postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        if (postRender->frameProxy(postRender->currentFrame()) == nullptr) return;

        //内联输入按"等比例"语义写回 guidata 并应用
        bool ok = false;
        double val = _editInlineDeformCoef->text().trimmed().toDouble(&ok);
        if (!ok)
        {
            _editInlineDeformCoef->setText(MxFunctions::mNumberToString(1, 'f', 6));
            val = 1.0;
        }

        guidata->_deformType = QString("一致");
        guidata->_deformFactor = QVector3D(val, val, val);
        guidata->_deformUniformScale = val;	//等比例语义，与变形面板分开保存口径一致
        applyPostDeformation(postRend, guidata);
        //截面剖切跟随变形系数：切片算法快照含变形，重提交即按新几何重切
        refreshSectionCutIfActive(postRend, guidata);
    }

    void mPost3DResultPanel::slot_chooseObjectType(const QString& text)
    {
        //范围字段随对象类型联动（单元=3 项/部件=5 项）；V1.3：类型切换后范围重置"所有X"
        //（原型 dataset.renderObjectScope='all'），原越界回退逻辑保留在控制器内
        _btnObjectScope->setObjectType(_objectTypeCombo->currentIndex() == 0 ? 0 : 1);
        _btnObjectScope->setScope(1);

        //类型切换语义重置：清空拾取数据并解除拾取（旧类型数据不带入新类型防空集混计；
        //拾取过滤器按激活时类型设定，切换后旧过滤器失效，统一解除由用户重新进入拾取）
        if (_objectPickController != nullptr)
        {
            if (_objectPickController->isPickActive())
                _objectPickController->setPickActive(false);
            _objectPickController->displayData(PickWidgetData{});
            _objectPickController->setDefultTip(_btnObjectScope->scopeText());
        }

        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        guidata->_renderObjectType = text;   //渲染TODO：渲染对象类型（信号携带的新类型文本）
        guidata->_renderObjectScope = _btnObjectScope->scopeText();
    }

    void mPost3DResultPanel::slot_objectPickActiveChanged(bool active)
    {
        if (_objectPickController == nullptr) return;
        REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
        if (active)
        {
            //激活前置校验（原 slot_objectPickToggled 口径）：后处理上下文无效立即失活回退
            if (postRend == nullptr || postRend->getPostRender() == nullptr)
            {
                _objectPickController->setPickActive(false);
                return;
            }
            //按对象类型设过滤器（单元=单元拾取/部件=部件拾取）；收割（ReadyToReadContainer
            //连接）、高亮与重入回显（激活时历史数据写回选择容器）由拾取栈控制器自管
            postRend->setPickFilter(_objectTypeCombo->currentIndex() == 0
                ? mxr::PickFilter::PickMeshElement : mxr::PickFilter::PickMeshPart);
        }
        else
        {
            //失活：清过滤器与拾取高亮（控制器已清共享选中容器），恢复工具栏全部拾取类型
            if (postRend != nullptr)
                postRend->setPickFilter(mxr::PickFilter::PickNothing);
            emit MxFunctions::mGlobalSignals::getInstance()->setPickTypesEnabledSig(QVector<bool>());
        }
    }

    void mPost3DResultPanel::setDeformationRowVisible(bool visible)
    {
        //V1.3 尾部双列区：变形系数是双列区右半区（同组行保留、仅隐藏右半），角点数据复选保留
        if (_deformCoefRow == nullptr) return;
        _deformCoefRow->setVisible(visible);
    }

    void mPost3DResultPanel::setSharedObjectPickVisible(bool visible)
    {
        //共享拾取条可见性转发（等值面接管方调用，语义见头文件注释）
        if (_objectPickController == nullptr) return;
        _objectPickController->setPickWidgetVisible(visible);
    }

    void mPost3DResultPanel::deactivateSharedObjectPick()
    {
        //仅收口武装态（清视口过滤器/高亮由 pickActiveChanged 链承担），不动可见性
        if (_objectPickController == nullptr || !_objectPickController->isPickActive())
            return;
        _objectPickController->setPickActive(false);
    }

    void mPost3DResultPanel::slot_chooseSmoothMethod(int index)
    {
        //高级磨平变化率行仅"高级磨平"档位显示（同原型条件行）
        if (_planishFold != nullptr && _variationRow != nullptr)
            _planishFold->setRowVisible(_variationRow, _comboSmoothMethod->itemText(index) == QString("高级磨平"));

        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        //保持与旧版"默认/磨平"两态一致的映射：无→默认，其余→磨平
        guidata->_smoothMethod = _comboSmoothMethod->itemText(index);
        guidata->_cloudSmooth = (index == 0);
        guidata->_cloudPlanish = (index >= 1);
        _checkAcrossParts->setEnabled(index != 0);
        //延迟应用：磨平方式待"应用渲染"生效（slot_showCloud 绘制时现读 _comboSmoothMethod）
        markCloudDirty();
    }

    void mPost3DResultPanel::slot_variationToggled(bool checked)
    {
        _editVariationLimit->setEnabled(checked);

        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        guidata->_smoothVariationEnabled = checked;   //渲染TODO：高级磨平
    }

    void mPost3DResultPanel::refreshLegendBoundEditState()
    {
        //仅"手动"档可改上下限（逐帧/全程值域自动计算，复位随之锁定——复位语义=
        //恢复自动值域，仅在手动锁定时有意义）；眼睛显隐独立不受档位影响。
        //统一出口：构造/图例范围切换/模式切换/回填四处共调，曾各自为政互相覆盖
        //（切换槽设禁用后被模式槽按"所有部件"档重启用，非手动档仍可编辑——
        //2026-11-13 用户走查反馈收口）
        const bool editable = _legendRangeChoice->currentText() == QString("手动");
        _legendMax->setEditEnabled(editable);
        _legendMax->setResetEnabled(editable);
        _legendMin->setEditEnabled(editable);
        _legendMin->setResetEnabled(editable);
    }

    void mPost3DResultPanel::slot_chooseLegendRange()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        const QString range = _legendRangeChoice->currentText();
        guidata->_legendRange = range;
        //上下限编辑/复位随档位启停（仅手动可改，统一出口）
        refreshLegendBoundEditState();
        //延迟应用：图例范围切换与其它云图参数一致，待"应用渲染"时按当前范围模式/图例
        //范围统一解析值域（slot_chooseRangeType 仅持久化模式+记待应用+记脏）
        slot_chooseRangeType(_comboRangeMode->currentIndex());
    }

    void mPost3DResultPanel::slot_labelHide()
    {
        //信息标签显隐切换（同渲染图例 slot_showOrHideColorBar 模式：
        //隐藏态按钮变"显示"并禁用复位/自定义，内容与字体由注释面板管理）
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;
        auto postRender = postRend->getPostRender();
        if (postRender == nullptr) return;
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;
        mxr::mPostFrameText* viewtext = postRender->getPostFrameText();
        if (viewtext == nullptr) return;

        guidata->_cloudInfoLabelVisible = !guidata->_cloudInfoLabelVisible;
        if (guidata->_cloudInfoLabelVisible)
        {
            _btnLabelHide->setText("隐藏");
            _btnLabelReset->setDisabled(false);
            _btnLabelCustom->setDisabled(false);
            viewtext->setTopRightTextVisual(true);
        }
        else
        {
            _btnLabelHide->setText("显示");
            _btnLabelReset->setDisabled(true);
            _btnLabelCustom->setDisabled(true);
            viewtext->setTopRightTextVisual(false);
        }
        postRend->updatePaint();
    }

    void mPost3DResultPanel::slot_labelReset()
    {
        //信息标签-复位：恢复默认显示状态（可见+默认字体15px/黑色），与图例复位按钮同口径
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;
        auto postRender = postRend->getPostRender();
        if (postRender == nullptr) return;
        mxr::mPostFrameText* viewtext = postRender->getPostFrameText();
        if (viewtext == nullptr) return;
        if (mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend))
            guidata->_cloudInfoLabelVisible = true;
        viewtext->setTopRightTextSize(15.0f);
        viewtext->setTopRightTextColor(QVector3D(0, 0, 0));
        viewtext->setTopRightTextVisual(true);
        //按钮态恢复可见分支（复位仅在可见态可点，此处为防御性归位）
        _btnLabelHide->setText("隐藏");
        _btnLabelReset->setDisabled(false);
        _btnLabelCustom->setDisabled(false);
        postRend->updatePaint();
    }

    void mPost3DResultPanel::slot_labelCustom()
    {
        //自定义=信息标签配置弹窗（共享注释面板顶层窗口化，Info dock 不跳转；
        //clickCreateNoteSig 因此无发射方转入休眠，同 clickPostNoteSig）
        mPostInfoHub::getInstance()->openNotesAsDialog(_caseId);
    }

    //R2 Q-LIFE-1 审计修复：跨视口浮层守卫公共助手——_curViewName 全部异名写点统一调用
    //（setCurViewName/reloadCloudFromGUIData/update3DResultPanel/slot_create3DResultViewport；
    //filterFiles 尾 :3489 为同视口改名接管，写前后解析同一渲染器，不在守卫面）。
    //v1.4 语义=异名且动画控件条存活→停播放+关设置弹窗（Q-FIX-1 停止点补发语义经
    //pausePlayback 链保留；工具栏常显不隐藏，D-08）。
    //同名调用（面板刷新/导入同视口级联）零动作；新视口禁用域刷新由后续
    //updateResultInfoGUI→updateRealtimeAnimEnabled 接续完成（04 J-11）
    void mPost3DResultPanel::switchViewGuard(const QString& newViewName)
    {
        if (newViewName == _curViewName)
            return;
        //v1.4 常显口径（原 hideRealtimeAnimDock 退役）：异名切视口=停播放（Q-FIX-1
        //停止点补刷经 pausePlayback→slot_realtimePlayToggled !playing 分支照常走）
        //+关设置弹窗（退出瞬时态，§9 契约）。禁用域刷新交由既有收口链
        //updateResultInfoGUI→updateRealtimeAnimEnabled 接续完成（04 J-11：此处取渲染
        //会话按旧 _curViewName 求值会过期，不在此刷新）；工具栏常显不隐藏
        if (_realtimeAnimWidget != nullptr)
        {
            _realtimeAnimWidget->pausePlayback();
            _realtimeAnimWidget->closeSettingsPopup();
        }
        //【审计 B-02】镜像三通道重绑到新视口门面（newViewName 直传——本守卫调用时点
        //四写点尚未更新 _curViewName；新视口门面未就绪=保持断开，挂载出口重入补接）
        rebindRealtimeEngineMirrorConns(newViewName);
    }

    void mPost3DResultPanel::setCurViewName(const QString& viewName)
    {
        //重绑同一视口=仅面板切换（如自等值面/切面图面板点"云图"按钮切回，视口与
        //数据均未变）：跳过末尾整幅云图重绘。slot_showCloud→setRendCurrentFrameData
        //会整体重建单帧渲染器，等值面（contour 渲染器挂在单帧渲染器上）随之丢失
        //（2026-11-05用户定案：仅切面板保持等值面，清除唯一入口是"清除等值面"按钮）
        const bool sameViewport = (viewName == _curViewName);
        //实时动画 v1（假设 7）：视口切换时旧视口控件条停播+关弹窗——R2 Q-LIFE-1/Q-FIX-3
        //守卫迁入 switchViewGuard 公共助手（四写点同款）。v1.4 常显：新视口挂载/禁用域
        //刷新由下方 updateResultInfoGUI→updateRealtimeAnimEnabled 接续完成
        switchViewGuard(viewName);
        _curViewName = viewName;

        //云图面板重新编辑时确保共享折叠组已归还（等值面面板 hideEvent 兜底之外的主动回收）
        reattachSharedSections();

        // 切回云图视图时，清理该视口渲染器上可能残留的切面裁剪状态，
        // 避免从切面图切换回来后模型仍被裁剪。
        // 仅在数据已就绪时执行，防止导入/初始化阶段触发空数据绘制导致崩溃。
        REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderByViewName(_curViewName);
        if (rebuildPostRend == nullptr)
            return;

        QString postName = rebuildPostRend->getPostDataName();
        if (postName.isEmpty())
            return;


        // 获取GUI数据，确认云图已经初始化过
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(rebuildPostRend);
        if (guidata == nullptr)
            return;

        // 清除渲染按钮状态随目标视口的已应用状态同步，避免残留上一视口的可用态
        _btnClearRendering->setEnabled(guidata->_cloudRenderApplied);

        // 只有已有有效帧数据时才清理切面并重绘云图
        if (!q3FrameModelReady(postName, guidata->_cloudFrame))
            return;

        auto postRender = rebuildPostRend->getPostRender();
        if (postRender != nullptr)
        {
            // 循环删除所有现有切面，直到没有可删除的为止
            for (int i = 0; i < 8; ++i)
            {
                // S5 G5：切面族迁台账（旧 deleteCuttingPlane(0)→removeObject 寻型 id）
                PostCommon::removeAllSceneObjects(postRender.get(), mxr::SceneObjectType::CuttingPlane);
            }
        }

        // 切换视口时先同步面板数据，防止 _comboCase/_comboFrame 仍是旧模型值
        // 导致 slot_showCloud 中计算 frame = -1，进而构造 FrameDataProxy 时空指针崩溃。
        updateResultInfoGUI();

        if (!sameViewport)
        {
            // 触发云图重绘，恢复云图显示（未应用=保持模型颜色显示，不冒云图）
            drawCloudMapIfApplied();
        }
        else
        {
            //同视口仅刷一帧：上方切面删除等 actor 增删需要一次重绘生效，
            //但不能走整幅重绘（会重建单帧渲染器丢等值面）
            //截面剖切对象同被上方家族清理删除，同视口分支在此按 guidata 记录重建
            refreshSectionCutIfActive(rebuildPostRend, guidata);
            rebuildPostRend->updatePaint();
        }
    }

    void mPost3DResultPanel::reloadCloudFromGUIData(const QString& viewName)
    {
        //防护同 setCurViewName：视口/数据库/guidata 就绪且帧数据有效才重绘
        //P3-1 审计修复（R1）：跨视口驱动守卫与 setCurViewName 同款——外部面板（如
        //变形面板）以其它视口名驱动本函数时关闭浮层，防 tick 按新 _curViewName 取
        //渲染器跨视口误驱、旧视口画面冻结。R2 Q-LIFE-1：守卫迁入 switchViewGuard
        //公共助手；v1.2 起新视口浮出/收起由下方 updateResultInfoGUI 接续
        switchViewGuard(viewName);
        _curViewName = viewName;

        REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderByViewName(_curViewName);
        if (rebuildPostRend == nullptr)
            return;

        QString postName = rebuildPostRend->getPostDataName();
        if (postName.isEmpty())
            return;


        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(rebuildPostRend);
        if (guidata == nullptr)
            return;

        if (!q3FrameModelReady(postName, guidata->_cloudFrame))
            return;

        updateResultInfoGUI();
        //同 slot_chooseVariable 重绘前置位：drawCloudMap 仅在 _isDrawCloudMap 时落 slot_showCloud
        _isDrawCloudMap = true;
        drawCloudMapIfApplied();   //云图未应用时保持模型颜色显示（不冒云图）
    }

    void mPost3DResultPanel::discardPendingCloudSelection()
    {
        //仅清"待生效"记账（无按钮视觉联动）：下拉现状不动，由随后的
        //reloadCloudFromGUIData 整体按 guidata 回填（见头文件说明）
        setCloudDirty(false);
    }

    QList<FoldSection*> mPost3DResultPanel::sharedSections() const
    {
        return { _changeFold, _objectFold, _planishFold };
    }

    void mPost3DResultPanel::detachSharedSections()
    {
        if (_changeFold) _mainLayout->removeWidget(_changeFold);
        if (_objectFold) _mainLayout->removeWidget(_objectFold);
        if (_planishFold) _mainLayout->removeWidget(_planishFold);
    }

    void mPost3DResultPanel::reattachSharedSections()
    {
        if (_changeFold == nullptr || _objectFold == nullptr || _planishFold == nullptr)
            return;

        //已在位（未被接管）则跳过
        if (_changeFold->parentWidget() == this && _changeFold->isVisibleTo(this))
            return;

        //插回操作条之后原位（0=操作条，1/2/3=三个共享折叠组，其后为图例和标签/光源）
        _mainLayout->insertWidget(1, _changeFold);
        _mainLayout->insertWidget(2, _objectFold);
        _mainLayout->insertWidget(3, _planishFold);
        _changeFold->refreshLayout();
        _objectFold->refreshLayout();
        _planishFold->refreshLayout();
    }

    void mPost3DResultPanel::syncEditContextToView(const QString& viewName)
    {
        //接管期间的面板外上下文同步（调用方：等值面面板 setCurViewName 接管共享组前）：
        //见头文件注释。无 guidata 的视口（无云图数据的派生视口）仍切换上下文——后续
        //共享组写入会因 guidata 判空自然失效，好过静默改写上一个编辑视口的设置
        if (viewName.isEmpty() || viewName == _curViewName)
            return;

        //跨视口浮层销毁语义与 setCurViewName 一致（异名切上下文先收旧视口浮层）
        switchViewGuard(viewName);
        _curViewName = viewName;

        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        mPostGUIData* guidata = (postRend != nullptr) ? getCVM->getGUIDataByPostRender(postRend) : nullptr;
        //清除渲染按钮态随目标视口已应用状态同步（同 setCurViewName 口径）
        if (guidata != nullptr)
            _btnClearRendering->setEnabled(guidata->_cloudRenderApplied);

        //纯回填：共享折叠组连同本面板其余控件按目标视口 guidata 重建显示态，
        //不触发绘制链（切面保留/渲染器不动，等值面不受影响）
        updateResultInfoGUI();
    }

    void mPost3DResultPanel::startFilter(QString min, QString max, QString type)
    {
        REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderWidget();
        if (rebuildPostRend == nullptr) return;

        if (rebuildPostRend->getViewportName() != _curViewName)
            return;

        auto  postRender = rebuildPostRend->getPostRender();
        if (postRender == nullptr) return;
        QString postName = rebuildPostRend->getPostDataName();

        //获取GUI数据
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(rebuildPostRend);
        if (guidata == nullptr) return;
        guidata->_filterOpen = true;
        guidata->_filterRule = type;


        // S5 GUI 迁移（引擎缺通道移交项，编译强制）：getOneFrameRender 下钻通道随门面
        // 直接替换消亡，REBUILD_PostModelRender 实例级过滤等值渲染（createSingle/
        // DoubleContour）暂无 G 通道等价物——视觉挂起待渲染批次补通道后恢复（v12
        // V-4 下钻盘点遗留；05 实施记录“新发现调用点”章登记）。数据侧过滤类型经
        // frameProxy 查询代理保留（重开过滤时即时生效）

        mxr::IPostModelRenderDataProxy* model_proxy = dynamic_cast<mxr::IPostModelRenderDataProxy*>(postRender->frameProxy(postRender->currentFrame())->getModelRenderDataProxy());

        // 查询查询数据代理
        mxr::IPostRendQueryDataProxy* query_proxy1 = dynamic_cast<mxr::IPostRendQueryDataProxy*>(postRender->frameProxy(postRender->currentFrame())->getRendQueryDataProxy());

        //htx 添加补丁，解决-云图中过滤-修改参数有可能会导致崩溃的问题 后续可以删除
        if (min.toFloat() == 0)
        {
            min = "0.0000000001";
        }

        float curVal;
        if (type == "之间")
        {
            float vMin = min.toFloat();
            float vMax = max.toFloat();
            query_proxy1->setFilterType(mxr::FilterType::BETWEEN);
            // S5 移交项（引擎缺通道）：modelRender->createDoubleContour(vMin, vMax);  // 门面无实例级过滤等值通道，待渲染批次恢复
            guidata->_filterMin = min.toDouble();
            guidata->_filterMax = max.toDouble();

        }
        else if (type == "大于")
        {
            curVal = min.toFloat();
            query_proxy1->setFilterType(mxr::FilterType::ABOVE);
            // S5 移交项（引擎缺通道）：modelRender->createSingleContour(curVal);  // 门面无实例级过滤等值通道，待渲染批次恢复
            guidata->_filterMin = min.toDouble();
            guidata->_filterMax = max.toDouble();
        }
        else if (type == "小于")
        {
            curVal = max.toFloat();
            query_proxy1->setFilterType(mxr::FilterType::BELOW);
            // S5 移交项（引擎缺通道）：modelRender->createSingleContour(curVal);  // 门面无实例级过滤等值通道，待渲染批次恢复
            guidata->_filterMin = min.toDouble();
            guidata->_filterMax = max.toDouble();
        }
        else if (type == "等于")
        {
            curVal = min.toFloat();
            query_proxy1->setFilterType(mxr::FilterType::EQUAL);
            // S5 移交项（引擎缺通道）：modelRender->createSingleContour(curVal);  // 门面无实例级过滤等值通道，待渲染批次恢复
            guidata->_filterMin = min.toDouble();
            guidata->_filterMax = max.toDouble();
        }
        //qDebug() << "========================================"<<guidata->_filterMin << guidata->_filterMax;
        rebuildPostRend->updatePaint();
    }

    void mPost3DResultPanel::clearFilter()
    {
        REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderWidget();
        if (rebuildPostRend == nullptr) return;
        if (rebuildPostRend->getViewportName() != _curViewName)
            return;

        auto  postRender = rebuildPostRend->getPostRender();
        if (postRender == nullptr) return;

        //获取GUI数据
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(rebuildPostRend);
        if (guidata == nullptr) return;

        auto dataProxy = postRender->frameProxy(postRender->currentFrame());
        if (dataProxy == nullptr)
            return;

        QString postname = rebuildPostRend->getPostDataName();

        // 查询查询数据代理
        mxr::IPostRendQueryDataProxy* query_proxy1 = dynamic_cast<mxr::IPostRendQueryDataProxy*>(dataProxy->getRendQueryDataProxy());
        query_proxy1->setFilterType(mxr::FilterType::NONE);

        // S5 GUI 迁移（引擎缺通道移交项，编译强制）：getOneFrameRender 下钻通道随门面
        // 直接替换消亡——实例级过滤等值清理（deleteSingle/DoubleContour）暂无 G 通道
        // 等价物，视觉挂起待渲染批次补通道后恢复；数据侧过滤类型复位保留

        rebuildPostRend->updatePaint();
        guidata->_filterOpen = false;
    }

    void mPost3DResultPanel::exportFilterSTL(const QString& fileName)
    {
        const int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;

        //防重入：上一次导出还在进行
        if (_stlExportThread != nullptr)
        {
            mGlobalSignals::getInstance()->outputMessageSig(1, lang == 0
                ? QString("STL文件正在导出中，请稍候...")
                : QString("STL export is in progress, please wait..."), true);
            return;
        }

        //上下文校验（同 startFilter）
        REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderWidget();
        if (rebuildPostRend == nullptr) return;
        if (rebuildPostRend->getViewportName() != _curViewName) return;

        auto postRender = rebuildPostRend->getPostRender();
        if (postRender == nullptr) return;

        QString postName = rebuildPostRend->getPostDataName();
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(rebuildPostRend);
        if (guidata == nullptr) return;

        //过滤必须已开启，且云图已绘制
        if (!guidata->_filterOpen)
        {
            mGlobalSignals::getInstance()->outputMessageSig(1, lang == 0
                ? QString("请先开启过滤，再导出STL！")
                : QString("Please enable the filter before exporting STL!"), true);
            return;
        }
        if (guidata->_cloudVarName.isEmpty())
        {
            mGlobalSignals::getInstance()->outputMessageSig(1, lang == 0
                ? QString("请先绘制云图，再导出STL！")
                : QString("Please draw the contour before exporting STL!"), true);
            return;
        }


        //标量场源（P4-b 收口批 G1 换源）：q 就绪时改读登记值面行表——登记值
        //选择由 readCloudData 显示链写入（导出前置门"云图已绘制"保证了登记
        //在），读到的就是云图当前显示的同一份数据，"与显示一致"不再依赖强制
        //重读动作（值装载惰性、随 setResultVariable 失效）。键域口径与旧链
        //对齐：节点域=连续节点 id（旧链 8 参重读后 value1 键同域）、单元域=
        //真实单元号（旧链 flag==1 的容器键同域）。q 生效时跳过下面的 mxdb
        // 重读（不再发布 db Compones，导出链不搅动 db 值面）。
        // q 无对等形态回落 db 容器族（known-gap，不静默改导出内容）：
        // ①登记域为单元节点应力（varType==2 等——值装载面无"单元→节点"
        //   双层容器）；②节点域 rows 空（电机"按部件输出"语料，q 无 partNode
        //   形态）。回落=下方缓存兜底路径（显示链刚读过同变量，db 缓存即
        //   显示值；native/vtk 语料 q 恒空，天然走旧链）。
        const auto qStl = MIOFile::findPostCorpusQuery(postName);
        const bool qStlOk = qStl && qStl->valid();
        QHash<int, double> qEntityVals;
        int qVarType = -1;
        bool fieldReady = false;
        if (qStlOk)
        {
            const auto view = qStl->value(guidata->_cloudFrame);
            qVarType = view.varType();
            for (const auto& row : view.rows())
                qEntityVals.insert(row.first, double(row.second));
            fieldReady = (qVarType == 0 || qVarType == 1) && !qEntityVals.isEmpty();
        }
        else
        {
        //标量场（旧链）：按界面当前 变量/分量/层/复数/帧 强制重读一次，保证与云图显示一致。
        //注意 mIMxdbFile1 的两个 readCloudData 重载各有一个坑：
        //  1) 8参重载（带坐标系参数）：循环正确（按 _varCount/shape），但节点变量的
        //     value1 以“连续节点id”为 key（:1570）——下方映射时需换算回真实id；
        //  2) 7参重载：value1 以“真实节点id”为 key，但循环上限误用 _nCompo（:1035），
        //     多分量变量（如 Displacement）直接越界崩溃，不可调用。
        // 因此这里固定调用 8 参重载，并在场映射处做 连续id→真实id 换算。
        {
            QApplication::setOverrideCursor(Qt::WaitCursor);
            mIMxdbFile1* mxdbReader = new mIMxdbFile1;
            mxdbReader->setInitFileName(_postInitFiles.value(postName));
            const bool readOk = mxdbReader->readCloudData(postName, guidata->_cloudFrame,
                guidata->_cloudVarName, guidata->_cloudCompo, guidata->_cloudLayerName,
                guidata->_cloudComplex, QString("Global"), QVector<double>{}, true);
            delete mxdbReader;
            QApplication::restoreOverrideCursor();
            // X1 件2：readCloudData 已收缩登记-only（无 db Compones 可验），
            // 读数成功（帧表验在场+登记）即视为场就绪。
            fieldReady = readOk;
        }
        }
        // 键域判定：q 主路节点域恒连续号；旧链强制重读成功 ⇒ value1 的 key 是
        // 连续节点id；重读失败退回缓存、以及 q 无对等形态回落（fieldReady 同为
        // false）时按真实id理解
        const bool fieldKeyIsCid = (qStlOk && fieldReady) ? (qVarType == 0) : fieldReady;
        if (!fieldReady)
        {
            // X1 件2：db 缓存兜底（单元节点应力/电机 partNode 形态）随库族退役断供，
            // known-diff 登记（G1 known-gap 两形态断供深化）；q 主路不受影响。
            mGlobalSignals::getInstance()->outputMessageSig(1, lang == 0
                ? QString("云图数据读取失败，无法导出STL！")
                : QString("Failed to read contour data, cannot export STL!"), true);
            return;
        }
        // 场格式判定（0 节点/1 单元/2 单元节点）：q 主路=登记域；旧链（含
        // 重读成功）与 q 无对等形态回落=Compones.flag。comp 引用零成本常在
        //（q 主路不读它，回落/旧链段用）
        const int fieldFormat = (qStlOk && fieldReady) ? qVarType : 0;

        //规则与范围映射：之间→区间；大于/小于→单值保侧；等于→窄容差区间
        STLFilterRule rule = STLFilterRule::Between;
        double vmin = guidata->_filterMin;
        double vmax = guidata->_filterMax;
        if (guidata->_filterRule == QString("大于"))
        {
            rule = STLFilterRule::Above;
        }
        else if (guidata->_filterRule == QString("小于"))
        {
            rule = STLFilterRule::Below;
        }
        else if (guidata->_filterRule == QString("等于"))
        {
            rule = STLFilterRule::Equal;
            const double delta = std::max(std::abs(vmin), 1.0) * 1e-6;
            vmin = vmin - delta;
            vmax = vmin + 2 * delta; // 展开为 [v-δ, v+δ]
        }
        else
        {
            if (vmin > vmax)
            {
                mGlobalSignals::getInstance()->outputMessageSig(1, lang == 0
                    ? QString("过滤范围无效：最小值大于最大值！")
                    : QString("Invalid filter range: min is greater than max!"), true);
                return;
            }
        }

        //--------- GUI 线程上完成纯数据快照，后台线程只读 ---------
        PostSTLExportInput input;
        input.rule = rule;
        input.vmin = vmin;
        input.vmax = vmax;
        input.outputPath = fileName;

        //节点表：真实节点id -> 连续下标 + 坐标
        QHash<int, quint32> nodeIndex;
        const int cloudFrame = guidata->_cloudFrame;
        const QVector<int> partIds = q3AllPartsIds(postName, cloudFrame);
        quint32 nodeCount = 0;
        for (int partId : partIds)
        {
            const QList<int> realIds = q3NodeRealIdsOfPart(postName, cloudFrame, partId);
            for (int rId : realIds)
            {
                if (!nodeIndex.contains(rId))
                    nodeIndex.insert(rId, nodeCount++);
            }
        }
        input.x.resize(nodeCount);
        input.y.resize(nodeCount);
        input.z.resize(nodeCount);

        //坐标与界面显示构型保持一致：显示变形时叠加 变形系数×当前帧位移
        //（DisplacementValuesR 以连续节点id为key，与渲染侧同一个数据源）
        //注意：渲染侧变形系数默认(1,1,1)（默认显示当前构型），guidata 未交互过时为空，
        //此时按渲染默认系数处理；"仅显示初始构型"时渲染系数被置零，导出不叠加变形。
        QVector3D deformFactor(0, 0, 0);
        if (guidata->_shapeType != QString("仅显示初始构型"))
        {
            deformFactor = guidata->_shapeType.isEmpty() ? QVector3D(1, 1, 1)
                : guidata->_deformFactor;
        }
        const bool applyDeform = (deformFactor != QVector3D(0, 0, 0));
        QHash<int, QVector3D> displacementMap;
        if (applyDeform)
        {
            displacementMap = q3AllDisplacementDataR(postName, cloudFrame);
        }
        for (auto it = nodeIndex.constBegin(); it != nodeIndex.constEnd(); ++it)
        {
            const QVector3D base = q3VectorById(postName, cloudFrame, it.key());
            QVector3D pos = base;
            if (applyDeform)
            {
                const int cId = q3ContinuousId(postName, it.key());
                const QVector3D disp = cId >= 0 ? displacementMap.value(cId) : QVector3D();
                pos = base + QVector3D(deformFactor.x() * disp.x(), deformFactor.y() * disp.y(), deformFactor.z() * disp.z());
            }
            const quint32 idx = it.value();
            input.x[idx] = pos.x();
            input.y[idx] = pos.y();
            input.z[idx] = pos.z();
        }

        //标量场源装配（G1 换源）：q 主路=登记值面行表（面板局部缓存 qEntityVals，
        // 就绪判定与场映射两段共用一份）；旧链/回落=合并实体/壳与单/双精度容器
        // X1 件2：旧链 Compones 容器合并（value1~4）随 db 库族退役删；q 主路
        // 登记值面行表为唯一场源（fieldReady 门保证非空）。
        QHash<int, double> entityVals;
        if (qStlOk && fieldReady)
        {
            entityVals = qEntityVals;
        }

        input.field.assign(nodeCount, 0.0);
        std::vector<double> nodeSum;
        std::vector<std::size_t> nodeCnt;

        // X1 件2：单元节点格式（fieldFormat==2，唯一来源 comp.flag）随 db 库族
        // 退役不可达，整块删；q 主路域型=节点(0)/单元(1)。
        if (fieldFormat == 1)
        {
            //单元格式：单元值平均到节点（与参考实现一致，随单元遍历累计）
            nodeSum.assign(nodeCount, 0.0);
            nodeCnt.assign(nodeCount, 0);
        }
        else
        {
            //节点格式：直接映射；按部件输出的节点值(电机)作为兜底。
            //q 主路键=连续节点id（fieldKeyIsCid）；旧链 8 参 readCloudData 的
            //value1 同为连续id、缓存兜底为真实id——统一经 realIdOfKey 换算
            auto realIdOfKey = [&](int key) -> int
                {
                    if (fieldKeyIsCid)
                        return q3RealIdOf(postName, key);
                    return key;
                };
            for (auto it = entityVals.constBegin(); it != entityVals.constEnd(); ++it)
            {
                const auto idxIt = nodeIndex.constFind(realIdOfKey(it.key()));
                if (idxIt != nodeIndex.constEnd())
                    input.field[idxIt.value()] = it.value();
            }
        }

        //单元遍历：使用全量实体单元（不随界面显隐状态打洞），按 ucp 支持的
        //四种类型分块，其余类型跳过并计数
        std::array<PostSTLCellBlock, 4> blocks;
        blocks[PostSTLCellBlock::Tetra].kind = PostSTLCellBlock::Tetra;
        blocks[PostSTLCellBlock::Hexa].kind = PostSTLCellBlock::Hexa;
        blocks[PostSTLCellBlock::Wedge].kind = PostSTLCellBlock::Wedge;
        blocks[PostSTLCellBlock::Pyramid].kind = PostSTLCellBlock::Pyramid;
        std::size_t skippedCount = 0;

        // 单元入块公共体（节点数校验、连接关系写入、单元值累计）：q/旧链两分支
        // 共用，入参齐备后行为与原内联代码逐位一致
        auto accumulateCell = [&](int eleRid, PostSTLCellBlock::Kind kind,
            const std::vector<int>& eleNodeRealIds) -> void
        {
            if (eleNodeRealIds.size() != static_cast<int>(PostSTLCellBlock::nodeCountOf(kind)))
            {
                ++skippedCount;
                return;
            }

            PostSTLCellBlock& block = blocks[kind];
            const std::size_t connSizeBefore = block.connectivity.size();
            bool valid = true;
            for (int rId : eleNodeRealIds)
            {
                const auto idxIt = nodeIndex.constFind(rId);
                if (idxIt == nodeIndex.constEnd())
                {
                    valid = false;
                    break;
                }
                block.connectivity.push_back(idxIt.value());
            }
            if (!valid)
            {
                //回滚本单元已写入的连接关系
                block.connectivity.resize(connSizeBefore);
                ++skippedCount;
                return;
            }

            //单元变量：把单元值累计到该单元各节点（G1：格式判定换 fieldFormat，
            // q 主路登记域与旧链 comp.flag 同值）
            if (fieldFormat == 1)
            {
                const auto valIt = entityVals.constFind(eleRid);
                if (valIt != entityVals.constEnd())
                {
                    const double ev = valIt.value();
                    for (int rId : eleNodeRealIds)
                    {
                        const quint32 idx = nodeIndex.value(rId);
                        nodeSum[idx] += ev;
                        ++nodeCnt[idx];
                    }
                }
            }
        };

        // P4-b 活跃组 T2b 换源：单元行表改吃 q.part().elements()（行 rid=真实
        // 单元号、type 桥类型枚举、nodes 连续号经 realIdOf 换真实号）；q 空
        //（native/vtk 语料）回落旧链 partData 直访（ped 别名行，O4 台账移交本批）
        //（G1 起 qStl 句柄在标量场段前领取一次，此处直接复用不再重领）
        if (qStlOk)
        {
            for (int partId : partIds)
            {
                const auto rows = qStl->part(cloudFrame, partId).elements();
                for (const auto& row : rows)
                {
                    const int eleRid = row.rid;
                    if (q3V2CellDim(row.type) != 3)
                    {
                        ++skippedCount;
                        continue;
                    }

                    PostSTLCellBlock::Kind kind;
                    switch (row.type)
                    {
                    case postbridge::V2CellType::Tetra: kind = PostSTLCellBlock::Tetra; break;
                    case postbridge::V2CellType::Hexahedron: kind = PostSTLCellBlock::Hexa; break;
                    case postbridge::V2CellType::Wedge: kind = PostSTLCellBlock::Wedge; break;
                    case postbridge::V2CellType::Pyramid: kind = PostSTLCellBlock::Pyramid; break;
                    default:
                        ++skippedCount;
                        continue;
                    }
                    std::vector<int> eleNodeRealIds;
                    eleNodeRealIds.reserve(row.nodes.size());
                    for (int cId : row.nodes)
                    {
                        const int rid = qStl->realIdOf(cId);
                        if (rid >= 0)
                            eleNodeRealIds.push_back(rid);
                    }
                    accumulateCell(eleRid, kind, eleNodeRealIds);
                }
            }
        }

        if (fieldFormat == 1)
        {
            for (quint32 i = 0; i < nodeCount; ++i)
            {
                if (nodeCnt[i] > 0)
                    input.field[i] = nodeSum[i] / nodeCnt[i];
            }
        }

        bool hasSolid = false;
        for (const auto& block : blocks)
        {
            if (block.cellCount() > 0)
            {
                hasSolid = true;
                break;
            }
        }
        if (!hasSolid)
        {
            mGlobalSignals::getInstance()->outputMessageSig(1, lang == 0
                ? QString("当前模型没有可导出的三维实体单元（壳/杆/梁单元暂不支持STL导出）！")
                : QString("No solid cells available for STL export (shell/beam cells are not supported yet)!"), true);
            return;
        }
        for (const auto& block : blocks)
        {
            if (block.cellCount() > 0)
                input.blocks.push_back(block);
        }
        if (skippedCount > 0)
        {
            mGlobalSignals::getInstance()->outputMessageSig(1, lang == 0
                ? QString("已跳过 %1 个不支持的单元（仅支持四面体/六面体/楔形体/金字塔）").arg(skippedCount)
                : QString("Skipped %1 unsupported cells (only tetra/hexa/wedge/pyramid are supported)").arg(skippedCount), true);
        }

        //--------- 启动后台线程计算 + 写盘 ---------
        _stlExportThread = new mPostSTLExportThread(std::move(input));
        connect(_stlExportThread, &mPostSTLExportThread::finished, this, [this, fileName, lang]()
            {
                if (_stlExportThread == nullptr)
                    return;
                const PostSTLExportResult res = _stlExportThread->result();
                mPostSTLExportThread* thread = _stlExportThread;
                _stlExportThread = nullptr;
                thread->disconnect();
                thread->deleteLater();

                mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(false);

                if (res.ok)
                {
                    const QString droppedNote = res.droppedTriangleCount > 0
                        ? (lang == 0
                            ? QString("，已剔除内部悬空面片 %1 个").arg((qulonglong)res.droppedTriangleCount)
                            : QString(", dropped %1 interior dangling facets").arg((qulonglong)res.droppedTriangleCount))
                        : QString();
                    mGlobalSignals::getInstance()->outputMessageSig(0, lang == 0
                        ? QString("文件 %1 导出成功！（点数 %2，三角形数 %3%4）").arg(fileName).arg((qulonglong)res.pointCount).arg((qulonglong)res.triangleCount).arg(droppedNote)
                        : QString("File %1 exported successfully! (points: %2, triangles: %3%4)").arg(fileName).arg((qulonglong)res.pointCount).arg((qulonglong)res.triangleCount).arg(droppedNote), true);
                }
                else if (res.errorDetail == QString("no triangles generated"))
                {
                    mGlobalSignals::getInstance()->outputMessageSig(1, lang == 0
                        ? QString("过滤范围内未生成任何面片，请检查过滤范围！")
                        : QString("No facets generated within the filter range. Please check the filter values!"), true);
                }
                else if (res.errorDetail == QString("failed to write stl file"))
                {
                    mGlobalSignals::getInstance()->outputMessageSig(1, lang == 0
                        ? QString("STL文件写入失败：%1").arg(fileName)
                        : QString("Failed to write STL file: %1").arg(fileName), true);
                }
                else
                {
                    mGlobalSignals::getInstance()->outputMessageSig(1, lang == 0
                        ? QString("STL导出失败：%1").arg(res.errorDetail)
                        : QString("STL export failed: %1").arg(res.errorDetail), true);
                }
            });

        mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(true);
        mGlobalSignals::getInstance()->outputMessageSig(0, lang == 0
            ? QString("正在导出STL文件...（节点 %1，四面体 %2，六面体 %3，楔形体 %4，金字塔 %5，已跳过 %6 个单元%7）")
            .arg((qulonglong)nodeCount)
            .arg((qulonglong)blocks[PostSTLCellBlock::Tetra].cellCount())
            .arg((qulonglong)blocks[PostSTLCellBlock::Hexa].cellCount())
            .arg((qulonglong)blocks[PostSTLCellBlock::Wedge].cellCount())
            .arg((qulonglong)blocks[PostSTLCellBlock::Pyramid].cellCount())
            .arg((qulonglong)skippedCount)
            .arg(applyDeform ? QString("，含变形") : QString())
            : QString("Exporting STL file... (nodes: %1, tetra: %2, hexa: %3, wedge: %4, pyramid: %5, skipped cells: %6%7)")
            .arg((qulonglong)nodeCount)
            .arg((qulonglong)blocks[PostSTLCellBlock::Tetra].cellCount())
            .arg((qulonglong)blocks[PostSTLCellBlock::Hexa].cellCount())
            .arg((qulonglong)blocks[PostSTLCellBlock::Wedge].cellCount())
            .arg((qulonglong)blocks[PostSTLCellBlock::Pyramid].cellCount())
            .arg((qulonglong)skippedCount)
            .arg(applyDeform ? QString(", with deformation") : QString()), true);
        _stlExportThread->start();
    }


    void mPost3DResultPanel::showValue()
    {
        //获取拾取模式
        int num = 0;
        PickDataType pickDataType = getCVM->getPostPickDataType(num);
        if (pickDataType != PickDataType::Node && pickDataType != PickDataType::Element)
        {
            return;
        }

        REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
        if (postRend == nullptr) return;

        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        //获取GUI数据
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        //获取后处理数据
        QString postname = postRend->getPostDataName();

        // P4-b 活跃组 T2b 换源：值表/域类型改吃 q（登记值面）；单元节点值表
        //（eleNodeVals）G2 批换源 q v1.6 角点双层口（q3EleNodeResultDataByFrameID
        //→MIOFile::qEleNodeResultDataByFrameID，q 空态回落 db）；位移哈希留
        // db——变形变量场（applyDeformVariableField）会在显示期覆写 db 哈希，
        // q 的位移缓存不承载该覆盖，换源会改变形变量模式下的取值行为（渲染侧
        // 覆盖口缺口同记 g1 报告 NEEDS_CONTEXT 段）
        int flag = 0;
        QHash<int, double> values = q3ResultDataByFrameID(postname, guidata->_cloudFrame, flag);
        QHash<int, QHash<int, double>> eleNodeVals = q3EleNodeResultDataByFrameID(postname, guidata->_cloudFrame);
        QVector3D deformationScale = postRender->frameProxy(postRender->currentFrame())->getRendQueryDataProxy()->getDeformationScale();
        // X1 件2：位移哈希换 q 位移缓存（q3AllDisplacementDataR）；变形变量覆盖场
        // 在 V2 态本就不可见（G1 裁定①），拾取位移值不承载覆盖与显示口径一致。
        const QHash<int, QVector3D> dis = q3AllDisplacementDataR(postname, guidata->_cloudFrame);
        QVector<QPair<QVector3D, QString>> pos_txt;
        QVector<QVector3D> pos;

        mxr::IPostRendQueryDataProxy* query_proxy1 = dynamic_cast<mxr::IPostRendQueryDataProxy*>(postRender->frameProxy(postRender->currentFrame())->getRendQueryDataProxy());
        if (query_proxy1 == nullptr)
            return;
        mxr::PostNodeOrElement nodeOrElement = query_proxy1->getNodeOrElement();

        std::vector<MeshSelectInfoData> res;
        if (nodeOrElement == mxr::PostNodeOrElement::PostNode)
        {
            if (pickDataType == PickDataType::Element)
            {
                mGlobalSignals::getInstance()->outputMessageSig("当前变量为节点变量，请拾取节点查看值！");
                return;
            }
            res = getCVM->getPostRenderWidget()->getSelectionContainer()->getMeshSelectData()->getSelectDataByType(SelectionInfoType::MeshNode);
            if (res.size() == 0) return;

            for (auto r : res)
            {
                _ids.insert(r.data_id.element_id);
            }

            for (auto iter = _ids.begin(); iter != _ids.end(); ++iter)
            {
                int cId = q3ContinuousId(postname, *iter);
                double value = values.value(cId);
                QVector3D vertex = q3Coordinates(postname, guidata->_cloudFrame, cId) + deformationScale * dis.value(cId);
                QString stringValue = QString("%1").arg(value);
                pos_txt.push_back({ {vertex.x(), vertex.y(), vertex.z()}, stringValue });
            }
        }
        else if (nodeOrElement == mxr::PostNodeOrElement::PostElement)
        {
            if (pickDataType == PickDataType::Node)
            {
                mGlobalSignals::getInstance()->outputMessageSig("当前变量为单元变量，请拾取单元查看值！");
                return;
            }
            res = getCVM->getPostRenderWidget()->getSelectionContainer()->getMeshSelectData()->getSelectDataByType(SelectionInfoType::MeshElement);
            if (res.size() == 0) return;

            for (auto r : res)
            {
                _ids.insert(r.data_id.element_id);
            }

            for (auto iter = _ids.begin(); iter != _ids.end(); ++iter)
            {
                int element = *iter;
                int partid = q3PartIdByEleId(postname, guidata->_cloudFrame, element);
                QList<int> nodeid = q3ElementNodeIds(postname, guidata->_cloudFrame, partid, element);

                QVector3D vertex = { 0.0, 0.0, 0.0 };
                for (int id : nodeid)
                {
                    vertex += q3Coordinates(postname, guidata->_cloudFrame, id) + deformationScale * dis.value(id);
                }
                vertex = vertex / double(nodeid.size());

                float value = values.value(element);
                QString stringValue = QString("%1").arg(value);
                pos_txt.push_back({ {vertex.x(), vertex.y(), vertex.z()}, stringValue });
            }
        }
        else if (nodeOrElement == mxr::PostNodeOrElement::PostElementNode)
        {
            res = getCVM->getPostRenderWidget()->getSelectionContainer()->getMeshSelectData()->getSelectDataByType(SelectionInfoType::MeshElement);
            if (res.size() == 0) return;

            for (auto r : res)
            {
                _ids.insert(r.data_id.element_id);
            }

            for (auto iter = _ids.begin(); iter != _ids.end(); ++iter)
            {
                int element = *iter;
                int partid = q3PartIdByEleId(postname, guidata->_cloudFrame, element);
                QList<int> nodeid = q3ElementNodeIds(postname, guidata->_cloudFrame, partid, element);

                QVector3D vertex = { 0.0, 0.0, 0.0 };
                for (int id : nodeid)
                {
                    vertex += q3Coordinates(postname, guidata->_cloudFrame, id) + deformationScale * dis.value(id);
                }
                vertex = vertex / double(nodeid.size());

                double sum = 0;
                QHash<int, double> nodeVals = eleNodeVals[element];
                for (int n = 0; n < nodeid.size(); ++n)
                {
                    sum += nodeVals[nodeid[n]];
                }
                double value = sum / nodeid.size();
                QString stringValue = QString("%1").arg(value);
                pos_txt.push_back({ {vertex.x(), vertex.y(), vertex.z()}, stringValue });
            }
        }

        QVector<QVector3D> pos1;
        QVector<QString> txt;
        for (auto pos_txt0 : pos_txt)
        {
            pos1.push_back(pos_txt0.first);
            txt.push_back(pos_txt0.second);
        }
        auto fontRender = postRend->getFontRender();
        if (fontRender != nullptr)
        {
            getCVM->getPostRenderWidget()->getFontRender()->appendCommonFont("postValue", pos1, txt);
        }

        getCVM->clearPick();
    }

    void mPost3DResultPanel::hideValue()
    {
        //获取拾取模式
        int num = 0;
        PickDataType pickDataType = getCVM->getPostPickDataType(num);
        if (pickDataType != PickDataType::Node && pickDataType != PickDataType::Element)
        {
            return;
        }

        REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
        if (postRend == nullptr) return;

        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        //获取GUI数据
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        //获取后处理数据
        QString postname = postRend->getPostDataName();

        // P4-b 活跃组 T2b 换源：同 showValue——值表/域类型改吃 q；单元节点值表
        // G2 批换源同款（q3EleNodeResultDataByFrameID）；位移哈希留 db（q 无
        // 双层口的历史缺口已由 v1.6 接管；变形变量覆盖场仍不承载，G1 裁定维持
        // 留守，NEEDS_CONTEXT 记录见 g1 报告）
        int flag = 0;
        QHash<int, double> values = q3ResultDataByFrameID(postname, guidata->_cloudFrame, flag);
        QHash<int, QHash<int, double>> eleNodeVals = q3EleNodeResultDataByFrameID(postname, guidata->_cloudFrame);
        QVector3D deformationScale = postRender->frameProxy(postRender->currentFrame())->getRendQueryDataProxy()->getDeformationScale();
        // X1 件2：位移哈希换 q 位移缓存（q3AllDisplacementDataR）；变形变量覆盖场
        // 在 V2 态本就不可见（G1 裁定①），拾取位移值不承载覆盖与显示口径一致。
        const QHash<int, QVector3D> dis = q3AllDisplacementDataR(postname, guidata->_cloudFrame);
        QVector<QPair<QVector3D, QString>> pos_txt;
        QVector<QVector3D> pos;

        mxr::IPostRendQueryDataProxy* query_proxy1 = dynamic_cast<mxr::IPostRendQueryDataProxy*>(postRender->frameProxy(postRender->currentFrame())->getRendQueryDataProxy());
        if (query_proxy1 == nullptr)
            return;
        mxr::PostNodeOrElement nodeOrElement = query_proxy1->getNodeOrElement();

        std::vector<MeshSelectInfoData> res;
        set<int> reduceIDs;
        if (nodeOrElement == mxr::PostNodeOrElement::PostNode)
        {
            res = getCVM->getPostRenderWidget()->getSelectionContainer()->getMeshSelectData()->getSelectDataByType(SelectionInfoType::MeshNode);
            if (res.size() == 0) return;

            for (auto r : res)
            {
                reduceIDs.insert(r.data_id.element_id);
            }
        }
        else
        {
            res = getCVM->getPostRenderWidget()->getSelectionContainer()->getMeshSelectData()->getSelectDataByType(SelectionInfoType::MeshElement);
            if (res.size() == 0) return;

            for (auto r : res)
            {
                reduceIDs.insert(r.data_id.element_id);
            }
        }

        for (int id : reduceIDs)
        {
            _ids.erase(id);
        }

        auto rend = postRend->getFontRender();
        if (rend == nullptr)
        {
            return;
        }
        rend->clearCommonFont();

        if (nodeOrElement == mxr::PostNodeOrElement::PostNode)
        {
            for (auto iter = _ids.begin(); iter != _ids.end(); ++iter)
            {
                for (auto iter = _ids.begin(); iter != _ids.end(); ++iter)
                {
                    int cId = q3ContinuousId(postname, *iter);
                    double value = values.value(cId);
                    QVector3D vertex = q3Coordinates(postname, guidata->_cloudFrame, cId) + deformationScale * dis.value(cId);
                    QString stringValue = QString("%1").arg(value);
                    pos_txt.push_back({ {vertex.x(), vertex.y(), vertex.z()}, stringValue });
                }
            }
        }
        else if (nodeOrElement == mxr::PostNodeOrElement::PostElement)
        {
            for (auto iter = _ids.begin(); iter != _ids.end(); ++iter)
            {
                int element = *iter;
                int partid = q3PartIdByEleId(postname, guidata->_cloudFrame, element);
                QList<int> nodeid = q3ElementNodeIds(postname, guidata->_cloudFrame, partid, element);

                QVector3D vertex = { 0.0, 0.0, 0.0 };
                for (int id : nodeid)
                {
                    vertex += q3Coordinates(postname, guidata->_cloudFrame, id) + deformationScale * dis.value(id);
                }
                vertex = vertex / double(nodeid.size());

                double sum = 0;
                QHash<int, double> nodeVals = eleNodeVals[element];
                for (int n = 0; n < nodeid.size(); ++n)
                {
                    sum += nodeVals[nodeid[n]];
                }
                double value = sum / nodeid.size();
                QString stringValue = QString("%1").arg(value);
                pos_txt.push_back({ {vertex.x(), vertex.y(), vertex.z()}, stringValue });
            }
        }
        else
        {
            for (auto iter = _ids.begin(); iter != _ids.end(); ++iter)
            {
                int element = *iter;
                int partid = q3PartIdByEleId(postname, guidata->_cloudFrame, element);
                QList<int> nodeid = q3ElementNodeIds(postname, guidata->_cloudFrame, partid, element);

                QVector3D vertex = { 0.0, 0.0, 0.0 };
                for (int id : nodeid)
                {
                    vertex += q3Coordinates(postname, guidata->_cloudFrame, id) + deformationScale * dis.value(id);
                }
                vertex = vertex / double(nodeid.size());

                double sum = 0;
                QHash<int, double> nodeVals = eleNodeVals[element];
                for (int n = 0; n < nodeid.size(); ++n)
                {
                    sum += nodeVals[nodeid[n]];
                }
                double value = sum / nodeid.size();
                QString stringValue = QString("%1").arg(value);
                pos_txt.push_back({ {vertex.x(), vertex.y(), vertex.z()}, stringValue });
            }
        }

        QVector<QVector3D> pos1;
        QVector<QString> txt;
        for (auto pos_txt0 : pos_txt)
        {
            pos1.push_back(pos_txt0.first);
            txt.push_back(pos_txt0.second);
        }
        auto fontRender = postRend->getFontRender();
        if (fontRender != nullptr)
        {
            fontRender->appendCommonFont("postValue", pos1, txt);
        }

        //清除高亮
        getCVM->clearPick();
    }

    void mPost3DResultPanel::hideAll()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
        if (postRend == nullptr) return;

        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;
        _ids.clear();

        auto rend = postRend->getFontRender();
        if (rend == nullptr)
        {
            return;
        }
        rend->clearCommonFont();
        getCVM->clearPick();
    }

    void mPost3DResultPanel::switchToMaxFrame()
    {
        REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderByViewName(_curViewName);
        if (rebuildPostRend == nullptr) return;

        auto  postRender = rebuildPostRend->getPostRender();
        if (postRender == nullptr) return;

        QString postName = rebuildPostRend->getPostDataName();

        //获取GUI数据
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(rebuildPostRend);
        if (guidata == nullptr) return;

        //读取变量
        QString varstr = guidata->_cloudVarName;
        //SolidColor为伪变量，无结果数据，不存在最大值帧
        if (varstr == QString("SolidColor"))
            return;
        QString compostr = guidata->_cloudCompo;
        QString layerstr = guidata->_cloudLayerName;
        QString complexstr = guidata->_cloudComplex;
        // P3：坐标系随选择传入（全局坐标系=Global；值层按登记旋转/柱球逐节点基）
        QString coordinateName = q3BridgeCoordinateName(guidata->_renderCoordSystem);
        QVector<double> userCoord{};
        QString postPathName = _postInitFiles.value(postName);

        QList<int> frames = q3FrameIds(postName);
        // X1 件2：getDataFlag 分派随 db 退役收敛新格式单链（同 slot_showCloud 口径）。
        // T7 跟踪坐标系（2026-11-21）：勾选+自定义直角系 → 登记携带跟踪态与
        // 拟合锚点集（拾取部件范围；无拾取=空集全模型）——最大值帧定位须与
        // 显示同坐标系口径
        const bool trackActive = guidata->_useTrackingCoord
            && q3TrackCoordApplicable(guidata->_renderCoordSystem);
        const QList<int> trackNodes = trackActive ? trackAnchorNodeIds(postName) : QList<int>();
        // 磨平态同显示口径（2026-11-25"简单磨平"接回值层）：最大值帧按用户看到的场
        //（磨平后为节点平均值）定位，逐帧登记带磨平态
        const bool needPlanish = _comboSmoothMethod->currentIndex() >= 1 && _comboSmoothMethod->isEnabled();
        for (int frame : frames)
        {
            mIMxdbFile1* mxdbReader = new mIMxdbFile1;
            mxdbReader->setInitFileName(_postInitFiles.value(postName));
            if (varstr == "ElementNodalForce")
            {
                if (!mxdbReader->readCloudData(postName, frame, varstr, compostr))
                {
                    report3DReadFailure(frame, varstr, compostr, postPathName);
                }
            }
            else
            {
                if (!mxdbReader->readCloudData(postName, frame, varstr, compostr, layerstr, complexstr, coordinateName, userCoord, false, false, trackActive, trackNodes, needPlanish))
                {
                    report3DReadFailure(frame, varstr, compostr, postPathName);
                }
            }
            delete mxdbReader;
        }

        QHash<int, QPair<double, double>> allResults;
        for (int i = 0; i < frames.size(); i++)
        {
            QPair<double, double> pair = q3MaxMinByFrame(postName, frames[i]);
            allResults[frames[i]] = pair;
        }

        //查找结果最大值所在工况和帧
        int maxKey = 0;
        double maxValue = std::numeric_limits<double>::lowest();
        for (auto it = allResults.constBegin(); it != allResults.constEnd(); ++it)
        {
            double value = it.value().first;
            if (value > maxValue)
            {
                maxValue = value;
                maxKey = it.key();
            }
        }

        QString caseName = q3CaseNameByFrameNum(postName, maxKey);
        //跳转=延迟应用（2026-11-20 需求，同帧导航语义）：守卫屏蔽级联散绘，非播放态尾部
        //统一置门+记脏（点"应用渲染"生效）；播放中维持立即整幅重绘（现状）
        _frameNavGuard = true;
        _comboCase->setCurrentText(caseName);

        QString index = q3FrameNameByFrameNum(postName, maxKey);
        QStringList fnames = q3CaseFrameNames(postName, caseName);
        for (auto name : fnames)
        {
            QString fName;
            if (name.contains(":"))
                fName = name.split(":").at(0);
            if (fName == index)
            {
                _comboFrame->setCurrentText(name);
                break;
            }
        }
        _frameNavGuard = false;
        const bool jumpPlaying = postRender->playbackState() == mxr::PlaybackState::Playing
            || isRealtimeAnimPlaying();
        if (jumpPlaying)
        {
            drawCloudMapIfApplied();   //云图未应用时保持模型颜色显示
        }
        else
        {
            _isDrawCloudMap = true;
            markCloudDirty();
        }
    }

    mPost3DResultPanel::AllFrameContext mPost3DResultPanel::allFrameContext(const QString& postName,
        const QString& varstr, const QString& compostr, const QString& layerstr, const QString& complexstr)
    {
        AllFrameContext ctx;
        // P3：值域聚合与显示同坐标系（guidata 按 _curViewName 现取）
        ctx.coordinateName = QString("Global");
        mPostGUIData* rangeGd = nullptr;
        if (REBUILD_PostRend* rangeRend = getCVM->getPostRenderByViewName(_curViewName))
            rangeGd = getCVM->getGUIDataByPostRender(rangeRend);
        if (rangeGd != nullptr)
            ctx.coordinateName = q3BridgeCoordinateName(rangeGd->_renderCoordSystem);
        // T7：跟踪维度与显示同口径（勾选+自定义直角系 → 锚点集随登记）
        ctx.trackActive = rangeGd != nullptr && rangeGd->_useTrackingCoord
            && q3TrackCoordApplicable(rangeGd->_renderCoordSystem);
        ctx.trackNodes = ctx.trackActive ? trackAnchorNodeIds(postName) : QList<int>();
        // 磨平维度入键（2026-11-25"简单磨平"接回值层）：单元域值磨平后值域收窄，
        // 开关磨平不得命中旧缓存；逐帧登记同带磨平态（同 slot_showCloud 口径）
        ctx.planish = _comboSmoothMethod->currentIndex() >= 1 && _comboSmoothMethod->isEnabled();
        // 坐标系维度入键（值域随系变换，换系不得命中旧缓存）；跟踪维度入键
        // （勾/撤勾或换拾取部件，值域随随动系变换）
        ctx.key = postName + QChar('|') + varstr + QChar('|') + compostr + QChar('|') +
            layerstr + QChar('|') + complexstr + QChar('|') + ctx.coordinateName + QChar('|') +
            q3TrackScopeSignature(ctx.trackActive, ctx.trackNodes) + QChar('|') +
            QString::number(ctx.planish ? 1 : 0);
        return ctx;
    }

    void mPost3DResultPanel::registerAllFrameValueSelections(const QString& postName, const QString& varstr,
        const QString& compostr, const QString& layerstr, const QString& complexstr, const AllFrameContext& ctx)
    {
        //逐帧读侧（G1 换 q）：q 就绪时逐帧登记值选择（登记动作只写登记表、
        //无文件 IO），聚合段的 q3MaxMinByFrame 读登记值面（惰性装载一次/帧，
        //装载代数随 setResultVariable 失效）——净效果对齐旧链"逐帧 readCloudData
        //发布+读 db 最值"。差异：q 路不再逐帧填 db 值面（q 态显示链不吃 db
        //值面）；派生帧同径（值块内存直读，旧链对派生帧的 readCloudData 本就
        //早退空转、聚合读物化极值）。varType 从帧元数据取该变量登记域（对齐
        //readCloudData 主链的 varinfo._varType；元数据查不到按节点域 0——
        //仅影响装载分流，值面缺变量时装载为空、聚合如实跳过）。
        //q 空（旧格式单文件链）保留原 db 逐帧读；native/vtk 在调用方函数头已拦。
        const QList<int> frames = q3FrameIds(postName);
        const auto qRange = MIOFile::findPostCorpusQuery(postName);
        const bool qRangeOk = qRange && qRange->valid();
        QVector<double> userCoord{};
        QApplication::setOverrideCursor(QCursor(Qt::WaitCursor));
        if (qRangeOk)
        {
            for (int frame : frames)
            {
                int varType = 0;
                const auto* entry = PostWindow::qVariableEntry(*qRange, frame, varstr);
                if (entry != nullptr)
                    varType = entry->varType;
                // 坐标系名随登记：键含坐标系，登记也要带，否则用户系下全程值域
                // 聚合与显示值不一致；跟踪/磨平跟随参同口径
                registerPostBridgeValueSelection(postName, frame, varstr, compostr,
                    layerstr, complexstr, varType, ctx.coordinateName, false, ctx.trackActive, ctx.trackNodes, ctx.planish);
            }
        }
        else
        {
            // q 无登记的语料逐帧走 mIMxdbFile1 登记-only 读
            for (int frame : frames)
            {
                mIMxdbFile1* mxdbReader = new mIMxdbFile1;
                mxdbReader->setInitFileName(_postInitFiles.value(postName));
                if (varstr == "ElementNodalForce")
                    mxdbReader->readCloudData(postName, frame, varstr, compostr);
                else
                    mxdbReader->readCloudData(postName, frame, varstr, compostr, layerstr, complexstr, ctx.coordinateName, userCoord, false, false, ctx.trackActive, ctx.trackNodes, ctx.planish);
                delete mxdbReader;
            }
        }
        QApplication::restoreOverrideCursor();
    }

    bool mPost3DResultPanel::allFrameRange(const QString& postName,
        const QString& varstr, const QString& compostr, const QString& layerstr, const QString& complexstr,
        QPair<double, double>& out)
    {
        //SolidColor 无结果数据，返回 false 由调用方回退逐帧值域
        if (varstr.isEmpty() || varstr == QString("SolidColor"))
            return false;

        QList<int> frames = q3FrameIds(postName);
        if (frames.isEmpty())
            return false;

        //缓存按（结果名+变量身份+帧数）：切帧零开销命中；换变量首帧逐帧真读一次
        //（与 switchToMaxFrame 同口径：同步读+等待光标；帧数据按帧号独立存储，
        //读其它帧不影响当前显示帧）。坐标系与跟踪口径见 allFrameContext
        const AllFrameContext ctx = allFrameContext(postName, varstr, compostr, layerstr, complexstr);
        const QString key = ctx.key;
        auto cached = _allFrameRanges.constFind(key);
        if (cached != _allFrameRanges.constEnd() && _allFrameRangeFrameCounts.value(key) == frames.size())
        {
            out = cached.value();
            return true;
        }

        const auto qRange = MIOFile::findPostCorpusQuery(postName);
        const bool qRangeOk = qRange && qRange->valid();
        registerAllFrameValueSelections(postName, varstr, compostr, layerstr, complexstr, ctx);

        //逐帧最值聚合（q3MaxMinByFrame 返回旧序 <max,min>；未读成功的空对 (0,0) 跳过）
        //【用户缺陷修复轮五·一片红 2026-11-20】部分帧集聚合不外发不缓存：渐进装载/
        //值源并发占用窗口内，未成功帧的 (0,0) 跳过会产出"伪全程"聚合（真机数值反推：
        //线性档色标顶格 1.4067E-01=已装前段帧集最值，绑定帧真实 max 4.2220198E-01，
        //比值≈帧序比 2:6；静态档 5.6269E-01 vs 尾帧真值 5.8266932E-01 同源轻度面）
        //——伪全程既上屏（着色值域成对写入源）又落全量缓存（下方计数位=总帧数恒真，
        //装载完成后永不重算）。修法=聚合带完整度门：贡献帧数 < 期望帧集（派生帧无
        //值面/变量不在帧元数据=合法缺席不计入）→ return false（调用方回退绑定帧实
        //值域=与脚标 max/min 标注同源 live minMax，参数化承载先应用链入口即正确色）；
        //全量完成后一次重算收敛并落缓存。既存缓存毒化面随本修复进程重启自然清零
        //（_allFrameRanges 为面板进程态成员）
        int expectedFrames = 0;
        for (int frame : frames)
        {
            if (q3IsDerivedFrame(postName, frame))
                continue;   //派生帧值面按登记域如实空=合法缺席
            if (qRangeOk && PostWindow::qVariableEntry(*qRange, frame, varstr) == nullptr)
                continue;   //变量不在该帧元数据=合法缺席（装载恒空）
            ++expectedFrames;
        }
        double gmin = DBL_MAX;
        double gmax = -DBL_MAX;
        int contributedFrames = 0;
        for (int frame : frames)
        {
            QPair<double, double> p = q3MaxMinByFrame(postName, frame);
            if (p.second >= p.first)
                continue;
            ++contributedFrames;
            gmax = qMax(gmax, p.first);
            gmin = qMin(gmin, p.second);
        }
        if (gmax <= gmin)
            return false;
        if (contributedFrames < expectedFrames)
        {
            //部分帧集瞬态面：不缓存（计数位不落账=下次调用必重算自愈）、不外发
            //（伪全程禁止上屏，回退绑定帧实值域）
            return false;
        }

        _allFrameRanges.insert(key, qMakePair(gmin, gmax));
        _allFrameRangeFrameCounts.insert(key, frames.size());
        out = qMakePair(gmin, gmax);
        return true;
    }

    void mPost3DResultPanel::pushRangeModeToSession(mxr::REBUILD_PostRender* postRender)
    {
        //模式经色标对象的 Mask_RangeType 交给渲染会话：会话存下它，再推给各帧代理。
        //最值族（getPartMinMax、极值 ID、最值标注位置）按它决定统计全部件还是只
        //统计显示的部件。会话里已经是这个值时什么也不做
        if (postRender == nullptr)
            return;
        mxr::ColorLegendParams _lg;
        _lg.updateMask = mxr::ColorLegendParams::Mask_RangeType;
        _lg.rangeType = (_comboRangeMode->currentIndex() == 1) ? 1 : 0;
        PostCommon::ensureUpdateSceneObject(postRender, _lg);
    }

    bool mPost3DResultPanel::allFrameRangeVisibleParts(const QString& postName, const QString& varstr,
        const QString& compostr, const QString& layerstr, const QString& complexstr,
        mxr::REBUILD_PostRender* postRender, QPair<double, double>& out)
    {
        //与 allFrameRange 同一道门：伪变量无结果数据
        if (varstr.isEmpty() || varstr == QString("SolidColor") || postRender == nullptr)
            return false;
        const QList<int> frames = q3FrameIds(postName);
        if (frames.isEmpty())
            return false;
        //逐帧的值要经 q 装载；没有 q 的语料与 allFrameRange 一样取不到
        const auto qRange = MIOFile::findPostCorpusQuery(postName);
        if (!qRange || !qRange->valid())
            return false;

        //期望帧集与 allFrameRange 同口径：派生帧无值面、变量不在该帧元数据都算合法缺席
        QList<int> expected;
        for (int frame : frames)
        {
            if (q3IsDerivedFrame(postName, frame))
                continue;
            if (PostWindow::qVariableEntry(*qRange, frame, varstr) == nullptr)
                continue;
            expected.append(frame);
        }

        //缓存按值身份（allFrameRange 的键）加视口存一份：隐藏单元账本按视口（渲染会话）
        //各记各的，修订号也只在本视口内单调。账本修订号变了就整份作废。部件显隐不入
        //键：隐藏部件在求并集时才剔除，隐藏/显示部件不触发重扫
        const AllFrameContext ctx = allFrameContext(postName, varstr, compostr, layerstr, complexstr);
        const QString cacheKey = ctx.key + QChar('|') + _curViewName;
        AllFramePartRanges cached = _allFramePartRanges.value(cacheKey);
        const quint64 revision = postRender->hiddenElementRevision();
        if (cached.cellHiddenRevision != revision)
            cached = AllFramePartRanges();
        cached.cellHiddenRevision = revision;

        QList<int> missing;
        for (int frame : expected)
        {
            if (!cached.byFrame.contains(frame))
                missing.append(frame);
        }
        if (!missing.isEmpty())
        {
            //与 allFrameRange 同一条链：先逐帧登记值选择（顺带把值装载进来），再取
            //逐部件最值。首算要扫全部帧，带等待光标；之后只补新出现的帧
            registerAllFrameValueSelections(postName, varstr, compostr, layerstr, complexstr, ctx);
            for (int frame : missing)
            {
                std::pair<float, float> mm{ 0.f, 0.f };
                //值没装载成功：这一帧不进缓存，下次调用重试
                if (!qRange->value(frame).minMax(mm))
                    continue;
                const QVector<QPair<float, float>> parts = postRender->partRangesOfFrame(frame);
                if (parts.isEmpty())
                    continue;
                cached.byFrame.insert(frame, parts);
            }
            _allFramePartRanges.insert(cacheKey, cached);
        }

        //完整度门（同 allFrameRange）：有期望帧拿不到逐部件最值就不外发，回退逐帧值域
        for (int frame : expected)
        {
            if (!cached.byFrame.contains(frame))
                return false;
        }

        //在当前显示的部件上求并集。返回值的下标是部件号；没有值的部件是 {FLT_MAX,-FLT_MAX}
        const std::set<int> hiddenParts = postRender->hiddenParts();
        double gmin = DBL_MAX;
        double gmax = -DBL_MAX;
        for (int frame : expected)
        {
            const QVector<QPair<float, float>> parts = cached.byFrame.value(frame);
            for (int pi = 0; pi < parts.size(); ++pi)
            {
                if (hiddenParts.count(pi) > 0)
                    continue;
                const QPair<float, float> r = parts[pi];
                if (!(r.second >= r.first) || !std::isfinite(r.first) || !std::isfinite(r.second))
                    continue;
                gmax = qMax(gmax, double(r.second));
                gmin = qMin(gmin, double(r.first));
            }
        }
        if (gmax <= gmin)
            return false;
        out = qMakePair(gmin, gmax);
        return true;
    }

    LegendRangeResult mPost3DResultPanel::resolveDisplayRange(const QString& postName,
        const QString& varstr, const QString& compostr,
        const QString& layerstr, const QString& complexstr, mxr::IPostRendQueryDataProxy* queryProxy,
        mxr::IPostModelRenderDataProxy* modelProxy, mxr::REBUILD_PostRender* postRender,
        const mPostGUIData* rangeGui)
    {
        //先把模式下发给渲染会话：modelProxy->getPartMinMax() 统计全部件还是只统计
        //显示的部件，由会话里的口径决定
        pushRangeModeToSession(postRender);

        //图例范围三模式（见"图例和标签"组，HyperView Fixed/Dynamic Scale 对应）：
        //手动=guidata 锁定值域（用户改上下限后跨帧保持，slot_setMostValue 应用时写回）；
        //全程=全帧统一值域（显示部件模式下只统计显示的部件）；逐帧=当前帧值域。
        //rangeGui 为空时按全程试一次
        LegendRangeInputs in;
        in.visiblePartsOnly = _comboRangeMode->currentIndex() == 1;
        in.mode = (rangeGui != nullptr) ? legendRangeModeFromText(rangeGui->_legendRange)
            : LegendRangeMode::WholeProcess;
        if (in.mode == LegendRangeMode::Manual && rangeGui != nullptr
            && rangeGui->_cloudMaxValue > rangeGui->_cloudMinValue)
        {
            in.manual = makeLegendRangeValue(float(rangeGui->_cloudMinValue), float(rangeGui->_cloudMaxValue));
        }
        if (in.mode == LegendRangeMode::WholeProcess)
        {
            QPair<double, double> g;
            const bool ok = in.visiblePartsOnly
                ? allFrameRangeVisibleParts(postName, varstr, compostr, layerstr, complexstr, postRender, g)
                : allFrameRange(postName, varstr, compostr, layerstr, complexstr, g);
            if (ok)
                in.wholeProcess = makeLegendRangeValue(float(g.first), float(g.second));
        }
        if (queryProxy != nullptr)
            in.frameAllParts = makeLegendRangeValue(queryProxy->getOriginalMinData(), queryProxy->getOriginalMaxData());
        if (modelProxy != nullptr)
        {
            const std::pair<float, float> visible = modelProxy->getPartMinMax();
            in.frameVisibleParts = makeLegendRangeValue(visible.first, visible.second);
        }
        return resolveLegendRange(in);
    }

    void mPost3DResultPanel::setShowMode()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
        if (postRend == nullptr) return;

        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        auto viewportPrivate = VMManager->getCurrentViewportPrivate();
        if (viewportPrivate == nullptr) return;
        switch (viewportPrivate->_showViewCheckedStatus)
        {
        case 0:postRender->setShowFuntion(ShowFuntion::WireEdge);
            break;
        case 1:postRender->setShowFuntion(ShowFuntion::WireFrame);
            break;
        case 2:postRender->setShowFuntion(ShowFuntion::ElementFace);
            break;
        case 3:postRender->setShowFuntion(ShowFuntion::SmoothShaded);
            break;
        }
        postRend->updatePaint();
    }

    QStringList mPost3DResultPanel::sortQStringList(const QStringList& frameIds)
    {
        // 使用自定义的比较函数进行排序
        QStringList sortedList = frameIds;
        std::sort(sortedList.begin(), sortedList.end(), [](const QString& a, const QString& b) {
            // 将字符串转换为整数，然后比较大小
            int intA = a.split(":").at(0).toInt();
            int intB = b.split(":").at(0).toInt();
            return intA < intB;  // 从小到大排序
            });
        return sortedList;
    }

    void mPost3DResultPanel::drawCloudMap()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;
        if (_isDrawCloudMap)
            this->slot_showCloud();
    }

    void mPost3DResultPanel::drawCloudMapIfApplied()
    {
        //程序性重绘统一入口：无条件转调 drawCloudMap——云图已应用=画云图；未应用
        //=模型颜色显示态，由 slot_showCloud 内 plainModelColor 判据分流（走完整
        //绑帧链 attach+seekFrame 保证几何上屏，仅不读值/不着云图色，着色按
        //_modelColorMode 下发）。勿在此另做"未应用就跳过"的短路：渲染会话绑模型
        //与绑帧只在 slot_showCloud，跳过=几何永不上屏（导入后视口空的根因）
        drawCloudMap();
    }

    void mPost3DResultPanel::setCloudDirty(bool dirty)
    {
        //V1.3：应用渲染恒主色（用户拍板删 cloudPending 待应用高亮），脏标记仅内部记账
        //（应用/回填清零语义保留，无按钮视觉联动）
        if (_cloudParamDirty == dirty)
            return;
        _cloudParamDirty = dirty;
    }

    void mPost3DResultPanel::markCloudDirty()
    {
        setCloudDirty(true);
    }

    bool mPost3DResultPanel::cloudPlaybackSessionActive() const
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend != nullptr && postRend->getPostRender() != nullptr
            && postRend->getPostRender()->playbackState() != mxr::PlaybackState::Stopped)
            return true;
        return isRealtimeAnimPlaying();
    }

    void mPost3DResultPanel::bumpDataEpochForSelection()
    {
        //【播放中延迟应用 2026-11-23】播放会话中只置旗不 bump：值身份四件套（变量/分量/
        //层/复数）在播放中的改动保持纯待生效——选择期 bump 会使已装载帧条目全表待重验，
        //播放 tick bind 逐帧撞纪元墙（逐帧后台重建=纯浪费），且 frameReady 补绘重入
        //drawCloudMap 会按面板待生效选择"后门应用"（点"应用渲染"才生效的用户口径被
        //tick 链击穿）。旗由两条整幅应用链 seekFrame 前的 consumePendingDataEpochBump
        //消费，应用时序与静态链完全一致
        if (cloudPlaybackSessionActive())
        {
            _pendingDataEpochBump = true;
            return;
        }
        _pendingDataEpochBump = false;
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr)
            return;
        // S5 D14 数据纪元：值数据将变化——已装载帧条目置待重验（绑定/重建时工厂重读新值）
        if (auto* sessionFacade = postRend->getPostRender().get())
        {
            sessionFacade->notifyDataChanged();
        }
    }

    void mPost3DResultPanel::consumePendingDataEpochBump(mxr::REBUILD_PostRender* postRender)
    {
        //【播放中延迟应用 2026-11-23】值身份选择在播放会话中延迟的纪元 bump 在应用链头部
        //消费：与静态选择-bump 时序完全一致（seekFrame 撞纪元墙→reloadFrame 同步重验→
        //重试 seekFrame→着色尾段同步完成，§13 修法不受影响）——"应用渲染"/整幅重绘在
        //播放中顺带应用待生效变量/分量/层/复数由此成立
        if (!_pendingDataEpochBump || postRender == nullptr)
            return;
        _pendingDataEpochBump = false;
        postRender->notifyDataChanged();
    }

    void mPost3DResultPanel::refreshCornerDataGate()
    {
        //角点数据可用性门（2026-11-21 云图"使用角点数据"）：结构探测
        // qElementNodeCapable（PSB 单一来源：mxdb=角点变量名集 Stress(N)/
        // Strain(N)，native=element_nodal 显式映射场——按当前工况/帧/变量
        // 组合探；帧解析失败/旧链无会话=禁用）。非可勾变量程序性撤勾——经
        // toggled 槽清 guidata+标脏，后续登记自然回平铺口径（调用点：
        // slot_chooseVariable、updateResultInfoGUI 回填收尾——后者在
        // blockSignals 解除后调，撤勾信号可正常入槽）
        bool eligible = false;
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend != nullptr)
        {
            const QString postName = postRend->getPostDataName();
            QString fName = _comboFrame->currentText();
            if (fName.contains(":"))
                fName = fName.split(":").at(0);
            const int fi = q3FrameNumByCaseAndFrameName(postName, _comboCase->currentText(), fName);
            eligible = fi > 0
                && MIOFile::qElementNodeCapable(postName, fi, _comboVariable->currentText());
        }
        if (!eligible && _checkCornerData->isChecked())
            _checkCornerData->setChecked(false);
        _checkCornerData->setEnabled(eligible);
    }

    void mPost3DResultPanel::refreshTrackingCoordGate()
    {
        //跟踪坐标可用性门（2026-11-21 云图"使用跟踪坐标"）：坐标系下拉选中
        //自定义直角系才可勾。非可勾态程序性撤勾——toggled 槽清 guidata+标脏，
        //后续登记自然回静态系口径（调用点：坐标系下拉切换、坐标系记录增删改
        //联动刷新、updateResultInfoGUI 回填收尾）
        const bool eligible = q3TrackCoordApplicable(_comboCoordSystem->currentText());
        if (!eligible && _checkTrackingCoord->isChecked())
            _checkTrackingCoord->setChecked(false);
        _checkTrackingCoord->setEnabled(eligible);
        const bool isChinese = MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
        _checkTrackingCoord->setToolTip(eligible
            ? QString()
            : (isChinese ? QString::fromUtf8("跟踪坐标仅支持自定义直角坐标系（所选坐标系随云图部件范围的刚体运动逐帧更新）")
                         : QString("Tracking coordinates require a custom Cartesian system (the selected system follows the rigid motion of the contoured parts per frame)")));
    }

    QList<int> mPost3DResultPanel::trackAnchorNodeIds(const QString& postName)
    {
        //收割对象选择拾取条已拾部件（类型=部件；类型=单元/无拾取=空集，登记侧
        //语义=全模型拟合——"所有部件"档）
        std::set<int> partIds;
        if (_objectPickController != nullptr
            && _objectTypeCombo != nullptr && _objectTypeCombo->currentIndex() == 1)
        {
            const auto& picked = _objectPickController->getAllData().pickedData;
            const auto it = picked.find(MxFunctions::PickDataType::Part);
            if (it != picked.end())
                for (const auto& item : it->second)
                    if (item.part_id >= 0)
                        partIds.insert(item.part_id);
        }
        //单键缓存（键=postName+部件号集；q 部件目录数据帧间稳定，切帧不重建）
        QString key = postName;
        for (int pid : partIds)
            key += QString("|%1").arg(pid);
        if (!_trackAnchorKey.isEmpty() && key == _trackAnchorKey)
            return _trackAnchorCache;

        QList<int> out;
        //转换段委托 hub trackAnchorNodeIdsOfParts（2026-11-21 向量图批起单源——
        // 真实号→连续号逆映射；帧 1 初始目录取数，变拓扑帧越界号值层防御丢弃）
        out = mPostInfoHub::trackAnchorNodeIdsOfParts(postName, partIds);
        _trackAnchorKey = key;
        _trackAnchorCache = out;
        return out;
    }

    void mPost3DResultPanel::applyDiscreteSettings(mxr::REBUILD_PostRender* postRender, MechPreData::mPostGUIData* guidata)
    {
        if (postRender == nullptr || guidata == nullptr)
            return;
        //口径与三个即时槽（slot_discreteCombox/Order/TypeComboBox）原先的下发一致：
        //_cloudDiscrete==1 即"离散"；_cloudIsEquivariance==0 即"等差"
        // 离散/离散序/等方差三设置并为一口：经 ColorLegend 场景对象（Dispersed|Order|Equivariance 三段掩码）一次下发
        mxr::ColorLegendParams _lg;
        _lg.updateMask = mxr::ColorLegendParams::Mask_Dispersed
            | mxr::ColorLegendParams::Mask_DispersedOrder | mxr::ColorLegendParams::Mask_Equivariance;
        _lg.dispersed = (guidata->_cloudDiscrete == 1);
        _lg.dispersedOrder = guidata->_cloudDiscreteNum;
        const bool isEquivariance = (guidata->_cloudIsEquivariance == 0);
        _lg.equivariance = isEquivariance;
        PostCommon::ensureUpdateSceneObject(postRender, _lg);   // 本函数形参=裸指针
        // S1：伴生窗直写原样保留（窗显示元素域，不改道面）
        if (auto* colorTable = postRender->getColorTableWindow())
            colorTable->setIsEquivariance(isEquivariance);
        postRender->updateAllModelOperate(UpdateMinMax);
    }

    void mPost3DResultPanel::dispatchCloudFilter()
    {
        //V1.3 三段行取值映射（控件模式 0无/1大于/2小于/3之间）：
        //大于=(左值,当前图例max)、小于=(当前图例min,右值)、之间=(左值,右值)——单值模式
        //另一侧边界取当前图例范围（沿用旧云图过滤后端双值接口）；无=清除
        const int mode = _filterRow->mode();
        if (mode == MxFunctions::mValueFilterRow::None)
        {
            MechCommon::mMechGlobalSignals::getInstance()->clickCloudClearFilterSig();
            return;
        }

        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        bool okL = false;
        bool okR = false;
        const double left = _filterRow->leftText().trimmed().toDouble(&okL);
        const double right = _filterRow->rightText().trimmed().toDouble(&okR);

        QString minText = MxFunctions::mNumberToString(guidata->_cloudMinValue);
        QString maxText = MxFunctions::mNumberToString(guidata->_cloudMaxValue);
        QString modeText;
        if (mode == MxFunctions::mValueFilterRow::Greater)
        {
            if (!okL) return;
            maxText = MxFunctions::mNumberToString(left);
            modeText = QString("大于");
        }
        else if (mode == MxFunctions::mValueFilterRow::Less)
        {
            if (!okR) return;
            minText = MxFunctions::mNumberToString(right);
            modeText = QString("小于");
        }
        else
        {
            if (!okL || !okR) return;
            minText = MxFunctions::mNumberToString(left);
            maxText = MxFunctions::mNumberToString(right);
            modeText = QString("之间");
        }
        MechCommon::mMechGlobalSignals::getInstance()->clickCloudStartFilterSig(minText, maxText, modeText);
    }

    bool mPost3DResultPanel::isContainStr(const QStringList& names, QString str, QString& name)
    {
        for (auto it : names)
        {
            if (it.contains(str, Qt::CaseInsensitive))
            {
                name = it;
                return true;
            }
        }
        return false;
    }

    void mPost3DResultPanel::slot_mxdbThreadFinished()
    {
        //获取信号
        QString postname;
        mMxdbThread* mxdb = qobject_cast<mMxdbThread*>(sender());
        postname = mxdb->getModelName();
        if (mxdb->isReadSuccess() == false)
        {
            //失败按捕获的宿主模型发失败通知（期间切模型会使 getCVM 指向别的模型）。
            //D-4：原直接 return 连失败信号都不发——会话恢复期间 _importing 永不复位，
            //恢复收尾与保存/打开会话全部卡死（与旧格式当年只修发射点同型）。
            //X2 收口补漏：失败删库（manager.deletePostDatabase）随 db 库族退役——
            //session-only 导入失败时尚无登记可清（登记在成功收尾侧落）
            const int ownerID = _mxdbThreadOwner.value(mxdb, -1);
            _mxdbThreadOwner.remove(mxdb);
            QApplication::restoreOverrideCursor();
            emit MechCommon::mMechGlobalSignals::getInstance()->postResultImportFailedSig(ownerID);
            return;
        }
        if (mxdb == nullptr)
        {
            QApplication::restoreOverrideCursor();
            return;
        }
        //归属中转（线程即将销毁，下游失败发射点据此发通知）
        _finishedImportOwnerID = _mxdbThreadOwner.value(mxdb, -1);
        _mxdbThreadOwner.remove(mxdb);
        mxdb->exit();
        mxdb->wait();
        delete mxdb;
        mxdb = nullptr;

        ////新建视口并存储数据图
        //REBUILD_PostRend* postRend = _curPostRend;
        //bool isNew = false;
        //QString oldName = "";
        //if (postRend != nullptr)
        //{
        //	oldName = postRend->getPostDataName();
        //	QPointer<mPostDataBase> dp = postDbByName(oldName);
        //	if (dp != nullptr)
        //	{
        //		if (oldName != postname)
        //		{
        //			int count = mViewportManager::getInstance()->getRepeatModelViewCount(oldName);
        //			if (count <= 1)
        //			{
        //				//删除数据库
        //				MIOFile::mPostDatabaseSingleton::getInstance()->deletePostDatabase(oldName);
        //			}
        //			else
        //			{
        //				//清除该视图对应的模型数据库中变化的数据
        //				MIOFile::mPostDatabaseSingleton::getInstance()->deleteViewData(postRend->getViewportName(), oldName);
        //			}
        //		}
        //		QString viewName = postRend->getViewportName();
        //		if (dp != nullptr)
        //			dp->clearViewNameFrameData(viewName);
        //		PostCommon::CameraManager::getInstance().removeObserver(postRend);
        //		postRend = mViewportManager::getInstance()->clearViewport3D(postRend);
        //	}
        //}
        //else
        //{
        //	return;
        //}

        //_curPostRend = postRend;
        //postRend->setPostDataName(postname);
        //auto postrender = postRend->getPostRender();
        //mSubWindow* msWindow = mViewportManager::getInstance()->getSubWindowFromViewportREBUILD(postRend);
        //mViewportManager::getInstance()->subWindowActivated(msWindow);

        //mGlobalSignals::getInstance()->setProgressBarValue(96);
        //if (postrender != nullptr)
        //{
        //	connect(postrender.get(), &mxr::REBUILD_PostRender::finishedPickSig, mViewportManager::getInstance(), &mViewportManager::finishedPickSigManger);
        //	connect(postrender.get(), &mxr::REBUILD_PostRender::updateAnimationPanelSig, mViewportManager::getInstance(), &mViewportManager::updateAnimationPanelSigManger);
        //	connect(postrender.get(), &mxr::REBUILD_PostRender::finishedDragSig, mViewportManager::getInstance(), &mViewportManager::finishedDragSigManger);
        //}

        //QPointer<mPostDataBase> modeldb = postDbByName(postname);
        //int frameId = 1;
        //QString viewName = postRend->getViewportName();
        //mxr::PostFrameDataProxy* frame_data_proxy = modeldb->getFrameDataProxyByFrameId(viewName, frameId);
        //if (frame_data_proxy == nullptr)
        //{
        //	mxr::PostFrameDataProxy* frame_data_proxy = mxr::createFrameDataProxy(frameId, postRend->getViewportName(), modeldb);
        //	modeldb->setFrameDataProxyByFrameId(postRend->getViewportName(), frameId, frame_data_proxy);
        //}

        //mViewportManager::getInstance()->update_all_gui_data();

        QString str = postname;
        //读取后处理文件完成
        emit finishedReadPostFileSig(str);
        mGlobalSignals::getInstance()->setProgressBarValue(100);

        QApplication::restoreOverrideCursor();
    }

    void mPost3DResultPanel::slot_mxdbOldThreadFinished()
    {
        //获取信号
        QString postname;
        mIMxdbFile1* mxdb = qobject_cast<mIMxdbFile1*>(sender());
        if (mxdb != nullptr)
        {
            postname = mxdb->getPostDataName();
            //归属中转（线程即将销毁）：失败时 postname 为空串到达下游
            //slot_finishedImportFiles，经 _finishedImportOwnerID 带出宿主模型ID
            _finishedImportOwnerID = _mxdbOldThreadOwner.value(mxdb, -1);
            _mxdbOldThreadOwner.remove(mxdb);
        }
        disconnect(mxdb);
        mxdb->exit();
        mxdb->wait();
        delete mxdb;
        mxdb = nullptr;


        mGlobalSignals::getInstance()->setProgressBarValue(97);

        ////新建视口并存储数据图
        //REBUILD_PostRend* postRend = _curPostRend;
        //bool isNew = false;
        //QString oldName = "";
        //if (postRend != nullptr)
        //{
        //	oldName = postRend->getPostDataName();
        //	QPointer<mPostDataBase> dp = postDbByName(oldName);
        //	if (dp != nullptr)
        //	{
        //		if (oldName != postname)
        //		{
        //			int count = mViewportManager::getInstance()->getRepeatModelViewCount(oldName);
        //			if (count <= 1)
        //			{
        //				//删除数据库
        //				MIOFile::mPostDatabaseSingleton::getInstance()->deletePostDatabase(oldName);
        //			}
        //			else
        //			{
        //				//清除该视图对应的模型数据库中变化的数据
        //				MIOFile::mPostDatabaseSingleton::getInstance()->deleteViewData(postRend->getViewportName(), oldName);
        //			}
        //		}
        //		QString viewName = postRend->getViewportName();
        //		if (dp != nullptr)
        //			dp->clearViewNameFrameData(viewName);
        //		PostCommon::CameraManager::getInstance().removeObserver(postRend);
        //		postRend = mViewportManager::getInstance()->clearViewport3D(postRend);
        //	}
        //}
        //else
        //{
        //	return;
        //}

        //_curPostRend = postRend;
        //postRend->setPostDataName(postname);
        //auto postrender = postRend->getPostRender();
        //mSubWindow* msWindow = mViewportManager::getInstance()->getSubWindowFromViewportREBUILD(postRend);
        //mViewportManager::getInstance()->subWindowActivated(msWindow);

        //if (postrender != nullptr)
        //{
        //	connect(postrender.get(), &mxr::REBUILD_PostRender::finishedPickSig, mViewportManager::getInstance(), &mViewportManager::finishedPickSigManger);
        //	connect(postrender.get(), &mxr::REBUILD_PostRender::updateAnimationPanelSig, mViewportManager::getInstance(), &mViewportManager::updateAnimationPanelSigManger);
        //	connect(postrender.get(), &mxr::REBUILD_PostRender::finishedDragSig, mViewportManager::getInstance(), &mViewportManager::finishedDragSigManger);
        //}

        //QPointer<mPostDataBase> modeldb = postDbByName(postname);

        //int frameId = 1;
        //QString viewName = postRend->getViewportName();
        //mxr::PostFrameDataProxy* frame_data_proxy = modeldb->getFrameDataProxyByFrameId(viewName, frameId);
        //if (frame_data_proxy == nullptr)
        //{
        //	mxr::PostFrameDataProxy* frame_data_proxy = mxr::createFrameDataProxy(frameId, postRend->getViewportName(), modeldb);
        //	modeldb->setFrameDataProxyByFrameId(postRend->getViewportName(), frameId, frame_data_proxy);
        //}

        //QString str = postname + "_##_" + viewName;
        //读取后处理文件完成（postname 为空=导入失败：空串传给
        //slot_finishedImportFiles 走其失败分支发 postResultImportFailedSig）
        QString str = postname;
        emit finishedReadPostFileSig(str);
        mGlobalSignals::getInstance()->setProgressBarValue(100);

        //失败不报成功（线程失败时 postname 为空）
        if (!postname.isEmpty())
        {
            if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
            {
                mGlobalSignals::getInstance()->outputMessageSig(0, QString("后处理文件导入成功！"), true);
            }
            else if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 1)
            {
                mGlobalSignals::getInstance()->outputMessageSig(0, QString("Post-processing file imported successfully!"), true);
            }
        }

        QApplication::restoreOverrideCursor();
        qDebug() << "刷新";
    }

    void mPost3DResultPanel::slot_finishedImportFiles(const QString& postname)
    {
        if (postname.isEmpty())
        {
            //导入失败通知（旧格式 mxdb 线程失败以空串到达此处；postModelID=发射前
            //中转的宿主模型ID——会话恢复队列据此跳过该条、回滚槽据此回收空树，
            //不发则恢复链卡死等待完成信号）
            emit MechCommon::mMechGlobalSignals::getInstance()->postResultImportFailedSig(_finishedImportOwnerID);
            return;
        }
        //结果库查 owner 模型而非 getCVM（同失败分支的捕获ID法）：导入期间用户切模型
        // X1 件2：导入完成的"库在场"校验随 db 库族退役（会话登记即导入成功凭证，
        //失败路径由读链自身报错）；下方 autoApplyNotes 的工况号改用面板随导入
        //记录的 _caseId（旧 postDB->getCaseId() 同源）。

        if (!_isUpdateResult)
        {
            //更新模型树数据,创建三维结果节点：经后处理树自身的更新入口
            //（以后处理树选中为上下文，无选中时为后处理模型根）
            emit MechCommon::mMechGlobalSignals::getInstance()->updateResultTreeSig();
            if (_curPostRend == nullptr) return;
            _curPostRend->setPostDataName(postname);
            // 结果语料的模型持有登记：后处理模型删除时回收它在登记表里的条目
            bindPostResultToModel(postname, getCVM->getModelData()->getModelDataID());

            mGlobalSignals::getInstance()->setProgressBarValue(98);
            //激活后处理视图
            QString viewName = _curPostRend->getViewportName();
            mViewTreeFunction::activatePostViewport(viewName);

            //更新云图参数面板数据
            update3DResultPanel(viewName);
            //更新模型树部件
            if (getCVM->isPostModel())
            {
                MechCommon::mMechGlobalSignals::getInstance()->updatePostModelTree();
            }
            mGlobalSignals::getInstance()->setProgressBarValue(99);

            //更新后处理渲染视角
            _curPostRend->FitView();
            // R5 缺陷修复（同 update3DResultPanel 收尾点）：FitView 因包围盒空早退时
            // 置挂起旗标，待帧实例就绪后由 slot_showCloud 补偿一次
            if (auto* finishGuidata = getCVM->getGUIDataByPostRender(_curPostRend))
            {
                if (!_curPostRend->getAABBOfView().valid())
                {
                    finishGuidata->_pendingFitView = true;
                }
            }
            _curPostRend->updatePaint();

            // 导入完成后自动显示标注信息
            mPostInfoHub::getInstance()->autoApplyNotes(_caseId);

            //初始视口显示名接管：导入收尾链（含面板 _curViewName 全链）以协议名工作
            //完毕后才改名——中途改名会使 getPostRenderByViewName/getGUIDataByViewName
            //按名查找落空（变量/分量下拉为空的故障根因）；改名后同步面板当前名。
            //仅当当前视口仍是裸初始协议名时接管（收编/接管过则跳过，幂等）
            //【二分禁用已解除，2026-10-13：灰显根因为 mMenuWidget 正则坏转义（\\d 误写 \d），
            //与本接管无关，恢复启用】
            if (_curViewName == PostWindow::mViewportName::initialCloud(getCVM->getModelData()->getModelDataID()))
            {
                auto* vm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(
                    getCVM->getModelData()->getModelDataID());
                const QString displayName = getCVM->getModelData()->getModelDataName()
                    + QString::fromUtf8("· ") + QString::fromUtf8("云图");
                if (vm != nullptr && vm->renameViewport(
                    vm->getViewportIDByName(_curViewName), displayName))
                {
                    _curViewName = displayName;
                }
            }
        }
        else
        {
            updateResultView(_updateViewNames, postname);
            mGlobalSignals::getInstance()->setProgressBarValue(98);
            _isUpdateResult = false;
        }
    }

    void mPost3DResultPanel::slot_create3DResultViewport(QString viewport)
    {
        if (!getCVM->getViewport(viewport))
        {
            //创建视口
            mViewTreeFunction::newViewport(MxFunctions::ViewportPost3D, viewport);
        }
        //R2 Q-LIFE-1 审计修复：_curViewName 第 5 写者补同款浮层守卫（公共助手）——
        //播放中新建/激活其它视口级联至此直写 _curViewName，会把浮层 tick 驱动重定向
        //到新视口（其无数据时每 tick 早退=播放静默冻结，旧视口同冻），P3-1 同类旁路。
        //异名即关浮层+按钮归位；同名零动作
        switchViewGuard(viewport);
        _curPostRend = getCVM->getPostRenderByViewName(viewport);
        _curViewName = viewport;
    }

    void mPost3DResultPanel::slot_chooseCase(const QString& cname)
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;
        // S5 D14 数据纪元：值数据将变化——已装载帧条目置待重验（绑定/重建时工厂重读新值）
        if (auto* sessionFacade = postRend->getPostRender().get())
        {
            sessionFacade->notifyDataChanged();
        }

        //获取GUI数据
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        QString postName = postRend->getPostDataName();

        QStringList fnames = q3CaseFrameNames(postName, cname);
        fnames = sortQStringList(fnames);
        guidata->_cloudFrames = fnames;

        QStringList names = q3CaseFrameShortNames(postName, cname);
        names = sortQStringList(names);
        guidata->_cloudShortFrames = names;

        _comboFrame->blockSignals(true);
        _comboFrame->clear();
        _comboFrame->addItems(fnames);
        if (!fnames.isEmpty())
            _comboFrame->setCurrentIndex(0);
        _comboFrame->blockSignals(false);
        //实时动画 v1.2（观察项 A 驱动点扩展）→ v1.4 常显：帧表随工况重建→面板级动画
        //上下文重建——单动源互斥旗置回（首次播放放行再消费，与 v1.3 创建即停同频）；
        //挂载/禁用域/帧范围/帧时间轴刷新（无结果停播+全禁，D-08）
        _animDeletePending = true;
        updateRealtimeAnimEnabled();
        // 手动触发帧选择，避免 addItems/setCurrentIndex 在信号阻塞下未发射 currentIndexChanged
        if (!fnames.isEmpty())
            slot_chooseFrame(fnames.first());
    }

    void mPost3DResultPanel::slot_chooseFrame(const QString&)
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr)
        {
            return;
        }

        //获取GUI数据
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        QString postName = postRend->getPostDataName();

        //获取帧号（根据当前帧显示的帧名称与工况名获取帧号）
        int fi = 0;
        QString fName;
        QString framestr = _comboFrame->currentText();
        if (framestr.contains(":"))
            fName = framestr.split(":").at(0);
        QString cur_text = _comboCase->currentText();
        fi = q3FrameNumByCaseAndFrameName(postName, cur_text, fName);
        //实时动画 v1：面板侧切帧（帧下拉/导航钮）同步浮层滑条与帧号显示
        //（applyIndex 不回发信号，无环路）。v1.1 观察项 B：上移到 fi<=0 早退之前——
        //帧名解析失败帧上浮层滑条同样回同步，防浮层与面板显示脱节（早退分支原跳过同步）
        if (_realtimeAnimWidget != nullptr)
            _realtimeAnimWidget->setFrameIndex(_comboFrame->currentIndex());
        //帧名解析失败（fi<=0：越界索引触发空文本切换、工况/帧表暂态不一致等）时保持
        //现状直接返回：继续走会按 fi=0 把变量表重建为仅 SolidColor，当前变量被静默
        //重置、云图退化成部件基色且图例清零（真机走查 2026-11-09 单帧结果越界切帧复现）
        if (fi <= 0)
            return;

        //获取该帧的变量
        QStringList vnames = q3VariableNamesByFrame(postName, fi);
        //SolidColor 伪变量已退役（2026-11-23"模型颜色"视图工具栏接入）：按部件/
        //材料/属性基色显示改由工具栏下拉承载，变量表只含真实结果变量。存量会话
        //恢复可能带回 _cloudVarName=="SolidColor"，体内各 isSolidColor 守卫保留
        //拦旧值（7f4b13fa6 历史崩溃教训），只不再向下拉插入该伪变量
        //恢复源取本视口的持久状态而非共享控件残留文字：云图面板单实例跨模型共用，
        //读控件会把上一结果文件的变量选择泄漏进新导入文件（同名变量被误恢复）
        QString oldVar = guidata->_cloudVarName;
        int vari = vnames.indexOf(oldVar);

        // S6 v1.2 播放快速路径（真机"播放中切变量点了没反应/选中态闪烁/打开无
        // 选中高亮"修复）：实时播放每 tick 级联至此，下方 clear/addItems 每帧拆建
        // 变量下拉框——用户正打开的弹窗被关闭、选中态被复位，即三项真机现象的
        // 直接来源。变量表、guidata 侧列表与期望选中项均与控件现状一致时（逐帧
        // 播放常态）跳过拆建与变形表重算：变形表仅由变量名集合决定
        // （getVariableCompos/getVariableType 均按名查询，与帧无关），输入不变
        // 则输出不变。前提 _lastChooseVarIdentity 非空：新结果数据落地收口
        // update3DResultPanel 已将其复位，保证导入/更新后首帧必走完整拆建。
        QString wantVar;
        if (vari >= 0 && !oldVar.isEmpty())
            wantVar = oldVar;
        else if (!vnames.isEmpty())
            wantVar = vnames.first();
        bool varComboIntact = !_lastChooseVarIdentity.isEmpty()
            && wantVar == _comboVariable->currentText()
            && guidata->_cloudVarNames == vnames
            && _comboVariable->count() == vnames.size();
        if (varComboIntact)
        {
            for (int i = 0; i < vnames.size(); ++i)
            {
                if (_comboVariable->itemText(i) != vnames.at(i))
                {
                    varComboIntact = false;
                    break;
                }
            }
        }
        if (!varComboIntact)
        {
            //【FR-07 二期（cloud-panel-frame-sync）】播放中变量恢复段仲裁（04 评审 C1）：
            //本段身兼两职——FR-07 要冻结的"弹回执行者"（用户面板待生效改动被 guidata
            //旧值回写弹回）与一期 FR-03 依赖的"云图菜单→面板"同步器（云图菜单播放中
            //即时应用写 guidata 后，靠本段把面板选中项拽到新选择，tick 渲染链才取得到）。
            //两种失配代码形态相同、语义相反，以面板待生效脏标 _cloudParamDirty 仲裁：
            //①dirty=true＝面板有待生效改动（延迟应用语义，guidata 滞后）→ 面板优先，
            //  整段跳过保持用户选择——选中项经本 tick 下方手动派发→slot_showCloud
            //  "顺带应用"落 guidata（自愈收敛：应用后下一 tick 起走 varComboIntact 快路径）；
            //②dirty=false＝面板无待生效（外部写 guidata，如云图菜单播放中改变量）→
            //  不拆建列表仅静默 setCurrentText 恢复选中项——列表稳定性（FR-07①）与
            //  FR-03 跨面板传播两全，派发链读点取到 guidata 侧最新选择；
            //变量表真变（异构帧数据/切工况暂态，逐项比对失配）仍走 legacy 拆建恢复
            //（数据正确性优先，与现状一致的退化路径）；非播放态本守卫不生效，现状
            //拆建路径逐字保留。已知不精确处（评审备案）：dirty 亦被范围/离散类待应用
            //置位，该窗口内到达的云图菜单变量改动会被判面板优先而吃掉（现状语义恒
            //菜单优先），见 05-实施记录-二期备案项
            auto postRenderInfo = postRend->getPostRender();
            const bool cloudPlaying = postRenderInfo != nullptr
                && (postRenderInfo->playbackState() == mxr::PlaybackState::Playing
                    || isRealtimeAnimPlaying());
            bool varListUnchanged = _comboVariable->count() == vnames.size();
            for (int i = 0; varListUnchanged && i < vnames.size(); ++i)
            {
                if (_comboVariable->itemText(i) != vnames.at(i))
                    varListUnchanged = false;
            }
            if (cloudPlaying && varListUnchanged && _cloudParamDirty)
            {
                //面板待生效优先：保持用户选择（列表逐项一致，列表同步与变形表重算
                //均为幂等零效果，S6 v1.2 快路径同款结论，一并跳过）
            }
            else if (cloudPlaying && varListUnchanged)
            {
                //外部写 guidata：静默恢复选中项（不拆建——FR-07① 列表稳定不闪）
                if (vari >= 0 && !oldVar.isEmpty())
                {
                    _comboVariable->blockSignals(true);
                    _comboVariable->setCurrentText(oldVar);
                    _comboVariable->blockSignals(false);
                }
            }
            else
            {
                _comboVariable->blockSignals(true);
                _comboVariable->clear();
                _comboVariable->addItems(vnames);
                // 优先恢复本视口上次的变量；没有历史变量（如新导入文件的视口）则默认选中
                // 首个真实变量（仅选中不自动应用渲染——默认显示按"模型颜色"工具栏当前模式）
                if (vari >= 0 && !oldVar.isEmpty())
                    _comboVariable->setCurrentText(oldVar);
                else if (!vnames.isEmpty())
                    _comboVariable->setCurrentIndex(0);
                _comboVariable->blockSignals(false);
                guidata->_cloudVarNames = vnames;
                //变形变量列表同步：当前帧节点变量且为矢量（分量名白名单或文件
                //isMag 声明，见 filterDeformVariables；首项=文件位移变量，作变形
                //默认；张量/标量/伪变量 SolidColor 不入表）
                {
                    QHash<QString, QStringList> composMap;
                    QHash<QString, int> varTypes;
                    QHash<QString, int> varMags;
                    for (const QString& name : vnames)
                    {
                        if (name == QString("SolidColor"))
                            continue;
                        composMap.insert(name, q3VariableCompos(postName, name));
                        varTypes.insert(name, q3VariableType(postName, name));
                        varMags.insert(name, q3VariableIsMag(postName, name));
                    }
                    guidata->_deformVarNames = detail::filterDeformVariables(vnames, composMap, varTypes, varMags);
                }
            }
        }
        // 手动触发变量选择，避免 addItems/setCurrentIndex 在信号阻塞下未发射 currentIndexChanged，
        // 导致导入后云图未绘制。
        //切帧延迟应用（2026-11-20 需求）：面板帧下拉手选与工况/变量同语义——只记脏不重绘
        //（视口保持旧帧），点"应用渲染"统一整幅生效。豁免两类保持立即应用：实时工具栏切帧
        //（_toolbarFrameGuard，浏览语义）与播放中面板选帧（播放链有待生效自愈/仲裁机制，
        //见上方变量恢复段）
        const bool manualFramePick = (sender() == _comboFrame && !_frameNavGuard);
        auto pickSession = postRend->getPostRender();
        const bool cloudPickPlaying = (pickSession != nullptr
                && pickSession->playbackState() == mxr::PlaybackState::Playing)
            || isRealtimeAnimPlaying();
        const bool deferFramePick = manualFramePick && !_toolbarFrameGuard && !cloudPickPlaying;
        _framePickDeferred = deferFramePick;
        QString selectedVar = _comboVariable->currentText();
        if (!selectedVar.isEmpty())
            slot_chooseVariable(selectedVar);
        _framePickDeferred = false;

        updatePlanishEnabled();

        if (deferFramePick)
        {
            //切帧延迟：置绘制门+记脏（显式置门覆盖级联未跑/变量派发早退边角，同 switchToMaxFrame
            //前置位模式），点"应用渲染"后 drawCloudMap 按当前面板整幅生效并清脏
            _isDrawCloudMap = true;
            markCloudDirty();
        }
        else if (manualFramePick)
            drawCloudMapIfApplied();   //工具栏切帧/播放中面板选帧：已应用才随帧重绘（未应用=保持模型颜色显示；旧版默认变量 SolidColor 时本步天然无云图，退役后需门控等价）
    }

    void mPost3DResultPanel::slot_chooseVariable(const QString& vname)
    {
        _isDrawCloudMap = false;

        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr)
        {
            return;
        }
        //角点数据可用性门（2026-11-21 接入）：结构探测（mxdb 角点变量名集/
        // native element_nodal 场）可勾，变量切换即刷新（程序性撤勾经 toggled
        // 槽清 guidata+标脏）
        refreshCornerDataGate();
        // S5 D14 数据纪元：值数据将变化——已装载帧条目置待重验（绑定/重建时工厂重读新值）
        //P1-1/P6-3 审计修复：身份判别跳过纪元 bump——实时播放每 tick 经 slot_changedFrame→
        //slot_chooseFrame 进入本槽（逐帧切换，变量/分量/层/复数/磨平身份未变），无条件
        //notifyDataChanged 使全帧表纪元逐帧 +1：打穿已装载帧"命中实例零动作复用"（播放
        //逐帧 GL 值重上传+后台 slicing 常开排队），录制让路后的逐帧走查也工厂重读磁盘
        //（P6-3 同根表现）。身份与 _cloudReadIdentityByKey 同源口径（视口|工况|变量|分量|层|复数|磨平）；
        //真实变量/分量/层/复数/磨平/工况切换身份必变，bump 不受影响（chooseCase/Compo/
        //Layer/Complex 各自入口另有无条件 bump 兜底）
        const QString chooseVarIdentity = QStringLiteral("%1|%2|%3|%4|%5|%6|%7")
            .arg(_curViewName, _comboCase->currentText(), vname,
                 _comboComponent->currentText(), _comboLayer->currentText(),
                 _comboComplex->currentText(),
                 _comboSmoothMethod->currentIndex() >= 1 ? QStringLiteral("1") : QStringLiteral("0"));
        if (chooseVarIdentity != _lastChooseVarIdentity)
        {
            _lastChooseVarIdentity = chooseVarIdentity;
            //【播放中延迟应用 2026-11-23】播放会话中推迟到应用链（bumpDataEpochForSelection
            //统口：非播放即 bump 维持既有语义，播放中置旗由 slot_showCloud 消费）
            bumpDataEpochForSelection();
        }
        else if (!chooseVarIdentity.isEmpty())
        {
            // S6 v1.2 播放快速路径：七元组身份与上次完全一致（实时播放每 tick 经
            // slot_chooseFrame 手动派发进入，视口|工况|变量|分量|层|复数|磨平全未变）
            // 时，跳过中段"分量/层列表重建+下拉重填"整段与自由节点分支，直进等价
            // 尾部链（_isDrawCloudMap=true→drawCloudMap→slot_showCloud）。中段每 tick
            // 拆建 _comboComponent/_comboLayer，与 slot_chooseFrame 的变量下拉拆建
            // 同帧叠加，放大真机"播放中切变量点了没反应/选中态闪烁"。读值真正需要
            // 的只是按当前 fi 的重绘链：slot_showCloud 自解析帧号并从各下拉
            // currentText 取参（分量/层/复数/磨平均被身份钉住），跨帧只变 fi。
            // 跳过段在身份未变下均为幂等零效果：列表重填（同项重灌）、自由节点分支
            // （仅由 varType(vname) 决定，与帧无关）、updatePlanishEnabled（计算后弃置）。
            // 守卫：guidata->_cloudVarName==vname（渲染链最近一次实际显示变量，在
            // slot_showCloud/slot_changedFrame 收口写入）——防新数据落地 guidata 未
            // 重建时误入；导入收口 update3DResultPanel 已复位身份缓存，此为双保险。
            // 守卫不过即落入下方完整路径，行为与既有代码一致。
            if (postRend->getViewportName() == _curViewName)
            {
                mPostGUIData* guidataFast = getCVM->getGUIDataByPostRender(postRend);
                if (guidataFast != nullptr
                    && guidataFast->_cloudVarName == vname)
                {
                    _isDrawCloudMap = true;
                    //切帧延迟应用：面板手动选帧（_framePickDeferred）或帧导航守卫级联
                    //（_frameNavGuard）进入本快速路径时只记脏不散绘——帧导航尾部统一收口，
                    //手动选帧点"应用渲染"统一生效；播放 tick 与正常变量重选仍即时绘制
                    if (_framePickDeferred || _frameNavGuard)
                    {
                        markCloudDirty();
                        return;
                    }
                    drawCloudMap();
                    return;
                }
            }
        }
        QString viewName = postRend->getViewportName();
        if (viewName != _curViewName)
        {
            return;
        }
        QString postName = postRend->getPostDataName();

        //获取GUI数据
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        //分量/层的按工况记忆随视口走：先同步本视口的记忆表再查，避免新导入文件
        //沿用工况名相同的旧视口记忆（面板单实例跨模型共用的第二个泄漏点）
        _caseInfos = guidata->_caseInfos;

        QString caseName = _comboCase->currentText();
        PostData::oneCaseInfo* caseInfo = _caseInfos.value(caseName);

        if (caseInfo == nullptr)
        {
            caseInfo = new PostData::oneCaseInfo();
            caseInfo->caseName = caseName;
            caseInfo->varName = vname;
            _caseInfos.insert(caseName, caseInfo);
        }
        else
        {
            if (caseInfo->varName != vname)
            {
                delete caseInfo;
                caseInfo = nullptr;
                caseInfo = new PostData::oneCaseInfo();
                caseInfo->caseName = caseName;
                caseInfo->varName = vname;
                _caseInfos.insert(caseName, caseInfo);
            }
        }

        guidata->_caseInfos = _caseInfos;

        //伪变量SolidColor：无分量/层/复数，不读取结果数据，按部件自身颜色显示
        if (vname == QString("SolidColor"))
        {
            guidata->_cloudCompos.clear();
            guidata->_cloudHaveComplex = false;
            guidata->_cloudHaveLayer = false;
            _comboComponent->blockSignals(true);
            _comboComponent->clear();
            _comboComponent->setDisabled(true);
            _comboLayer->blockSignals(true);
            _comboLayer->clear();
            _comboLayer->setDisabled(true);
            _comboComplex->setDisabled(true);
            //复数组合框重置为初始状态
            _comboComplex->blockSignals(true);
            if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
                _comboComplex->setCurrentText("实部");
            else if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 1)
                _comboComplex->setCurrentText("Real");
            _comboComplex->blockSignals(false);
            _comboComponent->blockSignals(false);
            _comboLayer->blockSignals(false);

            //SolidColor无结果数据，禁用自由节点显示
            guidata->_cloudHaveFreeNode = false;
            MechCommon::mMechGlobalSignals::getInstance()->updateFreeNodeBtnStatus(true);

            updatePlanishEnabled();
            _isDrawCloudMap = true;
            //延迟应用：伪变量切换同样待"应用渲染"生效
            //【播放中延迟应用 2026-11-23】FR-07② 二期"播放中即时应用一次"退役：即时应用
            //与"播放中变量改动待'应用渲染'生效"用户口径冲突。原退役理由（停机回填静默丢
            //待生效选择）已被 §11 待生效保留链覆盖（updateResultInfoGUI 回填保留待生效
            //变量/分量/层/复数+脏标），停机后选择不丢，应用渲染照常生效。
            //【合并解析 2026-11-23】origin/dev_base 79ae78b27 在 FR-07② 块内将 drawCloudMap
            //换 drawCloudMapIfApplied（模型颜色特性配套）——块随本退役整体不取，该函数
            //另有约 10 处调用点不受影响
            markCloudDirty();
            return;
        }

        //获取帧号（根据当前帧显示的帧名称与工况名获取帧号）
        int fi = 0;
        QString fName;
        QString framestr = _comboFrame->currentText();
        if (framestr.contains(":"))
            fName = framestr.split(":").at(0);
        fi = q3FrameNumByCaseAndFrameName(postName, _comboCase->currentText(), fName);
        //获取该变量的分量
        QStringList cnames = q3VariableCompos(postName, vname);
        QString oldcompo = _comboComponent->currentText();

        _comboComponent->blockSignals(true);
        _comboComponent->clear();
        _comboComponent->blockSignals(false);
        if (cnames.size() == 0)
        {
            _comboComponent->setDisabled(true);
            _comboComplex->setDisabled(true);
            guidata->_cloudHaveComplex = false;


            //获取该变量的层
            QStringList lnames = q3VariableLayer(postName, vname);
            lnames.sort();

            QString oldlayer = _comboLayer->currentText();
            _comboLayer->blockSignals(true);
            _comboLayer->clear();
            _comboLayer->blockSignals(false);
            if (lnames.size() == 0)
            {
                _comboLayer->setDisabled(true);
                guidata->_cloudHaveLayer = false;
            }
            else
            {
                _comboLayer->setDisabled(false);
                guidata->_cloudHaveLayer = true;
                _comboLayer->blockSignals(true);
                _comboLayer->addItems(lnames);
                _comboLayer->blockSignals(false);
                guidata->_cloudLayerNames = lnames;
                if (caseInfo->layerName != "")
                {
                    _comboLayer->setCurrentText(caseInfo->layerName);
                }
                else
                {
                    QString temp{};
                    if (isContainStr(lnames, "Max", temp))
                        _comboLayer->setCurrentText(temp);
                }
            }
        }
        else
        {
            _comboComponent->setDisabled(false);
            _comboComponent->blockSignals(true);
            //A1：下拉承显示名（柱/球系 R/T/Z…）；guidata->_cloudCompos 仍存查询名
            QStringList dnames;
            dnames.reserve(cnames.size());
            for (const QString& cn : cnames)
                dnames << componentDisplayText(cn);
            _comboComponent->addItems(dnames);
            _comboComponent->blockSignals(false);
            guidata->_cloudCompos = cnames;

            QString temp{};
            if (caseInfo->compoName != "")
            {
                _comboComponent->setCurrentText(caseInfo->compoName);
                //防止不触发slot_chooseCompo槽函数
                if (caseInfo->compoName == _comboComponent->itemText(0))
                {
                    slot_chooseCompo(caseInfo->compoName);
                }
            }
            else
            {
                if (isContainStr(cnames, "Mag", temp))
                {
                    _comboComponent->setCurrentText(componentDisplayText(temp));
                    bool iscomplex = q3IsVarCompoComplex(postName, vname, temp);
                    //设置控件显隐
                    _comboComplex->setDisabled(!iscomplex);
                    guidata->_cloudHaveComplex = iscomplex;
                    slot_chooseCompo(componentDisplayText(temp));
                }
                else if (isContainStr(cnames, "Mises", temp))
                {
                    _comboComponent->setCurrentText(componentDisplayText(temp));
                    slot_chooseCompo(componentDisplayText(temp));
                }
                else if (isContainStr(cnames, "Pressure", temp))
                {
                    _comboComponent->setCurrentText(componentDisplayText(temp));
                    bool iscomplex = q3IsVarCompoComplex(postName, vname, temp);
                    //设置控件显隐
                    _comboComplex->setDisabled(!iscomplex);
                    guidata->_cloudHaveComplex = iscomplex;
                    slot_chooseCompo(componentDisplayText(temp));
                }
            }

            //获取该变量的层
            QStringList lnames = q3VariableLayer(postName, vname);
            lnames.sort();

            QString oldlayer = _comboLayer->currentText();
            _comboLayer->blockSignals(true);
            _comboLayer->clear();
            _comboLayer->blockSignals(false);
            if (lnames.size() == 0)
            {
                _comboLayer->setDisabled(true);
                guidata->_cloudHaveLayer = false;
            }
            else
            {
                _comboLayer->setDisabled(false);
                guidata->_cloudHaveLayer = true;
                _comboLayer->blockSignals(true);
                _comboLayer->addItems(lnames);
                _comboLayer->blockSignals(false);
                guidata->_cloudLayerNames = lnames;
                if (caseInfo->layerName != "")
                {
                    _comboLayer->setCurrentText(caseInfo->layerName);
                }
                else
                {
                    QString temp{};
                    if (isContainStr(lnames, "Max", temp))
                        _comboLayer->setCurrentText(temp);
                }
            }
        }

        //控制大小控制的是点单元的大小而不是自由节点的大小（逻辑存疑）
        //根据当前帧是否包含自由节点以及当前变量是否为节点变量判断是否禁用自由节点操作按钮
        //bool hasFreeNode = postDB->isHaveFreeNode(fi);
        int varType = q3VariableType(postRend->getPostDataName(), vname);
        if (/*hasFreeNode &&*/ varType == 0)
        {
            guidata->_cloudHaveFreeNode = true;
            MechCommon::mMechGlobalSignals::getInstance()->updateFreeNodeBtnStatus(false);
        }
        else
        {
            guidata->_cloudHaveFreeNode = false;
            MechCommon::mMechGlobalSignals::getInstance()->updateFreeNodeBtnStatus(true);
        }

        updatePlanishEnabled();
        _isDrawCloudMap = true;
        //延迟应用：变量切换待"应用渲染"生效（级联回填仍即时完成）
        //【播放中延迟应用 2026-11-23】FR-07② 二期"播放中即时应用一次"随 SolidColor 出口
        //同批退役（判据/理由同款）：播放中变量改动=纯待生效，点"应用渲染"生效；停机回填
        //按 §11 待生效保留链不丢选择。
        //【合并解析 2026-11-23】origin/dev_base 79ae78b27 的 FR-07② 块（drawCloudMapIfApplied
        //版）同随本退役不取
        markCloudDirty();
    }

    void mPost3DResultPanel::slot_chooseCompo(const QString& cname)
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;
        // S5 D14 数据纪元：值数据将变化——已装载帧条目置待重验（绑定/重建时工厂重读新值）
        //【播放中延迟应用 2026-11-23】统口 bumpDataEpochForSelection（播放会话中置旗推迟到
        //应用链；本槽亦被 slot_chooseVariable 变量切换级联直呼——变量选择期的延迟语义
        //不被分量级联的无条件 bump 击穿）
        bumpDataEpochForSelection();
        QString postName = postRend->getPostDataName();

        //获取GUI数据
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        QString varName = _comboVariable->currentText();
        QString caseName = _comboCase->currentText();

        //找到当前分量对应的工况信息
        PostData::oneCaseInfo* caseInfo = _caseInfos.value(caseName);

        if (caseInfo == nullptr)
        {
            return;
        }
        caseInfo->compoName = _comboComponent->currentText();   //A1：工况记忆存显示名（下拉同域）
        bool iscomplex = q3IsVarCompoComplex(postName, varName, componentQueryText(cname));   //A1：复数判定收查询名
        //设置控件显隐
        if (iscomplex)
        {
            _comboComplex->setDisabled(false);
            guidata->_cloudHaveComplex = true;
        }
        else
        {
            _comboComplex->setDisabled(true);
            guidata->_cloudHaveComplex = false;
        }

        //将复数组合框重置为初始状态（含分量切换后的历史复数恢复；
        //恢复值也在屏蔽区内设置，否则会经 slot_chooseComplex 触发一次多余重绘）
        _comboComplex->blockSignals(true);
        if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
        {
            _comboComplex->setCurrentText("实部");
        }
        else if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 1)
        {
            _comboComplex->setCurrentText("Real");
        }

        if (iscomplex)
        {
            if (caseInfo->complexName != "")
            {
                _comboComplex->setCurrentText(caseInfo->complexName);
            }
            else
            {
                caseInfo->complexName = _comboComplex->currentText();
            }
        }
        else
        {
            caseInfo->complexName = "";
        }
        _comboComplex->blockSignals(false);

        //延迟应用：分量切换待"应用渲染"生效
        markCloudDirty();
    }

    void mPost3DResultPanel::slot_chooseLayer(const QString&)
    {
        QString varName = _comboVariable->currentText();
        QString cName = _comboComponent->currentText();
        QString caseName = _comboCase->currentText();

        //找到当前分量对应的工况信息
        PostData::oneCaseInfo* caseInfo = _caseInfos.value(caseName);

        if (caseInfo == nullptr)
        {
            return;
        }
        caseInfo->layerName = _comboLayer->currentText();

        // S5 D14 数据纪元：值数据将变化——已装载帧条目置待重验（绑定/重建时工厂重读新值）
        //【播放中延迟应用 2026-11-23】统口 bumpDataEpochForSelection（播放会话中置旗，
        //推迟到 slot_showCloud 应用链消费）
        bumpDataEpochForSelection();

        //延迟应用：层切换待"应用渲染"生效
        markCloudDirty();
    }

    void mPost3DResultPanel::slot_chooseComplex(const QString&)
    {
        QString varName = _comboVariable->currentText();
        QString caseName = _comboCase->currentText();

        //找到当前分量对应的工况信息
        PostData::oneCaseInfo* caseInfo = _caseInfos.value(caseName);
        if (caseInfo == nullptr)
        {
            return;
        }

        caseInfo->complexName = _comboComplex->currentText();

        // S5 D14 数据纪元：值数据将变化——已装载帧条目置待重验（绑定/重建时工厂重读新值）
        //【播放中延迟应用 2026-11-23】统口 bumpDataEpochForSelection（播放会话中置旗，
        //推迟到 slot_showCloud 应用链消费）
        bumpDataEpochForSelection();

        //延迟应用：复数切换待"应用渲染"生效
        markCloudDirty();
    }

    void mPost3DResultPanel::slot_chooseRangeType(int index)
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;
        guidata->_rangeIndex = index;

        //上下限编辑/复位启停只随图例范围档（仅手动可改）；模式档不再覆盖启停
        //（模式只决定非手动档的值域计算口径：所有部件/显示部件——2026-11-13 收口，
        //原"所有部件档强制启用"会盖掉图例范围切换的禁用）
        refreshLegendBoundEditState();

        //延迟应用：值域解析/着色在"应用渲染"时由 slot_showCloud 按"模式 × 图例范围"决策表
        //（resolveDisplayRange）统一执行并同步编辑框/guidata/色表；模式下发也在那时做
        _rangeEditPending = true;
        markCloudDirty();
    }

    void mPost3DResultPanel::slot_setPositionVisible(bool isshow)
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        //存储界面信息
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        //获取信号源（V1.3 图例边界行的显隐钮；两行各接本槽）
        MxFunctions::mLegendBoundRow* row = qobject_cast<MxFunctions::mLegendBoundRow*>(sender());
        if (row == _legendMax) {
            // 最值标注开关：只切一侧（最小值/最大值），首次调用会自动建对象
            mxr::MinMaxLabelParams _mm;
            _mm.updateMask = mxr::MinMaxLabelParams::Mask_Max;
            _mm.maxVisible = isshow;
            PostCommon::ensureUpdateSceneObject(postRender.get(), _mm);
            guidata->_cloudShowMaxLine = isshow;
        }
        else if (row == _legendMin) {
            mxr::MinMaxLabelParams _mm;
            _mm.updateMask = mxr::MinMaxLabelParams::Mask_Min;
            _mm.minVisible = isshow;
            PostCommon::ensureUpdateSceneObject(postRender.get(), _mm);
            guidata->_cloudShowMinLine = isshow;
        }
        postRend->updatePaint();
        mMechGlobalSignals::getInstance()->updateResultMenuGUI();
    }

    void mPost3DResultPanel::slot_resetMostValue()
    {
        //获取信号发射者（V1.3 图例边界行的复位钮；两行各接本槽）
        MxFunctions::mLegendBoundRow* row = qobject_cast<MxFunctions::mLegendBoundRow*>(sender());
        if (row == nullptr)
            return;
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr)
            return;

        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;
        if (postRender->frameProxy(postRender->currentFrame()) == nullptr) return;
        mxr::IPostRendQueryDataProxy* query_proxy = dynamic_cast<mxr::IPostRendQueryDataProxy*>(postRender->frameProxy(postRender->currentFrame())->getRendQueryDataProxy());

        float maxval = query_proxy->getOriginalMaxData();
        float minval = query_proxy->getOriginalMinData();
        //值域非法（倒挂/非有限）＝数据未就绪：复位无对象，静默返回不弹打扰
        if (!(maxval >= minval) || !std::isfinite(maxval) || !std::isfinite(minval))
            return;

        //延迟应用：复位只把当前帧原始值域写回编辑框，提交与着色在"应用渲染"时进行
        QLineEdit* edit = (row == _legendMax) ? _legendMax->lineEdit() : _legendMin->lineEdit();
        const float value = (row == _legendMax) ? maxval : minval;
        edit->blockSignals(true);
        edit->setText(MxFunctions::mNumberToString(value, 'f', 12));
        edit->blockSignals(false);
        _rangeEditPending = true;
        markCloudDirty();
    }

    void mPost3DResultPanel::slot_editValueChanged()
    {
        //延迟应用：上下限在"应用渲染"时经 slot_setMostValue 统一提交（手动档锁定值域由此写入 guidata）
        _rangeEditPending = true;
        markCloudDirty();
    }

    void mPost3DResultPanel::slot_discreteCombox(const QString& flag)
    {
        REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderByViewName(_curViewName);
        if (rebuildPostRend == nullptr) return;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(rebuildPostRend);
        if (guidata != nullptr)
        {
            if (flag != "离散")
                guidata->_cloudDiscrete = 0;
            else
                guidata->_cloudDiscrete = 1;
        }
        //延迟应用：离散开关在"应用渲染"时经 applyDiscreteSettings 统一下发
        _discreteEditPending = true;
        markCloudDirty();
    }

    void mPost3DResultPanel::slot_discreteOrder(int order)
    {
        REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderByViewName(_curViewName);
        if (rebuildPostRend == nullptr) return;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(rebuildPostRend);
        if (guidata != nullptr)
            guidata->_cloudDiscreteNum = order;
        //延迟应用：离散阶数在"应用渲染"时经 applyDiscreteSettings 统一下发
        _discreteEditPending = true;
        markCloudDirty();
    }

    void mPost3DResultPanel::slot_discreteTypeComboBox(const QString& text)
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata != nullptr)
        {
            if (text == QString("等比") || text == QString("Equal ratio"))
                guidata->_cloudIsEquivariance = 1;
            else
                guidata->_cloudIsEquivariance = 0;
        }
        //延迟应用：等差/等比在"应用渲染"时经 applyDiscreteSettings 统一下发
        _discreteEditPending = true;
        markCloudDirty();
    }

    void mPost3DResultPanel::slot_showOrHideColorBar()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        guidata->_isColorTableShow = !guidata->_isColorTableShow;
        if (guidata->_isColorTableShow)
        {
            _btnShow->setText("隐藏");
            _btnCustom->setDisabled(false);
            _btnReset->setDisabled(false);

            postRender->getColorTableWindow()->setVisiable(true);
            postRend->updatePaint();
        }
        else
        {
            _btnShow->setText("显示");
            _btnCustom->setDisabled(true);
            _btnReset->setDisabled(true);
            postRender->getColorTableWindow()->setVisiable(false);
            postRend->updatePaint();
        }
    }

    void mPost3DResultPanel::slot_customColorBar()
    {
        //自定义=弹出渲染侧 Edit Legend——与视口内双击图例为同一窗口（PostViewportWidget
        //双击路径同源）：经当前视口 InteractionSystem 的共享编辑器实例，配置直接作用于
        //该视口色带。旧 mCustomColorBar 弹窗停用（成员保留未建）。
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        mxr::ZsEngine_NephogramWindow* colorTable = postRend->getColorTableRender();
        //空白视口（未显示云图，色带无内容）不弹窗——守卫条件同双击路径
        if (colorTable == nullptr || colorTable->GetColorCount() <= 0) return;

        MechPreData::PostViewportWidget* postWidget = getCVM->getPostWidget();
        if (postWidget == nullptr) return;
        mxr::CLegendEditorWidget* editor = postWidget->interaction()->getLegendEditor();
        if (editor == nullptr) return;

        editor->setColorTable(colorTable);
        editor->show();
        editor->raise();
        editor->activateWindow();
    }

    void mPost3DResultPanel::slot_resetColorBar()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;
        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        postRender->getColorTableWindow()->resetPos();
        postRend->updatePaint();
    }

    void mPost3DResultPanel::slot_toggleLightPopup(bool istrue)
    {
        //弹窗被外部销毁（ui-shot 用后即焚）后按需重建
        if (_lightWidget == nullptr && istrue)
            initLightWidget(this);
        if (_lightWidget == nullptr)
            return;
        //入口钮 toggled 驱动（V1.3：面板底部整行入口；弹窗 Qt::Popup 外点/Esc 自动关闭，
        //关闭时经 hide 联动归位入口 checked 态）
        if (!istrue)
        {
            if (_lightWidget->isVisible())
                _lightWidget->close();   //Qt::Popup close 即隐藏
            if (_btnLight != nullptr && _btnLight->isChecked())
            {
                _btnLight->blockSignals(true);
                _btnLight->setChecked(false);
                _btnLight->blockSignals(false);
            }
            return;
        }
        if (_lightWidget->isVisible())
            return;
        //打开前从渲染读回当前光照状态，保证界面显示与渲染一致
        syncLightWidgetFromRender();
        _lightWidget->adjustSize();   //首次 show 前 height() 是 0，必须先算尺寸再定位
        //锚定入口钮右侧、与入口顶对齐（原型 placeAnchoredPopup 口径；右侧越界翻左侧）
        QPoint entryTopRight = _btnLight->mapToGlobal(_btnLight->rect().topRight());
        QPoint pos(entryTopRight.x() + 8, entryTopRight.y());
        QScreen* scr = QGuiApplication::screenAt(pos);
        const QRect avail = (scr ? scr : QGuiApplication::primaryScreen())->availableGeometry();
        if (pos.x() + _lightWidget->width() > avail.right())
            pos.setX(entryTopRight.x() - _btnLight->width() - 8 - _lightWidget->width());
        pos.setX(qBound(avail.left() + 4, pos.x(), qMax(avail.left() + 4, avail.right() - _lightWidget->width() - 4)));
        pos.setY(qBound(avail.top(), pos.y(), qMax(avail.top(), avail.bottom() - _lightWidget->height())));
        _lightWidget->move(pos);
        _lightWidget->show();
        _lightWidget->raise();
        //Qt::Popup 隐藏（外点/Esc/关闭钮）→ 经 eventFilter（Hide）归位入口 checked 态
        _lightWidget->installEventFilter(this);
    }

    void mPost3DResultPanel::syncLightWidgetFromRender()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        //blockSignals：回填控件不得触发 slot 反向写渲染
        _comboLightPos->blockSignals(true);
        _sliderAmbient->blockSignals(true);
        _sliderDiffuse->blockSignals(true);
        _sliderMirror->blockSignals(true);

        //读回渲染真值（引擎侧 REBUILD_PostRend 已补 getLightIsDependentCamera/
        //getLightPosition/getLightParameters 只读通道，shadow 状态与 uniform 下发一致）
        const bool follow = postRend->getLightIsDependentCamera();
        _comboLightPos->setCurrentIndex(follow ? 0 : 1);
        const bool enabled = !follow;
        _lineEditX->setEnabled(enabled);
        _lineEditY->setEnabled(enabled);
        _lineEditZ->setEnabled(enabled);

        const QVector3D pos = postRend->getLightPosition();
        //'g' 10：任意实数显示（整数不带尾零、小数/极小值保留有效位且与校验器兼容）
        _lineEditX->setText(QString::number(pos.x(), 'g', 10));
        _lineEditY->setText(QString::number(pos.y(), 'g', 10));
        _lineEditZ->setText(QString::number(pos.z(), 'g', 10));

        //渲染浮点值 → 滑条档位（与 slot_setLightParameters 的 ÷10 换算互逆；V1.3 三滑杆）
        QVector3D ambient, diffuse, specular;
        float shiness = 0.f;
        postRend->getLightParameters(ambient, diffuse, specular, shiness);
        _sliderAmbient->setValue(qBound(0, qRound(ambient.x() * 10.0f), 10));
        _sliderDiffuse->setValue(qBound(0, qRound(diffuse.x() * 10.0f), 10));
        _sliderMirror->setValue(qBound(0, qRound(specular.x() * 10.0f), 10));

        _comboLightPos->blockSignals(false);
        _sliderAmbient->blockSignals(false);
        _sliderDiffuse->blockSignals(false);
        _sliderMirror->blockSignals(false);

        //guidata 同步为渲染真值，保持视口切换回填路径与本弹窗一致
        guidata->_lightType = follow ? 1 : 2;
        guidata->_lightPos = QStringLiteral("%1,%2,%3").arg(
            QString::number(pos.x(), 'g', 10), QString::number(pos.y(), 'g', 10), QString::number(pos.z(), 'g', 10));
        guidata->_lightAmbient = _sliderAmbient->value();
        guidata->_lightDiffuse = _sliderDiffuse->value();
        guidata->_lightMirror = _sliderMirror->value();
        //（_lightIntensity 无 UI 入口后不再回写，存量值继续作为 shiness 下发）
    }

    void mPost3DResultPanel::slot_setLightIsDependentCamera(const QString& istrue)
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;
        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        if (istrue == "跟随")
            guidata->_lightType = 1;
        else
            guidata->_lightType = 2;

        postRend->setLightIsDependentCamera(istrue == "跟随");
        postRend->updatePaint();

        //V1.3：位置选项 跟随/固定——固定（原"自定义"）才启用 X/Y/Z
        const bool enabled = (istrue == "固定");
        _lineEditX->setEnabled(enabled);
        _lineEditY->setEnabled(enabled);
        _lineEditZ->setEnabled(enabled);
    }

    void mPost3DResultPanel::slot_setLightPosition()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        //获取球心和半径
        const float x = _lineEditX->text().simplified().toFloat();
        const float y = _lineEditY->text().simplified().toFloat();
        const float z = _lineEditZ->text().simplified().toFloat();

        QVector3D position(0, 0, 0);
        position.setX(x);
        position.setY(y);
        position.setZ(z);
        //必须走外层 REBUILD_PostRend 接口：该值经 myPaintEventHandle 每帧
        //下发 u_light.position（内层 REBUILD_PostRender 的同名字段无人消费）
        postRend->setLightPosition(position);
        postRend->updatePaint();

        guidata->_lightPos = QStringLiteral("%1,%2,%3").arg(
            QString::number(x, 'g', 10), QString::number(y, 'g', 10), QString::number(z, 'g', 10));
    }

    void mPost3DResultPanel::slot_setLightParameters(int value)
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;
        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        QVector3D ambient(0, 0, 0), diffuse(0, 0, 0), specular(0, 0, 0);

        int iamb = _sliderAmbient->value();
        int idif = _sliderDiffuse->value();
        int ispe = _sliderMirror->value();
        //V1.3 删强度滑杆：shiness 用 guidata 存量值（无存量时回落 32 旧缺省），渲染行为不变
        float shiness = guidata->_lightIntensity > 0 ? guidata->_lightIntensity : 32.f;
        guidata->_lightAmbient = iamb;
        guidata->_lightDiffuse = idif;
        guidata->_lightMirror = ispe;

        float famb = iamb / 10.0;
        ambient.setX(famb);
        ambient.setY(famb);
        ambient.setZ(famb);
        float fdif = idif / 10.0;
        diffuse.setX(fdif);
        diffuse.setY(fdif);
        diffuse.setZ(fdif);
        float fspe = ispe / 10.0;
        specular.setX(fspe);
        specular.setY(fspe);
        specular.setZ(fspe);

        postRend->setLightParameters(ambient, diffuse, specular, shiness);
        postRend->updatePaint();

    }


    // FR-08 渐进装载兜底统一入口（补绘挂起集合版，2026-11-16）：原"单连接+后到拆线"
    // 会被下一帧派发拆掉尚未到达的补绘（渐进装载期装载收敛>派发间隔时整遍停在起始
    // 帧），且补绘重入 drawCloudMap 读到冻结下拉值（补的永远是旧帧）。挂起帧集合+
    // 常驻连接：frameReady 命中集合才消费，补绘时临时把下拉指向挂起帧（blockSignals+
    // 恢复冻结显示，FR-08 手动派发 P2-1 同款回写），多帧挂起互不拆线；arm 即重连自愈
    // 换 sender/换视口。slot_showCloud 兜底/路径B 兜底/实时播放快路径三处共用。
    void mPost3DResultPanel::armFrameLoadFallback(int fi, mxr::REBUILD_PostRender* postRender)
    {
        _frameReadyPending.insert(fi);
        if (_frameReadyRedrawConn)
            disconnect(_frameReadyRedrawConn);   // arm 即重连（自愈换 sender/换视口；挂起非空期间补绘链常驻）
        _frameReadyRedrawConn = connect(postRender, &mxr::REBUILD_PostRender::frameReady,
            this, [this](int readyFrame) {
                if (!_frameReadyPending.contains(readyFrame)) return;
                _frameReadyPending.remove(readyFrame);
                // S6：挂起清空=装载收敛完毕，同步解除两条常驻连接
                if (_frameReadyPending.isEmpty())
                {
                    if (_frameReadyRedrawConn)
                    {
                        disconnect(_frameReadyRedrawConn);
                        _frameReadyRedrawConn = {};
                    }
                    if (_frameLoadErrorConn)
                    {
                        disconnect(_frameLoadErrorConn);
                        _frameLoadErrorConn = {};
                    }
                }
                //P6-1 审计修复（兜底重入抑制·第二道）：录制走查独占期吞掉兜底补绘重入——
                //后台装载完成落在录制两步走查之间时不得重绑（成片错帧）；装载本身
                //已完成（帧表常驻），录制尾还原与后续 GUI 切帧正常命中
                if (mPostInfoHub::getInstance()->isRecordingActive())
                    return;
                // 补绘指向挂起帧：slot_showCloud 按 currentText 解析帧号，冻结显示语义
                // 下下拉常态停在旧帧，不临时指向则补的永远是旧帧（渐进装载永不上屏）
                REBUILD_PostRend* pendRend = getCVM->getPostRenderByViewName(_curViewName);
                int pendIndex = -1;
                if (pendRend != nullptr)
                {
                    const QString pendCase = _comboCase->currentText();
                    for (int i = 0; i < _comboFrame->count(); ++i)
                    {
                        const QString pendText = _comboFrame->itemText(i);
                        const QString pendName = pendText.contains(":") ? pendText.split(":").at(0) : pendText;
                        if (q3FrameNumByCaseAndFrameName(pendRend->getPostDataName(), pendCase, pendName) == readyFrame)
                        {
                            pendIndex = i;
                            break;
                        }
                    }
                }
                if (pendIndex < 0)
                    return;   // 下拉无此帧（工况命名差异）：帧已装载常驻，后续派发链可正常命中
                const int frozenIdx = _comboFrame->currentIndex();
                _comboFrame->blockSignals(true);
                _comboFrame->setCurrentIndex(pendIndex);
                drawCloudMapIfApplied();   // 装载完成→补绘云图（同会话同视口，指向挂起帧；云图未应用=保持模型颜色显示）
                _comboFrame->setCurrentIndex(frozenIdx);
                _comboFrame->blockSignals(false);
            });
        // S6 帧装载回归诊断（2026-11-09）：渲染侧切片装载/工厂重读失败经 loadError
        // 上报（门面转发；帧表工厂失败/buildEntry 失败），此前 GUI 零订阅——失败帧
        // 永无 frameReady，用户死等"装载中"无任何原因透出
        if (_frameLoadErrorConn)
            disconnect(_frameLoadErrorConn);
        _frameLoadErrorConn = connect(postRender, &mxr::REBUILD_PostRender::loadError,
            this, [this](int errFrame, const QString& cause) {
                if (!_frameReadyPending.contains(errFrame)) return;
                _frameReadyPending.remove(errFrame);
                if (_frameReadyPending.isEmpty())
                {
                    if (_frameLoadErrorConn)
                    {
                        disconnect(_frameLoadErrorConn);
                        _frameLoadErrorConn = {};
                    }
                    if (_frameReadyRedrawConn)
                    {
                        disconnect(_frameReadyRedrawConn);
                        _frameReadyRedrawConn = {};
                    }
                }
                //墓碑帧静默（2026-11-20）：重新生成同名派生工况时旧帧被 removeDerivedCase
                //墓碑（帧号不回收），帧表陈旧表项按"纪元陈旧重读"路径再请求死帧→工厂
                //frameAlive 拒→loadError——非装载故障，报"切帧重试或重新导入"只会误导
                //用户重导入。判据：派生帧且登记面无条目（引擎物化即登记、墓碑清除登记）
                REBUILD_PostRend* errRend = getCVM->getPostRenderByViewName(_curViewName);
                const QString errPost = (errRend != nullptr) ? errRend->getPostDataName() : QString();
                if (!errPost.isEmpty() && q3IsDerivedFrame(errPost, errFrame)
                    && q3ResultVarNameByFrameID(errPost, errFrame).isEmpty())
                    return;
                mGlobalSignals::getInstance()->outputMessageSig(2,
                    QString("帧 %1 装载失败：%2（切帧重试或重新导入）").arg(errFrame).arg(cause), true);
            });
        postRender->requestFrames(fi, fi);
    }

    // 播放推进轻量镜像（引擎合一 2026-11-16，签名见头文件注释）：全部代理现取零重绘，
    // 手动/全程/逐帧三值域模式口径同动画面板 slot_setCurrentFrame 的 Animation 分支
    void mPost3DResultPanel::mirrorFrameValueDisplay(REBUILD_PostRend* postRend, mxr::REBUILD_PostRender* postRender,
        MechPreData::mPostGUIData* frameGui, int fi)
    {
        mxr::PostFrameDataProxy* tickProxy = postRender->frameProxy(fi);
        mxr::IPostRendQueryDataProxy* query_proxy = tickProxy != nullptr ? dynamic_cast<mxr::IPostRendQueryDataProxy*>(tickProxy->getRendQueryDataProxy()) : nullptr;
        mxr::IPostModelRenderDataProxy* model_query_proxy = tickProxy != nullptr ? dynamic_cast<mxr::IPostModelRenderDataProxy*>(tickProxy->getModelRenderDataProxy()) : nullptr;
        if (query_proxy == nullptr || model_query_proxy == nullptr || frameGui == nullptr)
            return;
        //按决策表取该帧应显示的值域（模式 × 图例范围），取值前先把模式下发给渲染会话
        const QString postName = postRend->getPostDataName();
        const LegendRangeResult range = resolveDisplayRange(postName, frameGui->_cloudVarName,
            frameGui->_cloudCompo, frameGui->_cloudLayerName, frameGui->_cloudComplex,
            query_proxy, model_query_proxy, postRender, frameGui);
        //当前显示的值域写进本帧的查询代理：切面、等值面、最值标注的颜色读它。播放帧
        //不经过整幅重绘链，不写的话它们停在全部件的值域上
        query_proxy->setCurrentMaxData(range.range.second);
        query_proxy->setCurrentMinData(range.range.first);
        //脚标数值取本帧按模式得到的值域：手动、全程档下色标按锁定值域，脚标仍显示
        //本帧的实际最值，两者各司其职。位置由下面的极值 ID 决定，统计口径随模式
        std::pair<float, float> frameRange = { query_proxy->getOriginalMinData(), query_proxy->getOriginalMaxData() };
        if (_comboRangeMode->currentIndex() == 1)
        {
            const std::pair<float, float> visible = model_query_proxy->getPartMinMax();
            if (visible.second >= visible.first && std::isfinite(visible.first) && std::isfinite(visible.second))
                frameRange = visible;
        }
        const mxr::PostNodeOrElement nodeOrElement = query_proxy->getNodeOrElement();
        const std::pair<int, float> maxid = model_query_proxy->getOneTotalMaxID();
        const std::pair<int, float> minid = model_query_proxy->getOneTotalMinID();
        if (nodeOrElement == mxr::PostNodeOrElement::PostElement)
        {
            postRender->getColorTableWindow()->setMaxFootLabel(0, "max: %E", frameRange.second);
            postRender->getColorTableWindow()->setMaxFootLabel(1, "at Elem# %d", maxid.first);
            postRender->getColorTableWindow()->setMinFootLabel(2, "min: %E", frameRange.first);
            postRender->getColorTableWindow()->setMinFootLabel(3, "at Elem# %d", minid.first);
        }
        else
        {
            postRender->getColorTableWindow()->setMaxFootLabel(0, "max: %E", frameRange.second);
            postRender->getColorTableWindow()->setMaxFootLabel(1, "at Node# %d", maxid.first);
            postRender->getColorTableWindow()->setMinFootLabel(2, "min: %E", frameRange.first);
            postRender->getColorTableWindow()->setMinFootLabel(3, "at Node# %d", minid.first);
        }
        {
            //【引擎档逐帧值域条目 2026-11-24（上游动画首轮修复）×决策表取值合并】双掩码一次
            //应用（applyColorLegendInternal 按位分段应用：WindowOnly=按帧号写图例窗数字；
            //ValueRange=实例着色归一化值域@帧号）——首播恒引擎档后的帧不再经 slot_showCloud，
            //条目缺失=该帧切换上屏时着色映射无基准（素模/怪色）。本函数是引擎档每帧必经的
            //轻量镜像，在此按决策表（模式×图例范围）取值落条目：手动/全程=锁定或全帧统一
            //值域（含显示部件口径），逐帧（含回退）=该帧按模式的实际值域
            mxr::ColorLegendParams _lg;
            _lg.updateMask = mxr::ColorLegendParams::Mask_ValueRangeWindowOnly
                | mxr::ColorLegendParams::Mask_ValueRange;
            _lg.targetFrame = fi;
            _lg.valueMin = range.range.first;
            _lg.valueMax = range.range.second;
            PostCommon::ensureUpdateSceneObject(postRender, _lg);   // 本函数形参=裸指针
        }
        //切帧后保持云图设置的点大小（帧实例已就绪方可调用）
        if (postRender->frameProxy(postRender->currentFrame()) != nullptr)
            postRender->setPointSize(frameGui->_pointSize);
        qDebug() << "[FlashDiag]" << QDateTime::currentDateTime().toString("HH:mm:ss.zzz")
                 << "轻刷 fi=" << fi << "rangeMode=" << frameGui->_legendRange
                 << "valid=" << range.valid << "range=[" << range.range.first << "," << range.range.second << "]";
        postRend->updatePaint();
    }

    // 预写未来帧图例值域条目（声明处注释为根因与口径的完整记录）：逐帧模式取该帧
    // 语料实际极值——读数物化（preloadFrameValues/帧生成登记）之后 q3ResultDataByFrameID
    // 即有值，与该帧实例物化同源；语料空=值未就绪，跳过（该帧 bind 后轻刷镜像按
    // 实例代理现值补权威条目，与本函数前移落位互补）
    void mPost3DResultPanel::preloadLegendRangeEntry(REBUILD_PostRend* postRend, mxr::REBUILD_PostRender* postRender,
        MechPreData::mPostGUIData* frameGui, int targetFrame)
    {
        if (postRend == nullptr || postRender == nullptr || frameGui == nullptr || targetFrame <= 0)
            return;
        float minval = 0.f, maxval = 0.f;
        if (frameGui->_legendRange == QString("手动"))
        {
            if (!(frameGui->_cloudMaxValue > frameGui->_cloudMinValue))
                return;   // 锁值无效：不写（同轻刷手动分支口径）
            minval = static_cast<float>(frameGui->_cloudMinValue);
            maxval = static_cast<float>(frameGui->_cloudMaxValue);
        }
        else if (frameGui->_legendRange == QString("全程"))
        {
            QPair<double, double> allRange{};
            auto cloudPanel = mPostInfoHub::getInstance()->cloudResultPanel();
            if (cloudPanel == nullptr
                || !cloudPanel->allFrameRange(postRend->getPostDataName(),
                    frameGui->_cloudVarName, frameGui->_cloudCompo,
                    frameGui->_cloudLayerName, frameGui->_cloudComplex, allRange))
                return;
            minval = static_cast<float>(allRange.first);
            maxval = static_cast<float>(allRange.second);
        }
        else
        {
            //逐帧口径双门：语料登记身份须与已应用身份一致（preload 刚物化/缓存命中
            //两路都满足；读数失败滞留旧变量登记的帧在此拦下，条目留给 bind 后轻刷
            //按实例代理现值补权威值），值在册才取极值
            int probeFlag = 0;   // 域类型出参承载（门只判非空，无下游消费）
            if (q3ResultVarNameByFrameID(postRend->getPostDataName(), targetFrame)
                != expectedResultVarName(frameGui->_cloudVarName, frameGui->_cloudCompo))
                return;
            const QHash<int, double> values = q3ResultDataByFrameID(postRend->getPostDataName(), targetFrame, probeFlag);
            if (values.isEmpty())
                return;   // 值未物化：条目留给 bind 后轻刷（无米不写，防 0/0 污染）
            double vmin = std::numeric_limits<double>::max();
            double vmax = std::numeric_limits<double>::lowest();
            for (const double v : values)
            {
                vmin = qMin(vmin, v);
                vmax = qMax(vmax, v);
            }
            minval = static_cast<float>(vmin);
            maxval = static_cast<float>(vmax);
        }
        // 只写窗条目@targetFrame：窗写（setValueMinMax）落按帧 min/max 后，绘制链
        // SetFrameID→updateValue 即按正确值域生成阶梯值/u_value——首拍原子正确。
        // 哨兵（±FLT_MAX/非有限）由渲染端 setValueMinMax 守卫拦截，此处不再重复判
        mxr::ColorLegendParams _lg;
        _lg.updateMask = mxr::ColorLegendParams::Mask_ValueRangeWindowOnly;
        _lg.targetFrame = targetFrame;
        _lg.valueMin = minval;
        _lg.valueMax = maxval;
        PostCommon::ensureUpdateSceneObject(postRender, _lg);
    }

    void mPost3DResultPanel::slot_showCloud()
    {
        REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderByViewName(_curViewName);
        if (rebuildPostRend == nullptr)
        {
            return;
        }

        auto  postRender = rebuildPostRend->getPostRender();
        if (postRender == nullptr) return;

        QString postName = rebuildPostRend->getPostDataName();

        //获取GUI数据
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(rebuildPostRend);
        if (guidata == nullptr) return;

        //存储工况
        guidata->_cloudCase = _comboCase->currentText();

        //存储帧名称
        guidata->_cloudFrameIndex = _comboFrame->currentIndex();

        //获取帧
        int fi = 1;
        //获取帧号（根据当前帧显示的帧名称与工况名获取帧号）
        QString fName;
        QString framestr = _comboFrame->currentText();
        if (framestr.contains(":"))
            fName = framestr.split(":").at(0);
        fi = q3FrameNumByCaseAndFrameName(postName, guidata->_cloudCase, fName);
        if (fi <= 0)
        {
            // 如果当前面板保留的是旧模型的 case/frame，尝试回到新模型默认第一帧
            QStringList cases = q3AllCaseNames(postName);
            if (!cases.isEmpty())
                guidata->_cloudCase = cases.first();
            QStringList frameNames = q3CaseFrameNames(postName, guidata->_cloudCase);
            if (!frameNames.isEmpty())
            {
                framestr = frameNames.first();
                if (framestr.contains(":"))
                    fName = framestr.split(":").at(0);
                else
                    fName = framestr;
                fi = q3FrameNumByCaseAndFrameName(postName, guidata->_cloudCase, fName);
            }
        }
        if (fi <= 0)
        {
            return;
        }

        bool isNew = false;
        //捕获上一帧号（用于失效单元增量显隐对比），在覆盖 _cloudFrame 之前取值
        int lastFi = guidata->_cloudFrame;
        if (fi != guidata->_cloudFrame)
            isNew = true;
        guidata->_cloudFrame = fi;
        //获取变量
        QString varstr = _comboVariable->currentText();
        guidata->_cloudVarName = varstr;
        //伪变量SolidColor：不读取结果数据，按部件自身颜色显示。
        //2026-11-23 退役（模型颜色工具栏承载基色显示）后正常路径恒 false——
        //守卫保留仅拦存量会话恢复带回的旧 _cloudVarName（legacy 防御；本文件
        //slot_showCloud 主链与快照重放链两处同款）
        const bool isSolidColor = (varstr == QString("SolidColor"));
        //模型颜色显示态（2026-11-23 模型颜色工具栏批）= legacy SolidColor 或 云图
        //未应用（_cloudRenderApplied=false：新导入首显/清除渲染后）。本函数是渲染
        //会话绑模型的唯一入口（attachPostModelDispatch+seekFrame 在此，切帧尾处理
        //slot_changedFrame 假定帧已绑定）——模型颜色态必须走完整绑帧链几何才
        //上屏，仅"不读值/不着云图色"：下列原 isSolidColor 守卫全部改用本判据，
        //着色分派处按 _modelColorMode 下发部件色（替代固定 8 色板）
        const bool plainModelColor = isSolidColor || !guidata->_cloudRenderApplied;
        //角点态（2026-11-21 云图"使用角点数据"）：勾选且值源结构可双层读才生效
        //——探测 qElementNodeCapable 在 PSB 单一来源（mxdb=Stress(N)/Strain(N)
        //名集、native=element_nodal 显式映射场）；门控外再探一次=防变量/帧
        //切换竞态，帧号异常自然 false
        const bool cornerActive = guidata->_useCornerData
            && MIOFile::qElementNodeCapable(postName, fi, varstr);
        //跟踪态（2026-11-21 云图"使用跟踪坐标"）：勾选+自定义直角系才生效
        //——锚点集=对象选择拾取部件（无拾取=空集全模型）；值层按帧 Kabsch
        //刚体拟合覆写随动系（真实位移口径，与显示变形系数无关）
        const bool trackActive = guidata->_useTrackingCoord
            && q3TrackCoordApplicable(guidata->_renderCoordSystem);
        const QList<int> trackNodes = trackActive ? trackAnchorNodeIds(postName) : QList<int>();

        //获取分量
        QString compostr = _comboComponent->currentText();
        //A1：反查文件分量名（柱/球系下拉显示 R/T/Z…）——登记/缓存键/guidata 全用查询名
        compostr = componentQueryText(compostr);
        guidata->_cloudCompo = compostr;
        //获取层
        QString layerstr = _comboLayer->currentText();
        guidata->_cloudLayerName = layerstr;
        //获取复数
        bool isdisp = false;
        QString complexstr;
        if (_comboComplex->isEnabled())
        {
            complexstr = _comboComplex->currentText();

            if (guidata->_cloudComplex != complexstr)
                isdisp = true;
        }
        guidata->_cloudComplex = complexstr;
        //根据是否切换帧获取数据

        // P3：坐标系随选择传入（全局坐标系=Global；值层按登记旋转/柱球逐节点基）
        QString coordinateName = q3BridgeCoordinateName(guidata->_renderCoordSystem);
        QVector<double> userCoord{};

        //显示（X1 件2：文件路径源改 _postInitFiles 名键映射，与 readCloudData 的 setInitFileName 同源）
        QString postPathName = _postInitFiles.value(postName);

        bool needPlanish = _comboSmoothMethod->currentIndex() >= 1 && _comboSmoothMethod->isEnabled();
        guidata->_cloudPlanish = needPlanish;

        // S6 读数缓存命中门（段c，真机重复读 846~936ms/次）：结果数据导入后不可变，
        // 同一（帧，分支|变量|分量|复数|层|磨平）重复切换直接复用 _resultDatas 既有表，
        // 跳过文件重读。命中须过三重门，任一不过照旧走读数分支：
        // ① GUI 读取身份一致（按 postPath|帧 登记，磨平/复数/层/分支未入库名，由身份兜住）；
        // ② 库侧名字登记一致（镜像 addResultValue 登记格式；标量运算 setScalarOperationData
        //    失效名字 mPostDataBase.cpp:778、无名两参 distributeFrameIdAndResult :1661、
        //    电机 partNode 清表 :1961-1964——库侧写路径结构性防假命中）；
        // ③ 类型已登记且数据表非空（新导入/电机 _resultNodeDatas 路径自然失配）。
        // 读数失败路径早退不登记（登记点在四分支汇入后），首读照旧
        const bool _readCacheEligible = !plainModelColor;
        const bool _readBranchMxdbOld = _readCacheEligible;   // X1 件2：新格式为唯一供源（601/602），getDataFlag 恒真
        const QString _readCacheKey = postPathName + QStringLiteral("|") + QString::number(fi);
        const QString _readIdentity = QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8|%9")
            .arg(_readBranchMxdbOld ? QStringLiteral("mxdbold")
                 : QStringLiteral("thread"))
            .arg(varstr, compostr, complexstr, layerstr)
            .arg(needPlanish ? 1 : 0)
            .arg(coordinateName)   // A1：坐标系维度入键（换系重读，防旧值缓存命中）
            .arg(cornerActive ? 1 : 0)   // 角点维度（2026-11-21）：同帧同变量切角点开关必换身份重登记
            .arg(q3TrackScopeSignature(trackActive, trackNodes));   // 跟踪维度（2026-11-21）：切跟踪开关/换拾取部件必换身份（值层随动系口径变）
        bool readCacheHit = false;
        // 缓存门域类型出参承载（门只判值表非空与域类型就绪，出参无下游消费）
        int readGateFlag = -1;
        if (_readCacheEligible
            && _cloudReadIdentityByKey.value(_readCacheKey) == _readIdentity
            && q3FrameResultType(postName, fi) >= 0
            && !q3ResultDataByFrameID(postName, fi, readGateFlag).isEmpty()
            && q3ResultVarNameByFrameID(postName, fi) == expectedResultVarName(varstr, compostr))
        {
            readCacheHit = true;
        }

        //派生工况帧：值在内存值块里，跳过全部文件读分支（派生帧号在结果文件帧表
        //之外，文件读必错）。变量守卫与登记见 guardDerivedFrameVariable——2026-11-25
        //线性叠加/包络全变量物化后一帧多块，帧上有请求的块就补登记放行；没有才
        //提示并保持当前画面（步序列/标量运算仍只有生成变量一块）
        const bool derivedFrame = q3IsDerivedFrame(postName, fi);
        if (derivedFrame && !plainModelColor
            && !guardDerivedFrameVariable(postName, fi, varstr, compostr, layerstr, complexstr,
                _comboComplex->isEnabled(), coordinateName, q3ResultVarNameByFrameID(postName, fi)))
            return;

        // V2 值登记（P4-b 批0 T5）原段已删（2026-11-20 拆分批回归修复）：派生帧
        // 的值选择随物化即刻登记（引擎 appendDerivedValues setResultVariable，
        // 两级 variable/component + varType），本段切换期补登记属引擎登记存在前
        // 的历史兜底——此前它以拼名（q3ResultVarNameByFrameID）+未装载 ValueView
        // 的 -1 覆写两级登记，致 valuesFor 两级匹配断裂（灰/0~0）且 frameResultType
        // 落 -1 → 渲染按单元域（Elem#）。守卫（上方 derivedFrame 分支）读的登记
        // 即引擎登记，纯色路径本就不登记，口径均不变。
        // 纯色不显示值，与文件读路径口径一致：不登记。

        if (!plainModelColor && !readCacheHit && !derivedFrame)
        {
            mIMxdbFile1* mxdbReader = new mIMxdbFile1;
            mxdbReader->setInitFileName(_postInitFiles.value(postName));
            bool readOk = false;
            if (varstr == "ElementNodalForce")
            {
                readOk = mxdbReader->readCloudData(postName, fi, varstr, compostr);
            }
            else
            {
                //磨平/角点/跟踪同走 readCloudData 登记-only 链，各态随登记进值层：
                //磨平（2026-11-25"简单磨平"接回值层）=单元域值平均到节点、帧结果
                //类型报 0；角点态=双层口逐角装载；两者同开时值层按角点态优先
                readOk = mxdbReader->readCloudData(postName, fi, varstr, compostr, layerstr, complexstr, coordinateName, userCoord, false, cornerActive, trackActive, trackNodes, needPlanish);
            }
            delete mxdbReader;
            if (!readOk)
            {
                report3DReadFailure(fi, varstr, compostr, postPathName);
                return;
            }
        }
        // X1 件2：旧格式 mMxdbThread 值读分支随 201/202 断供删（1d-A 既裁；
        // 新格式 mIMxdbFile1 登记读为唯一供源）。

        // S6 读数身份登记（段c）：四分支任一汇入即读数成功（失败路径已早退不登记），
        // 登记供下次同（帧，身份）切换命中
        if (!plainModelColor && !readCacheHit)
            _cloudReadIdentityByKey[_readCacheKey] = _readIdentity;

        // X1 件2：失效单元面分类链（processFailedElements→classifyAndWriteFaces）随
        // db 模型族退役销账（X0 concern 2/4 既裁）；单元级显隐由 V2 渲染编辑口承载。
        //变形变量非默认时按其矢量场覆盖位移哈希（须在建帧代理前：代理创建时物化位移数据）
        applyDeformVariableField(rebuildPostRend, guidata);

        // S5 门面直接替换：三连调残余（createFrameDataProxy/setCurFrameDataProxy/
        // setRendCurrentFrameData）收敛 attachModel——装载工厂随绑定注入，GUI 不再
        // 手造代理入壳
        // S6 归属优化（段a）：本地探针代理整段省略——createFrameDataProxy 每次全量
        // 构造 FrameDataProxy（4 子代理；PostModelRenderDataProxy ctor 即 buildIndex/
        // updateAABB/calcModelAABB/calculateEdgeLine，REBUILD_DataProxy.cpp:37-50），
        // 真机 2.3~2.5s/次，且构造产物仅余"帧可读性前置守卫"一职（下游统一现取
        // hosted=frameProxy(fi)，D9 现取契约），探针本体从未析构=每次全量代理泄漏。
        // 工厂空判条件（REBUILD_FrameDataProxy.cpp:88 !db||!getModelDataByFrameID）
        // 在 GUI 侧以同库同帧查询等价替代（同表同判，语义等价）
        const bool frameReadable = q3FrameModelReady(postName, fi);
        if (!frameReadable)
        {
            // S6 帧装载回归诊断（2026-11-09）：此处原为静默 return——帧模型数据未在
            // 导入期进入 modeldb（_modelDatabase 无该帧）时用户只见空白无任何解释。
            // 帧装载是导入期一次性完成的（appendModelData 全帧注册，见
            // MxdbDataBuilder.cpp:212/:722），切帧链不做按需装载；此处为 null 即导入丢帧
            mGlobalSignals::getInstance()->outputMessageSig(2,
                QString("帧 %1 模型数据未装载（导入期读取失败或被跳过），请重新导入并查看调试日志").arg(fi), true);
            return;
        }
        MIOFile::attachPostModelDispatch(*postRender, postName, rebuildPostRend->getViewportName());   // T8：开关分派（v2→attachBridgeModel/缺省 old）
        // S5 D14 数据纪元：变量/分量/工况切换处理已 notifyDataChanged()——绑定/重建时
        // 惰性重读新值（revalidateIfStale），本函数无需感知变量切换
        // S5 首绑/同帧重绘必须显式绑定：emit=true 绕过同帧去重——异步装载完成后的重入
        // seek(fi) 会命中"同帧&&就绪→零动作"分支跳过 bind，实例保持隐藏=模型不显示；
        // 同帧变量切换也依赖此路径触发纪元重验（bind→revalidateIfStale 工厂重读新值）
        //【播放中延迟应用 2026-11-23】播放会话中延迟的值身份纪元 bump 在此消费
        //（slot_changedFrame 同款对偶点）——"应用渲染"/整幅重绘在播放中顺带应用待生效
        //变量/分量/层/复数由此成立
        consumePendingDataEpochBump(postRender.get());
        bool seekOk = postRender->seekFrame(fi, mxr::FrameChangeSource::UserSeek, true);
        // 补推离散数（色表分几档）。v2 模式下 attach 会重建渲染会话，离散数
        // 不跟着传过去，新会话里它是 0，云图会整个变成纯蓝（2026-11-13 查实）。
        // guidata 里存着用户设置的档数，重建后补推一次。旧直调 setDisperedOrder
        // 已随团队矢量图值域批从渲染门面退役（收编进 ColorLegend 掩码段），这里
        // 改写 Mask_DispersedOrder 一段，只补档数、不动离散开关/等差的其它状态。
        {
            mxr::ColorLegendParams _lg;
            _lg.updateMask = mxr::ColorLegendParams::Mask_DispersedOrder;
            _lg.dispersedOrder = guidata->_cloudDiscreteNum;
            PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
        }
        // S5 F8 契约：托管代理一次性现取（换帧/重装载后须重取）；未装载帧兜底（Q10：
        // 保持上一帧画面+提示，不崩）。渐进装载为后台分片——frameReady(fi) 单发重入
        // drawCloudMap 完成补绘（防多次守护返回叠加连接）
        // 渲染侧契约（bind 未就绪路由，见渲染线 D16 修复）：seekFrame false 语义=目标帧未绑定
        // （未登记/未就绪/纪元陈旧）；收敛唯一通道=frameReady 单发重入；渲染侧承诺 tick 重建完成后必发 frameReady。
        // 兜底门=seekFrame 返回值（frameProxy(fi) 对纪元陈旧/ProxyOnly 恒非空，不能作门）；
        // hosted 以目标帧 fi 键现取供下游 query_proxy/model_proxy 消费（勿回改 currentFrame()）
        // 渲染侧已修复 tick 纪元跳过缺口（2026-11-05 install），异步链为唯一收敛通道；
        // 勿 reintroduce 同步重建捷径（D16 同族内联重建风险）
        mxr::PostFrameDataProxy* hosted = postRender->frameProxy(fi);
        //【用户缺陷修复轮三·切线性丢着色 2026-11-20】纪元陈旧同步重验重试：面板变量选择=
        //延迟应用语义，slot_chooseVariable 在选择时已 notifyDataChanged() bump 数据纪元
        //（:4868 一带，身份变更判定），延迟应用落到本链（浮层参数化承载先应用/应用渲染/
        //整幅重绘）时 bind 恒命中纪元墙（mPostFrameTable::bind buildEpoch!=_dataEpoch→
        //false+后台排队，渲染库 :182-194）→本函数早退进异步兜底，着色尾段（值域写入/
        //UpdateVariableValue/ShowNodeColor|ShowElementColor）整段未执行——复现：设变量→
        //浮层切线性→点播放，画面回退旧变量且着色丢失（模型自身色兜底显示）。修法=帧已
        //登记（hosted 非空）时先走门面 reloadFrame 同步重验（头文件 :156-159 变量切换
        //路径专口：工厂重读→替换代理+实例同步重建+纪元对齐，GateGuard 结构化路径，非
        //D16 禁令的 GUI 内联重建捷径），重试 seekFrame 绑定成功则着色尾段随本函数同步
        //完成（参数化懒生成/起播即按新变量绑定帧插值）；仍失败（工厂读数失败/未绑定）
        //保持下方既有异步兜底不动（帧未登记 hosted==nullptr 不进本分支，纯渐进装载语义
        //不变）。重读成功路径不置挂起集合（instanceReady 已由重验链单发，无补绘需求）
        if (!seekOk && hosted != nullptr && postRender->reloadFrame(fi))
        {
            seekOk = postRender->seekFrame(fi, mxr::FrameChangeSource::UserSeek, true);
            hosted = postRender->frameProxy(fi);   // 重读后持代理方需重取（reloadFrame 契约）
        }
        if (!seekOk || hosted == nullptr)
        {
            // 渐进装载兜底：挂起集合+常驻连接补绘统一入口（FR-08，2026-11-16 收敛至
            // armFrameLoadFallback——frameReady 命中挂起帧才补绘，临时指向挂起帧再恢复冻结显示）
            armFrameLoadFallback(fi, postRender.get());
            return;
        }
        mxr::IPostRendQueryDataProxy* query_proxy = dynamic_cast<mxr::IPostRendQueryDataProxy*>(hosted->getRendQueryDataProxy());
        if (query_proxy != nullptr)
        {
            // P4-b 活跃组 T2b 换源：墙注册表改吃 q.rigidWalls()（终点位恒空
            // 复刻旧链生产行为，件内注记）；q 空回落旧 db 注册表直挂
            q3AppendRigidWallDatas(postName, query_proxy);
        }
        // B1b(R18-2①) 刚体墙替代重放（R22-H1 恢复）：append 数据错过实例构建期
        // ImportOperate，改走 GUI 可达替代入口 ReplaceOnePartOperate 逐墙重建
        // partRender（幂等覆盖；渲染库修复落地后改回单发
        // UpdateAllRigidWallOperate(ImportOperate)，移交依赖不变）
        {
            std::set<QString> appendedWallNames;
            for (const QString& wallName : q3RigidWallNames(postName))
                appendedWallNames.insert(wallName);
            if (!appendedWallNames.empty())
                // S5 G5（D9 载体）：RigidWall=登记型——寻/登台账 id 后 updateObject
                // ReplaceOnePartOperate 逐墙重建（query_proxy 现读已含 append 数据）
                PostCommon::updateRigidWallOperate(postRender.get(), (int)mxr::ReplaceOnePartOperate,
                    appendedWallNames);
        }

        //显示自由节点
        // X1 件2：db 侧自由节点表随库族退役（V2 无自由节点数据口=渲染侧操作
        // 按现状恒空，known-diff 登记）；渲染操作保留维持面板开关链完整。
        if (guidata->_cloudShowFreeNode && !guidata->_cloudDeleteFreeNode)
        {
            postRender->updateAllModelOperate(ShowFreeNode);
        }
        else if (!guidata->_cloudShowFreeNode)
        {
            postRender->updateAllModelOperate(ClearFreeNode);
        }
        else if (guidata->_cloudDeleteFreeNode)
        {
            postRender->updateAllModelOperate(ClearFreeNode);
        }

        //数据读取完成,渲染窗口可接入变量数据
        mxr::IPostModelRenderDataProxy* model_proxy = dynamic_cast<mxr::IPostModelRenderDataProxy*>(hosted->getModelRenderDataProxy());
        if (model_proxy != nullptr)
        {
            model_proxy->updateValue();
        }

        //必须在 setRendCurrentFrameData 与 updateValue 之后调用：
        //applyPostDeformation 内部会经 setMinMaxData->getMinMaxLocation 走 _oneFrameRender 上的旧代理取最值位置，
        //若早于二者执行，旧代理的 _part_min_max（上一变量的节点/单元ID）会与已切换的帧结果类型错配，导致 getVertexs 中 map::at 越界崩溃
        {
            applyPostDeformation(rebuildPostRend, guidata);
            }
        //FR-13 未变形武装期重断言：applyPostDeformation 每次重绘按既定系数覆盖渲染态，
        //未变形档须紧随其后重写置零（非武装态=一次指针比较零动作，重绘链零回归）
        reassertRealtimeUndeformedShape(rebuildPostRend);

        //向量图跟随重绘：按 guidata 记录参数重读当前帧矢量场并重建（未应用/读场失败不动作；
        //变形已应用保证箭头基点在变形后模型上）
        refreshVectorPlotIfActive(rebuildPostRend, guidata);

        //截面剖切跟随重绘：按 guidata 记录参数重提交（封盖截面按当前变量结果着色重切；
        //须在变形应用与色表值域更新前后的时序无敏感——重提交自身即时读当前状态）
        refreshSectionCutIfActive(rebuildPostRend, guidata);

        {
            // 只刷新图例窗数字（本函数无实例值域伴生写入）；具名映射与现状
            // (maxval,minval) 形参序状态等价（窗内 std::min/max 归一）
            mxr::ColorLegendParams _lg;
            _lg.updateMask = mxr::ColorLegendParams::Mask_ValueRangeWindowOnly;
            _lg.targetFrame = hosted->getFrameID();
            _lg.valueMin = query_proxy->getCurrentMinData();
            _lg.valueMax = query_proxy->getCurrentMaxData();
            PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
            }
        {
            postRender->updateAllModelOperate(UpdateVariableValue);
            }
        {
            postRender->updateAllModelOperate(UpdateMinMax);
            }


        if (plainModelColor)
        {
            //模型颜色显示态：不显示云图，按工具栏"模型颜色"当前模式着色——帧已在
            //上方 seekFrame 绑定，此处下发覆盖表（空=按部件回落缺省色板；按材料/
            //按属性=分桶色+无归属置灰）即时扇出到在册代理并重传部件色纹理
            mPostDisplayMenuFunction::getInstance()->applyModelColorMode(
                rebuildPostRend, postRender.get(), guidata);
        }
        else
        {
            const auto frame_type = q3FrameResultType(postName, fi); // 值的类型
            if (frame_type == 0) //节点
            {
                postRender->updateAllModelOperate(ShowNodeColor);
            }
            else if (frame_type == 1) //单元
            {
                postRender->updateAllModelOperate(ShowElementColor);
                    }
            else if (frame_type == 2) //共节点角点（云图"使用角点数据"，2026-11-21）：逐角槽位着色走单元值纹理路径
            {
                postRender->updateAllModelOperate(ShowElementColor);
            }
        }

        // R5 导入首显补偿：导入收尾两处 FitView 因帧实例未就绪早退时置位的挂起旗标，
        // 在首个就绪重入此处消费（此刻 AABB 有效，相机真正适配模型）；只补首次
        // 装载——旗标复位后切帧不再动相机。早退分支（frameReady 重入前）不清旗标
        if (guidata->_pendingFitView)
        {
            guidata->_pendingFitView = false;
            rebuildPostRend->FitView();
        }

        if (plainModelColor)
        {
            //隐藏色标（部件色已由上方 applyModelColorMode 下发重传，此处的
            //ColorAllPartOperate 随之冗余故移除——apply 内部已含重传+ShowSolidColor）
            postRender->getColorTableWindow()->setVisiable(false);
        }
        else
        {
            postRender->getColorTableWindow()->setVisiable(true);
        }
        // 部件隐藏集换源（2026-11-19）：旧源 CVM _modelPartHides 为死账本（全仓
        // 无写入者，恒空=此处实际在写"全显"，隐藏部件被抹掉）；渲染会话
        // rendStatus 权威集才是唯一真相（树显隐操作维护、新帧 ImportOperate 重放）
        std::set<int> hideParts = postRender->hiddenParts();
        auto id_all = query_proxy->getAllPartID();

        if (auto* stateEditor = query_proxy->partStateEditor())
        {
            stateEditor->setVisibleParts(id_all);
            stateEditor->setInvisibleParts(hideParts);
        }
        // X1 件2：db 侧 setMeshPartVisual 镜像随库族退役删（部件显隐由
        // partStateEditor/setPostSomePartVisual 渲染与 GUI 双侧承载）。
        getCVM->updateAllPostView();

        //【极值显示冻结（cloud-panel-frame-sync 二期追加，FR-07 边界扩展）】播放中（任一
        //动源：会话 playbackState()==Playing 或浮层 isRealtimeAnimPlaying()，与 FR-09 旁听
        //守卫同口径）冻结本面板两处极值显示回写——图例范围上/下限编辑框与信息分组
        //"默认最大值/默认最小值"标签停驻旧值；值域计算与渲染驱动（setCurrentMaxData/
        //setValueMinMax/setMinMaxData 等）与 guidata 真值写入照常（3D 视口图例色标逐帧
        //照常变化，guidata 为停机同步 FR-09 的数据源）；停机经停机同步链 updateResultInfoGUI
        //一次性回填停机真值（解除冻结）
        const bool frozenExtremes = (postRender->playbackState() == mxr::PlaybackState::Playing)
            || isRealtimeAnimPlaying();
        //【FlashDiag·临时排查】首播闪色取证
        qDebug() << "[FlashDiag]" << QDateTime::currentDateTime().toString("HH:mm:ss.zzz")
                 << "showCloud尾段 fi=" << fi << "var=" << varstr << "plain=" << plainModelColor
                 << "frozen=" << frozenExtremes << "rangeModeIndex=" << _comboRangeMode->currentIndex();
        //SolidColor无结果数据，跳过范围计算与色标数值更新
        if (!plainModelColor)
        {
            //按决策表取值域（模式 × 图例范围：手动 → 全程 → 按模式取当前帧值域），取值前
            //先把模式下发给渲染会话。写入序列沿用原两分支：来源是"当前帧显示部件"时
            //多写一笔默认值域，其余只写图例窗数字
            const LegendRangeResult range = resolveDisplayRange(postName, varstr, compostr,
                layerstr, complexstr, query_proxy, model_proxy, postRender.get(), guidata);
            float minval = range.range.first;
            float maxval = range.range.second;

            _legendMax->lineEdit()->blockSignals(true);
            _legendMin->lineEdit()->blockSignals(true);
            if (!frozenExtremes)	//【极值显示冻结（cloud-panel-frame-sync 二期追加）】播放中跳过回写：面板停驻旧值，值域计算/渲染驱动照常
            {
                _legendMax->lineEdit()->setText(MxFunctions::mNumberToString(maxval, 'f', 12));
                _legendMin->lineEdit()->setText(MxFunctions::mNumberToString(minval, 'f', 12));
            }
            _legendMax->lineEdit()->blockSignals(false);
            _legendMin->lineEdit()->blockSignals(false);
            query_proxy->setCurrentMaxData(maxval);
            query_proxy->setCurrentMinData(minval);
            {
                mxr::ColorLegendParams _lg;
                _lg.updateMask = mxr::ColorLegendParams::Mask_ValueRangeWindowOnly;   // 只写图例窗显示
                if (range.source == LegendRangeSource::FrameVisibleParts)
                    _lg.updateMask |= mxr::ColorLegendParams::Mask_DefaultRange;   // 该来源沿用原"显示部件"分支的写入
                _lg.valueMin = minval;
                _lg.valueMax = maxval;
                PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
            }
            this->slot_setMostValue(false);
            guidata->_cloudMaxValue = maxval;
            guidata->_cloudMinValue = minval;

            // 设置云图着色值域（内部会联动刷新图例窗数字与刷新链）——旧 setMinMaxData 的等价写入
            qDebug() << "[FlashDiag]" << QDateTime::currentDateTime().toString("HH:mm:ss.zzz")
                     << "showCloud值域写 fi=" << fi << "range=[" << minval << "," << maxval << "]";
            {
                mxr::ColorLegendParams _lg;
                _lg.updateMask = mxr::ColorLegendParams::Mask_ValueRange;
                _lg.valueMin = minval;
                _lg.valueMax = maxval;
                PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
            }

            float maxvalue = query_proxy->getOriginalMaxData();
            float minvalue = query_proxy->getOriginalMinData();
            guidata->_cloudDefualtMax = maxvalue;
            guidata->_cloudDefualtMin = minvalue;
        }

        //信息标签显隐跟随 guidata（内容/字体由注释面板管理；隐藏与复位见 slot_labelHide/Reset）
        if (mxr::mPostFrameText* viewtext = postRender->getPostFrameText())
            viewtext->setTopRightTextVisual(guidata->_cloudInfoLabelVisible);

        ////更新视图文本
        //mPostFrameText* viewtext = postRender->getPostFrameText();
        //if (viewtext != nullptr)
        //{
        //	QString model = modeldb->getName();
        //	QString casetext = modeldb->getFrameCase(fi);
        //	QString framename = modeldb->getFrameNameByFrameNum(fi);
        //	mPostModelData* modeldata = modeldb->getModelData(fi);
        //	QString type,timestr;
        //	if (!modeldata->_frameInfo._isFrequency)
        //	{
        //		type = "Time";
        //		double time = modeldb->getFrameTime(fi);
        //		timestr = MxFunctions::mNumberToString(time, 'E', 6);
        //	}
        //	else
        //	{
        //		type = "Frequency";
        //		double fre = modeldata->_frameInfo._frequency._modalFreq;
        //		timestr = MxFunctions::mNumberToString(fre, 'E', 6);
        //	}

        //	viewtext->setTopRightText(1, QString("Model:%1 Case:%2")
        //		.arg(model).arg(casetext));
        //	viewtext->setTopRightText(2, QString("Frame:%3 %4:%5")
        //		.arg(framename).arg(type).arg(timestr));
        //	postRender->update();
        //}

        //色表标题统一出口（云图/向量图仲裁见 applyColorTableTitle）
        applyColorTableTitle(postRender.get(), guidata);
        //桥梁杆实体化显示
        if (guidata->_cloudShowSBR)
            postRender->updateAllModelOperate(ShowBeamShellVolume);
        else
            postRender->updateAllModelOperate(ClearBeamShellVolume);

        //设置显示模式
        setShowMode();

        //设置点大小
        postRender->setPointSize(guidata->_pointSize);

        if (isNew && !frozenExtremes)	//【极值显示冻结】播放中跳过"默认最大值/默认最小值"标签回写（停机经停机同步链 updateResultInfoGUI 回填真值）
        {
            //更新信息显示
            this->updateInformation();
        }

        //获取颜色表指针
        const auto& ptColorTable = postRender->getColorTableWindow();
        //获取颜色条对应颜色
        _defaultColors.clear();
        unsigned char* colorTable = ptColorTable->GetColorData();
        const int colorTableRow = ptColorTable->GetColorCount() * 3;
        if (colorTable != nullptr && colorTableRow > 0)//【卡顿修复】空缓冲防御：图例数据未就绪时跳过取色（曾致空表 AV）
        for (int i = colorTableRow - 1; i > 0; i = i - 3)
        {
            //填充自定义颜色条颜色数据
            QColor color;
            color.setRed(colorTable[i - 2]);
            color.setGreen(colorTable[i - 1]);
            color.setBlue(colorTable[i]);
            _defaultColors.push_back(color);
        }
        //获取颜色条对应数值表
        _defaultValues.clear();
        std::vector<float> valueTable = ptColorTable->GetValue();
        for (int i = 0; i < valueTable.size(); i++)
        {
            QString value = MxFunctions::mNumberToString(valueTable.at(i), 'e', 3);
            _defaultValues.push_back(value);
        }
        guidata->_defaultColors = _defaultColors;
        guidata->_defaultValues = _defaultValues;

        MechCommon::mMechGlobalSignals::getInstance()->updateResultMenuGUI();

        // 通知标注面板等跟随云图当前帧刷新
        MechCommon::mMechGlobalSignals::getInstance()->postCloudFrameChanged(guidata->_cloudFrame);

        //云图重绘完成（携带视口名：等值面面板据此按存储阈值随新帧自动重提取，
        //HyperView 语义——仅重绘本面板绑定视口时联动）
        //整幅重绘成功=当前面板 UI 已全部应用（含顺带应用的待生效参数），清"待应用"提示
        setCloudDirty(false);
        emit cloudRedrawnSig(_curViewName);
    }

    void mPost3DResultPanel::slot_setMostValue(bool flag)
    {
        //获取最大值
        double maxval = _legendMax->lineEdit()->text().trimmed().toFloat();
        double minval = _legendMin->lineEdit()->text().trimmed().toFloat();
        if (minval == FLT_MAX)
        {
            maxval = 0.0f;
            minval = 0.0f;
        }
        //非有限值（哨兵/±inf 文本化回读）按无数据处理，不参与上下限比较
        if (!std::isfinite(maxval) || !std::isfinite(minval))
        {
            maxval = 0.0;
            minval = 0.0;
        }
        if (maxval < minval) {
            mGlobalSignals::getInstance()->outputMessageSig(2, QString("最大值不能小于最小值！"), true);
            return;
        }

        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        //存储界面信息
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr)
            return;
        mxr::IPostRendQueryDataProxy* query_proxy1 = dynamic_cast<mxr::IPostRendQueryDataProxy*>(postRender->frameProxy(postRender->currentFrame())->getRendQueryDataProxy());
        if (query_proxy1 == nullptr)
            return;
        if (flag)
        {
            query_proxy1->setCurrentMaxData(maxval);
            query_proxy1->setCurrentMinData(minval);
            // 设置云图着色值域并刷新图例窗数字（分两笔提交，顺序按现状）；具名映射与
            // 现状 (maxval,minval) 窗形参序状态等价（窗内 std::min/max 归一）
            {
                mxr::ColorLegendParams _lg;
                _lg.updateMask = mxr::ColorLegendParams::Mask_ValueRange;
                _lg.valueMin = minval;
                _lg.valueMax = maxval;
                PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
            }
            {
                mxr::ColorLegendParams _lg;
                _lg.updateMask = mxr::ColorLegendParams::Mask_ValueRangeWindowOnly;
                _lg.valueMin = minval;
                _lg.valueMax = maxval;
                PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
            }
            if (guidata != nullptr)
            {
                guidata->_cloudMaxValue = maxval;
                guidata->_cloudMinValue = minval;
            }
        }
        QString postname = postRend->getPostDataName();


        //色表标题统一出口（云图/向量图仲裁见 applyColorTableTitle）
        applyColorTableTitle(postRender.get(), guidata);




        mxr::IPostModelRenderDataProxy* model_query_proxy = dynamic_cast<mxr::IPostModelRenderDataProxy*>(postRender->frameProxy(postRender->currentFrame())->getModelRenderDataProxy());
        if (model_query_proxy != nullptr)
        {
            mxr::PostNodeOrElement nodeOrElement = query_proxy1->getNodeOrElement();
            std::pair<int, float> maxid = model_query_proxy->getOneTotalMaxID();
            std::pair<int, float> minid = model_query_proxy->getOneTotalMinID();
            if (nodeOrElement == mxr::PostNodeOrElement::PostElement)
            {
                postRender->getColorTableWindow()->setMaxFootLabel(0, "max: %E", query_proxy1->getCurrentMaxData());
                postRender->getColorTableWindow()->setMaxFootLabel(1, "at Elem# %d", maxid.first);
                postRender->getColorTableWindow()->setMinFootLabel(2, "min: %E", query_proxy1->getCurrentMinData());
                postRender->getColorTableWindow()->setMinFootLabel(3, "at Elem# %d", minid.first);
            }
            else
            {
                postRender->getColorTableWindow()->setMaxFootLabel(0, "max: %E", query_proxy1->getCurrentMaxData());
                postRender->getColorTableWindow()->setMaxFootLabel(1, "at Node# %d", maxid.first);
                postRender->getColorTableWindow()->setMinFootLabel(2, "min: %E", query_proxy1->getCurrentMinData());
                postRender->getColorTableWindow()->setMinFootLabel(3, "at Node# %d", minid.first);
            }
        }
        postRend->updatePaint();
        mMechGlobalSignals::getInstance()->updateResultMenuGUI();
    }

    void mPost3DResultPanel::slot_changeFrame()
    {
        QPushButton* pb = qobject_cast<QPushButton*>(sender());
        if (pb == nullptr) return;

        REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderByViewName(_curViewName);
        if (rebuildPostRend == nullptr) return;

        auto  postRender = rebuildPostRend->getPostRender();
        if (postRender == nullptr) return;

        QString postName = rebuildPostRend->getPostDataName();

        //全局帧号导航（2026-11-20 修崩溃）：原实现把全局帧号当工况内序号索引帧名表
        //（frameNameList[帧号±1-1]），单工况帧号==序号时成立；派生工况（全局号
        //7..10、工况内仅 4 帧）或多工况全局号≠序号即越界崩溃（真机：派生帧 7 点
        //下一帧取 [7]）。改为：排序后的全局帧号表内按位置导航（首/末帧取端点、
        //到端点保持当前帧），目标帧号反查工况名与帧名（帧名表逐条经
        //q3FrameNumByCaseAndFrameName 对号——不引入帧号==位置假设），提交走原
        //_frameNavGuard 收尾（跨工况语义保持）。
        QList<int> frameList = q3FrameIds(postName);
        if (frameList.size() == 0) return;
        std::sort(frameList.begin(), frameList.end());

        QString currentFrame;
        QString currentCase;

        const QString curC = _comboCase->currentText();
        const QString curF = _comboFrame->currentText();
        QString curFrameName = curF;
        if (curF.contains(":"))
            curFrameName = curF.split(":").at(0);
        const int curNum = q3FrameNumByCaseAndFrameName(postName, curC, curFrameName);
        const int pos = (curNum > 0) ? frameList.indexOf(curNum) : -1;
        if (pos < 0) return;   //当前帧号解析失败/不在全帧表：保持现状（无可靠的导航基准）

        int targetPos = pos;
        if (pb == _btnFirstFrame)
            targetPos = 0;
        else if (pb == _btnPreFrame)
            targetPos = qMax(pos - 1, 0);
        else if (pb == _btnNextFrame)
            targetPos = qMin(pos + 1, frameList.size() - 1);
        else if (pb == _btnLastFrame)
            targetPos = frameList.size() - 1;
        const int target = frameList[targetPos];
        if (target == curNum) return;   //已在端点：保持当前帧（原分支同义，且免无谓重绘）

        currentCase = q3CaseNameByFrameNum(postName, target);
        if (currentCase.isEmpty()) return;
        const QStringList frameNameList = q3CaseFrameNames(postName, currentCase);
        for (const QString& fn : frameNameList)
        {
            QString nm = fn;
            if (fn.contains(":"))
                nm = fn.split(":").at(0);
            if (q3FrameNumByCaseAndFrameName(postName, currentCase, nm) == target)
            {
                currentFrame = fn;
                break;
            }
        }
        if (currentFrame.isEmpty()) return;

        //帧导航=延迟应用（2026-11-20 需求，与帧下拉同语义）：守卫期间级联（工况/帧/变量
        //回填）只记脏不散绘（slot_chooseVariable 快速路径同被 _frameNavGuard 抑制），非播放
        //态此处统一置门+记脏，点"应用渲染"统一生效；播放中维持立即整幅重绘（现状）。
        //显式置门覆盖跨工况 setCurrentText 同文本不发射信号、级联未跑的边角
        _frameNavGuard = true;
        _comboCase->setCurrentText(currentCase);
        _comboFrame->setCurrentText(currentFrame);
        _frameNavGuard = false;
        auto navSession = rebuildPostRend->getPostRender();
        const bool navPlaying = (navSession != nullptr
                && navSession->playbackState() == mxr::PlaybackState::Playing)
            || isRealtimeAnimPlaying();
        if (navPlaying)
        {
            drawCloudMapIfApplied();   //云图未应用时保持模型颜色显示
        }
        else
        {
            _isDrawCloudMap = true;
            markCloudDirty();
        }
    }


    //实时动画播放 v1（HyperView 式）：v1.4 起常显工具栏（原按帧数自动显隐随 ADS 退役）。
    //P2-2 审计修复：实时动画播放态对外查询——控件条空/未播放均 false（测量面板
    //Q3-B 门控扩展消费；定义置于 cpp 因头文件仅前向声明控件条类，不完整类型不可解引）。
    //v1.4 常显后控件条与面板同生命周期挂壳复用，播放态查询口径不变
    bool mPost3DResultPanel::isRealtimeAnimPlaying() const
    {
        return _realtimeAnimWidget.data() != nullptr && _realtimeAnimWidget.data()->isPlaying();
    }

    //v1.4 退役说明（原"动画播放"停靠页签的 ADS 落位助手区，04 评审已核实退役清单完备）：
    //kAnimDockName/animDockManager/placeAnimDockBelowViewport 文件局部 namespace、
    //ensureRealtimeAnimDock/hideRealtimeAnimDock 的 dock 包裹/复用/守卫旗逻辑随 ADS
    //形态反转整体退役；老布局 DockingState 残留"动画播放"占位 dock 的清理 defense
    //落在 mDockLayoutManager::restoreLayout 尾部（findDockWidget→removeDockWidget，幂等）

    //实时动画 v1.4 常显（D-08"总是显示"+第 2 轮形态反转）：原 updateRealtimeAnimVisibility
    //"创建/隐藏"语义重写为"挂载+使能管理"语义——工具栏壳进入后处理上下文即挂载并常显；
    //无渲染会话或无结果→停播+全禁（读数"暂无动画帧"）；单帧→帧形态走带禁/参数化按边界
    //可用（开放问题 7 结论：generateAnimation 参数化分支仅查 boundProxy，帧表旁路）；
    //多帧→帧范围/帧时间轴刷新+禁用解除。原"多帧自动显示/单帧自动隐藏/手动关闭不回弹"
    //整组随 ADS 形态退役。调用点=帧表重建两处动态刷点（slot_chooseCase/updateResultInfoGUI）
    void mPost3DResultPanel::updateRealtimeAnimEnabled()
    {
        ensureRealtimeAnimMounted();
        if (_realtimeAnimWidget == nullptr)
            return;	//壳/provider 未就绪（理论不达）：控件条保持未建，本出口下次重入

        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        auto postRender = (postRend != nullptr) ? postRend->getPostRender() : nullptr;
        const int frameCount = _comboFrame->count();
        if (postRender == nullptr || frameCount <= 0)
        {
            //无结果：先停播放（停机点补刷链经 pausePlayback→slot_realtimePlayToggled
            //!playing 分支照常走）再全禁——工具栏常显不隐藏（D-08：停播+禁用替代原
            //"停播+隐藏"；控件条会话/形态保持，恢复多帧后禁用解除）
            _realtimeAnimWidget->pausePlayback();
            _realtimeAnimWidget->setEnabledContext(0);
            return;
        }

        //FR-13 结果切换退出未变形档：武装会话与当前渲染会话不一致（结果切换/视口重建，
        //QPointer 失效或指向旧会话）→构形会话回"变形后"+清武装——恢复由新会话重绘链
        //按 guidata 权威值自愈（applyPostDeformation 每次重绘重写既定系数）；同会话
        //（切工况刷新帧表）武装保持，未变形观感延续
        if (_undeformedArmedRend != postRend)
        {
            if (_realtimeAnimWidget != nullptr
                && _realtimeAnimWidget->settings().shape == mPostRealtimeAnimWidget::ShapeMode::Undeformed)
                _realtimeAnimWidget->resetShapeToDeformed();
            _undeformedArmedRend.clear();
        }

        //帧范围动态刷新（切工况/切结果帧表变化→控件条刷新，不重建不闪动）+帧时间轴
        //批量下发（FR-09/11/14 真接入数据源：时间档读数/W2 时间域映射/倍率缩放）。
        //【2026-11-23 用户口径回退】模态频率轴读数（§11 的 Hz 直显）退役：时间档读数
        //恒走归一化时间样式（原展示形式），帧元数据频率类型不再改变读数格式
        _realtimeAnimWidget->setFrameCount(frameCount, _comboFrame->currentIndex());
        _realtimeAnimWidget->setEnabledContext(frameCount);
        _realtimeAnimWidget->setFrameTimes(animFrameTimes());
    }

    //帧时间轴批量读取（开放问题 1 结论：mPostDataBase::getFrameTime 真读，1 基帧号）。
    //按帧下拉项名解析帧号对齐（slot_chooseFrame 同款"名称:"前缀解析——排序后下拉序≠
    //帧号序）；帧号解析失败/数据缺帧按 0 记（→全帧<=0 判无帧时间数据）。数十帧量级
    //O(N) 一次直读，随帧表刷新调用（滑条/读数刷新即时，01 非功能 2）
    QVector<double> mPost3DResultPanel::animFrameTimes()
    {
        QVector<double> times;
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr)
            return times;
        const QString postName = postRend->getPostDataName();
        const QString caseName = _comboCase->currentText();
        const int n = _comboFrame->count();
        times.reserve(n);
        for (int i = 0; i < n; ++i)
        {
            const QString itemText = _comboFrame->itemText(i);
            const QString frameName = itemText.contains(":") ? itemText.split(":").at(0) : itemText;
            const int frameNum = q3FrameNumByCaseAndFrameName(postName, caseName, frameName);
            times.append(frameNum > 0 ? q3FrameTime(postName, frameNum) : 0.0);
        }
        return times;
    }

    //【审计 B-02】引擎档镜像/收口三通道按视口门面重绑：断开旧视口实例上的三条 connect
    //（QMetaObject::Connection 簿记，mPostAnimation _frameChangedConns 先例），按给定
    //视口重建。三条 lambda 体均按 _curViewName 现查门面+enginePlayback 门（事件到达时
    //_curViewName 已是本视图，与重绑时点解耦）；门面未就绪（先挂载后加载）=保持断开，
    //后续挂载/切视口重入重试。调用点=挂载出口（ensureRealtimeAnimMounted 尾，每次重入
    //幂等重绑）+switchViewGuard 异名分支（新视口名直传——调用时点 _curViewName 未切）
    //【用户缺陷修复轮·幽灵播放兜底 2026-11-20】三通道门判据统一改经
    //realtimeEngineMirrorGateOpen()：enginePlayback 在账放行原样；旗-会话脱钩态（旗已
    //清而会话真实态在播且浮层播放钮仍呈播放态）重新收养后放行——镜像滑条跟随/停机
    //回写/按钮联动即刻恢复，收养后旗-会话重新配对
    bool mPost3DResultPanel::realtimeEngineMirrorGateOpen()
    {
        if (_realtimeAnimWidget == nullptr) return false;
        if (_realtimeAnimWidget->enginePlayback()) return true;
        REBUILD_PostRend* rend = getCVM->getPostRenderByViewName(_curViewName);
        auto pr = (rend != nullptr) ? rend->getPostRender() : nullptr;
        //幽灵签名=门旗已清+当前视口会话 Playing+播放钮仍呈播放态（按钮态判据排除预生成：
        //预生成在播时浮层播放钮必已同步复位为未按下——B-03 守卫/反向互斥链保证）
        if (pr == nullptr || pr->playbackState() != mxr::PlaybackState::Playing
            || !_realtimeAnimWidget->playButtonChecked()
            || _realtimeAnimWidget->isPlaying())
            return false;
        //isPlaying() 排除项（用户缺陷修复轮二收紧）：混合档自驱表活跃=isPlaying 真——
        //该态会话在播只可能是预生成（结构性排除面），不得收养；幽灵态定时器已停
        //（enterEnginePlayback 承诺）+旗已清=isPlaying 假，收养不受影响
        _realtimeAnimWidget->enterEnginePlayback();
        _realtimeEngineActive = true;
        return true;
    }

    void mPost3DResultPanel::rebindRealtimeEngineMirrorConns(const QString& viewName)
    {
        if (_rtMirrorFrameConn)
        {
            disconnect(_rtMirrorFrameConn);
            _rtMirrorFrameConn = QMetaObject::Connection();
        }
        if (_rtMirrorStepConn)
        {
            disconnect(_rtMirrorStepConn);
            _rtMirrorStepConn = QMetaObject::Connection();
        }
        if (_rtMirrorDirConn)
        {
            disconnect(_rtMirrorDirConn);
            _rtMirrorDirConn = QMetaObject::Connection();
        }
        REBUILD_PostRend* rend = getCVM->getPostRenderByViewName(viewName);
        if (rend == nullptr || rend->getPostRender() == nullptr)
            return;	//门面未就绪：三通道保持断开（挂载/切视口重入重试）
        auto pr = rend->getPostRender();
        //帧通道（引擎合一 2026-11-16 既有 lambda 原样迁移）：PlayAdvance 源过滤+录制互斥
        //+自然停机+值就绪复核+帧锚前推+轻量镜像+面板跟随
        _rtMirrorFrameConn = connect(pr.get(), &mxr::REBUILD_PostRender::frameChanged, this,
            [this](int frame, mxr::FrameChangeSource source)
        {
            if (source != mxr::FrameChangeSource::PlayAdvance) return;
            if (!realtimeEngineMirrorGateOpen()) return;
            REBUILD_PostRend* rend = getCVM->getPostRenderByViewName(_curViewName);
            if (rend == nullptr || rend->getPostRender() == nullptr) return;
            auto pr = rend->getPostRender();
            //录制互斥（引擎态无 tick 闸，录制开始在此拦停）：暂停→toggled(false)→停机补发链
            if (mPostInfoHub::getInstance()->isRecordingActive())
            {
                _realtimeAnimWidget->pausePlayback();
                return;
            }
            //自然停机（非循环播完/删除动画链已停会话）：浮层按钮态复位→停机点补发链照常走
            if (pr->playbackState() != mxr::PlaybackState::Playing)
            {
                _realtimeAnimWidget->pausePlayback();
                return;
            }
            mPostGUIData* gui = getCVM->getGUIDataByPostRender(rend);
            //值就绪复核：帧登记身份 vs 已应用身份（guidata 账面，tick 快路径同源）。
            //【播放中延迟应用 2026-11-23】按已应用口径判读——播放中面板待生效变量/分量
            //不参与就绪复核（旧口径读实时下拉时选择即失配误暂停）。X1 件2：db 值面读点
            //换 q3 元数据双子（q3FrameResultType/q3ResultDataByFrameID，语义同源）
            int readyProbeFlag = 0;   // 域类型出参承载（门只判非空，出参无下游消费）
            const bool dataReady = gui != nullptr
                && gui->_cloudVarName != QString("SolidColor")
                && q3FrameResultType(rend->getPostDataName(), frame) >= 0
                && !q3ResultDataByFrameID(rend->getPostDataName(), frame, readyProbeFlag).isEmpty()
                && q3ResultVarNameByFrameID(rend->getPostDataName(), frame) == expectedResultVarName(gui->_cloudVarName, gui->_cloudCompo);
            if (!dataReady)
            {
                qDebug() << "[FlashDiag]" << QDateTime::currentDateTime().toString("HH:mm:ss.zzz")
                         << "引擎档失配补读 frame=" << frame << "committed=" << gui->_cloudVarName;
                //【应用不暂停+渲染端原子绑定 2026-11-23（用户口径 2026-11-24 确认）】
                //身份失配帧：只做 GUI 读数物化（mxdb→语料登记，preloadFrameValues 单帧
                //同款、按已应用身份），不绑定、不切换、不上屏。可见翻转由渲染端完成
                //更新后才发生：已就绪实例走 refreshFrameValues 直补值（实例保活零重建，
                //渲染线程泵上传）；未就绪实例由会话下一 tick bind 纪元重验后台重建。
                //两条路都是"值与值域随实例一体切换"，消除 GUI 全量链"实例先上屏、值域
                //后写入"的非原子窗口（首播逐帧同步读保持，读完走渲染端数据绑定）
                if (gui != nullptr)
                {
                    preloadFrameValues(frame, frame, nullptr,
                        gui->_cloudVarName, gui->_cloudCompo,
                        gui->_cloudLayerName, gui->_cloudComplex);
                    pr->refreshFrameValues(frame);
                    //【值域条目前移落位 2026-11-24】补读物化后顺手落该帧窗条目——
                    // 该帧后续 bind 上屏首拍即有正确值域（消除 0/0 首拍）
                    preloadLegendRangeEntry(rend, pr.get(), gui, frame);
                }
                return;
            }
            if (gui != nullptr)
                gui->_cloudFrame = frame;   // 真实帧锚前推（同帧幂等判据消费）
            mirrorFrameValueDisplay(rend, pr.get(), gui, frame);
            MechCommon::mMechGlobalSignals::getInstance()->postCloudFrameChanged(frame);
            //【前瞻读·双向 2026-11-24】显示第 N 帧时预读 N±步长两帧（按已应用身份单帧
            //物化，同身份缓存跳过——反方向邻帧=刚显示过的帧，缓存命中零文件 IO）：渲染
            //层不读 mxdb，未物化帧的值只能 GUI 读；双向前瞻覆盖 PingPong 换向拍与 Loop
            //回绕拍的目标帧（目标在反方向），配合渲染端 bind 失败保持原帧原子切换。
            //读数时机仍在播放中逐帧，仅先行一拍
            {
                const int stepSz = qMax(1, static_cast<int>(_realtimeAnimWidget->settings().stepSize));
                const int fwdFi = frame + stepSz;
                const int bwdFi = frame - stepSz;
                if (fwdFi >= 1)
                {
                    preloadFrameValues(fwdFi, fwdFi, nullptr,
                        gui->_cloudVarName, gui->_cloudCompo,
                        gui->_cloudLayerName, gui->_cloudComplex);
                    //【值域条目前移落位 2026-11-24】预读物化后同步预写该帧窗条目——
                    // 先于渲染端 bind 就绪，目标帧切换上屏首拍不再按 0/0 生成阶梯值
                    preloadLegendRangeEntry(rend, pr.get(), gui, fwdFi);
                }
                if (bwdFi >= 1)
                {
                    preloadFrameValues(bwdFi, bwdFi, nullptr,
                        gui->_cloudVarName, gui->_cloudCompo,
                        gui->_cloudLayerName, gui->_cloudComplex);
                    preloadLegendRangeEntry(rend, pr.get(), gui, bwdFi);
                }
            }
        });
        //参数化镜像通道（unify-anim-playback 既有 lambda 原样迁移）：档位域事件物理隔离
        //+录制互斥+自然停机收口+mirrorEngineStep+updatePaint 尾补
        _rtMirrorStepConn = connect(pr.get(), &mxr::REBUILD_PostRender::interpolationAdvanced, this,
            [this](int step, int direction)
        {
            if (_realtimeAnimWidget == nullptr) return;
            if (!realtimeEngineMirrorGateOpen()) return;
            REBUILD_PostRend* stepRend = getCVM->getPostRenderByViewName(_curViewName);
            if (stepRend == nullptr || stepRend->getPostRender() == nullptr) return;
            auto stepPr = stepRend->getPostRender();
            //录制互斥（同帧通道）：暂停→toggled(false)→停机补发链
            if (mPostInfoHub::getInstance()->isRecordingActive())
            {
                _realtimeAnimWidget->pausePlayback();
                return;
            }
            //自然停机（Once 播完/收口链已停会话，同帧通道同构）：浮层按钮态复位→停机点
            //补发链照常走。停机拍先于镜像判停机（单次停机拍滑条停于末档前一档，与帧通道
            //现状等价——评审建议-3 零代码口径）
            if (stepPr->playbackState() != mxr::PlaybackState::Playing)
            {
                _realtimeAnimWidget->pausePlayback();
                return;
            }
            _realtimeAnimWidget->mirrorEngineStep(step, direction);
            stepRend->updatePaint();
        });
        //方向内建换向回流通道（unify-anim-playback 既有 lambda 原样迁移）：PingPong 端点
        //换向基线同步（防 reconfigure 下发过时方向）
        _rtMirrorDirConn = connect(pr.get(), &mxr::REBUILD_PostRender::playbackDirectionChanged, this,
            [this](int direction)
        {
            if (_realtimeAnimWidget == nullptr) return;
            if (!realtimeEngineMirrorGateOpen()) return;
            _realtimeAnimWidget->mirrorEngineDirection(direction);
        });
    }

    //v1.4 挂载出口（原 ensureRealtimeAnimDock 停靠化退役替代）：工具栏壳=mCenterMainWindow
    //::initAnimToolBar 预创建（restoreLayout 前已存在→saveState/restoreState 位置持久化
    //成立，03-技术路线 §2.1 方案 A 核心依据），本面板经 MechCommon::animToolBarProvider
    //取壳回挂内容件（幂等：已挂跳过）。四路信号接线与 v1.2 完全一致（协议不变）；
    //P2-3 帧对齐段（原 v1.3 创建流程迁移，创建一次性执行）；壳 installEventFilter
    //（拖动/脱停→控件条关设置弹窗）
    void mPost3DResultPanel::ensureRealtimeAnimMounted()
    {
        auto barProvider = MechCommon::animToolBarProvider();
        QToolBar* bar = barProvider ? barProvider() : nullptr;
        if (bar == nullptr)
            return;		//壳未就绪（理论不达）：控件条保持未建，本出口下次重入

        if (_realtimeAnimWidget == nullptr)
        {
            //控件条（原型紧凑单行）+四路信号接线（协议不变）；默认帧动画形态、不自动播放
            _realtimeAnimWidget = new mPostRealtimeAnimWidget(_comboFrame->count(),
                _comboFrame->currentIndex());
            connect(_realtimeAnimWidget, &mPostRealtimeAnimWidget::frameIndexChanged,
                this, &mPost3DResultPanel::slot_realtimeFrameChanged);
            //v1.1：播放开关（互斥即时判定）、插值档（参数化形态驱动）、形态切换（渲染侧收尾）
            connect(_realtimeAnimWidget, &mPostRealtimeAnimWidget::playbackToggled,
                this, &mPost3DResultPanel::slot_realtimePlayToggled);
            connect(_realtimeAnimWidget, &mPostRealtimeAnimWidget::interpolationStepChanged,
                this, &mPost3DResultPanel::slot_realtimeInterpolationChanged);
            connect(_realtimeAnimWidget, &mPostRealtimeAnimWidget::modeChanged,
                this, &mPost3DResultPanel::slot_realtimeModeChanged);
            //D-05 升格 FR-13：构形切换渲染收口（未变形=置零武装/变形后=恢复既定系数），
            //与四路信号面板收口同构（信号由控件条发、渲染动作收口在面板）
            connect(_realtimeAnimWidget, &mPostRealtimeAnimWidget::shapeChanged,
                this, &mPost3DResultPanel::slot_realtimeShapeChanged);
            //【FR-05】浮层跳帧桥（cloud-panel-frame-sync）：云图菜单播放中选帧→选帧链
            // seekFrame 已完成画面跳转，此处把新帧对齐到播放载体（浮层基帧）与面板显示，
            //下一 tick 自新帧续播。事件无视口签名——串扰已被 Q-FIX-1"异名切视口=停播放"
            //规则结构性排除（桥活跃期不存在其它视口输入源）；非播放态/非帧形态/O(1)
            //快路径（事件帧==面板当前帧，播放 tick 自身通知零动作）三重过滤。回写走
            //P2-1 同款 blockSignals+setFrameIndex（均不回发信号，无回环）
            connect(MechCommon::mMechGlobalSignals::getInstance(),
                &MechCommon::mMechGlobalSignals::postCloudFrameChanged, this,
                [this](int f)
            {
                if (_realtimeAnimWidget == nullptr) return;
                if (!_realtimeAnimWidget->isPlaying()) return;
                if (_realtimeAnimWidget->mode() != mPostRealtimeAnimWidget::AnimMode::Frame) return;
                REBUILD_PostRend* bridgeRend = getCVM->getPostRenderByViewName(_curViewName);
                if (bridgeRend == nullptr) return;
                //O(1) 快路径：事件帧==面板当前帧（播放 tick 自身通知/同帧重发）零动作
                const QString curText = _comboFrame->currentText();
                const QString curName = curText.contains(":") ? curText.split(":").at(0) : curText;
                if (q3FrameNumByCaseAndFrameName(bridgeRend->getPostDataName(), _comboCase->currentText(), curName) == f)
                    return;
                //P2-1 同款映射回写：遍历帧下拉按"帧名:"前缀解析匹配事件帧；未命中
                //（如工况命名差异）静默跳过保持现状
                for (int i = 0; i < _comboFrame->count(); ++i)
                {
                    const QString bridgeText = _comboFrame->itemText(i);
                    const QString bridgeName = bridgeText.contains(":") ? bridgeText.split(":").at(0) : bridgeText;
                    if (q3FrameNumByCaseAndFrameName(bridgeRend->getPostDataName(), _comboCase->currentText(), bridgeName) == f)
                    {
                        _comboFrame->blockSignals(true);
                        _comboFrame->setCurrentIndex(i);
                        _comboFrame->blockSignals(false);
                        _realtimeAnimWidget->setFrameIndex(i);
                        break;
                    }
                }
            });
            //【引擎合一 2026-11-16+B-02】播放推进镜像/收口三通道（frameChanged 镜像/
        //interpolationAdvanced 镜像/playbackDirectionChanged 回流）已迁出一次性块，改经
        //rebindRealtimeEngineMirrorConns 按当前视口门面建立/重绑（挂载出口尾+切视口双
        //调用点）——原一次性绑死首挂载时点门面实例，多视口/先挂载后加载路径下事件全落
        //旧实例（镜像失随/停机回写失效/幽灵归属）。lambda 体与门语义逐字保留（见助手）
        //【阻塞-2·unify-anim-playback】引擎档滑条按下推进停役/松手恢复：按下=会话 pause
        //（拖动本地预览不被逐 tick 镜像抢写；不经 pausePlayback——不清 _enginePlayback、
        //不复位按钮）；松手=会话恢复（仅 Paused 态回 play——帧模式松手 seek 续播前镜像
        //通道以 Playing 判停机，须先恢复；参数化松手经定位三连 pause 幂等重暂停后定位+
        //续推）。Once 自然停机/互斥收口等真实停机不经本通道（suspended=false 仅滑条松手
        //路径发射，播放钮态由浮层侧校验）。widget 级信号不依赖视口门面——原 consRend
        //门（审计 B-02 四重守卫之一）解除，先挂载后加载路径不再漏接
        connect(_realtimeAnimWidget, &mPostRealtimeAnimWidget::engineAdvanceSuspendRequested,
            this, [this](bool suspended)
        {
            if (_realtimeAnimWidget == nullptr || !_realtimeAnimWidget->enginePlayback()) return;
            REBUILD_PostRend* suspRend = getCVM->getPostRenderByViewName(_curViewName);
            if (suspRend == nullptr || suspRend->getPostRender() == nullptr) return;
            if (suspended)
                suspRend->getPostRender()->pause();
            else if (suspRend->getPostRender()->playbackState() == mxr::PlaybackState::Paused)
                suspRend->getPostRender()->play();
        });
        //【引擎合一】播放中弹窗设置（速度/步长/方向/循环/范围）即时下发会话（FR-12 延伸）
        connect(_realtimeAnimWidget, &mPostRealtimeAnimWidget::engineSettingsChanged,
            this, &mPost3DResultPanel::reconfigureRealtimeEngine);
        bar->installEventFilter(_realtimeAnimWidget.data());	//壳拖动/脱停→关弹窗

            //P2-3 审计修复（v1.3 创建段迁移，保留）：创建前以渲染会话当前帧对齐帧下拉
            //（快照失真防御）——预生成动画走查后画面停在停止时帧而下拉残留旧选择，控件条
            //快照=旧下拉值，首 tick 即把画面拉回旧帧附近。对齐走 blockSignals（画面已在
            //该帧不重绘——切帧全链会重建单帧渲染器丢等值面，同 setCurViewName 注释口径）；
            //blockSignals 取回旧态恢复而非无条件 false：updateResultInfoGUI 调用链上外层
            //已对 _comboFrame blockSignals，提前解除会放行后续写点信号
            REBUILD_PostRend* alignRend = getCVM->getPostRenderByViewName(_curViewName);
            auto alignRender = (alignRend != nullptr) ? alignRend->getPostRender() : nullptr;
            if (alignRender != nullptr)
            {
                const int sessionFrame = alignRender->currentFrame();
                const QString alignPost = alignRend->getPostDataName();
                if (sessionFrame > 0)
                {
                    const QString alignCase = _comboCase->currentText();
                    for (int i = 0; i < _comboFrame->count(); ++i)
                    {
                        const QString alignText = _comboFrame->itemText(i);
                        const QString alignName = alignText.contains(":") ? alignText.split(":").at(0) : alignText;
                        if (q3FrameNumByCaseAndFrameName(alignPost, alignCase, alignName) == sessionFrame)
                        {
                            const bool wasBlocked = _comboFrame->blockSignals(true);
                            _comboFrame->setCurrentIndex(i);
                            _comboFrame->blockSignals(wasBlocked);
                            break;
                        }
                    }
                }
            }
        }
        //回挂壳（幂等：控件条已挂跳过；壳预创建为空，首挂即占位内容件）
        if (_realtimeAnimWidget->parentWidget() != bar)
            _animBarAction = bar->addWidget(_realtimeAnimWidget);
        bar->show();	//后处理上下文常显（前处理隐藏由 slot_viewportContextChanged 驱动）
        //【审计 B-02】镜像三通道按当前视口重绑（每次挂载重入幂等执行——先挂载后加载
        //路径在此补接：首挂时门面未就绪保持断开，结果加载后本出口重入时接通）
        rebindRealtimeEngineMirrorConns(_curViewName);
    }

    //v1.4 前后处理上下文显隐（开放问题 6 结论：前处理隐藏/后处理常显——原型仅云图工作区
    //显示工具栏；D-08"总是显示"约束的是后处理上下文内的结果态显隐，工作区切换属另一
    //维度）。边沿=currentViewportChanged 增量刷新；初值=构造期 singleShot 求值一次
    //（T-2/J-02 三场景：信号无重放/同 ID 激活去重早退不发/restoreState 回写"可见"）。
    //判定=当前视口 getPostRenderWidget() 判空（SKILL 踩坑 14 同款前/后处理判定；
    //getCurrentViewportModel 判空防御——前置空指针解引即崩）
    void mPost3DResultPanel::slot_viewportContextChanged()
    {
        auto barProvider = MechCommon::animToolBarProvider();
        QToolBar* bar = barProvider ? barProvider() : nullptr;
        if (bar == nullptr)
            return;
        MechPreData::mViewportModel* curModel = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        const bool postContext = (curModel != nullptr && curModel->getPostRenderWidget() != nullptr);
        bar->setVisible(postContext);
        if (postContext)
        {
            updateRealtimeAnimEnabled();	//回后处理：挂载/禁用域/帧表按当前视口刷新（幂等）
        }
        else if (_realtimeAnimWidget != nullptr)
        {
            //切前处理：先停播放再隐藏（与 v1.3 跨视口语义等价——隐藏态播放=测量标注/
            //录制消费方无感知失步；停机点补刷经 pausePlayback 既有链照常走）
            _realtimeAnimWidget->pausePlayback();
            _realtimeAnimWidget->closeSettingsPopup();
            //FR-13：退出后处理上下文=退出未变形档——恢复既定系数（变形面板权威值，
            //QPointer 失效时自动跳过）+构形会话回"变形后"，下次进入后处理重新选择
            if (_undeformedArmedRend != nullptr)
            {
                restoreRealtimeDeformedShape(_undeformedArmedRend.data());
                _realtimeAnimWidget->resetShapeToDeformed();
            }
        }
    }

    //ui-shot 弹窗截图驱动（mUiShotController::dialogSlots 登记名"mAnimSettingsPopup"，
    //T-3 验收路径）：确保挂载后打开设置弹窗（--ui-shot-dialog 经 invokeMethod 调用）
    void mPost3DResultPanel::slot_openAnimSettingsForShot()
    {
        ensureRealtimeAnimMounted();
        if (_realtimeAnimWidget != nullptr)
            _realtimeAnimWidget->openSettingsPopup();
    }

    //ui-shot 类型菜单截图驱动（dialogSlots 登记名"animTypeMenu"，R3 盲区闭合）：确保挂载
    //后非模态弹出类型菜单（showTypeMenuForShot→QMenu::popup，grab 后"用后即焚"由菜单
    //QPointer 懒重建兜底）
    void mPost3DResultPanel::slot_openAnimTypeMenuForShot()
    {
        ensureRealtimeAnimMounted();
        if (_realtimeAnimWidget != nullptr)
            _realtimeAnimWidget->showTypeMenuForShot();
    }


    //（ensureRealtimeAnimDock/hideRealtimeAnimDock 已随 v1.4 ADS 形态退役：dock 包裹/
    //复用/用户关闭检测/程序性隐藏出口由"挂壳+使能管理"替代，见 updateRealtimeAnimEnabled/
    //ensureRealtimeAnimMounted；Q-FIX-1 停止点补刷语义经 pausePlayback 链原样保留）

    //浮层帧序变化 → 驱动 _comboFrame 切帧：复用 slot_chooseFrame→slot_showCloud
    //全链（seekFrame+渐进装载兜底：未装载帧保持上一帧+后台装载+frameReady 补绘）
    void mPost3DResultPanel::slot_realtimeFrameChanged(int index)
    {
        if (_realtimeAnimWidget == nullptr) return;
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;
        auto postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        //共存规则 v1.1（录制互斥·反向闸）：录制进行中→浮层暂停并吞掉本次帧变化
        //（录制链独占逐帧 seekFrame；tick/滑条/步进等一切浮层驱动的帧变化在此拦停）
        if (mPostInfoHub::getInstance()->isRecordingActive())
        {
            mGlobalSignals::getInstance()->outputMessageSig(2, "录制进行中，实时动画已暂停！", true);
            _realtimeAnimWidget->pausePlayback();
            return;
        }

        //共存规则反向（tick 时探测）：预生成动画正走门面 play 在播 → 实时自暂停，
        //同一时刻视口内只保留一个动源；画面留给预生成动画。
        //【unify-anim-playback 归属豁免】浮层引擎档在播（帧模式引擎档逐 tick seek/滑条
        //松手提交）时本槽到达，Playing 是自身播放而非预生成冲突——裸判自阻（FR-04 边界
        //必测项）：归属=浮层（enginePlayback）时不自暂停，归属=预生成时才自暂停
        if (postRender->playbackState() == mxr::PlaybackState::Playing
            && !_realtimeAnimWidget->enginePlayback())
        {
            _realtimeAnimWidget->pausePlayback();
            return;
        }

        if (index < 0 || index >= _comboFrame->count()) return;
        if (!_realtimeAnimWidget->isPlaying())
        {
            if (index != _comboFrame->currentIndex())
            {
                //切帧延迟豁免：工具栏步进/滑条是浏览语义，经下拉 setCurrentIndex 触发全链时
                //sender 同为 _comboFrame——置守卫让 slot_chooseFrame 识别为本工具栏切帧，
                //保持立即应用（云图面板帧下拉才走延迟应用）
                _toolbarFrameGuard = true;
                _comboFrame->setCurrentIndex(index);	//触发 slot_chooseFrame 全链
                _toolbarFrameGuard = false;
            }
            return;
        }
        //【2026-11-16 播放快路径】播放 tick 只通知渲染层做帧表 bind 翻转，不再走全量
        //切帧链（旧实现每 tick 经 slot_chooseFrame→slot_showCloud 全链重绘 + emit=true
        //扇出双轮：读数门/失效单元/变形场/色表图例全套每帧重跑）。就绪帧：seekFrame
        //翻转显隐（单发 frameChanged，轻量镜像跟随）+ 脚标/图例值域代理现取轻刷 +
        //postCloudFrameChanged 面板跟随；未就绪帧：会话后台装载+armFrameLoadFallback
        //挂起集合补绘（首遍渐进上屏）。全量切帧链只在身份变化链与非播放态手动派发运行。
        //【混合档退役 2026-11-23】本槽播放分支的消费方=浮层自驱表（混合档 tick），首播
        //恒引擎档后 enterEnginePlayback 已停自驱表，播放期不再到达；分支保留为防御性
        //残留（程序性 toggled 路径），混合档语义退役。
        //同帧幂等（FR-08 二期语义保持）：index 是 0 基下拉下标、_cloudFrame 是真实帧号
        //（快路径/补绘链写入），解析真实帧号后比较；解析失败 fail-open 走原全量派发链。
        mPostGUIData* frameGui = getCVM->getGUIDataByPostRender(postRend);
        int tickFi = -1;
        if (frameGui != nullptr)
        {
            const QString tickText = _comboFrame->itemText(index);
            const QString tickName = tickText.contains(":") ? tickText.split(":").at(0) : tickText;
            tickFi = q3FrameNumByCaseAndFrameName(postRend->getPostDataName(), _comboCase->currentText(), tickName);
        }
        if (tickFi > 0 && frameGui != nullptr)
        {
            if (tickFi == frameGui->_cloudFrame)
                return;	//同帧幂等（tick 自身通知/同帧重发零动作，两空间一致的真实帧号比较）
            //【值就绪门·2026-11-16】结果值由 GUI 读数门按（文件,帧,变量身份）物化进库
            //（导入只注册模型数据，工厂代理的着色值就查这个库）——值未物化或变量身份
            //不符的帧走原全量派发链（读数物化→工厂建实例→挂起补绘上屏，保持旧链
            //"读→建"不变式）；值已就绪帧才走快路径。SolidColor 无结果值语义同走全链。
            const bool isSolidColorTick = (frameGui->_cloudVarName == QString("SolidColor"));
            int tickProbeFlag = 0;   // 域类型出参承载（同上，无下游消费）
            //【播放中延迟应用 2026-11-23】身份判读改已应用口径（guidata 账面）：播放中面板
            //待生效变量/分量选择不参与 tick 渲染路由——按实时下拉判读时，选择即失配走
            //全量派发链（slot_chooseFrame→slot_showCloud 读实时下拉）=待生效选择被下一
            //tick 立即应用。_cloudCompo 落账即查询名（slot_showCloud :6192 同源），无需
            //componentQueryText 再转
            const bool frameDataReady = !isSolidColorTick
                && q3FrameResultType(postRend->getPostDataName(), tickFi) >= 0
                && !q3ResultDataByFrameID(postRend->getPostDataName(), tickFi, tickProbeFlag).isEmpty()
                && q3ResultVarNameByFrameID(postRend->getPostDataName(), tickFi) == expectedResultVarName(frameGui->_cloudVarName, frameGui->_cloudCompo);
            if (!frameDataReady)
            {
                // 全量派发链：读数物化→全链→挂起补绘上屏（与旧逐 tick 行为一致）
                qDebug() << "[FlashDiag]" << QDateTime::currentDateTime().toString("HH:mm:ss.zzz")
                         << "混合档全量链 index=" << index << "committed=" << frameGui->_cloudVarName;
                const int frozenIndex = _comboFrame->currentIndex();
                _comboFrame->blockSignals(true);
                _comboFrame->setCurrentIndex(index);
                slot_chooseFrame(_comboFrame->itemText(index));
                drawCloudMapIfApplied();   //云图未应用时保持模型颜色显示
                _comboFrame->setCurrentIndex(frozenIndex);
                _comboFrame->blockSignals(false);
                return;
            }
            if (postRender->seekFrame(tickFi, mxr::FrameChangeSource::PlayAdvance))
            {
                frameGui->_cloudFrame = tickFi;   // 真实帧锚前推（同帧幂等判据消费）
                // 轻量镜像：脚标/图例值域/点大小代理现取零重绘（统一助手，与引擎单通道共用）
                mirrorFrameValueDisplay(postRend, postRender.get(), frameGui, tickFi);
                // 通知标注面板等跟随动画当前帧刷新（测量面板播放门控自拦）
                MechCommon::mMechGlobalSignals::getInstance()->postCloudFrameChanged(tickFi);
            }
            else
            {
                // 未就绪：seekFrame 内已 scheduleBuild 后台装载，挂起集合补绘在装载完成时上屏
                armFrameLoadFallback(tickFi, postRender.get());
            }
            return;
        }
        // 解析失败 fail-open（帧名差异等）：走原全量派发链（宁多跑一次全链不吞帧）
        const int frozenIndex = _comboFrame->currentIndex();
        _comboFrame->blockSignals(true);
        _comboFrame->setCurrentIndex(index);
        slot_chooseFrame(_comboFrame->itemText(index));
        drawCloudMapIfApplied();   //云图未应用时保持模型颜色显示
        _comboFrame->setCurrentIndex(frozenIndex);
        _comboFrame->blockSignals(false);
    }

    //实时动画 v1.1：浮层播放开关——互斥即时判定（消除"按下播放后等一个 tick 才被
    //反向闸拦停"的窗口）；放行不代启（浮层 QTimer 已自启），参数化形态由首个插值档
    //懒生成。pausePlayback 回发 playbackToggled(false) 在本槽 !playing 分支自然短路，无回环
    void mPost3DResultPanel::slot_realtimePlayToggled(bool playing)
    {
        if (_realtimeAnimWidget == nullptr) return;
        if (!playing)
        {
            //【引擎合一】引擎态停/暂停：会话播放器 pause()（保留当前帧；非循环自然停机
            //已由 playTick 置 Stopped，pause 对 Stopped no-op）。_realtimeEngineActive
            //落账清除，随后停机点补发链照常走。
            //【unify-anim-playback】本收口形态无关：帧模式引擎档与参数化引擎档同链
            //（清位路径经浮层 enginePlayback 门，归属清空+会话 pause）
            if (_realtimeEngineActive)
            {
                _realtimeEngineActive = false;
                REBUILD_PostRend* engRend = getCVM->getPostRenderByViewName(_curViewName);
                if (engRend != nullptr && engRend->getPostRender() != nullptr)
                    engRend->getPostRender()->pause();
            }
            //P2-2 审计修复（停止补刷）：浮层停/暂停/自然结束不再有逐帧通知（播放期
            //测量门控拦停的逐帧重估须有停止点收敛）——停机点补发一次
            //postCloudFrameChanged，消费方按当前帧补刷（测量门此时放行=非播放态落定
            //即刷，与预生成动画"停止点补发通知在旗标复位后到达"口径对齐）。录制让路
            //广播早于录制簿记置位，补发先于录制走查无采集面；录制活跃期（竞态拦停
            //路径）静默不补发
            if (mPostInfoHub::getInstance()->isRecordingActive())
                return;
            REBUILD_PostRend* stopRend = getCVM->getPostRenderByViewName(_curViewName);
            if (stopRend == nullptr) return;
            mPostGUIData* stopGui = getCVM->getGUIDataByPostRender(stopRend);
            if (stopGui == nullptr) return;
            MechCommon::mMechGlobalSignals::getInstance()->postCloudFrameChanged(stopGui->_cloudFrame);
            //【FR-04】浮层停机同步显式化（cloud-panel-frame-sync）：云图菜单同步收口
            //updateResultMenuGUI 在停机点补发一次（02 §FR-04"同一触发点追加云图菜单
            //强制同步"口径的显式落地；与云图菜单对 postCloudFrameChanged 的停机旁听链
            //互为冗余，均为停机一次性动作，播放中判定守卫由云图菜单侧判据承担）
            MechCommon::mMechGlobalSignals::getInstance()->updateResultMenuGUI();
            //【FR-09 二期】浮层停机同步显式化（参数面板侧，cloud-panel-frame-sync）：
            //自调 updateResultInfoGUI 完整回填=解除冻结+恢复逐操作刷新；与云图菜单侧
            //显式补发对称，与上方 postCloudFrameChanged 经本面板停机旁听链互为冗余
            //（均停机一次性动作，完整回填幂等）
            updateResultInfoGUI();
            return;
        }
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;
        auto postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        if (mPostInfoHub::getInstance()->isRecordingActive())
        {
            mGlobalSignals::getInstance()->outputMessageSig(2, "录制进行中，不可实时播放！", true);
            _realtimeAnimWidget->pausePlayback();
            return;
        }
        //预生成动画正走会话播放器（瞬态或参数化 play）→ 实时自暂停（v1 反向互斥即时生效）
        if (postRender->playbackState() == mxr::PlaybackState::Playing)
            _realtimeAnimWidget->pausePlayback();

        //单动源互斥·时机后移（v1.4 常显口径，04 J-10 复核口径）：原"创建即 deleteAnimation
        //停预生成动画"随常显退役——常显下进入后处理即挂载，保留原时机则用户未碰工具栏
        //预生成动画就被停=行为回归；改在播放放行路径上消费 _animDeletePending 一次性旗——
        //含预生成反向闸命中路径（反向闸无 return：命中=实时自暂停+旗照常消费，首次点击=
        //自暂停+停预生成、二次点击=开播）；录制拒启闸带 return 在前，录制中首次播放不消费
        //旗，旗留存到录制结束后首次播放。deleteAnimation 复用既有停止链（stop 回停止时帧
        //+定时器停+状态复位，删动画不删数据）
        if (_animDeletePending)
        {
            _animDeletePending = false;
            mPostInfoHub::getInstance()->deleteAnimation(_curViewName);
        }
        //【阻塞-1·unify-anim-playback】播放请求存活校验：上方预生成反向闸（:6520，无
        //return）命中时 pausePlayback 已复位播放钮+停自驱表——本次播放请求作废，直接
        //返回（不路由参数化引擎承载、不进帧分诊，防"按钮复位但引擎照常开播"幽灵播放），
        //保住既有"首次点击=自暂停+停预生成、二次点击=开播"语义（上方注释口径；与浮层
        //自身拒启早退 slot_playToggled !isActive 同构）
        if (!_realtimeAnimWidget->isPlaying())
            return;

        //【unify-anim-playback 形态分诊·Q2=B 解除面】非 Frame 形态=参数化形态恒引擎档：
        //线性/正弦生成即就绪（同步体毫秒级）、插值单条目不落帧表，无"值未全物化"前提
        //（02 §3.4），点播放即进引擎档承载（唯一不进播放前置=懒生成被无数据门拒绝）
        if (_realtimeAnimWidget->mode() != mPostRealtimeAnimWidget::AnimMode::Frame)
        {
            ensureParametricEnginePlayback(postRender.get());
            return;
        }
        const auto& rtSettings = _realtimeAnimWidget->settings();
        //【Q2=B 解除面】PingPong return 删除：引擎档内建换向承担往返（播放方式随参数
        //下发；"值未全就绪+往返"组合自然落下方混合档逃生口，02 §3.4 产品定案）
        //【Q2=B 解除面】参数化残留态防御：回帧模式播放遇暂停态残留参数化显示形态→
        //stop 回 StaticFrame 再走帧分诊（先例 slot_realtimeModeChanged 收尾；播放态被
        //上方存活校验+反向闸挡住不入此路）
        if (postRender->displayMode() == mxr::DisplayMode::ParametricAnimation)
            postRender->stop();
        //【混合档退役 2026-11-23·首播恒引擎档】原"引擎合一 2026-11-16 帧形态引擎分诊"
        //（全帧值已物化→会话播放器；未全就绪→浮层自驱混合档逃生口，02 §3.4）退役：
        //值未全物化不再拦截起播——未物化帧由引擎档镜像通道按需补读（失配帧全量链物化
        //→bind 原子切换，"应用不暂停"批次已就位），首播与续播路径统一，消除混合档 GUI
        //全量链"实例上屏先于值域写入"的闪色窗口。循环仅建立播放域端点与起播位置；
        //anyFrameValueReady 仅存证（FlashDiag 观察补读面），不参与分诊
        const auto domain = _realtimeAnimWidget->frameDomain();
        if (!domain.valid)
            return;
        const QString engCase = _comboCase->currentText();
        //【播放中延迟应用 2026-11-23】就绪探针取已应用身份（guidata 账面）：面板待生效
        //变量/分量不参与承载分诊。账面缺省回落实时下拉（保持既有失败路径口径）
        mPostGUIData* engGui = getCVM->getGUIDataByPostRender(postRend);
        const QString engVar = (engGui != nullptr && !engGui->_cloudVarName.isEmpty())
            ? engGui->_cloudVarName : _comboVariable->currentText();
        const QString engCompo = (engGui != nullptr && !engGui->_cloudCompo.isEmpty())
            ? engGui->_cloudCompo : _comboComponent->currentText();
        bool anyFrameValueReady = true;
        int firstFi = -1, lastFi = -1, curFi = -1;
        for (int i = domain.lo; i <= domain.hi; ++i)
        {
            const QString text = _comboFrame->itemText(i);
            const QString name = text.contains(":") ? text.split(":").at(0) : text;
            const int fi = q3FrameNumByCaseAndFrameName(postRend->getPostDataName(), engCase, name);
            if (fi <= 0) { anyFrameValueReady = false; break; }
            if (firstFi < 0) firstFi = fi;
            lastFi = fi;
            if (i == _realtimeAnimWidget->frameIndex())
                curFi = fi;
            int engProbeFlag = 0;   // 域类型出参承载（无下游消费）
            const bool frameValueReady = q3FrameResultType(postRend->getPostDataName(), fi) >= 0
                && !q3ResultDataByFrameID(postRend->getPostDataName(), fi, engProbeFlag).isEmpty()
                && q3ResultVarNameByFrameID(postRend->getPostDataName(), fi) == expectedResultVarName(engVar, componentQueryText(engCompo));
            if (!frameValueReady)
                anyFrameValueReady = false;
        }
        //【FlashDiag·临时排查】首播闪色取证：起播分诊读数
        qDebug() << "[FlashDiag]" << QDateTime::currentDateTime().toString("HH:mm:ss.zzz")
                 << "probe anyFrameValueReady=" << anyFrameValueReady << "range=[" << firstFi << "," << lastFi << "]"
                 << "curFi=" << curFi
                 << "committed=" << engVar << "compo=" << engCompo;
        if (firstFi <= 0 || lastFi <= 0)
        {
            //【混合档退役】帧名解析失败=播放域无法建立：作废本次播放请求（原回退浮层
            //自驱的出口随混合档退役收回；录制拒启同款复位口径）
            mGlobalSignals::getInstance()->outputMessageSig(2, "播放范围帧名解析失败，无法开始播放！", true);
            _realtimeAnimWidget->pausePlayback();
            return;
        }
        if (curFi <= 0)
            curFi = firstFi;   //滑条位置越域/未解析：全新起播从域起点开始（恢复态账面权威不受影响）。
        //【A-1 修复·unify-anim-playback】暂停恢复态判定（先于尾端检查）：会话 Paused=
        //上次引擎档暂停的续推请求——FR-06③ 口径=按会话账面（_aniCurrentFrame/
        //_aniDirection 全在会话落账）原样续推，尾端不跳对端、不重定位（PingPong 端点
        //暂停→续推由 playTick 端点分支翻向，Loop 端点恢复=首 tick 原生回绕等价，Once
        //端点恢复=按字面语义自然停机）。浮层镜像播放期逐 tick 回流、暂停态滑条/帧下拉
        //改动经既有链同步会话账面，恢复时 frameIndex 与会话当前帧恒一致，无重定位必要
        const bool resumeFromPause = (postRender->playbackState() == mxr::PlaybackState::Paused);
        //【尾端摆位置退役 2026-11-24】原 FR-08"方向尾端→先跳对端起点"（全新起播/Once
        //端点恢复）随渲染端原子切换退役：端点起播交渲染层端点分支原生处理——循环回绕
        //帧 1、往返换向反放、单次在末帧=上屏一拍即停（用户口径：单次=播放到最后一帧，
        //在末帧起播直接停机）。摆位置的历史理由（旧"先推进后绑定"下 Once 端点起播按下
        //无反应、seek bind 失败无重试）均已由 bind-first 保持重试消化。恢复态口径不变
        //（账面续推，无重定位）
        // 引擎档：参数下发+定位+起播（_aniTimer 推进，事件经镜像单通道回流）
        _realtimeAnimWidget->enterEnginePlayback();
        _realtimeEngineActive = true;
        postRender->setFrameRate(qMax(1, static_cast<int>(rtSettings.fps)));
        postRender->setLoop(rtSettings.playStyle == mPostRealtimeAnimWidget::PlayStyle::Loop);
        //【unify-anim-playback】往返开关下发（播放方式三态映射：Once=(false,false)/
        //Loop=(true,false)/PingPong=(false,true)；到端点会话内建换向，镜像方向回流同步基线）
        postRender->setPingPong(rtSettings.playStyle == mPostRealtimeAnimWidget::PlayStyle::PingPong);
        postRender->setPlaybackDirection(_realtimeAnimWidget->direction());
        postRender->setFrameInterval(static_cast<int>(rtSettings.stepSize));
        postRender->setPlayRange(firstFi, lastFi);
        //【F-1 修复·unify-anim-playback】TransientAnimation 模式前置：playTick 瞬态分支
        //以 _mode==TransientAnimation 为门——新会话 _mode 初值 StaticFrame，无前置则引擎
        //档 playTick 双分支都不命中（当前帧账面空转、画面不动、到端点即假停机）。幂等
        //（同值再设=零副作用）；先例=预生成恢复路径 mPostAnimation.cpp:939 同款
        if (postRender->displayMode() != mxr::DisplayMode::TransientAnimation)
            postRender->setDisplayMode(mxr::DisplayMode::TransientAnimation);
        //【用户缺陷修复轮六·机制级】帧形态入口治愈面重断言：线性/正弦/模态切回帧动画后
        //值身份/值色模式可能残留旧态（changedFrame 链 ShowSolidColor 泄漏族/登记滞后），
        //定位后按绑定帧现读治愈（仅身份失配或退化值域发生时回写，健康态不动图例范围
        //三模式语义——瞬态引擎档逐帧刷新链照常，§15 全程聚合+完整度门不回退）
        reassertAnimEntryColoring(postRender.get(), false);
        //【首拍目标帧预读 2026-11-24】起播 seek 命中同帧去重不发射（账面=起播位置），
        //首个 bind 目标=起播位置沿方向×步长的下一帧——该帧可能从未物化，而链式前瞻
        //要等首个 frameChanged 才启动（它又只有该帧 bind 成功才发），起播时单帧预读
        //补上这个空窗（仅一帧，成本可忽略；后续帧由镜像链式前瞻接管）。
        //【首拍目标帧值域条目预写 2026-11-24】预读同步预写该帧图例窗值域条目
        //（preloadLegendRangeEntry）——bind 上屏首拍绘制链按色标卡按帧条目生成阶梯值/
        //u_value，条目晚于首拍即 0/0 素模（本轮根因）。越出播放域的端点分支首拍目标
        //一并覆盖：循环=回绕对端、往返=换向邻帧（单次越域=首拍停机，无目标不预读）
        {
            const int dirNow = _realtimeAnimWidget->direction();
            const int stepNow = qMax(1, static_cast<int>(rtSettings.stepSize));
            const int firstBindTarget = curFi + dirNow * stepNow;
            int firstPreFi = -1;
            if (firstBindTarget >= firstFi && firstBindTarget <= lastFi)
                firstPreFi = firstBindTarget;
            else if (rtSettings.playStyle == mPostRealtimeAnimWidget::PlayStyle::Loop)
                firstPreFi = (dirNow > 0) ? firstFi : lastFi;   //首拍回绕目标
            else if (rtSettings.playStyle == mPostRealtimeAnimWidget::PlayStyle::PingPong)
                firstPreFi = curFi - dirNow * stepNow;          //首拍换向目标
            if (firstPreFi >= firstFi && firstPreFi <= lastFi)
            {
                preloadFrameValues(firstPreFi, firstPreFi, nullptr,
                    engGui != nullptr ? engGui->_cloudVarName : QString(),
                    engGui != nullptr ? engGui->_cloudCompo : QString(),
                    engGui != nullptr ? engGui->_cloudLayerName : QString(),
                    engGui != nullptr ? engGui->_cloudComplex : QString());
                preloadLegendRangeEntry(postRend, postRender.get(), engGui, firstPreFi);
            }
        }
        //【2026-11-23 活体取证修复】起播先于定位：seekFrame 的定位事件（尾端跳时帧真
        //变更→同步发射 PlayAdvance frameChanged）不得早于 play()——镜像通道自然停机
        //检查以 playbackState()==Playing 为判据，先 seek 后 play 时该事件在 Stopped 态
        //回流被误判"自然停机"→pausePlayback 弹回按钮+清引擎旗，随后 play() 照常起播=
        //幽灵播放（会话在跑、画面冻结靠鼠标事件重绘、进度条不动；仅尾端跳/反向起播等
        //跨帧定位场景触发，正常位置起播同帧去重不发射故不复现）。先 play 后 seek：定位
        //事件回流时会话已 Playing，停机检查自然放行；Qt 定时器在本事件循环处理完前不
        //触发，无 tick 先于定位的竞态。恢复态不 seek（A-1 口径不变）
        postRender->play();
        //【A-1 修复】恢复态不 seek：同帧 seek 看似 no-op，但恢复场景 curFi 已与账面一致，
        //重定位既无必要也会在账面外重入定位链；全新起播照常定位起播帧（bind 失败由
        //渲染端 playTick 保持重试消化，bind 失败诊断见渲染层 FlashDiag 日志）
        if (!resumeFromPause)
            postRender->seekFrame(curFi, mxr::FrameChangeSource::PlayAdvance);
    }

    //引擎合一（2026-11-16）：浮层引擎态在播→pausePlayback 停播（预生成动画链互斥入口，
    //动画面板 slot_PlayAnimation 经 cloudResultPanel 调用）。pausePlayback→toggled(false)
    //→本面板引擎停机分支（会话 pause）+停机点补发链照常走
    void mPost3DResultPanel::stopRealtimeEngineIfActive()
    {
        if (_realtimeAnimWidget != nullptr && _realtimeAnimWidget->enginePlayback())
            _realtimeAnimWidget->pausePlayback();
    }

    mPostRealtimeAnimWidget* mPost3DResultPanel::realtimeAnimWidget()
    {
        return _realtimeAnimWidget.data();
    }

    //报告动画导出录制范围源（2026-11-20）：浮层有效帧域→真实帧号。帧域边界为帧下拉
    //序（0 基），按 FR-05 跳帧桥同款"帧名:"前缀解析映射回帧号；浮层未挂载/域无效/
    //任一边界解析失败=false，调用方回落全帧表
    bool mPost3DResultPanel::realtimeFrameIdDomain(int& firstFrameId, int& lastFrameId)
    {
        if (_realtimeAnimWidget == nullptr)
            return false;
        const auto domain = _realtimeAnimWidget->frameDomain();
        if (!domain.valid || domain.hi < domain.lo)
            return false;
        REBUILD_PostRend* rend = getCVM->getPostRenderByViewName(_curViewName);
        if (rend == nullptr)
            return false;
        auto frameIdOfIndex = [this, rend](int idx) -> int {
            const QString text = _comboFrame->itemText(idx);
            const QString frameName = text.contains(":") ? text.split(":").at(0) : text;
            return q3FrameNumByCaseAndFrameName(rend->getPostDataName(), _comboCase->currentText(), frameName);
        };
        if (domain.lo >= _comboFrame->count() || domain.hi >= _comboFrame->count())
            return false;
        const int firstId = frameIdOfIndex(domain.lo);
        const int lastId = frameIdOfIndex(domain.hi);
        if (firstId <= 0 || lastId <= 0 || lastId < firstId)
            return false;
        firstFrameId = firstId;
        lastFrameId = lastId;
        return true;
    }

    //报告动画导出预装载（2026-11-20）：渲染层不读 mxdb 文件——工厂第二道门
    //modelFor 为空即 nullptr，值数据只在 GUI 切帧时 readCloudData 读入语料，从未
    //切过的帧渲染层无米下锅（帧模型导入期 appendModelData 全帧注册，缺的是值）。
    //本函数按当前云图变量身份对范围逐帧补值读，读数段/身份登记与 slot_showCloud
    //同款（后续真实切帧命中读数缓存不重读）；纯色/派生帧跳过。读数失败不中断
    //（逐帧记账），由调用方决定成败口径。diag 非空时带回读数/跳过计数与语料登记
    //核验（q->valueSelectionFor 逐帧直查，即渲染值层消费的同一份登记）——素模
    //排障面（2026-11-20 首轮真机素模回读在案）
    int mPost3DResultPanel::preloadFrameValues(int firstFrameId, int lastFrameId, QString* diag,
        const QString& varOverride, const QString& compoOverride,
        const QString& layerOverride, const QString& complexOverride)
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr || postRend->getPostRender() == nullptr)
        {
            if (diag) *diag = QStringLiteral("skip: 视口门面未取到（面板 _curViewName=%1）").arg(_curViewName);
            return -1;
        }
        const QString postName = postRend->getPostDataName();
        if (postName.isEmpty() || !_postInitFiles.contains(postName))
        {
            if (diag) *diag = QStringLiteral("skip: postName 空或无初始文件登记（postName=%1）").arg(postName);
            return -1;
        }
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr)
        {
            if (diag) *diag = QStringLiteral("skip: guidata 未取到");
            return -1;
        }

        //变形矢量场覆盖须先于帧代理创建（代理创建时物化位移数据，同 slot_showCloud 口径）
        applyDeformVariableField(postRend, guidata);

        //变量身份五件套（与 slot_showCloud 同源同口径）。【首播恒引擎档·起播预物化
        //2026-11-23】身份覆盖参数：起播承载按"已应用身份"（guidata 账面）补读——面板
        //实时选择可能含待生效改动（延迟应用语义），按其读入会让预物化身份与播放渲染
        //身份失配（镜像通道仍逐帧补读=闪色窗口复存）。缺省空=面板实时选择（报告导出
        //既有调用口径不变）
        const QString varstr = varOverride.isEmpty() ? _comboVariable->currentText() : varOverride;
        const bool isSolidColor = (varstr == QString("SolidColor"));
        const QString compostr = varOverride.isEmpty()
            ? componentQueryText(_comboComponent->currentText()) : compoOverride;
        const QString layerstr = varOverride.isEmpty() ? _comboLayer->currentText() : layerOverride;
        QString complexstr;
        if (varOverride.isEmpty())
        {
            if (_comboComplex->isEnabled())
                complexstr = _comboComplex->currentText();
        }
        else
            complexstr = complexOverride;
        const QString coordinateName = q3BridgeCoordinateName(guidata->_renderCoordSystem);
        const bool needPlanish = _comboSmoothMethod->currentIndex() >= 1 && _comboSmoothMethod->isEnabled();
        const QString postPathName = _postInitFiles.value(postName);
        const QString readIdentity = QStringLiteral("%1|%2|%3|%4|%5|%6|%7")
            .arg(QStringLiteral("mxdbold"))   // X1 件2：新格式为唯一供源，身份段恒 mxdbold（同切帧链）
            .arg(varstr, compostr, complexstr, layerstr)
            .arg(needPlanish ? 1 : 0)
            .arg(coordinateName);

        int failed = 0, readCount = 0, cachedSkip = 0, derivedSkip = 0;
        for (int fi = firstFrameId; fi <= lastFrameId; ++fi)
        {
            if (isSolidColor)
                break;   //纯色不读值（同切帧链口径）
            if (q3IsDerivedFrame(postName, fi))
            {
                ++derivedSkip;
                continue;   //派生帧值已随生成物化，文件读必错（同切帧链守卫）
            }
            const QString cacheKey = postPathName + QStringLiteral("|") + QString::number(fi);
            if (_cloudReadIdentityByKey.value(cacheKey) == readIdentity)
            {
                ++cachedSkip;
                continue;   //同身份已读：真实切帧命中缓存不会重读，此处跳过省一遍文件 IO
            }
            mIMxdbFile1* mxdbReader = new mIMxdbFile1;
            mxdbReader->setInitFileName(postPathName);
            bool readOk = false;
            //磨平（needPlanish）随登记进值层（同 slot_showCloud 口径）：预装载帧的
            //值域口径须与播放/导出渲染一致，磨平开启时逐帧按节点平均值登记
            if (varstr == "ElementNodalForce")
                readOk = mxdbReader->readCloudData(postName, fi, varstr, compostr);
            else
                readOk = mxdbReader->readCloudData(postName, fi, varstr, compostr, layerstr, complexstr, coordinateName, QVector<double>{}, false, false, false, QList<int>(), needPlanish);
            delete mxdbReader;
            if (!readOk)
            {
                ++failed;
                continue;
            }
            _cloudReadIdentityByKey[cacheKey] = readIdentity;   //同切帧链登记（段c）
            ++readCount;
        }
        //登记核验：逐帧直查语料当前登记（q v1.5 纯读口，渲染值层消费的同一份）——
        //素模排障关键面：读数返回 true 只代表 GUI 侧登记动作执行，登记是否落到渲染
        //消费的语料会话由本核验直接作证
        int registered = 0;
        const int total = lastFrameId - firstFrameId + 1;
        const auto corpusQuery = MIOFile::findPostCorpusQuery(postName);
        if (corpusQuery && corpusQuery->valid())
        {
            for (int fi = firstFrameId; fi <= lastFrameId; ++fi)
            {
                postbridge::PostCorpusQuery::ValueSelectionEntry sel;
                if (corpusQuery->valueSelectionFor(fi, sel))
                    ++registered;
            }
        }
        if (diag)
            *diag = QStringLiteral("总%1: 读%2 缓存跳%3 派生跳%4 失败%5 | 语料登记在册 %6/%7 | 变量身份=%8|%9")
                .arg(total).arg(readCount).arg(cachedSkip).arg(derivedSkip).arg(failed)
                .arg(registered).arg(total).arg(varstr, compostr);
        return failed;
    }

    // 引擎档播放中设置即时下发（引擎合一 2026-11-16）：浮层 engineSettingsChanged
    // → 会话现值重下发（setFrameRate 播放中重启定时器=速度即调即生效；方向/步长/
    // 循环下一 tick 生效；范围重设 playTick 回绕域）。
    //【unify-anim-playback】改往返不再降档（原"自动暂停转浮层自驱档"分支随 Q2=B
    //移除）：setPingPong 参数下发即时生效，推进至端点即换向（FR-05 验收③）
    void mPost3DResultPanel::reconfigureRealtimeEngine()
    {
        //【用户缺陷修复轮二·FR-05】门判据改经 realtimeEngineMirrorGateOpen（§11 收养同
        //款语义）：enginePlayback 在账=原样重发；幽灵旗陈旧态（旗已清而会话真实态在播）
        //=收养后重发——修复"播放中改步长/速度不即时生效、重播才生效"（根因=apply 发射
        //与下发同被陈旧旗拦，play() 全量重发成为唯一生效路径）
        if (_realtimeAnimWidget == nullptr)
            return;
        if (!realtimeEngineMirrorGateOpen())
            return;
        const auto& rtSettings = _realtimeAnimWidget->settings();
        REBUILD_PostRend* rend = getCVM->getPostRenderByViewName(_curViewName);
        if (rend == nullptr || rend->getPostRender() == nullptr) return;
        auto postRender = rend->getPostRender();
        postRender->setFrameRate(qMax(1, static_cast<int>(rtSettings.fps)));
        postRender->setLoop(rtSettings.playStyle == mPostRealtimeAnimWidget::PlayStyle::Loop);
        //播放方式三态映射（Once=(false,false)/Loop=(true,false)/PingPong=(false,true)）；
        //往返中改循环→下一端点按回绕不再往返（playTick 端点分支按现值分流，字段即改即生效）
        postRender->setPingPong(rtSettings.playStyle == mPostRealtimeAnimWidget::PlayStyle::PingPong);
        postRender->setPlaybackDirection(_realtimeAnimWidget->direction());
        //【D-02 升级修复（相邻面，本轮顺带）】步长 int 收窄硬化：超大合法值（(INT_MAX,2^53-1]）
        //此前经 static_cast<int> 实现定义截断为负→setFrameInterval qMax(1,·) 静默降级为 1；
        //先钳 int 域上界再下发（会话步进域本就以 tick 有界推进，钳位语义=超大步长按域宽收敛）
        const long long stepSize = qMax<long long>(1, rtSettings.stepSize);
        const int stepSizeInt = stepSize > static_cast<long long>(std::numeric_limits<int>::max())
            ? std::numeric_limits<int>::max() : static_cast<int>(stepSize);
        postRender->setFrameInterval(stepSizeInt);
        //范围块限 Frame 模式：参数化域恒 1..20 无范围语义（02 §3.3；W2 时间域映射
        //只作用于帧形态帧序域）
        if (_realtimeAnimWidget->mode() == mPostRealtimeAnimWidget::AnimMode::Frame)
        {
            const auto domain = _realtimeAnimWidget->frameDomain();
            if (domain.valid)
            {
                {
                    const QString engCase = _comboCase->currentText();
                    const QString loText = _comboFrame->itemText(domain.lo);
                    const QString loName = loText.contains(":") ? loText.split(":").at(0) : loText;
                    const QString hiText = _comboFrame->itemText(domain.hi);
                    const QString hiName = hiText.contains(":") ? hiText.split(":").at(0) : hiText;
                    const int firstFi = q3FrameNumByCaseAndFrameName(rend->getPostDataName(), engCase, loName);
                    const int lastFi = q3FrameNumByCaseAndFrameName(rend->getPostDataName(), engCase, hiName);
                    if (firstFi > 0 && lastFi > 0)
                        postRender->setPlayRange(firstFi, lastFi);
                }
            }
        }
    }

    //实时动画 v1.1 插值档变化（unify-anim-playback 职能改造）：录制互斥+反向闸（归属
    //豁免）+懒生成判据保留（暂停态定位前置——引擎档播放承载已前移到分诊
    //ensureParametricEnginePlayback）；插值直驱退役（GUI 双份公式消除）改会话单点
    //positionInterpolation 静态定位（复用 setAnimationFrameValues 同式公式，GUI 层
    //setInterpolationParam 调用归零——01 FR-02 验收③口径）
    void mPost3DResultPanel::slot_realtimeInterpolationChanged(int step)
    {
        if (_realtimeAnimWidget == nullptr) return;
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;
        auto postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        //录制互斥（同帧模式反向闸）：录制独占期间吞掉插值档变化并暂停
        if (mPostInfoHub::getInstance()->isRecordingActive())
        {
            mGlobalSignals::getInstance()->outputMessageSig(2, "录制进行中，实时动画已暂停！", true);
            _realtimeAnimWidget->pausePlayback();
            return;
        }
        //预生成动画互斥（反向）：会话播放器在播且归属=预生成 → 实时自暂停
        //【unify-anim-playback 归属豁免】浮层引擎档在播时本槽经滑条松手提交到达，
        //Playing 是自身播放而非预生成冲突——裸判自阻（FR-04 边界必测项）
        if (postRender->playbackState() == mxr::PlaybackState::Playing
            && !_realtimeAnimWidget->enginePlayback())
        {
            _realtimeAnimWidget->pausePlayback();
            return;
        }

        //懒生成（暂停态/停止态定位前置）：参数化形态不存在或类型与当前形态不符（线性↔
        //正弦切换后）→ 按形态重新生成（生成即就绪，毫秒级；"先停后生成"内建；boundProxy
        //门=云图未显示拒绝生成，fail-soft 返 false 不清帧表不清绑定）
        const int mode = static_cast<int>(_realtimeAnimWidget->mode());
        const mxr::AnimationParams::Type type = (mode == static_cast<int>(mPostRealtimeAnimWidget::AnimMode::Linear))
            ? mxr::AnimationParams::Type::Linear
            : mxr::AnimationParams::Type::Sinusoidal;
        if (postRender->displayMode() != mxr::DisplayMode::ParametricAnimation
            || postRender->lastAnimationParams().type != type)
        {
            mxr::AnimationParams params;
            params.type = type;
            params.startFrame = 1;
            params.endFrame = mPostRealtimeAnimWidget::kParamStepCount;	//插值档位数（=动画面板 totalf）
            params.frameRate = 10;	//落账仅为参数快照一致性（推进周期由参数下发 setFrameRate 承担）
            //引擎 AnimationParams::loop 映射（04 T-1/J-01）：播放方式=循环→true，
            //单次/往返→false（往返语义由 setPingPong 参数下发承担）
            params.loop = (_realtimeAnimWidget->settings().playStyle
                == mPostRealtimeAnimWidget::PlayStyle::Loop);
            if (!postRender->generateAnimation(params))
            {
                mGlobalSignals::getInstance()->outputMessageSig(2, "当前无云图数据，无法生成参数化动画！", true);
                _realtimeAnimWidget->pausePlayback();
                return;
            }
        }

        //静态定位路由（unify-anim-playback）：
        //引擎档播放中提交（滑条松手）=pause+定位+play 单事件内三连（无 tick 间隙，02
        //§3.2 "静态定位+play 续推"；positionInterpolation 带 Playing 拒绝门故必在 pause
        //之后；pause 对 Paused 幂等——滑条按下侧推进停役后松手路径重入安全）
        if (_realtimeAnimWidget->enginePlayback())
        {
            postRender->pause();
            postRender->positionInterpolation(step);
            postRender->play();
            return;
        }
        //暂停态/停止态定位（滑条松手提交/步进钮）：单次静态插值定位，不启动播放
        //（定位入口不发射——GUI 本地镜像由 applyStep 已更新）
        postRender->positionInterpolation(step);
    }

    //参数化形态（线性/正弦）引擎档承载（unify-anim-playback 2026-11-17）：点播放同步
    //路径调用（分诊解除面路由）。恒引擎档：生成即就绪（同步体毫秒级）、插值单条目不落
    //帧表，无"值未全物化"前提（02 §3.4），唯一不进播放前置=懒生成被无数据门拒绝
    //（01 §6-1）。序=懒生成（原 slot_realtimeInterpolationChanged 首 tick 链搬迁，时机
    //前移到点播放——首播延迟只早不晚）→参数下发→档位域尾端检查→enterEnginePlayback
    //→定位→play()
    //【用户缺陷修复轮六·机制级统一重着色断言 2026-11-20；轮七 §17 修订】模态路径语义
    //为基准（用户裁定"看模态动画怎么做的"——模态=逐阶单帧结果，值面单帧物化无竞态，
    //入口色标恒与画面脚标同源，切动画"一点事没有"）：形态切换全方向（Frame↔Linear↔
    //Sine↔Modal）的着色腐蚀面（0~0 色标/自身色残留/伪值域/面板帧与绑定帧脱钩）收敛为
    //入口单机制——
    //①值身份失配（换变量/分量后面板帧或绑定帧登记滞后）→按面板当前选择补登记+值面
    //  失效重读（updateValue 惰性重拉），物化未就绪的统一"重试到就绪"面；
    //②绑定帧值域现读+退化兜底（§17 B-8R01）：原始对退化（0~0/±FLT_MAX 哨兵倒挂，含
    //  "显示部件"尾段哨兵 0/0 已上屏态）→改取查询侧守卫对（塌缩守卫：派生帧极值→0-1
    //  默认档，与渲染侧图例塌缩回退同款）；守卫对仍退化=值面未就绪零写入（渐进装载收
    //  敛链后续接管）；
    //④值着色模式重断言（ShowNodeColor/ShowElementColor）恒执行（§17 A-8R01：提至范围
    //  写面门之前，不依赖身份治愈/值域写面结果——→Frame 三向健康态真实可达），治愈
    //  changedFrame 链（slot_changedFrame 首笔 ShowSolidColor 后尾段无值色恢复）泄漏族；
    //③范围写面门+手动锁门（§17 A-8R02）：rangeChanged=身份治愈∨退化兜底∨force；手动
    //  锁门=图例范围"手动"且锁值有效→以手动锁为界写入实例值域/图例窗且账本不覆写
    //  （决策表 resolveLegendRange 的手动锁语义保持）；非手动 force=绑定帧实值域+账本同步（§16
    //  既定参数化口径）；治愈面不写账本（账本语义归全链应用）；
    //⑤脚标=绑定帧真实极值（getOneTotalMaxID/MinID）——着色值域与脚标口径分流（手动档
    //  下脚标显示实际最值、色标按锁域，各司其职）。
    //面板帧↔渲染绑定帧脱钩归一由调用方（参数化入口）在本断言后执行
    void mPost3DResultPanel::reassertAnimEntryColoring(mxr::REBUILD_PostRender* postRender, bool forceBoundFrameRange)
    {
        if (postRender == nullptr) return;
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;
        const int boundFi = postRender->currentFrame();
        if (boundFi <= 0) return;
        mxr::PostFrameDataProxy* hosted = postRender->frameProxy(boundFi);
        if (hosted == nullptr) return;
        mxr::IPostRendQueryDataProxy* query_proxy = dynamic_cast<mxr::IPostRendQueryDataProxy*>(hosted->getRendQueryDataProxy());
        mxr::IPostModelRenderDataProxy* model_proxy = dynamic_cast<mxr::IPostModelRenderDataProxy*>(hosted->getModelRenderDataProxy());
        if (query_proxy == nullptr || model_proxy == nullptr) return;

        //面板当前真实选择单源（§14 后回填链已保选择；此处现读=应用身份唯一来源）
        const QString varstr = _comboVariable->currentText();
        if (varstr.isEmpty() || varstr == QString("SolidColor")) return;   //伪变量无值面语义
        const QString compostr = componentQueryText(_comboComponent->currentText());
        const QString postName = postRend->getPostDataName();
        //先把图例"模式"下发给渲染会话：下面 getPartMinMax() 和极值 ID 统计全部件还是
        //只统计显示的部件，由它决定
        pushRangeModeToSession(postRender);

        //①值身份失配治愈：登记名≠期望（换变量/分量后绑定帧登记滞后/帧未重读）→补登记
        //+值面失效（ensureMinMax/_rawValue 等派生缓存随 updateValue 重算，下次查询惰性
        //重读=物化就绪重试；登记只写表无文件 IO）
        bool identityHealed = false;
        //派生帧上没有请求的块时不补登记：补了只会装出空值。登记留着原变量，值域
        //与守卫保持的当前画面一致（切变量的拦截在 slot_showCloud 一侧）
        postbridge::PostCorpusQuery::DerivedValueInfo derivedInfo;
        if (q3ResultVarNameByFrameID(postName, boundFi) != expectedResultVarName(varstr, compostr)
            && !(q3IsDerivedFrame(postName, boundFi)
                && !q3DerivedValueInfo(postName, boundFi, varstr, compostr, &derivedInfo)))
        {
            QString layerstr = _comboLayer->currentText();
            QString complexstr;
            if (_comboComplex->isEnabled())
                complexstr = _comboComplex->currentText();
            const QString coordinateName = q3BridgeCoordinateName(guidata->_renderCoordSystem);
            //磨平态随治愈登记同口径（2026-11-25，同 slot_showCloud）：否则治愈后的
            //动画帧按未磨平的单元值显示，与静态画面值域不一致
            const bool needPlanish = _comboSmoothMethod->currentIndex() >= 1 && _comboSmoothMethod->isEnabled();
            registerPostBridgeValueSelection(postName, boundFi, varstr, compostr, layerstr,
                complexstr, q3VariableType(postName, varstr), coordinateName, false, false, QList<int>(), needPlanish);
            model_proxy->updateValue();
            identityHealed = true;
        }

        //②绑定帧值域现读+退化兜底（B-8R01）：原始对退化（0~0/哨兵倒挂——含"显示部件"
        //尾段哨兵 0/0 已上屏态）→改取查询侧守卫对（getCurrentMin/MaxData=queryMinMax
        //塌缩守卫：派生帧极值→0-1 默认档，与渲染侧图例塌缩回退同款）——0/0 滞留面封堵；
        //守卫对仍退化=值面未就绪，零写入不外发（渐进装载收敛链接管）
        float rangeMin = 0.f, rangeMax = 0.f;
        bool degenerateHealed = false;
        {
            const auto raw = model_proxy->getPartMinMax();
            const bool rawDegenerate = !(raw.second >= raw.first) || !std::isfinite(raw.first) || !std::isfinite(raw.second);
            if (!rawDegenerate)
            {
                rangeMin = raw.first;
                rangeMax = raw.second;
            }
            else
            {
                //守卫对读原始值域：getCurrentMin/MaxData 可能带着上次写入的当前值域
                // （播放帧、手动档），这里要的是当前帧全部件的值域
                const float qmin = query_proxy->getOriginalMinData();
                const float qmax = query_proxy->getOriginalMaxData();
                if (!(qmax >= qmin) || !std::isfinite(qmin) || !std::isfinite(qmax))
                    return;   //值面未就绪：连守卫对都退化=渐进装载窗口，零写入（收敛链接管）
                rangeMin = qmin;
                rangeMax = qmax;
                degenerateHealed = true;
            }
        }

        //④值着色模式重断言（A-8R01：提至范围写面门之前——不依赖身份治愈与值域写面结果，
        //→Frame 三向（模态/线性/正弦→帧）健康态真实可达；治愈 changedFrame 链 ShowSolidColor
        //首笔无恢复泄漏（slot_changedFrame :8475/:8854 语义）与参数化懒生成前残留；零图例
        //范围语义触碰）
        const int frameType = q3FrameResultType(postName, boundFi);
        if (frameType == 0)
            postRender->updateAllModelOperate(ShowNodeColor);
        else if (frameType == 1)
            postRender->updateAllModelOperate(ShowElementColor);

        //③范围写面门+A-8R02 手动锁门：rangeChanged=身份治愈∨退化兜底∨force——健康态零
        //触碰（帧形态入口图例范围三模式语义归逐帧刷新链，§15 全程聚合+完整度门不回退）。
        //手动锁门：图例范围=手动且锁值有效→实例值域/图例窗以手动锁为界写入、账本不覆写
        //（决策表消费账本的锁语义保持——用户手动范围不被绑定帧实值域
        //静默销毁，跨形态残留随锁值域写入自然消除）；全程/逐帧（及手动锁无效）→绑定帧
        //实值域；账本同步仅 force 口径（治愈面不写账本=账本语义归全链应用）
        const bool rangeChanged = identityHealed || degenerateHealed || forceBoundFrameRange;
        qDebug() << "[FlashDiag]" << QDateTime::currentDateTime().toString("HH:mm:ss.zzz")
                 << "reassert boundFi=" << boundFi << "healed=" << identityHealed
                 << "degenerate=" << degenerateHealed << "rangeChanged=" << rangeChanged
                 << "range=[" << rangeMin << "," << rangeMax << "]";
        if (rangeChanged)
        {
            const bool manualLock = (guidata->_legendRange == QString("手动"))
                && guidata->_cloudMaxValue > guidata->_cloudMinValue;
            float wmin = rangeMin, wmax = rangeMax;
            if (manualLock)
            {
                wmin = static_cast<float>(guidata->_cloudMinValue);
                wmax = static_cast<float>(guidata->_cloudMaxValue);
            }
            //色标值域成对写入（窗口数字+实例着色值域一笔一掩码，序同 slot_showCloud 尾段）
            {
                mxr::ColorLegendParams _lg;
                _lg.updateMask = mxr::ColorLegendParams::Mask_ValueRangeWindowOnly;
                _lg.valueMin = wmin;
                _lg.valueMax = wmax;
                PostCommon::ensureUpdateSceneObject(postRender, _lg);
            }
            {
                mxr::ColorLegendParams _lg;
                _lg.updateMask = mxr::ColorLegendParams::Mask_ValueRange;
                _lg.valueMin = wmin;
                _lg.valueMax = wmax;
                PostCommon::ensureUpdateSceneObject(postRender, _lg);
            }
            //⑤脚标同源回写（max/min 标注=绑定帧真实极值，与着色值域口径分流——脚标显示
            //实际最值、色标按模式域，手动档下两者各司其职同屏合理）
            {
                const mxr::PostNodeOrElement nodeOrElement = query_proxy->getNodeOrElement();
                const std::pair<int, float> maxid = model_proxy->getOneTotalMaxID();
                const std::pair<int, float> minid = model_proxy->getOneTotalMinID();
                if (postRender->getColorTableWindow() != nullptr)
                {
                    if (nodeOrElement == mxr::PostNodeOrElement::PostElement)
                    {
                        postRender->getColorTableWindow()->setMaxFootLabel(0, "max: %E", rangeMax);
                        postRender->getColorTableWindow()->setMaxFootLabel(1, "at Elem# %d", maxid.first);
                        postRender->getColorTableWindow()->setMinFootLabel(2, "min: %E", rangeMin);
                        postRender->getColorTableWindow()->setMinFootLabel(3, "at Elem# %d", minid.first);
                    }
                    else
                    {
                        postRender->getColorTableWindow()->setMaxFootLabel(0, "max: %E", rangeMax);
                        postRender->getColorTableWindow()->setMaxFootLabel(1, "at Node# %d", maxid.first);
                        postRender->getColorTableWindow()->setMinFootLabel(2, "min: %E", rangeMin);
                        postRender->getColorTableWindow()->setMinFootLabel(3, "at Node# %d", minid.first);
                    }
                    postRender->getColorTableWindow()->setVisiable(true);
                }
            }
            //账本单源：手动锁=锁值即值域（账本不覆写）；非手动 force=绑定帧实值域同步账本
            //（§16 既定口径）；治愈面（帧入口）不写账本（账本语义归全链应用）
            if (!manualLock && forceBoundFrameRange)
            {
                guidata->_cloudMaxValue = rangeMax;
                guidata->_cloudMinValue = rangeMin;
            }
        }
        postRend->updatePaint();
    }

    void mPost3DResultPanel::ensureParametricEnginePlayback(mxr::REBUILD_PostRender* postRender)
    {
        if (postRender == nullptr || _realtimeAnimWidget == nullptr) return;
        const auto& rtSettings = _realtimeAnimWidget->settings();

        //【用户缺陷修复轮·切型丢变量 2026-11-20】参数化承载入口先应用待生效云图参数：
        //面板变量选择为延迟应用语义（markCloudDirty），懒生成/插值取的是绑定帧值段=
        //上次应用变量——不先应用则线性动画按旧变量插值且界面选择与画面不一致（02 §5-5
        //口径"换型……云图变量必须保持"）。应用走既有整幅重绘通道（S6 v1.2 播放中即时
        //应用先例 :4992 同款：置绘制闸→drawCloudMap→slot_showCloud 顺带应用待生效参数
        //并清脏）；会话此刻 Stopped/Paused，slot_showCloud 的 seekFrame Playing 拒绝门
        //放行。应用失败（帧未就绪等）fail-soft：脏标保留，画面/下拉由上方回填保持面兜底
        const bool pendingApplied = _cloudParamDirty;
        if (pendingApplied)
        {
            _isDrawCloudMap = true;
            drawCloudMap();
        }

        //【用户缺陷修复轮六·机制级】参数化入口统一重着色断言（模态路径语义=基准）：应用
        //链可能因纪元墙重试失败走异步兜底早退（着色尾段未跑，色标/脚标/值色残留旧态），
        //此处以渲染绑定帧实值域无条件单源重写色标+脚标+值色模式（插值不改值面，帧聚合
        //概念对参数化无意义——全程/逐帧模式在参数化下取绑定帧等价，模态路径即此语义）
        reassertAnimEntryColoring(postRender, true);
        //面板帧↔渲染绑定帧归一（双账本分叉面）：面板帧下拉/账本对齐渲染绑定帧（动画所
        //显即账面所记；blockSignals 不回发无级联；异步补绘链下次整幅按归一帧收敛）
        {
            const int boundFiAlign = postRender->currentFrame();
            REBUILD_PostRend* alignRend = getCVM->getPostRenderByViewName(_curViewName);
            if (boundFiAlign > 0 && alignRend != nullptr)
            {
                const QString alignPost = alignRend->getPostDataName();
                for (int i = 0; i < _comboFrame->count(); ++i)
                {
                    const QString itemText = _comboFrame->itemText(i);
                    const QString itemFrameName = itemText.contains(":") ? itemText.split(":").at(0) : itemText;
                    if (q3FrameNumByCaseAndFrameName(alignPost, _comboCase->currentText(), itemFrameName) == boundFiAlign)
                    {
                        if (i != _comboFrame->currentIndex())
                        {
                            _comboFrame->blockSignals(true);
                            _comboFrame->setCurrentIndex(i);
                            _comboFrame->blockSignals(false);
                        }
                        mPostGUIData* alignGui = getCVM->getGUIDataByPostRender(alignRend);
                        if (alignGui != nullptr)
                        {
                            alignGui->_cloudFrameIndex = i;
                            alignGui->_cloudFrame = boundFiAlign;
                        }
                        break;
                    }
                }
            }
        }

        //懒生成：参数化形态不存在或类型与当前形态不符（线性↔正弦切换后）→ 按形态
        //重新生成（生成即就绪，毫秒级；"先停后生成"内建；boundProxy 门=云图未显示
        //拒绝生成，fail-soft 返 false 不清帧表不清绑定）
        const int mode = static_cast<int>(_realtimeAnimWidget->mode());
        const mxr::AnimationParams::Type type = (mode == static_cast<int>(mPostRealtimeAnimWidget::AnimMode::Linear))
            ? mxr::AnimationParams::Type::Linear
            : mxr::AnimationParams::Type::Sinusoidal;
        //【B-01 修复】显式新播标记：generateAnimation"先停后生成"经 pause() 落 Paused
        //而非 Stopped（R8b-07 pause 精度语义，session :1261-1268）——懒生成发生后
        //playbackState==Paused 不再是"浮层引擎档暂停残留"（暂停态/播放中切型再播、帧档
        //暂停切参数化等场景全部误判恢复态，反向+Once 首播即停/反向+PingPong 方向性错误
        //——审计 B-01）。生成动作本身即宣告非续推：本次发生懒生成→强制全新起播
        bool freshGenerated = false;
        if (postRender->displayMode() != mxr::DisplayMode::ParametricAnimation
            || postRender->lastAnimationParams().type != type)
        {
            freshGenerated = true;
            mxr::AnimationParams params;
            params.type = type;
            params.startFrame = 1;
            params.endFrame = mPostRealtimeAnimWidget::kParamStepCount;	//插值档位数（=动画面板 totalf）
            params.frameRate = 10;	//落账仅为参数快照一致性（推进周期由下行 setFrameRate 承担）
            params.loop = (rtSettings.playStyle == mPostRealtimeAnimWidget::PlayStyle::Loop);
            if (!postRender->generateAnimation(params))
            {
                //无数据门拒绝（01 §6-1 边界）：现状文案+pausePlayback 复位播放钮，
                //不入播放态（enterEnginePlayback 未落账，归属零污染）
                mGlobalSignals::getInstance()->outputMessageSig(2, "当前无云图数据，无法生成参数化动画！", true);
                _realtimeAnimWidget->pausePlayback();
                return;
            }
        }

        //参数下发（序对齐帧模式引擎档承载段）：播放方式三态映射 Once=(false,false)/
        //Loop=(true,false)/PingPong=(false,true)；setFrameRate/setFrameInterval/
        //setPlayRange 落账在 play() 前，下一 tick 即按新参数推进
        _realtimeAnimWidget->enterEnginePlayback();
        _realtimeEngineActive = true;
        postRender->setFrameRate(qMax(1, static_cast<int>(rtSettings.fps)));
        postRender->setLoop(rtSettings.playStyle == mPostRealtimeAnimWidget::PlayStyle::Loop);
        postRender->setPingPong(rtSettings.playStyle == mPostRealtimeAnimWidget::PlayStyle::PingPong);
        postRender->setPlaybackDirection(_realtimeAnimWidget->direction());
        postRender->setFrameInterval(static_cast<int>(rtSettings.stepSize));
        postRender->setPlayRange(1, mPostRealtimeAnimWidget::kParamStepCount);
        //【A-1 修复+B-01 修复·unify-anim-playback】暂停恢复态判定：playbackState==Paused
        //且本次未发生懒生成（freshGenerated 否证——"先停后生成"实际落 Paused 而非
        //Stopped，见上方 B-01 注释）——FR-06③ 口径=按会话账面（插值档位 _aniStep/
        //_aniDirection 全在会话落账）原样续推，尾端不跳对端、不重定位（PingPong 端点
        //暂停→续推由 playTick 端点分支翻向，Loop 端点恢复=首 tick 原生回绕等价，Once
        //端点恢复见下方尾端检查例外）。浮层镜像播放期逐 tick 回流、暂停态滑条提交经
        //静态定位路由同步账面，恢复时 step/_direction 与会话账面恒一致，无重定位必要。
        //残余知悉面（审计 B-04/维度C 维持判定）：预生成参数化暂停后浮层同型点播=接管
        //续推（懒生成跳过、Paused、无浮层暂停史），为第 2 轮观察-3 择期收紧项非本修复面
        const bool resumeFromPause = (!freshGenerated
            && postRender->playbackState() == mxr::PlaybackState::Paused);
        const bool onceStyle = (rtSettings.playStyle == mPostRealtimeAnimWidget::PlayStyle::Once);
        //档位域起播方向尾端检查复刻（帧模式承载段同式，域=1..kParamStepCount）：全新
        //起播恒查（"首次点播放"口径）；恢复态按 FR-06③/A-1 账面续推不重定位，唯 Once
        //（单次）例外——无内建换向/回绕可续推，端点恢复=首 tick 自然停机（按下无反应，
        //2026-11-23"切到最后一档再点播放没反应"缺陷）：端点恢复同样跳对端起播。
        //PingPong 端点恢复由 playTick 内建翻向续推、Loop 由回绕续推，账面口径不动
        int curStep = _realtimeAnimWidget->step();
        if (!resumeFromPause || onceStyle)
        {
            if (_realtimeAnimWidget->direction() > 0 && curStep >= mPostRealtimeAnimWidget::kParamStepCount)
                curStep = 1;
            else if (_realtimeAnimWidget->direction() < 0 && curStep <= 1)
                curStep = mPostRealtimeAnimWidget::kParamStepCount;
            //档位定位（positionInterpolation：clamp+写账面+按 _postMode 单点重算插值，
            //不发射——GUI 本地镜像由 applyStep 维护；Once 恢复续推中段=账面/镜像本已
            //对齐，此调用幂等 no-op；仅端点跳转或全新起播发生实际重定位）
            postRender->positionInterpolation(curStep);
        }
        else if (pendingApplied)
        {
            //【用户缺陷修复轮】待生效应用链之后按浮层镜像档位复位插值（positionInterpolation：
            //clamp+单点重算插值，Paused 态放行）。恢复续推口径 FR-06③ 的"账面"以浮层镜像
            //step 为权威（播放期逐 tick 回流/暂停态滑条提交维护），应用链（slot_showCloud→
            //seekFrame 绑定帧重绑）不得让插值系数偏离镜像档位——会话档位独立账本
            //（_aniStep）后 seekFrame 不再改写档位，本复位为幂等保险
            postRender->positionInterpolation(_realtimeAnimWidget->step());
        }
        //起播（enterEnginePlayback 已停自驱表，滑条 applyPlayStart 尾端跳被 !isActive
        //守卫跳过，全新起播尾端检查由上方承担；恢复续推由 playTick 按账面方向推进）
        postRender->play();
    }

    //实时动画 v1.1：浮层形态切换——浮层侧已静默停播放并完成控件语义换挡，此处仅做
    //渲染侧收尾：回帧模式时退出浮层自生成的参数化形态（stop→StaticFrame，当前帧=
    //停止时帧保留，帧走查行为与 v1 完全一致）；会话播放器在播（预生成互斥反向态）
    //不动渲染（画面归预生成动画，浮层已被 tick 闸拦停）。进参数化形态无渲染动作
    //（首个插值档懒生成）
    void mPost3DResultPanel::slot_realtimeModeChanged(int mode)
    {
        if (_realtimeAnimWidget == nullptr) return;
        //【引擎合一】帧形态引擎态在播 → 形态换挡=用户主动语义，会话播放器 pause 保留
        //当前帧（widget quietStop 已清引擎态；重播=面板重新分诊）。
        //【unify-anim-playback】本收口形态无关：参数化引擎档同链（enginePlayback 门+
        //_realtimeEngineActive 清位+会话 pause）
        if (_realtimeEngineActive)
        {
            _realtimeEngineActive = false;
            REBUILD_PostRend* modeRend = getCVM->getPostRenderByViewName(_curViewName);
            if (modeRend != nullptr && modeRend->getPostRender() != nullptr)
                modeRend->getPostRender()->pause();
        }
        if (mode != static_cast<int>(mPostRealtimeAnimWidget::AnimMode::Frame)) return;
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;
        auto postRender = postRend->getPostRender();
        if (postRender == nullptr) return;
        if (postRender->displayMode() == mxr::DisplayMode::ParametricAnimation
            && postRender->playbackState() != mxr::PlaybackState::Playing)
        {
            postRender->stop();
            //stop 冻结口径不清插值形变残留（实例滞留 deform_scale×_deformFactor 中间值，
            //切瞬态帧动画逐帧重推=参数化残留与瞬态帧两动画混合渲染），此处按既定系数
            //复位：未变形武装态改 applyRealtimeUndeformedShape（重置零保留武装，直接
            //restore 会清武装丢用户构形选择，判据同 reassertRealtimeUndeformedShape），
            //非武装态走 restoreRealtimeDeformedShape 权威链
            if (_realtimeAnimWidget->settings().shape == mPostRealtimeAnimWidget::ShapeMode::Undeformed)
                applyRealtimeUndeformedShape(postRend);
            else
                restoreRealtimeDeformedShape(postRend);
        }
    }

    //---- FR-13 未变形构形真接入（D-05 升格，渲染侧三件+槽）----
    //构形置零（未变形档渲染写）：既定系数记录=不动 guidata（变形面板权威值零改动，
    //恢复时按其现值走 applyPostDeformation 权威链）；写门面 setDeformationScale(0,0,0)
    //（h:188，会话单副本+全实例扇出）+当前帧 queryProxy 同步置零（置零先例
    //mPostDeformation.cpp:92-93 同款双写）；deformationChanged 广播（h:457）由门面
    //照常触发，测量标注等消费方自动跟随。OSG 按需渲染，纯状态写入后尾补 updatePaint()
    //（F1 口径，slot_realtimeInterpolationChanged 同款惯例先例 mPostDeformation.cpp:191）
    void mPost3DResultPanel::applyRealtimeUndeformedShape(REBUILD_PostRend* postRend)
    {
        if (postRend == nullptr)
            return;
        auto postRender = postRend->getPostRender();
        if (postRender == nullptr)
            return;
        if (auto dataProxy = postRender->frameProxy(postRender->currentFrame()))
        {
            if (auto queryProxy = dynamic_cast<mxr::IPostRendQueryDataProxy*>(dataProxy->getRendQueryDataProxy()))
                queryProxy->setDeformationScale(QVector3D(0, 0, 0));
        }
        postRender->setDeformationScale(QVector3D(0, 0, 0));
        postRend->updatePaint();
    }

    //恢复既定系数（切回"变形后"/退出工具栏/结果切换/面板析构统一出口）：走变形控制
    //权威链 applyPostDeformation（既定系数=guidata->_deformFactor 现值+缩放策略/初始
    //构型档/图例重算全套照常，updatePaint 内建）+清武装
    void mPost3DResultPanel::restoreRealtimeDeformedShape(REBUILD_PostRend* postRend)
    {
        _undeformedArmedRend.clear();
        if (postRend == nullptr)
            return;
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr)
            return;
        applyPostDeformation(postRend, guidata);
    }

    //云图重绘链重断言：applyPostDeformation 每次重绘按既定系数覆盖渲染态（slot_showCloud/
    //渐进装载补绘两处调用点），未变形武装期须紧随其后重写置零，否则首次切帧/重绘即失效；
    //非武装态/会话已换（QPointer 失效）/构形会话已回"变形后"→零动作（两处调用点插入
    //恒为一次指针比较，重绘链零回归）
    void mPost3DResultPanel::reassertRealtimeUndeformedShape(REBUILD_PostRend* postRend)
    {
        if (_undeformedArmedRend != postRend)
            return;
        if (_realtimeAnimWidget == nullptr
            || _realtimeAnimWidget->settings().shape != mPostRealtimeAnimWidget::ShapeMode::Undeformed)
            return;
        applyRealtimeUndeformedShape(postRend);
    }

    //构形切换渲染收口（控件条 shapeChanged，D-05 升格 FR-13）：未变形=置零武装；
    //变形后=恢复既定系数+清武装。纯状态写入不触播放链（录制 playbackState=Stopped 期/
    //预生成互斥组合均不受扰——与四路协议面板收口同构，互斥闸不在此路径）
    void mPost3DResultPanel::slot_realtimeShapeChanged(int mode)
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr)
            return;
        if (mode == static_cast<int>(mPostRealtimeAnimWidget::ShapeMode::Undeformed))
        {
            _undeformedArmedRend = postRend;
            applyRealtimeUndeformedShape(postRend);
        }
        else
            restoreRealtimeDeformedShape(postRend);
    }

    //实时动画 v1.1：录制发起广播接收端——播放中的浮层按 v1 停止语义让路自停（停表+
    //回起点），画面与逐帧控制权完整让给录制链。广播点在录制入口引擎调用之前且先于
    //录制簿记置位（直连同步执行）：让路切帧不受反向闸拦截，也不会落在录制逐帧走查中途；
    //暂停态浮层不动（用户手动操作由 tick 闸兜底拦停）
    void mPost3DResultPanel::slot_realtimeRecordingStarted()
    {
        if (_realtimeAnimWidget == nullptr) return;
        if (!_realtimeAnimWidget->isPlaying()) return;
        //P6-1 审计修复：让路改 yieldForRecording——仅停表+浮层视觉归位（不发
        //frameIndexChanged）。旧 stopPlayback 无条件回帧 0（emit=true）触发切帧全链：
        //帧 0 未装载时兜底后台装载的 frameReady 补绘落在录制两步走查之间重绑帧 0
        //（成片错帧）；配合两处 frameReady 回调的 isRecordingActive 守卫（第二道）收口。
        //停止钮"停止回起点"全链语义不变（stopPlayback 保留）
        _realtimeAnimWidget->yieldForRecording();
    }

    void mPost3DResultPanel::slot_planishToggled(bool checked)
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        guidata->_cloudSmooth = checked;
        slot_showCloud();
    }

    void mPost3DResultPanel::slot_planishIndexChanged(int index)
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        guidata->_cloudSmooth = (index == 0);
        slot_showCloud();
    }

    void mPost3DResultPanel::updatePlanishEnabled()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        QString postName = postRend->getPostDataName();

        QString varName = _comboVariable->currentText();
        if (varName.isEmpty()) return;

        int varType = q3VariableType(postName, varName);
    }

    void mPost3DResultPanel::updateResultInfoGUI()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
        if (postRend == nullptr) return;

        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        QString postname = postRend->getPostDataName();

        //获取GUI数据
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr)
            return;

        //【用户缺陷修复轮·切型丢变量 2026-11-20】待生效云图变量保持：面板变量选择为
        //延迟应用语义（markCloudDirty，slot_chooseVariable 尾），guidata 侧仍为上次
        //应用值——本回填（浮层停机补发链等触发）原样按 guidata 重建会把它复位为旧值
        //且尾部落脏清零=待生效选择被静默丢弃（复现：设变量→浮层切线性/停播→下拉复位）。
        //脏标在位且当前选择可保留时，重建后恢复用户选择并保留脏标（延迟应用语义不变，
        //下次整幅重绘/应用渲染照常生效）；变量不在表（切工况等列表已变）时维持现状丢弃
        const bool pendingVarKeep = _cloudParamDirty;
        const QString pendingVarName = _comboVariable->currentText();
        //【用户缺陷修复轮四·分量错位 2026-11-20】待生效分量/层/复数同步捕获：脏标在位时
        //三件控件态=用户真实选择，guidata 账面=上次应用值——下方回填原按账面重建分量/
        //层列表并回写选中项，待生效分量选择被静默复位（§11 只保住了变量名）。复位后的
        //分量随应用链（参数化承载先应用/应用渲染/整幅重绘）进读数身份=颜色落在账面分量
        //而非用户所选分量（复现：设变量→浮层切线性→点播放，颜色跳变为非当前分量色，
        //见 05-实施记录 §14 根因）。捕获在重建前，恢复门见下方各重建点
        const QString pendingCompoName = _comboComponent->currentText();
        const QString pendingLayerName = _comboLayer->currentText();
        const QString pendingComplexName = _comboComplex->currentText();

        _comboCase->blockSignals(true);
        _comboVariable->blockSignals(true);
        _comboComplex->blockSignals(true);
        _comboFrame->blockSignals(true);
        _comboComponent->blockSignals(true);
        _comboLayer->blockSignals(true);
        _comboRangeMode->blockSignals(true);
        _legendMax->blockSignals(true);     //图例边界行：visibilityToggled/resetClicked 随回填屏蔽
        _legendMin->blockSignals(true);
        _interpSmoothChoice->blockSignals(true);
        _spinOrder->blockSignals(true);
        _interpSpacingChoice->blockSignals(true);
        _lineEditX->blockSignals(true);
        _lineEditY->blockSignals(true);
        _lineEditZ->blockSignals(true);
        _sliderDiffuse->blockSignals(true);
        _sliderAmbient->blockSignals(true);
        _sliderMirror->blockSignals(true);
        _checkCornerData->blockSignals(true);
        _editInlineDeformCoef->blockSignals(true);
        _objectTypeCombo->blockSignals(true);
        _comboCoordSystem->blockSignals(true);
        _checkTrackingCoord->blockSignals(true);
        _checkMidsideValues->blockSignals(true);
        _comboSmoothMethod->blockSignals(true);
        _checkAcrossParts->blockSignals(true);
        _checkVariationEnabled->blockSignals(true);
        _editVariationLimit->blockSignals(true);
        _filterRow->blockSignals(true);     //三段行：modeChanged 随回填屏蔽（启用规则内部仍生效）
        _legendRangeChoice->blockSignals(true);

        _comboCase->clear();
        //派生工况拼接：guidata 缓存可能早于生成时刻（其它视口），postDB 现查补齐
        QStringList caseItems = guidata->_cloudCases;
        const QStringList derivedCaseItems = q3DerivedCaseNames(postname);
        for (const QString& derived : derivedCaseItems)
        {
            if (!caseItems.contains(derived))
                caseItems.append(derived);
        }
        _comboCase->addItems(caseItems);
        _comboCase->setCurrentText(guidata->_cloudCase);
        _comboVariable->clear();
        _comboVariable->addItems(guidata->_cloudVarNames);
        _comboVariable->setCurrentText(guidata->_cloudVarName);
        //【用户缺陷修复轮·切型丢变量】待生效变量恢复（捕获于函数头；列表含该名才恢复
        //——同数据上下文内回填不再弹回用户选择，跨上下文回填维持现状丢弃语义）
        bool pendingVarRestored = false;
        if (pendingVarKeep && !pendingVarName.isEmpty()
            && _comboVariable->findText(pendingVarName) >= 0)
        {
            _comboVariable->setCurrentText(pendingVarName);
            pendingVarRestored = (guidata->_cloudVarName != pendingVarName);
        }
        //【用户缺陷修复轮四·分量错位】变量实际切换（≠账面）标记：分量/层列表需按待生效
        //变量重列（见下方分量/层重建点），否则列表仍为账面变量的分量集，待生效分量恢复
        //门 findText 恒失配=恢复空转
        const bool pendingVarSwitched = pendingVarRestored;
        //【用户缺陷修复轮四·分量错位】待生效复数恢复（列表本段不重建，findText 门同款；
        //列表无该名=跨上下文维持账面丢弃语义）
        if (pendingVarKeep && !pendingComplexName.isEmpty()
            && _comboComplex->findText(pendingComplexName) >= 0)
        {
            _comboComplex->setCurrentText(pendingComplexName);
            if (pendingComplexName != guidata->_cloudComplex)
                pendingVarRestored = true;
        }
        else
        {
            _comboComplex->setCurrentText(guidata->_cloudComplex);
        }
        //【用户缺陷修复轮四·分量错位】分量/层列表源裁定（提前到复数可用态回填前：两态
        //同源对齐）：待生效变量已切换（≠账面）→ 分量/层列表按待生效变量重列（与
        //slot_chooseVariable 级联同源 q3VariableCompos/q3VariableLayer），否则待生效分
        //量名不在账面列表内=下方恢复门恒失配；查询空/失败（跨上下文）回落账面列表=恢
        //复丢弃语义。层/复数可用态同源对齐（下方 setDisabled 的账面旗随待生效变量修正
        //——待生效变量无层而列表留旧层名时，应用链会把旧层名读进身份=同族错位）
        QStringList compoSources = guidata->_cloudCompos;
        QStringList layerSources = guidata->_cloudLayerNames;
        bool pendingHaveComplex = guidata->_cloudHaveComplex;
        bool pendingHaveLayer = guidata->_cloudHaveLayer;
        if (pendingVarKeep && pendingVarSwitched && !pendingVarName.isEmpty()
            && pendingVarName != QString("SolidColor"))
        {
            const QStringList pendingCompos = q3VariableCompos(postname, pendingVarName);
            if (!pendingCompos.isEmpty())
                compoSources = pendingCompos;
            QStringList pendingLayersQuery = q3VariableLayer(postname, pendingVarName);
            if (!pendingLayersQuery.isEmpty())
            {
                pendingLayersQuery.sort();
                layerSources = pendingLayersQuery;
            }
            pendingHaveLayer = !pendingLayersQuery.isEmpty();
            pendingHaveComplex = pendingHaveLayer && !pendingCompoName.isEmpty()
                && q3IsVarCompoComplex(postname, pendingVarName, componentQueryText(pendingCompoName));
        }
        //【用户缺陷修复轮四·分量错位】复数可用态随待生效变量/分量对齐（账面旗仅对未
        //切换变量成立，见上方 pendingHaveComplex 推导）
        _comboComplex->setDisabled(!pendingHaveComplex);
        _comboFrame->clear();
        _comboFrame->addItems(guidata->_cloudFrames);
        _comboFrame->setCurrentIndex(guidata->_cloudFrameIndex);
        //实时动画 v1.2（观察项 A 驱动点扩展+setCurViewName 跨视口语义接续）→ v1.4 常显：
        //帧表重建→单动源互斥旗置回+挂载/禁用域/帧范围/帧时间轴刷新（无结果/单帧停播+
        //禁用态，工具栏不消失，D-08）。内部 _comboFrame 对齐走"取回旧态恢复"式
        //blockSignals，不解除本函数外层阻塞
        _animDeletePending = true;
        updateRealtimeAnimEnabled();

        _comboComponent->clear();
        //A1：guidata 存查询名，下拉承显示名（映射随当前坐标系类型）；列表源裁定见上方
        //分量源推导块（待生效变量切换=按待生效变量重列，此处只消费 compoSources）
        QStringList restoreCompos;
        restoreCompos.reserve(compoSources.size());
        for (const QString& cn : compoSources)
            restoreCompos << componentDisplayText(cn);
        _comboComponent->addItems(restoreCompos);
        _comboComponent->setCurrentText(componentDisplayText(guidata->_cloudCompo));
        //【用户缺陷修复轮四·分量错位】待生效分量恢复（脏标在位且列表含该名才恢复；
        //与账面不同时计入脏标保留判定——延迟应用语义对分量维度同样成立）
        if (pendingVarKeep && !pendingCompoName.isEmpty()
            && _comboComponent->findText(pendingCompoName) >= 0)
        {
            _comboComponent->setCurrentText(pendingCompoName);
            if (componentQueryText(pendingCompoName) != guidata->_cloudCompo)
                pendingVarRestored = true;
        }
        _comboLayer->clear();
        _comboLayer->addItems(layerSources);
        _comboLayer->setCurrentText(guidata->_cloudLayerName);
        //【用户缺陷修复轮四·分量错位】待生效层恢复（门/语义同分量）
        if (pendingVarKeep && !pendingLayerName.isEmpty()
            && _comboLayer->findText(pendingLayerName) >= 0)
        {
            _comboLayer->setCurrentText(pendingLayerName);
            if (pendingLayerName != guidata->_cloudLayerName)
                pendingVarRestored = true;
        }
        _comboLayer->setDisabled(!pendingHaveLayer);
        int index = guidata->_rangeIndex;
        _comboRangeMode->setCurrentIndex(index);
        //图例边界行回填：值域文本 + 眼睛显隐（编辑/复位启停随图例范围档统一刷新，
        //见下方 _legendRangeChoice 回填后的 refreshLegendBoundEditState）
        _legendMax->lineEdit()->setText(MxFunctions::mNumberToString(guidata->_cloudMaxValue, 'f', 12));
        _legendMin->lineEdit()->setText(MxFunctions::mNumberToString(guidata->_cloudMinValue, 'f', 12));
        _legendMax->setValueVisible(guidata->_cloudShowMaxLine);
        _legendMin->setValueVisible(guidata->_cloudShowMinLine);
        _interpSmoothChoice->setCurrentIndex(guidata->_cloudDiscrete);
        _interpSpacingChoice->setCurrentIndex(guidata->_cloudIsEquivariance);
        _spinOrder->setValue(guidata->_cloudDiscreteNum);

        //云图变量：角点数据 + 内联变形系数（等比例取 X 分量）
        _checkCornerData->setChecked(guidata->_useCornerData);
        QVector3D deformFactor = guidata->_deformFactor;
        if (deformFactor.isNull())
            deformFactor = QVector3D(1, 1, 1);
        _editInlineDeformCoef->setText(MxFunctions::mNumberToString(deformFactor.x(), 'f', 6));

        //对象及坐标系（渲染TODO，仅回填）；类型下拉回填后联动范围控制器与拾取条默认文案。
        //2026-11-18 口径：范围选项弹窗已下线，回填恒回默认"所有X"（旧会话持久化的
        //"通过材料"等范围文本不再回显）；拾取数据为进程态，回填/切 case 不带旧上下文
        _objectTypeCombo->setCurrentText(guidata->_renderObjectType);
        _btnObjectScope->setObjectType(_objectTypeCombo->currentIndex() == 0 ? 0 : 1);
        _btnObjectScope->setScope(1);
        if (_objectPickController != nullptr)
        {
            _objectPickController->displayData(PickWidgetData{});
            _objectPickController->setDefultTip(_btnObjectScope->scopeText());
        }
        //P3：坐标系候选=全局+用户坐标系记录（hub 单一源），选中恢复 guidata 持久值
        refreshCoordSystemCandidates(true);
        _checkTrackingCoord->setChecked(guidata->_useTrackingCoord);
        _checkMidsideValues->setChecked(guidata->_midsideValues);

        //数据处理
        if (!guidata->_smoothMethod.isEmpty())
            _comboSmoothMethod->setCurrentText(guidata->_smoothMethod);
        else
            _comboSmoothMethod->setCurrentIndex(0);
        //跨部件：磨平方式=无时禁用但保留勾选（同原型；启用条件与 slot_chooseSmoothMethod 同口径）
        _checkAcrossParts->setEnabled(_comboSmoothMethod->currentText() != QString("无"));
        _checkAcrossParts->setChecked(guidata->_smoothAcrossParts);
        if (_planishFold != nullptr && _variationRow != nullptr)
            _planishFold->setRowVisible(_variationRow, _comboSmoothMethod->currentText() == QString("高级磨平"));
        _checkVariationEnabled->setChecked(guidata->_smoothVariationEnabled);
        _editVariationLimit->setText(MxFunctions::mNumberToString(guidata->_smoothVariationLimit, 'f', 6));
        _editVariationLimit->setEnabled(guidata->_smoothVariationEnabled);
        //数值过滤回填（V1.3 三段行）：模式按持久化规则映射（大于/小于/之间；
        //旧会话"等于"等未收录规则回退"无"），左右值取持久化边界（未开启过滤保持现值）
        if (guidata->_filterOpen && guidata->_filterRule == QString("大于"))
            _filterRow->setMode(MxFunctions::mValueFilterRow::Greater);
        else if (guidata->_filterOpen && guidata->_filterRule == QString("小于"))
            _filterRow->setMode(MxFunctions::mValueFilterRow::Less);
        else if (guidata->_filterOpen && guidata->_filterRule == QString("之间"))
            _filterRow->setMode(MxFunctions::mValueFilterRow::Between);
        else
            _filterRow->setMode(MxFunctions::mValueFilterRow::None);
        if (guidata->_filterOpen)
        {
            _filterRow->setLeftText(MxFunctions::mNumberToString(guidata->_filterMin, 'f', 6));
            _filterRow->setRightText(MxFunctions::mNumberToString(guidata->_filterMax, 'f', 6));
        }

        //图例范围（渲染TODO，仅回填；共框单选组按文本定位）
        _legendRangeChoice->setCurrentText(guidata->_legendRange.isEmpty()
            ? QString("逐帧") : guidata->_legendRange);
        //上下限编辑/复位启停随回填档位统一刷新（回填不触发切换槽，需显式调）
        refreshLegendBoundEditState();

        //信息标签按钮状态跟随当前视口（同渲染图例：隐藏态按钮变"显示"并禁用其余；
        //setText/setDisabled 不触发 clicked，无需 blockSignals；用户定案保留该功能）
        _btnLabelHide->setText(guidata->_cloudInfoLabelVisible ? QString("隐藏") : QString("显示"));
        _btnLabelReset->setDisabled(!guidata->_cloudInfoLabelVisible);
        _btnLabelCustom->setDisabled(!guidata->_cloudInfoLabelVisible);

        this->updateInformation();

        _caseInfos = guidata->_caseInfos;

        const QStringList parts = guidata->_lightPos.split(',');
        if (parts.size() == 3)
        {
            _lineEditX->setText(parts.at(0));
            _lineEditY->setText(parts.at(1));
            _lineEditZ->setText(parts.at(2));
        }

        if (guidata->_lightType == 1)
        {
            _comboLightPos->setCurrentIndex(0);
            _lineEditX->setEnabled(false);
            _lineEditY->setEnabled(false);
            _lineEditZ->setEnabled(false);
        }
        else
        {
            _comboLightPos->setCurrentIndex(1);
            _lineEditX->setEnabled(true);
            _lineEditY->setEnabled(true);
            _lineEditZ->setEnabled(true);
        }
        _sliderAmbient->setValue(guidata->_lightAmbient);
        _sliderDiffuse->setValue(guidata->_lightDiffuse);
        _sliderMirror->setValue(guidata->_lightMirror);

        _comboCase->blockSignals(false);
        _comboVariable->blockSignals(false);
        _comboComplex->blockSignals(false);
        _comboFrame->blockSignals(false);
        _comboComponent->blockSignals(false);
        _comboLayer->blockSignals(false);
        _comboRangeMode->blockSignals(false);
        _legendMax->blockSignals(false);
        _legendMin->blockSignals(false);
        _interpSmoothChoice->blockSignals(false);
        _spinOrder->blockSignals(false);
        _interpSpacingChoice->blockSignals(false);
        _lineEditX->blockSignals(false);
        _lineEditY->blockSignals(false);
        _lineEditZ->blockSignals(false);
        _sliderDiffuse->blockSignals(false);
        _sliderAmbient->blockSignals(false);
        _sliderMirror->blockSignals(false);
        _checkCornerData->blockSignals(false);
        _editInlineDeformCoef->blockSignals(false);
        _objectTypeCombo->blockSignals(false);
        _comboCoordSystem->blockSignals(false);
        _checkTrackingCoord->blockSignals(false);
        _checkMidsideValues->blockSignals(false);
        _comboSmoothMethod->blockSignals(false);
        _checkAcrossParts->blockSignals(false);
        _checkVariationEnabled->blockSignals(false);
        _editVariationLimit->blockSignals(false);
        _filterRow->blockSignals(false);
        _legendRangeChoice->blockSignals(false);

        //回填后面板与 guidata 对齐：未应用的修改随之丢弃（回填语义，同旧版"改了没回车"），清"待应用"提示。
        //离散三件套同样清位：guidata 可能是未动过控件的默认值，重放会覆盖该视口渲染
        //会话默认态——恢复链的离散回填不生效是与旧版一致的既有缺口，不在本次范围。
        //【用户缺陷修复轮·切型丢变量】待生效变量已恢复时保留脏标（延迟应用语义不变：
        //下一次整幅重绘/应用渲染顺带生效；guidata 未变的恢复=幂等选择，脏标照常清零）
        _rangeEditPending = false;
        _discreteEditPending = false;
        //角点门在 blockSignals 解除后刷新：回填的变量若非角点变量，程序性撤勾
        //经 toggled 槽清 guidata（角点勾选态不允许跨变量残留）
        refreshCornerDataGate();
        //跟踪门同口径（2026-11-21）：回填的坐标系若非自定义直角系（全局/柱/
        //球/记录已删），程序性撤勾经 toggled 槽清 guidata+标脏，登记回静态系
        refreshTrackingCoordGate();
        //【用户缺陷修复轮·切型丢变量】待生效变量已恢复时保留脏标（延迟应用语义不变：
        //下一次整幅重绘/应用渲染顺带生效；guidata 未变的恢复=幂等选择，脏标照常清零）
        //（合并解析：远端门刷新为增量功能保留；无条件 setCloudDirty(false) 以本条件版
        //取代——无条件清脏会使"切型丢变量"回归，见 1946f6fb0）
        if (!pendingVarRestored)
            setCloudDirty(false);
    }

    void mPost3DResultPanel::applyResultToViewports(const QStringList& views, const QString& postname)
    {
        updateResultView(views, postname);
    }

    void mPost3DResultPanel::updateResultView(QStringList views, QString postname)
    {
        //先单遍抓稳全部渲染器再统一应用：clearViewport3D 会 take+insert _viewports
        //并销毁旧私有数据，边迭代边应用会使后续按名查找落在被重组的哈希上
        //（表现为查不到渲染器/迭代失效），故指针采集与应用两阶段分离
        QList<QPair<QString, REBUILD_PostRend*>> rends;
        const QList<QWidget*> subs = getCVM->getSubWindows();
        for (QWidget* w : subs)
        {
            auto* p = getCVM->getViewportPrivate(w);
            if (p == nullptr) continue;
            auto* rend = dynamic_cast<REBUILD_PostRend*>(p->getRendWidget());
            if (rend != nullptr)
            {
                rends.append({ p->getViewportName(), rend });
            }
        }
        for (int i = 0; i < views.size(); i++)
        {
            REBUILD_PostRend* postRend = nullptr;
            for (const auto& pair : rends)
            {
                if (pair.first == views[i]) { postRend = pair.second; break; }
            }
            if (postRend != nullptr)
            {
                //在视口部件原生的渲染器上绑定库名并经面板级联刷新。不得走
                //clearViewport3D：它会以裸 new REBUILD_PostRend 替换私有数据中的
                //渲染器，新对象未接入视口部件的显示表面，后续级联全部落在不可见
                //的悬空渲染器上（视口空白）；该方法其余调用点均已废弃（同因）
                postRend->setPostDataName(postname);
                update3DResultPanel(views[i]);
            }
        }
        // 结果更新/会话恢复应用把结果名绑到当前模型的视口：同样登记模型持有
        //（同一模型换绑了别的结果名时，两个名字都归它，删除时一并回收）
        bindPostResultToModel(postname, getCVM->getModelData()->getModelDataID());
    }

    void mPost3DResultPanel::setDefaultDiscreteOrder(int order)
    {
        _spinOrder->setValue(order);
    }

    void mPost3DResultPanel::slot_changedFrame(int f)
    {
        //MXR_LOG_ERROR("FrameChanged %d", f);
        REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderByViewName(_curViewName);
        if (rebuildPostRend == nullptr) return;

        auto  postRender = rebuildPostRend->getPostRender();
        if (postRender == nullptr) return;

        QString postName = rebuildPostRend->getPostDataName();

        postRender->updateAllModelOperate(ShowSolidColor);

        //获取GUI数据
        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(rebuildPostRend);
        if (guidata == nullptr) return;

        //存储工况
        guidata->_cloudCase = _comboCase->currentText();
        //获取帧
        int fi = f;
        bool isNew = false;
        //捕获上一帧号（用于失效单元增量显隐对比），在覆盖 _cloudFrame 之前取值
        int lastFi = guidata->_cloudFrame;
        if (fi != guidata->_cloudFrame)
            isNew = true;
        guidata->_cloudFrame = fi;
        //获取变量
        QString varstr = _comboVariable->currentText();
        guidata->_cloudVarName = varstr;
        //伪变量SolidColor：不读取结果数据，按部件自身颜色显示。
        //2026-11-23 退役（模型颜色工具栏承载基色显示）后正常路径恒 false——
        //守卫保留仅拦存量会话恢复带回的旧 _cloudVarName（legacy 防御；本文件
        //slot_showCloud 主链与快照重放链两处同款）
        const bool isSolidColor = (varstr == QString("SolidColor"));
        //模型颜色显示态（同 slot_showCloud 判据）：切帧/播放尾处理在云图未应用时
        //不得走云图值域与着色分支（旧版靠变量名==SolidColor 天然分流，退役后改此判据）
        const bool plainModelColor = isSolidColor || !guidata->_cloudRenderApplied;

        //获取分量
        QString compostr = _comboComponent->currentText();
        //A1：反查文件分量名（柱/球系下拉显示 R/T/Z…）——登记/缓存键/guidata 全用查询名
        compostr = componentQueryText(compostr);
        guidata->_cloudCompo = compostr;
        //获取层
        QString layerstr = _comboLayer->currentText();
        guidata->_cloudLayerName = layerstr;
        //获取复数
        bool isdisp = false;
        QString complexstr;
        if (_comboComplex->isEnabled())
        {
            complexstr = _comboComplex->currentText();

            if (guidata->_cloudComplex != complexstr)
                isdisp = true;
        }
        guidata->_cloudComplex = complexstr;
        //根据是否切换帧获取数据

        //获取后处理数据库名称
        QString postname = rebuildPostRend->getPostDataName();

        // P3：坐标系随选择传入（全局坐标系=Global；值层按登记旋转/柱球逐节点基）
        QString coordinateName = q3BridgeCoordinateName(guidata->_renderCoordSystem);
        QVector<double> userCoord{};
        // T7 跟踪态（2026-11-21 云图"使用跟踪坐标"）：切帧链与主链同口径——
        // 逐帧重登记时携带跟踪态，值层按帧拟合随动系（切帧自动跟随）
        const bool trackActive = guidata->_useTrackingCoord
            && q3TrackCoordApplicable(guidata->_renderCoordSystem);
        const QList<int> trackNodes = trackActive ? trackAnchorNodeIds(postname) : QList<int>();

        ////显示（X1 件2：文件路径源改 _postInitFiles 名键映射）

        QString postPathName = _postInitFiles.value(postname);

        // 磨平态（2026-11-25"简单磨平"接回值层，同 slot_showCloud 口径）：磨平改变
        // 值域类型与数值，切帧重登记必须带同一磨平态
        const bool needPlanish = _comboSmoothMethod->currentIndex() >= 1 && _comboSmoothMethod->isEnabled();

        // S6 读数缓存命中门（段c，同 slot_showCloud 口径；磨平维度入键——开关磨平后
        // 切回已读帧必须换身份重登记，否则该帧滞留旧磨平态的登记）：同帧回看/切帧
        // 回跳直复用既有 _resultDatas 表（同帧表键），首次读照旧；失败路径早退不登记
        const bool _readCacheEligible = !plainModelColor;
        const bool _readBranchMxdbOld = _readCacheEligible;   // X1 件2：新格式为唯一供源（601/602），getDataFlag 恒真
        const QString _readCacheKey = postPathName + QStringLiteral("|") + QString::number(fi);
        const QString _readIdentity = QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8")
            .arg(_readBranchMxdbOld ? QStringLiteral("mxdbold")
                 : QStringLiteral("thread"))
            .arg(varstr, compostr, complexstr, layerstr)
            .arg(coordinateName)   // A1：坐标系维度入键（换系重读）
            .arg(q3TrackScopeSignature(trackActive, trackNodes))   // 跟踪维度（2026-11-21）：切跟踪开关/换拾取部件必换身份
            .arg(needPlanish ? 1 : 0);   // 磨平维度（2026-11-25）
        bool readCacheHit = false;
        // 缓存门域类型出参承载（门只判值表非空与域类型就绪，出参无下游消费）
        int readGateFlag = -1;
        if (_readCacheEligible
            && _cloudReadIdentityByKey.value(_readCacheKey) == _readIdentity
            && q3FrameResultType(postname, fi) >= 0
            && !q3ResultDataByFrameID(postname, fi, readGateFlag).isEmpty()
            && q3ResultVarNameByFrameID(postname, fi) == expectedResultVarName(varstr, compostr))
        {
            readCacheHit = true;
            qDebug() << "[CloudFrame] readData(cache-hit) frame=" << fi << "var=" << varstr;
        }

        //派生工况帧：内存值块免文件读 + 变量守卫（同 slot_showCloud，见
        //guardDerivedFrameVariable：帧上有请求的块就补登记放行）
        const bool derivedFrame = q3IsDerivedFrame(postname, fi);
        if (derivedFrame && !plainModelColor
            && !guardDerivedFrameVariable(postname, fi, varstr, compostr, layerstr, complexstr,
                _comboComplex->isEnabled(), coordinateName, q3ResultVarNameByFrameID(postname, fi)))
            return;

        // V2 值登记（P4-b 批0 T5）原段已删（2026-11-20，同 slot_showCloud 的孪生段）：
        // 派生帧值选择随物化即刻登记（引擎 appendDerivedValues 两级+varType），此处
        // 切帧期补登记属历史兜底——此前以拼名+未装载 ValueView 的 -1 覆写两级登记，
        // 随后任何纪元触发（变量切换 bump）的实例重验在 ensureRawValue 里按
        // frameResultType==-1 烘全哨兵=切帧云图冻结（图例走 queryMinMax 值块极值
        // 兜底不依赖登记故照常变——真机"图例变云图不变"）。守卫（上方 derivedFrame
        // 分支）读的登记即引擎登记，纯色路径本就不登记，口径均不变。

        if (!plainModelColor && !readCacheHit && !derivedFrame)
        {
            mIMxdbFile1* mxdbReader = new mIMxdbFile1;
            mxdbReader->setInitFileName(_postInitFiles.value(postname));
            bool readOk = false;
            if (varstr == "ElementNodalForce")
            {
                readOk = mxdbReader->readCloudData(postname, fi, varstr, compostr);
            }
            else
            {
                readOk = mxdbReader->readCloudData(postname, fi, varstr, compostr, layerstr, complexstr, coordinateName, userCoord, false, false, trackActive, trackNodes, needPlanish);
            }
            delete mxdbReader;
            if (!readOk)
            {
                report3DReadFailure(fi, varstr, compostr, postPathName);
                return;
            }
        }
        // X1 件2：旧格式 mMxdbThread 值读分支随 201/202 断供删（同 slot_showCloud）。

        // S6 读数身份登记（段c，同 slot_showCloud：失败路径早退不登记）
        if (!plainModelColor && !readCacheHit)
            _cloudReadIdentityByKey[_readCacheKey] = _readIdentity;

        // X1 件2：失效单元面分类链随 db 模型族退役销账（X0 concern 2/4 既裁）。
        //变形变量非默认时按其矢量场覆盖位移哈希（须在建帧代理前：代理创建时物化位移数据）
        applyDeformVariableField(rebuildPostRend, guidata);

        // S5 门面直接替换：三连调残余收敛 attachModel+seekFrame（同链一口径）
        // S6 段a：探针代理省略（同 slot_showCloud 口径：工厂空判等价式现取替代，
        // 下游 hostedCur=frameProxy(currentFrame) 现取不受影响）
        const bool frameReadable = q3FrameModelReady(postname, fi);
        if (!frameReadable)
        {
            // S6 帧装载回归诊断（2026-11-09）：同 slot_showCloud 口径，静默 return
            // 改显式透出（帧模型数据导入期缺失，非装载中，勿死等 frameReady）
            mGlobalSignals::getInstance()->outputMessageSig(2,
                QString("帧 %1 模型数据未装载（导入期读取失败或被跳过），请重新导入并查看调试日志").arg(fi), true);
            return;
        }
        MIOFile::attachPostModelDispatch(*postRender, postName, rebuildPostRend->getViewportName());   // T8：开关分派（v2→attachBridgeModel/缺省 old）
        // S5 D14 数据纪元：同 slot_showCloud 口径（切换处理 notifyDataChanged 驱动惰性重验）
        // S5 首绑/同帧重绘必须显式绑定：emit=true 绕过同帧去重——异步装载完成后的重入
        // seek(fi) 会命中"同帧&&就绪→零动作"分支跳过 bind，实例保持隐藏=模型不显示；
        // 同帧变量切换也依赖此路径触发纪元重验（bind→revalidateIfStale 工厂重读新值）
        //【播放中延迟应用 2026-11-23】播放会话中延迟的值身份纪元 bump 在此消费
        //（slot_showCloud 同款对偶点；本链同读面板当前选择去绑定帧）
        // 兜底与 slot_showCloud 的 !seekOk 兜底门同口径（2026-11-16 收敛至 armFrameLoadFallback 统一维护）
        consumePendingDataEpochBump(postRender.get());
        const bool seekOk = postRender->seekFrame(fi, mxr::FrameChangeSource::UserSeek, true);
        if (!seekOk)
        {
            // 渐进装载兜底：同 slot_showCloud 口径，收敛至 armFrameLoadFallback 统一维护
            armFrameLoadFallback(fi, postRender.get());
            return;
        }
        {
            QElapsedTimer _tDeformCF;//【临时诊断】播放卡顿段位测量，量完删除
            _tDeformCF.start();
            // 补推离散数，原因同 slot_showCloud 里的注释；setDisperedOrder 退役后
            // 改写 ColorLegend 的 Mask_DispersedOrder 段（同款单段补推）
            {
                mxr::ColorLegendParams _lg;
                _lg.updateMask = mxr::ColorLegendParams::Mask_DispersedOrder;
                _lg.dispersedOrder = guidata->_cloudDiscreteNum;
                PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
            }
            applyPostDeformation(rebuildPostRend, guidata);
        }
        //FR-13 未变形武装期重断言（渐进装载补绘同 slot_showCloud 口径，防切帧即失效）
        reassertRealtimeUndeformedShape(rebuildPostRend);

        //向量图跟随切帧：按 guidata 记录参数重读当前帧矢量场并重建（未应用/读场失败
        //保持既有箭头——切到无该变量数据的帧不闪断）
        refreshVectorPlotIfActive(rebuildPostRend, guidata);

        //截面剖切跟随切帧：随变形构型按当前帧位移场平移基点后重切（固定平面在世界系原位重切）
        refreshSectionCutIfActive(rebuildPostRend, guidata);

        mxr::PostFrameDataProxy* hostedCur = postRender->frameProxy(postRender->currentFrame());
        if (hostedCur == nullptr)
            return;   // 未装载帧：保持上一帧画面，不崩（装载完成重入见上方 !seekOk 兜底）
        mxr::IPostRendQueryDataProxy* query_proxy = dynamic_cast<mxr::IPostRendQueryDataProxy*>(hostedCur->getRendQueryDataProxy());
        if (query_proxy == nullptr)
            return;
        // P4-b 活跃组 T2b 换源：墙注册表改吃 q.rigidWalls()（终点位恒空复刻
        // 旧链生产行为，件内注记）；q 空回落旧 db 注册表直挂
        q3AppendRigidWallDatas(postname, query_proxy);
        // B1b(R18-2①) 刚体墙替代重放（R22-H1 恢复）：append 数据错过实例构建期
        // ImportOperate，改走 GUI 可达替代入口 ReplaceOnePartOperate 逐墙重建
        // partRender（幂等覆盖；渲染库修复落地后改回单发
        // UpdateAllRigidWallOperate(ImportOperate)，移交依赖不变）
        {
            std::set<QString> appendedWallNames;
            for (const QString& wallName : q3RigidWallNames(postname))
                appendedWallNames.insert(wallName);
            if (!appendedWallNames.empty())
                // S5 G5（D9 载体）：RigidWall=登记型——寻/登台账 id 后 updateObject
                // ReplaceOnePartOperate 逐墙重建（query_proxy 现读已含 append 数据）
                PostCommon::updateRigidWallOperate(postRender.get(), (int)mxr::ReplaceOnePartOperate,
                    appendedWallNames);
        }

        // S5 门面直接替换：绑定已由上方 attachModel+seekFrame 消化（原外壳
        // setRendCurrentFrameData 手造代理注入路径随移除集消亡）

        //显示自由节点
        // X1 件2：db 侧自由节点表随库族退役（V2 无自由节点数据口=渲染侧操作
        // 按现状恒空，known-diff 登记）；渲染操作保留维持面板开关链完整。
        if (guidata->_cloudShowFreeNode && !guidata->_cloudDeleteFreeNode)
        {
            postRender->updateAllModelOperate(ShowFreeNode);
        }
        else if (!guidata->_cloudShowFreeNode)
        {
            postRender->updateAllModelOperate(ClearFreeNode);
        }
        else if (guidata->_cloudDeleteFreeNode)
        {
            postRender->updateAllModelOperate(ClearFreeNode);
        }

#ifdef DEBUGRESULT
        QHash<int, double> result = modeldb->getResultDataByFrameID(fi);
        QList<int> keys = mViewportManager::getInstance()->getAllKeys(result);
        QVector<double> values = mViewportManager::getInstance()->getAllValues(result);
        QVector<double>::iterator max = std::max_element(std::begin(values), std::end(values));
        QVector<double>::iterator min = std::min_element(std::begin(values), std::end(values));
        double minValue = *min;
        double maxValue = *max;
#endif // DEBUG

        //TODO:数据读取完成,渲染窗口可接入变量数据
        // S5 F8 契约：托管代理现取+空判兜底（未装载帧保持上一帧，不崩）；判据键=目标帧 fi
        // （与 slot_showCloud 兜底门同口径，消除对 seek 后 currentFrame 时序的依赖）
        mxr::PostFrameDataProxy* hostedFrame = postRender->frameProxy(fi);
        if (hostedFrame == nullptr)
            return;
        mxr::IPostModelRenderDataProxy* model_proxy = dynamic_cast<mxr::IPostModelRenderDataProxy*>(hostedFrame->getModelRenderDataProxy());
        if (model_proxy != nullptr)
        {
            model_proxy->updateValue();
        }

        if (plainModelColor)
            postRender->getColorTableWindow()->setVisiable(false);
        else
        {
            // 只刷新图例窗数字（本函数无伴生的实例值域直调写入）
            mxr::ColorLegendParams _lg;
            _lg.updateMask = mxr::ColorLegendParams::Mask_ValueRangeWindowOnly;
            _lg.targetFrame = postRender->frameProxy(postRender->currentFrame())->getFrameID();
            _lg.valueMin = query_proxy->getCurrentMinData();
            _lg.valueMax = query_proxy->getCurrentMaxData();
            PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
        }

        {
            postRender->updateAllModelOperate(UpdateVariableValue);
        }
        {
            postRender->updateAllModelOperate(UpdateMinMax);
        }
        {
            rebuildPostRend->updatePaint();
        }

        //【极值显示冻结（cloud-panel-frame-sync 二期追加，FR-07 边界扩展）】同 slot_showCloud
        //口径：播放中（任一动源：会话 Playing 或浮层 isRealtimeAnimPlaying()）冻结图例范围
        //上/下限编辑框与"默认最大值/默认最小值"标签回写，面板停驻旧值；值域计算与渲染
        //驱动/guidata 真值写入照常，停机经停机同步链 updateResultInfoGUI 回填真值
        const bool frozenExtremes = (postRender->playbackState() == mxr::PlaybackState::Playing)
            || isRealtimeAnimPlaying();
        if (plainModelColor)
        {
            postRender->updateAllModelOperate(ShowSolidColor);
        }

        //获取变量类型
        int vartype = q3VariableType(postName, varstr);
        if (plainModelColor)
        {
            //模型颜色显示态切帧：帧绑定由上游完成，此处按当前模式重下发部件色
            //（覆盖表模型级权威，新帧代理构造期已重放——此处重传保证纹理随新帧实例上屏）
            mPostDisplayMenuFunction::getInstance()->applyModelColorMode(
                rebuildPostRend, postRender.get(), guidata);
        }
        else
        {
            // 部件隐藏集换源（2026-11-19，同 slot_showCloud 尾段口径）：渲染会话
            // 权威集为唯一真相；必须在 setPostAllPartVisual(true)（ShowAll 会清
            // 权威集）之前快照，随后回放恢复
            std::set<int> hideParts = postRender->hiddenParts();
            getCVM->setPostAllPartVisual(rebuildPostRend->getViewportName(), true);
            getCVM->setPostSomePartVisual(rebuildPostRend->getViewportName(), hideParts, false);
            // X1 件2：db 侧 setMeshPartVisual 镜像随库族退役删（同 slot_showCloud）。
            getCVM->updateAllPostView();

            //按决策表取值域（模式 × 图例范围：手动 → 全程 → 按模式取当前帧值域），取值前
            //先把模式下发给渲染会话。写入序列沿用原两分支：来源是"当前帧显示部件"时
            //多写一笔默认值域，其余只写图例窗数字
            const LegendRangeResult range = resolveDisplayRange(postname, varstr, compostr,
                layerstr, complexstr, query_proxy, model_proxy, postRender.get(), guidata);
            float minval = range.range.first;
            float maxval = range.range.second;

            _legendMax->lineEdit()->blockSignals(true);
            _legendMin->lineEdit()->blockSignals(true);
            if (!frozenExtremes)	//【极值显示冻结（cloud-panel-frame-sync 二期追加）】播放中跳过回写：面板停驻旧值，值域计算/渲染驱动照常
            {
                _legendMax->lineEdit()->setText(MxFunctions::mNumberToString(maxval, 'f', 12));
                _legendMin->lineEdit()->setText(MxFunctions::mNumberToString(minval, 'f', 12));
            }
            _legendMax->lineEdit()->blockSignals(false);
            _legendMin->lineEdit()->blockSignals(false);
            query_proxy->setCurrentMaxData(maxval);
            query_proxy->setCurrentMinData(minval);
            {
                mxr::ColorLegendParams _lg;
                _lg.updateMask = mxr::ColorLegendParams::Mask_ValueRangeWindowOnly;   // 只写图例窗显示
                if (range.source == LegendRangeSource::FrameVisibleParts)
                    _lg.updateMask |= mxr::ColorLegendParams::Mask_DefaultRange;   // 该来源沿用原"显示部件"分支的写入
                _lg.valueMin = minval;
                _lg.valueMax = maxval;
                PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
            }
            this->slot_setMostValue(false);
            guidata->_cloudMaxValue = maxval;
            guidata->_cloudMinValue = minval;

            // 设置云图着色值域（内部会联动刷新图例窗数字与刷新链）——旧 setMinMaxData 的等价写入
            {
                mxr::ColorLegendParams _lg;
                _lg.updateMask = mxr::ColorLegendParams::Mask_ValueRange;
                _lg.valueMin = minval;
                _lg.valueMax = maxval;
                PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
            }
            postRender->updateAllModelOperate(ColorAllPartOperate);
        }

        // 查询查询数据代理
        mxr::IPostRendQueryDataProxy* query_proxy1 = dynamic_cast<mxr::IPostRendQueryDataProxy*>(postRender->frameProxy(postRender->currentFrame())->getRendQueryDataProxy());
        float maxvalue = query_proxy->getOriginalMaxData();
        float minvalue = query_proxy->getOriginalMinData();
        guidata->_cloudDefualtMax = maxvalue;
        guidata->_cloudDefualtMin = minvalue;

        //信息标签显隐跟随 guidata（内容/字体由注释面板管理；隐藏与复位见 slot_labelHide/Reset）
        if (mxr::mPostFrameText* viewtext = postRender->getPostFrameText())
            viewtext->setTopRightTextVisual(guidata->_cloudInfoLabelVisible);

        ////更新视图文本
        //mPostFrameText* viewtext = postRender->getPostFrameText();
        //if (viewtext != nullptr)
        //{
        //	QString model = modeldb->getName();
        //	QString casetext = modeldb->getFrameCase(fi);
        //	QString framename = modeldb->getFrameNameByFrameNum(fi);
        //	mPostModelData* modeldata = modeldb->getModelData(fi);
        //	QString type, timestr;
        //	if (!modeldata->_frameInfo._isFrequency)
        //	{
        //		type = "Time";
        //		double time = modeldb->getFrameTime(fi);
        //		timestr = MxFunctions::mNumberToString(time, 'E', 6);
        //	}
        //	else
        //	{
        //		type = "Frequency";
        //		double fre = modeldata->_frameInfo._frequency._modalFreq;
        //		timestr = MxFunctions::mNumberToString(fre, 'E', 6);
        //	}

        //	viewtext->setTopRightText(4, QString("Model:%1 Case:%2")
        //		.arg(model).arg(casetext));
        //	viewtext->setTopRightText(5, QString("Frame:%3 %4:%4")
        //		.arg(framename).arg(type).arg(timestr));
        //	postRender->update();
        //}

        //色表标题统一出口（云图/向量图仲裁见 applyColorTableTitle）
        applyColorTableTitle(postRender.get(), guidata);

        //桥梁杆实体化显示
        if (guidata->_cloudShowSBR)
            postRender->updateAllModelOperate(ShowBeamShellVolume);
        else
            postRender->updateAllModelOperate(ClearBeamShellVolume);

        //离散球单元显示
        postRender->updateAllModelOperate(ShowDiscreteBall);

        //设置显示模式
        setShowMode();

        //设置点大小
        postRender->setPointSize(guidata->_pointSize);

        if (isNew && !frozenExtremes)	//【极值显示冻结】播放中跳过"默认最大值/默认最小值"标签回写（停机经停机同步链 updateResultInfoGUI 回填真值）
        {
            //更新信息显示
            this->updateInformation();
        }

        MechCommon::mMechGlobalSignals::getInstance()->updateResultMenuGUI();

        // 通知标注面板等跟随云图当前帧刷新
        MechCommon::mMechGlobalSignals::getInstance()->postCloudFrameChanged(guidata->_cloudFrame);

        //动画/外部切帧整幅重绘同样现读面板控件=UI 已全部应用，清"待应用"提示
        setCloudDirty(false);

        rebuildPostRend->FitView();
        rebuildPostRend->updatePaint();

        // 部件隐藏集换源（2026-11-19，同 slot_changedFrame 前段口径）：上方已
        // 快照-回放过，此处幂等再放一次（渲染会话权威集）
        std::set<int> hideParts = postRender->hiddenParts();
        // X1 件2：db 侧 setMeshPartVisual 镜像随库族退役删。
        getCVM->setPostSomePartVisual(_curViewName, hideParts, false);
        //P2-1 审计修复：高级查询跳帧回写帧下拉与浮层（三方失步防御）——本槽此前直改
        //guidata 帧字段+seekFrame 而不回写 _comboFrame/浮层：暂停态浮层滑条/面板下拉
        //与画面三方失步，再按播放从旧位置跳走。回写走 blockSignals+setFrameIndex
        //（均不回发信号，无回环）；播放中回写浮层基帧=下一 tick 自查询帧续播（查询定位
        //不再被旧播放序列覆盖）
        {
            const int jumpFrame = guidata->_cloudFrame;
            QString jumpPost = rebuildPostRend->getPostDataName();
            {
                const QString jumpCase = _comboCase->currentText();
                for (int i = 0; i < _comboFrame->count(); ++i)
                {
                    const QString jumpText = _comboFrame->itemText(i);
                    const QString jumpName = jumpText.contains(":") ? jumpText.split(":").at(0) : jumpText;
                    if (q3FrameNumByCaseAndFrameName(jumpPost, jumpCase, jumpName) == jumpFrame)
                    {
                        _comboFrame->blockSignals(true);
                        _comboFrame->setCurrentIndex(i);
                        _comboFrame->blockSignals(false);
                        if (_realtimeAnimWidget != nullptr)
                            _realtimeAnimWidget->setFrameIndex(i);
                        break;
                    }
                }
            }
        }
    }

}
