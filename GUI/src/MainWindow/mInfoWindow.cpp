#include "mInfoWindow.h"
#include "mGlobalSignals.h"
#include "mWorkbenchExtensionProvider.h"
#include "UiPalette.h"
#include "mTitleBar.h"
#include "mDockLayoutManager.h"
#include "ThemeManager.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"

//曲线模块属性页注册表（editCurveNode 使用）
#include "CurvePages/mCurvePropPageManager.h"
using namespace PostCurve;

//曲线模块属性页注册表（editCurveNode 使用）
#include "CurvePages/mCurvePropPageManager.h"
using namespace PostCurve;

#include <QVBoxLayout>
#include <QPushButton>
#include <QCoreApplication>
#include <QTableWidget>
#include <QHeaderView>
#include <QScrollArea>
#include <QComboBox>
#include <QLineEdit>
#include <QCheckBox>
#include <QRadioButton>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QAbstractSpinBox>
#include <QPropertyAnimation>
#include <QTimer>
#include <QPointer>


#include "mGlobalDimPanel.h"


#include "mGeoFeaturePanel.h"
#include "mGeoTransformPanel.h"
#include "mGeoBoolOperationPanel.h"
#include "mGeoInfoPanel.h"
#include "mGeoEditPanel.h"
#include "mGeoRepairPanel.h"
#include "mGeoSharedTopologyPanel.h"
#include "mGeoSolidifyPanel.h"
#include "mGeoRemovalPanel.h"
#include "mGeoDirectModelingPanel.h"
#include "mGeoExtractPanel.h"
#include "mViewTreeFunction.h"


#include "mModelData.h"
#include "mCaseManager.h"
#include "mCaseBase.h"
#include "mWorkingDirPanel.h"


//#include "ControlPanel.h"
#include "mMeshPanel.h"
#include "mAutoAdaptPanel.h"
#include "mCustomEncryptionPanel.h"
#include "mEdgeSuppressPanel.h"
#include "mFaceMeshPanel.h"
#include "mLineMeshPanel.h"
#include "mLocalSizePanel.h"
#include "mMeshEditPanel.h"
#include "mCreateMeshPanel.h"
#include "mCreateMetaMeshPanel.h"
#include "mRotateMeshPanel.h"
#include "mExtractSurfacePanel.h"
#include "mSolidMeshPanel.h"
#include "mTranslationPanel.h"
#include "mRotationPanel.h"
#include "mStretchPanel.h"
#include "mMirroringPanel.h"
#include "mMatrixPanel.h"
#include "mZoomPanel.h"
#include "mChangeOrderPanel.h"
#include"mDeleteMeshPanel.h"
#include "mSharedNodePanel.h"

#include "mFreeEdgePanel.h"
#include "mTEdgePanel.h"
#include "mMeshIntersectPanel.h"
#include "mMeshOverlapPanel.h"
#include "mMeshInterferePanel.h"
#include "mMeshStatisticsPanel.h"
#include "mMoveMeshPanel.h"
#include "mQualityPanel.h"
#include "mSmoothPanel.h"
#include "mRemeshingPanel.h"
#include "mSTLRemeshPanel.h"
#include "mRenumberPanel.h"
#include "mMeshNormalPanel.h"
#include "mCreatePointPanel.h"

#include <mPBeam.h>
#include "mSectionShapeManager.h"
#include "mGeoSketchSignalManager.h"

using SectionShapeData::mSectionShapeManager;   // 放在 include 下面

#include "mMeshPanelManager.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mDataElement.h"
#include "mElementBase.h"
using namespace MxBeam;
using namespace SectionShapeData;
using namespace ElementData;
namespace MechMainWindow
{
	mInfoWindow* mInfoWindow::_instance = nullptr;
	mInfoWindow* mInfoWindow::getInstance()
	{

		if (_instance == nullptr)
		{
			_instance = new mInfoWindow;
			//_instance->setTitleBarWidget(new TitleBarWidget(_instance, "参数"));
			_instance->setObjectName("InfoDock");
			//_instance->setMinimumWidth(150);
		}
		return _instance;
	}

    mGeoInfoPanel* mInfoWindow::getGeoInfoPanel()
    {
        return ensurePanel(_geoInfoPanel).get();
    }

    mGeoEditPanel* mInfoWindow::getGeoEditPanel()
    {
        //只读访问不懒建：面板未创建时返回空，调用方自行判空
        return _geoEditPanel ? _geoEditPanel.get() : nullptr;
    }

	//宿主底色 surface：objectName 规则只命中自身。不能用 QWidget 类型选择器
	//级联子孙——那会把所有无背景规则的普通容器（含折叠内容层）刷成写死白色，
	//盖住主题底色；子孙无规则时自然透底，透出本层 surface
	void mInfoWindow::applyHostTheme()
	{
		if (objectName().isEmpty())
			setObjectName(QStringLiteral("mInfoWindowHost"));
		setStyleSheet(QStringLiteral("#%1{ background-color:%2; }")
			.arg(objectName(), MxFunctions::UiPalette::surfaceHex()));
	}

	void mInfoWindow::connectEnable(QToolButton* btn, QToolButton* btn1)
	{
		createBtn = btn;
		deleteBtn = btn1;
	}

	mInfoWindow::mInfoWindow(QWidget* parent) :QWidget(parent)
	{
        //注册参数面板宿主（PostWindow::mPostInfoHub经MechCommon::panelHostRef()取用）
        MechCommon::panelHostRef() = this;
		//设置允许的位置
		//this->setAllowedAreas(Qt::RightDockWidgetArea | Qt::LeftDockWidgetArea);
		applyHostTheme();

		//切主题/切档随 ThemeManager 的 dock 补发链重发：宿主底色 applyHostTheme
		//原本只在构造执行一次，运行期切主题会残留旧色；内部折叠表格（FoldTable）
		//标题按钮的悬停/选中色同理。QPointer 防悬挂（本类随主窗存活，正常只注册一次）
		QPointer<mInfoWindow> hostGuard(this);
		ThemeManager::addDockThemeExtraApplier([hostGuard]()
		{
			if (!hostGuard)
				return;
			hostGuard->applyHostTheme();
			const auto tables = hostGuard->findChildren<FoldTable*>();
			for (FoldTable* t : tables)
				t->applyTheme();
		});

		_mainLayout = new QVBoxLayout(this);
		_mainLayout->setContentsMargins(0, 0, 0, 0);
		//layout->addWidget(_scrollArea);
		//_scrollArea->setWidget(new QWidget());
		this->setLayout(_mainLayout);
		//this->setMainWidget(new QWidget);

		//切换界面语言
		connect(MxFunctions::mGlobalSignals::getInstance(), SIGNAL(updateTranslator(int)), this, SLOT(slot_changeLanguage(int)));
		_actions = new QList<QAction*>;
		connect(mGlobalSignals::getInstance(), &mGlobalSignals::assignElemnetTypeBymeshEdit, this, [=](QHash<MeshType, vector<int>> eleTypeToeleId) {
			_eleTypeToeleId = eleTypeToeleId;
			});

        //曲线页菜单动作（发送方为PostCurve模块的mCurveMenuContributor，经全局信号总线解耦）

	}

	void mInfoWindow::hideAll()
	{
	}

	QWidget* mInfoWindow::currentMainWidget() const
	{
		//setMainWidget 挂载时主部件总在第0项（其后仅跟一个弹簧项）
		QLayoutItem* item = (_mainLayout != nullptr && _mainLayout->count() > 0) ? _mainLayout->itemAt(0) : nullptr;
		return (item != nullptr) ? item->widget() : nullptr;
	}

	void mInfoWindow::setMainWidget(QWidget* w)
	{
		// 清空原有内容
		QLayoutItem* item;
		while ((item = _mainLayout->takeAt(0)) != nullptr)
		{
            if (item->widget())
            {
                //方案一
                item->widget()->hide();     // 这里必须加上隐藏，方便重写隐藏事件，用来替代没有的面板退出事件，方便信号断开
                item->widget()->setParent(nullptr);  // 移除旧 widget
            }
			delete item;
		}

		if (!w)
            return;

		// 设置 widget 的大小策略，确保充满整个布局
		w->setParent(this);  // 重要：父控件设为当前 mInfoWindow
		w->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
		w->show();

		// 添加到布局中
		_mainLayout->addWidget(w);
		_mainLayout->addSpacerItem(new QSpacerItem(10, 50, QSizePolicy::Minimum, QSizePolicy::Expanding));

		// 移除任何多余伸缩空间
		// _mainLayout->addStretch(0); // 不加伸缩，保证充满
		_mainLayout->setContentsMargins(0, 0, 0, 0);
		_mainLayout->setSpacing(0);

		// 更新布局
		this->updateGeometry();
		this->update();

        //方案二 强制立马刷新
        //{ QCoreApplication::processEvents(); }

        //方案三 "延迟刷新"
        //{
        //    if (m_refreshScheduled) return;
        //    m_refreshScheduled = true;

        //    QTimer::singleShot(0, infoWindow, [this] {
        //        m_refreshScheduled = false;
        //        infoWindow->setMainWidget(pageFor(tree->currentIndex()));
        //        });
        //}
	}

	void mInfoWindow::editCurveNode(int nodeId)
	{
		//关闭销毁阶段不再联动参数栏（激活 dock / 换主部件都是 widget 操作，
		//qApp 析构后执行会崩溃）
		if (QCoreApplication::closingDown())
			return;
		QWidget* page = mCurvePropPageManager::getInstance()->takeParamBarPage(nodeId);
		if (!page)
			return;
		mInfoWindow::getInstance()->unEditInfoWindow();
		mDockLayoutManager::getInstance()->activateDock("Info");
		//窄参数栏通用适配（mPostInfoHub::mountToHost / mPostMenuContributor::
		//mount3DToolPage 同款"只降不升"矩阵，另含数值框）：曲线节点绑定参数页
		//（坐标轴/曲线/注释等）经本链路换页、不经那两条挂载遍历，最小宽不降会
		//在窄面板下整行溢出裁切（R50 数值页同款口径延伸——数值框 spin/double
		//spin 的 minimumSizeHint 最大，是最窄面板下的主要溢出源）
		const auto effectiveMin = [](QWidget* w) { return qMax(w->minimumWidth(), w->minimumSizeHint().width()); };
		for (QComboBox* combo : page->findChildren<QComboBox*>())
			combo->setMinimumWidth(qMin(50, effectiveMin(combo)));
		for (QPushButton* btn : page->findChildren<QPushButton*>())
		{
			//mxBtnNoMinCap 标记钮豁免（R50）：自管最小宽的行钮（注释页七 token
			//钮/数值页导航钮等，自带 minimumWidth(1) 随面板压缩）——min(52,·)
			//下限会把七钮行回钉成 7×52+缝=400 直接溢出
			if (btn->property("mxBtnNoMinCap").toBool())
				continue;
			btn->setMinimumWidth(qMin(qMin(52, effectiveMin(btn)), btn->maximumWidth()));
		}
		for (QSpinBox* spin : page->findChildren<QSpinBox*>())
			spin->setMinimumWidth(qMin(50, effectiveMin(spin)));
		for (QDoubleSpinBox* dspin : page->findChildren<QDoubleSpinBox*>())
			dspin->setMinimumWidth(qMin(50, effectiveMin(dspin)));
		for (QLineEdit* edit : page->findChildren<QLineEdit*>())
		{
			QWidget* pw = edit->parentWidget();
			if (qobject_cast<QAbstractSpinBox*>(pw) != nullptr || qobject_cast<QComboBox*>(pw) != nullptr)
				continue;   //微调框/下拉内部输入框由父控件自管几何
			edit->setMinimumWidth(qMin(40, effectiveMin(edit)));
		}
		for (QCheckBox* check : page->findChildren<QCheckBox*>())
		{
			check->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
			check->setMinimumWidth(check->minimumSizeHint().width());
		}
		for (QRadioButton* radio : page->findChildren<QRadioButton*>())
		{
			radio->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
			radio->setMinimumWidth(radio->minimumSizeHint().width());
		}
		this->setMainWidget(page);
	}

	//显示外部创建的面板(如三点确定草图平面面板)
	void mInfoWindow::showCustomPanel(QWidget* panel)
	{
		if (panel == nullptr)
			return;

		unEditInfoWindow();
		mDockLayoutManager::getInstance()->activateDock("Info");
		setMainWidget(panel);
	}

	void mInfoWindow::activatePanelDock()
	{
		mDockLayoutManager::getInstance()->activateDock("Info");
	}

	void mInfoWindow::unEditInfoWindow(bool clearPicked)
	{
		this->setMainWidget(nullptr);
		uneditGeometry();
		unEditMeshPanel();
        //后处理面板复位执行体已迁PostWindow::mPostInfoHub，经总线解耦（直连同步）
        emit MechCommon::mMechGlobalSignals::getInstance()->requestUneditPostPanelsSig();
	    uneditGeoInfo();
	    MechCommon::notifyPanelUneditCallbacks(clearPicked);
	    if (getCVM && clearPicked)
		{
			getCVM->clearPick();
			if (getCVM->getPreRenderWidget())
			{
				getCVM->getPreRenderWidget()->getHighlightController()->clearTempHighlight();
				getCVM->getPreRenderWidget()->getHighlightController()->clearTempMeshHighlight();
				//getCVM->getPreRenderWidget()->getFontRender()->clearCommonFont();//不能删除全部字体显示，这是一个通用接口，应该在退出面板时清空自己的键
			}
		}
	}
	//几何-信息
	void mInfoWindow::createGeoInfo(const BrowserTreeType type, const std::vector<int> ids)
	{
		if (getCVM == nullptr)
		{
			return;
		}

		mDockLayoutManager::getInstance()->activateDock("Info");
		this->setMainWidget(ensurePanel(_geoInfoPanel).get());
		ensurePanel(_geoInfoPanel)->showPanel(type);
		ensurePanel(_geoInfoPanel)->getGeoInfoById(ids);
	}

	void mInfoWindow::updateGeoInfo(const std::vector<int> ids)
	{
		if (getCVM == nullptr)
		{
			return;
		}
		ensurePanel(_geoInfoPanel)->updateInfo(ids);
	}

    void mInfoWindow::uneditGeoInfo()
    {
        if (_geoInfoPanel)
        	_geoInfoPanel->disconnectUnitSystemResponse();
    }

	//几何-特征
	void mInfoWindow::createGeoFeature(const GeoOperationType type)
	{
		mDockLayoutManager::getInstance()->activateDock("Info");
		this->setMainWidget(ensurePanel(_geoFeaturePanel).get());
		ensurePanel(_geoFeaturePanel)->showFeatureFold(type);
		//进入面板后连接拾取、单位制等全局信号（uneditGeometry 统一断开）
		ensurePanel(_geoFeaturePanel)->connectGeoSignals();
	}

	void mInfoWindow::uneditGeometry()
	{
		//关闭屏幕绘制曲线
		if (_geoEditPanel)
			_geoEditPanel->closeDrawCurve();

        //清空按钮背景色
        mGeoSketchSignalManager::instance()->clearButtonSelection();

		//清空线上交点信息
		if (getCVM && getCVM->getPreRenderWidget())
		{
			auto vecSelInfos = getCVM->getPreRenderWidget()->getSelectionContainer()->getGeoSelectData()->getMoreSelectDataByType(SelectionInfoType::GeoEdge);
            auto vecSelInfosFace = getCVM->getPreRenderWidget()->getSelectionContainer()->getGeoSelectData()->getMoreSelectDataByType(SelectionInfoType::GeoFace);
            if (!vecSelInfos.empty())
            {
                getCVM->getPreRenderWidget()->getSelectionContainer()->getGeoSelectData()->UpdateMorePickData(SelectionOperate::CLEAR, SelectionInfoType::GeoEdge, vecSelInfos);
            }
            if (!vecSelInfosFace.empty())
            {
                getCVM->getPreRenderWidget()->getSelectionContainer()->getGeoSelectData()->UpdateMorePickData(SelectionOperate::CLEAR, SelectionInfoType::GeoFace, vecSelInfosFace);
            }
		}

		if (_geoEditPanel)
			_geoEditPanel->geoPickWidget->_featPick = None;
        if (_geoDirectModelingPanel)
        	_geoDirectModelingPanel->geoPickWidget->_featPick = None;

        //退出编辑时统一断开各几何功能面板的全部全局信号
        //（拾取、单位制、视口切换、后台任务等；进入面板由 createGeoXXX 调 connectGeoSignals 连接）
        if (_geoDirectModelingPanel)
            _geoDirectModelingPanel->disconnectGeoSignals();
        if (_geoEditPanel)
            _geoEditPanel->disconnectGeoSignals();
        if (_geoFeaturePanel)
            _geoFeaturePanel->disconnectGeoSignals();
        if (_geoExtractPanel)
            _geoExtractPanel->disconnectGeoSignals();
        if (_geoRemovalPanel)
            _geoRemovalPanel->disconnectGeoSignals();
        if (_geoTransformPanel)
            _geoTransformPanel->disconnectGeoSignals();
        if (_geoBoolPanel)
            _geoBoolPanel->disconnectGeoSignals();
        if (_geoRepairPanel)
            _geoRepairPanel->disconnectGeoSignals();
        if (_geoSharedTopologyPanel)
            _geoSharedTopologyPanel->disconnectGeoSignals();
        if (_geoSolidifyPanel)
            _geoSolidifyPanel->disconnectGeoSignals();
	}

	void mInfoWindow::unEditMeshPanel()
	{
		//关闭屏幕绘制曲线
		if (_meshPanel)
			_meshPanel->unEditMeshPanel();
        if (_mMeshEditPanel)
        	_mMeshEditPanel->clearCheck();
	}

	//几何-变换
	void mInfoWindow::createGeoTransform(const GeoOperationType type)
	{
		mDockLayoutManager::getInstance()->activateDock("Info");
		this->setMainWidget(ensurePanel(_geoTransformPanel).get());
		ensurePanel(_geoTransformPanel)->showFold(type);
		//进入面板后连接拾取、单位制等全局信号（uneditGeometry 统一断开）
		ensurePanel(_geoTransformPanel)->connectGeoSignals();
	}

	//几何-布尔
	void mInfoWindow::createGeoBool(const GeoOperationType type)
	{
		mDockLayoutManager::getInstance()->activateDock("Info");
		this->setMainWidget(ensurePanel(_geoBoolPanel).get());
		ensurePanel(_geoBoolPanel)->showFold(type);
		//进入面板后连接拾取等全局信号（uneditGeometry 统一断开）
		ensurePanel(_geoBoolPanel)->connectGeoSignals();
	}

	//几何-编辑
	void mInfoWindow::createGeoEdit(const GeoOperationType type)
	{
		mDockLayoutManager::getInstance()->activateDock("Info");
		this->setMainWidget(ensurePanel(_geoEditPanel).get());
		ensurePanel(_geoEditPanel)->showFold(type);
		//进入面板后连接拾取、单位制等全局信号（uneditGeometry 统一断开）
		ensurePanel(_geoEditPanel)->connectGeoSignals();
	}

    //几何-修复
    void mInfoWindow::createGeoRepair(const GeoOperationType type)
    {
        mDockLayoutManager::getInstance()->activateDock("Info");
        this->setMainWidget(ensurePanel(_geoRepairPanel).get());
        ensurePanel(_geoRepairPanel)->showFold(type);
        //进入面板后连接拾取等全局信号（uneditGeometry 统一断开）
        ensurePanel(_geoRepairPanel)->connectGeoSignals();
    }

	//几何-实体化
	void mInfoWindow::createGeoSolidify(const GeoOperationType type)
	{
		mDockLayoutManager::getInstance()->activateDock("Info");
		this->setMainWidget(ensurePanel(_geoSolidifyPanel).get());
		ensurePanel(_geoSolidifyPanel)->showFold(type);
		//进入面板后连接拾取、后台任务等全局信号（uneditGeometry 统一断开）
		ensurePanel(_geoSolidifyPanel)->connectGeoSignals();
	}

	//几何-共享拓扑
	void mInfoWindow::createGeoSharedTopology(const GeoOperationType type)
	{
		mDockLayoutManager::getInstance()->activateDock("Info");
		this->setMainWidget(ensurePanel(_geoSharedTopologyPanel).get());
		ensurePanel(_geoSharedTopologyPanel)->showFold(type);
		//进入面板后连接拾取、视口切换等全局信号（uneditGeometry 统一断开）
		ensurePanel(_geoSharedTopologyPanel)->connectGeoSignals();
	}

	//几何-去除
	void mInfoWindow::createGeoRemoval(const GeoOperationType type)
	{
		mDockLayoutManager::getInstance()->activateDock("Info");
		this->setMainWidget(ensurePanel(_geoRemovalPanel).get());
		ensurePanel(_geoRemovalPanel)->showFold(type);
		//进入面板后连接拾取、单位制等全局信号（uneditGeometry 统一断开）
		ensurePanel(_geoRemovalPanel)->connectGeoSignals();
	}

	//几何-直接建模
	void mInfoWindow::createGeoDirectModeling(const GeoOperationType type)
	{
		mDockLayoutManager::getInstance()->activateDock("Info");
		this->setMainWidget(ensurePanel(_geoDirectModelingPanel).get());
		ensurePanel(_geoDirectModelingPanel)->showFold(type);
		//进入面板后连接拾取、单位制、控制器等全局信号（uneditGeometry 统一断开）
		ensurePanel(_geoDirectModelingPanel)->connectGeoSignals();
	}

	//【直模退出机制】ESC 清拾取等外部入口的转发：面板未创建时为空操作；
	// 实际清理语义见 mGeoDirectModelingPanel::exitDirectModelingSession。
	void mInfoWindow::exitGeoDirectModeling()
	{
		if (_geoDirectModelingPanel)
			_geoDirectModelingPanel->exitDirectModelingSession();
	}

	//几何-提取
	void mInfoWindow::createGeoExtract(const GeoOperationType type)
	{
		mDockLayoutManager::getInstance()->activateDock("Info");
		this->setMainWidget(ensurePanel(_geoExtractPanel).get());
		ensurePanel(_geoExtractPanel)->showFold(type);
		//进入面板后连接拾取、单位制等全局信号（uneditGeometry 统一断开）
		ensurePanel(_geoExtractPanel)->connectGeoSignals();
	}


	void mInfoWindow::slot_changeLanguage(int language)
	{
		//if (language == 0)
		//{
		//	//设置Dock名称
		//	this->setDockWindowTitle(QString("参数"));
		//}
		//else if (language == 1)
		//{
		//	//设置Dock名称
		//	this->setDockWindowTitle(QString("Parameter"));
		//}
	}

	void mInfoWindow::editGlobalDim(int meshId)
	{
		mDockLayoutManager::getInstance()->activateDock("Info");

		this->setMainWidget(ensurePanel(_globalDimPanel).get());
		ensurePanel(_globalDimPanel)->editGlobalDimPanel(meshId);
	}

	void mInfoWindow::editMeshPanel(int meshId)
	{
		
		mDockLayoutManager::getInstance()->activateDock("Info");
		//_meshPanel = std::make_shared<mSolidMeshPanel>();
		MeshPanelData::mMeshPanelBase* _meshPanelData = getCVM->getModelData()->getManager<MeshPanelData::mMeshPanelManager>(Physical_MeshPanel).getMeshPanelData(meshId);
		int type = _meshPanelData->getMeshPanelType();
		switch (type) {
		case SolidMesh:
			_meshPanel = ensurePanel(_mSolidMeshPanel);
			MechCommon::mMechGlobalSignals::getInstance()->activePickSig(4);
		
			break;
		case FaceMesh:
			_meshPanel = ensurePanel(_mFaceMeshPanel);
			MechCommon::mMechGlobalSignals::getInstance()->activePickSig(3);
	
			break;
		case LineMesh:
			_meshPanel = ensurePanel(_mLineMeshPanel);
			MechCommon::mMechGlobalSignals::getInstance()->activePickSig(2);
			break;
		case AutoAdapt:
			_meshPanel = ensurePanel(_mAutoAdaptPanel);
			MechCommon::mMechGlobalSignals::getInstance()->activePickSig(3);
			break;
		case CustomEncryption:
			_meshPanel = ensurePanel(_mCustomEncryptionPanel);
			MechCommon::mMechGlobalSignals::getInstance()->activePickSig(4);
			break;
		case MeshPanelType::LocalSize:
			_meshPanel = ensurePanel(_mLocalSizePanel);
			MechCommon::mMechGlobalSignals::getInstance()->activePickSig(2);
			break;
		case EdgeSuppress:
			_meshPanel = ensurePanel(_mEdgeSuppressPanel);
			MechCommon::mMechGlobalSignals::getInstance()->activePickSig(2);
			break;
		default:
			break;
		}
		this->setMainWidget(_meshPanel.get());
		_meshPanel->editMeshPanel(meshId);
	}
    void mInfoWindow::editOptMeshPanel(int meshId) {
        mDockLayoutManager::getInstance()->activateDock("Info");
        //_meshPanel = std::make_shared<mSolidMeshPanel>();
        MeshPanelData::mMeshOptPanelBase* _meshOptPanelData = getCVM->getModelData()->getManager<MeshPanelData::mMeshOptPanelManager>(Physical_MeshOptPanel).getMeshPanelData(meshId);
        int type = _meshOptPanelData->getMeshPanelType();
        switch (type) {
        case MeshEdit:
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(6);
            _meshPanel = ensurePanel(_mMeshEditPanel);
            break;
        case CreatePoint:
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(5);
            _meshPanel = ensurePanel(_mCreatePointPanel);
            break;
        case CreateMesh:
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(5);
            _meshPanel = ensurePanel(_mCreateMeshPanel);
            break;
        case CreateMetaMesh:
            _meshPanel = ensurePanel(_mCreateMetaMeshPanel);
            break;
        case RotateMesh:
            _meshPanel = ensurePanel(_mRotateMeshPanel);
            break;
        case ExtractSurface:
            _meshPanel = ensurePanel(_mExtractSurfacePanel);
            break;
        case Translation:
            _meshPanel = ensurePanel(_mTranslationPanel);
            break;
        case Rotation:
            _meshPanel = ensurePanel(_mRotationPanel);
            break;
        case Mirroring:
            _meshPanel = ensurePanel(_mMirroringPanel);
            break;
        case Matrix:
            _meshPanel = ensurePanel(_mMatrixPanel);
            break;
        case MeshZoom:
            _meshPanel = ensurePanel(_mZoomPanel);
            break;
        case MeshSmooth:
            _meshPanel = ensurePanel(_mSmoothPanel);
            break;
        case Remeshing:
            _meshPanel = ensurePanel(_mRemeshingPanel);
            break;
        case STLRemesh:
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(8);
            _meshPanel = ensurePanel(_mSTLRemeshPanel);
            break;
        case Renumber:
            _meshPanel = ensurePanel(_mRenumberPanel);
            break;
        case MeshNormal:
            _meshPanel = ensurePanel(_mMeshNormalPanel);
            break;
        case ChangeOrder:
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(9);
            _meshPanel = ensurePanel(_mChangeOrderPanel);
            break;
        case DeleteMesh:
            _meshPanel = ensurePanel(_mDeleteMeshPanel);
            break;
        case SharedNode:
            _meshPanel = ensurePanel(_mSharedNodePanel);
            break;
        case MeshPanelType::MeshFreeEdge:
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(8);
            _meshPanel = ensurePanel(_mFreeEdgePanel);
            break;
        case TEdge:
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(8);
            _meshPanel = ensurePanel(_mTEdgePanel);
            break;
        case MeshIntersect:
            _meshPanel = ensurePanel(_mMeshIntersectPanel);
            break;
        case MeshOverlap:
            _meshPanel = ensurePanel(_mMeshOverlapPanel);
            break;
        case MeshInterfere:
            _meshPanel = ensurePanel(_mMeshInterferePanel);
            break;
        case MeshStretch:
            _meshPanel = ensurePanel(_mStretchPanel);
            break;
        case MoveMesh:
            _meshPanel = ensurePanel(_mMoveMeshPanel);
            break;
        default:
            break;
        }
        this->setMainWidget(_meshPanel.get());
        _meshPanel->editMeshPanel(meshId);
    }
	void mInfoWindow::createMeshPanelMultiSelect(const std::vector<int> ids)
	{
		mDockLayoutManager::getInstance()->activateDock("Info");
		//_meshPanel = std::make_shared<mSolidMeshPanel>();
		if (ids.empty())
			return;
		MeshPanelData::mMeshPanelBase* _meshPanelData = getCVM->getModelData()->getManager<MeshPanelData::mMeshPanelManager>(Physical_MeshPanel).getMeshPanelData(ids[0]);
		int meshType = _meshPanelData->getMeshPanelType();
		for (auto& it : ids)
		{
			MeshPanelData::mMeshPanelBase* _meshPanelData = getCVM->getModelData()->getManager<MeshPanelData::mMeshPanelManager>(Physical_MeshPanel).getMeshPanelData(it);
			int type_ = _meshPanelData->getMeshPanelType();
			if (type_ != meshType)
			{
				return;
			}
		}
		if (meshType == MxFunctions::SolidMesh)
		{
			_meshPanel = make_shared<mSolidMeshPanel>();
			this->setMainWidget(_meshPanel.get());
			_meshPanel->getMeshInfoById(ids);
		}
		else if (meshType == MxFunctions::FaceMesh)
		{
			_meshPanel = make_shared<mFaceMeshPanel>();
			this->setMainWidget(_meshPanel.get());
			_meshPanel->getMeshInfoById(ids);
		}
		else if (meshType == MxFunctions::LineMesh)
		{
			_meshPanel = make_shared<mLineMeshPanel>();
			this->setMainWidget(_meshPanel.get());
			_meshPanel->getMeshInfoById(ids);
		}
		else if (meshType == MxFunctions::LocalSize)
		{
			/*_meshPanel = make_shared<mLocalSizePanel>();
			this->setMainWidget(_meshPanel.get());
			_meshPanel->getMeshInfoById(ids);*/
		}
		else if (meshType == MxFunctions::AutoAdapt)
		{
			_meshPanel = make_shared<mAutoAdaptPanel>();
			this->setMainWidget(_meshPanel.get());
			_meshPanel->getMeshInfoById(ids);
		}
		else if (meshType == MxFunctions::CustomEncryption)
		{
			_meshPanel = make_shared<mCustomEncryptionPanel>();
			this->setMainWidget(_meshPanel.get());
			_meshPanel->getMeshInfoById(ids);
		}

	}
	//网格:全局尺寸
	void mInfoWindow::createGlobalDimensions()
	{
		mDockLayoutManager::getInstance()->activateDock("Info");
		this->setMainWidget(ensurePanel(_globalDimPanel).get());
		//mCustomtreeWidgetItem* _globalDimItem = _modelTreeManager->getCurrentModelTree()->getItem(MeshParentItem);
		
		ensurePanel(_globalDimPanel)->newGlobalDimPanel();

	
	}


	
	//创建网格
	void mInfoWindow::createMeshPanel(int type)
	{
		mDockLayoutManager::getInstance()->activateDock("Info");
		std::shared_ptr<mMeshPanel> meshPanel = nullptr;
		switch (type) {
		case SolidMesh:
			_meshPanel = ensurePanel(_mSolidMeshPanel);
			break;
		case FaceMesh:
			_meshPanel = ensurePanel(_mFaceMeshPanel);
			break;
		case LineMesh:
			_meshPanel = ensurePanel(_mLineMeshPanel);
			break;
		case EdgeSuppress:
			_meshPanel = ensurePanel(_mEdgeSuppressPanel);
			MechCommon::mMechGlobalSignals::getInstance()->activePickSig(2);
			break;
		case AutoAdapt:
			_meshPanel = ensurePanel(_mAutoAdaptPanel);
			break;
		case CustomEncryption:
			_meshPanel = ensurePanel(_mCustomEncryptionPanel);			
			break;
		case MeshPanelType::LocalSize:
			_meshPanel = ensurePanel(_mLocalSizePanel);
			break;
		default:
			break;
		}
		if (_meshPanel == nullptr)
		{
			_meshPanel = std::make_shared<mMeshPanel>();
		}
		
		this->setMainWidget(_meshPanel.get());
		_meshPanel->newMeshPanel(type);
		switch (type) {
		case SolidMesh:
			_meshPanel->getMeshPanelBase()->setMeshShape("四面体");
			break;
		case FaceMesh:
			_meshPanel->getMeshPanelBase()->setMeshShape("三角形");
			break;
		default:
			break;
		}
		//新建节点后刷新面板，使UI显示与新建数据一致（避免残留上一个节点的形状等显示状态）
		_meshPanel->updatePanel();

	}

    //创建网格操作
    void mInfoWindow::createMeshOptPanel(int type)
    {
        mDockLayoutManager::getInstance()->activateDock("Info");
        std::shared_ptr<mMeshPanel> meshPanel = nullptr;
        MechCommon::mMechGlobalSignals::getInstance()->activePickSig(8);
        switch (type) {
        case MeshEdit:
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(6);
            _meshPanel = ensurePanel(_mMeshEditPanel);
            ensurePanel(_mMeshEditPanel)->updatePanel();
            break;
        case CreatePoint:
            _meshPanel = ensurePanel(_mCreatePointPanel);
            break;
        case CreateMesh:
            _meshPanel = ensurePanel(_mCreateMeshPanel);
            break;
        case CreateMetaMesh:
            _meshPanel = ensurePanel(_mCreateMetaMeshPanel);
            break;
        case RotateMesh:
            _meshPanel = ensurePanel(_mRotateMeshPanel);
            break;
        case ExtractSurface:
            _meshPanel = ensurePanel(_mExtractSurfacePanel);
            break;
        case Translation:
            _meshPanel = ensurePanel(_mTranslationPanel);
            break;
        case Rotation:
            _meshPanel = ensurePanel(_mRotationPanel);
            break;
        case Mirroring:
            _meshPanel = ensurePanel(_mMirroringPanel);
            break;
        case Matrix:
            _meshPanel = ensurePanel(_mMatrixPanel);
            break;
        case MeshStretch:
            _meshPanel = ensurePanel(_mStretchPanel);
            break;
        case MeshZoom:
            _meshPanel = ensurePanel(_mZoomPanel);
            break;
        case MeshQuality:
            _meshPanel = ensurePanel(_mQualityPanel);
            break;
        case MeshSmooth:
            _meshPanel = ensurePanel(_mSmoothPanel);
            break;
        case Remeshing:
            _meshPanel = ensurePanel(_mRemeshingPanel);
            break;
        case STLRemesh:
            _meshPanel = ensurePanel(_mSTLRemeshPanel);
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(8);
            break;
        case Renumber:
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(5);
            _meshPanel = ensurePanel(_mRenumberPanel);
            break;
        case MeshNormal:
            _meshPanel = ensurePanel(_mMeshNormalPanel);
            break;
        case ChangeOrder:
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(9);
            _meshPanel = ensurePanel(_mChangeOrderPanel);
            break;
        case DeleteMesh:
            _meshPanel = ensurePanel(_mDeleteMeshPanel);
            break;
        case SharedNode:
            _meshPanel = ensurePanel(_mSharedNodePanel);
            break;
        case MeshPanelType::MeshFreeEdge:
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(8);
            _meshPanel = ensurePanel(_mFreeEdgePanel);
            break;
        case TEdge:
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(8);
            _meshPanel = ensurePanel(_mTEdgePanel);
            break;
        case MeshIntersect:
            _meshPanel = ensurePanel(_mMeshIntersectPanel);
            break;
        case MeshOverlap:
            _meshPanel = ensurePanel(_mMeshOverlapPanel);
            break;
        case MeshInterfere:
            _meshPanel = ensurePanel(_mMeshInterferePanel);
            break;
        case MeshStatistics:
            _meshPanel = ensurePanel(_mMeshStatisticsPanel);
            break;
        case MoveMesh:
            _meshPanel = ensurePanel(_mMoveMeshPanel);
            break;
        default:
            break;
        }
        if (_meshPanel == nullptr)
        {
            _meshPanel = std::make_shared<mMeshPanel>();
        }

        this->setMainWidget(_meshPanel.get());
        _meshPanel->newMeshOptPanel(type);

        // 创建网格面板显示后，延迟切换到网格节点拾取模式
        if (type == CreateMesh)
        {
            QTimer::singleShot(0, this, []() {
                MechCommon::mMechGlobalSignals::getInstance()->activePickSig(5);
            });
        }

    }
	void mInfoWindow::createMeshByPartId(vector<int> partIds)
	{
		// 部件子节点右键"生成网格"可在未打开过任何网格面板时触发，
		// 此时 _meshPanel 尚未构造，剖分线程与信号连接都在面板构造函数里建立，
		// 必须先懒加载兜底（与 createMeshAuto 一致），否则空指针解引用崩溃
		ensurePanel(_meshPanel)->slot_createMeshByPartId(partIds);
	}

	void mInfoWindow::createMeshAuto()
	{
		isMeshing = true;
		createBtn->setEnabled(false);
		deleteBtn->setEnabled(false);
		_actions->at(5)->setEnabled(false);
		_actions->at(6)->setEnabled(false);
		_actions->at(7)->setEnabled(false);
		_actions->at(8)->setEnabled(false);
		CCSMRendWidget* rend = getCVM->getPreRenderWidget();
		int binary = int(rend->getPickFilter());
		_pickFilter = BinaryToDecima[binary];
		MechCommon::mMechGlobalSignals::getInstance()->activePickSig(0);
		//网格剖分父节点的"生成"可在未打开过任何网格面板时触发（如新建立方体后直接一键生成），
		//此时_meshPanel尚未构造，而剖分线程与信号连接都在面板构造函数里建立，须先确保其存在
		ensurePanel(_meshPanel)->slot_createMeshAuto();
	}

	void mInfoWindow::deleteMeshAuto()
	{
		ensurePanel(_meshPanel)->slot_deleteMeshAuto();
	}
	void mInfoWindow::createMeshBySetting()
	{
		isMeshing = true;
		_actions->at(5)->setEnabled(false);
		_actions->at(6)->setEnabled(false);
		_actions->at(7)->setEnabled(false);
		_actions->at(8)->setEnabled(false);
		mInfoWindow::getInstance()->createBtn->setEnabled(false);
		mInfoWindow::getInstance()->deleteBtn->setEnabled(false);
		CCSMRendWidget* rend = getCVM->getPreRenderWidget();
		int binary = int(rend->getPickFilter());
		_pickFilter = BinaryToDecima[binary];
		MechCommon::mMechGlobalSignals::getInstance()->activePickSig(0);
		_meshPanel->slot_createMeshBySetting();
	}
	void mInfoWindow::createMesh(int id)
	{
		isMeshing = true;
		_actions->at(5)->setEnabled(false);
		_actions->at(6)->setEnabled(false);
		_actions->at(7)->setEnabled(false);
		_actions->at(8)->setEnabled(false);
		mInfoWindow::getInstance()->createBtn->setEnabled(false);
		mInfoWindow::getInstance()->deleteBtn->setEnabled(false);
		CCSMRendWidget* rend = getCVM->getPreRenderWidget();
		int binary = int(rend->getPickFilter());
		_pickFilter = BinaryToDecima[binary];
		MechCommon::mMechGlobalSignals::getInstance()->activePickSig(0);
		_meshPanel->slot_createMesh(id);
	}
	void mInfoWindow::createMesh1()
	{
		isMeshing = true;
		_actions->at(5)->setEnabled(false);
		_actions->at(6)->setEnabled(false);
		_actions->at(7)->setEnabled(false);
		_actions->at(8)->setEnabled(false);
		mInfoWindow::getInstance()->createBtn->setEnabled(false);
		mInfoWindow::getInstance()->deleteBtn->setEnabled(false);
		CCSMRendWidget* rend = getCVM->getPreRenderWidget();
		int binary = int(rend->getPickFilter());
		_pickFilter = BinaryToDecima[binary];
		MechCommon::mMechGlobalSignals::getInstance()->activePickSig(0);
		_meshPanel->slot_createMesh1();
	}
	void mInfoWindow::createMeshAutoAdapt()
	{
		isMeshing = true;
		_actions->at(5)->setEnabled(false);
		_actions->at(6)->setEnabled(false);
		_actions->at(7)->setEnabled(false);
		_actions->at(8)->setEnabled(false);
		mInfoWindow::getInstance()->createBtn->setEnabled(false);
		mInfoWindow::getInstance()->deleteBtn->setEnabled(false);
		CCSMRendWidget* rend = getCVM->getPreRenderWidget();
		int binary = int(rend->getPickFilter());
		_pickFilter = BinaryToDecima[binary];
		MechCommon::mMechGlobalSignals::getInstance()->activePickSig(0);
		_meshPanel->slot_createMeshAutoAdapt();
	}
	void mInfoWindow::createMeshCustomEncryption()
	{
		isMeshing = true;
		_actions->at(5)->setEnabled(false);
		_actions->at(6)->setEnabled(false);
		_actions->at(7)->setEnabled(false);
		_actions->at(8)->setEnabled(false);
		mInfoWindow::getInstance()->createBtn->setEnabled(false);
		mInfoWindow::getInstance()->deleteBtn->setEnabled(false);
		CCSMRendWidget* rend = getCVM->getPreRenderWidget();
		int binary = int(rend->getPickFilter());
		_pickFilter = BinaryToDecima[binary];
		MechCommon::mMechGlobalSignals::getInstance()->activePickSig(0);
		_meshPanel->slot_createMeshCustomEncryption();
	}
    void mInfoWindow::createMeshLocalSize(int id)
{
    isMeshing = true;
    _actions->at(5)->setEnabled(false);
    _actions->at(6)->setEnabled(false);
    _actions->at(7)->setEnabled(false);
    _actions->at(8)->setEnabled(false);
    mInfoWindow::getInstance()->createBtn->setEnabled(false);
    mInfoWindow::getInstance()->deleteBtn->setEnabled(false);
    CCSMRendWidget* rend = getCVM->getPreRenderWidget();
    int binary = int(rend->getPickFilter());
    _pickFilter = BinaryToDecima[binary];
    MechCommon::mMechGlobalSignals::getInstance()->activePickSig(0);
    _meshPanel->slot_createMeshLocalSize(id);
}
void mInfoWindow::createMeshEdgeSuppress(int id, bool isSuppress)
{
	// 边抑制/取消抑制功能待实现
	_meshPanel->slot_createMeshEdgeSuppress(id, isSuppress);  
}
void mInfoWindow::copyMeshChild()
	{
		if (_meshPanel)
			_meshPanel->slot_updateListWidget();
	}

	void mInfoWindow::boxShow()
	{
		_meshPanel->slot_boxShow();
	}
	void mInfoWindow::boxDelete()
	{
		_meshPanel->slot_boxDelete();
	}
	void mInfoWindow::boxHide()
	{
		_meshPanel->slot_boxHide();
	}
	void mInfoWindow::boxPreview()
	{
		_meshPanel->slot_boxPreview();
	}
    void mInfoWindow::localSizePreview()
    {
        _meshPanel->slot_localSizePreview();
    }
	void mInfoWindow::createWorkingDir()
	{
		mDockLayoutManager::getInstance()->activateDock("Info");
		//面板经 ensurePanel 仅构造一次（构造函数内完成打开按钮的信号连接），
		//此处重复调用只做激活/设为主部件，不再追加连接
		this->setMainWidget(ensurePanel(_WorkingDirPanel).get());
	}
    void mInfoWindow::updateAllPanelUnits()
    {
    }
	mInfoWindow::~mInfoWindow()
	{

	}

	/* ---------- FoldTable ---------- */
	FoldTable::FoldTable(const QString &title, QWidget *parent)
		: QWidget(parent)
	{
		// 折叠按钮：左侧箭头 + 文字
		m_btn = new QPushButton(title, this);
		m_btn->setCheckable(true);
		m_btn->setChecked(false);
		m_btn->setIcon(getFoldIcon(false));
		m_btn->setLayoutDirection(Qt::LeftToRight);    // 图标在左
		m_btn->setContentsMargins(0, 0, 0, 0);
		//悬停/选中色随主题（applyTheme 重发，构造与切主题共用同一条路径）
		applyTheme();
		connect(m_btn, &QPushButton::toggled, this, &FoldTable::onFoldClicked);

		// 表格
		m_table = new QTableWidget(this);
		m_table->setColumnCount(2);
		m_table->horizontalHeader()->setVisible(false);
		m_table->verticalHeader()->setVisible(false);
		m_table->horizontalHeader()->setStretchLastSection(true);
		m_table->setContentsMargins(0, 0, 0, 0);
		m_table->setFrameShape(QFrame::NoFrame);
		m_table->setVisible(false);
		/* 新增：去掉所有多余空白 */
		m_table->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		m_table->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		m_table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		m_table->setContentsMargins(0, 0, 0, 0);
		m_table->setMinimumHeight(0);
		updateTableHeight();            // 计算一次高度

		// 整体布局
		QVBoxLayout *lay = new QVBoxLayout(this);
		lay->setContentsMargins(0, 0, 0, 0);
		lay->setSpacing(0);
		lay->addWidget(m_btn);
		lay->addWidget(m_table);
	}

	//标题按钮悬停/选中色取 UiPalette（原为硬编码浅色，深色/护眼主题下不跟随）；
	//mInfoWindow 的主题补发链在切主题/切档时逐 FoldTable 重发，构造亦走本函数
	void FoldTable::applyTheme()
	{
		if (!m_btn)
			return;
		m_btn->setStyleSheet(QString(
			"QPushButton{"
			"  text-align:left; padding:0 2px; border:none; margin:0; }"
			"QPushButton:hover{background:%1;}"
			"QPushButton:checked{background:%2;}")
			.arg(MxFunctions::UiPalette::hoverHex())
			.arg(MxFunctions::UiPalette::selectedHex()));
	}

	void FoldTable::addRow(const QString &name, const QString &value)
	{
		int row = m_table->rowCount();
		m_table->insertRow(row);

		QTableWidgetItem *item0 = new QTableWidgetItem(name);
		item0->setFlags(item0->flags() & ~Qt::ItemIsEditable);
		m_table->setItem(row, 0, item0);

		QTableWidgetItem *item1 = new QTableWidgetItem(value);
		m_table->setItem(row, 1, item1);

		updateTableHeight();
	}

	void FoldTable::addRow(QWidget* widget)
	{
		m_table->setColumnCount(1);
		m_table->insertRow(0);
		m_table->setCellWidget(0, 0, widget);
		m_table->setRowHeight(0,500);
		updateTableHeight();
	}
	void FoldTable::onFoldClicked(bool open)
	{
		// 更新图标
		m_btn->setIcon(getFoldIcon(open));

		// 带动画展开/收起
		int h = open ? m_table->sizeHint().height() : 0;
		QPropertyAnimation *anim = new QPropertyAnimation(m_table, "maximumHeight");
		anim->setDuration(200);
		anim->setStartValue(m_table->maximumHeight());
		anim->setEndValue(h);
		connect(anim, &QPropertyAnimation::finished, [=] {
			if (!open) m_table->setVisible(false);          // 完全隐藏
			m_table->setMaximumHeight(QWIDGETSIZE_MAX);     // 恢复默认
			});
		anim->start(QAbstractAnimation::DeleteWhenStopped);

		if (open) m_table->setVisible(true);
	}

	void FoldTable::updateTableHeight()
	{
		int h = 0;
		for (int i = 0; i < m_table->rowCount(); ++i)
		{
			m_table->resizeRowToContents(i);   // ← 关键：按内容设行高
			h += m_table->rowHeight(i);
		}
		m_table->setFixedHeight(h);
	}

	// 根据主题/资源返回箭头图标（这里用 Qt 自带）
	QIcon FoldTable::getFoldIcon(bool open)
	{
		QStyle *s = style();
		QIcon icon = open ? s->standardIcon(QStyle::SP_ArrowDown)
			: s->standardIcon(QStyle::SP_ArrowRight);
		return icon;
	}
}
