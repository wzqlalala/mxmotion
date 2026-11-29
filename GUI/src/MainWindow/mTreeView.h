#pragma once
#pragma execution_character_set("utf-8")

#include "mmainwindow_global.h"
#include <QMouseEvent>
#include <QTreeView>
#include <QObject>
#include <QPainter>
#include <set>
#include <functional>
#include <QMenu>
#include <Qt>
#include <QMdiSubWindow>
#include "mModelEnum.h"
#include "mPhysicalFieldEnum.h"
#include "mModelStruct.h"

namespace MechPreData
{
    class mTreeModel;
    class mTreeProxyModel;
    class mViewportPrivate;
    struct mTreeItem;
};

namespace ModelData
{
    class mModelData;
};


namespace MechMainWindow
{
    class MMAINWINDOW_EXPORT mTreeView : public QTreeView {
        Q_OBJECT
    public:
        explicit mTreeView(QWidget* parent = nullptr);

        void connectSig();
        void disconnectSig();

        /*
        * 获取模型树名称
        */
        QString getModelBrowserTreeName();

        /*
        * 增加模型树
        */
        void addModelBrowserTree();

        /*
        * 移除指定模型的树根节点（删除模型时同步调用，清理其残留树节点）
        */
        void removeModelRootItem(int modelDataID);

        /*
        * 清空当前模型：数据/视口/模型树全部还原为按原名称新建的空模型状态
        *（打开工程文件前、右键"清空"共用；不含确认弹窗，由调用方决定是否询问）
        */
        void clearCurrentModelData();


        /*
        * 名称过滤
        */
        void nameFilterTree(const QString& filterStr);

        /*
        * 状态过滤
        */
        void statusFilterTree(MxFunctions::BrowserTreeStatus filterStatus);

        /*
        * 排序
        */
        void sortTree(int sortWay, Qt::SortOrder sortType);

        /*
        * 获取树数据模型（后处理树框架窗口共享同一份数据）
        */
        MechPreData::mTreeModel* getTreeModel() const { return _treeModel; }

        /*
        * 相同网格类型的交集，更新状态
        */
        void slot_updateMeshStatus();

        /*
        * 删除几何，更新网格子节点列表
        */
        void slot_updateMeshList(std::map<int, std::set<int>> map);

        /*
        * 设置是否草图模式
        */
        void setSketch(bool b) { isSketch = b; }

        /*
       * 退出草图模式时调用，删除空的草图组合体
       */
        void deleteSketchCompound();

        /*
        * 获取父节点key
        */
        mItemKey getParentKey(mItemKey childKey);

        /*
        * 更新指定部件子节点的几何/网格显隐图标，仅重绘对应的节点行（不做全量刷新）。
        * 上层在改变部件的几何/网格显隐后调用；modelID为部件所属模型，partIDs为部件ID集合
        */
        void updatePartDisplayIcon(int modelID, const std::set<int>& partIDs);

    private:
        QRect branchHitRect(const QModelIndex& index) const;

    protected:
        /*
        * 绘制分支区域：保留原生展开/折叠箭头，并叠加父节点连接子节点的层级虚线导引线
        */
        void drawBranches(QPainter* painter, const QRect& rect, const QModelIndex& index) const override;

        /*
        *初始化模型树
        */
        void initBrowserTree();

        /*
        * 初始化连接
        */
        void initConnect();

        /*
        * 高亮部件
        */
        void hightPart();

        /*
        * 符号显示
        */
        void setSymbolShow();

        /*
        * 符号删除
        */
        void deleteSymbol();

        /*
        * 全局坐标系创建
        */
        void createGlobalCoordinate();

        /*
        * 选中改变
        */
        void slot_itemSelectionChanged(const QItemSelection& selected, const QItemSelection& deselected);

        /*
        * 判断选中与模型是否一致，不一致更新模型
        */
        void updateModelView(QModelIndex proxyIndex);

        /*
        * 点击选中
        */
        void slot_singleClickItem(bool clearPicked = true);

        /*
        * 更新选中
        */
        void updateItemSelected();

        /*
        * 按当前激活视口刷新前处理树窗口：
        * 模型树仅显示当前模型的一棵，并通知布局管理器切换 视图树/前处理树/后处理树/NVH 窗口显隐
        */
        void updateTreeSectionsForViewport();

        /*
        * 新建模型树
        */
        void newModelBrowserTree();

        /*
        * 复制模型树
        */
        void copyModelBrowserTree();

        /*  
        * 注册命令行
        */
        void registCommond();

        /*********************************************************************************右键菜单*********************************************************************************/
        /*
        * 模型根节点右键
        */
        void createModelRootItem();

        /*
        * 几何结构右键
        */
        void createGeoItemMenu();

        /*
        * 几何结构子节点右键
        */
        void createGeoChildMenu();

        /*
        * 装配分组右键
        */
        void createAssemblyParentMenu();

        /*
        * 装配节点右键
        */
        void createAssemblyChildMenu();


       /*
        * 注释节点右键
        */
        void createNoteParentMenu();


        /*
        * 网格父节点右键
        */
        void createMeshPanelParentMenu();

        /*
        * 网格子节点右键
        */
        void createMeshPanelChildMenu();
        void createLocalSizePanelChildMenu();
        void createCustomEncryption();
        void createAutoAdapt();
        /*
        * 网格操作父节点右键
        */
        void createMeshOptPanelParentMenu();
        /*
        * 网格操作子节点右键
        */
        void createMeshOptPanelChildMenu();
        /*
        * 全局尺寸子节点右键
        */
        void createGlobalSimChildMenu();


    private slots:
        /*
        * 切换视口
        */
        void slot_subWindowActivated(int viewportID);

        /*
        * 视口/模型即将切换（切换前、旧模型仍为当前模型时触发）：
        * 跨模型切换按退出面板语义隐藏旧视口的符号显示
        */
        void slot_viewportModelAboutToChange(int newViewportID);

        /*
        * 右键
        */
        void slot_rightClickItem();

        /*
        * 重命名
        */
        void slot_menuChildRename();


        //隐藏包围盒
        void slot_menuBoxHide();

        //预览包围盒
        void slot_menuBoxPreview();

        //显示包围盒
        void slot_menuBoxShow();

        //局部尺寸预览
        void slot_menuLocalSizePreview();

        //删除包围盒
        void slot_menuBoxDelete();

        /*
        * 导入文件，更新模型树
        */
        void slot_updateModelTree();

        /*
        * 模型树状态更新
        */
        void slot_updateBrowserTreeStatus(MxFunctions::PhysicalFieldType phyType, QHash<int, MxFunctions::BrowserTreeStatus> phyData);


        /***********************************************************************************视图*******************************************************************************************/

        /*
        * 视图事件过滤器
        */
        void slot_signal_osgWidgetEvent(QEvent* event);

        /*
        * 视图事件-鼠标右键定时器
        */
        void longPressDetected();

        /*
        * 视图事件-鼠标右键按下
        */
        void osg_mousePressEvent(QMouseEvent* event);

        /*
        * 视图事件-鼠标右键释放
        */
        void osg_mouseReleaseEvent(QMouseEvent* event);

        /**********************************************************************************几何结构***********************************************************************************************/
        /*
        * 生成网格
        */
        void slot_menuCreateMesh();

        /*
        * 删除几何
        */
        void slot_menuDeleteGeo();

        /*
        * 删除其他几何
        */
        void slot_menuDeleteOtherGeo();

        /*
        * 删除网格
        */
        void slot_menuDeleteMesh();

        /*
        * 显示当前
        */
        void slot_menuShowCurrentPart();

        /*
        * 隐藏当前
        */
        void slot_menuHideCurrentPart();

        /*
        * 隐藏其他
        */
        void slot_menuHideOtherPart();

        /*
        * 显示全部
        */
        void slot_menuShowAllPart();

        /*
        * 隐藏全部
        */
        void slot_menuHideAllPart();

        /*
        * 显示模型树中部件
        */
        void slot_menuShowTreePart();

        /*
        * 反向显示
        */
        void slot_menuReverseShow();

        /*
        * 模型树部件 - 反向显示
        */
        void slot_menuTreePartReverseShow();

        /*
        * 基于可见部件过滤模型树
        */
        void slot_filterTreeByPartMask();

        /*
        * 导入几何文件
        */
        void slot_importGeoFile();

        /*
        * 导出几何文件 - 全部
        */
        void slot_exportGeoFileAll();

        /*
        * 导出几何文件 - 当前显示
        */
        void slot_exportGeoFileVisible();

        /*
        * 导出几何文件 - 选中部件
        */
        void slot_exportGeoFileSelected();

        /*
        * 映射到模型树部件
        */
        void slot_mapRelationTree();

        /*
        * 更新几何结构树
        */
        void slot_updatePartTree(bool isCreate, std::set<int> partID);
        void slot_updatePartTree_2(bool isCreate, std::set<int> partID);

        /*
        * 删除几何结构树
        */
        void slot_deletePartTree(std::set<int> partID);
        void slot_deletePartTree_2(std::set<int> partID);

        /************************************************************************************装配************************************************************************************************/

        /*
        * 更新装配树（装配分组整体重建填充：创建/重命名/删除/关系变化后触发）
        */
        void slot_updateAssemblyTree();

        /*
        * 高亮几何创建的实体
        */
        void slot_appendOneGeoModelRenderFinished();

        /*
        * 删除几何
        */
        void slot_deleteGeoTree(std::set<int> partIds);


        /************************************************************************************网格************************************************************************************************/

        /*
        * 更新网格(全局尺寸)树
        */
        void slot_updateGlobalDimTree(bool isCreate);
        /*
        * 更新网格(全局尺寸)树
        */
        void slot_updateLocalSizeTree(bool isCreate, int meshpanelID);

        /*
        * 更新网格(体、面、线网格)树
        */
        void slot_updateMeshTree(bool isCreate, int meshPanelID);

        /*
        * 更新网格操作树
        */
        void slot_updateMeshOptTree(bool isCreate, int meshPanelID);
        /*
        * 更新网格(体、面、线网格)树
        */
        void slot_updateMeshOperationTree(bool isCreate, int meshPanelID);
        /*
        * 删除网格子节点
        */
        void slot_menuMeshPanelChildDel();
        /*
        * 删除自定义加密子节点
        */
        void slot_menuCustomPanelChildDel();
        /*
        * 删除网格c操作子节点
        */
        void slot_menuMeshOptPanelChildDel();

        /*
        * 删除所有网格
        */
        void slot_menuMeshPanelDelete();
        /*
        * 删除所有网格操作
        */
        void slot_menuMeshOptPanelDelete();

        /*
        * 生成网格
        */
        void slot_createMeshByPartId(std::vector<int> partIds);
        /*
        * 生成网格
        */
        void slot_createMesh();
        /*
        * 一键生成
        */
        void slot_createMeshAuto();
        /*
        * 一键删除
        */
        void slot_deleteMeshAuto();
        /*
        * 根据网格设置生成
        */
        void slot_createMeshBySetting();
        /*
        * 生成网格全局尺寸
        */
        void slot_createMesh1();
        /*
       * 删除全局尺寸子节点
       */
        void slot_deleteGlobalMesh();
        /*
        * 生成网格自适应剖分
        */
        void slot_createMeshAutoAdapt();
        /*
        * 生成网格自定义加密
        */
        void slot_createMeshCustomEncryption();
        /*
        * 生成网格局部尺寸
        */
        void slot_createMeshLocalSize();
        /*
        * 执行边抑制
        */
        void slot_createMeshEdgeSuppress(bool isSuppress);

    private:
        ///////////////////////////////////////////封装接口，可直接使用，方便理解///////////////////////////////////////////////////////////////
        /*
        * 填充装配分组：顶层装配递归构建层级（含部件引用节点），自由部件按名称自然排序附底；
        * 同一装配/部件被多父引用时以 key._parentID 区分树实例
        */
        void fillAssemblyTree(ModelData::mModelData* modelData);
        //获取选中节点索引
        QModelIndexList getSelectIndex() { return selectionModel()->selectedRows(); }
        //源/代理自适应解析：本视图代理索引映射到源模型；已是源模型索引原样返回
        QModelIndex toSourceIndex(const QModelIndex& idx) const;
        mItemKey getItemKeyByIndex(const QModelIndex& proxyIdx);
        QList<mItemKey> getItemKeyByIndex(const QModelIndexList& proxyIdx);
        void deSelectItem(MechPreData::mTreeItem* item);
        void deSelectItem(QVector<MechPreData::mTreeItem*>& items);
        bool isItemSelect(MechPreData::mTreeItem* item);
    public:
        void expandItem(MechPreData::mTreeItem* item);
        void expandItem(QModelIndex proxyIdx);
        /*
        * 选中某一个节点
        */
        void selectedItem(MechPreData::mTreeItem* item);
        void selectedItem(QVector<MechPreData::mTreeItem*>& items);
        void selectedItem(QModelIndexList proxyIdx);

        void setTreeItemStatus(MechPreData::mTreeItem* item, MxFunctions::BrowserTreeStatus stauts);
        void setTreeItemPic(MechPreData::mTreeItem* item, QString picString);
        void setTreeItemText(MechPreData::mTreeItem* item, QString text);
        void setTreeItemHidden(MechPreData::mTreeItem* item, bool hidden);

        /*
        * 移除自身及其子节点（自动断开/重连 selectionChanged，安全移除节点）
        */
        void removeTreeItem(MechPreData::mTreeItem* item);
        void removeTreeChildrenItem(MechPreData::mTreeItem* item);

    private:
        /*
        * 通过索引获取数据-该索引为_treeProxyModel索引
        */
        int getPhyIdByModelIndex(QModelIndex proxyIdx);
        int getPhyIdByItem(MechPreData::mTreeItem* item);
        int getModelIdByModelIndex(QModelIndex proxyIdx);
        int getModelIdByItem(MechPreData::mTreeItem* item);
        QString getTextByModelIndex(QModelIndex proxyIdx);
        QString getTextByItem(MechPreData::mTreeItem* item);
        MxFunctions::BrowserTreeType getTreeTypeByModelIndex(QModelIndex proxyIdx);
        MxFunctions::BrowserTreeType getTreeTypeByItem(MechPreData::mTreeItem* item);
        MxFunctions::BrowserTreeStatus getStatusByModelIndex(QModelIndex proxyIdx);
        MxFunctions::BrowserTreeStatus getStatusByItem(MechPreData::mTreeItem* item);
        QString getIconStringByModelIndex(QModelIndex proxyIdx);
        QString getIconStringByItem(MechPreData::mTreeItem* item);
        bool getHiddenByModelIndex(QModelIndex proxyIdx);
        bool getHiddenByItem(MechPreData::mTreeItem* item);
        MechPreData::mTreeItem* getTreeItemByIndex(QModelIndex proxyIdx);

        //移除节点
        void removeProxyIndexs(QModelIndexList proxyIndexs);


        /*
        * 获取父节点的子节点个数
        */
        int getChildrenSize(QModelIndex idx);


    protected:
        QItemSelectionModel::SelectionFlags selectionCommand(
            const QModelIndex& index, const QEvent* event) const;

        /*
        * 部件子节点的几何/网格图标点击切换显隐（不改变选中状态）
        */
        void mousePressEvent(QMouseEvent* event) override;

        /*
        * 扩展模块自定义节点双击分发
        */
        void mouseDoubleClickEvent(QMouseEvent* event) override;

        /*
        * 离开视图时恢复默认光标
        */
        void leaveEvent(QEvent* event) override;

    private:
        /*
        * 点击部件子节点的几何/网格显隐图标：
        * 点击项在选中集合内时对所有选中的部件子节点生效，否则仅对点击项生效；
        * 目标部件全部可见则统一隐藏，任一隐藏则统一显示
        */
        void togglePartDisplayByIcon(const QModelIndex& clickedProxyIdx, bool isGeoIcon);

    private:
        QMenu* m_Menu = nullptr;


        //模型树数据
        MechPreData::mTreeModel* _treeModel;
        //模型数据与视图交互
        MechPreData::mTreeProxyModel* _treeProxyModel;

        QMetaObject::Connection m_viewportChangeConn;

        MechPreData::mViewportPrivate* m_viewportPrivate = nullptr;

        //是否在草图模式，草图模式下新建几何不设置选中item
        bool isSketch = false;

        //视图事件-鼠标右键定时器
        QTimer* m_osgPressTimer;
        bool m_isPressing = false;
    };


}


