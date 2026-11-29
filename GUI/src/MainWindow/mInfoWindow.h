#pragma once

//解决中文乱码
#pragma execution_character_set("utf-8")
#include "mmainwindow_global.h"
#include "mPanelHostProvider.h"	//IPanelHost接口：PostWindow侧经provider调度面板

#include "mDockBase.h"
#include <QFrame>
#include <QSize>

#include <QTabWidget>
#include <QVBoxLayout>
#include <QPushButton>
#include <QToolButton>
#include <QTableWidget>
#include <QScrollArea>
#include <QPropertyAnimation>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QToolButton>
#include <QPushButton>
#include <QLabel>
#include <QListWidget>
#include <memory>
#include <QListWidgetItem>
#include <QScrollBar>

#include "mMaterialBase.h"
#include "mGeoPanelBase.h"


namespace MechMainWindow
{
	class mContactPairPanel;
	class mSectionShapePanel;
	class mFunctionPanel;
	class FoldTable;
	class mCasePanel;
	class mCaseSettingPanel;
	class mSetPanel;
	class mConnectorPannel;
	class mPropertyPanel;
	class mElementPanel;
	class mPropertyCheckPanel;
	class mCoordinatePanel;
	class mContactPanel;
	class mGlobalDimPanel;
	class mLocalSizePanel;
	class mCreatePointPanel;
	class mMeshEditPanel;
	class mCreateMeshPanel;
	class mCreateMetaMeshPanel;
	class mExtractSurfacePanel;
	class mRotateMeshPanel;
	class mMeshPanel;
	class mTranslationPanel;
	class mRotationPanel;
	class mStretchPanel;
	class mZoomPanel;
	class mMovePointPanel;
	class mChangeOrderPanel;
    class mDeleteMeshPanel;
	class mPostCompVideoPanel;   //【集成回补】dev 后处理面板前向声明（成员声明消费）
	class mSharedNodePanel;
	class mFreeEdgePanel;
	class mTEdgePanel;
	class mMeshIntersectPanel;
	class mMeshOverlapPanel;
	class mMeshInterferePanel;
	class mMeshStatisticsPanel;
	class mMirroringPanel;
	class mMatrixPanel;
	class mSmoothPanel;
	class mRemeshingPanel;
	class mSTLRemeshPanel;
	class mMeshNormalPanel;
	class mMoveMeshPanel;
	class mRenumberPanel;
	class mQualityPanel;
	class mCustomEncryptionPanel;
	class mAutoAdaptPanel;
	class mLineMeshPanel;
	class mEdgeSuppressPanel;
	class mFaceMeshPanel;
	class mSolidMeshPanel;
	class mMaterialPanel;
	class mWorkingConditionPanel;
	class mMaterialPropBase;
	class mGeoFeaturePanel;
	class mGeoTransformPanel;
	class mGeoBoolOperationPanel;
	class mGeoEditPanel;
	class mGeoRepairPanel;
	class mGeoSolidifyPanel;
	class mGeoRemovalPanel;
	class mGeoDirectModelingPanel;
	class mGeoInfoPanel;
	class mGeoSharedTopologyPanel;
	class mGeoExtractPanel;
	class mWorkingDirPanel;
    class mModelTreeManager;
	class MMAINWINDOW_EXPORT mInfoWindow : public QWidget, public MechCommon::IPanelHost
	{
		Q_OBJECT
	//signals:
	//	void setBtnEnabled();
	public:

		/*
		* 获取单例指针
		*/
		static mInfoWindow* getInstance();

        /*
        * 获取几何信息面板
        */
        mGeoInfoPanel* getGeoInfoPanel();

        /*
        * 获取几何编辑面板（不触发懒创建，未创建返回空）
        */
        mGeoEditPanel* getGeoEditPanel();

        /*
        * 显示外部创建的面板(如三点确定草图平面面板)
        */
        void showCustomPanel(QWidget* panel);

        //宿主底色 surface 随主题（原为级联全部子孙的写死白色；现只命中自身，
        //刷新由主窗注册的 dock applier 驱动）
        void applyHostTheme();

		void connectEnable(QToolButton* btn, QToolButton* btn1);

		/*
		* 析构函数
		*/
		~mInfoWindow();

		/***************************************************************************************后处理***********************************************************************************/


		/*
		* 结果页创建族（曲线/word导出/功能阵列/对比视频）已迁 PostWindow::mPostInfoHub，
		* 调用方为 mPostTreeView::slot_createXXX
		*/

		/*
		* 曲线模块：按节点id在参数栏切换属性页（曲线树选中节点时调用）
		*/
		void editCurveNode(int nodeId);

		/*
		* 切换显示曲线/导出Word面板：已迁PostWindow::mPostInfoHub
		*（调用方mPostBrowserWindow直接调hub）
		*/


		//曲线-更新显示曲线/显示曲线表格：接收端已随曲线面板迁PostWindow（mPostBrowserWindow）

		/*
		* 取消编辑窗口(包括设置空窗口，取消编辑子窗口)
		*/
        void unEditInfoWindow(bool clearPicked);//无参调用走IPanelHost::unEditInfoWindow()（默认true）

        /*
        * IPanelHost 接口实现：PostWindow::mPostInfoHub 经 MechCommon::panelHostRef() 调用
        */
        virtual void unEditInfoWindow() override { unEditInfoWindow(true); }
        virtual void setMainWidget(QWidget* w) override;
        virtual QWidget* mainWidget() const override { return currentMainWidget(); }
        virtual void activatePanelDock() override;

        /*
        * 参数栏当前主部件（无内容返回 nullptr）：图表卡片激活补齐路径据此判断
        * 参数栏是否已显示目标曲线属性页，避免无谓的卸载/重挂（会打断控件编辑态）
        */
        QWidget* currentMainWidget() const;

		/***************************************************************************************几何模块***********************************************************************************/
		
		/*
		* 新建信息窗口
		*/
		void createGeoInfo(const BrowserTreeType type, const std::vector<int> ids);

		/*
		* 更新信息窗口
		*/
		void updateGeoInfo(const std::vector<int> ids);

        /*
        * 取消编辑信息窗口
        */
		void uneditGeoInfo();

		
		/*
		* 新建特征窗口
		*/
		void createGeoFeature(const GeoOperationType type);

		/*
		* 新建变换窗口
		*/
		void createGeoTransform(const GeoOperationType type);

		/*
		* 新建布尔窗口
		*/
		void createGeoBool(const GeoOperationType type);

		/*
		* 新建编辑窗口
		*/
		void createGeoEdit(const GeoOperationType type);

        /*
        * 新建修复窗口
        */
        void createGeoRepair(const GeoOperationType type);

        /*
        * 新建共享拓扑
        */
        void createGeoSharedTopology(const GeoOperationType type);

        /*
        * 新建几何实体化
        */
        void createGeoSolidify(const GeoOperationType type);

		/*
		* 新建消除窗口
		*/
		void createGeoRemoval(const GeoOperationType type);

		/*
		* 几何-直接建模
		*/
		void createGeoDirectModeling(const GeoOperationType type);

		/*
		* 退出直接建模会话（ESC 清拾取等外部入口；面板未创建时为空操作）
		*/
		void exitGeoDirectModeling();

		/*
		* 新建提取窗口
		*/
		void createGeoExtract(const GeoOperationType type);
		/*
		* 取消几何窗口编辑
		*/
		void uneditGeometry();

		/***************************************************************************************网格模块***********************************************************************************/
		/*
		* 创建全局尺寸节点
		*/
		void createGlobalDimensions();


		/*
		* 编辑网格:全局尺寸
		*/
		void editGlobalDim(int meshId);


		/*
		* 编辑网格:体、面、线网格、、、局部尺寸
		*/
		void editMeshPanel(int meshId);

        /*
        * 编辑网格操作
        */
        void editOptMeshPanel(int meshId);

		/*
		* 创建多选网格子节点面板
		*/
		void createMeshPanelMultiSelect(const std::vector<int> ids);

		/*
		* 创建网格节点
		*/
		void createMeshPanel(int type);

        /*
        * 创建网格操作节点
        */
		void createMeshOptPanel(int type);

		/*
		* 根据partId生成网格
		*/
		void createMeshByPartId(std::vector<int> partIds);

		/*
		* 一键生成网格
		*/
		void createMeshAuto();

		/*
		* 一键删除网格
		*/
		void deleteMeshAuto();

		/*
		* 根据网格设置生成
		*/
		void createMeshBySetting();

		/*
		* 生成网格
		*/
		void createMesh(int id);

		/*
		* 生成网格全局尺寸
		*/
		void createMesh1();

		/*
		* 生成网格自适应剖分
		*/
		void createMeshAutoAdapt();

		/*
		* 生成网格自定义加密
		*/
		void createMeshCustomEncryption();

        /*
        * 生成网格局部尺寸
        */
  void createMeshLocalSize(int id);
  /*
  * 执行边抑制/取消抑制
  */
  void createMeshEdgeSuppress(int id, bool isSuppress);

  /*
  * 复制作用对象
  */
  void copyMeshChild();

		/*
		* 获取当前网格面板
		*/
		mMeshPanel* getMeshPanel() { return _meshPanel.get(); }

		//删除包围盒
		void boxDelete();

		//隐藏包围盒
		void boxHide();

		//预览包围盒
		void boxPreview();

        //局部尺寸预览
		void localSizePreview();

		//显示包围盒
		void boxShow();

		/*
		* 取消网格窗口编辑
		*/
		void unEditMeshPanel();

		/*************************************************************************工作目录***********************************************************************************/
		void createWorkingDir();

		/*************************************************************************单位制***********************************************************************************/
		/*
		* 更新所有面板单位
		*/
		void updateAllPanelUnits();

		QHash<int, int> BinaryToDecima = 
		{
			{14,0},{8,1},{4,2},{2,3},{1,4}, { 32,5 },{64,6},{128,7},{256,8},{528,9}
		};
		int _pickFilter=0;
		QList<QAction*>* _actions;
		QToolButton* createBtn;
		QToolButton* deleteBtn;
		QMenu* meshMenu;
		bool isMeshing=false;
	private:
		/*
		* 默认构造函数
		*/
		mInfoWindow(QWidget* parent = 0);

		void hideAll();

	public:
		/*
		* 设置主窗口（内容部件）。PostWindow::mPostInfoHub调度后处理面板经此显示，
		* 故public（原为private，仅本类与友元使用）
		*/

	private:
		/*
		* 面板懒加载：首次使用时才创建，避免启动阶段集中构造全部面板拖慢启动速度。
		* 使用方式：ensurePanel(_xxxPanel)->method(); 或 ensurePanel(_xxxPanel).get()
		*
		* 所有权归 Qt 父对象：setMainWidget 会把面板 setParent 到本容器，关窗时 Qt
		* 按对象指针 delete 面板。若用 make_shared，对象嵌在控制块内（偏移16字节），
		* Qt 释放的是块内偏移指针 → 调试堆断言崩溃，故必须裸 new 配空删除器。
		*/
		template<typename PanelT>
		std::shared_ptr<PanelT>& ensurePanel(std::shared_ptr<PanelT>& panel)
		{
			if (!panel)
				panel = std::shared_ptr<PanelT>(new PanelT, [](PanelT*) {});
			return panel;
		}


	private slots:
		//切换语言
		void slot_changeLanguage(int language);
	private:
		//模型树
		mModelTreeManager* _modelTreeManager;
		//单例指针
		static mInfoWindow* _instance;

		QWidget* m_info;

		//QScrollArea* _scrollArea = nullptr;

		// 垂直主布局
		QVBoxLayout* _mainLayout = nullptr;

		//
		QVBoxLayout* mainLay = nullptr;


		//三维结果表

		//网格 全局尺寸
		std::shared_ptr<mGlobalDimPanel> _globalDimPanel;

		//网格 体、面、线
		std::shared_ptr<mMeshPanel> _meshPanel;
		std::shared_ptr<mSolidMeshPanel> _mSolidMeshPanel;
		std::shared_ptr<mFaceMeshPanel> _mFaceMeshPanel;
		std::shared_ptr<mLineMeshPanel> _mLineMeshPanel;
		std::shared_ptr<mEdgeSuppressPanel> _mEdgeSuppressPanel;
		std::shared_ptr<mAutoAdaptPanel> _mAutoAdaptPanel;
		std::shared_ptr<mCustomEncryptionPanel> _mCustomEncryptionPanel;
		std::shared_ptr<mLocalSizePanel> _mLocalSizePanel;
		std::shared_ptr<mCreatePointPanel> _mCreatePointPanel;
		std::shared_ptr<mMeshEditPanel> _mMeshEditPanel;
		std::shared_ptr<mCreateMeshPanel> _mCreateMeshPanel;
		std::shared_ptr<mCreateMetaMeshPanel> _mCreateMetaMeshPanel;
		std::shared_ptr<mExtractSurfacePanel> _mExtractSurfacePanel;
		std::shared_ptr<mRotateMeshPanel> _mRotateMeshPanel;
		std::shared_ptr<mTranslationPanel> _mTranslationPanel;
		std::shared_ptr<mRotationPanel> _mRotationPanel;
		std::shared_ptr<mStretchPanel> _mStretchPanel;
		std::shared_ptr<mZoomPanel> _mZoomPanel;
		std::shared_ptr<mMovePointPanel> _mMovePointPanel;
		std::shared_ptr<mChangeOrderPanel> _mChangeOrderPanel;
        std::shared_ptr<mDeleteMeshPanel> _mDeleteMeshPanel;
		std::shared_ptr<mSharedNodePanel> _mSharedNodePanel;
		std::shared_ptr<mFreeEdgePanel> _mFreeEdgePanel;
		std::shared_ptr<mTEdgePanel> _mTEdgePanel;
		std::shared_ptr<mMeshIntersectPanel> _mMeshIntersectPanel;
		std::shared_ptr<mMeshOverlapPanel> _mMeshOverlapPanel;
		std::shared_ptr<mMeshInterferePanel> _mMeshInterferePanel;
		std::shared_ptr<mMeshStatisticsPanel> _mMeshStatisticsPanel;
		std::shared_ptr<mQualityPanel> _mQualityPanel;
		std::shared_ptr<mMirroringPanel> _mMirroringPanel;
		std::shared_ptr<mMatrixPanel> _mMatrixPanel;
		std::shared_ptr<mSmoothPanel> _mSmoothPanel;
		std::shared_ptr<mRemeshingPanel> _mRemeshingPanel;
		std::shared_ptr<mSTLRemeshPanel> _mSTLRemeshPanel;
		std::shared_ptr<mRenumberPanel> _mRenumberPanel;
		std::shared_ptr<mMeshNormalPanel> _mMeshNormalPanel;
		std::shared_ptr<mMoveMeshPanel> _mMoveMeshPanel;


		//特征模块表
		std::shared_ptr<mGeoFeaturePanel> _geoFeaturePanel;

		//变换模块表
		std::shared_ptr<mGeoTransformPanel> _geoTransformPanel;

		//布尔运算模块表
		std::shared_ptr<mGeoBoolOperationPanel> _geoBoolPanel;

		//几何编辑
		std::shared_ptr<mGeoEditPanel> _geoEditPanel;

        //几何编辑
        std::shared_ptr<mGeoRepairPanel> _geoRepairPanel;

        //共享拓扑
        std::shared_ptr<mGeoSharedTopologyPanel> _geoSharedTopologyPanel;

        //几何实体化
        std::shared_ptr<mGeoSolidifyPanel> _geoSolidifyPanel;

		//几何消除
		std::shared_ptr<mGeoRemovalPanel> _geoRemovalPanel;

		//直接建模
		std::shared_ptr<mGeoDirectModelingPanel> _geoDirectModelingPanel;

		//几何提取
		std::shared_ptr<mGeoExtractPanel> _geoExtractPanel;

		//信息模块表
		std::shared_ptr<mGeoInfoPanel> _geoInfoPanel;

		//动画表

		//生成动画表

		//动画自定义截图

		//动画自定义视频

		//云图高级查询 

		//工作目录
		std::shared_ptr<mWorkingDirPanel> _WorkingDirPanel;

		//后处理线性叠加

		//后处理标量运算

		//后处理切面图

        //后处理等值面图

        //后处理矢量图

        //后处理流线图

        //后处理集合

        //后处理标注

        //后处理对比视频
        std::shared_ptr<mPostCompVideoPanel>     _postCompVideoPanel;

        //后处理爆炸视图

        //后处理测量工具

        //后处理路径结果显示

		//后处理路径

		//后处理二维线

        //后处理箭头

        //后处理文本

        //后处理log

        //后处理模态贡献量

        //后处理面板贡献量

        //后处理传递路径贡献量

	public:
		QHash<MeshType, std::vector<int>> _eleTypeToeleId;
	};

	/*****************************************************请弃用*********************************************************************/
	/* ---------- 单个折叠表格控件 ---------- */
	class FoldTable : public QWidget
	{
		Q_OBJECT
	public:
		explicit FoldTable(const QString &title, QWidget *parent = nullptr);
		void addRow(const QString &name, const QString &value);
		void addRow(QWidget* widget);
		void updateTableHeight();

		// 标题按钮悬停/选中色随主题重发（原硬编码浅色，深色/护眼下不跟随）；
		// 构造与切主题共用同一条路径（mInfoWindow 的主题补发链统一调用）
		void applyTheme();

	public slots:
		void onFoldClicked(bool checked);
		QIcon getFoldIcon(bool open);   // 根据折叠状态返回箭头图标

	private:
		QPushButton *m_btn;
		QTableWidget *m_table;
	};
}
