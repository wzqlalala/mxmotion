#include "mPostScalarOperation.h"
#include "mPostCorpusUiHelpers.h"   // qDbByName/qCurrentPostDb 过渡折回（X1 1c；1d 末随 db 消亡）
#include "mBasicGUIEnum.h"   // X1 件2：PostData 命名空间头自足（原 mPostDataBase.h 传递链退役）

#include "mCommonFunctions.h"   // unify-addobject-arch：色表值域段经 ColorLegend 台账下发

#include <QFormLayout>
#include <QRegularExpression>

#include <algorithm>

#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"
#include "mDockLayoutManager.h"
#include "mViewTreeFunction.h"

//MxFunctions
#include "mGlobalSignals.h"

//BasicData
#include "mPhysicalFieldEnum.h"

//Post
#include "mPostBridgeAttach.h"       // registerPostBridgeValueSelection（G1 登记态防线）
#include "mIMxdbFile1.h"
#include "mMxdbThread.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
// corpus 独立桥（X1 件2 后重接）：q 会话名键领取 + 完整类型；派生工况定义 store/引擎
#include "mIMxdbFileNewChain.h"
#include "PostBridge/PostCorpusQuery.h"
#include "DerivedCase/mPostDerivedCaseStore.h"
#include "DerivedCase/mPostDerivedCaseEngine.h"
#include "mPostInfoHub.h"
#include "mPost3DResult.h"

//窗口
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mModelData.h"
#include "mOtherFunction.h"

using namespace MxFunctions;
using namespace MechCommon;
using namespace PostData;
using namespace MechPreData;
using namespace MIOFile;

namespace PostWindow
{
	mPostScalarOperationPanel::mPostScalarOperationPanel(QWidget* parent) : mPanelBase(parent)
	{
		_curPostRend = nullptr;

		_mainLayout = new QVBoxLayout(this);
		_mainLayout->setContentsMargins(2, 0, 2, 0);
		this->setStyleSheet(
			"mPostScalarOperationPanel { background-color: white; }"

			"QComboBox QAbstractItemView {"
			"    background-color: white;"
			"    color: black;"
			"    selection-background-color: #3399ff;"
			"    selection-color: black;"
			"}");

		/********************标量运算********************/
		FoldSection* scalarFold = new FoldSection("标量运算", this);

		QFormLayout* formLayout = new QFormLayout();

		_opCombo = new QComboBox(this);
		_opCombo->addItem("+");
		_opCombo->addItem("-");
		_opCombo->addItem("*");
		_opCombo->addItem("/");
		formLayout->addRow("运算符", _opCombo);

		_valueEdit = new QLineEdit(this);
		_valueEdit->setPlaceholderText("请输入标量数值");
		formLayout->addRow("标量值", _valueEdit);

		scalarFold->addRow(formLayout);

		//生成
		_buttonGenerate = new QPushButton("生成");
		scalarFold->addRow(_buttonGenerate);
		connect(_buttonGenerate, SIGNAL(clicked()), this, SLOT(slot_generateScalar()));

		scalarFold->refreshLayout();
		m_foldWidgets.append(scalarFold);
		_mainLayout->addWidget(scalarFold);
		_mainLayout->addStretch();

		connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::createScalarOperationViewport, this, &mPostScalarOperationPanel::slot_createScalarViewport);
	}

	void mPostScalarOperationPanel::resolveContext(REBUILD_PostRend* postRend)
	{
		// corpus 独立桥：视口→postName→q 会话判活（步序列/包络面板同径）；
		// 无会话保持空态（生成时"上下文无效"拦截）
		_postName.clear();
		if (postRend != nullptr && postRend->getPostRender() != nullptr)
		{
			const QString postName = postRend->getPostDataName();
			if (!postName.isEmpty())
			{
				const auto q = MIOFile::findPostCorpusQuery(postName);
				if (q && q->valid())
				{
					_postName = postName;
					_storeKey = getCVM->getModelData()->getModelDataID();
				}
			}
		}
	}

	void mPostScalarOperationPanel::newScalarPanel(int caseid)
	{
		Q_UNUSED(caseid);	//旧 db 时代的工况库 id，corpus 独立桥后上下文按激活视口名键解析

		//上下文解析（激活视口→q 会话）；无效静默返回（旧链 db 空守卫同款）
		resolveContext(getCVM->getPostRenderWidget());
		if (_postName.isEmpty())
			return;

		//创建标量运算节点（树端登记，口径同旧版）
		MechCommon::mMechGlobalSignals::getInstance()->createScalarOperationSig();
	}

	void mPostScalarOperationPanel::slot_createScalarViewport(QString viewport)
	{
		//创建视口
		mViewTreeFunction::newViewport(MxFunctions::ViewportPost3D, viewport);
		MechPreData::mViewportPrivate* viewportData = VMManager->getCurrentViewportPrivate();
		if (viewportData->getViewportType() == MxFunctions::ViewportPost3D)
		{
			_curPostRend = dynamic_cast<mxr::REBUILD_PostRend*>(viewportData->getRendWidget());
		}

		_curViewName = viewport;
		if (_curPostRend)
		{
			_curPostRend->FitView();
			_curPostRend->updatePaint();
		}
	}

	QString mPostScalarOperationPanel::getCloudViewName(const QString& viewName)
	{
		//源云图定位：优先管理器关系（ScalarOperationInfo.viewName → resultId → CloudItem.viewName）
		//——显示名接管后视口名不再携带 "_Scalar<N>" 后缀，名字解析只作兜底
		//（派生视口创建信号先于 addItem 登记的窗口期，彼时视口名仍带后缀）
		const QString byInfo = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post)
			.getCloudViewNameByView(PostData::ItemType::ScalarOperationItem, viewName);
		if (!byInfo.isEmpty())
			return byInfo;
		QRegularExpression re("^(.*)(_Scalar\\d+)$");
		QRegularExpressionMatch match = re.match(viewName);
		if (match.hasMatch()) {
			return match.captured(1);
		}
		return viewName;
	}

	void mPostScalarOperationPanel::setCurViewName(const QString& viewName)
	{
		_curViewName = viewName;

		// 回显标量运算自身持久化参数
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;
		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata == nullptr) return;

		resolveContext(postRend);

		_opCombo->setCurrentIndex(guidata->_scalarOperationOp);
		_valueEdit->setText(MxFunctions::mNumberToString(guidata->_scalarOperationValue));
	}

	void mPostScalarOperationPanel::editDefinition(int definitionId)
	{
		//树"派生工况"分支单击回编：绑定上下文后按定义回显运算符/标量值
		REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
		resolveContext(postRend);
		DerivedCaseDefinition def;
		if (!mPostDerivedCaseStore::instance().definition(_storeKey, definitionId, &def)
			|| def.kind != DerivedCaseKind::Scalar)
			return;
		_editingId = def.id;
		_opCombo->setCurrentIndex(def.scalarOp);
		_valueEdit->setText(MxFunctions::mNumberToString(def.scalarValue));
	}

	void mPostScalarOperationPanel::setShowMode()
	{
		REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
		if (postRend == nullptr) return;

		auto postRender = postRend->getPostRender();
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

	void mPostScalarOperationPanel::slot_generateScalar()
	{
		// 1. 校验当前视口
		if (_curViewName.isEmpty()) return;
		REBUILD_PostRend* rebuildPostRend = getCVM->getPostRenderByViewName(_curViewName);
		if (rebuildPostRend == nullptr) return;

		const auto& postRender = rebuildPostRend->getPostRender();
		if (postRender == nullptr) return;

		// 2. 获取源云图视口的 GUI 数据（云图参数保存在父视口，而非标量运算视口）
		QString cloudView = getCloudViewName(_curViewName);
		REBUILD_PostRend* cloudPostRend = getCVM->getPostRenderByViewName(cloudView);
		if (cloudPostRend == nullptr) return;
		mPostGUIData* cloudData = getCVM->getGUIDataByPostRender(cloudPostRend);
		if (cloudData == nullptr) return;

		resolveContext(cloudPostRend);
		if (_postName.isEmpty()) return;

		const QString postName = cloudPostRend->getPostDataName();
		const int frame = cloudData->_cloudFrame;
		if (frame <= 0) return;
		if (cloudData->_cloudVarName.trimmed().isEmpty()
			|| cloudData->_cloudVarName == QStringLiteral("SolidColor"))
			return;

		// 3. 读取运算符和标量值（除数 0 拦截；非法输入 toDouble=0，旧链同款）
		const int op = _opCombo->currentIndex();                  // 0:+ 1:- 2:* 3:/
		const double scalar = _valueEdit->text().toDouble();
		if (op == 3 && qFuzzyIsNull(scalar))
			return;

		// 4. 定义自动管理（corpus 独立桥纳入派生工况族）：无编辑定义建"标量运算-N"，
		//    每次生成覆写 op/value 与来源行（单行=当前 工况|帧；标量运算不允许被其它定义引用）
		mPostDerivedCaseStore& store = mPostDerivedCaseStore::instance();
		DerivedCaseDefinition def;
		const bool haveDef = _editingId > 0
			&& store.definition(_storeKey, _editingId, &def)
			&& def.kind == DerivedCaseKind::Scalar;
		if (!haveDef)
		{
			def = DerivedCaseDefinition();
			def.kind = DerivedCaseKind::Scalar;
			def.name = store.uniqueName(_storeKey, QString::fromUtf8("标量运算"));
		}
		def.scalarOp = op;
		def.scalarValue = scalar;

		//来源行：帧名=工况内 1 起序号（qCaseGroups 分组内序），frameId 直存供展开
		QString frameName = QString::number(frame);
		const auto q = MIOFile::findPostCorpusQuery(_postName);
		if (q && q->valid())
		{
			for (const auto& g : PostWindow::qCaseGroups(*q))
			{
				if (g.first != cloudData->_cloudCase)
					continue;
				const auto posIt = std::find(g.second.begin(), g.second.end(), frame);
				if (posIt != g.second.end())
				{
					frameName = QString::number(static_cast<int>(std::distance(g.second.begin(), posIt)) + 1);
					break;
				}
			}
		}
		DerivedSourceRow srcRow;
		srcRow.id = cloudData->_cloudCase + QLatin1Char('|') + frameName;
		srcRow.name = cloudData->_cloudCase;
		srcRow.frame = frameName;
		srcRow.frameId = frame;
		def.rows.clear();
		def.rows.append(srcRow);
		def.configured = true;
		if (haveDef)
			store.updateDefinition(_storeKey, def);
		else
		{
			const int newId = store.appendDefinition(_storeKey, def);
			if (newId < 0) return;
			_editingId = newId;
		}

		// 5. 引擎物化（corpus 唯一落点；每次生成从源帧现算，无旧链重复叠加问题）
		mPostDerivedCaseEngine::GenerateContext ctx;
		ctx.postPathName = postName;
		ctx.postName = postName;
		ctx.var = cloudData->_cloudVarName;
		ctx.compo = cloudData->_cloudCompo;
		ctx.layer = cloudData->_cloudLayerName;
		ctx.complexMode = cloudData->_cloudComplex;
		ctx.progressParent = this;

		QString errMsg;
		if (!mPostDerivedCaseEngine::generateScalar(def, ctx, frame, &errMsg))
			return;

		// 6. 持久化到当前标量运算视口的 mPostGUIData（视口回显沿用旧字段）
		mPostGUIData* guidata = getCVM->getGUIDataByPostRender(rebuildPostRend);
		if (guidata != nullptr)
		{
			guidata->_scalarOperationOp = op;
			guidata->_scalarOperationValue = scalar;
			guidata->_scalarOperationFrame = frame;
			guidata->_hasScalarOperation = true;
		}

		// 7. 生成成功：源云图视口工况下拉切到派生工况（单帧云图，标准链接管显示）。
		//    变量身份预置=源变量/分量原样（两级存储，同步序列，见其注释）。
		//    本面板无反馈行，成功提示走输出窗口
		cloudData->_cloudVarName = ctx.var;
		cloudData->_cloudCompo = ctx.compo;
		mPostInfoHub::getInstance()->cloudResultPanel()->selectCaseByName(cloudView, def.name);
		mGlobalSignals::getInstance()->outputMessageSig(
			QString::fromUtf8("已生成派生工况\"%1\"（单帧标量运算），云图已切换显示。").arg(def.name), false);
	}
}
