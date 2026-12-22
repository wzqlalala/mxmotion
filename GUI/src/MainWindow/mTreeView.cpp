#include "mTreeView.h"
#include "mUiMenu.h"
#include "mTreeDelegate.h"
#include "mTreeModel.h"
#include "mWorkbenchExtensionProvider.h"
#include "mDockLayoutManager.h"
#include <QRegularExpression>
#include <QRegularExpressionMatch>
#include "mSectionWindow.h"

#include <QHeaderView>
#include <QDebug>
#include "mModelEnum.h"
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QLabel>
#include <QContextMenuEvent>
#include <QShortcut>
#include <QKeySequence>

#include <functional>
#include "mInfoWindow.h"
#include "mMeshPanel.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"
#include "mDataStatusManager.h"
#include "mMenuWidget.h"
#include "mOutputInfoWindow.h"
#include "mSelectMenuFunction.h"
#include "PickCommonFunction.h"
#include "mViewTreeFunction.h"
#include "mViewBrowserWindow.h"
#include "ThemeManager.h"

//MxFunctions
#include "mGlobalSignals.h"

//BasicData
#include "mModelData.h"
#include "mMeshData.h"
#include "mSetManager.h"
#include "mSetBase.h"
#include "mNode.h"
#include "mCoordinateBase.h"
#include "mCoordinateManager.h"
#include "mFunctionManager.h"
#include "mMeshPanelManager.h"
#include "mMeshOptPanelManager.h"
#include "mMeshPanelDataOutStream.h"
#include "mMeshPanelDataInStream.h"
#include <QBuffer>
#include <QSet>
#include "mCaseBase.h"
#include "mCaseManager.h"
#include "mMaterialBase.h"
#include "mMaterialManager.h"
#include "mPropertyBase.h"
#include "mPropertyManager.h"
#include "mFunctionBase.h"
#include "mLoadBase.h"
#include "mLoadManager.h"
#include "mMeshPanelBase.h"
#include "mSectionShapeBase.h"
#include "mSectionShapeManager.h"
#include "mContactBase.h"
#include "mContactManager.h"
#include "mBoundaryBase.h"
#include "mBoundaryManager.h"
#include "mxr/view/REBUILD_PostRend.h"
#include "mxr/view/REBUILD_PostRender.h"
//Render
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/data/SelectDataStruct.h"

//label
#include "mxr/label/mSymbolController.h"
#include "mxr/view/mShapeRender.h"
#include "mxr/view/HighlightController.h"

//commond
#include <QFontDatabase>
#include "PickCommonFunction.h"

#include "mGeoManager.h"
#include "MXMesh.h"
#include "GlobalMeshMessage.h"
#include "mFramelessMessageBox.h"	//提示框统一自绘标题栏（树右键清空/删除确认）
#include <QMessageBox>
#include <QPushButton>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QTimer>
#include <QCoreApplication>
#include <algorithm>
#include <mGeoSketchSignalManager.h>
#include "mAppConfiguration.h"
#include "mIOFileManager.h"

using namespace MxFunctions;
using namespace ModelData;
using namespace MechCommon;
using namespace MechPreData;
using namespace SetData;
using namespace CoordinateData;
using namespace CaseData;
using namespace MaterialData;
using namespace PropertyData;
using namespace FunctionData;
using namespace MeshPanelData;
using namespace SectionShapeData;
using namespace ConnectorData;
using namespace ContactData;
namespace MechMainWindow
{
    mTreeView::mTreeView(QWidget* parent) : QTreeView(parent)
    {
        //mTreeDelegate(居GUIFoundation)按此属性识别前处理树（原dynamic_cast<mTreeView*>，解跨库类型依赖）
        setProperty("mechPreTreeView", true);
        setMouseTracking(true);  // 启用悬浮事件
        viewport()->setMouseTracking(true);
        viewport()->setAttribute(Qt::WA_Hover);  // 启用 hover 属性
        initBrowserTree();
        initConnect();
    }

    void mTreeView::connectSig()
    {
        disconnectSig();
        m_viewportPrivate = VMManager->getCurrentViewportPrivate();
        m_viewportChangeConn = connect(MechPreData::mViewportModelManager::getInstance(), &MechPreData::mViewportModelManager::currentViewportChanged, this, &mTreeView::slot_subWindowActivated);
        //门面操作（新建/删除视口、模型）期间 currentViewportChanged 被断开，
        //此处按最终激活视口补一次分区显隐刷新
        updateTreeSectionsForViewport();
    }

    void mTreeView::disconnectSig()
    {
        if (m_viewportChangeConn)
        {
            disconnect(m_viewportChangeConn);
        }
    }

    QString mTreeView::getModelBrowserTreeName()
    {
        QVariant var = _treeModel->data(_treeModel->getParentIndex(ModelRootItem), Qt::DisplayRole);
        if (var.isValid()) return var.toString();
        return "";
    }

    void mTreeView::addModelBrowserTree()
    {
        newModelBrowserTree();
        auto* item = _treeModel->getParentItem(ModelRootItem);
        //新建模型树不折叠：selectedItem 会展开根节点显示一级分类，保留其他模型树的展开状态
        selectedItem(item);
    }

    void mTreeView::nameFilterTree(const QString& filterStr)
    {
        _treeModel->nameFilterTree(filterStr);
        _treeProxyModel->invalidate();
    }

    void mTreeView::statusFilterTree(MxFunctions::BrowserTreeStatus filterStatus)
    {
        _treeModel->statusFilterTree(filterStatus);
        _treeProxyModel->invalidate();
    }

    void mTreeView::sortTree(int sortWay, Qt::SortOrder sortType)
    {
        _treeProxyModel->setSortMode((mTreeProxyModel::SortMode)sortWay, sortType);
    }

    void mTreeView::slot_updateMeshStatus()
    {
        //获取线、面、体网格
        QList<QStringList> lists;
        auto LineDatas = getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getAllMeshPanelDataByType(LineMesh);
        const int lineSize = LineDatas.size();
        for (int i = 0; i < lineSize; ++i)
        {
            LineDatas[i]->setStaticsPic(Tree_Yes);
            if (LineDatas[i]->_list.isEmpty())
            {
                LineDatas[i]->setStaticsPic(Tree_Failure); continue;
            }
            for (int j = 0; j < lineSize; ++j)
            {
                if (i == j)
                    continue;
                bool covered = true;
                for (const QString& b : LineDatas[i]->_list)
                {
                    if (!LineDatas[j]->_list.contains(b))
                    {
                        covered = false; break;
                    }
                }
                bool same = QSet<QString>::fromList(LineDatas[i]->_list)
                    == QSet<QString>::fromList(LineDatas[j]->_list);
                if (same)
                {
                    if (i < j)
                        LineDatas[i]->setStaticsPic(Tree_Wrong);
                    else
                        LineDatas[j]->setStaticsPic(Tree_Wrong);
                }
                else if (covered)
                {
                    LineDatas[i]->setStaticsPic(Tree_Wrong);
                }
            }
        }
        auto FaceDatas = getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getAllMeshPanelDataByType(FaceMesh);
        const int FaceSize = FaceDatas.size();
        for (int i = 0; i < FaceSize; ++i)
        {
            FaceDatas[i]->setStaticsPic(Tree_Yes);
            if (FaceDatas[i]->_list.isEmpty())
            {
                FaceDatas[i]->setStaticsPic(Tree_Failure); continue;
            }
            for (int j = 0; j < FaceSize; ++j)
            {
                if (i == j)
                    continue;
                bool covered = true;
                for (const QString& b : FaceDatas[i]->_list)
                {
                    if (!FaceDatas[j]->_list.contains(b))
                    {
                        covered = false; break;
                    }
                }
                bool same = QSet<QString>::fromList(FaceDatas[i]->_list)
                    == QSet<QString>::fromList(FaceDatas[j]->_list);
                if (same)
                {
                    if (i < j)
                        FaceDatas[i]->setStaticsPic(Tree_Wrong);
                    else
                        FaceDatas[j]->setStaticsPic(Tree_Wrong);
                }
                else if (covered)
                {
                    FaceDatas[i]->setStaticsPic(Tree_Wrong);
                }
            }
        }
        auto SolidDatas = getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getAllMeshPanelDataByType(SolidMesh);
        const int SolidSize = SolidDatas.size();
        for (int i = 0; i < SolidSize; ++i)
        {
            SolidDatas[i]->setStaticsPic(Tree_Yes);
            if (SolidDatas[i]->_list.isEmpty())
            {
                SolidDatas[i]->setStaticsPic(Tree_Failure); continue;
            }
            for (int j = 0; j < SolidSize; ++j)
            {
                if (i == j)
                    continue;
                bool covered = true;
                for (const QString& b : SolidDatas[i]->_list)
                {
                    if (!SolidDatas[j]->_list.contains(b))
                    {
                        covered = false; break;
                    }
                }
                bool same = QSet<QString>::fromList(SolidDatas[i]->_list)
                    == QSet<QString>::fromList(SolidDatas[j]->_list);
                if (same)
                {
                    if (i < j)
                        SolidDatas[i]->setStaticsPic(Tree_Wrong);
                    else
                        SolidDatas[j]->setStaticsPic(Tree_Wrong);
                }
                else if (covered)
                {
                    SolidDatas[i]->setStaticsPic(Tree_Wrong);
                }

            }
        }


        auto LocalDatas = getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getAllMeshPanelDataByType(MeshPanelType::LocalSize);
        const int LocalSize = LocalDatas.size();
        for (int i = 0; i < LocalSize; ++i)
        {
            LocalDatas[i]->setStaticsPic(Tree_Yes);
            if (LocalDatas[i]->_list.isEmpty())
            {
                LocalDatas[i]->setStaticsPic(Tree_Failure); continue;
            }
            for (int j = 0; j < LocalSize; ++j)
            {
                if (i == j)
                    continue;
                bool covered = true;
                for (const QString& b : LocalDatas[i]->_list)
                {
                    if (!LocalDatas[j]->_list.contains(b))
                    {
                        covered = false; break;
                    }
                }
                bool same = QSet<QString>::fromList(LocalDatas[i]->_list)
                    == QSet<QString>::fromList(LocalDatas[j]->_list);
                if (same)
                {
                    if (i < j)
                        LocalDatas[i]->setStaticsPic(Tree_Wrong);
                    else
                        LocalDatas[j]->setStaticsPic(Tree_Wrong);
                }
                else if (covered)
                {
                    LocalDatas[i]->setStaticsPic(Tree_Wrong);
                }
            }
        }
        auto AutoAdaptDatas = getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getAllMeshPanelDataByType(MeshPanelType::AutoAdapt);
        const int AutoAdaptSize = AutoAdaptDatas.size();
        for (int i = 0; i < AutoAdaptSize; ++i)
        {
            AutoAdaptDatas[i]->setStaticsPic(Tree_Yes);
            if (AutoAdaptDatas[i]->_list.isEmpty())
            {
                AutoAdaptDatas[i]->setStaticsPic(Tree_Failure); continue;
            }
            for (int j = 0; j < AutoAdaptSize; ++j)
            {
                if (i == j)
                    continue;
                bool covered = true;
                for (const QString& b : AutoAdaptDatas[i]->_list)
                {
                    if (!AutoAdaptDatas[j]->_list.contains(b))
                    {
                        covered = false; break;
                    }
                }
                bool same = QSet<QString>::fromList(AutoAdaptDatas[i]->_list)
                    == QSet<QString>::fromList(AutoAdaptDatas[j]->_list);
                if (same)
                {
                    if (i < j)
                        AutoAdaptDatas[i]->setStaticsPic(Tree_Wrong);
                    else
                        AutoAdaptDatas[j]->setStaticsPic(Tree_Wrong);
                }
                else if (covered)
                {
                    AutoAdaptDatas[i]->setStaticsPic(Tree_Wrong);
                }
            }
        }
        auto EdgeSuppressDatas = getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getAllMeshPanelDataByType(EdgeSuppress);
        const int EdgeSuppressSize = EdgeSuppressDatas.size();
        for (int i = 0; i < EdgeSuppressSize; ++i)
        {
            EdgeSuppressDatas[i]->setStaticsPic(Tree_Yes);
            if (EdgeSuppressDatas[i]->_list.isEmpty())
            {
                EdgeSuppressDatas[i]->setStaticsPic(Tree_Failure); continue;
            }
            for (int j = 0; j < EdgeSuppressSize; ++j)
            {
                if (i == j)
                    continue;
                bool covered = true;
                for (const QString& b : EdgeSuppressDatas[i]->_list)
                {
                    if (!EdgeSuppressDatas[j]->_list.contains(b))
                    {
                        covered = false; break;
                    }
                }
                bool same = QSet<QString>::fromList(EdgeSuppressDatas[i]->_list)
                    == QSet<QString>::fromList(EdgeSuppressDatas[j]->_list);
                if (same)
                {
                    if (i < j)
                        EdgeSuppressDatas[i]->setStaticsPic(Tree_Wrong);
                    else
                        EdgeSuppressDatas[j]->setStaticsPic(Tree_Wrong);
                }
                else if (covered)
                {
                    EdgeSuppressDatas[i]->setStaticsPic(Tree_Wrong);
                }
            }
        }
        auto datas = getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getAllMeshPanelData();        // 只展开当前层
        if (datas.empty())
            return;

        auto panerentItem = _treeModel->getParentItem(MeshParentItem);
        if (!panerentItem)
            return;
        BrowserTreeStatus parentStatus = Tree_Yes;

        for (auto item : panerentItem->getChildrenItem())
        {
            if (getTextByItem(item) == "全局尺寸")
                break;
        }
        for (int i = 0; i < datas.size(); ++i)
        {
            auto item = _treeModel->getChildrenItem(MeshChildItem, datas[i]->getMeshPanelId());
            if (!item)
                continue;
            BrowserTreeStatus childStatus = datas[i]->getStatusPic();
            setTreeItemStatus(item, childStatus);

            if (childStatus == Tree_Failure)
                parentStatus = Tree_Failure; // 有问号父节点也变问号
            else if (childStatus == Tree_Update && parentStatus != Tree_Failure)
                parentStatus = Tree_Update;
        }
        setTreeItemStatus(panerentItem, parentStatus);
    }

    void mTreeView::slot_updateMeshList(std::map<int, std::set<int>> map)
    {
        std::set<int> SolidIds = map[3];
        std::set<int> FaceIds = map[2];
        std::set<int> LineIds = map[1];
        //遍历所有子节点
        auto LineDatas = getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getAllMeshPanelDataByType(LineMesh);
        const int lineSize = LineDatas.size();
        for (int i = 0; i < lineSize; ++i)
        {
            for (auto id : LineIds)
            {
                LineDatas[i]->_list.removeAll(QString("几何线_%1").arg(id));
            }
        }
        auto FaceDatas = getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getAllMeshPanelDataByType(FaceMesh);
        const int FaceSize = FaceDatas.size();
        for (int i = 0; i < FaceSize; ++i)
        {
            for (auto id : FaceIds)
            {
                FaceDatas[i]->_list.removeAll(QString("几何面_%1").arg(id));
            }
        }
        auto SolidDatas = getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getAllMeshPanelDataByType(SolidMesh);
        const int SolidSize = SolidDatas.size();
        for (int i = 0; i < SolidSize; ++i)
        {
            for (auto id : SolidIds)
            {
                SolidDatas[i]->_list.removeAll(QString("实体_%1").arg(id));
            }
        }
        auto LocalDatas = getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getAllMeshPanelDataByType(MeshPanelType::LocalSize);
        const int LocalSize = LocalDatas.size();
        for (int i = 0; i < LocalSize; ++i)
        {
            for (auto id : LineIds)
            {
                LocalDatas[i]->_list.removeAll(QString("几何线_%1").arg(id));
            }
        }
        auto AutoAdaptDatas = getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getAllMeshPanelDataByType(MeshPanelType::AutoAdapt);
        const int AutoAdaptSize = AutoAdaptDatas.size();
        //几何面，几何线，几何体
        for (int i = 0; i < AutoAdaptSize; ++i)
        {
            int dim = AutoAdaptDatas[i]->getMeshGeo();
            if (dim == 0)
            {
                for (auto id : FaceIds)
                {
                    AutoAdaptDatas[i]->_list.removeAll(QString("几何面_%1").arg(id));
                }
            }
            else if (dim == 1)
            {
                for (auto id : LineIds)
                {
                    AutoAdaptDatas[i]->_list.removeAll(QString("几何线_%1").arg(id));
                }
            }
            else if (dim == 2)
            {
                for (auto id : SolidIds)
                {
                    AutoAdaptDatas[i]->_list.removeAll(QString("实体_%1").arg(id));
                }
            }
        }
        auto EdgeSuppressDatas = getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getAllMeshPanelDataByType(EdgeSuppress);
        const int EdgeSuppressSize = EdgeSuppressDatas.size();
        for (int i = 0; i < EdgeSuppressSize; ++i)
        {
            for (auto id : LineIds)
            {
                EdgeSuppressDatas[i]->_list.removeAll(QString("几何线_%1").arg(id));
            }
        }

    }

    void mTreeView::deleteSketchCompound()
    {

        slot_menuDeleteGeo();
    }

    mItemKey mTreeView::getParentKey(mItemKey childKey)
    {
       QModelIndex idx = _treeModel->indexFromKey(childKey);
       if (idx.isValid())
       {
           return _treeModel->itemKeyFromIndex(idx.parent());
       }
        return mItemKey();
    }

    QRect mTreeView::branchHitRect(const QModelIndex& index) const
    {
        if (!index.isValid()) return {};

        // 通常只有第0列绘制/响应展开箭头
        if (index.column() != 0) return {};

        // 这些开关会影响是否画箭头
        if (!rootIsDecorated()) return {};
        if (!itemsExpandable()) return {};

        // 没孩子 => 没箭头
        if (!model() || !model()->hasChildren(index)) return {};

        const QRect vr = visualRect(index);
        if (!vr.isValid()) return {};

        int depth = 0;
        for (QModelIndex p = index.parent(); p.isValid(); p = p.parent()) ++depth;

        const int indent = indentation();
        int s = style()->pixelMetric(QStyle::PM_IndicatorWidth, nullptr, this);
        if (s <= 0) s = 16;

        const int blockLeft = depth * indent;
        // 与 PaintDashBranches 箭头位置同口径：根层箭头右缘对齐内容左缘-2；
        // 其余层箭头中心对齐父行状态符号列（父内容左缘+8），命中区同中心
        int x = (depth == 0) ? (blockLeft + indent - 2 - s) : (blockLeft + 8 - s / 2);
        if (x < 0) x = 0;

        const int y = vr.center().y() - s / 2;
        QRect r(x, y, s, s);
        return r.intersected(vr);
    }

    void mTreeView::drawBranches(QPainter* painter, const QRect& rect, const QModelIndex& index) const
    {
        // 层级虚线导引线 + 展开箭头（原生箭头经离屏渲染后右缘贴近节点内容，实现见 PaintDashBranches）。
        // 原生 drawBranches 只经由回调离屏调用：直接画会居中在 indent 区间，与节点距离偏远
        PaintDashBranches(this, painter, rect, index,
            [this](QPainter* p, const QRect& r, const QModelIndex& i) { QTreeView::drawBranches(p, r, i); });
    }

    void mTreeView::initBrowserTree()
    {
        setStyleSheet(R"(
        QTreeView{
        border:none;
        }
        )");
        QPalette pal = this->palette();
        pal.setColor(QPalette::Highlight, Qt::transparent);  // 选中底色由委托绘制，避免树枝列出现白块
        this->setPalette(pal);

        _treeModel = new mTreeModel(getCVM->getModelData()->getModelDataID());
        _treeProxyModel = new mTreeProxyModel;
        _treeProxyModel->setSourceModel(_treeModel);
        _treeProxyModel->setDynamicSortFilter(true);

        setModel(_treeProxyModel);
        setItemDelegate(new mTreeDelegate(this));
        setUniformRowHeights(true);
        // 缩进与 PaintDashBranches 箭头口径配套：箭头对齐父行状态符号列、且距自身内容约2px
        setIndentation(14);
        setAnimated(false);
        setHeaderHidden(true);
        setContextMenuPolicy(Qt::CustomContextMenu);
        setEditTriggers(QAbstractItemView::NoEditTriggers);

        createGlobalCoordinate();
        selectedItem(_treeModel->getParentItem(ModelRootItem));


        //按当前视口刷新前处理树可见性与树窗口显隐
        updateTreeSectionsForViewport();

        m_osgPressTimer = new QTimer(this);
    }

    void mTreeView::initConnect()
    {
         connect(selectionModel(), &QItemSelectionModel::selectionChanged, this, &mTreeView::slot_itemSelectionChanged);
         connect(this, &QTreeView::customContextMenuRequested, this, [&]() {
                 slot_rightClickItem();
              });

         //视口/模型切换前联动：跨模型切换时旧视口按退出面板语义收尾符号显示。
         //DirectConnection：必须在管理器切换当前模型指针前同步执行（此时 getCVM 仍为旧模型）
         connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::viewportModelAboutToChange,
             this, &mTreeView::slot_viewportModelAboutToChange, Qt::DirectConnection);

         connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::clikNodesOnTree, this, &mTreeView::slot_singleClickItem);

         //后处理树信号（clickPostNoteSig/clickPostLabelSig/create3DResultSig）已改由
         //PostWindow 的 mPostTreeView 承接（后处理树模型独立），本树不再响应
         connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::deleteGeoTree, this, &mTreeView::slot_deleteGeoTree);

         connect(mGlobalSignals::getInstance(), SIGNAL(updateModelTree()), this, SLOT(slot_updateModelTree()));

         connect(mGlobalSignals::getInstance(), &mGlobalSignals::fastCapture, [=](const QString& path) {
             //模型快照

             QString dir = QDir::currentPath();
             QString name = dir + "/../../Setting/Recent/" + QFileInfo(path).baseName() + ".png";
             QDir().mkpath(dir + "/../../Setting/Recent");          // 自动建目录
             getCVM->getPreRenderWidget()->FastCapture(name);

             });

         connect(mGlobalSignals::getInstance(), &mGlobalSignals::createUpdatePartSig, this, &mTreeView::slot_updatePartTree);
         connect(mGlobalSignals::getInstance(), &mGlobalSignals::createUpdatePartSig_2, this, &mTreeView::slot_updatePartTree_2);
         connect(mGlobalSignals::getInstance(), &mGlobalSignals::deletePartSig, this, &mTreeView::slot_deletePartTree);
         connect(mGlobalSignals::getInstance(), &mGlobalSignals::updateAssemblyTreeSig, this, &mTreeView::slot_updateAssemblyTree);
         connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::createUpdateGlobalDimSig, this, &mTreeView::slot_updateGlobalDimTree);
         connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::createUpdateMeshSig, this, &mTreeView::slot_updateMeshTree);
         connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::createUpdateMeshOptSig, this, &mTreeView::slot_updateMeshOptTree);
         connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::signal_osgWidgetEvent, this, &mTreeView::slot_signal_osgWidgetEvent);
         connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::updateBrowserTreeStatus, this, &mTreeView::slot_updateBrowserTreeStatus);

         connect(m_osgPressTimer, &QTimer::timeout, this, &mTreeView::longPressDetected);
         m_viewportChangeConn = connect(MechPreData::mViewportModelManager::getInstance(), &MechPreData::mViewportModelManager::currentViewportChanged, this, &mTreeView::slot_subWindowActivated);

         connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::updateMeshStatus, this, &mTreeView::slot_updateMeshStatus);
         connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::updateMeshList, this, &mTreeView::slot_updateMeshList);
         connect(getCVM->getPreRenderWidget(), &CCSMRendWidget::appendOneGeoModelRenderFinished, this, &mTreeView::slot_appendOneGeoModelRenderFinished);

    }

    void mTreeView::hightPart()
    {
        vector<int> partID;
        for (auto& idx : getSelectIndex())
        {
            if (getTreeTypeByModelIndex(idx) == ModelChildItem)
            {
                partID.push_back(getPhyIdByModelIndex(idx));
            }
        }
        addPreWidgetSelectPartID(getCVM->getPreRenderWidget(), partID);
        UpdatePreWidgetHighlight(getCVM->getPreRenderWidget());
        getCVM->updateRender();
    }

    void mTreeView::setSymbolShow()
    {
        if (getCVM->isPostModel() || !getCVM->getPreRenderWidget())
            return;

        auto symbolController = getCVM->getPreRenderWidget()->GetSymbolController();
        //获取自定义加密的包围盒
        map<QString, bool> symbolState;
        auto meshDatas = getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getAllMeshPanelDataByType(CustomEncryption);
        for (auto meshData : meshDatas)
        {
            for (auto renderlabel : meshData->_Renderlabel)
            {
               bool showstate= symbolController->getOrCreateSymbolData<SymbolDescription>(renderlabel)->_showState;
               symbolState[renderlabel] = showstate;
            }                
        }

        symbolController->setAllSymbolShowState(false);
        vector<QString> showSymbol;
        QModelIndexList modelIndexs = getSelectIndex();;
        for (auto& idx : modelIndexs)
        {
            switch (getTreeTypeByModelIndex(idx))
            {
            case CoordinateParentItem:
            {
                const auto& idstrs = getCVM->getModelData()->getManager<mCoordinateManager>(Physical_Coordinate).getAllCoorinateIDStr();
                showSymbol.insert(showSymbol.end(), idstrs.begin(), idstrs.end());
                break;
            }
            case CoordinateChildItem:
            {
                showSymbol.push_back(QString("coordinate_%1").arg(getPhyIdByModelIndex(idx)));
                break;
            }
            case CaseLoadParentItem:
            {
                //获取所属caseId
                //int caseId = getPhyIdByModelIndex(idx.parent());
                //std::set<int> allLoad = getCVM->getModelData()->getMapRelationManager().getMapRelation<std::set<int>>({ Physical_Case ,caseId }, Physical_Load);
                //for (auto id : allLoad)
                //{
                //    showSymbol.push_back(QString("load_%1").arg(id));
                //}
                break;
            }
            case CaseLoadChildItem:
            {
                showSymbol.push_back(QString("load_%1").arg(getPhyIdByModelIndex(idx)));
                break;
            }
            case CaseBCParentItem:
            {
                //获取所属caseId
                //int caseId = getPhyIdByModelIndex(idx.parent());
                //std::set<int> allBC = getCVM->getModelData()->getMapRelationManager().getMapRelation<std::set<int>>({ Physical_Case ,caseId }, Physical_Boundary);
                //for (auto id : allBC)
                //{
                //    showSymbol.push_back(QString("boundary_%1").arg(id));
                //}
                break;
            }
            case CaseBCChildItem:
            {
                showSymbol.push_back(QString("boundary_%1").arg(getPhyIdByModelIndex(idx)));
                break;
            }
            case ConnectorChildItem:
            {
                showSymbol.push_back(QString("connector_%1").arg(getPhyIdByModelIndex(idx)));
                break;
            }
            case MeshChildItem:
            {
                for (auto pair : symbolState)
                {
                    std::vector<QString> vec{ pair.first };
                    symbolController->setSymbolShowState(vec, pair.second);
                }             
                break;
            }
            case MeshParentItem:
            {
              
      
            }
            default:
            {
                const int curModelID = getCVM->getModelData() ? getCVM->getModelData()->getModelDataID() : -1;
                const int curType = static_cast<int>(getTreeTypeByModelIndex(idx));
                const int curPhyID = getPhyIdByModelIndex(idx);
                for (auto* contributor : MechCommon::preTreeContributors())
                {
                    if (contributor)
                        contributor->collectVisibleSymbols(curModelID, curType, curPhyID, showSymbol);
                }
                break;
            }
            }
        }

        symbolController->setSymbolShowState(showSymbol, true);
        symbolController->UpdateAllSymbol();
        if (getCVM->getModelData())
        {
            const int curModelID = getCVM->getModelData()->getModelDataID();
            const QList<mItemKey> selKeys = getItemKeyByIndex(modelIndexs);
            for (auto* contributor : MechCommon::preTreeContributors())
            {
                if (contributor)
                    contributor->onTreeSelectionUpdated(curModelID, selKeys);
            }
        }
        getCVM->getPreRenderWidget()->updatePaint();
    }

    void mTreeView::deleteSymbol()
    {
        auto symbolController = getCVM->getPreRenderWidget()->GetSymbolController();
        vector<QString> showSymbol;
        QModelIndexList modelIndexs = getSelectIndex();;
        for (auto& idx : modelIndexs)
        {
            switch (getTreeTypeByModelIndex(idx))
            {
            case CoordinateParentItem:
            {
                const auto& idstrs = getCVM->getModelData()->getManager<mCoordinateManager>(Physical_Coordinate).getAllCoorinateIDStr();
                showSymbol.insert(showSymbol.end(), idstrs.begin(), idstrs.end());
                break;
            }
            case CoordinateChildItem:
            {
                showSymbol.push_back(QString("coordinate_%1").arg(getPhyIdByModelIndex(idx)));
                break;
            }
            case CaseLoadParentItem:
            {
                //auto& ids = getCVM->getModelData()->getManager<mLoadManager>(Physical_Load).getAllLoadID();
                //for (auto id : ids)
                //{
                //    showSymbol.push_back(QString("load_%1").arg(id));
                //}
                //break;
            }
            case CaseLoadChildItem:
            {
                showSymbol.push_back(QString("load_%1").arg(getPhyIdByModelIndex(idx)));
                break;
            }
            case CaseBCParentItem:
            {
                //auto& ids = getCVM->getModelData()->getManager<mBoundaryManager>(Physical_Boundary).getAllBoundaryID();
                //for (auto id : ids)
                //{
                //    showSymbol.push_back(QString("boundary_%1").arg(id));
                //}
                //break;
            }
            case CaseBCChildItem:
            {
                showSymbol.push_back(QString("boundary_%1").arg(getPhyIdByModelIndex(idx)));
                break;
            }
            case ContactChildItem:
            {
                showSymbol.push_back(QString("contact_%1").arg(getPhyIdByModelIndex(idx)));
                break;
            }
            default:
                break;
            }
        }

        if (showSymbol.size() == 0)
            return;

        symbolController->deleteSymbol(showSymbol);
        symbolController->UpdateAllSymbol();
        getCVM->getPreRenderWidget()->updatePaint();
    }

    void mTreeView::clearCurrentModelData()
    {
        //清空当前模型：数据/视口/模型树全部还原为按原名称新建的空模型状态
        //（打开工程文件前、右键"清空"共用；本方法不含确认弹窗，由调用方决定是否询问）
        if (getCVM == nullptr || getCVM->getModelData() == nullptr)
        {
            return;
        }
        int modelID = getCVM->getModelData()->getModelDataID();
        //网格剖分全局单例持有按旧模型几何 ID 记录的 MeshEntity/MeshData/尺寸映射，
        //模型销毁重建后这些状态指向悬空对象或错误实体，需在清空模型前复位
        GlobalMeshMessage::getInstance()->resetModelScopedState();
        //记录原模型单位制（清空是销毁重建新 mModelData，原单位制会随旧对象销毁，
        //需在重建后恢复到新模型底层数据中，保持清空前后单位制一致）
        mUnitSystemManager* oldUnitMgr = getCVM->getModelData()->getUnitSystemManager();
        const QVector<int> curUnitsIdx = oldUnitMgr->getCurUnitsIndex();
        const QVector<int> hisUnitsIdx = oldUnitMgr->getHisUnitsIndex();
        //先记录原模型第一个视口的"视图页位置"（页ID+页内行号）：
        //必须在删除前取快照，删除后节点已移除、剩余节点重排，位置会失真
        int anchorPageID = -1;
        int anchorRow = -1;
        if (auto* viewTree = mViewBrowserWindow::getInstance()->getViewTree())
        {
            const QList<int> vpIDs = getCVM->getAllViewportIDs();
            if (!vpIDs.isEmpty())
            {
                anchorPageID = viewTree->pageOfViewport(vpIDs.first());
                anchorRow = viewTree->rowOfViewport(vpIDs.first());
            }
        }
        //清空模型：先按原名称就地重建新模型（含一个新视口），再删除旧模型
        const int newModelID = VMManager->clearViewportModel(modelID);
        if (newModelID < 0)
        {
            return;
        }
        //把原模型单位制恢复到新模型底层数据（不触发换算与信号），
        //并同步界面单位制显示（clearViewportModel 内的新视口激活发生在恢复之前，
        //其触发的 UI 同步读到的是默认单位制，需按恢复后的单位索引重发）
        if (curUnitsIdx.size() == 4 && hisUnitsIdx.size() == 4)
        {
            if (auto* newViewModel = VMManager->getViewportModel(newModelID))
            {
                newViewModel->getModelData()->getUnitSystemManager()->setUnitsIndex(curUnitsIdx, hisUnitsIdx);
            }
            emit mMechGlobalSignals::getInstance()->unitSystemChanged(curUnitsIdx[0]);
            emit mMechGlobalSignals::getInstance()->angleUnitChanged(curUnitsIdx[1]);
            emit mMechGlobalSignals::getInstance()->speedUnitChanged(curUnitsIdx[2]);
            emit mMechGlobalSignals::getInstance()->tempUnitChanged(curUnitsIdx[3]);
            mInfoWindow::getInstance()->updateAllPanelUnits();
        }
        //把新视口迁回原模型第一个视口所在的视图页位置（原模型多视口时对齐第一个视口）
        if (anchorPageID >= 0)
        {
            if (auto* viewTree = mViewBrowserWindow::getInstance()->getViewTree())
            {
                const int newViewportID = VMManager->currentViewportID();
                if (newViewportID >= 0)
                {
                    viewTree->moveViewportToPageRow(newViewportID, anchorPageID, qMax(anchorRow, 0));
                    //节点是迁移重建的（原节点已删除，原激活态随之丢失），
                    //迁移后补齐激活表现：目标节点加粗并程序化选中
                    viewTree->syncActiveViewportNode(newViewportID);
                }
            }
        }
        auto item = _treeModel->getChildrenItem(ModelRootItem, 0, 0, modelID);
        _treeModel->clearModelTree(item, newModelID);
        for (auto* contributor : MechCommon::preTreeContributors())
        {
            if (contributor)
                contributor->onModelCleared(modelID, newModelID);
        }
        createGlobalCoordinate();
        //模型树"仅显示当前模型"用视图级行隐藏实现：节点换绑新模型ID后，
        //旧的行隐藏状态不会自动复位，需按新当前模型重新刷新显隐
        updateTreeSectionsForViewport();
    }


    void mTreeView::createGlobalCoordinate()
    {
        //创建全局坐标系
        mCoordinateBase* coor = getCVM->getModelData()->getManager<mCoordinateManager>(Physical_Coordinate).getCoordinateData(-1);
        if (coor == nullptr)
            return;

        mTreeItem* _coordinateItem = _treeModel->getParentItem(CoordinateParentItem);
        mTreeItem* childitem = new mTreeItem(getCVM->getModelData()->getModelDataID(), CoordinateChildItem, coor->getCoordinateName(), -1);
        _treeModel->appendChildren(_coordinateItem, childitem);

        //headless 批量模式下无渲染视口，坐标系符号创建跳过
        if (MechPreData::mViewportModelManager::isHeadlessMode())
            return;

        auto* preRenderWidget = getCVM->getPreRenderWidget();
        if (preRenderWidget == nullptr)
            return;

        auto symbolController = preRenderWidget->GetSymbolController();
        const auto& arrow3 = symbolController->getOrCreateSymbolData<Arrow_Font_Axis_Implicit>(QString("coordinate_%1").arg(-1));
        arrow3->_color_x = { 255,0,0 };
        arrow3->_color_y = { 0,255,0 };
        arrow3->_color_z = { 0,0,255 };
        arrow3->_point_origin = QVector3D(0, 0, 0);
        arrow3->_depthState = false;
        arrow3->_vec_x = QVector3D(1, 0, 0);
        arrow3->_vec_xy = QVector3D(0, 1, 0);
        arrow3->_type = LocalAxisType_Rectangular;
        arrow3->_showState = false;
        symbolController->createSymbol(arrow3);
    }

    void mTreeView::selectedItem(MechPreData::mTreeItem* item)
    {
        QModelIndex idx = _treeModel->indexFromItem(item);
        QModelIndex proxyIdx = _treeProxyModel->mapFromSource(idx);

        if (proxyIdx.isValid())
        {
            this->expandItem(proxyIdx);
            this->scrollTo(proxyIdx, QAbstractItemView::PositionAtCenter);

            if (getSelectIndex().size() == 1 && getSelectIndex()[0] == proxyIdx)
            {
                slot_itemSelectionChanged(QItemSelection(), QItemSelection());
            }
            else
            {
                auto* sm = this->selectionModel();
                sm->setCurrentIndex(proxyIdx, QItemSelectionModel::NoUpdate);
                sm->select(proxyIdx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            }
        }
    }

    void mTreeView::selectedItem(QVector<MechPreData::mTreeItem*>& items)
    {
        QModelIndexList idxs;
        QModelIndex idx;
        for (auto item : items)
        {
            idx = _treeModel->indexFromItem(item);
            idxs.push_back(_treeProxyModel->mapFromSource(idx));
        }

        selectedItem(idxs);
    }

    void mTreeView::selectedItem(QModelIndexList proxyIdx)
    {
        if (proxyIdx.isEmpty()) return;

        QItemSelection sel;
        for (const auto& idx : proxyIdx)
        {
            if (!idx.isValid()) continue;
            sel.select(idx, idx); // 单点也可以
        }

        // Qt 在选区未变化时不会发出 selectionChanged，此时与单条目分支一样
        // 手动补一次刷新，保证属性面板更新逻辑仍会执行。
        const QModelIndexList before = getSelectIndex();
        selectionModel()->select(sel, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        if (before == getSelectIndex())
        {
            slot_itemSelectionChanged(QItemSelection(), QItemSelection());
        }
    }

    void mTreeView::slot_itemSelectionChanged(const QItemSelection& selected, const QItemSelection& deselected)
    {
        //视口模型已删除或未就绪时直接返回：函数内 getCVM 解引用会崩溃
        if (getCVM == nullptr)
        {
            return;
        }

        QModelIndexList modelIndexs = getSelectIndex();;
        if (modelIndexs.size() == 1)
        {
            updateModelView(modelIndexs[0]);
        }
        else
        {
            int currentModelID = getCVM->getModelData()->getModelDataID();
            QItemSelection deselectSelection;
            for (QModelIndex idx : selected.indexes())
            {
                if (getModelIdByModelIndex(idx) != currentModelID)
                    deselectSelection.select(idx, idx);
            }

            if (deselectSelection.size() > 0)
            {
                selectionModel()->select(deselectSelection, QItemSelectionModel::Deselect | QItemSelectionModel::Rows);
                return;
            }
        }

        slot_singleClickItem();
    }

    void mTreeView::updateModelView(QModelIndex proxyIndex)
    {
        int modelDataID = _treeModel->data(toSourceIndex(proxyIndex), Roles::ModelRole).toInt();
        BrowserTreeType treeType = (BrowserTreeType)_treeModel->data(toSourceIndex(proxyIndex), Roles::TypeRole).toInt();
        if (modelDataID != getCVM->getModelData()->getModelDataID())
        {
            VMManager->setCurrentViewportModel(modelDataID);
            _treeModel->setCurrentModelID(modelDataID);
            //目标模型已删除时切换结果为空，继续访问会崩溃
            if (getCVM == nullptr)
            {
                return;
            }
            bool isPost = getCVM->isPostModel();
            if (!isPost)
            {
                mViewTreeFunction::activatePreViewport();
            }
            else
            {
                mViewTreeFunction::activatePostViewport();
            }
        }
        else if (treeType == ResultParentItem)
        {
            return;
        }
        else if (VMManager->getCurrentViewportPrivate() && treeType < PostTreeRootItem && VMManager->getCurrentViewportPrivate()->toType<mxr::REBUILD_PostRend>() != nullptr)
        {
            //与前分支保持一致：经门面激活，避免激活期间树信号未被断开保护
            mViewTreeFunction::activatePreViewport();
        }
    }

    void mTreeView::slot_singleClickItem(bool clearPicked)
    {
        //视口模型已删除（如删除模型后）或未就绪时直接返回：分支内 getCVM 解引用会崩溃
        if (getCVM == nullptr)
        {
            return;
        }

        QModelIndexList modelIndexs = getSelectIndex();
        mInfoWindow::getInstance()->unEditInfoWindow(clearPicked);
        if (modelIndexs.size() == 1)
        {
            QString name;
            BrowserTreeType type = getTreeTypeByModelIndex(modelIndexs[0]);
            int phyID = getPhyIdByModelIndex(modelIndexs[0]);
            emit MechCommon::mMechGlobalSignals::getInstance()->disableAllMaterialProps(true);
            switch (type)
            {
            case MxFunctions::ModelRootItem:
                name = "模型";
                break;
            case MxFunctions::CaseLoadParentItem:
            case MxFunctions::CaseBCParentItem:
            case MxFunctions::CaseImplicitLinearStaticParentItem:
                name = "分析工况";
                break;
            case MxFunctions::MeshChildItem:
                //全局尺寸&局部尺寸&体网格
                if (getTextByModelIndex(modelIndexs[0]) == QString("全局尺寸"))
                {
                    mInfoWindow::getInstance()->editGlobalDim(phyID);
                }
                else
                {
                    mInfoWindow::getInstance()->editMeshPanel(phyID);
                }
            case MxFunctions::MeshParentItem:
                name = "网格";
                break;
            case MxFunctions::MeshOptChildItem:
                //全局尺寸&局部尺寸&体网格
                if (getTextByModelIndex(modelIndexs[0]) == QString("全局尺寸"))
                {
                    mInfoWindow::getInstance()->editGlobalDim(phyID);
                }
                else
                {
                    mInfoWindow::getInstance()->editOptMeshPanel(phyID);
                }
            case MxFunctions::MeshOptParentItem:
                name = "网格";
                break;
            case MxFunctions::ModelChildItem:
                mMechGlobalSignals::getInstance()->activePickSig(9);
                hightPart();
            case MxFunctions::ModelParentItem:
                name = "几何";
                if ((getChildrenSize(modelIndexs[0]) > 0 || phyID > 0 ) && !isSketch)
                {
                    mInfoWindow::getInstance()->createGeoInfo(type, std::vector<int>{phyID});
                }
                break;
            default:
            {
                const int curModelID = getCVM->getModelData() ? getCVM->getModelData()->getModelDataID() : -1;
                const int rawType = static_cast<int>(type);
                for (auto* contributor : MechCommon::preTreeContributors())
                {
                    if (contributor && contributor->isCustomTreeType(rawType))
                    {
                        if (contributor->handleSingleClick(this, _treeModel, curModelID, rawType, phyID, name))
                            break;
                    }
                }
                break;
            }
            }
            // 如果上次选中的是分区显示节点，而当前节点不是分区显示，则取消分区显示颜色覆盖
            static BrowserTreeType lastTreeType = MxFunctions::ModelRootItem;
            if (lastTreeType == MxFunctions::partitionChildItem &&
                type != MxFunctions::partitionChildItem)
            {
                const auto& r = getCVM->getPostRenderWidget()->getPostRender();
                if (r)
                {
                    r->setElementColorOverrideEnabled(false);
                }
            }
            lastTreeType = type;

            MechCommon::mMechGlobalSignals::getInstance()->switchMenuBarWindow(name);
        }
        else if (modelIndexs.size() > 1)
        {
            BrowserTreeType type = getTreeTypeByModelIndex(modelIndexs[0]);
            int phyID = getPhyIdByModelIndex(modelIndexs[0]);
            std::vector<int> partIds;
            emit MechCommon::mMechGlobalSignals::getInstance()->disableAllMaterialProps(true);
            for (auto& idx : modelIndexs)
            {
                if (getTreeTypeByModelIndex(idx) != type)
                {
                    mMechGlobalSignals::getInstance()->browsertreeSelectedChanged(getItemKeyByIndex(modelIndexs), false);
                    return;
                }
                if (getTextByModelIndex(idx) == QString("全局尺寸"))
                    return;
                partIds.push_back(getPhyIdByModelIndex(idx));
            }

            switch (type)
            {
            case MxFunctions::ModelChildItem:
                hightPart();
                mInfoWindow::getInstance()->createGeoInfo(type, partIds);
                break;
            case MxFunctions::MeshChildItem:
                mInfoWindow::getInstance()->createMeshPanelMultiSelect(partIds);
                break;
            default:
            {
                const int curModelID = getCVM->getModelData() ? getCVM->getModelData()->getModelDataID() : -1;
                const int rawType = static_cast<int>(type);
                for (auto* contributor : MechCommon::preTreeContributors())
                {
                    if (contributor && contributor->isCustomTreeType(rawType))
                    {
                        if (contributor->handleMultiSelectClick(this, _treeModel, curModelID, rawType, partIds))
                            break;
                    }
                }
                break;
            }
            }
        }
        updateItemSelected();
        mMechGlobalSignals::getInstance()->browsertreeSelectedChanged(getItemKeyByIndex(modelIndexs), true);
        setSymbolShow();
    }

    void mTreeView::updateItemSelected()
    {
        auto subWindow = VMManager->getCurrentViewportPrivate();
        if (!subWindow)
            return;

        QModelIndexList modelIndexs = getSelectIndex();
        if (subWindow->toType<mxr::REBUILD_PostRend>() != nullptr)
        {
            if (modelIndexs.isEmpty()) return;
            subWindow->setTreeSelectItems({ getItemKeyByIndex(modelIndexs[0]) });
        }
        else
        {
            subWindow->setTreeSelectItems(getItemKeyByIndex(modelIndexs));
        }
    }

    void mTreeView::newModelBrowserTree()
    {
        int modelDataID = getCVM->getModelData()->getModelDataID();
        _treeModel->AddModelTree(modelDataID);

        createGlobalCoordinate();
    }

    void mTreeView::copyModelBrowserTree()
    {
        mModelData* oldModelData = getCVM->getModelData();
        if (!oldModelData)
            return;
        const int oldModelDataID = oldModelData->getModelDataID();

        //记录原模型第一个视口在视图树中的位置（页ID+行号），复制出的新视口放到其后
        int anchorPageID = -1;
        int anchorRow = -1;
        if (auto* viewTree = mViewBrowserWindow::getInstance()->getViewTree())
        {
            const QList<int> oldVpIDs = VMManager->getViewportModel(oldModelDataID)->getAllViewportIDs();
            if (!oldVpIDs.isEmpty())
            {
                anchorPageID = viewTree->pageOfViewport(oldVpIDs.first());
                anchorRow = viewTree->rowOfViewport(oldVpIDs.first());
            }
        }

        //新建模型（含一个默认视口），newViewportModel 返回新模型ID并把当前模型切到新模型
        const int newModelDataID = mViewTreeFunction::newViewportModel();
        mModelData* newModelData = getCVM->getModelData();
        if (!newModelData || newModelData->getModelDataID() != newModelDataID)
            return;

        //通过序列化与反序列化拷贝数据（_modelDataID 在构造时已生成唯一值，不参与序列化）
        MechIOFile::mIOFileManager::copyModelData(oldModelData, newModelData);

        //拷贝完成后同步界面单位制：newViewportModel() 里的视口激活发生在数据拷贝之前，
        //其触发的单位制 UI 同步读到的是新模型默认单位制而非拷贝过来的单位制，
        //此处按拷贝后的单位索引重新发出 UI 同步信号（与打开工程文件的恢复逻辑一致，
        //走 UI 同步信号避免重复换算数据）
        QVector<int> unitsIdx = newModelData->getUnitSystemManager()->getCurUnitsIndex();
        if (unitsIdx.size() == 4)
        {
            emit mMechGlobalSignals::getInstance()->unitSystemChanged(unitsIdx[0]);
            emit mMechGlobalSignals::getInstance()->angleUnitChanged(unitsIdx[1]);
            emit mMechGlobalSignals::getInstance()->speedUnitChanged(unitsIdx[2]);
            emit mMechGlobalSignals::getInstance()->tempUnitChanged(unitsIdx[3]);
        }
        mInfoWindow::getInstance()->updateAllPanelUnits();

        //序列化把原模型名也拷过来了，需改为唯一新名称（"xxx-copy"、"xxx-copy2"...）
        const QString baseName = oldModelData->getModelDataName();
        QString newName = baseName + QString::fromUtf8("-copy");
        int suffix = 1;
        while (VMManager->isExistModelDataName(newName, newModelDataID))
        {
            newName = QString("%1-copy%2").arg(baseName).arg(++suffix);
        }
        newModelData->setModelDataName(newName);

        //新视口名称需携带新模型名前缀（"模型-N· 视口-1"）
        int newViewportID = -1;
        if (auto* newViewModel = VMManager->getViewportModel(newModelDataID))
        {
            const QList<int> vpIDs = newViewModel->getAllViewportIDs();
            if (!vpIDs.isEmpty())
            {
                newViewportID = vpIDs.first();
                newViewModel->renameViewport(newViewportID, newName + QString::fromUtf8("· 视口-1"));
            }
        }

        //重建模型树节点（AddModelTree 按新模型名建根节点，slot_updateModelTree 填充全部数据节点）
        _treeModel->AddModelTree(newModelDataID);
        createGlobalCoordinate();
        slot_updateModelTree();

        //刷新渲染：反序列化过程中 GeoManager 会为每个部件创建 XCAF 文档实体并发出
        //AppendOnePart 更新信号，但新模型新建的视口尚无 XCAF 文档与渲染数据，
        //需显式驱动一次全量几何+网格重建（与打开工程文件后的刷新方式一致）
        if (auto* newViewModel = VMManager->getViewportModel(newModelDataID))
        {
            newViewModel->updateAllModelOperate();
        }

        //把新视口移到原模型视口之后，并补齐视图树激活表现
        if (anchorPageID >= 0 && newViewportID >= 0)
        {
            if (auto* viewTree = mViewBrowserWindow::getInstance()->getViewTree())
            {
                viewTree->moveViewportToPageRow(newViewportID, anchorPageID, anchorRow + 1);
                viewTree->syncActiveViewportNode(newViewportID);
            }
        }

        //模型树"仅显示当前模型"按视图级行隐藏实现，切到新模型后需刷新显隐
        updateTreeSectionsForViewport();
    }


    void mTreeView::registCommond()
    {
        //材料
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::MAT_CREATEUNDO,
        //    std::bind(&mTreeView::slot_commondDeleteMaterial, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::MAT_DELREDO,
        //    std::bind(&mTreeView::slot_commondDeleteMaterial, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::MAT_CREATEREDO,
        //    std::bind(&mTreeView::slot_commondCreateMaterial, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::MAT_DELUNDO,
        //    std::bind(&mTreeView::slot_commondCreateMaterial, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::MAT_PROPMODUNDO,
        //    std::bind(&mTreeView::slot_commondModMatProp, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::MAT_PROPMODREDO,
        //    std::bind(&mTreeView::slot_commondModMatProp, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::MAT_PROPADDUNDO,
        //    std::bind(&mTreeView::slot_commondModMatProp, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::MAT_PROPADDREDO,
        //    std::bind(&mTreeView::slot_commondModMatProp, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::MAT_PROPDELUNDO,
        //    std::bind(&mTreeView::slot_commondModMatProp, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::MAT_PROPDELREDO,
        //    std::bind(&mTreeView::slot_commondModMatProp, this));
        ////载荷
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::LOAD_CREATEUNDO,
        //    std::bind(&mTreeView::slot_commondDeleteLoad, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::LOAD_DELREDO,
        //    std::bind(&mTreeView::slot_commondDeleteLoad, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::LOAD_CREATEREDO,
        //    std::bind(&mTreeView::slot_commondCreateLoad, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::LOAD_DELUNDO,
        //    std::bind(&mTreeView::slot_commondCreateLoad, this));
        ////边界
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::BOUNDARY_CREATEUNDO,
        //    std::bind(&mTreeView::slot_commondDeleteBoundary, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::BOUNDARY_DELREDO,
        //    std::bind(&mTreeView::slot_commondDeleteBoundary, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::BOUNDARY_CREATEREDO,
        //    std::bind(&mTreeView::slot_commondCreateBoundary, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::BOUNDARY_DELUNDO,
        //    std::bind(&mTreeView::slot_commondCreateBoundary, this));
        ////连接
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::CONNECTOR_CREATEUNDO,
        //    std::bind(&mTreeView::slot_commondDeleteConnector, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::CONNECTOR_DELREDO,
        //    std::bind(&mTreeView::slot_commondDeleteConnector, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::CONNECTOR_CREATEREDO,
        //    std::bind(&mTreeView::slot_commondCreateConnector, this));
        //mCommondSystem::getInstance()->getCommondBase()->regCallBackFunc(mCommondBase::CommondType::CONNECTOR_DELUNDO,
        //    std::bind(&mTreeView::slot_commondCreateConnector, this));
    }

    void mTreeView::createModelRootItem()
    {
        QAction* action = nullptr;
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/xinjian-23x.png"), "创建");
        QMenu* menuCreate = new mUiMenu();
        action->setMenu(menuCreate);
        //创建工况
        auto actionCase = menuCreate->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/fenxi.png"), "工况");
        /*
        addAnalysisAction("非线性分析", 2);

        // 中间若干动态
        addAnalysisAction("模态分析", 3);
        addAnalysisAction("线性屈曲分析", 4);
        addAnalysisAction("后屈曲分析", 5);
        addAnalysisAction("线性瞬态分析", 6);
        addAnalysisAction("线性频响分析", 7);
        addAnalysisAction("随机振动分析", 8);
        addAnalysisAction("响应谱分析", 9);
        addAnalysisAction("复模态分析", 10);
        addAnalysisAction("超单元分析", 11);
        addAnalysisAction("粘性分析", 12);

        // 最后两个热
        addAnalysisAction("双向热固耦合分析", 13);
        addAnalysisAction("热分析", 14);
        */

        //创建属性
        auto actionProperty = menuCreate->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/jiemianshuxing.png"), "属性");

        //创建坐标系		  
        action = menuCreate->addAction(QIcon(":/mMainWidgets/Icon/homepage/zuobiaoxi3x.png"), "坐标系");
        //创建集合
        action = menuCreate->addAction(QIcon(":/mMainWidgets/Icon/homepage/jihe3x.png"), "集合");

        //创建接触
        action = menuCreate->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/lianjie.png"), "接触");

        if (MechCommon::mMechGlobalSignals::getInstance()->_isTreeRight)
        {
            action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chongminmin.png"), "重命名");
            connect(action, SIGNAL(triggered()), this, SLOT(slot_menuChildRename()));
        }

        m_Menu->addSeparator();

        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/xinjian-23x.png"), "复制模型");
        connect(action, &QAction::triggered, this, [this]() {
            //先退出草图模式
            if (mGeoSketchSignalManager::instance()->currentStatus())
            {
                mGeoSketchSignalManager::instance()->exitSketch();
            }

            //判断当前节点是否存在，不存在则直接创建一个新模型
            if (_treeModel->isExistItem(ModelRootItem, getCVM->getModelData()->getModelDataID()))
            {
                //复制模型
                copyModelBrowserTree();
            }
            selectedItem(_treeModel->getParentItem(ModelRootItem));
            });

        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/shanchu.png"), "清空");
        connect(action, &QAction::triggered, this, [this]() {
            //自绘标题栏提示框（确定/取消；默认取消，✕/Esc=取消=1——escape 序号
            //必须传取消位，传确认位会导致点 ✕ 即确认，2026-11-24 修正）
            const int r = MechMainWindow::mFramelessMessageBox::information(this, "提示",
                "确定要清空当前模型吗？", "确定", "取消", QString(), 1, 1);
            if (r != 0)
            {
                return;
            }
            clearCurrentModelData();
            });

        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/shanchu.png"), "删除模型");
        connect(action, &QAction::triggered, this, [this]() {
            //自绘标题栏提示框（确定/取消；默认取消，✕/Esc=取消=1——escape 序号
            //必须传取消位，传确认位会导致点 ✕ 即确认，2026-11-24 修正）
            const int r = MechMainWindow::mFramelessMessageBox::warning(this, "警告",
                "确定要删除当前模型吗？", "确定", "取消", QString(), 1, 1);
            if (r != 0)
            {
                return;
            }
            //先退出草图模式
            if (mGeoSketchSignalManager::instance()->currentStatus())
            {
                mGeoSketchSignalManager::instance()->exitSketch();
            }

            removeTreeItem(_treeModel->getParentItem(ModelRootItem));
            mGlobalSignals::getInstance()->deleteViewportModel();
            if (!_treeModel->isExistItem(ModelRootItem, getCVM->getModelData()->getModelDataID()))
            {
                newModelBrowserTree();
            }
            else
            {
                _treeModel->setCurrentModelID(getCVM->getModelData()->getModelDataID());
            }
            selectedItem(_treeModel->getParentItem(ModelRootItem));
            });

        {
            const int curModelID = getCVM && getCVM->getModelData() ? getCVM->getModelData()->getModelDataID() : -1;
            std::vector<int> rootPhyIDs;
            for (auto* contributor : MechCommon::preTreeContributors())
            {
                if (contributor)
                    contributor->extendBuiltInContextMenu(this, _treeModel, m_Menu, curModelID, ModelRootItem, rootPhyIDs);
            }
        }
        m_Menu->exec(QCursor::pos());
    }

    void mTreeView::createAssemblyParentMenu()
    {
        QAction* action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/xinjian-23x.png"), "创建装配");
        connect(action, &QAction::triggered, this, [this]()
        {
            mModelData* modelData = getCVM->getModelData();
            int cnt = 1;
            QString name = QString("装配-%1").arg(cnt);
            while (modelData->isExistName(Physical_Assembly, name))
            {
                name = QString("装配-%1").arg(++cnt);
            }
            modelData->getAssemblyManager().createAssembly(name);
            emit mGlobalSignals::getInstance()->updateAssemblyTreeSig();
        });
        m_Menu->exec(QCursor::pos());
    }

    void mTreeView::createAssemblyChildMenu()
    {
        const QModelIndexList idxs = getSelectIndex();
        if (idxs.isEmpty())
            return;
        //右键选中实例的 phyID 即装配实体ID（parentID 仅用于区分多父引用的树实例）
        const int assemblyId = getPhyIdByModelIndex(idxs[0]);
        mModelData* modelData = getCVM->getModelData();
        AssemblyData::mAssemblyManager& asmMgr = modelData->getAssemblyManager();
        if (!asmMgr.containsAssembly(assemblyId))
            return;

        QAction* action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/xinjian-23x.png"), "创建子装配");
        connect(action, &QAction::triggered, this, [this, assemblyId]()
        {
            mModelData* modelData = getCVM->getModelData();
            AssemblyData::mAssemblyManager& asmMgr = modelData->getAssemblyManager();
            int cnt = 1;
            QString name = QString("装配-%1").arg(cnt);
            while (modelData->isExistName(Physical_Assembly, name))
            {
                name = QString("装配-%1").arg(++cnt);
            }
            const int childId = asmMgr.createAssembly(name);
            //addChildAssembly 内含 DAG 校验（新建装配不可能成环，防御性处理失败）
            asmMgr.addChildAssembly(assemblyId, childId);
            emit mGlobalSignals::getInstance()->updateAssemblyTreeSig();
        });

        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chongminmin.png"), "重命名");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuChildRename()));

        m_Menu->addSeparator();

        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/shanchu.png"), "删除");
        connect(action, &QAction::triggered, this, [this, assemblyId]()
        {
            //自绘标题栏提示框（确定/取消；默认取消，✕/Esc=取消=1——escape 序号
            //必须传取消位，传确认位会导致点 ✕ 即确认，2026-11-24 修正）
            const int r = MechMainWindow::mFramelessMessageBox::warning(this, "警告",
                "确定要删除该装配吗？\n删除装配仅解除层级从属关系，不会删除其下部件的几何与网格数据。", "确定", "取消", QString(), 1, 1);
            if (r != 0)
            {
                return;
            }
            getCVM->getModelData()->getAssemblyManager().removeAssembly(assemblyId);
            emit mGlobalSignals::getInstance()->updateAssemblyTreeSig();
        });

        m_Menu->exec(QCursor::pos());
    }

    void mTreeView::createGeoItemMenu()
    {
        QAction* action = nullptr;
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/homepage/daoru3x.png"), "导入");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_importGeoFile()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/homepage/daochu3x.png"), "导出");
        QMenu* menuCreate = new mUiMenu();
        action->setMenu(menuCreate);
        QAction* actionAll = menuCreate->addAction(QIcon(":/mMainWidgets/Icon/Mesh/shengcheng.png"), "全部");//导出下级菜单导出全部
        connect(actionAll, SIGNAL(triggered()), this, SLOT(slot_exportGeoFileAll()));
        QAction* actionVisible = menuCreate->addAction(QIcon(":/mMainWidgets/Icon/Mesh/shengcheng.png"), "当前显示");//导出下级菜单导出当前显示
        connect(actionVisible, SIGNAL(triggered()), this, SLOT(slot_exportGeoFileVisible()));
        m_Menu->addSeparator();
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/xianshiquanbu.png"), "显示全部");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuShowAllPart()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/post/yingcangquanbu.png"), "隐藏全部");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuHideAllPart()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/fanxiangxianshi.png"), "反向显示");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuReverseShow()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/xianshibujian.png"), "显示模型树中部件");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuShowTreePart()));
        //m_Menu->addSeparator();
        //action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chongminmin.png"), "批量重命名");
        //connect(action, SIGNAL(triggered()), this, SLOT(slot_menuBatchRename()));

        m_Menu->addSeparator();
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/mSectionWindow/zhutiyanse.png"), "颜色");
        QMenu* menuColorCreate = new mUiMenu();
        action->setMenu(menuColorCreate);
        QAction* action_partColor = menuColorCreate->addAction("部件颜色");
        action_partColor->setCheckable(true);
        connect(action_partColor, &QAction::triggered, this, []() {
            getCVM->setPartType(PartColorType::partColor);
            });
        QAction* action_matColor = menuColorCreate->addAction("材料颜色");
        action_matColor->setCheckable(true);
        connect(action_matColor, &QAction::triggered, this, []() {
            getCVM->setPartType(PartColorType::MatColor);
            });
        if (getCVM->getPartType() == PartColorType::partColor)
        {
            action_partColor->setChecked(true);
        }
        else
        {
            action_matColor->setChecked(true);
        }
        {
            const int curModelID = getCVM && getCVM->getModelData() ? getCVM->getModelData()->getModelDataID() : -1;
            std::vector<int> partPhyIDs;
            for (auto* contributor : MechCommon::preTreeContributors())
            {
                if (contributor)
                    contributor->extendBuiltInContextMenu(this, _treeModel, m_Menu, curModelID, ModelParentItem, partPhyIDs);
            }
        }
        m_Menu->exec(QCursor::pos());
    }

    void mTreeView::createGeoChildMenu()
    {
        QAction* action = nullptr;
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chuangjianwangge.png"), "生成网格");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuCreateMesh()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/shanchu.png"), "删除网格");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuDeleteMesh()));
        m_Menu->addSeparator();
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/display/yincangdangqian.png"), "显示当前");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuShowCurrentPart()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/display/yincangdangqian.png"), "隐藏当前");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuHideCurrentPart()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/display/yincangqita.png"), "隐藏其他");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuHideOtherPart()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/display/xianshiquanbu.png"), "显示全部");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuShowAllPart()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/display/xianshi.png"), "显示模型树中部件");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuShowTreePart()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/display/fanzhuanxianshi.png"), "反向显示");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuTreePartReverseShow()));
        m_Menu->addSeparator();
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chongminmin.png"), "重命名");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuChildRename()));
        m_Menu->addSeparator();
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/geometry/shanchuti.png"), "删除几何");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuDeleteGeo()));

        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/Mesh/shengcheng.png"), "删除其他几何");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuDeleteOtherGeo()));
        //action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/Mesh/shengcheng.png"), "抑制几何");
        //action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/Mesh/shengcheng.png"), "抑制其他几何");
        m_Menu->addSeparator();
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/homepage/daochu3x.png"), "导出");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_exportGeoFileSelected()));

        {
            const int curModelID = getCVM && getCVM->getModelData() ? getCVM->getModelData()->getModelDataID() : -1;
            std::vector<int> selPartIDs;
            for (auto& idx : getSelectIndex())
                selPartIDs.push_back(getPhyIdByModelIndex(idx));
            for (auto* contributor : MechCommon::preTreeContributors())
            {
                if (contributor)
                    contributor->extendBuiltInContextMenu(this, _treeModel, m_Menu, curModelID, ModelChildItem, selPartIDs);
            }
        }
        m_Menu->exec(QCursor::pos());
    }

    void mTreeView::createNoteParentMenu()
    {
        QAction* action = nullptr;
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chongminmin.png"), "二维线");
        connect(action, &QAction::triggered, this, [=]() {
            emit MechCommon::mMechGlobalSignals::getInstance()->clickLineSig();
        });
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chongminmin.png"), "箭头");
        connect(action, &QAction::triggered, this, [=]() {
            emit MechCommon::mMechGlobalSignals::getInstance()->clickArrowSig();
        });
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chongminmin.png"), "文本");
        connect(action, &QAction::triggered, this, [=]() {
            emit MechCommon::mMechGlobalSignals::getInstance()->clickTextSig();
        });
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chongminmin.png"), "Log");
        connect(action, &QAction::triggered, this, [=]() {
            emit MechCommon::mMechGlobalSignals::getInstance()->clickLogSig();
        });
        m_Menu->exec(QCursor::pos());
    }

    void mTreeView::createMeshPanelParentMenu()
    {
        QAction* action = nullptr;
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/Mesh/shanchu.png"), "一键删除");
        if (mInfoWindow::getInstance()->isMeshing == false)
        {
            action->setEnabled(true);
        }
        else
        {
            action->setEnabled(false);
        }
        connect(action, SIGNAL(triggered()), this, SLOT(slot_deleteMeshAuto()));
        m_Menu->addSeparator();
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/Mesh/shengcheng.png"), "生成");
        connect(action, &QAction::triggered, this, [=]() {
            // 集成一键生成：若网格剖分父节点无子节点则一键生成，否则按设置生成
            auto* meshParentItem = _treeModel->getParentItem(MeshParentItem);
            bool hasChildren = (meshParentItem && meshParentItem->getChildrenSize() > 0);
            if (hasChildren)
                slot_createMeshBySetting();
            else
                slot_createMeshAuto();
            });
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/shanchu.png"), "删除设置");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuMeshPanelDelete()));
        m_Menu->addSeparator();
        auto actionMesh = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/xinjian-23x.png"), "定义");
        QMenu* menuCreateMesh = new mUiMenu();
        actionMesh->setMenu(menuCreateMesh);
        auto addMeshAction = [&](QMenu* menu, const QString& icon, const QString& text, int type) {
            action = menu->addAction(QIcon(icon), text);

            connect(action, &QAction::triggered, this, [this, type]() {
                mInfoWindow::getInstance()->unEditInfoWindow();
                mInfoWindow::getInstance()->createMeshPanel(type);
                });
            };
        auto addMeshOptAction = [&](QMenu* menu, const QString& icon, const QString& text, int type) {
            action = menu->addAction(QIcon(icon), text);

            connect(action, &QAction::triggered, this, [this, type]() {
                mInfoWindow::getInstance()->unEditInfoWindow();
                mInfoWindow::getInstance()->createMeshOptPanel(type);
                });
            };
        addMeshAction(menuCreateMesh, ":/mMainWidgets/Icon/Mesh/ti.png", "体网格", SolidMesh);
        addMeshAction(menuCreateMesh, ":/mMainWidgets/Icon/Mesh/mian.png", "面网格", FaceMesh);
        addMeshAction(menuCreateMesh, ":/mMainWidgets/Icon/Mesh/xian.png", "线网格", LineMesh);


        auto actionControl = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/xinjian-23x.png"), "网格控制");
        QMenu* menuControl = new mUiMenu();
        actionControl->setMenu(menuControl);

        
        //action = menuControl->addAction(QIcon(":/mMainWidgets/Icon/Mesh/jubuchicun.png"), "全局尺寸");

        connect(action, &QAction::triggered, this, [this]() {
            mInfoWindow::getInstance()->unEditInfoWindow();
            mInfoWindow::getInstance()->createGlobalDimensions();
            });
            
        addMeshAction(menuControl, ":/mMainWidgets/Icon/Mesh/jubuchicun.png", "局部尺寸", MeshPanelType::LocalSize);
        addMeshAction(menuControl, ":/mMainWidgets/Icon/Mesh/zishiyin.png", "网格自适应", AutoAdapt);
        addMeshAction(menuControl, ":/mMainWidgets/Icon/Mesh/jiami.png", "自定义加密", CustomEncryption);
        addMeshAction(menuControl, ":/mMainWidgets/Icon/Mesh/splitEdge.png", "边抑制", EdgeSuppress);

        auto actionCreate = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/xinjian-23x.png"), "网格创建");
        QMenu* menuCreate = new mUiMenu();
        actionCreate->setMenu(menuCreate);

        addMeshOptAction(menuCreate, ":/mMainWidgets/Icon/Mesh/createPoint.png", "创建节点", CreatePoint);
        addMeshOptAction(menuCreate, ":/mMainWidgets/Icon/Mesh/createMesh.png", "创建网格", CreateMesh);
        addMeshOptAction(menuCreate, ":/mMainWidgets/Icon/Mesh/createMeta.png", "创建元网格", CreateMetaMesh);
        addMeshOptAction(menuCreate, ":/mMainWidgets/Icon/Mesh/extractSuface.png", "提取表面网格", ExtractSurface);
        addMeshOptAction(menuCreate, ":/mMainWidgets/Icon/Mesh/stretch.png", "拉伸网格", MeshPanelType::MeshStretch);
        addMeshOptAction(menuCreate, ":/mMainWidgets/Icon/Mesh/rotateMesh.png", "旋转网格", RotateMesh);

        auto actionTran = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/xinjian-23x.png"), "网格变换");
        QMenu* menuTran = new mUiMenu();
        actionTran->setMenu(menuTran);

        addMeshOptAction(menuTran, ":/mMainWidgets/Icon/Mesh/translate.png", "平移", MeshPanelType::Translation);
        addMeshOptAction(menuTran, ":/mMainWidgets/Icon/Mesh/xuanzhuan2.png", "旋转", MeshPanelType::Rotation);
        addMeshOptAction(menuTran, ":/mMainWidgets/Icon/Mesh/mirror.png", "镜像", MeshPanelType::Mirroring);
        addMeshOptAction(menuTran, ":/mMainWidgets/Icon/Mesh/zhenglie.png", "阵列", MeshPanelType::Matrix);
        addMeshOptAction(menuTran, ":/mMainWidgets/Icon/Mesh/zoom.png", "缩放", MeshPanelType::MeshZoom);

        auto actionEdit = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/xinjian-23x.png"), "网格编辑");
        QMenu* menuEdit = new mUiMenu();
        actionEdit->setMenu(menuEdit);

        addMeshOptAction(menuEdit, ":/mMainWidgets/Icon/Mesh/MovePoint.png", "移动点", MovePoint);
        addMeshOptAction(menuEdit, ":/mMainWidgets/Icon/Mesh/changeEdge.png", "交换边", MeshPanelType::MeshSmooth);
        addMeshOptAction(menuEdit, ":/mMainWidgets/Icon/Mesh/collapseEdge.png", "合并边", MeshPanelType::MeshSmooth);
        addMeshOptAction(menuEdit, ":/mMainWidgets/Icon/Mesh/splitEdge.png", "分割边", MeshPanelType::MeshSmooth);
        addMeshOptAction(menuEdit, ":/mMainWidgets/Icon/Mesh/mergetri.png", "合并三角形", MeshPanelType::MeshSmooth);
        addMeshOptAction(menuEdit, ":/mMainWidgets/Icon/Mesh/splitQuad.png", "分割四边形", MeshPanelType::MeshSmooth);
        addMeshOptAction(menuEdit, ":/mMainWidgets/Icon/Mesh/changeOrder.png", "改变阶数", ChangeOrder);
        addMeshOptAction(menuEdit, ":/mMainWidgets/Icon/Mesh/meshSmooth.png", "网格光滑", MeshPanelType::MeshSmooth);
        addMeshOptAction(menuEdit, ":/mMainWidgets/Icon/Mesh/sharedNode.png", "共节点", SharedNode);
        addMeshOptAction(menuEdit, ":/mMainWidgets/Icon/Mesh/remesh.png", "重剖分", Remeshing);
        addMeshOptAction(menuEdit, ":/mMainWidgets/Icon/Mesh/renumber.png", "重编号", Renumber);
        addMeshOptAction(menuEdit, ":/mMainWidgets/Icon/Mesh/normal.png", "法向", MeshNormal);
        addMeshOptAction(menuEdit, ":/mMainWidgets/Icon/Mesh/moveMesh.png", "移动网格", MoveMesh);
        addMeshOptAction(menuEdit, ":/mMainWidgets/Icon/Mesh/stlRemesh.png", "STL重剖分", STLRemesh);
        addMeshOptAction(menuEdit, ":/mMainWidgets/Icon/Mesh/deleteMesh.png", "网格删除", DeleteMesh);

        auto actionCheck = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/xinjian-23x.png"), "网格检查");
        QMenu* menuCheck = new mUiMenu();
        actionCheck->setMenu(menuCheck);
        addMeshOptAction(menuCheck, ":/mMainWidgets/Icon/Mesh/freeEdge.png", "自由边", MeshPanelType::MeshFreeEdge);
        addMeshOptAction(menuCheck, ":/mMainWidgets/Icon/Mesh/TEdge.png", "T形边", TEdge);
        addMeshOptAction(menuCheck, ":/mMainWidgets/Icon/Mesh/intersect.png", "相交", MeshIntersect);
        addMeshOptAction(menuCheck, ":/mMainWidgets/Icon/Mesh/overlap.png", "重叠", MeshOverlap);
        addMeshOptAction(menuCheck, ":/mMainWidgets/Icon/Mesh/interference.png", "干涉", MeshInterfere);
        m_Menu->exec(QCursor::pos());
    }

    void mTreeView::createMeshPanelChildMenu()
    {
        QAction* action = nullptr;
        auto& meshData = getCVM->getModelData()->getManager<MeshPanelData::mMeshPanelManager>(Physical_MeshPanel);
        int meshPanelType = meshData.getMeshPanelData(getPhyIdByModelIndex(getSelectIndex()[0]))->getMeshPanelType();
        if (meshPanelType == EdgeSuppress)
        {
            action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chuangjianwangge.png"), "抑制");
            if (mInfoWindow::getInstance()->isMeshing == false)
                action->setEnabled(true);
            else
                action->setEnabled(false);
            if (meshData.getMeshPanelData(getPhyIdByModelIndex(getSelectIndex()[0]))->_list.isEmpty())
                action->setEnabled(false);
            connect(action, &QAction::triggered, this, [=]() { slot_createMeshEdgeSuppress(true); });

            action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/shanchu.png"), "取消抑制");
            if (mInfoWindow::getInstance()->isMeshing == false)
                action->setEnabled(true);
            else
                action->setEnabled(false);
            if (meshData.getMeshPanelData(getPhyIdByModelIndex(getSelectIndex()[0]))->_list.isEmpty())
                action->setEnabled(false);
            connect(action, &QAction::triggered, this, [=]() { slot_createMeshEdgeSuppress(false); });
        }
        else
        {
            action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chuangjianwangge.png"), "生成网格");
            if (mInfoWindow::getInstance()->isMeshing == false)
                action->setEnabled(true);
            else
                action->setEnabled(false);
            if (meshData.getMeshPanelData(getPhyIdByModelIndex(getSelectIndex()[0]))->_list.isEmpty())
                action->setEnabled(false);
            connect(action, SIGNAL(triggered()), this, SLOT(slot_createMesh()));
        }
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/shanchu.png"), "删除");
        if (mInfoWindow::getInstance()->isMeshing == false)
            action->setEnabled(true);
        else
            action->setEnabled(false);
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuMeshPanelChildDel()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chongminmin.png"), "重命名");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuChildRename()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/copyTargetObject3x.png"), "复制作用对象");
        QMenu* menuChildCopy = new mUiMenu(m_Menu);
        action->setMenu(menuChildCopy);

        int currentId = getPhyIdByModelIndex(getSelectIndex()[0]);
        auto* currentData = meshData.getMeshPanelData(currentId);
        if (!currentData)
        {
            m_Menu->exec(QCursor::pos());
            return;
        }
        auto currentType = currentData->getMeshPanelType();

        // 诊断：没有同类型数据时，至少显示一个提示项，避免子菜单为空
        auto ensureMenuNotEmpty = [&]() {
            if (menuChildCopy->isEmpty())
            {
                QAction* emptyAction = menuChildCopy->addAction("（无同类型可复用对象）");
                emptyAction->setEnabled(false);
            }
            };

        auto menuChildCopyAction = [&](const QString& text, int id) {
            QAction* subAction = menuChildCopy->addAction(text);
            connect(subAction, &QAction::triggered, this, [this, id, currentId]() {
                auto& meshData = getCVM->getModelData()->getManager<MeshPanelData::mMeshPanelManager>(Physical_MeshPanel);
                auto* srcData = meshData.getMeshPanelData(id);
                auto* dstData = meshData.getMeshPanelData(currentId);
                if (srcData && dstData)
                {
                    // 追加模式：保留当前节点原有对象，添加源节点中不存在的对象
                    for (const QString& item : srcData->_list)
                    {
                        if (!dstData->_list.contains(item))
                            dstData->_list.append(item);
                    }
                    // 复制尺寸相关参数
                    dstData->setMeshShape(srcData->getMeshShape());
                    dstData->setMeshOrder(srcData->getMeshOrder());
                    // 切换 Info 面板到目标网格
                    mInfoWindow::getInstance()->editMeshPanel(currentId);
                    // 重新计算尺寸值并更新面板显示
                    auto* panel = mInfoWindow::getInstance()->getMeshPanel();
                    if (panel)
                    {
                        panel->recalculateSizeFromList();
                    }
                }
                });
            };

        vector<int> ids = meshData.getAllMeshPanelIDByType(currentType);
        for (auto id : ids)
        {
            if (id == currentId)
                continue;
            QString name = meshData.getMeshPanelNameByID(id);
            if (name.isEmpty())
                continue;
            menuChildCopyAction(name, id);
        }

        ensureMenuNotEmpty();
        m_Menu->exec(QCursor::pos());
    }

    void mTreeView::createLocalSizePanelChildMenu()
    {
        QAction* action = nullptr;
        //action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chuangjianwangge.png"), "生成网格");
        //auto& meshData = getCVM->getModelData()->getManager<MeshPanelData::mMeshPanelManager>(Physical_MeshPanel);
        //if (mInfoWindow::getInstance()->isMeshing == false)
        //    action->setEnabled(true);
        //else
        //    action->setEnabled(false);
        //if (meshData.getMeshPanelData(getPhyIdByModelIndex(getSelectIndex()[0]))->_list.isEmpty())
        //    action->setEnabled(false);
        //connect(action, SIGNAL(triggered()), this, SLOT(slot_createMeshLocalSize()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/viewSeedNode.png"), "查看种子节点");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuLocalSizePreview()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/shanchu.png"), "删除");
        if (mInfoWindow::getInstance()->isMeshing == false)
            action->setEnabled(true);
        else
            action->setEnabled(false);
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuMeshPanelChildDel()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chongminmin.png"), "重命名");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuChildRename()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/copyTargetObject3x.png"), "复制作用对象");
        QMenu* menuChildCopy = new mUiMenu(m_Menu);
        action->setMenu(menuChildCopy);

        int currentId = getPhyIdByModelIndex(getSelectIndex()[0]);
        auto& meshData = getCVM->getModelData()->getManager<MeshPanelData::mMeshPanelManager>(Physical_MeshPanel);
        auto* currentData = meshData.getMeshPanelData(currentId);
        if (!currentData)
        {
            m_Menu->exec(QCursor::pos());
            return;
        }

        // 没有同类型数据时，显示一个禁用提示项，避免子菜单为空
        auto ensureMenuNotEmpty = [&]() {
            if (menuChildCopy->isEmpty())
            {
                QAction* emptyAction = menuChildCopy->addAction("（无同类型可复用对象）");
                emptyAction->setEnabled(false);
            }
            };

        auto menuChildCopyAction = [&](const QString& text, int id) {
            QAction* subAction = menuChildCopy->addAction(text);
            connect(subAction, &QAction::triggered, this, [this, id, currentId]() {
                auto& meshData = getCVM->getModelData()->getManager<MeshPanelData::mMeshPanelManager>(Physical_MeshPanel);
                auto* srcData = meshData.getMeshPanelData(id);
                auto* dstData = meshData.getMeshPanelData(currentId);
                if (srcData && dstData)
                {
                    // 追加模式：保留当前节点原有对象，添加源节点中不存在的对象
                    for (const QString& item : srcData->_list)
                    {
                        if (!dstData->_list.contains(item))
                            dstData->_list.append(item);
                    }
                    // 局部尺寸面板按 _ids2SizesMap/_ids2NumsMap 分线记录尺寸，
                    // 需同步拷贝，否则新加入的线在 updatePanel 回显时触发 operator[] 默认插入，
                    // 尺寸被写成 0，预览剖分出密集线网格
                    if (dstData->getMeshPanelType() == MeshPanelType::LocalSize)
                    {
                        for (const auto& it : srcData->_ids2SizesMap)
                        {
                            if (dstData->_ids2SizesMap.find(it.first) == dstData->_ids2SizesMap.end())
                                dstData->_ids2SizesMap[it.first] = it.second;
                        }
                        for (const auto& it : srcData->_ids2NumsMap)
                        {
                            if (dstData->_ids2NumsMap.find(it.first) == dstData->_ids2NumsMap.end())
                                dstData->_ids2NumsMap[it.first] = it.second;
                        }
                        for (const auto& it : srcData->_idNums2SizesMap)
                        {
                            if (dstData->_idNums2SizesMap.find(it.first) == dstData->_idNums2SizesMap.end())
                                dstData->_idNums2SizesMap[it.first] = it.second;
                        }
                    }
                    // 复制尺寸相关参数
                    dstData->setMeshShape(srcData->getMeshShape());
                    dstData->setMeshOrder(srcData->getMeshOrder());
                    // 切换 Info 面板到目标网格
                    mInfoWindow::getInstance()->editMeshPanel(currentId);
                    // 重新计算尺寸值并更新面板显示
                    auto* panel = mInfoWindow::getInstance()->getMeshPanel();
                    if (panel)
                    {
                        panel->recalculateSizeFromList();
                    }
                }
                });
            };
        // 只列出同为“局部尺寸”的节点作为复制来源
        vector<int> ids = meshData.getAllMeshPanelIDByType(MeshPanelType::LocalSize);
        for (auto id : ids)
        {
            if (id == currentId)
                continue;
            QString name = meshData.getMeshPanelNameByID(id);
            if (name.isEmpty())
                continue;
            menuChildCopyAction(name, id);
        }

        ensureMenuNotEmpty();
        m_Menu->exec(QCursor::pos());
    }

    void mTreeView::createCustomEncryption()
    {
        QAction* action = nullptr;
 
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/shanchu.png"), "删除");
        if (mInfoWindow::getInstance()->isMeshing == false)
            action->setEnabled(true);
        else
            action->setEnabled(false);
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuCustomPanelChildDel()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chongminmin.png"), "重命名");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuChildRename()));
        //action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chongminmin.png"), "保存");
        //connect(action, SIGNAL(triggered()), this, SLOT(slot_menuBoxSave()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chongzhi.png"), "重置");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuBoxDelete()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/quanbuxianshi.png"), "全部显示");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuBoxShow()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/quanbuyincang.png"), "全部隐藏");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuBoxHide()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/baocundangqian.png"), "保存当前");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuBoxPreview()));
        /*action = m_Menu->addAction("复制");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuCopyMeshPanel()));*/
        m_Menu->exec(QCursor::pos());
    }
    void mTreeView::createAutoAdapt()
    {
        QAction* action = nullptr;
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chuangjianwangge.png"), "生成网格");
        auto& meshData = getCVM->getModelData()->getManager<MeshPanelData::mMeshPanelManager>(Physical_MeshPanel);
        if (mInfoWindow::getInstance()->isMeshing == false)
            action->setEnabled(true);
        else
            action->setEnabled(false);
        if (meshData.getMeshPanelData(getPhyIdByModelIndex(getSelectIndex()[0]))->_list.isEmpty())
            action->setEnabled(false);
        connect(action, SIGNAL(triggered()), this, SLOT(slot_createMeshAutoAdapt()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/shanchu.png"), "删除");
        if (mInfoWindow::getInstance()->isMeshing == false)
            action->setEnabled(true);
        else
            action->setEnabled(false);
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuMeshPanelChildDel()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chongminmin.png"), "重命名");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuChildRename()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/copyTargetObject3x.png"), "复制作用对象");
        QMenu* menuChildCopy = new mUiMenu(m_Menu);
        action->setMenu(menuChildCopy);

        int currentId = getPhyIdByModelIndex(getSelectIndex()[0]);
        auto* currentData = meshData.getMeshPanelData(currentId);
        if (!currentData)
        {
            m_Menu->exec(QCursor::pos());
            return;
        }

        // 没有同类型数据时，显示一个禁用提示项，避免子菜单为空
        auto ensureMenuNotEmpty = [&]() {
            if (menuChildCopy->isEmpty())
            {
                QAction* emptyAction = menuChildCopy->addAction("（无同类型可复用对象）");
                emptyAction->setEnabled(false);
            }
            };

        auto menuChildCopyAction = [&](const QString& text, int id) {
            QAction* subAction = menuChildCopy->addAction(text);
            connect(subAction, &QAction::triggered, this, [this, id, currentId]() {
                auto& meshData = getCVM->getModelData()->getManager<MeshPanelData::mMeshPanelManager>(Physical_MeshPanel);
                auto* srcData = meshData.getMeshPanelData(id);
                auto* dstData = meshData.getMeshPanelData(currentId);
                if (srcData && dstData)
                {
                    // 追加模式：保留当前节点原有对象，添加源节点中不存在的对象
                    for (const QString& item : srcData->_list)
                    {
                        if (!dstData->_list.contains(item))
                            dstData->_list.append(item);
                    }
                    // 复制尺寸相关参数
                    dstData->setMeshShape(srcData->getMeshShape());
                    dstData->setMeshOrder(srcData->getMeshOrder());
                    // 切换 Info 面板到目标网格
                    mInfoWindow::getInstance()->editMeshPanel(currentId);
                    // 重新计算尺寸值并更新面板显示
                    auto* panel = mInfoWindow::getInstance()->getMeshPanel();
                    if (panel)
                    {
                        panel->recalculateSizeFromList();
                    }
                }
                });
            };
        if (getTextByModelIndex(getSelectIndex()[0]).contains("网格自适应"))
        {
            vector<int> ids = meshData.getAllMeshPanelIDByType(AutoAdapt);
            for (auto id : ids)
            {
                QString name = meshData.getMeshPanelNameByID(id);
                if (name == getTextByModelIndex(getSelectIndex()[0]))
                    continue;
                menuChildCopyAction(name, id);
            }
        }

        ensureMenuNotEmpty();
        m_Menu->exec(QCursor::pos());
    }
    void mTreeView::createMeshOptPanelParentMenu()
    {
        QAction* action = nullptr;
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/shanchu.png"), "删除所有网格操作");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuMeshOptPanelDelete()));
        m_Menu->exec(QCursor::pos());
    }
    void mTreeView::createMeshOptPanelChildMenu()
    {
        QAction* action = nullptr;

        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/shanchu.png"), "删除");
        if (mInfoWindow::getInstance()->isMeshing == false)
            action->setEnabled(true);
        else
            action->setEnabled(false);
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuMeshOptPanelChildDel()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chongminmin.png"), "重命名");
        connect(action, SIGNAL(triggered()), this, SLOT(slot_menuChildRename()));
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/copyTargetObject3x.png"), "复制作用对象");
        QMenu* menuChildCopy = new mUiMenu(m_Menu);
        action->setMenu(menuChildCopy);

        int currentId = getPhyIdByModelIndex(getSelectIndex()[0]);
        auto& meshOptData = getCVM->getModelData()->getManager<MeshPanelData::mMeshOptPanelManager>(Physical_MeshOptPanel);
        auto* currentData = meshOptData.getMeshPanelData(currentId);
        if (!currentData)
        {
            m_Menu->exec(QCursor::pos());
            return;
        }
        auto currentType = currentData->getMeshPanelType();

        // 没有同类型数据时，显示一个禁用提示项，避免子菜单为空
        auto ensureMenuNotEmpty = [&]() {
            if (menuChildCopy->isEmpty())
            {
                QAction* emptyAction = menuChildCopy->addAction("（无同类型可复用对象）");
                emptyAction->setEnabled(false);
            }
            };

        // 复制：通过序列化把源节点的作用对象(_meshIDs)和全部操作参数一起拷到当前节点，
        // 但保留当前节点的 id / 名称 / 类型 / 节点状态
        auto menuChildCopyAction = [&](const QString& text, int id) {
            QAction* subAction = menuChildCopy->addAction(text);
            connect(subAction, &QAction::triggered, this, [this, id, currentId]() {
                auto& mgr = getCVM->getModelData()->getManager<MeshPanelData::mMeshOptPanelManager>(Physical_MeshOptPanel);
                auto* srcData = mgr.getMeshPanelData(id);
                auto* dstData = mgr.getMeshPanelData(currentId);
                if (srcData && dstData)
                {
                    int dstId = dstData->getMeshPanelId();
                    QString dstName = dstData->getMeshPanelName();
                    MxFunctions::MeshPanelType dstType = dstData->getMeshPanelType();
                    MxFunctions::BrowserTreeStatus dstStatus = dstData->getStatusPic();

                    QByteArray ba;
                    QBuffer buf(&ba);
                    buf.open(QIODevice::ReadWrite);
                    QDataStream stream(&buf);
                    stream << *srcData;
                    buf.seek(0);
                    stream >> *dstData;

                    dstData->setMeshPanelId(dstId);
                    dstData->setMeshPanelName(dstName);
                    dstData->setMeshPanelType(dstType);
                    dstData->setStaticsPic(dstStatus);

                    // 切换 Info 面板到目标节点并立即刷新显示
                    mInfoWindow::getInstance()->editOptMeshPanel(currentId);
                }
                });
            };

        vector<int> ids = meshOptData.getAllMeshPanelIDByType(currentType);
        for (auto id : ids)
        {
            if (id == currentId)
                continue;
            QString name = meshOptData.getMeshPanelNameByID(id);
            if (name.isEmpty())
                continue;
            menuChildCopyAction(name, id);
        }

        ensureMenuNotEmpty();
        m_Menu->exec(QCursor::pos());
    }
    void mTreeView::createGlobalSimChildMenu()
    {
        QAction* action = nullptr;
        action = m_Menu->addAction(QIcon(":/mMainWidgets/Icon/BrowserTree/chuangjianwangge.png"), "删除");
        if (mInfoWindow::getInstance()->isMeshing == false)
            action->setEnabled(true);
        else
            action->setEnabled(false);
        connect(action, SIGNAL(triggered()), this, SLOT(slot_deleteGlobalMesh()));
        m_Menu->exec(QCursor::pos());
    }
 
    void mTreeView::slot_viewportModelAboutToChange(int newViewportID)
    {
        //跨模型切换前（旧模型仍为当前模型）按退出面板语义收尾旧视口的符号显示。
        //setSymbolShow 只在树选中变化后对"当前模型视口"重算符号显示（先全部隐藏、
        //再按选中项显示），模型切换后它只会作用于新模型视口，旧视口的载荷/边界/
        //预定义场符号显示状态无人重算，会残留编辑会话的箭头。
        //此处将旧视口符号全部隐藏（与单模型下退出面板、选中变为空的表现一致），
        //切回该模型时 slot_subWindowActivated 的选中链路会按选中重新显示
        if (!getCVM)
        {
            return;
        }

        //同模型视口切换：符号显示状态保持（拾取会话不中断，与拾取控件处理一致）
        if (newViewportID != -1)
        {
            int newModelID = -1;
            if (VMManager->getViewportPrivateByID(newViewportID, &newModelID)
                && newModelID == getCVM->getModelData()->getModelDataID())
            {
                return;
            }
        }

        if (getCVM->isPostModel() || !getCVM->getPreRenderWidget())
        {
            return;
        }
        auto symbolController = getCVM->getPreRenderWidget()->GetSymbolController();
        if (!symbolController)
        {
            return;
        }
        symbolController->setAllSymbolShowState(false);
        symbolController->UpdateAllSymbol();
        getCVM->getPreRenderWidget()->updatePaint();
    }

    void mTreeView::slot_subWindowActivated(int viewportID)
    {
        Q_UNUSED(viewportID);
        if (!getCVM)
        {
            return;
        }
        if (m_viewportPrivate == VMManager->getCurrentViewportPrivate())
        {
            return;
        }
        m_viewportPrivate = VMManager->getCurrentViewportPrivate();

        //当前无有效渲染视口（如激活的是曲线图表卡片——卡片ID不在渲染视口注册表，
        //getCurrentViewportPrivate按ID查无返回空）：无模型树同步可做，直接返回。
        //注意此判空必须在Post2D判断之前：原"m_viewportPrivate && ..."写法在空指针时
        //反而不return，会带着空指针走到下方getTreeSelectItems()解引用崩溃
        if (m_viewportPrivate == nullptr)
        {
            return;
        }

        //曲线视口（ViewportPost2D，承载曲线模块图表）：不做模型树选中同步。
        //否则程序化改选触发 slot_itemSelectionChanged -> updateModelView，其中
        //"树选中前处理项且当前视口为后处理(REBUILD_PostRend)"分支会强制
        //activatePreViewport 把激活抢回模型视口，曲线视口点击后即被抢走无法选中/切换
        if (m_viewportPrivate && m_viewportPrivate->getViewportType() == ViewportPost2D)
            return;

        //曲线视口（ViewportPost2D，承载曲线模块图表）：不做模型树选中同步。
        //否则程序化改选触发 slot_itemSelectionChanged -> updateModelView，其中
        //"树选中前处理项且当前视口为后处理(REBUILD_PostRend)"分支会强制
        //activatePreViewport 把激活抢回模型视口，曲线视口点击后即被抢走无法选中/切换
        if (m_viewportPrivate && m_viewportPrivate->getViewportType() == ViewportPost2D)
            return;

        int modelID = getCVM->getModelData()->getModelDataID();
        if (modelID != _treeModel->getCurrentModelID())
        {
            _treeModel->setCurrentModelID(modelID);
        }

        //按当前视口刷新前处理树窗口与各树窗口显隐
        updateTreeSectionsForViewport();

        QList<mItemKey> itemKeys = m_viewportPrivate->getTreeSelectItems();
        QModelIndexList poxyIndexs;
        QModelIndex idx, poxyIdx;
        for (auto key : itemKeys)
        {
            idx = _treeModel->indexFromKey(key);
            if (!idx.isValid()) continue;
            poxyIdx = _treeProxyModel->mapFromSource(idx);
            if (!poxyIdx.isValid()) continue;
            poxyIndexs.push_back(poxyIdx);
        }

        if (poxyIndexs.size() == 0)
        {
            //后处理模型激活：后处理树根不在本树模型中（已独立），
            //本树（此时被后处理树 dock 遮蔽）不做选中同步
            if (getCVM->isPostModel())
            {
                return;
            }
            mTreeItem* item = _treeModel->getParentItem(ModelRootItem);
            selectedItem(item);
        }
        else
        {
            // selectedItem 内部的 selectionChanged（或选区未变时的兜底）已经触发
            // slot_itemSelectionChanged -> slot_singleClickItem，这里不再重复调用，
            // 避免窗口切换时整条面板刷新/重绘链路执行两遍。
            selectedItem(poxyIndexs);
        }
    }

    void mTreeView::updateTreeSectionsForViewport()
    {
        if (!getCVM)
        {
            return;
        }
        auto priv = VMManager->getCurrentViewportPrivate();
        MxFunctions::ViewportType curType = priv ? priv->getViewportType() : MxFunctions::Viewport3D;
        int curModel = getCVM->getModelData()->getModelDataID();

        //同步当前模型ID：门面操作期间激活信号被断开，slot_subWindowActivated 不会执行，
        //若不同步，getParentItem 仍按旧模型查树，后续节点插入会落到错误（隐藏）的模型树上
        if (curModel != _treeModel->getCurrentModelID())
        {
            _treeModel->setCurrentModelID(curModel);
        }

        //前处理树窗口：仅显示当前模型的模型树。
        //用视图级行隐藏（setRowHidden）而非代理过滤：行不进出代理模型，
        //切回时保持原展开状态（代理过滤会让子树按默认折叠重新映射进来）
        for (int row = 0; row < _treeModel->rowCount(QModelIndex()); ++row)
        {
            QModelIndex srcIdx = _treeModel->index(row, 0, QModelIndex());
            if (srcIdx.data(Roles::TypeRole).toInt() != ModelRootItem)
            {
                continue;//后处理模型根由本窗口代理过滤，不在此处理
            }
            QModelIndex proxyIdx = _treeProxyModel->mapFromSource(srcIdx);
            if (!proxyIdx.isValid())
            {
                continue;
            }
            setRowHidden(proxyIdx.row(), QModelIndex(),
                srcIdx.data(Roles::ModelRole).toInt() != curModel);
        }

        //按当前视口类型切换 视图树/前处理树/后处理树/NVH 树窗口显隐（视图树常显）
        mDockLayoutManager::getInstance()->updateTreeWindows(curType);
    }

    void mTreeView::slot_rightClickItem()
    {
        if (MechCommon::mMechGlobalSignals::getInstance()->_isTreeRight)
        {
            QModelIndexList modelIndexs = getSelectIndex();;
            if (modelIndexs.size() == 0)
                return;

            BrowserTreeType type = getTreeTypeByModelIndex(modelIndexs[0]);
            for (auto idx : modelIndexs)
            {
                if (type != getTreeTypeByModelIndex(idx))
                    return;
            }

            if (m_Menu != nullptr)
            {
                delete m_Menu;
                m_Menu = nullptr;
            }

        m_Menu = new mUiMenu(this);
        ThemeManager::applyMenuStyle(m_Menu);
        switch (type)
            {
            case ModelRootItem:
                this->createModelRootItem();
                break;
            case ModelParentItem:
                this->createGeoItemMenu();
                break;
            case ModelChildItem:
                this->createGeoChildMenu();
                break;
            case AssemblyParentItem:
                this->createAssemblyParentMenu();
                break;
            case AssemblyChildItem:
                this->createAssemblyChildMenu();
                break;
            //后处理结果/三维结果等子树右键已随树模型独立迁出（PostWindow::mPostTreeView 承接）
            case NoteParentItem:
                this->createNoteParentMenu();
                break;
            case MeshParentItem:
                this->createMeshPanelParentMenu();
                break;
            case MeshChildItem:
                if (getTextByModelIndex(getSelectIndex()[0]).contains("自定义加密"))
                {
                    this->createCustomEncryption();
                }
                else if (getTextByModelIndex(getSelectIndex()[0]).contains("网格自适应"))
                {
                    this->createAutoAdapt();
                }
                else if (getTextByModelIndex(getSelectIndex()[0]).contains("局部尺寸"))
                {
                    this->createLocalSizePanelChildMenu();
                }
                else if (getTextByModelIndex(getSelectIndex()[0]) != "全局尺寸")//不为全局尺寸才有右键菜单
                {
                    this->createMeshPanelChildMenu();
                }
                else if (getTextByModelIndex(getSelectIndex()[0]) == "全局尺寸")
                {
                    this->createGlobalSimChildMenu();
                }
                break;
            case MeshOptParentItem:
                this->createMeshOptPanelParentMenu();
                break;
            case MeshOptChildItem:
                if (getTextByModelIndex(getSelectIndex()[0]) != "全局尺寸")//不为全局尺寸才有右键菜单
                {
                    this->createMeshOptPanelChildMenu();
                }
                else if (getTextByModelIndex(getSelectIndex()[0]) == "全局尺寸")
                {
                    this->createGlobalSimChildMenu();
                }
                break;
            default:
            {
                const int curModelID = getCVM && getCVM->getModelData() ? getCVM->getModelData()->getModelDataID() : -1;
                const int rawType = static_cast<int>(type);
                std::vector<int> selPhyIDs;
                selPhyIDs.reserve(modelIndexs.size());
                for (auto& idx : modelIndexs)
                    selPhyIDs.push_back(getPhyIdByModelIndex(idx));
                for (auto* contributor : MechCommon::preTreeContributors())
                {
                    if (contributor && contributor->isCustomTreeType(rawType))
                    {
                        if (contributor->buildContextMenu(this, _treeModel, m_Menu, curModelID, rawType, selPhyIDs))
                        {
                            if (!m_Menu->isEmpty())
                                m_Menu->exec(QCursor::pos());
                            break;
                        }
                    }
                }
                break;
            }
            }

        }
        else
        {
            if (m_Menu != nullptr)
            {
                delete m_Menu;
                m_Menu = nullptr;
            }

            m_Menu = new mUiMenu(this);
            ThemeManager::applyMenuStyle(m_Menu);
            this->createModelRootItem();
        }

        MechCommon::mMechGlobalSignals::getInstance()->_isTreeRight = false;
    }

    void mTreeView::slot_menuChildRename()
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.size() == 0) return;

        if (idxs.size() > 1)
            _treeModel->setSelectRenames(true);
        else
            _treeModel->setSelectRenames(false);

        edit(idxs[0]);
    }

    void mTreeView::slot_menuBoxDelete()
    {
        mInfoWindow::getInstance()->boxDelete();
    }

    void mTreeView::slot_updateModelTree()
    {
        disconnect(selectionModel(), &QItemSelectionModel::selectionChanged, this, &mTreeView::slot_itemSelectionChanged);
        mModelData* modelData = getCVM->getModelData();
        int modelID = modelData->getModelDataID();
        _treeModel->AddModelTree(modelID);

        auto rootItem = _treeModel->getParentItem(ModelRootItem);
        const QList<QWidget*> subWindow = getCVM->getSubWindows();
        for (auto& it : subWindow)
        {
            mViewportPrivate* preWindow = getCVM->getViewportPrivate(it);
            preWindow->setTreeSelectItems(QList<mItemKey>());
        }

        QList<outputInfoData>& dynamicInfoData = getCVM->getDataStatusManager()->updataDynamicInfoData();
        BrowserTreeStatus status = Tree_Yes;
        QVector<QPair<QString, QString>> info;

        mTreeItem* partItem, *childitem;
        int phyID; vector<int> phyIDs; QString phyName;
        //部件
        vector<int> partIDs = modelData->getAllPhyID(Physical_Part);
        if (partIDs.size() > 0)
        {
            QVector<mTreeItem*> childItems;
            childItems.reserve(partIDs.size());
            partItem = _treeModel->getParentItem(ModelParentItem);
            mMeshData* meshData = modelData->getMeshData();
            for (int i = 0; i < partIDs.size(); i++)
            {
                phyName = meshData->getPartNameByPartId(partIDs[i]);

                info.clear();
                status = mDataStatusManager::getWorkbenchDataStatus(*modelData, info, Physical_Part, partIDs[i]);
                getCVM->getDataStatusManager()->AddListOutputInfoData(dynamicInfoData, info, "部件", phyName, partIDs[i]);
                childitem = new mTreeItem(modelID, ModelChildItem, phyName, partIDs[i], status);
                childItems.push_back(childitem);
            }
            _treeModel->appendChildren(partItem, std::move(childItems));
        }

        //装配：顶层装配递归构建层级，自由部件（不属于任何装配）按名称排序附底
        fillAssemblyTree(modelData);

        //材料
        vector<int> matIDs = modelData->getAllPhyID(Physical_Material);
        if (matIDs.size() > 0)
        {
            QVector<mTreeItem*> childItems;
            childItems.reserve(matIDs.size());
            partItem = _treeModel->getParentItem(MaterialParentItem);
            for (int i = 0; i < matIDs.size(); i++)
            {
                phyName = modelData->getNameByPhyID(Physical_Material, matIDs[i]);

                info.clear();
                status = mDataStatusManager::getWorkbenchDataStatus(*modelData, info, Physical_Material, matIDs[i]);
                getCVM->getDataStatusManager()->AddListOutputInfoData(dynamicInfoData, info, "材料", phyName, matIDs[i]);
                childitem = new mTreeItem(modelID, MaterialChildItem, phyName, matIDs[i], status);
                childItems.push_back(childitem);
            }
            _treeModel->appendChildren(partItem, std::move(childItems));
        }

        //截面属性
        vector<int> proIDs = modelData->getAllPhyID(Physical_Property);
        if (proIDs.size() > 0)
        {
            QVector<mTreeItem*> childItems;
            childItems.reserve(proIDs.size());
            partItem = _treeModel->getParentItem(PropertyParentItem);
            for (int i = 0; i < proIDs.size(); i++)
            {
                phyName = modelData->getNameByPhyID(Physical_Property, proIDs[i]);

                info.clear();
                status = mDataStatusManager::getWorkbenchDataStatus(*modelData, info, Physical_Property, proIDs[i]);
                getCVM->getDataStatusManager()->AddListOutputInfoData(dynamicInfoData, info, "截面属性", phyName, proIDs[i]);
                childitem = new mTreeItem(modelID, PropertyChildItem, phyName, proIDs[i], status);
                childItems.push_back(childitem);
            }
            _treeModel->appendChildren(partItem, std::move(childItems));
        }

        //网格
        auto parentStatus = Tree_Update;
        vector<int> meshIDs = modelData->getAllPhyID(Physical_MeshPanel);
        if (meshIDs.size() > 0)
        {
            QVector<mTreeItem*> childItems;
            childItems.reserve(meshIDs.size());
            partItem = _treeModel->getParentItem(MeshParentItem);
            for (int i = 0; i < meshIDs.size(); i++)
            {
                phyName = modelData->getNameByPhyID(Physical_MeshPanel, meshIDs[i]);

                info.clear();
                status = mDataStatusManager::getWorkbenchDataStatus(*modelData, info, Physical_MeshPanel, meshIDs[i]);
                status = getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getMeshPanelData(meshIDs[i])->getStatusPic();
                getCVM->getDataStatusManager()->AddListOutputInfoData(dynamicInfoData, info, "网格", phyName, meshIDs[i]);
                childitem = new mTreeItem(modelID, MeshChildItem, phyName, meshIDs[i], status);
                childItems.push_back(childitem);
                if (status == Tree_Failure)
                    parentStatus = Tree_Failure;
            }
            _treeModel->appendChildren(partItem, std::move(childItems));
            setTreeItemStatus(partItem, parentStatus);
        }

        //网格操作
        vector<int> meshOptIDs = modelData->getAllPhyID(Physical_MeshOptPanel);
        if (meshOptIDs.size() > 0)
        {
            partItem = new mTreeItem(modelID, MeshOptParentItem, "网格操作");
           _treeModel->insertChildren(rootItem, partItem, MeshParentItem);
           QVector<mTreeItem*> childItems;
           childItems.reserve(meshOptIDs.size());
            for (int i = 0; i < meshOptIDs.size(); i++)
            {
                phyName = modelData->getNameByPhyID(Physical_MeshOptPanel, meshOptIDs[i]);

                info.clear();
                status = mDataStatusManager::getWorkbenchDataStatus(*modelData, info, Physical_MeshOptPanel, meshOptIDs[i]);
                getCVM->getDataStatusManager()->AddListOutputInfoData(dynamicInfoData, info, "网格操作", phyName, meshOptIDs[i]);
                childitem = new mTreeItem(modelID, MeshOptChildItem, phyName, meshOptIDs[i], status);
                childItems.push_back(childitem);
            }
            _treeModel->appendChildren(partItem, std::move(childItems));
        }

        //坐标系
        vector<int> coorIDs = modelData->getAllPhyID(Physical_Coordinate);
        if (coorIDs.size() > 0)
        {
            QVector<mTreeItem*> childItems;
            childItems.reserve(coorIDs.size());
            partItem = _treeModel->getParentItem(CoordinateParentItem);
            for (int i = 0; i < coorIDs.size(); i++)
            {
                phyName = modelData->getNameByPhyID(Physical_Coordinate, coorIDs[i]);

                info.clear();
                status = mDataStatusManager::getWorkbenchDataStatus(*modelData, info, Physical_Coordinate, coorIDs[i]);
                getCVM->getDataStatusManager()->AddListOutputInfoData(dynamicInfoData, info, "坐标系", phyName, coorIDs[i]);
                childitem = new mTreeItem(modelID, CoordinateChildItem, phyName, coorIDs[i], status);
                childItems.push_back(childitem);
            }
            _treeModel->appendChildren(partItem, std::move(childItems));
        }

        //函数
        vector<int> funcIDs = modelData->getAllPhyID(Physical_Function);
        if (funcIDs.size() > 0)
        {
            QVector<mTreeItem*> childItems;
            childItems.reserve(funcIDs.size());
            partItem = new mTreeItem(modelID, FunctionParentItem, "函数");
            _treeModel->insertChildren(rootItem, partItem, CoordinateParentItem);
            for (int i = 0; i < funcIDs.size(); i++)
            {
                phyName = modelData->getNameByPhyID(Physical_Function, funcIDs[i]);

                info.clear();
                status = mDataStatusManager::getWorkbenchDataStatus(*modelData, info, Physical_Function, funcIDs[i]);
                getCVM->getDataStatusManager()->AddListOutputInfoData(dynamicInfoData, info, "函数", phyName, funcIDs[i]);
                childitem = new mTreeItem(modelID, FunctionChildItem, phyName, funcIDs[i], status);
                childItems.push_back(childitem);
            }
            _treeModel->appendChildren(partItem, std::move(childItems));
        }

        // 扩展工作台填充模型树子节点（无注册贡献者时为空操作）
        for (auto* contributor : MechCommon::preTreeContributors())
        {
            if (contributor)
                contributor->populateModelTree(this, _treeModel, modelData, modelID);
        }

        connect(selectionModel(), &QItemSelectionModel::selectionChanged, this, &mTreeView::slot_itemSelectionChanged);
        selectedItem(rootItem);
        mOutputInfoWindow::getInstance()->slot_tableInfoDataShow(true);
        
    }

    void mTreeView::slot_updateBrowserTreeStatus(MxFunctions::PhysicalFieldType phyType, QHash<int, MxFunctions::BrowserTreeStatus> phyData)
    {
        mTreeItem* parentItem = nullptr;
        switch (phyType)
        {
        case MxFunctions::Physical_Part:
            parentItem = _treeModel->getParentItem(ModelParentItem);
            break;
        case MxFunctions::Physical_Material:
            parentItem = _treeModel->getParentItem(MaterialParentItem);
            break;
        case MxFunctions::Physical_Case:
            break;
        case MxFunctions::Physical_Load:
        {
 /*           int phyID; mCaseBase* caseBase;
            for (auto& it = phyData.begin(); it != phyData.end(); ++it)
            {
                unordered_map<int, double>& caseIDs = getCVM->getModelData()->getMapRelationManager().getMapRelation<unordered_map<int, double>>({ phyType, it.key() }, Physical_Case);
                for (auto& caseID : caseIDs)
                {
                    caseBase = getCVM->getModelData()->getManager<mCaseManager>(Physical_Case).getCaseData(caseID.first);
                    if (caseBase == nullptr)
                        return;
                    auto caseType = caseBase->getCaseType();
                    BrowserTreeType bt = CaseImplicitLinearStaticParentItem;
                    bt = BrowserTreeType(int(bt) + caseType - 1);
                    parentItem = _treeModel->getParentItem(CaseLoadParentItem, caseID.first);
   
                    for (auto item : parentItem->getChildrenItem())
                    {
                        phyID = getPhyIdByItem(item);
                        if (phyData.contains(phyID))
                            setTreeItemStatus(item, phyData[phyID]);
                    }
                }
            }*/
            return;
        }
        case MxFunctions::Physical_Boundary:
        {
 /*           int phyID; mCaseBase* caseBase;
            for (auto& it = phyData.begin(); it != phyData.end(); ++it)
            {
                unordered_map<int, double>& caseIDs = getCVM->getModelData()->getMapRelationManager().getMapRelation<unordered_map<int, double>>({ phyType, it.key() }, Physical_Case);
                for (auto& caseID : caseIDs)
                {
                    caseBase = getCVM->getModelData()->getManager<mCaseManager>(Physical_Case).getCaseData(caseID.first);
                    if (caseBase == nullptr)
                        return;
                    auto caseType = caseBase->getCaseType();
                    BrowserTreeType bt = CaseImplicitLinearStaticParentItem;
                    bt = BrowserTreeType(int(bt) + caseType - 1);
                    parentItem = _treeModel->getParentItem(CaseBCParentItem, caseID.first);
                    for (auto item : parentItem->getChildrenItem())
                    {
                        phyID = getPhyIdByItem(item);
                        if (phyData.contains(phyID))
                            setTreeItemStatus(item, phyData[phyID]);
                    }
                }
            }*/
        }
        case MxFunctions::Physical_Set:
            parentItem = _treeModel->getParentItem(SetParentItem);
            break;
        case MxFunctions::Physical_Coordinate:
            parentItem = _treeModel->getParentItem(CoordinateParentItem);
            break;
        case MxFunctions::Physical_Function:
            parentItem = _treeModel->getParentItem(FunctionParentItem);
            break;
        case MxFunctions::Physical_Property:
            parentItem = _treeModel->getParentItem(PropertyParentItem);
            break;
        case MxFunctions::Physical_PropertyShape:
            parentItem = _treeModel->getParentItem(SectionShapeParentItem);
            break;
        case MxFunctions::Physical_MeshPanel:
            parentItem = _treeModel->getParentItem(MeshParentItem);
            break;
        default:
            break;
        }

        if (parentItem == nullptr)
            return;

        int phyID;
        for (auto item : parentItem->getChildrenItem())
        {
            phyID = getPhyIdByItem(item);
            if (phyData.contains(phyID))
                setTreeItemStatus(item, phyData[phyID]);
        }
    }

    void mTreeView::slot_signal_osgWidgetEvent(QEvent* event)
    {
        if (event->type() == QEvent::MouseButtonPress) {
            QMouseEvent* mouseEvent = static_cast<QMouseEvent*>(event);
            osg_mousePressEvent(mouseEvent);
        }
        else if (event->type() == QEvent::MouseButtonRelease) {
            QMouseEvent* mouseEvent = static_cast<QMouseEvent*>(event);
            osg_mouseReleaseEvent(mouseEvent);
        }
    }

    void mTreeView::longPressDetected()
    {
        m_osgPressTimer->stop();
        m_isPressing = false;
    }

    void mTreeView::osg_mousePressEvent(QMouseEvent* event)
    {
        Qt::KeyboardModifiers modifiers = QApplication::keyboardModifiers();
        if ((modifiers & Qt::ControlModifier) || (modifiers & Qt::ShiftModifier))
        {
            return;
        }

        if (event->button() == Qt::RightButton) {
            m_osgPressTimer->start(150);
            m_isPressing = true;
        }
    }

    void mTreeView::osg_mouseReleaseEvent(QMouseEvent* event)
    {
        if (event->button() == Qt::RightButton) {
            m_osgPressTimer->stop();
            if (m_isPressing)
            {
                if (!getCVM)
                {
                    return;
                }

                if (m_Menu)
                {
                    delete m_Menu;
                    m_Menu = nullptr;
                }
                m_Menu = new mUiMenu;
                ThemeManager::applyMenuStyle(m_Menu);

                auto partIds = getPreWidgetSelectPartID(getCVM->getPreRenderWidget());
                QAction* action = nullptr;
                if (partIds.size() > 0)
                {
                    action = m_Menu->addAction("隐藏当前");
                    connect(action, SIGNAL(triggered()), this, SLOT(slot_menuHideCurrentPart()));
                    action = m_Menu->addAction("隐藏其他");
                    connect(action, SIGNAL(triggered()), this, SLOT(slot_menuHideOtherPart()));
                    action = m_Menu->addAction("显示全部");
                    connect(action, SIGNAL(triggered()), this, SLOT(slot_menuShowAllPart()));
                    action = m_Menu->addAction("显示模型树中部件");
                    connect(action, SIGNAL(triggered()), this, SLOT(slot_menuShowTreePart()));
                    action = m_Menu->addAction("反向显示");
                    connect(action, SIGNAL(triggered()), this, SLOT(slot_menuReverseShow()));
                    action = m_Menu->addAction("基于可见部件过滤模型树");
                    connect(action, SIGNAL(triggered()), this, SLOT(slot_filterTreeByPartMask()));
                }
                else
                {
                    action = m_Menu->addAction("显示全部");
                    connect(action, SIGNAL(triggered()), this, SLOT(slot_menuShowAllPart()));
                    action = m_Menu->addAction("显示模型树中部件");
                    connect(action, SIGNAL(triggered()), this, SLOT(slot_menuShowTreePart()));
                    action = m_Menu->addAction("反向显示");
                    connect(action, SIGNAL(triggered()), this, SLOT(slot_menuReverseShow()));
                    action = m_Menu->addAction("基于可见部件过滤模型树");
                    connect(action, SIGNAL(triggered()), this, SLOT(slot_filterTreeByPartMask()));
                    action = m_Menu->addAction("映射到模型树");
                    connect(action, SIGNAL(triggered()), this, SLOT(slot_mapRelationTree()));
                }
                m_Menu->exec(QCursor::pos());
                m_isPressing = false;
            }
        }
    }

    void mTreeView::slot_menuCreateMesh()
    {
        vector<int> partIds;
        for (auto& idx : getSelectIndex())
        {
            partIds.push_back(getPhyIdByModelIndex(idx));
        }
        mInfoWindow::getInstance()->createMeshByPartId(partIds);
    }

    void mTreeView::slot_menuDeleteGeo()
    {
        mMeshData* meshData = getCVM->getModelData()->getMeshData();
        int partID, partType;
        set<int> deletePartIDs;
        vector<int> deleteItems;
        QModelIndexList deleteIndexs;
        QModelIndexList idxs = getSelectIndex();
        for (auto& idx : idxs)
        {
            partID = getPhyIdByModelIndex(idx);
            partType = meshData->returnPartType(getTextByModelIndex(idx));
            if (partType == 1)
            {
                deleteIndexs.push_back(idx);
                deletePartIDs.insert(partID);
                deleteItems.push_back(partID);
            }
            else if (partType == 3)
            {
                deletePartIDs.insert(partID);
            }
        }

        if (deletePartIDs.size() == 0)
            return;

        // 撤消接入：本删除直写 PartManager（removePart），不经 document().remove——
        // 手工三段式包裹；undo 后由 refreshAfterHistoryRestore 重建树/渲染/_partdata 镜像。
        void* historyToken = getGEOServer.historyOperationBegin();

        //删除装配父节点时级联收集全部子孙部件：子节点的网格数据、几何数据、渲染与注册信息必须一并清理，
        //否则树节点随父节点整行移除后，子部件的模型仍会残留在渲染窗口中。
        const std::set<int> selectedIDs = deletePartIDs;
        deletePartIDs = getCVM->getModelData()->getGeoManager()->collectPartsWithChildren(selectedIDs);
        for (int id : deletePartIDs)
        {
            if (selectedIDs.count(id) == 0)
            {
                deleteItems.push_back(id);
            }
        }

        removeProxyIndexs(deleteIndexs);
        
        auto geoDatabase = getCVM->getModelData()->getGeoData();
        std::map<int, std::set<int>> geoMap;
        std::set<int> meshSolidId = getGEOServer.geoCalculate().getAllGeoID(3);
        std::set<int> meshFaceId = getGEOServer.geoCalculate().getAllGeoID(2);
        std::set<int> meshLineId = getGEOServer.geoCalculate().getAllGeoID(1);
        meshData->deleteGeoPart(deletePartIDs);
        //先释放网格数据，再释放几何数据，否则会出现无法找到几何数据的情况导致崩溃。
        getCVM->getModelData()->getGeoManager()->deleteGeoDataModelSet_2(deletePartIDs);
        std::set<int> meshSolidId1 = getGEOServer.geoCalculate().getAllGeoID(3);
        std::set<int> meshFaceId1 = getGEOServer.geoCalculate().getAllGeoID(2);
        std::set<int> meshLineId1 = getGEOServer.geoCalculate().getAllGeoID(1);
        std::set<int> diffSolid;//删除的几何体
        std::set<int> diffFace;//删除的几何面
        std::set<int> diffLine;//删除的几何线
        std::set_difference(meshSolidId.begin(), meshSolidId.end(), meshSolidId1.begin(), meshSolidId1.end(), std::inserter(diffSolid, diffSolid.begin()));
        std::set_difference(meshFaceId.begin(), meshFaceId.end(), meshFaceId1.begin(), meshFaceId1.end(), std::inserter(diffFace, diffFace.begin()));
        std::set_difference(meshLineId.begin(), meshLineId.end(), meshLineId1.begin(), meshLineId1.end(), std::inserter(diffLine, diffLine.begin()));
        geoMap[3] = diffSolid;
        geoMap[2] = diffFace;
        geoMap[1] = diffLine;
        emit MechCommon::mMechGlobalSignals::getInstance()->updateMeshList(geoMap);
        getCVM->getDataStatusManager()->deleteDynamicInfoData(Physical_Part, deleteItems);
        {
            const int curModelID = getCVM->getModelData()->getModelDataID();
            for (auto* contributor : MechCommon::preTreeContributors())
            {
                if (contributor)
                    contributor->onPartsDeleted(curModelID, deletePartIDs);
            }
        }
        if (idxs.size() == deleteIndexs.size())
        {
            selectedItem(_treeModel->getParentItem(ModelParentItem));
        }
        slot_singleClickItem();
        // 撤消收口（删除完成）：前态快照入撤消栈（整个删除 = 一个撤消条目）。
        getGEOServer.historyOperationSucceeded(
            historyToken, EventDispatcher::mGeoOperationKind::Delete);
    }

    void mTreeView::slot_menuDeleteOtherGeo()
    {
        mMeshData* meshData = getCVM->getModelData()->getMeshData();
        QModelIndexList idxs = getSelectIndex();
        if (idxs.isEmpty())
            return;

        // 收集当前选中的部件ID
        set<int> selectedPartIDs;
        for (auto& idx : idxs)
        {
            selectedPartIDs.insert(getPhyIdByModelIndex(idx));
        }

        // 收集需要删除的部件ID（所有部件中排除选中的）
        set<int> deletePartIDs;
        vector<int> deleteItems;
        QModelIndexList deleteIndexs;
        auto parentItem = _treeModel->getParentItem(ModelParentItem);
        for (auto& item : parentItem->getChildrenItem())
        {
            int partID = getPhyIdByItem(item);
            if (selectedPartIDs.find(partID) == selectedPartIDs.end())
            {
                
                QModelIndex index = _treeModel->indexFromItem(item);
                int partType = meshData->returnPartType(
                    getTextByModelIndex(_treeProxyModel->mapFromSource(index)));

                if (partType == 1)
                {
                    deletePartIDs.insert(partID);
                    deleteItems.push_back(partID);
                    deleteIndexs.push_back(_treeProxyModel->mapFromSource(index));
                }
            }
        }

        if (deletePartIDs.size() == 0)
            return;

        // 撤消接入：同 slot_menuDeleteGeo（直写路径，手工三段式包裹）。
        void* historyToken = getGEOServer.historyOperationBegin();
        removeProxyIndexs(deleteIndexs);

        auto geoDatabase = getCVM->getModelData()->getGeoData();
        std::map<int, std::set<int>> geoMap;
        std::set<int> meshSolidId = getGEOServer.geoCalculate().getAllGeoID(3);
        std::set<int> meshFaceId = getGEOServer.geoCalculate().getAllGeoID(2);
        std::set<int> meshLineId = getGEOServer.geoCalculate().getAllGeoID(1);
        meshData->deleteGeoPart(deletePartIDs);
        //先释放网格数据，再释放几何数据，否则会出现无法找到几何数据的情况导致崩溃。
        getCVM->getModelData()->getGeoManager()->deleteGeoDataModelSet(deletePartIDs);
        std::set<int> meshSolidId1 = getGEOServer.geoCalculate().getAllGeoID(3);
        std::set<int> meshFaceId1 = getGEOServer.geoCalculate().getAllGeoID(2);
        std::set<int> meshLineId1 = getGEOServer.geoCalculate().getAllGeoID(1);
        std::set<int> diffSolid;//删除的几何体
        std::set<int> diffFace;//删除的几何面
        std::set<int> diffLine;//删除的几何线
        std::set_difference(meshSolidId.begin(), meshSolidId.end(), meshSolidId1.begin(), meshSolidId1.end(), std::inserter(diffSolid, diffSolid.begin()));
        std::set_difference(meshFaceId.begin(), meshFaceId.end(), meshFaceId1.begin(), meshFaceId1.end(), std::inserter(diffFace, diffFace.begin()));
        std::set_difference(meshLineId.begin(), meshLineId.end(), meshLineId1.begin(), meshLineId1.end(), std::inserter(diffLine, diffLine.begin()));
        geoMap[3] = diffSolid;
        geoMap[2] = diffFace;
        geoMap[1] = diffLine;
        emit MechCommon::mMechGlobalSignals::getInstance()->updateMeshList(geoMap);
        getCVM->getDataStatusManager()->deleteDynamicInfoData(Physical_Part, deleteItems);
        {
            const int curModelID = getCVM->getModelData()->getModelDataID();
            for (auto* contributor : MechCommon::preTreeContributors())
            {
                if (contributor)
                    contributor->onPartsDeleted(curModelID, deletePartIDs);
            }
        }
        slot_singleClickItem();
        // 撤消收口（删除完成）。
        getGEOServer.historyOperationSucceeded(
            historyToken, EventDispatcher::mGeoOperationKind::Delete);
    }

    void mTreeView::slot_menuDeleteMesh()
    {
        mMeshData* meshData = getCVM->getModelData()->getMeshData();
        QString partName; vector<int> deleteItems; vector<int> updateItems;
        int partID, partType;
        QModelIndexList deleteIndexs;
        QModelIndexList idxs = getSelectIndex();
        for (auto& idx : idxs)
        {
            partName = getTextByModelIndex(idx);
            partID = getPhyIdByModelIndex(idx);
            partType = meshData->returnPartType(getTextByModelIndex(idx));
            if (partType == 2)
            {
                meshData->deleteMeshPart(partName);
                deleteIndexs.push_back(idx);
                deleteItems.push_back(partID);
            }
            else if (partType == 3)
            {
                meshData->deleteMeshPart(partName);
                updateItems.push_back(partID);
            }
        }

        removeProxyIndexs(deleteIndexs);

        getCVM->getDataStatusManager()->deleteDynamicInfoData(Physical_Part, deleteItems);
        getCVM->getDataStatusManager()->updateDynamicInfoData({ {Physical_Part, updateItems} });
        if (idxs.size() == deleteIndexs.size())
        {
            selectedItem(_treeModel->getParentItem(ModelParentItem));
        }
        slot_singleClickItem();
    }

    void mTreeView::slot_menuShowCurrentPart()
    {
        vector<int> partIDs = getPreWidgetSelectPartID(getCVM->getPreRenderWidget());
        set<int> showPartIDs;
        for_each(partIDs.begin(), partIDs.end(), [&](int id) {showPartIDs.insert(id); });
        getCVM->getModelData()->getMeshData()->setSelectPartMask(showPartIDs, false);
        hightPart();
        updatePartDisplayIcon(getCVM->getModelData()->getModelDataID(), showPartIDs);
    }

    void mTreeView::slot_menuHideCurrentPart()
    {
        vector<int> partIDs = getPreWidgetSelectPartID(getCVM->getPreRenderWidget());
        set<int> hidePartIDs;
        for_each(partIDs.begin(), partIDs.end(), [&](int id) {hidePartIDs.insert(id); });
        getCVM->getModelData()->getMeshData()->setSelectPartMask(hidePartIDs, true);
        MechPreData::clearPreWidgetSelectPartID(getCVM->getPreRenderWidget());
        UpdatePreWidgetHighlight(getCVM->getPreRenderWidget());
        getCVM->updateRender();
        mInfoWindow::getInstance()->updateGeoInfo(partIDs);
        updatePartDisplayIcon(getCVM->getModelData()->getModelDataID(), hidePartIDs);
    }

    void mTreeView::slot_menuHideOtherPart()
    {
        vector<int> partIDs = getPreWidgetSelectPartID(getCVM->getPreRenderWidget());
        mMeshData* meshData = getCVM->getModelData()->getMeshData();
        int phyID;
        set<int> hidePartIDs;
        //部件
        vector<int> allPartIDs = meshData->getAllPartIds();
        for (int i = 0; i < allPartIDs.size(); i++)
        {
            phyID = allPartIDs[i];
            if (std::find(partIDs.begin(), partIDs.end(), phyID) == partIDs.cend())
                hidePartIDs.insert(phyID);
        }

        getCVM->getModelData()->getMeshData()->setSelectPartMask(hidePartIDs, true);
        updatePartDisplayIcon(getCVM->getModelData()->getModelDataID(), hidePartIDs);
    }

    void mTreeView::slot_menuShowAllPart()
    {
        mMeshData* meshData = getCVM->getModelData()->getMeshData();
        set<int> partIDs;
        //部件
        vector<int> allPartIDs = meshData->getAllPartIds();
        for (int i = 0; i < allPartIDs.size(); i++)
        {
            partIDs.insert(allPartIDs[i]);
        }

        getCVM->getModelData()->getMeshData()->setSelectPartMask(partIDs, false);
        hightPart();
        updatePartDisplayIcon(getCVM->getModelData()->getModelDataID(), partIDs);
    }

    void mTreeView::slot_menuHideAllPart()
    {
        mMeshData* meshData = getCVM->getModelData()->getMeshData();
        set<int> partIDs;
        //部件
        vector<int> allPartIDs = meshData->getAllPartIds();
        for (int i = 0; i < allPartIDs.size(); i++)
        {
            partIDs.insert(allPartIDs[i]);
        }

        getCVM->getModelData()->getMeshData()->setSelectPartMask(partIDs, true);
        MechPreData::clearPreWidgetSelectPartID(getCVM->getPreRenderWidget());
        UpdatePreWidgetHighlight(getCVM->getPreRenderWidget());
        getCVM->updateRender();
        updatePartDisplayIcon(getCVM->getModelData()->getModelDataID(), partIDs);
    }

    void mTreeView::slot_menuShowTreePart()
    {
        set<int> partIDs;
        auto parentItem = _treeModel->getParentItem(ModelParentItem);
        for (auto& item : parentItem->getChildrenItem())
        {
            if (!getHiddenByItem(item))
                partIDs.insert(getPhyIdByItem(item));
        }

        getCVM->getModelData()->getMeshData()->setSelectPartMask(partIDs, false);
        hightPart();
        updatePartDisplayIcon(getCVM->getModelData()->getModelDataID(), partIDs);
    }

    void mTreeView::slot_menuReverseShow()
    {
        mMeshData* meshData = getCVM->getModelData()->getMeshData();
        meshData->reverseShowPart();
        hightPart();
        set<int> partIDs;
        vector<int> allPartIDs = meshData->getAllPartIds();
        for (int i = 0; i < allPartIDs.size(); i++)
        {
            partIDs.insert(allPartIDs[i]);
        }
        updatePartDisplayIcon(getCVM->getModelData()->getModelDataID(), partIDs);
    }

    void mTreeView::slot_menuTreePartReverseShow()
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.isEmpty()) return;

        set<int> showPartIDs; vector<int> showPartIDs_vec;
        set<int> hidePartIDs;
        for (auto idx : idxs)
        {
            int partID = getPhyIdByModelIndex(idx);
            bool mask = getCVM->getModelData()->getMeshData()->getPartMask(partID);
            if (mask)
            {
                showPartIDs.insert(partID);
                showPartIDs_vec.push_back(partID);
            }
            else
            {
                hidePartIDs.insert(partID);
            }
        }
        getCVM->getModelData()->getMeshData()->setSelectPartMask(showPartIDs, false);
        getCVM->getModelData()->getMeshData()->setSelectPartMask(hidePartIDs, true);
        MechPreData::clearPreWidgetSelectPartID(getCVM->getPreRenderWidget());
        MechPreData::addPreWidgetSelectPartID(getCVM->getPreRenderWidget(), showPartIDs_vec);
        UpdatePreWidgetHighlight(getCVM->getPreRenderWidget());
        getCVM->updateRender();
        set<int> changedIDs = showPartIDs;
        changedIDs.insert(hidePartIDs.begin(), hidePartIDs.end());
        updatePartDisplayIcon(getCVM->getModelData()->getModelDataID(), changedIDs);
    }

    void mTreeView::slot_filterTreeByPartMask()
    {
        mMeshData* meshData = getCVM->getModelData()->getMeshData();
        auto partItem = _treeModel->getParentItem(ModelParentItem);

        //部件
        int size = getSelectIndex().size();
        QVector<mTreeItem*> deSelectItems;
        for (auto& item : partItem->getChildrenItem())
        {
            bool isMask = meshData->getPartMask(getPhyIdByItem(item));
            setTreeItemHidden(item, isMask);
            if (isMask && isItemSelect(item))
            {
                deSelectItems.push_back(item);
            }
        }

        deSelectItem(deSelectItems);
        if (size == deSelectItems.size())
        {
            selectedItem(partItem);
        }
    }

    void mTreeView::slot_mapRelationTree()
    {
        mSelectMenuFunction::getInstance()->slot_mappingPart(false);
        vector<int> partIDs = getPreWidgetSelectPartID(getCVM->getPreRenderWidget());
        if (partIDs.empty())
            return;

        auto parentItem = _treeModel->getParentItem(ModelParentItem);
        QVector<mTreeItem*> selectItems;
        for (auto& item : parentItem->getChildrenItem())
        {
            if (!getHiddenByItem(item) && std::find(partIDs.begin(), partIDs.end(), getPhyIdByItem(item)) != partIDs.cend())
            {
                selectItems.push_back(item);
            }
        }

        selectedItem(selectItems);
    }

    void mTreeView::slot_updatePartTree(bool isCreate, set<int> partID)
    {
        mMeshData* meshData = getCVM->getModelData()->getMeshData();
        if (meshData == nullptr)
            return;

        QString phyName;
        int modelID = getCVM->getModelData()->getModelDataID();
        auto parentItem = _treeModel->getParentItem(ModelParentItem);
        mTreeItem* lastItem = nullptr;
        if (isCreate)
        {
            QVector<mTreeItem*> childitems;
            mTreeItem* childitem;
            for (auto& id : partID)
            {
                phyName = meshData->getPartNameByPartId(id);
                childitem = new mTreeItem(modelID, ModelChildItem, phyName, id);
                childitems.push_back(childitem);
                lastItem = childitem;
            }
            _treeModel->appendChildren(parentItem, std::move(childitems));
        }
        else
        {

        }

   /*     if (!lastItem)
            return;*/

        if (!isSketch)
        {
            //selectedItem(lastItem);
        }
        else if (lastItem != nullptr)
        {
            //curSketchItem = lastItem;
        }

        getCVM->getDataStatusManager()->updateDynamicInfoData({ { Physical_Part, vector<int>{partID.begin(), partID.end()}} });
        //setTreeItemStatus(_treeModel->getParentItem(MeshParentItem), Tree_Failure);
    }

    void mTreeView::slot_updatePartTree_2(bool isCreate, std::set<int> partID)
    {
        //中性数据管理器
        GeoNeutralData::mGeoPartManager* partMgr = getCVM->getModelData()->getGeoManager()->getGeoPartMgr();
        if (!partMgr)
        {
            return;
        }

        // 过滤非当前模型的信号，避免多窗口时跨模型污染
        bool hasAnyPartInCurrentModel = false;
        for (int id : partID)
        {
            if (partMgr->containsPart(id))
            {
                hasAnyPartInCurrentModel = true;
                break;
            }
        }
        if (!hasAnyPartInCurrentModel)
        {
            return;
        }

        int modelID = getCVM->getModelData()->getModelDataID();
        auto modelParentItem = _treeModel->getParentItem(ModelParentItem);
        mTreeItem* lastItem = nullptr;

        // 缓存本次已创建的树节点，避免同一 Part 重复创建
        std::map<int, mTreeItem*> createdItems;

        std::function<mTreeItem*(int)> createOrGetPartItem = [&](int partId) -> mTreeItem* {
            // Part 节点不使用 caseID；第四个实参才是 modelID，不能用 modelID 查 caseID。
            mTreeItem* existing = _treeModel->getChildrenItem(ModelChildItem, partId, -1, modelID);
            if (existing)
            {
                return existing;
            }

            // 本次已创建则直接返回
            auto it = createdItems.find(partId);
            if (it != createdItems.end())
                return it->second;

            if (!partMgr->containsPart(partId))
            {
                return nullptr;
            }

            GeoNeutralData::GN_Part part = partMgr->getPartById(partId);
            //【部件树扁平化】结构节点（无 Compound，仅记录父子关系）不建树节点
            if (part.getShape() <= 0)
            {
                return nullptr;
            }

            const GeoNeutralData::GN_Metadata& metadata = part.getMetadata();
            QString name = metadata.name();
            if (name.isEmpty())
                name = QString("Part_%1").arg(partId);

            mTreeItem* item = new mTreeItem(modelID, ModelChildItem, name, partId);
            createdItems[partId] = item;

            //【部件树扁平化】部件节点一律直接挂"部件"分组：层级关系仅保留在
            // GN_Part 的 parentId/childIds 中，由后续装配树做层级管理
            _treeModel->appendChildren(modelParentItem, item);

            return item;
        };

        if (isCreate)
        {
            for (int id : partID)
            {
                mTreeItem* item = createOrGetPartItem(id);
                if (item)
                {
                    lastItem = item;
                }
            }
        }
        else
        {
            // 更新分支：部件几何编辑（移动/布尔/特征）只改变几何数据，部件 ID、
            // 名称和父子关系均不变。直接更新现有节点即可，绝不能删除重建——
            // 删除选中节点会让 Qt 自动改选到相邻部件，后续操作作用到错误对象。
            for (int id : partID)
            {
                mTreeItem* item = createOrGetPartItem(id);
                if (item)
                {
                    lastItem = item;
                }
            }
        }

        /*     if (!lastItem)
                 return;*/

        if (!isSketch)
        {
            //selectedItem(lastItem);
        }
        else if (lastItem != nullptr)
        {
            //curSketchItem = lastItem;
        }

        getCVM->getDataStatusManager()->updateDynamicInfoData({ { Physical_Part, vector<int>{partID.begin(), partID.end()}} });
    }

    void mTreeView::fillAssemblyTree(ModelData::mModelData* modelData)
    {
        AssemblyData::mAssemblyManager& asmMgr = modelData->getAssemblyManager();
        mTreeItem* asmParentItem = _treeModel->getParentItem(AssemblyParentItem);
        if (asmParentItem == nullptr)
            return;

        const int modelID = modelData->getModelDataID();
        mMeshData* meshData = modelData->getMeshData();

        //递归挂载装配实例节点：parentID 记录父装配ID（顶层为 0），同一装配被多父引用时树实例按此区分
        std::function<void(int, int, mTreeItem*)> mountAssembly = [&](int assemblyId, int parentAssemblyId, mTreeItem* parentTreeItem)
        {
            mTreeItem* asmItem = new mTreeItem(modelID, AssemblyChildItem, asmMgr.getAssemblyName(assemblyId), assemblyId, Tree_Yes);
            _treeModel->appendAssemblyItem(parentTreeItem, asmItem, parentAssemblyId);

            for (int childAsmId : asmMgr.childAssemblies(assemblyId))
            {
                mountAssembly(childAsmId, assemblyId, asmItem);
            }

            //装配下的部件引用节点（部件为叶子）
            for (int partId : asmMgr.childParts(assemblyId))
            {
                const QString partName = meshData->getPartNameByPartId(partId);
                if (partName.isEmpty())
                    continue;
                mTreeItem* refItem = new mTreeItem(modelID, AssemblyPartRefItem, partName, partId, Tree_Yes);
                _treeModel->appendAssemblyItem(asmItem, refItem, assemblyId);
            }
        };

        for (int topId : asmMgr.topAssemblies())
        {
            mountAssembly(topId, 0, asmParentItem);
        }

        //自由区：不属于任何装配的部件，按名称自然排序附底
        const QSet<int> referencedParts = asmMgr.referencedPartIds();
        const std::vector<int> allPartIds = meshData->getAllPartIds();
        QVector<QPair<QString, int>> freeParts;
        for (int partId : allPartIds)
        {
            if (referencedParts.contains(partId))
                continue;
            freeParts.push_back({ meshData->getPartNameByPartId(partId), partId });
        }
        if (!freeParts.isEmpty())
        {
            QCollator collator;
            collator.setNumericMode(true);
            collator.setCaseSensitivity(Qt::CaseInsensitive);
            std::sort(freeParts.begin(), freeParts.end(), [&collator](const QPair<QString, int>& a, const QPair<QString, int>& b)
            {
                return collator.compare(a.first, b.first) < 0;
            });

            for (const auto& freePart : freeParts)
            {
                mTreeItem* refItem = new mTreeItem(modelID, AssemblyPartRefItem, freePart.first, freePart.second, Tree_Yes);
                _treeModel->appendAssemblyItem(asmParentItem, refItem, 0);
            }
        }
    }

    void mTreeView::slot_updateAssemblyTree()
    {
        mTreeItem* asmParentItem = _treeModel->getParentItem(AssemblyParentItem);
        if (asmParentItem == nullptr)
            return;

        //装配分组整体重建（装配数量级小，全量填充保证与关系数据始终一致）
        _treeModel->removeTreeChildrenItem(asmParentItem);
        fillAssemblyTree(getCVM->getModelData());
    }

    //部件删除后清理装配引用：被删部件从所有装配下摘除，装配树相应刷新
    static void removeDeletedPartAssemblyRefs(const std::set<int>& partID)
    {
        if (getCVM && getCVM->getModelData())
        {
            const int curModelID = getCVM->getModelData()->getModelDataID();
            for (auto* contributor : MechCommon::preTreeContributors())
            {
                if (contributor)
                    contributor->onPartsDeleted(curModelID, partID);
            }
        }
        AssemblyData::mAssemblyManager& asmMgr = getCVM->getModelData()->getAssemblyManager();
        bool removedAny = false;
        for (int id : partID)
        {
            if (asmMgr.isPartReferenced(id))
            {
                asmMgr.removePartReferences(id);
                removedAny = true;
            }
        }
        if (removedAny)
        {
            emit mGlobalSignals::getInstance()->updateAssemblyTreeSig();
        }
    }

    void mTreeView::slot_deletePartTree(std::set<int> partID)
    {
        mMeshData* meshData = getCVM->getModelData()->getMeshData();
        if (meshData == nullptr)
            return;

        auto _parentItem = _treeModel->getParentItem(ModelParentItem);
        QModelIndexList deleteItems;
        int size = getSelectIndex().size();
        for (auto& item : _parentItem->getChildrenItem())
        {
            if (std::find(partID.begin(), partID.end(), getPhyIdByItem(item)) != partID.end() && !meshData->getPartData(getPhyIdByItem(item)))
            {
                QModelIndex index = _treeModel->indexFromItem(item);
                deleteItems.push_back(_treeProxyModel->mapFromSource(index));
            }
        }

        removeProxyIndexs(deleteItems);

        removeDeletedPartAssemblyRefs(partID);

        getCVM->getDataStatusManager()->deleteDynamicInfoData(Physical_Part, vector<int>{partID.begin(), partID.end()});
    }

    void mTreeView::slot_deletePartTree_2(std::set<int> partID)
    {
        int modelID = getCVM->getModelData()->getModelDataID();
        for (int id : partID)
        {
            mTreeItem* item = _treeModel->getChildrenItem(ModelChildItem, id, -1, modelID);
            if (item)
            {
                _treeModel->removeTreeItem(item);
            }
        }

        removeDeletedPartAssemblyRefs(partID);

        getCVM->getDataStatusManager()->deleteDynamicInfoData(Physical_Part, vector<int>{partID.begin(), partID.end()});
    }

    void mTreeView::slot_appendOneGeoModelRenderFinished()
    {
        hightPart();
    }

    void mTreeView::slot_importGeoFile()
    {
        emit MechCommon::mMechGlobalSignals::getInstance()->updateStatusImportGeo();
        if (getCVM->isPostModel())
        {
            mGlobalSignals::getInstance()->outputMessageSig(QString("无法导入该模型，请选择前处理模型！"));
            return;
        }

        //默认目录
        QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
        QFileInfo info(defaultDir);
        if (defaultDir.isEmpty() || !info.exists())
        {
            defaultDir = QDir(qApp->applicationDirPath() + "/../WorkingDir").absolutePath();
        }

        // 后端感知的导入格式清单（与菜单栏导入共用 geoImportFileFilter：
        // OCC→STEP/IGES/BREP/IDF；CGM→STEP/IGES + 九种商用 CAD 直读）
        QString filesuffix = mMenuWidget::geoImportFileFilter();

        QString fileName = QFileDialog::getOpenFileName(
            this,
            tr("导入几何模型"),
            defaultDir,
            filesuffix
        );

        //STL/OBJ为三角面片格式，已改为通过“导入网格模型”导入
        if (!fileName.isEmpty())
        {
            const QString importSuffix = QFileInfo(fileName).suffix().toLower();
            if (importSuffix == "stl" || importSuffix == "obj")
            {
                mGlobalSignals::getInstance()->outputMessageSig(1,
                    QString("几何模型导入不支持%1文件，请通过“导入网格模型”导入！")
                        .arg(importSuffix.toUpper()), true);
                return;
            }
        }

        if (!fileName.isEmpty()) {
            mMenuWidget::importGeometryViaServer(this, fileName);
            //加入最近打开
            MAppConfiguration::mAppConfiguration::getInstance()->_recentDir = QFileInfo(fileName).absolutePath();
            auto path = QCoreApplication::applicationDirPath() + "/../Setting" + "/Settings.ini";
            QSettings Settings(path, QSettings::IniFormat);
            // 添加一条"最近打开"
            QString file = fileName;
            QString key = QString("recent/%1").arg(QDateTime::currentMSecsSinceEpoch());

            Settings.beginGroup("recent");
            for (auto k : Settings.childKeys())
            {
                if (Settings.value(k) == fileName)
                    Settings.remove(QString("%1").arg(k));
            }
            Settings.endGroup();
            Settings.setValue(key, file);

            connect(getCVM->getPreRenderWidget(), &CCSMRendWidget::importGeoModelRenderFinished, [=]()
                {
                    QTimer::singleShot(2000, this, [=]() {
                        mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(false);
                        QString dir = QDir::currentPath();
                        QString num = key.split('/').last();
                        QString name = dir + "/../../Setting/Recent/" + QFileInfo(fileName).baseName() + num + ".png";
                        QDir().mkpath(dir + "/../../Setting/Recent");
                        if (getCVM->getPreRenderWidget() == nullptr)
                            return;
                        getCVM->getPreRenderWidget()->FastCapture(name);

                        auto viewportPrivate = VMManager->getCurrentViewportPrivate();
                        if (viewportPrivate == nullptr)
                        {
                            return;
                        }
                        mBaseRend* rend = viewportPrivate->getRendWidget();
                        if (rend == nullptr)
                        {
                            return;
                        }

                        rend->FitView();
                        VMManager->setCameraSyncTimer(500, 30, [rend]() {
                            emit rend->signal_CameraSync();
                            });
                        });
                });
        }
    }

    void mTreeView::slot_exportGeoFileAll()
    {
        if (getCVM->isPostModel())
        {
            mGlobalSignals::getInstance()->outputMessageSig(QString("无法导出该模型，请选择前处理模型！"));
            return;
        }

        bool hasThread = MechIOFile::mIOFileManager::getInstance()->hasRunningThread();
        if (hasThread)
        {
            mGlobalSignals::getInstance()->outputMessageSig(1, QString("当前有未完成的文件操作"), true);
            return;
        }

        //默认目录
        QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
        QFileInfo info(defaultDir);
        if (defaultDir.isEmpty() || !info.exists())
        {
            defaultDir = QDir(qApp->applicationDirPath() + "/../WorkingDir").absolutePath();
        }

        QString filesuffix = R"(STP(*.stp);;
    				STEP(*.step);;
    				IGES(*.iges);;
    				IGS(*.igs))";
        QString fileName = QFileDialog::getSaveFileName(
            this,
            tr("导出几何模型"),
            defaultDir,
            filesuffix
        );

        if (!fileName.isEmpty()) {
            MAppConfiguration::mAppConfiguration::getInstance()->_recentDir = QFileInfo(fileName).absolutePath();
            getCVM->getModelData()->getGeoManager()->slotExportGeoFiles(fileName);
        }
    }

    void mTreeView::slot_exportGeoFileVisible()
    {
        if (getCVM->isPostModel())
        {
            mGlobalSignals::getInstance()->outputMessageSig(QString("无法导出该模型，请选择前处理模型！"));
            return;
        }

        bool hasThread = MechIOFile::mIOFileManager::getInstance()->hasRunningThread();
        if (hasThread)
        {
            mGlobalSignals::getInstance()->outputMessageSig(1, QString("当前有未完成的文件操作"), true);
            return;
        }

        auto geoData = getCVM->getModelData()->getGeoData();
        auto meshData = getCVM->getModelData()->getMeshData();
        if (geoData == nullptr || meshData == nullptr)
        {
            mGlobalSignals::getInstance()->outputMessageSig(1, QString("几何数据或网格数据为空，无法导出！"));
            return;
        }

        //【OCC摘除·S9】可见部件收集改 GN：旧 getSetList 遍历随旧栈退役（恒空），
        // 从部件管理器收集 ID + meshData 隐藏过滤（等价语义）
        std::set<int> visibleSets;
        {
            auto geoMgr = getCVM->getModelData()->getGeoManager();
            auto partMgr = geoMgr ? geoMgr->getGeoPartMgr() : nullptr;
            if (partMgr != nullptr)
            {
                for (int pid : partMgr->getPartList())
                {
                    if (!meshData->getGeoPartMask(pid))
                    {
                        visibleSets.insert(pid);
                    }
                }
            }
        }

        if (visibleSets.empty())
        {
            mGlobalSignals::getInstance()->outputMessageSig(1, QString("当前没有可见的几何部件，无法导出！"));
            return;
        }

        //默认目录
        QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
        QFileInfo info(defaultDir);
        if (defaultDir.isEmpty() || !info.exists())
        {
            defaultDir = QDir(qApp->applicationDirPath() + "/../WorkingDir").absolutePath();
        }

        QString filesuffix = R"(STP(*.stp);;
    				STEP(*.step);;
    				IGES(*.iges);;
    				IGS(*.igs))";
        QString fileName = QFileDialog::getSaveFileName(
            this,
            tr("导出几何模型"),
            defaultDir,
            filesuffix
        );

        if (!fileName.isEmpty()) {
            MAppConfiguration::mAppConfiguration::getInstance()->_recentDir = QFileInfo(fileName).absolutePath();
            getCVM->getModelData()->getGeoManager()->slotExportGeoFiles(fileName, visibleSets);
        }
    }

    void mTreeView::slot_exportGeoFileSelected()
    {
        if (getCVM->isPostModel())
        {
            mGlobalSignals::getInstance()->outputMessageSig(QString("无法导出该模型，请选择前处理模型！"));
            return;
        }

        bool hasThread = MechIOFile::mIOFileManager::getInstance()->hasRunningThread();
        if (hasThread)
        {
            mGlobalSignals::getInstance()->outputMessageSig(1, QString("当前有未完成的文件操作"), true);
            return;
        }

        QModelIndexList idxs = getSelectIndex();
        if (idxs.isEmpty())
        {
            mGlobalSignals::getInstance()->outputMessageSig(1, QString("当前没有选中的部件，无法导出！"));
            return;
        }

        auto geoData = getCVM->getModelData()->getGeoData();
        if (geoData == nullptr)
        {
            mGlobalSignals::getInstance()->outputMessageSig(1, QString("几何数据为空，无法导出！"));
            return;
        }

        //【OCC摘除·S9】选中部件收集改 GN：旧栈 set 反查退役（getSetList 恒空），
        // 模型树选中 ID 即部件 ID
        std::set<int> selectedSets;
        for (auto idx : idxs)
        {
            selectedSets.insert(getPhyIdByModelIndex(idx));
        }

        if (selectedSets.empty())
        {
            mGlobalSignals::getInstance()->outputMessageSig(1, QString("选中的部件没有对应的几何数据，无法导出！"));
            return;
        }

        //默认目录
        QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
        QFileInfo info(defaultDir);
        if (defaultDir.isEmpty() || !info.exists())
        {
            defaultDir = QDir(qApp->applicationDirPath() + "/../WorkingDir").absolutePath();
        }

        QString filesuffix = R"(STP(*.stp);;
    				STEP(*.step);;
    				IGES(*.iges);;
    				IGS(*.igs))";
        QString fileName = QFileDialog::getSaveFileName(
            this,
            tr("导出几何模型"),
            defaultDir,
            filesuffix
        );

        if (!fileName.isEmpty()) {
            MAppConfiguration::mAppConfiguration::getInstance()->_recentDir = QFileInfo(fileName).absolutePath();
            getCVM->getModelData()->getGeoManager()->slotExportGeoFiles(fileName, selectedSets);
        }
    }


    void mTreeView::slot_updateGlobalDimTree(bool isCreate)
    {
        mTreeItem* _globalDimItem = _treeModel->getParentItem(MeshParentItem);
        bool isCreatedGlobalDim = false;
        if (isCreate)
        {
            //判断是否创建过全局尺寸
          
            for (auto& item : _globalDimItem->getChildrenItem())
            {
                if (getTextByItem(item) == "全局尺寸")
                    isCreatedGlobalDim = true;
            }

            if (isCreatedGlobalDim)   // 已存在
                return;                                  // 直接退出
            else
            {
                auto childitem = new mTreeItem(getCVM->getModelData()->getModelDataID(), MeshChildItem, "全局尺寸", -1);
                _treeModel->appendChildren(_globalDimItem, childitem);
                int id = getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getIDByMeshPanelName("全局尺寸");
                getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getMeshPanelData(id)->setStaticsPic(Tree_Yes);
                selectedItem(childitem);
            }
        }
        else
        {

        }
    }
    void mTreeView::slot_updateLocalSizeTree(bool isCreate, int meshpanelID)
    {
        mMeshPanelBase* meshPanel = getCVM->getModelData()->getManager<MeshPanelData::mMeshPanelManager>(Physical_MeshPanel).getMeshPanelData(meshpanelID);
        if (meshPanel == nullptr)
            return;
        mTreeItem* _localSizeItem = _treeModel->getParentItem(MeshParentItem);
        if (isCreate)
        {
            auto childitem = new mTreeItem(getCVM->getModelData()->getModelDataID(), MeshChildItem, meshPanel->getMeshPanelName(), meshpanelID);
            _treeModel->appendChildren(_localSizeItem, childitem);
            selectedItem(childitem);
        }
        else
        {

        }
    }
    void mTreeView::slot_updateMeshTree(bool isCreate, int meshpanelID)
    {
        mMeshPanelBase* meshPanel = getCVM->getModelData()->getManager<MeshPanelData::mMeshPanelManager>(Physical_MeshPanel).getMeshPanelData(meshpanelID);
        if (meshPanel == nullptr)
            return;

        mTreeItem* _meshPanelItem = _treeModel->getParentItem(MeshParentItem);
        if (isCreate)
        {
            BrowserTreeStatus status = Tree_Yes;
            if (meshPanel->getMeshPanelType() != CustomEncryption)
            {
                status = Tree_Failure;
                setTreeItemStatus(_meshPanelItem, status);
            }
            else
            {
                getCVM->getModelData()->getManager<mMeshPanelManager>(Physical_MeshPanel).getMeshPanelData(meshpanelID)->setStaticsPic(status);
            }

            auto childitem = new mTreeItem(getCVM->getModelData()->getModelDataID(), MeshChildItem, meshPanel->getMeshPanelName(), meshpanelID, status);
            _treeModel->appendChildren(_meshPanelItem, childitem);
            selectedItem(childitem);
        }
        else
        {

        }
    }

    void mTreeView::slot_updateMeshOptTree(bool isCreate, int meshpanelID)
    {
        mMeshOptPanelBase* meshOptPanel = getCVM->getModelData()->getManager<MeshPanelData::mMeshOptPanelManager>(Physical_MeshOptPanel).getMeshPanelData(meshpanelID);
        if (meshOptPanel == nullptr)
            return;

        mTreeItem* _meshPanelItem = _treeModel->getParentItem(MeshOptParentItem);
        if (_meshPanelItem == nullptr)
        {
            _meshPanelItem = new mTreeItem(getCVM->getModelData()->getModelDataID(), MeshOptParentItem, "网格操作");
            _treeModel->insertChildren(_treeModel->getParentItem(ModelRootItem), _meshPanelItem, MeshParentItem);
        }
        if (isCreate)
        {
            auto childitem = new mTreeItem(getCVM->getModelData()->getModelDataID(), MeshOptChildItem, meshOptPanel->getMeshPanelName(), meshpanelID, Tree_Yes);
            getCVM->getModelData()->getManager<mMeshOptPanelManager>(Physical_MeshOptPanel).getMeshPanelData(meshpanelID)->setStaticsPic(Tree_Yes);
            _treeModel->appendChildren(_meshPanelItem, childitem);
            selectedItem(childitem);
        }
        else
        {
            //auto childitem = _treeModel->getChildrenItem(MeshOptChildItem, meshpanelID, getCVM->getModelData()->getModelDataID());
            //selectedItem(childitem);
        }
    }

    void mTreeView::slot_updateMeshOperationTree(bool isCreate, int meshPanelID)
    {

    }

    void mTreeView::slot_menuMeshPanelChildDel()
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.size() == 0)
        {
            return;
        }

        mTreeItem* _meshItem = _treeModel->getParentItem(MeshParentItem);
        vector<int> phyIDs; int phyID;
        QModelIndexList deleteItems;
        // 收集被删除的“局部尺寸”节点所含几何边ID，用于清理剖分缓存
        QSet<int> removedEdgeIds;
        auto& meshPanelMgr = getCVM->getModelData()->getManager<MeshPanelData::mMeshPanelManager>(Physical_MeshPanel);
        for (auto& idx : idxs)
        {
            if (getTreeTypeByModelIndex(idx) == MeshChildItem)
            {
                phyID = getPhyIdByModelIndex(idx);
                auto* panelData = meshPanelMgr.getMeshPanelData(phyID);
                if (panelData && panelData->getMeshPanelType() == MeshPanelType::LocalSize)
                {
                    for (const QString& item : panelData->_list)
                    {
                        QStringList parts = item.split("_");
                        if (parts.size() > 1)
                            removedEdgeIds.insert(parts[1].toInt());
                    }
                }
                getCVM->getModelData()->deleteByPhysicalType(Physical_MeshPanel, phyID);
                deleteItems.push_back(idx);
                phyIDs.push_back(phyID);
            }
        }
        // 从剖分数据缓存中清除被删除局部尺寸节点的几何边节点数与偏置值
        if (!removedEdgeIds.isEmpty())
        {
            mMeshData* meshData = getCVM->getModelData()->getMeshData();
            if (meshData)
            {
                for (int gid : removedEdgeIds)
                {
                    meshData->GEdgeIDTodynaNodeNum.remove(gid);
                    meshData->GEdgeIDToBiasValue.remove(gid);
                }
                // 清空这些几何边计算种子点时设定的分割节点数
                MeshEntity* entity = meshData->getMeshEntity();
                if (entity)
                {
                    for (int gid : removedEdgeIds)
                    {
                        MXGeoEdge* edge = entity->getGeoEdgeById(gid);
                        if (edge)
                            edge->setSplitNodeNum(0);
                    }
                }
            }
        }
        removeProxyIndexs(deleteItems);
        getCVM->getDataStatusManager()->deleteDynamicInfoData(Physical_MeshPanel, phyIDs);
        selectedItem(_meshItem);

        emit MechCommon::mMechGlobalSignals::getInstance()->updateMeshStatus();
    }

    void mTreeView::slot_menuCustomPanelChildDel()
    {
        slot_menuBoxDelete();
        slot_menuMeshPanelChildDel();
    }

    void mTreeView::slot_menuMeshOptPanelChildDel()
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.size() == 0)
        {
            return;
        }

        mTreeItem* _meshOptItem = _treeModel->getParentItem(MeshOptParentItem);
        vector<int> phyIDs; int phyID;
        QModelIndexList deleteItems;
        for (auto& idx : idxs)
        {
            if (getTreeTypeByModelIndex(idx) == MeshOptChildItem)
            {
                phyID = getPhyIdByModelIndex(idx);
                getCVM->getModelData()->deleteByPhysicalType(Physical_MeshOptPanel, phyID);
                deleteItems.push_back(idx);
                phyIDs.push_back(phyID);
            }
        }
        //判断集合个数
        int meshOptId = getCVM->getModelData()->getAllPhyID(Physical_MeshOptPanel).size();
        if (meshOptId == 0 && _meshOptItem != nullptr)
        {
            removeTreeItem(_meshOptItem);
            selectedItem(_treeModel->getParentItem(ModelRootItem));
        }
        else
        {
            removeProxyIndexs(deleteItems);
            selectedItem(_meshOptItem);
        }
        getCVM->getDataStatusManager()->deleteDynamicInfoData(Physical_MeshOptPanel, phyIDs);

    }

    void mTreeView::slot_menuMeshPanelDelete()
    {
        //删除数据
        getCVM->getModelData()->deleteAllByPhysicalType(Physical_MeshPanel);
        mTreeItem* _meshItem = _treeModel->getParentItem(MeshParentItem);
        removeTreeChildrenItem(_meshItem);
        selectedItem(_meshItem);
    }
    void mTreeView::slot_menuMeshOptPanelDelete()
    {
        getCVM->getModelData()->deleteAllByPhysicalType(Physical_MeshOptPanel);
        mTreeItem* _meshOptItem = _treeModel->getParentItem(MeshOptParentItem);
        removeTreeItem(_meshOptItem);
        selectedItem(_treeModel->getParentItem(ModelRootItem));
    }
    void mTreeView::slot_createMeshByPartId(vector<int> partIds)
    {
        mInfoWindow::getInstance()->createMeshByPartId(partIds);

    }
    void mTreeView::slot_createMesh()
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.size() == 0)
        {
            return;
        }
        mInfoWindow::getInstance()->createMesh(getPhyIdByModelIndex(idxs[0]));
    }
    void mTreeView::slot_createMeshAuto()
    {
        mInfoWindow::getInstance()->createMeshAuto();

    }
    void mTreeView::slot_deleteMeshAuto()
    {
        mInfoWindow::getInstance()->deleteMeshAuto();
    }
    void mTreeView::slot_createMeshBySetting()
    {
        mInfoWindow::getInstance()->createMeshBySetting();
    }
    void mTreeView::slot_createMesh1()
    {
        mInfoWindow::getInstance()->createMesh1();

    }
    void mTreeView::slot_deleteGlobalMesh()
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.size() == 0)
        {
            return;
        }

        mTreeItem* _meshItem = _treeModel->getParentItem(MeshParentItem);
        vector<int> phyIDs; int phyID;
        QModelIndexList deleteItems;
        for (auto& idx : idxs)
        {
            if (getTreeTypeByModelIndex(idx) == MeshChildItem)
            {
                phyID = getPhyIdByModelIndex(idx);
                getCVM->getModelData()->deleteByPhysicalType(Physical_MeshPanel, phyID);
                deleteItems.push_back(idx);
                phyIDs.push_back(phyID);
            }
        }
        //判断集合个数
        int meshId = getCVM->getModelData()->getAllPhyID(Physical_MeshPanel).size();
        if (meshId == 0 && _meshItem != nullptr)
        {
            removeTreeItem(_meshItem);
            selectedItem(_treeModel->getParentItem(ModelRootItem));
        }
        else
        {
            removeProxyIndexs(deleteItems);
            selectedItem(_meshItem);
        }
        getCVM->getDataStatusManager()->deleteDynamicInfoData(Physical_MeshPanel, phyIDs);
        getCVM->getModelData()->getManager<MeshPanelData::mMeshPanelManager>(Physical_MeshPanel)._globalSize = 10e10;
    }
    void mTreeView::slot_createMeshAutoAdapt()
    {
        mInfoWindow::getInstance()->createMeshAutoAdapt();

    }
    void mTreeView::slot_createMeshCustomEncryption()
    {
        mInfoWindow::getInstance()->createMeshCustomEncryption();
    }
    void mTreeView::slot_createMeshLocalSize()
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.size() == 0)
        {
            return;
        }
        mInfoWindow::getInstance()->createMeshLocalSize(getPhyIdByModelIndex(idxs[0]));
    }
    void mTreeView::slot_createMeshEdgeSuppress(bool isSuppress)
    {
        QModelIndexList idxs = getSelectIndex();
        if (idxs.size() == 0)
        {
            return;
        }
        mInfoWindow::getInstance()->createMeshEdgeSuppress(getPhyIdByModelIndex(idxs[0]), isSuppress);
    }

    void mTreeView::slot_menuBoxHide()
    {
        mInfoWindow::getInstance()->boxHide();
    }

    void mTreeView::slot_menuBoxPreview()
    {
        mInfoWindow::getInstance()->boxPreview();
    }

    void mTreeView::slot_menuBoxShow()
    {
        mInfoWindow::getInstance()->boxShow();
    }

    void mTreeView::slot_menuLocalSizePreview()
    {
        // 查看种子节点前，清空已拾取的几何边高亮，避免残留红边影响预览
        CCSMRendWidget* preRend = getCVM->getPreRenderWidget();
        if (preRend)
        {
            ClearPreWidgetGeoPick(preRend);
            MechPreData::UpdatePreWidgetHighlight(preRend);
            preRend->updatePaint();
        }
        mInfoWindow::getInstance()->localSizePreview();
    }

    mItemKey mTreeView::getItemKeyByIndex(const QModelIndex& proxyIdx)
    {
        if (!proxyIdx.isValid()) return mItemKey();
        QModelIndex idx = toSourceIndex(proxyIdx);
        return  _treeModel->itemKeyFromIndex(idx);
    }

    QList<mItemKey> mTreeView::getItemKeyByIndex(const QModelIndexList& proxyIdx)
    {
        QList<mItemKey> itemKeys;
        itemKeys.reserve(proxyIdx.size());
        for (auto idx : proxyIdx)
        {
            itemKeys.append(getItemKeyByIndex(idx));
        }
        return itemKeys;
    }

    void mTreeView::deSelectItem(MechPreData::mTreeItem* item)
    {
        QModelIndex idx = _treeModel->indexFromItem(item);
        QModelIndex proxyIdx = _treeProxyModel->mapFromSource(idx);
        if (proxyIdx.isValid())
        {
            selectionModel()->select(proxyIdx, QItemSelectionModel::Deselect | QItemSelectionModel::Rows);
        }
    }

    void mTreeView::deSelectItem(QVector<MechPreData::mTreeItem*>& items)
    {
        if (items.size() == 0)return;
        QItemSelection deselectSelection;
        QModelIndex idx, proxyIdx;
        for (auto& item : items)
        {
            idx = _treeModel->indexFromItem(item);
            proxyIdx = _treeProxyModel->mapFromSource(idx);
            deselectSelection.select(proxyIdx, proxyIdx);
        }

        if (deselectSelection.size() > 0)
        {
            selectionModel()->select(deselectSelection, QItemSelectionModel::Deselect | QItemSelectionModel::Rows);
        }
    }

    bool mTreeView::isItemSelect(MechPreData::mTreeItem* item)
    {
        QModelIndex idx = _treeModel->indexFromItem(item);
        QModelIndex proxyIdx = _treeProxyModel->mapFromSource(idx);
        return getSelectIndex().contains(proxyIdx);
    }

    void mTreeView::expandItem(MechPreData::mTreeItem* item)
    {
        QModelIndex idx = _treeModel->indexFromItem(item);
        QModelIndex proxyIdx = _treeProxyModel->mapFromSource(idx);

        if (proxyIdx.isValid())
        {
            expandItem(proxyIdx);
            this->scrollTo(proxyIdx, QAbstractItemView::PositionAtCenter);
        }
    }

    void mTreeView::expandItem(QModelIndex proxyIdx)
    {
        QModelIndex idx = proxyIdx.parent();
        if (idx.isValid())
        {
            expandItem(idx);
        }
        this->expand(proxyIdx);
    }

    QModelIndex mTreeView::toSourceIndex(const QModelIndex& idx) const
    {
        if (!idx.isValid()) return QModelIndex();
        if (idx.model() == _treeModel) return idx;     //已是源模型索引（后处理树外部派发）
        return _treeProxyModel->mapToSource(idx);      //本视图代理索引
    }

    int mTreeView::getPhyIdByModelIndex(QModelIndex idx)
    {
        if (!idx.isValid()) return -1;
        return _treeModel->data(toSourceIndex(idx), Roles::PhyidRole).toInt();
    }

    int mTreeView::getPhyIdByItem(MechPreData::mTreeItem* item)
    {
        if (item == nullptr) return -1;
        return _treeModel->data(_treeModel->indexFromItem(item), Roles::PhyidRole).toInt();
    }

    int mTreeView::getModelIdByModelIndex(QModelIndex idx)
    {
        if (!idx.isValid()) return -1;
        return _treeModel->data(toSourceIndex(idx), Roles::ModelRole).toInt();
    }

    int mTreeView::getModelIdByItem(MechPreData::mTreeItem* item)
    {
        if (item == nullptr) return -1;
        return _treeModel->data(_treeModel->indexFromItem(item), Roles::ModelRole).toInt();
    }

    QString mTreeView::getTextByModelIndex(QModelIndex idx)
    {
        if (!idx.isValid()) return "";
        return _treeModel->data(toSourceIndex(idx), Qt::DisplayRole).toString();
    }

    QString mTreeView::getTextByItem(MechPreData::mTreeItem* item)
    {
        if (item == nullptr)  return "";
        return _treeModel->data(_treeModel->indexFromItem(item), Qt::DisplayRole).toString();
    }

    MxFunctions::BrowserTreeType mTreeView::getTreeTypeByModelIndex(QModelIndex idx)
    {
        if (!idx.isValid()) return ModelRootItem;
        return (BrowserTreeType)_treeModel->data(_treeProxyModel->mapToSource(idx), Roles::TypeRole).toInt();
    }

    MxFunctions::BrowserTreeType mTreeView::getTreeTypeByItem(MechPreData::mTreeItem* item)
    {
        if (item == nullptr)  return ModelRootItem;
        return (BrowserTreeType)_treeModel->data(_treeModel->indexFromItem(item), Roles::TypeRole).toInt();
    }

    MxFunctions::BrowserTreeStatus mTreeView::getStatusByModelIndex(QModelIndex idx)
    {
        if (!idx.isValid()) return Tree_Yes;
        return (BrowserTreeStatus)_treeModel->data(toSourceIndex(idx), Roles::StatusRole).toInt();
    }

    MxFunctions::BrowserTreeStatus mTreeView::getStatusByItem(MechPreData::mTreeItem* item)
    {
        if (item == nullptr) return Tree_Yes;
        return (BrowserTreeStatus)_treeModel->data(_treeModel->indexFromItem(item), Roles::StatusRole).toInt();
    }

    QString mTreeView::getIconStringByModelIndex(QModelIndex idx)
    {
        if (!idx.isValid()) return "";
        return _treeModel->data(toSourceIndex(idx), Roles::Icon2Role).toString();
    }

    QString mTreeView::getIconStringByItem(MechPreData::mTreeItem* item)
    {
        if (item == nullptr) return "";
        return _treeModel->data(_treeModel->indexFromItem(item), Roles::Icon2Role).toString();
    }

    bool mTreeView::getHiddenByModelIndex(QModelIndex idx)
    {
        if (!idx.isValid()) return false;
        return _treeModel->data(toSourceIndex(idx), Roles::HiddenRole).toBool();
    }

    bool mTreeView::getHiddenByItem(MechPreData::mTreeItem* item)
    {
        if (item == nullptr) return false;
        return _treeModel->data(_treeModel->indexFromItem(item), Roles::HiddenRole).toBool();
    }

    MechPreData::mTreeItem* mTreeView::getTreeItemByIndex(QModelIndex proxyIdx)
    {
        if (!proxyIdx.isValid()) return nullptr;
        return _treeModel->itemFromIndex(toSourceIndex(proxyIdx));
    }

    void mTreeView::setTreeItemStatus(MechPreData::mTreeItem* item, MxFunctions::BrowserTreeStatus stauts)
    {
        QModelIndex idx = _treeModel->indexFromItem(item);
        _treeModel->setData(idx, (int)stauts, Roles::StatusRole);
    }

    void mTreeView::setTreeItemPic(MechPreData::mTreeItem* item, QString picString)
    {
        QModelIndex idx = _treeModel->indexFromItem(item);
        _treeModel->setData(idx, picString, Roles::Icon2Role);
    }

    void mTreeView::setTreeItemText(MechPreData::mTreeItem* item, QString text)
    {
        QModelIndex idx = _treeModel->indexFromItem(item);
        _treeModel->setData(idx, text, Qt::DisplayRole);
    }

    void mTreeView::setTreeItemHidden(MechPreData::mTreeItem* item, bool hidden)
    {
        QModelIndex idx = _treeModel->indexFromItem(item);
        _treeModel->setData(idx, hidden, Roles::HiddenRole);
    }

    void mTreeView::removeProxyIndexs(QModelIndexList proxyIndexs)
    {
        if (proxyIndexs.isEmpty()) return;

        QModelIndex index;
        QModelIndexList modelIndexs;
        for (int i = 0; i < proxyIndexs.size(); i++)
        {
            index = toSourceIndex(proxyIndexs[i]);
            modelIndexs.push_back(index);
        }

        disconnect(selectionModel(), &QItemSelectionModel::selectionChanged, this, &mTreeView::slot_itemSelectionChanged);
        _treeModel->removeIndexs(modelIndexs);
        connect(selectionModel(), &QItemSelectionModel::selectionChanged, this, &mTreeView::slot_itemSelectionChanged);

    }

    void mTreeView::removeTreeItem(mTreeItem* item)
    {
        disconnect(selectionModel(), &QItemSelectionModel::selectionChanged, this, &mTreeView::slot_itemSelectionChanged);
        _treeModel->removeTreeItem(item);
        connect(selectionModel(), &QItemSelectionModel::selectionChanged, this, &mTreeView::slot_itemSelectionChanged);
    }

    void mTreeView::removeTreeChildrenItem(mTreeItem* item)
    {
        disconnect(selectionModel(), &QItemSelectionModel::selectionChanged, this, &mTreeView::slot_itemSelectionChanged);
        _treeModel->removeTreeChildrenItem(item);
        connect(selectionModel(), &QItemSelectionModel::selectionChanged, this, &mTreeView::slot_itemSelectionChanged);
    }

    void mTreeView::removeModelRootItem(int modelDataID)
    {
        //前处理模型根存在于本树（前处理模型实例）；后处理模型根在后处理树的独立模型中，
        //经总线请求后处理树移除（隔离约束：本树不得直接操作后处理树模型）
        mItemKey key;
        key._modelID = modelDataID;
        key._treeType = ModelRootItem;
        if (mTreeItem* rootItem = _treeModel->treeItemFromKey(key))
        {
            removeTreeItem(rootItem);
        }
        for (auto* contributor : MechCommon::preTreeContributors())
        {
            if (contributor)
                contributor->onModelRemoved(modelDataID);
        }
        //后处理模型在前处理树也有同名根（slot_updateModelTree 按当前模型无条件
        //AddModelTree 建过），移除后不得提前返回：仍须通知后处理树移除其后处理根，
        //否则二次导入会话（清空重建）时旧后处理根残留，与新根并列成双根
        if (VMManager->isPostModel(modelDataID))
        {
            emit mMechGlobalSignals::getInstance()->removePostModelTreeSig(modelDataID);
        }
    }

    int mTreeView::getChildrenSize(QModelIndex idx)
    {
        if (!idx.isValid()) return 0;
        return _treeModel->rowCount(toSourceIndex(idx));
    }

    QItemSelectionModel::SelectionFlags mTreeView::selectionCommand(const QModelIndex& index, const QEvent* event) const
    {
        auto flags = QTreeView::selectionCommand(index, event);
        if (!event || !index.isValid()) return flags;

        if (event->type() != QEvent::MouseButtonPress &&
            event->type() != QEvent::MouseButtonDblClick &&
            event->type() != QEvent::MouseButtonRelease &&
            event->type() != QEvent::MouseMove)
            return flags;

        const auto* me = static_cast<const QMouseEvent*>(event);
        if (me->button() != Qt::LeftButton && me->button() != Qt::RightButton && me->button() != Qt::NoButton)
            return flags;

        const QPoint vpPos = me->pos();

        // 1) 点箭头：放行（叶子节点时 branchHitRect() 应返回空矩形）
        const QRect br = branchHitRect(index);
        if (br.isValid() && br.contains(vpPos))
            return flags;

        // 2) 只允许点到 delegate 内容区域才选中
        QStyleOptionViewItem opt = viewOptions();
        opt.rect = visualRect(index);
        if (!opt.rect.contains(vpPos))
            return QItemSelectionModel::NoUpdate;

        const auto* del = qobject_cast<const mTreeDelegate*>(itemDelegate(index));
        if (!del) del = qobject_cast<const mTreeDelegate*>(itemDelegate());
        if (!del) return flags; // 没有自定义delegate就退化为默认整行可选

        if (!del->hitTest(opt, index, vpPos))
            return QItemSelectionModel::NoUpdate;

        if (me->button() == Qt::LeftButton &&
            (me->modifiers() & Qt::ControlModifier))
        {
            return QItemSelectionModel::Toggle | QItemSelectionModel::Rows;
        }
        else if (me->button() == Qt::LeftButton &&
            (me->modifiers() & Qt::ShiftModifier))
        {
            return QItemSelectionModel::SelectCurrent | QItemSelectionModel::Rows | QItemSelectionModel::Current;
        }
        else if (me->button() == Qt::RightButton)
        {
            MechCommon::mMechGlobalSignals::getInstance()->_isTreeRight = true;
            if (selectionModel()->isSelected(index))
            {
                return QItemSelectionModel::NoUpdate;
            }
        }

        return flags;
    }

    void mTreeView::mousePressEvent(QMouseEvent* event)
    {
        // 部件子节点：点击几何/网格图标直接切换显隐，不触发选中
        if (event->type() == QEvent::MouseButtonPress && event->button() == Qt::LeftButton)
        {
            QModelIndex index = indexAt(event->pos());
            if (index.isValid() && getTreeTypeByModelIndex(index) == ModelChildItem)
            {
                auto* del = qobject_cast<mTreeDelegate*>(itemDelegate(index));
                if (!del) del = qobject_cast<mTreeDelegate*>(itemDelegate());
                if (del)
                {
                    QStyleOptionViewItem opt = viewOptions();
                    opt.rect = visualRect(index);
                    const auto area = del->hitTestArea(opt, index, event->pos());
                    if (area == mTreeDelegate::HitArea::IconGeo || area == mTreeDelegate::HitArea::IconMesh)
                    {
                        togglePartDisplayByIcon(index, area == mTreeDelegate::HitArea::IconGeo);
                        return;
                    }
                }
            }
        }
        QTreeView::mousePressEvent(event);
    }

    void mTreeView::mouseDoubleClickEvent(QMouseEvent* event)
    {
        if (event && event->button() == Qt::LeftButton && getCVM && getCVM->getModelData())
        {
            const QModelIndex proxyIdx = indexAt(event->pos());
            if (proxyIdx.isValid())
            {
                const int rawType = static_cast<int>(getTreeTypeByModelIndex(proxyIdx));
                const int phyID = getPhyIdByModelIndex(proxyIdx);
                const int curModelID = getCVM->getModelData()->getModelDataID();
                for (auto* contributor : MechCommon::preTreeContributors())
                {
                    if (contributor && contributor->isCustomTreeType(rawType))
                    {
                        if (contributor->handleDoubleClick(this, _treeModel, curModelID, rawType, phyID))
                        {
                            event->accept();
                            return;
                        }
                    }
                }
            }
        }
        QTreeView::mouseDoubleClickEvent(event);
    }

    void mTreeView::leaveEvent(QEvent* event)
    {
        viewport()->unsetCursor();
        QTreeView::leaveEvent(event);
    }

    void mTreeView::updatePartDisplayIcon(int modelID, const std::set<int>& partIDs)
    {
        for (int partID : partIDs)
        {
            mTreeItem* item = _treeModel->getChildrenItem(ModelChildItem, partID, -1, modelID);
            if (item == nullptr) continue;
            QModelIndex idx = _treeModel->indexFromItem(item);
            QModelIndex proxyIdx = _treeProxyModel->mapFromSource(idx);
            if (proxyIdx.isValid())
                viewport()->update(visualRect(proxyIdx)); // 仅重绘该节点行
        }
    }

    void mTreeView::togglePartDisplayByIcon(const QModelIndex& clickedProxyIdx, bool isGeoIcon)
    {
        if (getCVM == nullptr || getCVM->getModelData() == nullptr) return;

        // 点击节点属于其他模型时，先切换到该模型（与普通点击节点的行为一致）
        if (getModelIdByModelIndex(clickedProxyIdx) != getCVM->getModelData()->getModelDataID())
        {
            updateModelView(clickedProxyIdx);
            if (getCVM == nullptr || getCVM->getModelData() == nullptr) return;
        }

        // 收集目标部件：点击项在选中集合内则对所有选中的部件子节点生效，否则仅点击项
        std::set<int> partIDs;
        bool inSelection = false;
        QModelIndexList selIdxs = getSelectIndex();
        for (auto& idx : selIdxs)
        {
            if (idx == clickedProxyIdx) { inSelection = true; break; }
        }
        if (inSelection)
        {
            for (auto& idx : selIdxs)
            {
                if (getTreeTypeByModelIndex(idx) == ModelChildItem)
                    partIDs.insert(getPhyIdByModelIndex(idx));
            }
        }
        else
        {
            partIDs.insert(getPhyIdByModelIndex(clickedProxyIdx));
        }
        if (partIDs.empty()) return;

        mMeshData* meshData = getCVM->getModelData()->getMeshData();
        if (meshData == nullptr) return;

        // 目标部件全部可见则统一隐藏，任一隐藏则统一显示
        bool allVisible = true;
        for (int partID : partIDs)
        {
            bool hidden = isGeoIcon ? meshData->getGeoPartMask(partID) : meshData->getMeshPartMask(partID);
            if (hidden) { allVisible = false; break; }
        }
        const bool toHide = allVisible;

        for (int partID : partIDs)
        {
            if (isGeoIcon) meshData->setGeoPartMask(partID, toHide);
            else meshData->setMeshPartMask(partID, toHide);
        }

        const mxr::ModelOperateEnum operateType = toHide ? mxr::HideOnePart : mxr::ShowOnePart;
        if (isGeoIcon)
            getCVM->updateAllGeoModelOperate(operateType, partIDs);
        else
            getCVM->updateAllMeshModelOperate(operateType);

        if (toHide)
        {
            // 仅移除被隐藏部件的选中/包围盒，保留其他仍可见部件的高亮（含3D视图中的拾取）
            std::vector<int> partIDsVec(partIDs.begin(), partIDs.end());
            MechPreData::reducePreWidgetSelectPartID(getCVM->getPreRenderWidget(), partIDsVec);
            UpdatePreWidgetHighlight(getCVM->getPreRenderWidget());
            getCVM->updateRender();
        }
        else
        {
            hightPart();
        }

        updatePartDisplayIcon(getCVM->getModelData()->getModelDataID(), partIDs);
    }

    void mTreeView::slot_deleteGeoTree(std::set<int> partIds)
    {
        int modelId = getCVM->getModelData()->getModelDataID();
        getCVM->getModelData()->getGeoManager()->deleteGeoDataModelSet(partIds);
        getCVM->getModelData()->getMeshData()->deleteGeoPart(partIds);
        MxFunctions::mGlobalSignals::getInstance()->deletePartSig(partIds);

        for (int id : partIds)
        {
            auto item = _treeModel->getChildrenItem(ModelChildItem, id, -1, modelId);
            if (item)
            {
                _treeModel->removeTreeItem(item);
            }
        }
    }
}

