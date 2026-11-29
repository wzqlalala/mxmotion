#include "mTreeModel.h"
#include <QRegularExpression>
//【部件名唯一】部件重命名自动 _2 后缀需经 GeoManager 取 GN 名表
#include "mGeoManager.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mModelData.h"
#include "mDataStatusManager.h"
#include "mContainerOperation.h"
#include "mMechGlobalSignals.h"
#include "mWorkbenchExtensionProvider.h"

using namespace MxFunctions;
using namespace MechCommon;
namespace MechPreData
{
    static QCollator* collator = nullptr;

    mTreeModel::mTreeModel(int modelDataID, QObject* parent) : QAbstractItemModel(parent)
    {
        m_root = new mTreeItem;
        AddModelTree(modelDataID);
    }

    mTreeModel::~mTreeModel() {
        deleteTreeItem(m_root);
    }

    void mTreeModel::indexItemRecursive(mTreeItem* item)
    {
        if (!item) return;
        // 根节点一般不放入索引
        if (item != m_root) {
            m_index.insert(item->key, item);
        }
        for (auto* c : item->children) indexItemRecursive(c);
    }

    void mTreeModel::deindexItemRecursive(mTreeItem* item)
    {
        if (!item) return;
        if (item != m_root) {
            m_index.remove(item->key);
        }
        for (auto* c : item->children) deindexItemRecursive(c);
    }


    inline void mTreeModel::deleteTreeItem(mTreeItem* item)
    {
        for (auto* c : item->children) deleteTreeItem(c);
        delete item;
        item = nullptr;
    }

    void mTreeModel::appendChildren(mTreeItem* parentItem, QVector<mTreeItem*>&& newChildren)
    {
        if (!parentItem) parentItem = m_root;
        if (newChildren.isEmpty()) return;

        const int first = parentItem->children.size();
        const int last = first + newChildren.size() - 1;

        QModelIndex parentIdx = indexFromItem(parentItem);

        beginInsertRows(parentIdx, first, last);

        // 重要：在插入期间建立一致的 parent/children 关系
        parentItem->children.reserve(parentItem->children.size() + newChildren.size());
        for (mTreeItem* c : newChildren) {
            c->parent = parentItem;
            parentItem->children.push_back(c);
            indexItemRecursive(c); // 你原来的索引逻辑
            if (parentItem->parent)
            {
                parentItem->_childStatuCount[c->_status]++;
                revaluateMyStatus(parentItem);
            }
        }

        endInsertRows();
    }

    void mTreeModel::appendChildren(mTreeItem* parentItem, mTreeItem* newChildren)
    {
        if (!parentItem) parentItem = m_root;
        if (!newChildren) return;

        const int first = parentItem->children.size();
        const int last = first;

        QModelIndex parentIdx = indexFromItem(parentItem);

        beginInsertRows(parentIdx, first, last);

        newChildren->parent = parentItem;
        parentItem->children.push_back(newChildren);
        indexItemRecursive(newChildren); // 你原来的索引逻辑

        parentItem->_childStatuCount[newChildren->_status]++;
        revaluateMyStatus(parentItem);
        endInsertRows();
    }

    void mTreeModel::appendAssemblyItem(mTreeItem* parentItem, mTreeItem* childItem, int parentAssemblyId)
    {
        if (!childItem) return;
        //先记录父装配ID再挂载注册索引，保证 m_index 中装配实例 key 含完整身份
        childItem->key._parentID = parentAssemblyId;
        appendChildren(parentItem, childItem);
    }

    void mTreeModel::insertChildren(mTreeItem* parentItem, mTreeItem* newChildren, MxFunctions::BrowserTreeType treeType)
    {
        if (!parentItem) parentItem = m_root;
        if (!newChildren) return;

        int i = 0;
        if (treeType != TreeRootItem)
        {
            for (; i < parentItem->children.size(); i++)
            {
                if (parentItem->children[i]->key._treeType == treeType)
                {
                    i++;
                    break;
                }
            }
        }
        QModelIndex parentIdx = indexFromItem(parentItem);

        beginInsertRows(parentIdx, i, i);

        newChildren->parent = parentItem;
        parentItem->children.insert(i ,newChildren);
        indexItemRecursive(newChildren); // 你原来的索引逻辑

        parentItem->_childStatuCount[newChildren->_status]++;
        revaluateMyStatus(parentItem);

        endInsertRows();
    }

    void mTreeModel::insertChildren(mTreeItem* parentItem, mTreeItem* newChildren, mTreeItem* lastItem)
    {
        if (!parentItem) parentItem = m_root;
        if (!newChildren) return;

        int i = 0;
        if (lastItem != nullptr)
        {
            for (; i < parentItem->children.size(); i++)
            {
                if (parentItem->children[i] == lastItem)
                {
                    i++;
                    break;
                }
            }
        }
        QModelIndex parentIdx = indexFromItem(parentItem);

        beginInsertRows(parentIdx, i, i);

        newChildren->parent = parentItem;
        parentItem->children.insert(i, newChildren);
        indexItemRecursive(newChildren); // 你原来的索引逻辑

        parentItem->_childStatuCount[newChildren->_status]++;
        revaluateMyStatus(parentItem);

        endInsertRows();
    }

    void mTreeModel::revaluateMyStatus(mTreeItem* parentItem)
    {
        //状态冒泡的终点：隐形根、模型根、后处理模型根不再向上传递
        //（m_root 经私有构造创建，_childStatuCount 为空且无父节点，向上访问会越界；
        //  视图树本地类型按防御性处理，正常不会出现在本模型中）
        int stopType = parentItem->key._treeType;
        if (parentItem == m_root
            || stopType == ModelRootItem || stopType == PostTreeRootItem
            || ViewTreeTypes::isLocalTreeType(stopType))
        {
            return;
        }

        QModelIndex idx = indexFromItem(parentItem);
        if (parentItem->_childStatuCount[Tree_Failure] > 0)
        {
            if (parentItem->_status != Tree_Failure)
            {
                parentItem->getParentItem()->_childStatuCount[parentItem->_status]--;
                parentItem->getParentItem()->_childStatuCount[Tree_Failure]++;
                parentItem->_status = Tree_Failure;

                emit dataChanged(idx, idx, {Roles::StatusRole});
            }
        }
        else if (parentItem->_childStatuCount[Tree_Update] > 0)
        {
            if (parentItem->_status != Tree_Update)
            {
                parentItem->getParentItem()->_childStatuCount[parentItem->_status]--;
                parentItem->getParentItem()->_childStatuCount[Tree_Update]++;
                parentItem->_status = Tree_Update;
                emit dataChanged(idx, idx, { Roles::StatusRole });
            }
        }
        else if (parentItem->_childStatuCount[Tree_Wrong] > 0)
        {
            if (parentItem->_status != Tree_Yes && parentItem->_status != Tree_Wrong)
            {
                parentItem->getParentItem()->_childStatuCount[parentItem->_status]--;
                parentItem->getParentItem()->_childStatuCount[Tree_Yes]++;
                parentItem->_status = Tree_Yes;
                emit dataChanged(idx, idx, { Roles::StatusRole });
            }
        }
        else if (parentItem->_status != Tree_Yes)
        {
            parentItem->getParentItem()->_childStatuCount[parentItem->_status]--;
            parentItem->getParentItem()->_childStatuCount[Tree_Yes]++;
            parentItem->_status = Tree_Yes;
            emit dataChanged(idx, idx, { Roles::StatusRole });
        }
        revaluateMyStatus(parentItem->getParentItem());
    }


    mTreeItem* mTreeModel::itemFromIndex(const QModelIndex& idx) const
    {
        return idx.isValid() ? static_cast<mTreeItem*>(idx.internalPointer()) : m_root;
    }

    mItemKey mTreeModel::itemKeyFromIndex(const QModelIndex& idx) const
    {
        if(!idx.isValid()) return mItemKey();
        auto item = itemFromIndex(idx);

        mItemKey key;
        key._modelID = item->key._modelID;
        key._treeType = item->key._treeType;
        key._phyID = item->key._phyID;
        //合流：_caseID（dev 工况区分）与 _parentID（中性引擎装配实例父ID）并集保留
        key._caseID = item->key._caseID;
        key._parentID = item->key._parentID;
        return key;
    }

    //模型节点下固定分组唯一来源：AddModelTree 与 clearModelTree 共用，杜绝两份列表不同步
    static QVector<mTreeItem*> createModelGroupItems(int modelDataID)
    {
        QVector<mTreeItem*> childrens;
        childrens.reserve(10);
        mTreeItem* children = new mTreeItem(modelDataID, ModelParentItem, "部件");
        childrens.push_back(children);
        //装配分组隐藏（后续再开发）：分组不创建，装配树填充/右键菜单随 getParentItem 落空整体失效
        if (AssemblyTreeEnabled)
        {
            children = new mTreeItem(modelDataID, AssemblyParentItem, "装配");
            childrens.push_back(children);
        }
        children = new mTreeItem(modelDataID, MaterialParentItem, "材料");
        childrens.push_back(children);
        children = new mTreeItem(modelDataID, PropertyParentItem, "截面属性");
        childrens.push_back(children);
        children = new mTreeItem(modelDataID, CoordinateParentItem, "坐标系");
        childrens.push_back(children);
        children = new mTreeItem(modelDataID, InteractionParentItem, "相互作用");
        childrens.push_back(children);
        children = new mTreeItem(modelDataID, MeshParentItem, "网格剖分");
        childrens.push_back(children);
        //合流：dev 侧新增分组（载荷/边界/全局参数设置）并入本表
        children = new mTreeItem(modelDataID, LoadManagerParentItem, "载荷");
        childrens.push_back(children);
        children = new mTreeItem(modelDataID, BoundaryManagerParentItem, "边界");
        childrens.push_back(children);
        children = new mTreeItem(modelDataID, GlobalParamParentItem, "全局参数设置");
        childrens.push_back(children);

        // 扩展工作台定制模型根下分组节点（无注册贡献者时为空操作）
        for (auto* contributor : MechCommon::preTreeContributors())
        {
            if (contributor)
                contributor->customizeModelGroupItems(modelDataID, childrens);
        }
        return childrens;
    }

    void mTreeModel::AddModelTree(int modelDataID)
    {
        mItemKey key;
        key._modelID = modelDataID;
        key._treeType = ModelRootItem;

        mTreeItem* parentItem = treeItemFromKey(key);
        if (parentItem)
        {
            removeTreeChildrenItem(parentItem);
        }
        else
        {
            //模型树名称直接取模型数据名称（模型创建时已由 mViewportModelManager 命名并写入 modelData）
            const QString treeName = VMManager->getViewportModel(modelDataID)->getModelData()->getModelDataName();

            QVector<mTreeItem*> childrens;
            parentItem = new mTreeItem(modelDataID, ModelRootItem, treeName);
            childrens.push_back(parentItem);
            appendChildren(m_root, std::move(childrens));
        }

        //把"创建早于树命名"的前处理视口占位名（视口-N）回填为 "模型名· 视口-N"
        //名称取模型数据名称（新建与已存在两种路径均有效）
        if (parentItem && parentItem->key._treeType == ModelRootItem)
        {
            if (auto viewportModel = VMManager->getViewportModel(modelDataID))
            {
                const QString modelName = viewportModel->getModelData()->getModelDataName();
                static const QRegularExpression placeholderRe(QString::fromUtf8("^视口-\\d+$"));
                for (int vpID : viewportModel->getAllViewportIDs())
                {
                    auto sub = viewportModel->getSubWindowByViewportID(vpID);
                    auto priv = sub ? viewportModel->getViewportPrivate(sub) : nullptr;
                    if (priv && priv->getViewportType() == Viewport3D
                        && placeholderRe.match(priv->getViewportName()).hasMatch())
                    {
                        viewportModel->renameViewport(vpID, modelName + QString::fromUtf8("· ") + priv->getViewportName());
                    }
                }
            }
        }

        appendChildren(parentItem, createModelGroupItems(modelDataID));
        setCurrentModelID(modelDataID);
    }

    //AddPostModelTree 及后处理分组 API 已随树模型独立迁出
    //（PostWindow::mPostTreeModel 承接，本模型仅服务前处理树）
    //注：远端 dev_base 对旧 AddPostModelTree 的"树名直接取模型数据名称"修复
    //已同步移植至 mPostTreeModel::addPostModelTree

    void mTreeModel::clearModelTree(mTreeItem* item, int modelDataID)
    {
        removeTreeChildrenItem(item);

        //节点换绑新模型ID：仅改 key._modelID 会让键值与哈希值不一致
        //（hash(mItemKey) 以 _modelID 为种子），直接 m_index.insert 后
        //旧桶残留垃圾条目，后续查找/删除可能命中失效节点导致视图不刷新。
        //正确做法是解除索引、改键、再重建索引
        deindexItemRecursive(item);
        item->key._modelID = modelDataID;
        indexItemRecursive(item);

        appendChildren(item, createModelGroupItems(modelDataID));
        setCurrentModelID(modelDataID);
    }

    bool mTreeModel::removeTreeItem(mTreeItem* item)
    {
        if (!item) return false;
        mTreeItem* parentItem = item->parent;   // 假设你有 parent 指针
        if (!parentItem) return false;          // 没父节点通常代表 root，不建议这样删

        int row = parentItem->children.indexOf(item);
        if (row < 0) return false;

        QModelIndex parentIdx = indexFromItem(parentItem);
        return removeRows(row, 1, parentIdx);
    }

    //后处理分组五件套（addPostModelGroup/removePostModelGroup/renamePostModelGroup/
    //findPostModelGroup/getPostModelGroupPartIds/getPostModelGroups）已随树模型独立迁出

    bool mTreeModel::removeTreeChildrenItem(mTreeItem* parentItem)
    {
        if (!parentItem) return false;
        int cout = parentItem->children.size();
        if (cout == 0) return false;

        QModelIndex parentIdx = indexFromItem(parentItem);
        return removeRows(0, cout, parentIdx);
    }

    void mTreeModel::nameFilterTree(const QString& filterStr)
    {
        bool matched;
        for (mTreeItem* item : m_root->children)
        {
            matched = treeItemFilter(filterStr, item);
            item->hidden = !matched;
        }
    }

    void mTreeModel::statusFilterTree(MxFunctions::BrowserTreeStatus filterStatus)
    {
        bool matched;
        for (mTreeItem* item : m_root->children)
        {
            matched = treeItemFilter(filterStatus, item);
            item->hidden = !matched;
        }
    }

    bool mTreeModel::isExistItem(MxFunctions::BrowserTreeType treeType, int modelDataID, int phyID, int caseID) const
    {
        mItemKey key;
        key._treeType = treeType;
        if (modelDataID > -1) key._modelID = modelDataID;
        else  key._modelID = _currentModelID;
        if (phyID > 0) key._phyID = phyID;
        if (caseID > 0) key._caseID = caseID;

        auto it = m_index.find(key);
        if (it != m_index.end()) return true;

        return false;
    }

    QModelIndex mTreeModel::index(int row, int col, const QModelIndex& parentIdx) const
    {
        if (col != 0 || row < 0) return {};
        mTreeItem* p = itemFromIndex(parentIdx);
        if (!p || row >= p->children.size()) return {};
        return createIndex(row, col, p->children[row]);
    }

    QModelIndex mTreeModel::parent(const QModelIndex& childIdx) const
    {
        if (!childIdx.isValid()) return {};
        mTreeItem* child = itemFromIndex(childIdx);
        mTreeItem* p = child ? child->parent : nullptr;
        if (!p || p == m_root) return {};

        mTreeItem* gp = p->parent ? p->parent : m_root;
        int rowInGp = gp->children.indexOf(p);
        return createIndex(rowInGp, 0, p);
    }

    int mTreeModel::rowCount(const QModelIndex& parentIdx) const
    {
        mTreeItem* p = itemFromIndex(parentIdx);
        return p ? p->children.size() : 0;
    }

    QVariant mTreeModel::data(const QModelIndex& idx, int role) const
    {
        if (!idx.isValid()) return {};
        mTreeItem* it = itemFromIndex(idx);

        switch (role) {
        case Qt::DisplayRole: return it->_text;
        case Qt::EditRole:    return it->_text;
        case Roles::StatusRole: return it->_status;
        case Roles::Icon2Role: return it->_iconString;
        case Roles::TypeRole:  return it->key._treeType;
        case Roles::ModelRole:  return it->key._modelID;
        case Roles::PhyidRole:  return it->key._phyID;
        case Roles::CaseidRole: return it->key._caseID;
        case Roles::HiddenRole:return it->hidden;
        default: return {};
        }
    }

    Qt::ItemFlags mTreeModel::flags(const QModelIndex& idx) const
    {
        if (!idx.isValid()) return Qt::NoItemFlags;
        return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable;
    }

    bool mTreeModel::setData(const QModelIndex& idx, const QVariant& value, int role)
    {
        if (!idx.isValid()) return false;
        mTreeItem* it = itemFromIndex(idx);

        if (role == Qt::EditRole) {
            QString newName = value.toString();
            if (newName.isEmpty())
            {
                mGlobalSignals::getInstance()->outputMessageSig(1, "名称不能为空！");
                return false;
            }

            //视图树本地节点类型不出现在本模型中，防御性拦截
            if (ViewTreeTypes::isLocalTreeType(it->key._treeType))
            {
                return false;
            }

            // 扩展工作台自定义节点重命名路由（无需修改 MxFunctions::BrowserTreeType 枚举）
            for (auto* contributor : MechCommon::preTreeContributors())
            {
                if (contributor && contributor->isCustomTreeType(it->key._treeType))
                {
                    if (!contributor->handleRename(this, it, it->key._modelID, it->key._treeType,
                        it->key._phyID, it->_text, newName))
                    {
                        return false;
                    }
                    it->_text = newName;
                    emit dataChanged(idx, idx, { Qt::DisplayRole });
                    return true;
                }
            }

            MxFunctions::PhysicalFieldType renameType = mContainerOperation::mapPhyTypeForTreeType((BrowserTreeType)it->key._treeType);
            if (it->key._treeType == ModelRootItem)
            {
                if (newName == it->_text)
                {
                    return true;
                }

                //重名检查以模型数据名称为准（模型树即模型名称的镜像）
                if (VMManager->isExistModelDataName(newName, it->key._modelID))
                {
                    mGlobalSignals::getInstance()->outputMessageSig("该名称已存在！");
                    return false;
                }
            }
            else if (renameType == Physical_Error)
            {
                mGlobalSignals::getInstance()->outputMessageSig("代码错误，请检查函数mapPhyTypeForTreeType是否完整！");
                return false;
            }
            else if (renameType == Physical_LoadBoundary)
            {
                return LoadBoundaryRename(it, newName);
            }
            else
            {
                //【部件名唯一】部件重命名遇重名不再拒绝，自动加 _2/_3 后缀；
                // GN 名表与 mesh 侧名表都作为冲突源，树文本/数据层统一用最终名
                //（GN 侧经 PartManager::resetName 兜底自动后缀）
                if (renameType == MxFunctions::Physical_Part)
                {
                    GeoNeutralData::mGeoPartManager* partMgr =
                        getCVM->getModelData()->getGeoManager()->getGeoPartMgr();
                    QString candidate = newName;
                    int suffix = 1;
                    while (getCVM->getModelData()->isExistName(renameType, candidate)
                           || (partMgr != nullptr
                               && partMgr->_partNames.contains(candidate)))
                    {
                        ++suffix;
                        candidate = newName + QStringLiteral("_%1").arg(suffix);
                    }
                    if (candidate != newName)
                    {
                        mGlobalSignals::getInstance()->outputMessageSig(
                            QString("名称已存在，自动重命名为 %1").arg(candidate));
                        newName = candidate;
                    }
                }
                else
                {
                    //判断是否重名
                    if (getCVM->getModelData()->isExistName(renameType, newName) && !_isSelectRenames)
                    {
                        if (newName == it->_text)
                        {
                            return true;
                        }
                        mGlobalSignals::getInstance()->outputMessageSig(1, "该名称已存在！");
                        return false;
                    }
                }

                getCVM->getDataStatusManager()->resetName(renameType, it->_text, newName, it->key._phyID);
            }

            it->_text = newName;

            //模型树重命名：同步模型数据名称，并联动该模型前处理视口名前缀（"旧名· 视口-N" -> "新名· 视口-N"）
            //用户手动改过名的视口不跟随
            if (it->key._treeType == ModelRootItem)
            {
                if (auto viewportModel = VMManager->getViewportModel(it->key._modelID))
                {
                    viewportModel->getModelData()->setModelDataName(newName);
                    const QString tag = QString::fromUtf8("· 视口-");
                    for (int vpID : viewportModel->getAllViewportIDs())
                    {
                        auto sub = viewportModel->getSubWindowByViewportID(vpID);
                        auto priv = sub ? viewportModel->getViewportPrivate(sub) : nullptr;
                        if (!priv || priv->getViewportType() != Viewport3D) continue;
                        if (priv->isUserRenamed()) continue;
                        const QString oldName = priv->getViewportName();
                        const int pos = oldName.indexOf(tag);
                        if (pos > 0)
                        {
                            viewportModel->renameViewport(vpID, newName + oldName.mid(pos));
                        }
                    }
                }
            }

            emit dataChanged(idx, idx, { Qt::DisplayRole});
            //同一装配被多个父装配引用时树中存在多实例，重命名需同步全部实例文本
            if ((BrowserTreeType)it->key._treeType == AssemblyChildItem)
            {
                for (auto iter = m_index.begin(); iter != m_index.end(); ++iter)
                {
                    mTreeItem* inst = iter.value();
                    if (inst != it && inst->key._treeType == AssemblyChildItem
                        && inst->key._phyID == it->key._phyID && inst->_text != newName)
                    {
                        inst->_text = newName;
                        QModelIndex instIdx = indexFromItem(inst);
                        if (instIdx.isValid())
                            emit dataChanged(instIdx, instIdx, { Qt::DisplayRole });
                    }
                }
            }
            return true;
        }
        else if (role == Roles::HiddenRole) {
            it->hidden = value.toBool();
            emit dataChanged(idx, idx, { Roles::HiddenRole });
            return true;
        }
        else if (role == Roles::StatusRole) {
            if (it->_status == value.toInt())
            {
                return true;
            }
            it->getParentItem()->_childStatuCount[it->_status]--;
            it->_status = value.toInt();
            it->getParentItem()->_childStatuCount[it->_status]++;
            revaluateMyStatus(it->getParentItem());
            emit dataChanged(idx, idx, { Roles::StatusRole });
            return true;
        }
        else if (role == Roles::TypeRole) {
            it->key._treeType = value.toInt();
            emit dataChanged(idx, idx, { Roles::TypeRole });
            return true;
        }
        else if (role == Roles::Icon2Role) {
            it->_iconString = value.toString();
            emit dataChanged(idx, idx, { Roles::Icon2Role });
            return true;
        }
        else if (role == Qt::DisplayRole) {
            it->_text = value.toString();
            emit dataChanged(idx, idx, { Qt::DisplayRole });
            return true;
        }

        return false;
    }

    QModelIndex mTreeModel::indexFromKey(const mItemKey& key) const
    {
        auto it = m_index.find(key);
        if (it == m_index.end()) return {};
        mTreeItem* item = it.value();
        if (!item || !item->parent) return {};
        int row = item->parent->children.indexOf(item);
        return createIndex(row, 0, item);
    }

    mTreeItem* mTreeModel::treeItemFromKey(const mItemKey& key) const
    {
        auto it = m_index.find(key);
        if (it == m_index.end()) return nullptr;
        return it.value();
    }

    bool mTreeModel::treeItemFilter(const QString& filterStr, mTreeItem* parentItem)
    {
        bool matched;
        bool parentMask = parentItem->_text.contains(filterStr, Qt::CaseInsensitive);
        for (mTreeItem* childitem : parentItem->children)
        {
            matched = treeItemFilter(filterStr, childitem);
            childitem->hidden = !matched;
            parentMask = parentMask || matched;
        }
        return parentMask;
    }

    bool mTreeModel::treeItemFilter(MxFunctions::BrowserTreeStatus filterStatus, mTreeItem* parentItem)
    {
        bool matched;
        bool parentMask = parentItem->_status == filterStatus ? true : false;
        for (mTreeItem* childitem : parentItem->children)
        {
            matched = treeItemFilter(filterStatus, childitem);
            childitem->hidden = !matched;
            parentMask = parentMask || matched;
        }
        return parentMask;
    }

    //postRename（后处理节点重命名同步数据管理器）已随树模型独立迁出
    //（PostWindow::mPostTreeModel::postRename 承接）

    bool mTreeModel::LoadBoundaryRename(mTreeItem* item, const QString& newName)
    {
        ////判断是否重名
        //if (getCVM->getModelData()->isExistName(Physical_LoadBoundary, newName) && !_isSelectRenames)
        //{
        //    if (newName == item->_text)
        //    {
        //        return true;
        //    }
        //    mGlobalSignals::getInstance()->outputMessageSig("该名称已存在！");
        //    return false;
        //}

        //QString oldName = item->_text;
        //int loadboundaryid = item->key._phyID;

        ////获取当前载荷边界实体，判断其是载荷还是边界
        //std::shared_ptr<mLoadBoundaryBase> loadboundary = getCVM->getModelData()->getManager<MechCaseData::mLoadBoundaryManager>(Physical_LoadBoundary).getLoadBoundaryData(loadboundaryid);
        ////根据载荷id获取与其映射的工况id
        //std::unordered_map<int, double> caseMap =
        //    getCVM->getModelData()->getMapRelationManager().getMapRelation<std::unordered_map<int, double>>({ Physical_LoadBoundary, loadboundaryid }, Physical_Case);


        //BrowserTreeType treeType;
        //if (loadboundary->isLoadOrBoundary() == 0) //载荷
        //{
        //    treeType = CaseLoadChildItem;
        //}
        //else if (loadboundary->isLoadOrBoundary() == 1) //边界
        //{
        //    treeType = CaseBCChildItem;
        //}
        //else
        //{
        //    return false;
        //}

        ////管理器节点
        //caseMap[0] = 1;

        //mTreeItem* treeItem;
        //QModelIndex idx;
        //for (auto caseIds : caseMap)
        //{
        //    treeItem = getChildrenItem(treeType, loadboundaryid, caseIds.first);
        //    if (treeItem == nullptr) continue;
        //    treeItem->_text = newName;
        //    idx = indexFromItem(treeItem);
        //    emit dataChanged(idx, idx, { Qt::DisplayRole });
        //}

        //getCVM->getDataStatusManager()->resetName(Physical_LoadBoundary, oldName, newName, item->key._phyID);
        return true;
    }

    mTreeItem* mTreeModel::getParentItem(MxFunctions::BrowserTreeType treeType, int caseID) const
    {
        mItemKey key;
        key._modelID = _currentModelID;
        key._treeType = treeType;
        if (caseID > -999) key._phyID = caseID;
        return treeItemFromKey(key);
    }

    QModelIndex mTreeModel::getParentIndex(MxFunctions::BrowserTreeType treeType, int caseID) const
    {
        mItemKey key;
        key._modelID = _currentModelID;
        key._treeType = treeType;
        if (caseID > -999) key._phyID = caseID;
        return indexFromKey(key);
    }

    mTreeItem* mTreeModel::getChildrenItem(MxFunctions::BrowserTreeType treeType, int phyID, int caseID, int modelDataID) const
    {
        mItemKey key;
        key._modelID = modelDataID > -1 ? modelDataID : _currentModelID;
        if (caseID > -1) key._caseID = caseID;

        key._treeType = treeType;
        key._phyID = phyID;
        return treeItemFromKey(key);
    }

    QModelIndex mTreeModel::indexFromItem(mTreeItem* item) const
    {
        if (!item || item == m_root) return {};

        mTreeItem* p = item->parent ? item->parent : m_root;
        int row = p->children.indexOf(item);
        if (row < 0) return {};              // 说明 parent/children 关系不一致
        return createIndex(row, 0, item);    // internalPointer 统一存 mTreeItem*
    }

    void mTreeModel::setHiddenByKey(const mItemKey& key, bool hidden)
    {
        QModelIndex idx = indexFromKey(key);
        if (idx.isValid()) setData(idx, hidden, Roles::HiddenRole);
    }

    void mTreeModel::setCurrentModelID(int modelID)
    {
        if (modelID != _currentModelID)
        {
            _currentModelID = modelID;
        }
    }

    bool mTreeModel::removeRows(int row, int count, const QModelIndex& parentIdx)
    {
        mTreeItem* p = itemFromIndex(parentIdx);
        if (!p || row < 0 || row + count > p->children.size()) return false;

        beginRemoveRows(parentIdx, row, row + count - 1);
        for (int i = 0; i < count; ++i) {
            mTreeItem* victim = p->children[row];
            //按"被删子节点自己的状态"记账：按父节点当前状态减会使计数在子节点
            //状态分布不一致时漂移、状态冒泡失真（mPostTreeModel 同形缺陷两树同修）
            const int victimStatus = victim->_status;
            deindexItemRecursive(victim);
            deleteTreeItem(victim);
            p->children.removeAt(row);
            if (p->parent)
            {
                p->_childStatuCount[victimStatus]--;
                revaluateMyStatus(p);
            }
        }
        endRemoveRows();
        return true;
    }

    void mTreeModel::removeIndexs(QModelIndexList indexs)
    {
        std::sort(indexs.begin(), indexs.end(), [](const QModelIndex& a, const QModelIndex& b) {
            if (a.parent() == b.parent()) return a.row() > b.row();
            return a.parent() < b.parent();
            });

        for (const auto& idx : indexs) {
            removeRows(idx.row(), 1, idx.parent());
        }
    }

    void mTreeProxyModel::setSortMode(SortMode m, Qt::SortOrder sortType)
    {
        m_mode = m;
        invalidate();
        sort(0, sortType);
    }

    bool mTreeProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const
    {
        QModelIndex idx = sourceModel()->index(sourceRow, 0, sourceParent);
        if (!idx.isValid()) return true;
        bool hidden = sourceModel()->data(idx, Roles::HiddenRole).toBool();
        if (hidden) return false;

        //本代理服务于前处理树窗口；后处理树已使用独立模型（PostWindow::mPostTreeModel），
        //本模型不再包含后处理子树，无需再做 PostTreeRootItem 顶层过滤
        return true;
    }

    bool mTreeProxyModel::lessThan(const QModelIndex& a, const QModelIndex& b) const
    {
        std::function<int(const QString&)> extractNumber = [](const QString& str) {
            QRegularExpression re("(\\d+)$");
            QRegularExpressionMatch match = re.match(str);
            if (match.hasMatch()) {
                return match.captured(1).toInt();
            }
            return 0;
            };

        switch (m_mode)
        {
        case mTreeProxyModel::SortMode::DefaultOrder:
            // 保持源模型原始顺序：先比 parent 下的 row；row 相同再比内部 id 防止不稳定
            if (a.row() != b.row()) return a.row() < b.row();
            return a.internalId() < b.internalId();
        case mTreeProxyModel::SortMode::Alpha:
        {
            const QString ka = sourceModel()->data(a, Qt::DisplayRole).toString();
            const QString kb = sourceModel()->data(b, Qt::DisplayRole).toString();
            if (collator == nullptr)
            {
                collator = new QCollator(QLocale(QLocale::Chinese, QLocale::China));
                collator->setNumericMode(true);
                collator->setCaseSensitivity(Qt::CaseInsensitive);
                collator->setIgnorePunctuation(true);
            }
            return collator->compare(ka, kb) < 0;
        }
        case mTreeProxyModel::SortMode::SuffixNumber:
        {
            const QString ka = sourceModel()->data(a, Qt::DisplayRole).toString();
            const QString kb = sourceModel()->data(b, Qt::DisplayRole).toString();
            return extractNumber(ka) < extractNumber(kb);
        }
        default:
            return false;
        }
    }

    mTreeItem::mTreeItem(int modelID, MxFunctions::BrowserTreeType treeType, QString text, int phyID, MxFunctions::BrowserTreeStatus statusPic, QString picString)
    {
        key._modelID = modelID;
        key._treeType = treeType;
        key._phyID = phyID;
        _status = (int)statusPic;
        _text = text;
        if(picString.isEmpty()) _iconString = getBrowserTreePic(treeType);
        else _iconString = picString;
        _childStatuCount.resize(4);
        _childStatuCount = { 0, 0, 0, 0 };
    }

    QString mTreeItem::getBrowserTreePic(MxFunctions::BrowserTreeType type)
    {
        switch (type)
        {
        case MxFunctions::ModelRootItem:
            return ":/mMainWidgets/Icon/BrowserTree/model3x.png";
        case MxFunctions::ModelParentItem:
        case MxFunctions::ModelChildItem:
            return ":/mMainWidgets/Icon/BrowserTree/jihe3x.png";
        //装配图标待 UI 提供，交付前临时复用既有图标（分组-部件分组图标/实例-模型图标/部件引用-部件图标）
        case MxFunctions::AssemblyParentItem:
            return ":/mMainWidgets/Icon/BrowserTree/jihe3x.png";
        case MxFunctions::AssemblyChildItem:
            return ":/mMainWidgets/Icon/BrowserTree/moxing3x.png";
        case MxFunctions::AssemblyPartRefItem:
            return ":/mMainWidgets/Icon/BrowserTree/jihe3x.png";
        case MxFunctions::CoordinateParentItem:
        case MxFunctions::CoordinateChildItem:
            return ":/mMainWidgets/Icon/BrowserTree/zuobiaoxi.png";
        case MxFunctions::PartTreeItem:
            return ":/mMainWidgets/Icon/mesh.png";
        case MxFunctions::SetParentItem:
        case MxFunctions::SetChildItem:
            return ":/mMainWidgets/Icon/BrowserTree/jihe.png";
        case MxFunctions::FunctionParentItem:
        case MxFunctions::FunctionChildItem:
            return ":/mMainWidgets/Icon/BrowserTree/hanshu.png";
        case MxFunctions::MeshParentItem:
            return ":/mMainWidgets/Icon/BrowserTree/wangge.png";
        case MxFunctions::MeshOptParentItem:
            return ":/mMainWidgets/Icon/BrowserTree/wangge.png";
        //后处理段类型图标已随树模型独立迁出（PostWindow::mPostTreeItem::getBrowserTreePic）
        case MxFunctions::MeshChildItem:
            return ":/mMainWidgets/Icon/BrowserTree/wangge.png";
        case MxFunctions::MeshOptChildItem:
            return ":/mMainWidgets/Icon/BrowserTree/wangge.png";
        default:
            break;
        }
        return QString();
    }

}





