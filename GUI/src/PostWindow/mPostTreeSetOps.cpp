#include "mPostBrowserWindow.h"
#include "DerivedCase/mPostDerivedCaseStore.h"
#include "mPostMeasureData.h"   // X1 件2：PostData 命名空间头自足（mMeasureRecord 定义在此）

#include "mCommonFunctions.h"   // S5：G5 台账寻址助手（PostCommon）
#include "mCenterWindowProvider.h"
#include "mxr/view/REBUILD_PostRend.h"
#include "mCaseBase.h"	//mCaseBase完整类型（原经mTreeView.h传递提供，断链后自含）
#include "mTreeDelegate.h"
#include "mTreeModel.h"
#include "mTreeItemUtil.h"
#include "mPanelHostProvider.h"	//Info dock容器经IPanelHost接口解耦（原直调mInfoWindow）
#include "mMechGlobalSignals.h"
#include "mPostDockProvider.h"
#include "mPostInfoHub.h"
#include "mPostCoordinateVisibilityPolicy.h"	//坐标系显隐"隐藏其他"集合口径（2026-11-26）
#include "mPostMeasureTool.h"	//测量树联动：重建后高亮查询面板编辑对象（完整类型）
#include "mPostCoordinatePanel.h"	//坐标系树联动：删除/清空前退面板编辑态（完整类型）
#include "mAppConfiguration.h"
#include "mOpenCurveDlg.h"
#include "mDockLayoutManager.h"
#include <QFileDialog>
#include <QDateTime>
#include "mGlobalSignals.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mPostDataManager.h"
#include "mModelStruct.h"
#include "mViewTreeFunction.h"
#include "mPhysicalFieldEnum.h"
#include "mIMxdbFileNewChain.h"          // findPostCorpusQuery（db 键发放面）+ findPostSetStore（T3c 集合存储）
#include "mPostBridgeAttach.h"           // X0：单元显隐写族分派（V2 编辑口/旧链回落 db）
#include "PostBridge/PostCorpusQuery.h"  // q 薄壳查询接口（部件族 elementIds）
#include "PostBridge/PostCorpus.h"       // R2 修复：材料/截面名旁路（桥会话真身 modelFor→MxPostModel 直读）
#include "PostBridge/PostSetStore.h"     // T3c 集合五族会话存储（std::map 形）
#include "mPostCorpusUiHelpers.h"        // qCaseGroups（工况名表 q 侧取法）
#include "mPostModelColorMap.h"         // PostMaterialSectionBuckets 结构体/声明（2026-11-23 上移此头，模型颜色渲染共用）


// X1 1c 过渡：当前库折回单点（原 16 处 getCVM->...getPostDatabase() 空参领取
// 收敛至此；空参=manager 首库语义）。集合操作面板的帧模型/集合表 db 直读是
// 1d 残链清扫面，届时本 helper 随 db 侧消亡

//与 mTreeView.cpp 的搬迁代码环境保持一致
using namespace MxFunctions;
using namespace ModelData;
using namespace MechCommon;
using namespace MechPreData;
using namespace CaseData;
using namespace PostData;

//Qt
#include <QVBoxLayout>
#include <QGridLayout>
#include <QToolBar>
#include <QLabel>
#include <QCollator>
#include <QMessageBox>
#include <QRegularExpression>
#include <QRegularExpressionMatch>
#include <QSet>

using namespace MxFunctions;

//部件/分组/材料/集合显隐操作族与集合子树重建（含段内匿名命名空间辅助：
//restoreShownPostPartElements/collectAllPostPartIds——仅本文件消费；
//自 mPostBrowserWindow.cpp 拆出，批次C1：同类多cpp物理拆分，零行为变化）
namespace PostWindow
{

    //////////////////////////////////////////////////////////////////////////
    // 部件单元显隐辅助（自 mTreeView 匿名命名空间移植）
    //////////////////////////////////////////////////////////////////////////
    namespace
    {
        // 集合隐藏写在单元级 cell_info.is_show 上，部件级显示不会清除。
        // 部件级"显示"操作涉及存在隐藏单元的部件时，恢复这些部件的全部单元，
        // 调用方需随后 rebuildPostElementRender() 重建渲染；仅恢复本次显示的部件，
        // 其余部件的单元级隐藏保持不变。返回是否发生了写入。
        bool restoreShownPostPartElements(const std::set<int>& parts)
        {
            auto postRend = getCVM->getPostRenderWidget();
            if (!postRend) return false;

            bool restored = false;
            // P4-b T6 换源：部件全部单元真实号改经 q 的 elementIds() 读取——它返回
            // 部件单元行表的 rid 列，与旧 cell_rid 同源同序；帧口径沿旧链
            // getModelData(1) 取帧 1。q 空=该 db 无桥会话（登记恒化后理论不可达，
            // 纯防御）——按空表处理，下方 isEmpty 守卫不写显隐，与旧链 partData
            // 为空 continue 同判
            const auto q = MIOFile::findPostCorpusQuery(MIOFile::currentModelPostName());
            const QString viewName = postRend->getViewportName();
            // X0 门侧判读：V2 会话的单元显隐写在渲染代理里，db 掩码恒为零，
            // 旧门（掩码为零就跳过该部件）在 V2 态恒关、会漏掉恢复；V2 态改为
            // 不看门直接写（写口幂等，部件确实没有隐藏单元时等于空操作），
            // 旧链保持原门不动
            const bool v2ElementEdits = MIOFile::postBridgeElementEditsV2(MIOFile::currentModelPostName());
            // X1 件2：db 部件存在性/掩码门随库族退役删（写口幂等，部件无隐藏单元时等于空操作）
            for (int partId : parts)
            {
                const std::vector<int> eleIds =
                    q ? q->part(1, partId).elementIds() : std::vector<int>();
                QList<int> allEles;
                allEles.reserve(static_cast<int>(eleIds.size()));
                for (int rid : eleIds)
                    allEles.append(rid);
                if (!allEles.isEmpty())
                {
                    MIOFile::setPostEleVisualDispatch(postRend->getPostDataName(), viewName, partId, allEles, true);   // X0：显隐写族分派（postName 须传登记名：空串恒不命中已登记视口）
                    restored = true;
                }
            }
            return restored;
        }

        std::set<int> collectAllPostPartIds()
        {
            // T3c 换源：部件号表改经 q 的 parts(1)（帧口径沿旧链 getModelData(1)）。
            // q 空（native/vtk、无桥会话）回落旧 db 直读保行为
            const auto q = MIOFile::findPostCorpusQuery(MIOFile::currentModelPostName());
            if (q && q->valid())
            {
                std::set<int> ids;
                for (int partId : q->parts(1))
                    ids.insert(partId);
                return ids;
            }
            return {};
        }

        QStringList collectAllRigidWallNames()
        {
            // T3c 换源：墙名表改经 q 的 rigidWalls()（旧链墙名恒为 "rigidwall_<id>"，
            // 3D 结果面板 T2b 同款口径）。q 空回落旧 db 直读保行为
            const auto q = MIOFile::findPostCorpusQuery(MIOFile::currentModelPostName());
            if (q && q->valid())
            {
                QStringList names;
                for (const auto& w : q->rigidWalls())
                    names << QStringLiteral("rigidwall_%1").arg(w.id);
                return names;
            }
            return {};
        }

        // ===== T3c 集合五族换源件：db 集合哈希 → SetStore 会话存储 =====
        // 口径：存储经 findPostSetStore 按"当前模型绑定的结果名"领取
        // （MIOFile::currentModelPostName()，本文件全部登记表查询同此——不用空名：
        // 空名解析不出当前模型的结果时回落登记表首条，多结果并存会读到别的模型），
        // 此处读写全走存储；db 集合表自播种后停更（退役方向，写点在导入层保留）。
        // 存储拿到的名序=std::map 键升序（确定性），消费面原有 QHash 无序——显示序
        // 都由消费方排序决定（rebuildPostQueryTree 先 sort），序差被抹平。

        QHash<QString, std::vector<int>> storeIdHash(
            const std::map<std::string, postbridge::PostSetStore::IdMembers>& from)
        {
            QHash<QString, std::vector<int>> to;
            for (const auto& kv : from)
                to.insert(QString::fromStdString(kv.first), kv.second);
            return to;
        }

        QHash<QString, std::vector<std::pair<int, int>>> storePairHash(
            const std::map<std::string, postbridge::PostSetStore::PairMembers>& from)
        {
            QHash<QString, std::vector<std::pair<int, int>>> to;
            for (const auto& kv : from)
                to.insert(QString::fromStdString(kv.first), kv.second);
            return to;
        }

        // 五族按名删（逐族都试删，与旧"逐表 remove"多次调用同语义——名字理论上
        // 跨族共存时两族都删；removeSet 只删首命中族，故这里整表法复刻）
        void removeSetInEveryFamily(const std::shared_ptr<postbridge::PostSetStore>& store, const QString& name)
        {
            const std::string key = name.toStdString();
            auto element = store->elementSets();  element.erase(key);  store->setElementSets(element);
            auto node = store->nodeSets();        node.erase(key);    store->setNodeSets(node);
            auto face = store->faceSets();        face.erase(key);    store->setFaceSets(face);
            auto edge = store->edgeSets();        edge.erase(key);    store->setEdgeSets(edge);
            auto part = store->partSets();        part.erase(key);    store->setPartSets(part);
        }

        // ===== R2 修复件：材料/截面名→部件号表（桥模型旁路） =====
        // 旧链这两张表由投影层（MxProjector A4/A15，随 X1 退役）在导入期写进 db
        // （getMaterialParts/getSectionParts），树重建与右键显隐共用。现 db 断供，
        // 从桥模型现场归桶：原始名在 MxPostModel::partMaterialNames/partSectionNames
        // （与 engineering->parts 同序，v06+ 语料才有值；v01-v05 为空串——两分支
        // 恒空，与旧链从同名空串归出的空表逐位一致）。
        // PostMaterialSectionBuckets 结构体与函数声明已上移 mPostModelColorMap.h
        //（2026-11-23 模型颜色渲染共用此桶，勿再回写本地定义）

        // 归桶口径逐条照旧投影层（MxProjector.cpp 删除前 A4/A15 段）：
        //   - 部件号=含入部件沿工程序 0 起递增（空部件不占号）。含入判定与 PSB
        //     buildDirectory/旧 ProjectContext.partIncluded 同款：网格块有单元、
        //     或部件名下有 0D 离散归属、或有 CY_ 占位，三者任一；
        //   - 材料名 trim 后非空即入桶（"default" 也入——旧链只滤空）；
        //   - 截面名 trim 后非空且不等于 "default" 才入桶。
        // 帧口径沿旧链 getModelData(1)：恒取帧 1（初始帧模型）。
        // postName=结果登记名（空=按 findPostCorpusQuery 的名字解析口径取当前模型的
        // 结果；多模型并存时调用方传视口登记名取对应该模型的桶）。
        // 本体在匿名命名空间（内部链接），外部口=下方 postMaterialSectionBuckets 转发
        PostMaterialSectionBuckets postMaterialSectionBucketsImpl(const QString& postName)
        {
            PostMaterialSectionBuckets out;
            // 桥会话真身还原（findPostBridgeSession 的不透明 shared_ptr<void>，
            // 真类型=postbridge::PostCorpus——与 mPostBridgeAttach 同款手法；
            // 空名按 findPostCorpusQuery 的名字解析口径，两者同一条会话）
            const auto opaque = MIOFile::findPostBridgeSession(postName);
            if (!opaque)
                return out;
            const auto corpus = std::static_pointer_cast<const postbridge::PostCorpus>(opaque);
            const postbridge::MxPostModel* model = corpus ? corpus->modelFor(1) : nullptr;
            if (model == nullptr || model->engineering == nullptr)
                return out;
            const auto& parts = model->engineering->parts;
            if (model->engineering->blocks.size() != parts.size())
                return out;   // 桥产物自洽性（PSB buildDirectory 同款校验）

            const std::size_t partCount = parts.size();
            // 0D 离散按部件归属计数（identity 键=源单元号，discretePartOwners 查归属）
            std::vector<std::size_t> discretesByPart(partCount, 0);
            if (model->engineeringObjects)
            {
                std::unordered_map<long long, std::size_t> partOf;
                for (const auto& owner : model->discretePartOwners)
                    partOf.emplace(owner.first, owner.second);
                for (const auto& de : model->engineeringObjects->discrete_elements())
                {
                    const auto it = partOf.find(static_cast<long long>(de.identity.source.source_id));
                    if (it == partOf.end() || it->second >= partCount)
                        continue;   // 归属缺失/越界：PSB 目录面同款防御跳过
                    ++discretesByPart[it->second];
                }
            }
            // CY_ 占位按部件归属计数（placeholderPartOwners 与 placeholderElements 同序）
            std::vector<std::size_t> placeholdersByPart(partCount, 0);
            if (model->placeholderPartOwners.size() == model->placeholderElements.size())
                for (std::size_t i = 0; i < model->placeholderPartOwners.size(); ++i)
                    if (model->placeholderPartOwners[i] < partCount)
                        ++placeholdersByPart[model->placeholderPartOwners[i]];

            int partId = 0;
            for (std::size_t pi = 0; pi < partCount; ++pi)
            {
                const bool included = model->engineering->blocks[pi].cell_count > 0
                    || discretesByPart[pi] > 0 || placeholdersByPart[pi] > 0;
                if (!included)
                    continue;   // 空部件不占号（旧链同判：空部件不进任何桶）
                const std::string materialRaw = pi < model->partMaterialNames.size()
                    ? model->partMaterialNames[pi] : std::string();
                const QString materialName = QString::fromStdString(materialRaw).trimmed();
                if (!materialName.isEmpty())
                    out.materialParts[materialName].push_back(partId);
                const std::string sectionRaw = pi < model->partSectionNames.size()
                    ? model->partSectionNames[pi] : std::string();
                const QString sectionName = QString::fromStdString(sectionRaw).trimmed();
                if (!sectionName.isEmpty() && sectionName != QStringLiteral("default"))
                    out.sectionParts[sectionName].push_back(partId);
                ++partId;
            }
            return out;
        }

        // 单元→部件整表（T2b q3ElePartMap 同款：扫 q->parts(1) 建表，首部件命中
        // 与旧 getPartIDByEleID 同判；q 空由调用方回落旧逐查）
        QHash<int, int> qElePartMap(const std::shared_ptr<postbridge::PostCorpusQuery>& q)
        {
            QHash<int, int> map;
            if (!q || !q->valid())
                return map;
            for (int partId : q->parts(1))
                for (int rid : q->part(1, partId).elementIds())
                    if (!map.contains(rid))
                        map.insert(rid, partId);
            return map;
        }
    }

    // 外部链接口（声明在 mPostModelColorMap.h）：匿名命名空间实现的转发——
    // 模型颜色渲染（mPostDisplayMenuFunction）跨文件共用此桶（2026-11-23）
    PostMaterialSectionBuckets postMaterialSectionBuckets(const QString& postName)
    {
        return postMaterialSectionBucketsImpl(postName);
    }

    void mPostTreeView::splitSelectedPostChildren(const QModelIndexList& idxs, std::set<int>& parts, std::set<QString>& wallNames)
    {
        QStringList allWallNames = collectAllRigidWallNames();
        for (auto idx : idxs)
        {
            if (getTreeTypeByModelIndex(idx) != PostModelChildItem)
                continue;
            QString text = getTextByModelIndex(idx);
            if (allWallNames.contains(text))
                wallNames.insert(text);
            else
                parts.insert(getPhyIdByModelIndex(idx));
        }
    }

    void mPostTreeView::slot_menuShowAllPostPart()
    {
        std::set<int> allParts = collectAllPostPartIds();
        if (allParts.empty()) return;

        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;
        auto postRender = postRend->getPostRender();
        if (!postRender) return;
        postRender->updateOneModelOperate({ mxr::ShowOnePartOperate, allParts });
        // S5 G5：RigidWall=登记型（渲染库裁决②）——先寻/登台账 id，updateObject 空部分名=全墙操作
PostCommon::updateRigidWallOperate(postRender.get(), (int)mxr::ShowAllPartOperate);   // S5 G5（D9 载体）：空 partNames=全墙操作

        //集合隐藏写在单元级 cell_info.is_show 上，部件级显示不会清除；有隐藏单元时一并恢复并重建
        bool hasHiddenEle = false;
        // X0 门侧判读：同 restoreShownPostPartElements——V2 态 db 掩码恒为零，
        // 旧门判"无隐藏单元"会漏掉单元级恢复；V2 态恒走恢复分支（写口幂等），
        // 旧链保持原门。注意 V2 态走本分支意味着恒进 rebuildPostElementRender
        // 并提前 return（无隐藏时 rebuild 是幂等纯多余工作，只是性能差异，
        // 视觉结果与旧链门关闭时一致——updatePaint 的活渲染刷新由 rebuild
        // 尾部 updatePaint 补齐）
        if (hasHiddenEle || MIOFile::postBridgeElementEditsV2(MIOFile::currentModelPostName()))
        {
            MIOFile::setPostAllEleShowDispatch(postRend->getPostDataName(), postRend->getViewportName());   // X0：显隐写族分派（postName 须传登记名：空串恒不命中已登记视口）
            rebuildPostElementRender(collectAllPostPartIds());
            return;
        }

        postRend->updatePaint();
    }

    void mPostTreeView::slot_menuHideAllPostPart()
    {
        std::set<int> allParts = collectAllPostPartIds();
        if (allParts.empty()) return;

        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;
        auto postRender = postRend->getPostRender();
        if (!postRender) return;
        postRender->updateOneModelOperate({ mxr::HideOnePartOperate, allParts });
        // S5 G5：RigidWall=登记型（渲染库裁决②）——先寻/登台账 id，updateObject 空部分名=全墙操作
PostCommon::updateRigidWallOperate(postRender.get(), (int)mxr::HideAllPartOperate);   // S5 G5（D9 载体）：空 partNames=全墙操作
        postRend->updatePaint();
    }

    void mPostTreeView::slot_menuReverseShowPostPart()
    {
        std::set<int> allParts = collectAllPostPartIds();
        if (allParts.empty()) return;

        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;
        auto postRender = postRend->getPostRender();
        if (!postRender) return;

        // 反向显示：先隐藏全部，再显示当前未显示的部分
        if (!allParts.empty())
        {
            postRender->updateAllModelOperate(mxr::HideOnePartOperate);
        }
        // S5 G5：RigidWall=登记型（渲染库裁决②）——先寻/登台账 id，updateObject 空部分名=全墙操作
PostCommon::updateRigidWallOperate(postRender.get(), (int)mxr::HideAllPartOperate);   // S5 G5（D9 载体）：空 partNames=全墙操作
        std::set<int> reverseParts;
        // X1 件2：db 部件存在性判退役——allParts（q 部件表）即有效集
        for (int id : allParts)
        {
            reverseParts.insert(id);
        }
        if (reverseParts.empty()) return;

        postRender->updateOneModelOperate({ mxr::ShowOnePartOperate, reverseParts });
        postRend->updatePaint();
    }

    void mPostTreeView::slot_menuShowCurrentPostPart()
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.isEmpty()) return;
        std::set<int> parts;
        std::set<QString> wallNames;
        splitSelectedPostChildren(idxs, parts, wallNames);
        if (parts.empty() && wallNames.empty()) return;

        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;
        auto postRender = postRend->getPostRender();
        if (!postRender) return;
        if (!parts.empty())
            postRender->updateOneModelOperate({ mxr::ShowOnePartOperate, parts });
        if (!wallNames.empty())
            // S5 G5：RigidWall 操作型分派（partNames 非空=单墙操作）
PostCommon::updateRigidWallOperate(postRender.get(), (int)mxr::ShowOnePartOperate,
	wallNames);   // S5 G5（D9 载体）：partNames 非空=单墙操作
        if (restoreShownPostPartElements(parts))
        {
            rebuildPostElementRender(parts);
            return;
        }
        postRend->updatePaint();
    }

    void mPostTreeView::slot_menuHideCurrentPostPart()
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.isEmpty()) return;
        std::set<int> parts;
        std::set<QString> wallNames;
        splitSelectedPostChildren(idxs, parts, wallNames);
        if (parts.empty() && wallNames.empty()) return;

        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;
        auto postRender = postRend->getPostRender();
        if (!postRender) return;
        if (!parts.empty())
            postRender->updateOneModelOperate({ mxr::HideOnePartOperate, parts });
        if (!wallNames.empty())
            // S5 G5：RigidWall 操作型分派（partNames 非空=单墙操作）
PostCommon::updateRigidWallOperate(postRender.get(), (int)mxr::HideOnePartOperate,
	wallNames);   // S5 G5（D9 载体）：partNames 非空=单墙操作
        postRend->updatePaint();
    }

    void mPostTreeView::slot_menuHideOtherPostPart()
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.isEmpty()) return;
        std::set<int> selectedParts;
        std::set<QString> selectedWalls;
        splitSelectedPostChildren(idxs, selectedParts, selectedWalls);
        if (selectedParts.empty() && selectedWalls.empty()) return;

        std::set<int> allParts = collectAllPostPartIds();
        std::set<int> otherParts;
        std::set_difference(allParts.begin(), allParts.end(), selectedParts.begin(), selectedParts.end(), std::inserter(otherParts, otherParts.begin()));

        std::set<QString> otherWalls;
        for (const QString& name : collectAllRigidWallNames())
        {
            if (selectedWalls.find(name) == selectedWalls.end())
                otherWalls.insert(name);
        }

        if (otherParts.empty() && otherWalls.empty()) return;

        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;
        auto postRender = postRend->getPostRender();
        if (!postRender) return;
        if (!otherParts.empty())
            postRender->updateOneModelOperate({ mxr::HideOnePartOperate, otherParts });
        if (!otherWalls.empty())
            // S5 G5：RigidWall 操作型分派（partNames 非空=单墙操作）
PostCommon::updateRigidWallOperate(postRender.get(), (int)mxr::HideOnePartOperate,
	otherWalls);   // S5 G5（D9 载体）：partNames 非空=单墙操作
        postRend->updatePaint();
    }

    void mPostTreeView::slot_createPostModelGroup()
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.isEmpty()) return;

        // 仅允许对后处理部件子节点创建分组
        for (auto idx : idxs)
        {
            if (getTreeTypeByModelIndex(idx) != PostModelChildItem)
                return;
        }

        mPostTreeItem* groupRootItem = _treeModel->getParentItem(PostModelGroupRootItem);
        if (!groupRootItem) return;

        // 生成唯一分组名
        int index = 1;
        QString groupName;
        do
        {
            groupName = QString("分组-%1").arg(index++);
        } while (_treeModel->findPostModelGroup(groupRootItem, groupName));

        QVector<int> partIds;
        QVector<QString> partNames;
        partIds.reserve(idxs.size());
        partNames.reserve(idxs.size());
        for (auto idx : idxs)
        {
            partIds.push_back(getPhyIdByModelIndex(idx));
            partNames.push_back(getTextByModelIndex(idx));
        }

        _treeModel->addPostModelGroup(groupRootItem, groupName, partIds, partNames);
        expandItem(groupRootItem);
    }

    void mPostTreeView::slot_showPostModelGroup()
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.isEmpty()) return;

        mPostTreeItem* groupItem = nullptr;
        if (getTreeTypeByModelIndex(idxs[0]) == PostModelGroupParentItem)
        {
            groupItem = _treeModel->itemFromIndex(toSourceIndex(idxs[0]));
        }
        else if (getTreeTypeByModelIndex(idxs[0]) == PostModelGroupChildItem)
        {
            mPostTreeItem* child = _treeModel->itemFromIndex(toSourceIndex(idxs[0]));
            if (child) groupItem = child->getParentItem();
        }
        if (!groupItem) return;

        QVector<int> partIds = _treeModel->getPostModelGroupPartIds(groupItem);
        if (partIds.isEmpty()) return;

    auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;
        auto postRender = postRend->getPostRender();
        if (!postRender) return;
        std::set<int> parts;
        for (int id : partIds) parts.insert(id);
        postRender->updateOneModelOperate({ mxr::ShowOnePartOperate, parts });
        if (restoreShownPostPartElements(parts))
        {
            rebuildPostElementRender(parts);
            return;
        }
        postRend->updatePaint();
    }

    void mPostTreeView::slot_hidePostModelGroup()
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.isEmpty()) return;

        mPostTreeItem* groupItem = nullptr;
        if (getTreeTypeByModelIndex(idxs[0]) == PostModelGroupParentItem)
        {
            groupItem = _treeModel->itemFromIndex(toSourceIndex(idxs[0]));
        }
        else if (getTreeTypeByModelIndex(idxs[0]) == PostModelGroupChildItem)
        {
            mPostTreeItem* child = _treeModel->itemFromIndex(toSourceIndex(idxs[0]));
            if (child) groupItem = child->getParentItem();
        }
        if (!groupItem) return;

        QVector<int> partIds = _treeModel->getPostModelGroupPartIds(groupItem);
        if (partIds.isEmpty()) return;

        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;
        auto postRender = postRend->getPostRender();
        if (!postRender) return;
        std::set<int> parts;
        for (int id : partIds) parts.insert(id);
        postRender->updateOneModelOperate({ mxr::HideOnePartOperate, parts });
        postRend->updatePaint();
    }

    void mPostTreeView::slot_deletePostModelGroup()
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.isEmpty()) return;

        mPostTreeItem* groupItem = nullptr;
        if (getTreeTypeByModelIndex(idxs[0]) == PostModelGroupParentItem)
        {
            groupItem = _treeModel->itemFromIndex(toSourceIndex(idxs[0]));
        }
        else if (getTreeTypeByModelIndex(idxs[0]) == PostModelGroupChildItem)
        {
            mPostTreeItem* child = _treeModel->itemFromIndex(toSourceIndex(idxs[0]));
            if (child) groupItem = child->getParentItem();
        }
        if (!groupItem) return;

        _treeModel->removePostModelGroup(groupItem);
    }

    void mPostTreeView::slot_showPostMaterialSectionParts()
    {
        std::set<int> parts = collectPostMaterialSectionPartIds();
        if (parts.empty()) return;

        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;
        auto postRender = postRend->getPostRender();
        if (!postRender) return;
        postRender->updateOneModelOperate({ mxr::ShowOnePartOperate, parts });
        if (restoreShownPostPartElements(parts))
        {
            rebuildPostElementRender(parts);
            return;
        }
        postRend->updatePaint();
    }

    void mPostTreeView::slot_hidePostMaterialSectionParts()
    {
        std::set<int> parts = collectPostMaterialSectionPartIds();
        if (parts.empty()) return;

        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;
        auto postRender = postRend->getPostRender();
        if (!postRender) return;
        postRender->updateOneModelOperate({ mxr::HideOnePartOperate, parts });
        postRend->updatePaint();
    }

    void mPostTreeView::slot_hideOtherPostMaterialSectionParts()
    {
        std::set<int> selectedParts = collectPostMaterialSectionPartIds();
        if (selectedParts.empty()) return;

        std::set<int> allParts = collectAllPostPartIds();
        std::set<int> otherParts;
        std::set_difference(allParts.begin(), allParts.end(), selectedParts.begin(), selectedParts.end(),
            std::inserter(otherParts, otherParts.begin()));
        if (otherParts.empty()) return;

        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;
        auto postRender = postRend->getPostRender();
        if (!postRender) return;
        postRender->updateOneModelOperate({ mxr::ShowOnePartOperate, selectedParts });
        postRender->updateOneModelOperate({ mxr::HideOnePartOperate, otherParts });
        if (restoreShownPostPartElements(selectedParts))
        {
            rebuildPostElementRender(selectedParts);
            return;
        }
        postRend->updatePaint();
    }

    void mPostTreeView::slot_showPostElementSet()
    {
        showPostElementSets(selectedPostSetNames(PostSetElementChildItem));
    }

    void mPostTreeView::slot_hidePostElementSet()
    {
        hidePostElementSets(selectedPostSetNames(PostSetElementChildItem));
    }

    void mPostTreeView::slot_hideOtherPostElementSet()
    {
        isolatePostElementSets(selectedPostSetNames(PostSetElementChildItem));
    }

    //节点/面/边集显隐槽已随显隐功能取消（用户定案 2026-11-12）整组移除；
    //单元集（slot_show/hide/hideOtherPostElementSet）与部件集（slot_show/hide/hideOtherPostPartSet）保留

    void mPostTreeView::slot_showPostPartSet()
    {
        showPostPartSets(selectedPostSetNames(PostSetPartChildItem));
    }

    void mPostTreeView::slot_hidePostPartSet()
    {
        hidePostPartSets(selectedPostSetNames(PostSetPartChildItem));
    }

    void mPostTreeView::slot_hideOtherPostPartSet()
    {
        isolatePostPartSets(selectedPostSetNames(PostSetPartChildItem));
    }

    void mPostTreeView::slot_showAllPostElementSet()
    {
        showPostElementSets(allPostSetNames(PostSetElementChildItem));
    }

    void mPostTreeView::slot_hideAllPostElementSet()
    {
        hidePostElementSets(allPostSetNames(PostSetElementChildItem));
    }

    void mPostTreeView::slot_showOnlyPostElementSet()
    {
        isolatePostElementSets(allPostSetNames(PostSetElementChildItem));
    }

    //节点/面/边集的"全部显隐"槽已随显隐功能取消（用户定案 2026-11-12）整组移除

    void mPostTreeView::slot_showAllPostPartSet()
    {
        showPostPartSets(allPostSetNames(PostSetPartChildItem));
    }

    void mPostTreeView::slot_hideAllPostPartSet()
    {
        hidePostPartSets(allPostSetNames(PostSetPartChildItem));
    }

    void mPostTreeView::slot_showOnlyPostPartSet()
    {
        isolatePostPartSets(allPostSetNames(PostSetPartChildItem));
    }

    void mPostTreeView::slot_deletePostSet()
    {
        //删除选中集合（五类集合子节点通用；右键分发已保证多选同类型）：
        //名字在库内五张哈希唯一，从各哈希按名移除即可；面板若正编辑被删集合由 hub 通知复位
        QStringList names;
        QModelIndexList idxs = getSelectIndex();
        for (auto idx : idxs)
        {
            MxFunctions::BrowserTreeType type = getTreeTypeByModelIndex(idx);
            if (type != PostSetElementChildItem && type != PostSetNodeChildItem
                && type != PostSetFaceChildItem && type != PostSetEdgeChildItem
                && type != PostSetPartChildItem)
                continue;
            names.append(getTextByModelIndex(idx));
        }
        if (names.isEmpty()) return;


        // T3c 换源：集合删除改走 SetStore（db 五张哈希的会话存储对应物；首次
        // 获取时已播种，此后 db 集合表不再被 GUI 消费）。逐族都试删，与旧
        // "每族整表 get→按名 remove→set 回"同语义
        const auto store = MIOFile::findPostSetStore(MIOFile::currentModelPostName());
        if (!store) return;
        for (const QString& name : names)
            removeSetInEveryFamily(store, name);

        //面板编辑中的集合被删 → 同型重开新集
        mPostInfoHub::getInstance()->notifySetsDeleted(names);
        //树集合子树按库重建（被删集合节点消失）
        MechCommon::mMechGlobalSignals::getInstance()->updatePostModelTree();
    }

    void mPostTreeView::slot_updatePostModelTree()
    {
        int modelID = getCVM->getModelData()->getModelDataID();

        // R2 修复（树重建换桥会话数据源）：X1 件2 把本函数的 db 读数源
        // （getAllPartsNames/getPartData 族）随 mPostDataBase 库族删空后，导入
        // 完成信号照发但树再长不出任何动态子节点（手测 R2：全容器空）。现按
        // 删除前语义重建，各分支数据源：
        //   部件号表+部件名 = q（findPostCorpusQuery，v1.7 partName 口）；
        //   材料/截面原始名 = 桥模型旁路（rebuildPostQueryTree 内归桶）；
        //   刚性墙/工况名 = q（collectAllRigidWallNames/qCaseGroups，T3c 已迁）。
        // 帧口径沿旧链 getModelData(1)：恒取帧 1（初始帧模型）。无桥会话
        // （未导入/会话构建失败）=旧链 db 查无的早退口径：整树不动。
        //数据源=当前模型绑定的结果：树上的部件/工况/材料/集合/坐标系必须与视口里
        //显示的结果同源。原为空名查询（=登记表首条，键序最小的那个结果），多结果
        //并存时后导入的模型树显示的是先前模型的内容（2026-11-26 修复）
        const QString postName = MIOFile::currentModelPostName();
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (!q || !q->valid())
            return;

        // 保存后处理分组根节点下的现有分组（非持久化，在重建时保留）
        mPostTreeItem* groupRootItem = _treeModel->getParentItem(PostModelGroupRootItem);
        QHash<QString, QVector<int>> existingGroups;
        if (groupRootItem)
        {
            existingGroups = _treeModel->getPostModelGroups(groupRootItem);
            // 清空分组根节点的子节点，稍后会重新根据现有部件创建引用
            _treeModel->removeTreeChildrenItem(groupRootItem);
        }

        mPostTreeItem* partItem, * childitem;
        //部件：号表=q.parts(1)（目录序=旧 getAllPartsNames 的文件部件序），
        //名字=q.partName（工程部件名原串，旧 getPartNameByPartId 等价物）
        const std::vector<int> partIds = q->parts(1);
        QVector<mPostTreeItem*> partChildItems;
        partChildItems.reserve(static_cast<int>(partIds.size()));
        partItem = _treeModel->getParentItem(PostModelParentItem);
        // 先清空旧部件子节点，避免重建时重复累积并覆盖 m_index 中的 key
        if (partItem && partItem->getChildrenSize() > 0)
        {
            _treeModel->removeTreeChildrenItem(partItem);
        }
        for (int partId : partIds)
        {
            childitem = new mPostTreeItem(modelID, PostModelChildItem,
                QString::fromStdString(q->partName(1, partId)), partId);
            partChildItems.push_back(childitem);
        }
        if (partChildItems.size() > 0)
        {
            _treeModel->appendChildren(partItem, std::move(partChildItems));
        }

        // 重建分组：以部件 ID 为匹配依据，若对应部件仍存在则重建
        //（旧 getPartData(partId)!=nullptr 的存在性判=q 部件号表成员）
        const std::set<int> livePartIds(partIds.begin(), partIds.end());
        for (auto it = existingGroups.begin(); it != existingGroups.end(); ++it)
        {
            QVector<int> validPartIds;
            QVector<QString> validPartNames;
            for (int partId : it.value())
            {
                // 仅保留仍存在于模型中的部件引用
                if (livePartIds.count(partId) > 0)
                {
                    validPartIds.push_back(partId);
                    validPartNames.push_back(QString::fromStdString(q->partName(1, partId)));
                }
            }
            if (!validPartIds.isEmpty())
                _treeModel->addPostModelGroup(groupRootItem, it.key(), validPartIds, validPartNames);
        }

        //刚性墙
        //结果库对刚性墙按名称索引、无数字ID：以"最大部件ID+1"为基址铸造合成 phyID，
        //保证与部件不撞 key（原实现误用部件循环残留的 phyID——每个墙节点都与最后一个
        //部件同 key，m_index 被 QHash::insert 静默覆盖，按 key 查部件/对墙做显隐都会错位）
        //T3c 换源：墙名/部件号表走 q（collectAllRigidWallNames/collectAllPostPartIds）
        QStringList rwnames = collectAllRigidWallNames();
        QVector<mPostTreeItem*> rwChildItems;
        rwChildItems.reserve(rwnames.size());
        int wallPhyID = 0;
        for (int partId : collectAllPostPartIds())
        {
            if (partId + 1 > wallPhyID) wallPhyID = partId + 1;
        }
        for (QString rwname : rwnames)
        {
            childitem = new mPostTreeItem(modelID, PostModelChildItem, rwname, wallPhyID++);
            rwChildItems.push_back(childitem);
        }
        _treeModel->appendChildren(partItem, std::move(rwChildItems));

        //工况-分析工况子节点："工况"根下"分析工况"分类按结果库工况名重建
        mPostTreeItem* caseAnalysisRootItem = _treeModel->getParentItem(PostCaseAnalysisRootItem);
        if (caseAnalysisRootItem)
        {
            if (caseAnalysisRootItem->getChildrenSize() > 0)
                _treeModel->removeTreeChildrenItem(caseAnalysisRootItem);

            // T3c 换源：工况名表经 q 的工况分组键表（qCaseGroups 首见序，
            // 与旧 getAllCaseNames 去重顺序一致；db 回落随库族退役断供——
            // 无桥会话的早退门已在函数顶部统一拦下）
            QStringList caseNames;
            for (const auto& g : qCaseGroups(*q))
                caseNames << g.first;
            QVector<mPostTreeItem*> caseChildItems;
            caseChildItems.reserve(caseNames.size());
            for (const QString& caseName : caseNames)
            {
                //工况名无数字ID：phyID 用名称记忆稳定ID（同材料/属性口径，重建不漂移）
                caseChildItems.push_back(new mPostTreeItem(modelID, PostCaseAnalysisChildItem,
                    caseName, _treeModel->stableNameItemId(caseName)));
            }
            _treeModel->appendChildren(caseAnalysisRootItem, std::move(caseChildItems));
        }

        //工况-派生工况子节点：按 store 定义集重建（批次A0；全 kind 混排，phyID=定义id）
        rebuildDerivedCaseTree(modelID);

        //测量子节点：按数据管理器测量历史重建（记录变更时另经 postMeasureRecordsChangedSig 同步）
        rebuildMeasureTree(modelID);

        //标签子节点：按标签面板会话记录重建（记录变更时另经 postTagRecordsChangedSig 同步）
        rebuildTagTree(modelID);

        //材料/属性/集合（文件级数据，读取器导入时填充；根节点为固定骨架，此处仅重建子节点）
        rebuildPostQueryTree(modelID);

        //坐标系分支：结果文件带来的求解器坐标系随模型来，导入完成链上重建一次
        //（用户自建系的变更另经 createUpdateCoordinateSig 重建）
        rebuildCoordinateTree(modelID);
    }

    //派生工况分支子节点重建（"派生工况"根 ← store 定义集）：导入完成链、store 变更
    //防抖（slot_derivedStoreChanged）、定义删除（slot_removeDerivedCaseDef）三路共用；
    //phyID=定义 id（store 进程内全局单调唯一，改名不漂移；图标暂用占位见 getBrowserTreePic）
    void mPostTreeView::rebuildDerivedCaseTree(int modelID)
    {
        mPostTreeItem* derivedRootItem = _treeModel->getParentItem(PostCaseDerivedRootItem);
        if (derivedRootItem == nullptr) return;

        if (derivedRootItem->getChildrenSize() > 0)
            _treeModel->removeTreeChildrenItem(derivedRootItem);

        const QList<DerivedCaseDefinition> defs =
            mPostDerivedCaseStore::instance().definitions(modelID);
        if (defs.isEmpty()) return;

        QVector<mPostTreeItem*> defChildItems;
        defChildItems.reserve(defs.size());
        for (const DerivedCaseDefinition& def : defs)
        {
            defChildItems.push_back(new mPostTreeItem(modelID, PostCaseDerivedChildItem,
                def.name, def.id));
        }
        _treeModel->appendChildren(derivedRootItem, std::move(defChildItems));
    }

    //store 定义集变更防抖超时：重建"派生工况"分支（构造处 addChangeListener 置键启表）
    void mPostTreeView::slot_derivedStoreChanged()
    {
        if (_pendingDerivedKey < 0) return;
        rebuildDerivedCaseTree(_pendingDerivedKey);
        _pendingDerivedKey = -1;
    }

    //测量分支子节点重建（"测量"根 ← 数据管理器测量历史）：
    //导入完成链路（slot_updatePostModelTree）与测量记录变更（slot_updateMeasureTree）共用
    void mPostTreeView::rebuildMeasureTree(int modelID)
    {
        mPostTreeItem* measureRootItem = _treeModel->getParentItem(PostMeasureRootItem);
        if (measureRootItem == nullptr) return;

        if (measureRootItem->getChildrenSize() > 0)
            _treeModel->removeTreeChildrenItem(measureRootItem);

        auto* modelData = getCVM->getModelData();
        if (modelData == nullptr) return;
        //测量历史随模型存续（面板未开过为空列表，分支保持空）
        const QList<PostData::mMeasureRecord> records =
            modelData->getManager<PostData::mPostDataManager>(Physical_Post).measureHistory();

        QVector<mPostTreeItem*> measureChildItems;
        measureChildItems.reserve(records.size());
        for (const PostData::mMeasureRecord& record : records)
        {
            //phyID = 记录id（面板内唯一），与测量工具面板一一对应；
            //隐藏记录节点置 Tree_Wrong（✗ 徽标，树显隐惯例；与面板眼睛列同源）
            measureChildItems.push_back(new mPostTreeItem(modelID, PostMeasureChildItem,
                record.name, record.id,
                record.visible ? MxFunctions::Tree_Yes : MxFunctions::Tree_Wrong));
        }
        _treeModel->appendChildren(measureRootItem, std::move(measureChildItems));

        if (measureRootItem->getChildrenSize() > 0)
            expandItem(measureRootItem);	//原型测量分支默认展开

        //重建后高亮恢复：节点全量重建丢选中，按面板当前编辑对象重新点亮
        if (auto* panel = mPostInfoHub::getInstance()->existingMeasureToolPanel())
            syncMeasureHighlight(panel->currentEditingMeasureId());
    }

    //测量记录变更（postMeasureRecordsChangedSig，测量面板镜像写回后发射）：
    //重建当前模型"测量"分支子节点
    void mPostTreeView::slot_updateMeasureTree()
    {
        if (!getCVM->isPostModel())
            return;
        auto* modelData = getCVM->getModelData();
        if (modelData == nullptr) return;
        rebuildMeasureTree(modelData->getModelDataID());
    }

    //树"测量"分支高亮同步：高亮永远跟随面板编辑对象（V1.3"延迟切换后高亮与
    //编辑对象一致"）——单击被三选一"继续编辑"拦截时调用方传回原编辑 id 还原选中；
    //recordId<0 清测量分支选中（不影响其它分支选中）
    void mPostTreeView::syncMeasureHighlight(int recordId)
    {
        mPostTreeItem* measureRootItem = _treeModel->getParentItem(PostMeasureRootItem);
        if (measureRootItem == nullptr) return;
        QItemSelectionModel* sel = selectionModel();
        if (sel == nullptr) return;

        for (auto item : measureRootItem->getChildrenItem())
        {
            const QModelIndex proxyIdx = _proxy->mapFromSource(_treeModel->indexFromItem(item));
            if (!proxyIdx.isValid()) continue;
            const bool shouldSelect = recordId >= 0 && getPhyIdByItem(item) == recordId;
            if (shouldSelect && !sel->isSelected(proxyIdx))
                sel->select(proxyIdx, QItemSelectionModel::Select | QItemSelectionModel::Current);
            else if (!shouldSelect && sel->isSelected(proxyIdx))
                sel->select(proxyIdx, QItemSelectionModel::Deselect);
        }
    }

    //面板编辑对象变化（measureEditingChangedSig）→ 测量分支高亮跟随
    void mPostTreeView::slot_measureEditingChanged(int recordId)
    {
        if (!getCVM->isPostModel())
            return;
        syncMeasureHighlight(recordId);
    }

    //树"标签"分支高亮同步（测量分支同款口径）：高亮跟随标签面板当前编辑记录
    //（列表行选中/树节点点击/新建登记驱动）；recordId<0 清标签分支选中
    void mPostTreeView::syncTagHighlight(int recordId)
    {
        mPostTreeItem* tagRootItem = _treeModel->getParentItem(PostMarkerRootItem);
        if (tagRootItem == nullptr) return;
        QItemSelectionModel* sel = selectionModel();
        if (sel == nullptr) return;

        for (auto item : tagRootItem->getChildrenItem())
        {
            const QModelIndex proxyIdx = _proxy->mapFromSource(_treeModel->indexFromItem(item));
            if (!proxyIdx.isValid()) continue;
            const bool shouldSelect = recordId >= 0 && getPhyIdByItem(item) == recordId;
            if (shouldSelect && !sel->isSelected(proxyIdx))
                sel->select(proxyIdx, QItemSelectionModel::Select | QItemSelectionModel::Current);
            else if (!shouldSelect && sel->isSelected(proxyIdx))
                sel->select(proxyIdx, QItemSelectionModel::Deselect);
        }
    }

    //面板编辑对象变化（tagEditingChangedSig）→ 标签分支高亮跟随
    void mPostTreeView::slot_tagEditingChanged(int recordId)
    {
        if (!getCVM->isPostModel())
            return;
        syncTagHighlight(recordId);
    }

    //标签分支子节点重建（"标签"根 ← 标签面板会话记录快照）：
    //导入完成链路（slot_updatePostModelTree）与标签记录变更（slot_updateTagTree）共用
    void mPostTreeView::rebuildTagTree(int modelID)
    {
        mPostTreeItem* tagRootItem = _treeModel->getParentItem(PostMarkerRootItem);
        if (tagRootItem == nullptr) return;

        if (tagRootItem->getChildrenSize() > 0)
            _treeModel->removeTreeChildrenItem(tagRootItem);

        //记录为标签面板会话级（未开过面板为空，分支保持空）；前处理视口创建的
        //标签同属会话记录一并上树（与面板管理表口径一致）
        const QVector<QPair<int, QString>> records = mPostInfoHub::getInstance()->tagTreeRecords();
        if (records.isEmpty()) return;

        QVector<mPostTreeItem*> tagChildItems;
        tagChildItems.reserve(records.size());
        for (const QPair<int, QString>& record : records)
        {
            //phyID = 记录id（面板内唯一），与结果标签面板管理表一一对应
            tagChildItems.push_back(new mPostTreeItem(modelID, PostMarkerChildItem,
                record.second, record.first));
        }
        _treeModel->appendChildren(tagRootItem, std::move(tagChildItems));
    }

    //标签记录变更（postTagRecordsChangedSig，标签面板记录结构变化[新建/转正/删除]后发射）：
    //重建当前模型"标签"分支子节点
    void mPostTreeView::slot_updateTagTree()
    {
        if (!getCVM->isPostModel())
            return;
        auto* modelData = getCVM->getModelData();
        if (modelData == nullptr) return;
        rebuildTagTree(modelData->getModelDataID());
    }

    /*
    * 坐标系分支子节点重建（"坐标系"根 ← 面板会话记录，hub coordinateTreeRecords 快照；
    * 后处理与前处理数据完全分离——用户裁定 2026-11-18 不复用 CoordinateData 管理器）：
    * 全局坐标系节点恒为首位（骨架同款 phyID=PostGlobalCoordinatePhyID，拒删拒改名），
    * 用户坐标系按记录 id 序追加（phyID=记录id，单击/右键按 id 回编面板）
    */
    void mPostTreeView::rebuildCoordinateTree(int modelID)
    {
        mPostTreeItem* coordinateRootItem = _treeModel->getParentItem(PostCoordinateRootItem);
        if (coordinateRootItem == nullptr) return;

        //全局坐标系骨架节点受 removeRows"含保护节点整批拒删"守卫保护，removeTreeChildrenItem
        //整批清空恒失败（旧写法每次重建净增一个"全局坐标系"）→ 逐个移除非保护子节点，
        //全局节点保留原实例不重建。文件坐标系节点（只读）同样受守卫保护，经
        //removeTreeItemUnchecked（分支重建专用口）移除后按模型目录重建
        const QVector<mPostTreeItem*> oldChildren = coordinateRootItem->getChildrenItem();
        bool hasGlobalNode = false;
        for (mPostTreeItem* child : oldChildren)
        {
            if (getTreeTypeByItem(child) == PostCoordinateChildItem
                && getPhyIdByItem(child) == PostGlobalCoordinatePhyID)
            {
                hasGlobalNode = true;
                continue;
            }
            _treeModel->removeTreeItemUnchecked(child);
        }
        if (!hasGlobalNode)   //骨架缺失才补建（正常恒存在，防呆）
            _treeModel->appendChildren(coordinateRootItem, new mPostTreeItem(modelID, PostCoordinateChildItem,
                QString::fromUtf8("全局坐标系"), PostGlobalCoordinatePhyID));

        static const char* const kCoordTypeIcons[3] = {
            ":/mMainWidgets/Icon/post/svg/zuobiaoxi.svg",
            ":/mMainWidgets/Icon/post/svg/zuobiaoxi_zhu.svg",
            ":/mMainWidgets/Icon/post/svg/zuobiaoxi_qiu.svg"
        };
        //结果文件带来的求解器坐标系（只读）：全局之后、用户系之前；编号
        //PostFileCoordinatePhyIdBase 起；图标按类型取三图；无勾选框（模型 data/flags 把关）
        for (const auto& file : mPostInfoHub::getInstance()->fileCoordinateSystems())
        {
            mPostTreeItem* fileNode = new mPostTreeItem(modelID, PostCoordinateChildItem,
                file.name, file.phyId, MxFunctions::Tree_Yes, kCoordTypeIcons[qBound(0, file.typeIdx, 2)]);
            _treeModel->appendChildren(coordinateRootItem, fileNode);
        }

        //会话记录快照（面板未创建返回空，分支只剩全局坐标系与文件坐标系节点）；
        //P1：记录已携带类型，按 直角/柱/球 三图分图（hub coordinateRecordType 查询）
        const QVector<QPair<int, QString>> records =
            mPostInfoHub::getInstance()->coordinateTreeRecords();
        for (const auto& rec : records)
        {
            const int typeIdx = qBound(0,
                mPostInfoHub::getInstance()->coordinateRecordType(rec.first), 2);
            // A2：勾选态随记录回填（树勾选=轴符号显隐）
            mPostTreeItem* coordNode = new mPostTreeItem(modelID, PostCoordinateChildItem,
                rec.second, rec.first, MxFunctions::Tree_Yes,
                kCoordTypeIcons[typeIdx]);
            coordNode->setCheckState(mPostInfoHub::getInstance()->coordinateVisible(rec.first) ? 2 : 0);
            _treeModel->appendChildren(coordinateRootItem, coordNode);
        }
    }

    //坐标系数据变更（createUpdateCoordinateSig：面板创建/重命名、菜单删除/复制后发射；
    //isCreate/coordID 参数按测量族口径不参与重建判定，全量按管理器重建）：
    //重建当前模型"坐标系"分支子节点
    void mPostTreeView::slot_updatePostCoordinateTree()
    {
        if (!getCVM->isPostModel())
            return;
        auto* modelData = getCVM->getModelData();
        if (modelData == nullptr) return;
        rebuildCoordinateTree(modelData->getModelDataID());
    }

    //右键"编辑"：用户坐标系节点回编（hub editCoordinate 打开面板回填；同单击语义）
    void mPostTreeView::slot_editCoordinateNode()
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.size() != 1 || getTreeTypeByModelIndex(idxs[0]) != PostCoordinateChildItem)
            return;
        const int phyID = getPhyIdByModelIndex(idxs[0]);
        if (phyID == PostGlobalCoordinatePhyID || isFileCoordinatePhyId(phyID))
            return;
        mPostInfoHub::getInstance()->editCoordinate(phyID);
    }

    //右键"删除"：会话记录删除选中坐标系（面板内退编辑态+发信号重建，单一数据源）
    void mPostTreeView::slot_removeCoordinateNode()
    {
        //先收集 phyID（删除触发树重建会使选中索引失效，不可边遍历边删）
        QList<int> coordIds;
        for (const QModelIndex& idx : getSelectIndex())
        {
            const int phyID = getPhyIdByModelIndex(idx);
            if (getTreeTypeByModelIndex(idx) == PostCoordinateChildItem
                && phyID != PostGlobalCoordinatePhyID && !isFileCoordinatePhyId(phyID))
                coordIds.append(phyID);
        }
        if (coordIds.isEmpty())
            return;

        mPostInfoHub::getInstance()->deleteCoordinateRecords(coordIds);

        mGlobalSignals::getInstance()->outputMessageSig(
            QString::fromUtf8("已删除 %1 个坐标系").arg(coordIds.size()), true);
    }

    //右键"复制"：会话记录拷贝（名称带_副本后缀/类型保留；面板内发信号重建）
    void mPostTreeView::slot_copyCoordinateNode()
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.size() != 1 || getTreeTypeByModelIndex(idxs[0]) != PostCoordinateChildItem)
            return;
        const int phyID = getPhyIdByModelIndex(idxs[0]);
        if (phyID == PostGlobalCoordinatePhyID || isFileCoordinatePhyId(phyID))
            return;

        mPostInfoHub* hub = mPostInfoHub::getInstance();
        const int newId = hub->copyCoordinateRecord(phyID);
        if (newId < 0)
            return;

        const auto records = hub->coordinateTreeRecords();
        QString newName = QString::number(newId);
        for (const auto& rec : records)
        {
            if (rec.first == newId)
            {
                newName = rec.second;
                break;
            }
        }
        mGlobalSignals::getInstance()->outputMessageSig(
            QString::fromUtf8("已复制坐标系 %1").arg(newName), true);
    }

    //右键"创建坐标系"：走模型页三入口同款链路（含结果守卫；默认直角坐标系）
    void mPostTreeView::slot_menuCoordinateNew()
    {
        slot_createPostCoordinate(0);
    }

    //右键"删除所有坐标系"：清空会话记录（面板内退编辑+发信号重建；全局节点树骨架自有）
    void mPostTreeView::slot_menuCoordinateDeleteAll()
    {
        if (mPostInfoHub::getInstance()->coordinateTreeRecords().isEmpty())
            return;
        mPostInfoHub::getInstance()->clearCoordinateRecords();
        mGlobalSignals::getInstance()->outputMessageSig(QString::fromUtf8("已删除所有用户坐标系！"), true);
    }

    //——坐标系显隐（2026-11-26 显隐态驱动，交互对齐部件显隐菜单）——
    //状态与路由单入口 hub setCoordinateVisible：用户系=面板记录（轴符号+定义点标记
    //随记录显隐），全局/文件系=hub 覆盖仓+树 applyCoordinateSymbolVisible 直应用。
    //选中收集内联（同 slot_removeCoordinateNode 口径：先收集后作用，显隐路径可能
    //触发面板信号使选中索引失效）；右键派发已保证多选同为坐标系子节点

    //右键"显示当前坐标系"：选中集合显示（用户显式动作，全局/文件系附带相机对准
    //坐标系原点——保留原全局系选中显示观感；用户系面板路径本就不动相机）
    void mPostTreeView::slot_menuShowCurrentCoordinate()
    {
        QList<int> ids;
        for (const QModelIndex& idx : getSelectIndex())
        {
            if (getTreeTypeByModelIndex(idx) == MxFunctions::PostCoordinateChildItem)
                ids.append(getPhyIdByModelIndex(idx));
        }
        if (ids.isEmpty())
            return;
        for (int id : ids)
            mPostInfoHub::getInstance()->setCoordinateVisible(id, true, /*fitCamera*/true);
        mGlobalSignals::getInstance()->outputMessageSig(
            QString::fromUtf8("已显示 %1 个坐标系").arg(ids.size()), true);
    }

    //右键"隐藏当前坐标系"：选中集合隐藏
    void mPostTreeView::slot_menuHideCurrentCoordinate()
    {
        QList<int> ids;
        for (const QModelIndex& idx : getSelectIndex())
        {
            if (getTreeTypeByModelIndex(idx) == MxFunctions::PostCoordinateChildItem)
                ids.append(getPhyIdByModelIndex(idx));
        }
        if (ids.isEmpty())
            return;
        for (int id : ids)
            mPostInfoHub::getInstance()->setCoordinateVisible(id, false);
        mGlobalSignals::getInstance()->outputMessageSig(
            QString::fromUtf8("已隐藏 %1 个坐标系").arg(ids.size()), true);
    }

    //右键"隐藏其他坐标系"：选中集合显示（批量动作不动相机），其余三类全集隐藏
    //（集合口径单源 mCoordinateVisibilityPolicy::hideOtherCoordinateTargets）
    void mPostTreeView::slot_menuHideOtherCoordinate()
    {
        QList<int> selectedIds;
        for (const QModelIndex& idx : getSelectIndex())
        {
            if (getTreeTypeByModelIndex(idx) == MxFunctions::PostCoordinateChildItem)
                selectedIds.append(getPhyIdByModelIndex(idx));
        }
        if (selectedIds.isEmpty())
            return;
        mPostInfoHub* hub = mPostInfoHub::getInstance();
        for (int id : selectedIds)
            hub->setCoordinateVisible(id, true);
        const QList<int> hideIds = mCoordinateVisibilityPolicy::hideOtherCoordinateTargets(
            hub->allCoordinateIds(), selectedIds);
        for (int id : hideIds)
            hub->setCoordinateVisible(id, false);
        mGlobalSignals::getInstance()->outputMessageSig(
            QString::fromUtf8("已隐藏其他 %1 个坐标系").arg(hideIds.size()), true);
    }

    //右键"显示全部坐标系"：三类全集显示（批量动作不动相机）
    void mPostTreeView::slot_menuShowAllCoordinate()
    {
        mPostInfoHub* hub = mPostInfoHub::getInstance();
        const QList<int> ids = hub->allCoordinateIds();
        if (ids.isEmpty())
            return;
        for (int id : ids)
            hub->setCoordinateVisible(id, true);
        mGlobalSignals::getInstance()->outputMessageSig(QString::fromUtf8("已显示全部坐标系"), true);
    }

    //右键"隐藏全部坐标系"：三类全集隐藏
    void mPostTreeView::slot_menuHideAllCoordinate()
    {
        mPostInfoHub* hub = mPostInfoHub::getInstance();
        const QList<int> ids = hub->allCoordinateIds();
        if (ids.isEmpty())
            return;
        for (int id : ids)
            hub->setCoordinateVisible(id, false);
        mGlobalSignals::getInstance()->outputMessageSig(QString::fromUtf8("已隐藏全部坐标系"), true);
    }

    void mPostTreeView::slot_updatePostBrowserTreeStatus(MxFunctions::BrowserTreeType type, int phyID, int caseID, MxFunctions::BrowserTreeStatus statu)
    {
        //独立后处理树仅在后处理模型上下文有效（前处理工况根分支随树独立不可达，已删）
        if (!getCVM->isPostModel())
        {
            return;
        }

        //结果类节点统一挂"云图"根（PostCloudRootPhyID）——"结果"根已随 2D 类
        //去节点化移除（曲线/报告/路径不再有树节点），仅扫描云图根
        mPostTreeItem* parentItem = _treeModel->getParentItem(ResultParentItem, PostCloudRootPhyID);

        if (parentItem == nullptr)
            return;

        for (auto item : parentItem->getChildrenItem())
        {
            if (getTreeTypeByItem(item) == type && getPhyIdByItem(item) == phyID && statu != getStatusByItem(item))
                setTreeItemStatus(item, statu);
        }
    }

    void mPostTreeView::rebuildPostQueryTree(int modelID)
    {
        // R2 修复（材料/属性/集合子树重建换源）：旧 db 读数源（postModelData 族
        // +getMaterialParts/getSectionParts）随库族退役断供，X1 件2 期间坍缩早退。
        // 现：材料/属性桶=桥模型旁路（postMaterialSectionBuckets，旧投影层 A4/A15
        // 归桶口径）；集合=SetStore 四桶（T3c 已迁，键=当前模型绑定的结果名）。
        // 部件名回查=q.partName（v1.7）。唯一调用方
        // slot_updatePostModelTree 已拦无会话早退，此处不再重复设门。

        //材料/属性（截面数据）：名 -> 部件ID列表；排序保证树节点顺序稳定
        auto sortedKeys = [](const QHash<QString, QVector<int>>& data)
        {
            QStringList keys = data.keys();
            std::sort(keys.begin(), keys.end());
            return keys;
        };

        const auto q = MIOFile::findPostCorpusQuery(MIOFile::currentModelPostName());

        //材料/属性根为固定骨架（addPostModelTree 创建）：此处仅重建子节点，无数据时保持空根
        auto rebuildPartGroupTree = [&](MxFunctions::BrowserTreeType rootType, MxFunctions::BrowserTreeType childType,
            MxFunctions::BrowserTreeType partType, const QHash<QString, QVector<int>>& nameParts)
        {
            mPostTreeItem* rootItem = _treeModel->getParentItem(rootType);
            if (rootItem == nullptr) return;
            if (rootItem->getChildrenSize() > 0)
            {
                _treeModel->removeTreeChildrenItem(rootItem);
            }

            for (const QString& name : sortedKeys(nameParts))
            {
                const QVector<int>& partIds = nameParts.value(name);
                //名称节点 phyID 用名称记忆稳定ID（批次B1）：重建顺序变化不漂移，
                //视口选中记忆按 key 存取不受重建影响（原用遍历序号）
                mPostTreeItem* nameItem = new mPostTreeItem(modelID, childType, name, _treeModel->stableNameItemId(name));
                _treeModel->appendChildren(rootItem, nameItem);

                QVector<mPostTreeItem*> partChildItems;
                partChildItems.reserve(partIds.size());
                for (int partId : partIds)
                {
                    QString partName = q ? QString::fromStdString(q->partName(1, partId)) : QString();
                    partChildItems.push_back(new mPostTreeItem(modelID, partType, partName, partId));
                }
                _treeModel->appendChildren(nameItem, std::move(partChildItems));
            }
        };

        const PostMaterialSectionBuckets buckets = postMaterialSectionBuckets(MIOFile::currentModelPostName());
        rebuildPartGroupTree(PostMaterialRootItem, PostMaterialChildItem, PostMaterialPartItem, buckets.materialParts);
        rebuildPartGroupTree(PostSectionRootItem, PostSectionChildItem, PostSectionPartItem, buckets.sectionParts);

        //集合根为固定骨架：分类子根按数据重建（空分类不显示），无数据时保持空根
        mPostTreeItem* setRootItem = _treeModel->getParentItem(PostSetRootItem);
        if (setRootItem == nullptr) return;
        if (setRootItem->getChildrenSize() > 0)
        {
            _treeModel->removeTreeChildrenItem(setRootItem);
        }

        // T3c 换源：集合四族读走 SetStore（std::map 键升序；下方 rebuildSetTree
        // 仍先 keys+sort，显示序不受存储序影响）。db 集合表不再被 GUI 消费
        const auto setStore = MIOFile::findPostSetStore(MIOFile::currentModelPostName());
        QHash<QString, std::vector<int>> elementSets = storeIdHash(setStore ? setStore->elementSets()
            : std::map<std::string, postbridge::PostSetStore::IdMembers>{});
        QHash<QString, std::vector<int>> nodeSets = storeIdHash(setStore ? setStore->nodeSets()
            : std::map<std::string, postbridge::PostSetStore::IdMembers>{});
        QHash<QString, std::vector<std::pair<int, int>>> faceSets = storePairHash(setStore ? setStore->faceSets()
            : std::map<std::string, postbridge::PostSetStore::PairMembers>{});
        QHash<QString, std::vector<std::pair<int, int>>> edgeSets = storePairHash(setStore ? setStore->edgeSets()
            : std::map<std::string, postbridge::PostSetStore::PairMembers>{});

        auto rebuildSetTree = [&](MxFunctions::BrowserTreeType subRootType, MxFunctions::BrowserTreeType childType,
            const QString& subRootName, const auto& nameIds)
        {
            if (nameIds.isEmpty()) return;

            mPostTreeItem* subRootItem = new mPostTreeItem(modelID, subRootType, subRootName);
            _treeModel->appendChildren(setRootItem, subRootItem);

            QStringList names = nameIds.keys();
            std::sort(names.begin(), names.end());
            QVector<mPostTreeItem*> setChildItems;
            setChildItems.reserve(names.size());
            for (const QString& name : names)
            {
                //名称记忆稳定ID（批次B1）：集合按名称索引无数字ID，原用重建序号
                //会在重建顺序变化时使 key 漂移（视口选中记忆失效）
                setChildItems.push_back(new mPostTreeItem(modelID, childType, name, _treeModel->stableNameItemId(name)));
            }
            _treeModel->appendChildren(subRootItem, std::move(setChildItems));
        };

        rebuildSetTree(PostSetElementRootItem, PostSetElementChildItem, "单元集合", elementSets);
        rebuildSetTree(PostSetNodeRootItem, PostSetNodeChildItem, "节点集合", nodeSets);
        rebuildSetTree(PostSetFaceRootItem, PostSetFaceChildItem, "面集合", faceSets);
        rebuildSetTree(PostSetEdgeRootItem, PostSetEdgeChildItem, "边集合", edgeSets);
        //部件集合：仅 GUI 面板创建（mxdb 集合块无该类型，不随文件导入）；
        //同上换源 SetStore（partSets 恒空=导入侧不播种的既定预期）
        QHash<QString, QVector<int>> partSetsHash;
        if (setStore)
            for (const auto& kv : setStore->partSets())
            {
                QVector<int> ids;
                for (int id : kv.second) ids.append(id);
                partSetsHash.insert(QString::fromStdString(kv.first), ids);
            }
        rebuildSetTree(PostSetPartRootItem, PostSetPartChildItem, "部件集合", partSetsHash);
    }

    std::set<int> mPostTreeView::collectPostMaterialSectionPartIds()
    {
        std::set<int> partIds;
        // R2 修复：材料/截面桶换桥模型旁路（旧空表兜底随 rebuildPostQueryTree
        // 恢复一并接通——树上有名节点后右键显隐也要能反查到部件号）
        const PostMaterialSectionBuckets buckets = postMaterialSectionBuckets(MIOFile::currentModelPostName());
        const QHash<QString, QVector<int>>& materialParts = buckets.materialParts;
        const QHash<QString, QVector<int>>& sectionParts = buckets.sectionParts;

        QModelIndexList idxs = getSelectIndex();
        for (auto idx : idxs)
        {
            MxFunctions::BrowserTreeType type = getTreeTypeByModelIndex(idx);
            if (type == PostMaterialChildItem || type == PostSectionChildItem)
            {
                //材料名/属性名（截面名）节点按文本从数据库反查部件列表
                QString name = getTextByModelIndex(idx);
                const QHash<QString, QVector<int>>& nameParts =
                    (type == PostMaterialChildItem) ? materialParts : sectionParts;
                for (int partId : nameParts.value(name))
                    partIds.insert(partId);
            }
            else if (type == PostMaterialPartItem || type == PostSectionPartItem)
            {
                partIds.insert(getPhyIdByModelIndex(idx));
            }
        }
        return partIds;
    }

    QStringList mPostTreeView::selectedPostSetNames(BrowserTreeType childType)
    {
        QStringList names;
        QModelIndexList idxs = getSelectIndex();
        for (auto idx : idxs)
        {
            if (getTreeTypeByModelIndex(idx) != childType) continue;
            names.append(getTextByModelIndex(idx));
        }
        return names;
    }

    QStringList mPostTreeView::allPostSetNames(BrowserTreeType childType)
    {
        // T3c 换源：各族集合名表改走 SetStore（names 按名升序；旧 QHash::keys()
        // 无序——显隐操作按名取成员，序不影响结果，序差=known-diff 稳定化）
        const auto store = MIOFile::findPostSetStore(MIOFile::currentModelPostName());
        if (!store) return QStringList();
        const auto toList = [](const std::vector<std::string>& names)
        {
            QStringList out;
            for (const auto& n : names) out << QString::fromStdString(n);
            return out;
        };
        switch (childType)
        {
        case PostSetElementChildItem: return toList(store->names(postbridge::PostSetStore::SetType::Element));
        case PostSetNodeChildItem:    return toList(store->names(postbridge::PostSetStore::SetType::Node));
        case PostSetFaceChildItem:    return toList(store->names(postbridge::PostSetStore::SetType::Face));
        case PostSetEdgeChildItem:    return toList(store->names(postbridge::PostSetStore::SetType::Edge));
        case PostSetPartChildItem:    return toList(store->names(postbridge::PostSetStore::SetType::Part));
        default:                      return QStringList();
        }
    }

    QHash<int, QList<int>> mPostTreeView::collectPostElementSetEleIds(const QStringList& setNames)
    {
        QHash<int, QList<int>> partEles;

        // T3c 换源：单元集成员表改走 SetStore；单元→部件反查改经 q 的 parts(1)
        // 整表（q3ElePartMap 同款，首部件命中与旧 getPartIDByEleID 同判）。q 空
        //（native/vtk、无桥会话）回落旧逐查 db 保行为
        const auto store = MIOFile::findPostSetStore(MIOFile::currentModelPostName());
        if (!store) return partEles;
        const auto q = MIOFile::findPostCorpusQuery(MIOFile::currentModelPostName());
        const QHash<int, int> elePart = qElePartMap(q);
        for (const QString& setName : setNames)
        {
            postbridge::PostSetStore::IdMembers members;
            if (!store->elementMembers(setName.toStdString(), members)) continue;
            for (int eleId : members)
            {
                int partId = elePart.value(eleId, -1);   // X1 件2：q 无会话按 -1 跳过（旧 db 反查退役）
                if (partId < 0) continue;
                partEles[partId].append(eleId);
            }
        }
        return partEles;
    }

    void mPostTreeView::showPostElementSets(const QStringList& setNames)
    {
        QHash<int, QList<int>> partEles = collectPostElementSetEleIds(setNames);
        if (partEles.isEmpty()) return;

        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;
        auto postRender = postRend->getPostRender();
        if (!postRender) return;

        //集合所在部件若处于部件级隐藏（如部件"隐藏全部"），恢复部件显示后仅显示集合单元：
        //先把隐藏部件的全部单元设为隐藏，再恢复部件显示，最后由下方仅显示集合单元
        auto frameProxy = postRender->frameProxy(postRender->currentFrame());
        auto queryProxy = frameProxy ? frameProxy->getRendQueryDataProxy() : nullptr;
        std::set<int> hiddenPartIds;
        if (queryProxy != nullptr)
        {
            for (auto it = partEles.constBegin(); it != partEles.constEnd(); ++it)
            {
                if (!queryProxy->getPartVisible(it.key()))
                    hiddenPartIds.insert(it.key());
            }
        }
        if (!hiddenPartIds.empty())
        {
            // P4-b T6 换源：整包隐藏用的部件全部单元真实号改经 q 的 elementIds()
            // 读取（与旧 cell_rid 同源同序，帧口径沿 getModelData(1)）。q 空=无桥
            // 会话（纯防御）——按空表处理不写单元显隐，与旧链 partData 为空
            // continue 同判；部件级显示恢复（下方 updateOneModelOperate）不受影响
            const auto q = MIOFile::findPostCorpusQuery(MIOFile::currentModelPostName());
            QString viewName = postRend->getViewportName();
            for (int partId : hiddenPartIds)
            {
                // X1 件2：db 部件存在性判随库族退役删（q 路径直写，q 空防御=空表）
                const std::vector<int> eleIds =
                    q ? q->part(1, partId).elementIds() : std::vector<int>();
                QList<int> allEles;
                allEles.reserve(static_cast<int>(eleIds.size()));
                for (int rid : eleIds)
                    allEles.append(rid);
                if (!allEles.isEmpty())
                    MIOFile::setPostEleVisualDispatch(postRend->getPostDataName(), viewName, partId, allEles, false);   // X0：显隐写族分派（showPostElementSets 恢复路径；postName 须传登记名：空串恒不命中已登记视口）
            }
            postRender->updateOneModelOperate({ mxr::ShowOnePartOperate, hiddenPartIds });
        }

        applyPostElementVisual(partEles, true);
        //受影响部件=集合所在部件∪被整包隐藏后恢复的部件（两类部件的单元显隐都变了）
        std::set<int> affected = hiddenPartIds;
        for (auto it = partEles.constBegin(); it != partEles.constEnd(); ++it)
            affected.insert(it.key());
        rebuildPostElementRender(affected);
    }

    void mPostTreeView::hidePostElementSets(const QStringList& setNames)
    {
        QHash<int, QList<int>> partEles = collectPostElementSetEleIds(setNames);
        if (partEles.isEmpty()) return;
        applyPostElementVisual(partEles, false);
        std::set<int> affected;
        for (auto it = partEles.constBegin(); it != partEles.constEnd(); ++it)
            affected.insert(it.key());
        rebuildPostElementRender(affected);
    }

    void mPostTreeView::isolatePostElementSets(const QStringList& setNames)
    {
        QHash<int, QList<int>> setEles = collectPostElementSetEleIds(setNames);
        if (setEles.isEmpty()) return;

        //仅显示集合内单元：先隐藏全部单元，再显示集合单元
        std::set<int> allParts = collectAllPostPartIds();
        if (allParts.empty()) return;
        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;

        // P4-b T6 换源：整包隐藏用的部件全部单元真实号改经 q 的 elementIds()
        // 读取（与旧 cell_rid 同源同序，帧口径沿 getModelData(1)）。q 空=无桥
        // 会话（纯防御）——按空表处理不写单元显隐，与旧链 partData 为空
        // continue 同判；后续集合单元恢复与整模型重分类不受影响
        const auto q = MIOFile::findPostCorpusQuery(MIOFile::currentModelPostName());
        QString viewName = postRend->getViewportName();
        // X1 件2：db 部件存在性判随库族退役删（q 路径直写）
        for (int partId : allParts)
        {
            const std::vector<int> eleIds =
                q ? q->part(1, partId).elementIds() : std::vector<int>();
            QList<int> allEles;
            allEles.reserve(static_cast<int>(eleIds.size()));
            for (int rid : eleIds)
                allEles.append(rid);
            if (!allEles.isEmpty())
                MIOFile::setPostEleVisualDispatch(postRend->getPostDataName(), viewName, partId, allEles, false);   // X0：显隐写族分派（isolatePostElementSets 整包隐藏；postName 须传登记名：空串恒不命中已登记视口）
        }
        applyPostElementVisual(setEles, true);
        //全部件单元显隐都变了：整模型重分类（边界/内部按当前显隐重算，空洞消除）
        rebuildPostElementRender(allParts);
    }

    void mPostTreeView::rebuildPostElementRender(const std::set<int>& reclassifyParts)
    {
        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;
        auto postRender = postRend->getPostRender();
        if (!postRender) return;

        mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
        if (guidata == nullptr) return;

        /*
        * 受影响部件面拓扑重分类（修：单元集隐藏后模型出现空洞）：
        * 边界/内部面分类在 ParseMesh 时按当时单元显隐生成——单元显隐变化后不重建，
        * 被藏单元的邻接面仍是"内部面"（渲染只画边界面表）→ 空洞。
        * ParseMesh 的 faceBuilt 守卫（防多帧共享部件重复构建的内存保护）会跳过已建
        * 部件，故先清受影响部件的面数据使其重新收录；_curHiddenFaces/_viewFaceDatamap/
        * _viewEdgeDatamap 按 (cid,局部面号) 键跨拓扑重建稳定（classifyAndWriteFaces 末尾
        * refreshFaceIsShow 回放），不清。默认空集=仅重建渲染不改拓扑（部件级显隐路径）。
        */
        if (!reclassifyParts.empty())
        {
            //分账（T3c）：fd（_partfacedata 面拓扑表）写侧 clear 17 行是渲染拓扑
            //重建（ParseMesh 重分类）的输入复位——显隐活状态/渲染 D9 契约区，
            //不随集合批换源，收口批随显隐族统一裁决。 getModelData/getPartData
            //句柄读（显隐 maskEleNum、存在性判、写操作喂点）同族留守
            // X1 件2：db 面拓扑表（_partfacedata）清侧随库族退役删（分类链 X0 销账同族）；
            // 渲染重建由 rebuildPostElementRender 承担。
        }

        // X1 件2：ParseMesh 重分类链随 db 库族退役删（X0 销账；渲染侧 RebuildModelData 承担重建）。
        postRender->frameProxy(postRender->currentFrame())->getModelRenderDataProxy()->RebuildModelData();
        postRender->updateAllModelOperate(mxr::ImportOperate);
        postRender->updateAllModelOperate(mxr::UpdateMinMax);
        //update() 只是异步调度，GL 后端要等下一次事件才重绘；updatePaint 立即渲染
        postRend->updatePaint();
    }

    //////////////////////////////////////////////////////////////////////////
    // mPostBrowserWindow
    //////////////////////////////////////////////////////////////////////////
    mPostBrowserWindow* mPostBrowserWindow::_instance = nullptr;

    //////////////////////////////////////////////////////////////////////////
    // 节点/面/边集显隐实现已随显隐功能取消（用户定案 2026-11-12）整组移除：
    // 面/边级隐藏在新渲染器无消费链（渲染库不读 face_is_show/hidden_edge_pairs），
    // 节点点显示机制随之一并下线；单元/部件集显隐保留（单元级/部件级通道工作正常）
    //////////////////////////////////////////////////////////////////////////

    //////////////////////////////////////////////////////////////////////////
    // 部件集合显隐（GUI 面板创建；mxdb 集合块无部件集类型，库内 _partSets 仅有会话数据）
    // 部件级显隐走 Show/HideOnePartOperate，显示时恢复集合部件被单元级隐藏的单元
    //////////////////////////////////////////////////////////////////////////
    namespace
    {
        std::set<int> collectPostPartSetIds(const QStringList& setNames)
        {
            std::set<int> partIds;

            // T3c 换源：部件集成员表改走 SetStore
            const auto store = MIOFile::findPostSetStore(MIOFile::currentModelPostName());
            if (!store) return partIds;
            for (const QString& setName : setNames)
            {
                postbridge::PostSetStore::IdMembers members;
                if (store->partMembers(setName.toStdString(), members))
                    for (int partId : members)
                        partIds.insert(partId);
            }
            return partIds;
        }
    }

    void mPostTreeView::showPostPartSets(const QStringList& setNames)
    {
        std::set<int> parts = collectPostPartSetIds(setNames);
        if (parts.empty()) return;

        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;
        auto postRender = postRend->getPostRender();
        if (!postRender) return;

        postRender->updateOneModelOperate({ mxr::ShowOnePartOperate, parts });
        //部件显示不清除单元级隐藏（cell_info.is_show），集合部件有隐藏单元时一并恢复
        if (restoreShownPostPartElements(parts))
        {
            rebuildPostElementRender(parts);
            return;
        }
        postRend->updatePaint();
    }

    void mPostTreeView::hidePostPartSets(const QStringList& setNames)
    {
        std::set<int> parts = collectPostPartSetIds(setNames);
        if (parts.empty()) return;

        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;
        auto postRender = postRend->getPostRender();
        if (!postRender) return;

        postRender->updateOneModelOperate({ mxr::HideOnePartOperate, parts });
        postRend->updatePaint();
    }

    void mPostTreeView::isolatePostPartSets(const QStringList& setNames)
    {
        //仅显示集合内部件：先隐藏全部部件，再显示集合部件（并恢复其单元级隐藏）
        std::set<int> setParts = collectPostPartSetIds(setNames);
        if (setParts.empty()) return;

        std::set<int> allParts = collectAllPostPartIds();
        if (allParts.empty()) return;

        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;
        auto postRender = postRend->getPostRender();
        if (!postRender) return;

        postRender->updateAllModelOperate(mxr::HideOnePartOperate);
        postRender->updateOneModelOperate({ mxr::ShowOnePartOperate, setParts });
        if (restoreShownPostPartElements(setParts))
        {
            rebuildPostElementRender(setParts);
            return;
        }
        postRend->updatePaint();
    }

    void mPostTreeView::applyPostElementVisual(const QHash<int, QList<int>>& partEles, bool isShow)
    {
        if (partEles.isEmpty()) return;

        auto postRend = getCVM->getPostRenderWidget();
        if (!postRend) return;


        QString viewName = postRend->getViewportName();
        // postName 须传登记名：写族分派按 getPostDataName 直比匹配视口，空串恒不命中已登记视口
        const QString postName = postRend->getPostDataName();
        for (auto it = partEles.constBegin(); it != partEles.constEnd(); ++it)
        {
            MIOFile::setPostEleVisualDispatch(postName, viewName, it.key(), it.value(), isShow);   // X0：显隐写族分派
        }
    }
}
