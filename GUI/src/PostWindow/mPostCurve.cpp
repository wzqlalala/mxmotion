#include "mPostCurve.h"

#include <QFormLayout>
#include <QTableWidget>
#include <QFileDialog>
#include <QTextCodec>
#include <cmath>

#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"
#include "mDockLayoutManager.h"
#include "mAppConfiguration.h"

#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "ZsTempRender.h"

//PlotView
#include "mCurveWindow.h"
#include "mPlotView.h"
#include "mPlotViewStyleWidget.h"

//MxFunctions
#include "mGlobalSignals.h"

//BasicData
#include "mPhysicalFieldEnum.h"

//post
#include "mIMxdbFile1.h"
#include "mMxdbThread.h"
#include "mPostCurveData.h"
#include "mPostDataTable.h"

// P4-b 中稳组 T1（2026-11-17）：曲线面板后处理数据读点从旧数据结构
//（mPostDataBase/mPostModelData 直访）换源到查询接口 q（postbridge::
// PostCorpusQuery 薄壳，findPostCorpusQuery 发放面领取，全程只读）；mxdb
// 读链主体同步换 q.valueAt 即席读（帧循环×变量/分量/层/复部）。每处换源点
// 旁挂一行影子探针 PANEL_PROBE 比对新旧值（MXPANEL_SHADOW 开关，收口批
// 统一拆）。
#include "mIMxdbFileNewChain.h"          // findPostCorpusQuery（db 键发放面）
#include "PostBridge/PostCorpusQuery.h"  // q 薄壳查询接口（值/节点/帧族）
#include "mPostCorpusUiHelpers.h"        // qCaseGroups/qFrameDisplayName/qVariableEntry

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

namespace
{
    // ===== P4-b 中稳组 T1 换源共用小件 =====
    //（T2 起变量五口帧锚 qFirstVariableEntry、isMag 推断 qInferMagGui/qMagEffective、
    // 分量/层表规则 qCompoNamesOf/qLayerNamesOf、位移族分流三件
    // isDisplacementFamily/compoIndexOf/displacementCurveValue 已提升进
    // mPostCorpusUiHelpers 共享——本文件经头引用，不再保有副本。）


}

namespace PostWindow
{
    mPostCurvePanel::mPostCurvePanel(QWidget* parent) : mPanelBase(parent)
    {
        _mainLayout = new QVBoxLayout(this);
        _mainLayout->setContentsMargins(2, 0, 2, 0);

        /********************类型********************/
        _typeFold = new FoldSection("类型", this);

		//类型
		_comboCurveType = new QComboBox();
		_comboCurveType->addItems({ "时间-变量曲线" , "导入", "导入CSV文件" , "路径"});

        //拾取对象
        _widgetPick = new QWidget();
        QHBoxLayout* rowH = new QHBoxLayout(_widgetPick);
        rowH->setContentsMargins(0, 0, 0, 0);
        rowH->setSpacing(4);

        _labelObject = new QLabel("节点");
        rowH->addWidget(_labelObject);
        _labelSelectStatu = new QLabel("当前未选择");
        _labelSelectStatu->setStyleSheet("color: red; font-style: italic;");
        _labelSelectStatu->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        rowH->addWidget(_labelSelectStatu);

        _btnAdd = new QPushButton(); _btnAdd->setToolTip("添加");
        _btnReplace = new QPushButton(); _btnReplace->setToolTip("替换");
        _btnClear = new QPushButton(); _btnClear->setToolTip("清空");
        _btnAdd->setIcon(QIcon(":/mMainWidgets/Icon/post/tianjia.png"));
        _btnReplace->setIcon(QIcon(":/mMainWidgets/Icon/post/tihuan.png"));
        _btnClear->setIcon(QIcon(":/mMainWidgets/Icon/post/qingkong.png"));
        _btnAdd->setFixedWidth(30);
        _btnReplace->setFixedWidth(30);
        _btnClear->setFixedWidth(30);

        rowH->addWidget(_btnAdd);
        rowH->addWidget(_btnReplace);
        rowH->addWidget(_btnClear);

        //文件
        _labelFile = new QLabel("文件");
        _lineEditFile = new QLineEdit();
        _lineEditFile->setReadOnly(true);
        _lineEditFile->setStyleSheet(R"(
			QLineEdit[readOnly="true"] {
				background: white;      /* 背景色 */
				color: black;           /* 文字色 */
			}
		)");

        _btnFile = new QPushButton();
        _btnFile->setToolTip("选择文件");
        _btnFile->setIcon(QIcon(":/mMainWidgets/Icon/homepage/dakai3x"));
        _btnFile->setFixedWidth(30);

        //路径
        _labelPath = new QLabel("路径");
        _comboPath = new QComboBox();
        connect(_comboPath, QOverload<const QString&>::of(&QComboBox::currentIndexChanged),
            [=](const QString& text) {
                PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
                if (curveData == nullptr)
                    return;
                curveData->_curvePath = text;
                updateItemStatus();
                QVector<int> nodes = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getIdsByPathName(text);
                highlightPath(nodes);
            });

        _btnPath = new QPushButton(); _btnPath->setToolTip("创建路径");
        _btnPath->setIcon(QIcon(":/mMainWidgets/Icon/post/svg/lujing.svg"));
        _btnPath->setFixedWidth(30);
        connect(_btnPath, &QPushButton::clicked, this, [=]() {
            emit MechCommon::mMechGlobalSignals::getInstance()->clickPathSig();
            });

        _checkPath = new QCheckBox("包含相交点");
        connect(_checkPath, &QCheckBox::toggled, this, [=](bool checked) {
            PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
            if (curveData == nullptr)
                return;
            curveData->_curveIntersection = checked;
            updateItemStatus();
            });

        _typeFold->refreshLayout();
        m_foldWidgets.append(_typeFold);
        _mainLayout->addWidget(_typeFold);

        /********************X轴********************/
        _xFold = new FoldSection("X轴", this);

        //时间-变量曲线
        _labelData = new QLabel("数据");
        _labelDataType = new QLabel("时间");
        _labelDataType->setAlignment(Qt::AlignCenter);

        //路径
        _widgetPath = new QWidget();
        QList<QRadioButton*> radios;
        QStringList titles = { "X距离", "X坐标", "Y距离", "Y坐标", "Z距离", "Z坐标", "真实距离", "归一化距离" };
        for (int i = 0; i < 8; ++i) {
            radios << new QRadioButton(titles.value(i), _widgetPath);
        }
        _btnGroupPath = new QButtonGroup(_widgetPath);
        for (int i = 0; i < radios.size(); i++)
        {
            QRadioButton* btn = radios[i];
            _btnGroupPath->addButton(btn, i + 1);
        }
        _btnGroupPath->button(1)->setChecked(true);
        connect(_btnGroupPath, QOverload<int>::of(&QButtonGroup::buttonClicked),
            this, [=](int id) {
                PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
                if (curveData == nullptr)
                    return;
                curveData->_curveXID = id;
                updateItemStatus();
            });

        QGridLayout* layout = new QGridLayout(_widgetPath);
        int idx = 0;
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 2; ++col) {
                layout->addWidget(radios[idx++], row, col);
            }
        }
        _widgetPath->setLayout(layout);

        _xFold->refreshLayout();
        m_foldWidgets.append(_xFold);
        _mainLayout->addWidget(_xFold);

        /********************y轴********************/
        _yFold = new FoldSection("Y轴", this);
        _comboCase = new QComboBox();
        _comboFrame = new QComboBox();
        _comboVariable = new QComboBox();
        _btnAllCompo = new QPushButton("全选");
        _btnNoneCompo = new QPushButton("全不选");
        _btnReverseCompo = new QPushButton("反选");
        _btnAllCompo->setFixedWidth(50);
        _btnNoneCompo->setFixedWidth(50);
        _btnReverseCompo->setFixedWidth(50);
        _listComponent = new QListWidget();
        _listComponent->setFixedHeight(120);
        _listComponent->setSelectionMode(QAbstractItemView::MultiSelection);
        _btnAllLayer = new QPushButton("全选");
        _btnNoneLayer = new QPushButton("全不选");
        _btnReverseLayer = new QPushButton("反选");
        _btnAllLayer->setFixedWidth(50);
        _btnNoneLayer->setFixedWidth(50);
        _btnReverseLayer->setFixedWidth(50);
        _listLayer = new QListWidget();
        _listLayer->setFixedHeight(120);
        _listLayer->setSelectionMode(QAbstractItemView::MultiSelection);
        _checkReal = new QCheckBox("实部");
        _checkImag = new QCheckBox("虚部");
        _checkMag = new QCheckBox("幅值");
        _checkMag->setChecked(true);
        _checkPhase = new QCheckBox("相位");
        _boxList.append(_checkReal);
        _boxList.append(_checkImag);
        _boxList.append(_checkMag);
        _boxList.append(_checkPhase);

        _labelCase = new QLabel("工况");
        _labelFrame = new QLabel("帧");
        _yFold->refreshLayout();
        m_foldWidgets.append(_yFold);
        _mainLayout->addWidget(_yFold);

        _btnGenerate = new QPushButton("生成");
        _btnExport = new QPushButton("导出");
        QHBoxLayout* btnGE = new QHBoxLayout(this);
        btnGE->addWidget(_btnExport);
        btnGE->addWidget(_btnGenerate);
        QFrame* line = new QFrame(this);
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken); // 可选，也可以用 QFrame::Plain
        line->setFixedHeight(10); // 线的粗细（像素）
        _mainLayout->addWidget(line);
        _mainLayout->addLayout(btnGE);

        _mainLayout->addStretch();

        connect(_comboCurveType, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_chooseCurveType(const QString&)));
        connect(_comboCase, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_changeCaseName(const QString&)));
        connect(_comboFrame, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_chooseFrame(const QString&)));
        connect(_comboVariable, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_chooseVariable(const QString&)));
        connect(_btnAllCompo,&QPushButton::clicked,this,&mPostCurvePanel::slot_selectAll);
        connect(_btnAllLayer, &QPushButton::clicked, this, &mPostCurvePanel::slot_selectAll);
        connect(_btnNoneCompo, &QPushButton::clicked, this, &mPostCurvePanel::slot_selectNone);
        connect(_btnNoneLayer, &QPushButton::clicked, this, &mPostCurvePanel::slot_selectNone);
        connect(_btnReverseCompo, &QPushButton::clicked, this, &mPostCurvePanel::slot_selectReverse);
        connect(_btnReverseLayer, &QPushButton::clicked, this, &mPostCurvePanel::slot_selectReverse);
        connect(_listComponent, &QListWidget::itemSelectionChanged, this, &mPostCurvePanel::slot_selectedCompoChanged);
        connect(_listLayer, &QListWidget::itemSelectionChanged, this, &mPostCurvePanel::slot_selectedLayerChanged);
        connect(_btnAdd, &QPushButton::clicked, this, &mPostCurvePanel::slot_addPick);
        connect(_btnReplace, &QPushButton::clicked, this, &mPostCurvePanel::slot_addPick);
        connect(_btnClear, &QPushButton::clicked, this, &mPostCurvePanel::slot_clearPick);
        connect(_btnGenerate, &QPushButton::clicked, this, &mPostCurvePanel::slot_generateCurve);
        connect(_btnExport, &QPushButton::clicked, this, &mPostCurvePanel::slot_exportCurve);
        connect(_checkReal, &QCheckBox::toggled, this, &mPostCurvePanel::slot_checkedChange);
        connect(_checkImag, &QCheckBox::toggled, this, &mPostCurvePanel::slot_checkedChange);
        connect(_checkMag, &QCheckBox::toggled, this, &mPostCurvePanel::slot_checkedChange);
        connect(_checkPhase, &QCheckBox::toggled, this, &mPostCurvePanel::slot_checkedChange);
        connect(_btnFile, &QPushButton::clicked, this, &mPostCurvePanel::slot_chooseCurveFile);
    }

    void mPostCurvePanel::editCurveForViewport(int caseid)
    {
        //视口绑定打开（用户定案 2026-11-04）：曲线不按次生成实例——数据键=当前激活
        //后处理视口名：同视口重复打开沿用既有配置，切换视口后打开自动跟随。
        //条目登记按视口名幂等（mPostCurveData 挂在 CurveInfo 条目上，无条目则
        //addCurveData 静默无效，故首开该视口时登记并初始化数据）
        auto* curPriv = VMManager->getCurrentViewportPrivate();
        if (curPriv == nullptr || curPriv->getViewportType() != MxFunctions::ViewportPost3D)
        {
            return;
        }
        const QString viewName = curPriv->getViewportName();
        if (viewName.isEmpty())
        {
            return;
        }

        initUI();

        _curViewName = viewName;

        auto& mgr = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post);
        if (!mgr.hasItemByViewName(ItemType::CurveItem, viewName))
        {
            int curveID = mgr.getItemId(ItemType::CurveItem);
            CurveInfo info;
            info.caseId = caseid;
            info.curveId = curveID;
            info.itemName = QString("曲线_%1").arg(curveID);
            info.viewName = viewName;
            mgr.addItem(ItemType::CurveItem, info);

            updateCurvePanel(caseid);
        }
        else
        {
            updateCurveGUI();
        }
    }

    void mPostCurvePanel::updateCurvePanel(int caseid)
    {
        // X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
        return;
    }

    QStringList mPostCurvePanel::getCheckedComplex()
    {
        QStringList complexs{};
        if (_isComplex)
        {
            if (_checkReal->isChecked()) complexs.append("实部");
            if (_checkImag->isChecked()) complexs.append("虚部");
            if (_checkMag->isChecked()) complexs.append("幅值");
            if (_checkPhase->isChecked()) complexs.append("相位");
        }
        return complexs;
    }

    void mPostCurvePanel::getCurveDatas(QVector<double>& xValues, QVector<QVector<double>>& yValues, QStringList& headers)
    {
        if (_XValueD.size() > 0)
        {
            xValues = _XValueD;
        }
        else
        {
            for (float value : _XValueF)
            {
                xValues.append(static_cast<double>(value));
            }
        }

        QHash<QString, QVector<double>>	yval;
        if (_YValuesD.size() > 0)
        {
            yval = _YValuesD;
        }
        else
        {
            // 遍历源哈希表并进行转换
            for (auto it = _YValuesF.begin(); it != _YValuesF.end(); ++it) {
                const QString& key = it.key();
                const QVector<float>& floatVector = it.value();

                QVector<double> doubleVector;
                // 将 floatVector 中的元素逐个转换为 double 类型
                for (float value : floatVector) {
                    doubleVector.append(static_cast<double>(value));
                }
                yval.insert(key, doubleVector);
            }
        }

        for (int i = 0; i < _curveNames.size(); i++)
        {
            QString name = _curveNames[i];
            if (headers.contains(name)) continue;
            headers.append(name);
            yValues.append(yval.value(name));
        }

    }

    void mPostCurvePanel::setCurViewName(const QString& viewName)
    {
        _curViewName = viewName;
    }

    void mPostCurvePanel::updateCurveGUI()
    {
        PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
        if (curveData == nullptr)
            return;

        QStringList paths = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getAllPathNames();

        _comboCurveType->blockSignals(true);
        _comboPath->blockSignals(true);
        _comboVariable->blockSignals(true);
        _listComponent->blockSignals(true);
        _listLayer->blockSignals(true);
        _checkReal->blockSignals(true);
        _checkImag->blockSignals(true);
        _checkMag->blockSignals(true);
        _checkPhase->blockSignals(true);
        _lineEditFile->blockSignals(true);

        _comboCurveType->clear();
        _comboCurveType->addItems(curveData->_curveTypeList);
        _comboCurveType->setCurrentText(curveData->_curveType);

        _lineEditFile->clear();

        if (curveData->_curveType == "时间-变量曲线")
        {
            showTimeVarWidget();
            _labelObject->setText(curveData->_curveObject);
            _pickIds = curveData->_curvePickIds;
            if (curveData->_curvePickIds.size() > 0)
            {
                _labelSelectStatu->setText(QString("已选择%1个%2").arg(curveData->_curvePickIds.size()).arg(curveData->_curveObject));
                _labelSelectStatu->setStyleSheet("color: black; font-weight: bold;");
            }
            else
            {
                _labelSelectStatu->setText("当前未选择");
                _labelSelectStatu->setStyleSheet("color: red; font-style: italic;");
            }
            _labelDataType->setText(curveData->_curveDataType);

		}
		else if (curveData->_curveType == "导入")
		{
			showImportWidget();
			_lineEditFile->setText(curveData->_curveFilePath);
		}
        else if (curveData->_curveType == "导入CSV文件")
        {
            showImportWidget();
            _lineEditFile->setText(curveData->_curveFilePath);
        }
		else if (curveData->_curveType == "路径")
		{
			showPathWidget();
			_comboPath->clear();
			_comboPath->addItems(paths);

            if (paths.size() > 0)
            {
                if (curveData->_curvePath.isEmpty())
                    curveData->_curvePath = paths[0];
                _comboPath->setCurrentText(curveData->_curvePath);
                QVector<int> nodes = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getIdsByPathName(paths[0]);
                highlightPath(nodes);
            }

            _checkPath->setChecked(curveData->_curveIntersection);
            _btnGroupPath->button(curveData->_curveXID)->setChecked(true);
        }


        if (curveData->_curveType == "时间-变量曲线" || curveData->_curveType == "路径")
        {
            _comboVariable->clear();
            _comboVariable->addItems(curveData->_curveVarList);
            _comboVariable->setCurrentText(curveData->_curveVar);
            _listComponent->clear();
            _listComponent->addItems(curveData->_curveComponentList);
            for (int i = 0; i < _listComponent->count(); ++i)
            {
                QListWidgetItem* item = _listComponent->item(i);
                if (item && curveData->_curveComponent.contains(item->text()))
                {
                    item->setSelected(true);
                }
            }

            if (curveData->_curveHaveLayer)
            {
                _listLayer->clear();
                _listLayer->addItems(curveData->_curveLayerList);
                for (int i = 0; i < _listLayer->count(); ++i)
                {
                    QListWidgetItem* item = _listLayer->item(i);
                    if (item && curveData->_curveLayer.contains(item->text()))
                    {
                        item->setSelected(true);
                    }
                }
            }
            else
            {
                _listLayer->setEnabled(false);
                _btnAllLayer->setEnabled(false);
                _btnNoneLayer->setEnabled(false);
                _btnReverseLayer->setEnabled(false);
            }

            if (curveData->_curveHaveComplex)
            {
                _checkReal->setEnabled(true);
                _checkImag->setEnabled(true);
                _checkMag->setEnabled(true);
                _checkPhase->setEnabled(true);

                for (QCheckBox* cb : _boxList)
                {
                    if (curveData->_curveComplexList.contains(cb->text()))
                        cb->setChecked(true);
                }
            }
            else
            {
                _checkReal->setEnabled(false);
                _checkImag->setEnabled(false);
                _checkMag->setEnabled(false);
                _checkPhase->setEnabled(false);
            }
        }

        //更新曲线
        if (curveData->_isCurveGenerated)
        {
            //显示曲线
            mCurveWindow::getInstance()->updateMultiCurves(curveData->_xValues, curveData->_yValues, PlotView::LineChart, curveData->_curveHeaders, true, true);
        }

        _comboCurveType->blockSignals(false);
        _comboPath->blockSignals(false);
        _comboVariable->blockSignals(false);
        _listComponent->blockSignals(false);
        _listLayer->blockSignals(false);
        _checkReal->blockSignals(false);
        _checkImag->blockSignals(false);
        _checkMag->blockSignals(false);
        _checkPhase->blockSignals(false);
        _checkMag->blockSignals(false);
        _lineEditFile->blockSignals(false);
    }

    void mPostCurvePanel::initUI()
    {
        //类型
        _comboCurveType->blockSignals(true);
        _comboCurveType->setCurrentText("时间-变量曲线");
        _comboCurveType->blockSignals(false);
        showTimeVarWidget();

        QStringList paths = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getAllPathNames();
        _comboPath->clear();
        _comboPath->addItems(paths);
        _comboPath->setCurrentIndex(0);

        _checkPath->setChecked(false);
        _btnGroupPath->button(1)->setChecked(true);

        //导入文件
        _lineEditFile->setText("");

        //复数默认选择
        blockCheckSig(true);
        for (auto bx : _boxList)
        {
            bx->setChecked(false);
            bx->setEnabled(false);
        }
        _checkMag->setChecked(true);
        blockCheckSig(false);

        //拾取
        _pickIds.clear();
        _labelSelectStatu->setText("当前未选择");
        _labelSelectStatu->setStyleSheet("color: red; font-style: italic;");
    }

    void mPostCurvePanel::blockCheckSig(bool open)
    {
        for (QCheckBox* cb : _boxList)
        {
            cb->blockSignals(open);
        }
    }

    void mPostCurvePanel::updateDisplayCurve()
    {
        PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
        if (curveData == nullptr)
            return;

        if (curveData->_curveList.size() == 0) return;
        QVector<QVector<double>> yvals;
        QStringList headers;
        for (int i = 0; i < curveData->_curveList.size(); i++)
        {
            if (curveData->_curveList[i].visible)
            {
                yvals.push_back(curveData->_yValues[i]);
                headers.push_back(curveData->_curveHeaders[i]);
            }
        }

        mCurveWindow::getInstance()->updateMultiCurves(curveData->_xValues, yvals, PlotView::LineChart, headers, true, true);
    }

    void mPostCurvePanel::showTableData()
    {
        PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
        if (curveData == nullptr)
            return;

        QList<int> visibleIdxs;
        QStringList headers;
        for (int i = 0; i < curveData->_curveList.size(); ++i) {
            if (curveData->_curveList[i].visible) {
                visibleIdxs.append(i);
                headers << curveData->_curveList[i].name;
            }
        }

        if (headers.size() == 0) return;

        int rowCount = curveData->_xValues.size() + 1;        // 第一行为表头
        int colCount = visibleIdxs.size() + 1;  // 第一列为x值，后面每列是visible曲线

        mDockLayoutManager::getInstance()->activateDock("Table");
        mTableDataWindow::getInstance()->setUseCurve(false);
        _tableWidget = mTableDataWindow::getInstance()->getTableWidget();

        _tableWidget->clear();
        _tableWidget->setRowCount(rowCount);
        _tableWidget->setColumnCount(colCount);

        // 设置表头
        _tableWidget->setItem(0, 0, new QTableWidgetItem("")); // 左上角空
        for (int j = 0; j < headers.size(); ++j) {
            _tableWidget->setItem(0, j + 1, new QTableWidgetItem(headers[j]));
        }

		// 填充x和visible y数据
		for (int i = 0; i < curveData->_xValues.size(); ++i) {
			_tableWidget->setItem(i + 1, 0, new QTableWidgetItem(MxFunctions::mNumberToString(curveData->_xValues[i])));
			for (int j = 0; j < visibleIdxs.size(); ++j) {
				int srcIdx = visibleIdxs[j];
				double y = (srcIdx < curveData->_yValues.size() && i < curveData->_yValues[srcIdx].size()) ? curveData->_yValues[srcIdx][i] : 0;
				_tableWidget->setItem(i + 1, j + 1, new QTableWidgetItem(MxFunctions::mNumberToString(y)));
			}
		}

        // 可选：自适应列宽
        _tableWidget->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        _tableWidget->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        _tableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    }

    void mPostCurvePanel::updateItemStatus()
    {
        PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
        if (curveData == nullptr)
            return;

        int phyID, caseID;
        getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveInfoByViewName(_curViewName, phyID, caseID);

        //更新模型树状态
        BrowserTreeStatus statu = curveData->getNodeStatu();
        mMechGlobalSignals::getInstance()->updatePostBrowserTreeStatus(CurveChildItem, phyID, caseID, statu);
    }

    void mPostCurvePanel::showTimeVarWidget()
    {
        _typeFold->removeAll();
        _typeFold->addRow(new QLabel("类型"), _comboCurveType);
        _comboCurveType->show();
        _typeFold->addRow(_widgetPick);
        _widgetPick->show();

        _xFold->show();
        _xFold->removeAll();
        _xFold->addRow(_labelData, _labelDataType);
        _labelData->show();
        _labelDataType->show();

        _yFold->show();
        _yFold->removeAll();
        _yFold->addRow(new QLabel("变量"), _comboVariable);
        _comboVariable->show();
        _yFold->addRow(new QLabel("分量"), _btnAllCompo, _btnNoneCompo, _btnReverseCompo);
        _btnAllCompo->show();
        _btnNoneCompo->show();
        _btnReverseCompo->show();
        _yFold->addRow(_listComponent);
        _listComponent->show();
        _yFold->addRow(new QLabel("层"), _btnAllLayer, _btnNoneLayer, _btnReverseLayer);
        _btnAllLayer->show();
        _btnNoneLayer->show();
        _btnReverseLayer->show();
        _yFold->addRow(_listLayer);
        _listLayer->show();
        _yFold->addRow(new QLabel("复数"), _checkReal, _checkImag, _checkMag, _checkPhase);
        _checkReal->show();
        _checkImag->show();
        _checkMag->show();
        _checkPhase->show();

        _typeFold->refreshLayout();
        _xFold->refreshLayout();
        _yFold->refreshLayout();
    }

    void mPostCurvePanel::showImportWidget()
    {
        _typeFold->removeAll();
        _typeFold->addRow(new QLabel("类型"), _comboCurveType);
        _comboCurveType->show();
        _typeFold->addRow(_labelFile, _lineEditFile, _btnFile);
        _labelFile->show();
        _lineEditFile->show();
        _btnFile->show();
        _labelPath->hide();
        _comboPath->hide();
        _btnPath->hide();

        _xFold->hide();
        _yFold->hide();

        _typeFold->refreshLayout();
        _xFold->refreshLayout();
        _yFold->refreshLayout();
    }

    void mPostCurvePanel::showPathWidget()
    {
        _typeFold->removeAll();
        _typeFold->addRow(new QLabel("类型"), _comboCurveType);
        _comboCurveType->show();
        _typeFold->addRow(_labelPath, _comboPath, _btnPath);
        _labelPath->show();
        _comboPath->show();
        _btnPath->show();
        _lineEditFile->hide();
        _btnFile->hide();
        _typeFold->addRow("",_checkPath);
        _checkPath->show();

        _xFold->removeAll();
        _xFold->show();
        _xFold->addRow(_widgetPath);
        _widgetPath->show();

        _yFold->removeAll();
        _yFold->show();
        _yFold->addRow(_labelCase, _comboCase);
        _labelCase->show();
        _comboCase->show();
        _yFold->addRow(_labelFrame, _comboFrame);
        _labelFrame->show();
        _comboFrame->show();
        _yFold->addRow(new QLabel("变量"), _comboVariable);
        _comboVariable->show();
        _yFold->addRow(new QLabel("分量"), _btnAllCompo, _btnNoneCompo, _btnReverseCompo);
        _btnAllCompo->show();
        _btnNoneCompo->show();
        _btnReverseCompo->show();
        _yFold->addRow(_listComponent);
        _listComponent->show();
        _yFold->addRow(new QLabel("层"), _btnAllLayer, _btnNoneLayer, _btnReverseLayer);
        _btnAllLayer->show();
        _btnNoneLayer->show();
        _btnReverseLayer->show();
        _yFold->addRow(_listLayer);
        _listLayer->show();
        _yFold->addRow(new QLabel("复数"), _checkReal, _checkImag, _checkMag, _checkPhase);
        _checkReal->show();
        _checkImag->show();
        _checkMag->show();
        _checkPhase->show();

        _typeFold->refreshLayout();
        _xFold->refreshLayout();
        _yFold->refreshLayout();
    }

    QVector<double> mPostCurvePanel::calPathCurveXvalues(QVector<QVector3D> vertexs, QString& type)
    {
        QVector<double> res;
        int size = vertexs.size();
        if (size == 1 || size == 0)
        {
            mGlobalSignals::getInstance()->outputMessageSig(2, QString("无法提取路径数据"), true);
        }

        int id = _btnGroupPath->checkedId();
        type = _btnGroupPath->checkedButton()->text();
        switch (id)
        {
        case 1:
        {
            res.push_back(0);
            //每小段路径x距离总和
            double pathXTotalDis = 0;
            for (int i = 1; i < size; i++)
            {
                double dis = abs(vertexs[i].x() - vertexs[i - 1].x());
                pathXTotalDis += dis;
                res.push_back(pathXTotalDis);
            }
            break;
        }
        case 2:
        {
            for (int i = 0; i < size; i++)
            {
                res.push_back(vertexs[i].x());
            }
            break;
        }
        case 3:
        {
            res.push_back(0);
            //每小段路径y距离总和
            double pathYTotalDis = 0;
            for (int i = 1; i < size; i++)
            {
                double dis = abs(vertexs[i].y() - vertexs[i - 1].y());
                pathYTotalDis += dis;
                res.push_back(pathYTotalDis);
            }
        }
        break;
        case 4:
        {
            for (int i = 0; i < size; i++)
            {
                res.push_back(vertexs[i].y());
            }
        }
        break;
        case 5:
        {
            res.push_back(0);
            //每小段路径Z距离总和
            double pathZTotalDis = 0;
            for (int i = 1; i < size; i++)
            {
                double dis = abs(vertexs[i].z() - vertexs[i - 1].z());
                pathZTotalDis += dis;
                res.push_back(pathZTotalDis);
            }
        }
        break;
        case 6:
        {
            for (int i = 0; i < size; i++)
            {
                res.push_back(vertexs[i].z());
            }
        }
        break;
        case 7:
        {
            res.push_back(0);
            //每小段路径距离总和
            double pathTotalDis = 0;
            for (int i = 1; i < size; i++)
            {
                double distance = vertexs[i].distanceToPoint(vertexs[i - 1]);
                pathTotalDis += distance;
                res.push_back(pathTotalDis);
            }
        }
        break;
        case 8:
        {
            res.push_back(0);
            //每小段路径距离之和
            QVector<double> pathTotalDistance;
            //计算总距离
            double totalDis = 0;
            for (int i = 1; i < size; i++)
            {
                double distance = vertexs[i].distanceToPoint(vertexs[i - 1]);
                totalDis += distance;
                pathTotalDistance.push_back(totalDis);
            }

            for (int j = 0; j < pathTotalDistance.size(); j++)
            {
                double ratio = pathTotalDistance[j] / totalDis;
                res.push_back(ratio);
            }
        }
        break;
        default:
            break;
        }
        return res;
    }

    void mPostCurvePanel::getPathCurveYvalues(QVector<int> ids)
    {
        //获取工况名称
        QString caseName = _comboCase->currentText();

        //获取变量、层、分量、复数
        QString name = _comboVariable->currentText();
        QStringList layers = getSelectedList(_listLayer);
        QStringList compos = getSelectedList(_listComponent);
        QStringList complexs = getCheckedComplex();

		// 标量变量没有分量，使用空分量占位以生成一条曲线
		if (compos.isEmpty() && _listComponent->count() == 0)
			compos << "";

		if (_listComponent->count() > 0 && compos.size() == 0)
		{
			mGlobalSignals::getInstance()->outputMessageSig(2, QString("没有选择分量!"), true);
			return;
		}

        if (_listLayer->count() > 0 && layers.size() == 0)
        {
            mGlobalSignals::getInstance()->outputMessageSig(2, QString("没有选择层!"), true);
            return;
        }

        if (_isComplex && complexs.size() == 0)
        {
            mGlobalSignals::getInstance()->outputMessageSig(2, QString("没有选择复数输出类型!"), true);
            return;
        }

        //获取帧
        QString fName;
        QString framestr = _comboFrame->currentText();
        if (framestr.contains(":"))
            fName = framestr.split(":").at(0);
        // P4-b 中稳组 T1 换源：帧显示名→帧号改吃 q。旧 getCaseFrameNumByFrameName
        // 按"工况+帧名"在全帧表换算；新侧显示名由 qFrameDisplayName 生成（帧名=
        // 工况内 1 起序号），回查=工况分组内显示名前缀比对。q 空=无桥会话（理论
        // 不可达，纯防御）——帧号集为空，后续读取不落值。
        std::set<int> frameIds;
        const auto q = MIOFile::findPostCorpusQuery(QString());
        const bool qReady = (q && q->valid());
        if (qReady)
        {
            for (const auto& g : qCaseGroups(*q))
            {
                if (g.first != caseName)
                    continue;
                for (int f : g.second)
                {
                    if (qFrameDisplayName(*q, f).split(":").value(0) == fName)
                        frameIds.insert(f);
                }
            }
        }

        QHash<QString, QHash<int, double>> tempContainerD;
        QHash<QString, QHash<int, float>> tempContainerF;

        CurveKey curveKey;
        QList<CurveKey> idCurves = curveKey.generateCurveKeys(compos, layers, complexs);

        // 读取曲线数据
        // P4-b 中稳组 T1 换源：mxdb 新链（getDataFlag 真）读链改 q 即席
        // 读（帧×分量/层/复部组合），mIMxdbFile1::readIDVarCurve 生产调用点删除；
        // 曲线名与取值序逐字复刻旧链（"ID-<变量>_<分量-层-复部>-f<帧号>"，另对
        // 分量空占位的标量变量按旧链再落一条 "ID-<号>_<变量>-f" 别名曲线）。
        // 位移族例外（修复波）：valueAt 恒空，分流走 node().displacement(f) 取
        // R 部（口径见 mPostCorpusUiHelpers displacementCurveValue 注，known-diff H）。
        // else 分支（mMxdbThread=旧格式 201/202 与 native/vtk 分派）留守；
        // getFile/getDataFlag 两读点随之留守（仅剩该分派消费）。
        QString postPathName;   // X1 件2：路径源换帧表首帧文件（_postInitFiles 通道同源）
        {
            QVector<MIOFile::MxFrameEntryInfo> ft;
            if (MIOFile::findPostFrameTable(QString(), ft))   // X1 件2：空名=首条会话（本函数无点名语境）
                for (const auto& e : ft)
                    if (!e.file.isEmpty()) { postPathName = e.file; break; }
        }
        if (true)   // X1 件2：新格式恒真（旧格式分派随断供亡）
        {
            if (qReady)
            {
                // 变量域决定值键：节点域=连续号（真实号经 node().continuousId()
                // 换算），单元域=真实单元号（拾取号直用）；位移族走真实号直取
                const postbridge::FrameVariableMetadata* entry0 = qFirstVariableEntry(*q, name);
                const int varType = (entry0 != nullptr) ? entry0->varType : -1;
                const bool dispFamily = isDisplacementFamily(name, entry0);
                QHash<int, int> cidOf;
                if (varType == 0 && !dispFamily)
                    for (int id : ids)
                        cidOf.insert(id, q->node(id).continuousId());

                QVector<QString> cnameOrder; // 曲线名首见序（消费方 getCurveDatas 按名序取值）
                for (int f : frameIds)
                {
                    // 帧须属该工况且有该变量（过滤判定与旧链相同：工况/帧过滤+变量在场）
                    const postbridge::FrameMetadata* fm = q->frames().metadata(f);
                    if (fm == nullptr || QString::fromStdString(fm->caseName) != caseName)
                        continue;
                    const postbridge::FrameVariableMetadata* entry = qVariableEntry(*q, f, name);
                    if (entry == nullptr)
                        continue;
                    for (const CurveKey& ck : idCurves)
                    {
                        if (dispFamily && entry->varType == 0)
                        {
                            // 位移族：分量/复部经 R 部 Vec3 折算；分量空占位的
                            // 别名曲线同口径落一条（值=槽 0，与旧链取 val[0] 的判定相同）
                            for (int id : ids)
                            {
                                const MxPostStruct::Vec3 d = q->node(id).displacement(f);
                                double v = 0.0;
                                if (!displacementCurveValue(*entry, ck, d, v))
                                    continue;
                                const QString cname = QString("ID-%1_%2-f%3").arg(name).arg(ck.toString()).arg(f);
                                tempContainerD[cname].insert(id, v);
                                if (!cnameOrder.contains(cname))
                                    cnameOrder.append(cname);
                            }
                            if (ck.component.isEmpty())
                            {
                                for (int id : ids)
                                {
                                    const MxPostStruct::Vec3 d = q->node(id).displacement(f);
                                    double v = 0.0;
                                    if (!displacementCurveValue(*entry, ck, d, v))
                                        continue;
                                    const QString alias = QString("ID-%1_%2-f%3")
                                        .arg(id).arg(name).arg(ck.toString()).arg(f);
                                    tempContainerD[alias].insert(id, v);
                                    if (!cnameOrder.contains(alias))
                                        cnameOrder.append(alias);
                                }
                            }
                            continue;
                        }
                        const auto rows = q->valueAt(f, name.toStdString(),
                            ck.component.toStdString(), ck.layer.toStdString(),
                            ck.cplx.toStdString()).rows();
                        QHash<int, float> rowOf;
                        for (const auto& kv : rows)
                            rowOf.insert(kv.first, kv.second);

                        const QString cname = QString("ID-%1_%2-f%3").arg(name).arg(ck.toString()).arg(f);
                        for (int id : ids)
                        {
                            const int key = (varType == 0) ? cidOf.value(id, -1) : id;
                            if (key < 0 || !rowOf.contains(key))
                                continue;
                            tempContainerD[cname].insert(id, double(rowOf.value(key)));
                            if (!cnameOrder.contains(cname))
                                cnameOrder.append(cname);
                        }
                        // 标量变量（分量空占位）旧链额外落一条别名曲线（串式与
                        // 取值照旧链复刻，多余的 .arg 旧链就忽略、同样保留）
                        if (ck.component.isEmpty())
                        {
                            const auto aliasRows = q->valueAt(f, name.toStdString(),
                                std::string(), ck.layer.toStdString(),
                                std::string()).rows();
                            QHash<int, float> aliasOf;
                            for (const auto& kv : aliasRows)
                                aliasOf.insert(kv.first, kv.second);
                            for (int id : ids)
                            {
                                const int key = (varType == 0) ? cidOf.value(id, -1) : id;
                                if (key < 0 || !aliasOf.contains(key))
                                    continue;
                                const QString alias = QString("ID-%1_%2-f%3")
                                    .arg(id).arg(name).arg(ck.toString()).arg(f);
                                tempContainerD[alias].insert(id, double(aliasOf.value(key)));
                                if (!cnameOrder.contains(alias))
                                    cnameOrder.append(alias);
                            }
                        }
                    }
                }
                _curveNames = cnameOrder.toList();

            }
        }
        else
        {
            // 留守分支：旧格式 201/202（mMxdbThread）与 native/vtk 分派仍走旧链
            mMxdbThread* mxdbReader = new mMxdbThread(postPathName, this);
            mxdbReader->readIDVarCurve(postPathName, name, idCurves, ids, frameIds, _curveNames, tempContainerD, tempContainerF, caseName);
            delete mxdbReader;
            mxdbReader = nullptr;
        }

        //生成Y值
        if (tempContainerD.size() > 0)
        {
            for (QString cname : _curveNames)
            {
                QVector<double> yval;
                for (auto it = ids.begin(); it != ids.end(); ++it)
                {
                    yval.append(tempContainerD.value(cname).value(*it));
                }
                _YValuesD.insert(cname, yval);
            }
        }

        if (tempContainerF.size() > 0)
        {
            for (QString cname : _curveNames)
            {
                QVector<float> yval;
                for (auto it = ids.begin(); it != ids.end(); ++it)
                {
                    yval.append(tempContainerF.value(cname).value(*it));
                }
                _YValuesF.insert(cname, yval);
            }
        }
    }

    void mPostCurvePanel::highlightPath(QVector<int> pathIDs, bool isIntersect)
    {
        // X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
        return;
    }

    void mPostCurvePanel::clearhighlight()
    {
        if (!getCVM) return;
        REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
        if (postRend == nullptr) return;

        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        // S5 新门面：清空临时标注=G5 TempMark 整面替换为空（缺省空 nodes/lines，空集重置）
        mxr::TempMarkParams tempMark;
        postRender->addObject(tempMark);
        postRender->updateHighLightRender();

        auto fontRender = postRend->getFontRender();
        fontRender->clearCommonFont("PathID");
        postRend->updatePaint();
    }

    void mPostCurvePanel::slot_chooseCurveType(const QString& type)
    {
        PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
        if (curveData == nullptr)
            return;
        curveData->_curveType = type;

        // P4-b 中稳组 T1 换源：此函数原先无空库守卫直接解引用 _postDB；换源后
        // q 领取前先补判空（其余槽函数同款防御，不改变既有可达路径行为）
        // X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
        return;
    }

    void mPostCurvePanel::slot_changeCaseName(const QString& caseName)
    {
        PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
        if (curveData == nullptr)
            return;
        curveData->_curveCase = caseName;

        // X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
        return;
    }

    void mPostCurvePanel::slot_chooseFrame(const QString& frame)
    {
        PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
        if (curveData == nullptr)
            return;
        curveData->_curveFrame = frame;

        //获取该帧的变量
        QString fName;
        if (frame.contains(":"))
            fName = frame.split(":").at(0);
        // P4-b 中稳组 T1 换源：帧显示名→帧号改 q（工况分组内显示名前缀回查，
        // 未命中取 -1，与旧口判定相同）；该帧变量表改 metadata(f)->variables 名直读；
        // 节点变量过滤的类型判定改 qVariableEntry 条目 varType 字段。
        // q 空=无桥会话（理论不可达，纯防御）——帧号取不到，变量表为空。
        int fi = -1;
        QStringList vnames;
        const auto q = MIOFile::findPostCorpusQuery(QString());
        const bool qReady = (q && q->valid());
        if (qReady)
        {
            for (const auto& g : qCaseGroups(*q))
            {
                if (g.first != _comboCase->currentText())
                    continue;
                for (int f : g.second)
                {
                    if (qFrameDisplayName(*q, f).split(":").value(0) == fName)
                    {
                        fi = f;
                        break;
                    }
                }
            }
            const postbridge::FrameMetadata* fm = (fi > 0) ? q->frames().metadata(fi) : nullptr;
            if (fm != nullptr)
            {
                for (const auto& v : fm->variables)
                    vnames << QString::fromStdString(v.name);
            }
        }

        QStringList varlist;
        //判断是否为节点变量
        for (auto var : vnames)
        {
            const postbridge::FrameVariableMetadata* entry =
                qReady ? qVariableEntry(*q, fi, var) : nullptr;
            const int type = (entry != nullptr) ? entry->varType : -1;
            if (type == 0)
            {
                varlist.append(var);
            }
        }

        if (varlist.size() != 0)
        {
            _comboVariable->blockSignals(true);
            _comboVariable->clear();
            _comboVariable->blockSignals(false);
            _comboVariable->addItems(varlist);
            _comboVariable->setEnabled(true);
        }
        else
        {
            _comboVariable->clear();
            _comboVariable->setEnabled(false);

            curveData->_curveHaveComponent = false;
            _listComponent->setEnabled(false);
            _btnAllCompo->setEnabled(false);
            _btnNoneCompo->setEnabled(false);
            _btnReverseCompo->setEnabled(false);

            curveData->_curveHaveLayer = false;
            _listLayer->setEnabled(false);
            _btnAllLayer->setEnabled(false);
            _btnNoneLayer->setEnabled(false);
            _btnReverseLayer->setEnabled(false);

            curveData->_curveHaveComplex = false;
            _isComplex = false;
            _checkReal->setEnabled(false);
            _checkImag->setEnabled(false);
            _checkMag->setEnabled(false);
            _checkPhase->setEnabled(false);
        }
    }

    void mPostCurvePanel::slot_chooseVariable(const QString& var)
    {
        //存储界面数据
        PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
        if (curveData == nullptr)
            return;
        curveData->_curveVar = var;

		// X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
    }

    void mPostCurvePanel::slot_selectedCompoChanged()
    {
        PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
        if (curveData == nullptr)
            return;

        // X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
        return;
    }

    void mPostCurvePanel::slot_selectedLayerChanged()
    {
        PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
        if (curveData == nullptr)
            return;

        //获取选择的层
        QStringList layers = getSelectedList(_listLayer);
        curveData->_curveLayer = layers;

        updateItemStatus();
    }

    void mPostCurvePanel::slot_selectAll()
    {
        QPushButton* pb = qobject_cast<QPushButton*>(sender());
        if (pb == nullptr) return;

        if (pb == _btnAllCompo)
        {
            for (int i = 0; i < _listComponent->count(); ++i)
            {
                _listComponent->item(i)->setSelected(true);
            }
        }
        if (pb == _btnAllLayer)
        {
            for (int i = 0; i < _listLayer->count(); ++i)
            {
                _listLayer->item(i)->setSelected(true);
            }
        }
    }

    void mPostCurvePanel::slot_selectNone()
    {
        QPushButton* pb = qobject_cast<QPushButton*>(sender());
        if (pb == nullptr) return;

        if (pb == _btnNoneCompo)
        {
            for (int i = 0; i < _listComponent->count(); ++i)
            {
                _listComponent->item(i)->setSelected(false);
            }
        }
        if (pb == _btnNoneLayer)
        {
            for (int i = 0; i < _listLayer->count(); ++i)
            {
                _listLayer->item(i)->setSelected(false);
            }
        }
    }

    void mPostCurvePanel::slot_selectReverse()
    {
        QPushButton* pb = qobject_cast<QPushButton*>(sender());
        if (pb == nullptr) return;

        if (pb == _btnReverseCompo)
        {
            for (int i = 0; i < _listComponent->count(); ++i)
            {
                QListWidgetItem* item = _listComponent->item(i);
                item->setSelected(!item->isSelected());
            }
        }
        if (pb == _btnReverseLayer)
        {
            for (int i = 0; i < _listLayer->count(); ++i)
            {
                QListWidgetItem* item = _listLayer->item(i);
                item->setSelected(!item->isSelected());
            }
        }
    }

    void mPostCurvePanel::slot_addPick()
    {
        PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
        if (curveData == nullptr)
            return;

        QPushButton* pb = qobject_cast<QPushButton*>(sender());
        if (pb == nullptr) return;

        if (pb == _btnReplace)
            _pickIds.clear();

        std::vector<MeshSelectInfoData> res;
        int num = 0;
        //获取拾取模式
        PickDataType pickDataType = getCVM->getPostPickDataType(num);
        if (pickDataType != PickDataType::Node && pickDataType != PickDataType::Element)
        {
            return;
        }

        if (num == 0) return;

        int count = 0;
        QString type;
        if (_varType == 0)
        {
            type = "节点";
            res = getCVM->getPostRenderWidget()->getSelectionContainer()->getMeshSelectData()->getSelectDataByType(SelectionInfoType::MeshNode);
            count = res.size() + _pickIds.size();

        }
        else
        {
            type = "单元";
            res = getCVM->getPostRenderWidget()->getSelectionContainer()->getMeshSelectData()->getSelectDataByType(SelectionInfoType::MeshElement);
            count = res.size() + _pickIds.size();
        }

        getCVM->clearPick();
        if (count == 0)
        {
            _labelSelectStatu->setText("当前未选择");
            _labelSelectStatu->setStyleSheet("color: red; font-style: italic;");
        }
        else
        {
            _labelSelectStatu->setText(QString("已选择%1个%2").arg(count).arg(type));
            _labelSelectStatu->setStyleSheet("color: black; font-weight: bold;");
        }

        for (auto r : res)
        {
            _pickIds.push_back(r.data_id.element_id);
        }

        curveData->_curvePickIds = _pickIds;
        updateItemStatus();
    }

    void mPostCurvePanel::slot_clearPick()
    {
        PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
        if (curveData == nullptr)
            return;

        _pickIds.clear();
        _labelSelectStatu->setText("当前未选择");
        _labelSelectStatu->setStyleSheet("color: red; font-style: italic;");
        getCVM->clearPick();

        curveData->_curvePickIds = _pickIds;
        updateItemStatus();
    }

    void mPostCurvePanel::slot_checkedChange()
    {
        PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
        if (curveData == nullptr)
            return;

        QStringList complexs = getCheckedComplex();
        curveData->_curveComplexList = complexs;
        updateItemStatus();
    }

    void mPostCurvePanel::slot_chooseCurveFile()
    {
        PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
        if (curveData == nullptr)
            return;

        QString dfdir = MAppConfiguration::mAppConfiguration::getInstance()->_workingDir;
        // 导入CSV文件类型默认选中 CSV 过滤器（过滤器列表首个为默认选中项）
        QString filter = (curveData->_curveType == "导入CSV文件")
            ? QString("CSV File(*.csv);;Text File(*.txt);;MxH File(*.mxh)")
            : QString("Text File(*.txt);;CSV File(*.csv);;MxH File(*.mxh)");
        QString filename = QFileDialog::getOpenFileName(this, QString("打开文件"), dfdir, filter);

		if (filename.isEmpty())	return;
		_lineEditFile->setText(filename);
		curveData->_curveFilePath = filename;
		updateItemStatus();
	}

    bool mPostCurvePanel::loadCurveFile(const QString& filePath, QString& errMsg)
    {
        PostData::mPostCurveData* curveData = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
        QString canonicalPath = QFileInfo(filePath).canonicalFilePath();
        if (canonicalPath.isEmpty())
        {
            errMsg = QString("导入CSV文件失败: 文件不存在或路径无效，请重新选择文件!");
            return false;
        }

        if (curveData->_curveDataCache.contains(canonicalPath))
            return true;

        QFile file(canonicalPath);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        {
            errMsg = QString("导入CSV文件失败: 无法打开文件，请检查文件权限!");
            return false;
        }

        QTextStream in(&file);
        QString headerLine = in.readLine();
        if (headerLine.isEmpty())
        {
            errMsg = QString("导入CSV文件失败: 文件内容为空!");
            return false;
        }

        // 自动检测分隔符
        QStringList headers;
        int tabCount = headerLine.count('\t');
        int commaCount = headerLine.count(',');
        if (tabCount >= commaCount)
            headers = headerLine.split('\t');
        else
            headers = headerLine.split(',');

        // 清理列名
        QStringList colNames;
        for (const QString& h : headers) {
            QString trimmed = h.trimmed();
            if (!trimmed.isEmpty())
                colNames << trimmed;
        }
        int colCount = colNames.size();
        if (colCount == 0)
        {
            errMsg = QString("导入CSV文件失败: 文件头格式错误，未识别到有效的列名!");
            return false;
        }

        // 初始化数据容器
        QHash<QString, QVector<double>> columnsData;
        for (const QString& name : colNames)
            columnsData[name] = QVector<double>();

        // 解析行
        int lineNumber = 1;
        while (!in.atEnd()) {
            QString line = in.readLine().trimmed();
            lineNumber++;
            if (line.isEmpty()) continue;

            QStringList parts = (tabCount >= commaCount) ? line.split('\t') : line.split(',');
            if (parts.size() < colCount) {
                qWarning() << "Line" << lineNumber << "column mismatch";
                continue;
            }

            for (int i = 0; i < colCount; ++i) {
                bool ok = false;
                double val = parts[i].trimmed().toDouble(&ok);
                columnsData[colNames[i]].append(ok ? val : std::numeric_limits<double>::quiet_NaN());
            }
        }

        // 检查是否解析到有效数值（全是非数字内容视为文件格式错误）
        bool hasData = false;
        for (const auto& vec : columnsData) {
            for (double v : vec) {
                if (!std::isnan(v)) { hasData = true; break; }
            }
            if (hasData) break;
        }
        if (!hasData)
        {
            errMsg = QString("导入CSV文件失败: 未解析到有效的数值数据，请检查文件格式(应为带表头的数值型表格数据)!");
            return false;
        }

        curveData->_curveDataCache[canonicalPath] = columnsData;

        return true;
    }

	void mPostCurvePanel::slot_readCurveFile(QString filename, QStringList& curveNames, QVector<double>& xValue, QVector<QVector<double>>& yValue)
	{
		//获取曲线名称
		QFile txtfile(filename);
		QStringList list = filename.split('/');
		if (list.size() <= 0)
			return;

        QString fileText = list[list.size() - 1];
        QTextCodec* codeC = QTextCodec::codecForName("UTF-8");
        if (txtfile.exists())
        {
            txtfile.open(QIODevice::ReadOnly | QIODevice::Text);

            //临时变量
            QString linestr;
            QStringList linelist;

            //读取曲线名
            linestr = codeC->toUnicode(txtfile.readLine().simplified());
            if (linestr.contains("*Type1", Qt::CaseInsensitive))
            {
                if (linestr.contains("*Type1", Qt::CaseInsensitive))
                {
                    linestr = codeC->toUnicode(txtfile.readLine().simplified());

                }

                while (!txtfile.atEnd())
                {
                    if (linestr.contains("Title", Qt::CaseInsensitive))
                    {
                        //曲线标题
                        QString title = linestr.split("=").at(1).simplified();
                        linestr = codeC->toUnicode(txtfile.readLine().simplified());
                    }
                    else
                    {
                        linelist = linestr.split(",");

                        for (QString str : linelist)
                        {
                            if (str.trimmed() == "")
                                continue;
                            curveNames.append(str.trimmed());
                        }

                        //读取坐标轴标题
                        linestr = codeC->toUnicode(txtfile.readLine().simplified());
                        linelist = linestr.split(",");
                        QString xTitle;
                        QStringList yTitles{};
                        for (int i = 0; i < linelist.size(); ++i)
                        {
                            if (i == 0)
                            {
                                xTitle = linelist.at(0);
                            }
                            else
                            {
                                yTitles.append(linelist.at(i).simplified());
                            }
                        }

                        int ncurve = curveNames.size();
                        QVector<QVector<double>> tempVectors;
                        QVector<double> xValues{};
                        int flag = 0;
                        while (!txtfile.atEnd())
                        {
                            linestr = codeC->toUnicode(txtfile.readLine().simplified());
                            if (linestr.isEmpty())
                            {
                                continue;
                            }
                            linelist = linestr.split(",");

                            //存储X数据
                            double xval = 0;
                            QString valstr = linelist.at(0).simplified();
                            if (!valstr.isEmpty())
                            {
                                xval = valstr.toDouble();
                            }
                            xValues.append(xval);

                            //存储Y数据
                            int n = linelist.size();
                            for (int i = 1; i < n; ++i)
                            {
                                double yval = 0;
                                QString str = linelist.at(i).simplified();
                                if (!str.isEmpty())
                                {
                                    yval = str.toDouble();
                                }

                                QVector<double> yvalvec;
                                if (flag > 0)
                                {
                                    yvalvec = tempVectors.at(i - 1);
                                    yvalvec.append(yval);
                                    tempVectors.replace(i - 1, yvalvec);
                                }
                                else
                                {
                                    yvalvec.append(yval);
                                    tempVectors.append(yvalvec);
                                }
                            }
                            //若该行数据缺失，则补0
                            for (int i = n; i < ncurve + 1; ++i)
                            {
                                QVector<double> yvalvec;
                                if (flag > 0)
                                {
                                    yvalvec = tempVectors.at(i - n);
                                    yvalvec.append(0);
                                    tempVectors.replace(i - n, yvalvec);
                                }
                                else
                                {
                                    yvalvec.append(0);
                                    tempVectors.append(yvalvec);
                                }
                            }

                            //标识+1
                            ++flag;
                        }
                        //存储数据
                        QVector<QVector<double>> yValues{};
                        for (int i = 0; i < ncurve; ++i)
                        {
                            yValues.append(tempVectors.at(i));
                        }
                        xValue = xValues;
                        yValue = yValues;
                    }
                }
            }
            else
            {
                QString title = linestr;
                linestr = codeC->toUnicode(txtfile.readLine().simplified());
                while (!txtfile.atEnd())
                {
                    linelist = linestr.split(" ");

                    QStringList yTitles{};
                    int index = 0;
                    for (QString str : linelist)
                    {
                        if (str.trimmed() == "")
                            continue;
                        if (index == 0)
                        {
                            QString xTitle = str;
                        }
                        else
                        {
                            curveNames.append(str.trimmed());
                            yTitles.append(str.simplified());
                        }
                        ++index;
                    }
                    const int ncurve = curveNames.size();
                    QVector<QVector<double>> tempVectors;
                    QVector<double> xValues{};
                    int flag = 0;
                    while (!txtfile.atEnd())
                    {
                        linestr = codeC->toUnicode(txtfile.readLine().simplified());
                        if (linestr.isEmpty())
                        {
                            continue;
                        }
                        linelist = linestr.split(" ");

                        //存储X数据
                        double xval = 0;
                        QString valstr = linelist.at(0).simplified();
                        if (!valstr.isEmpty())
                        {
                            xval = valstr.toDouble();
                        }
                        xValues.append(xval);

                        //存储Y数据
                        int n = linelist.size();
                        for (int i = 1; i < n; ++i)
                        {
                            double yval = 0;
                            QString str = linelist.at(i).simplified();
                            if (!str.isEmpty())
                            {
                                yval = str.toDouble();
                            }

                            QVector<double> yvalvec;
                            if (flag > 0)
                            {
                                yvalvec = tempVectors.at(i - 1);
                                yvalvec.append(yval);
                                tempVectors.replace(i - 1, yvalvec);
                            }
                            else
                            {
                                yvalvec.append(yval);
                                tempVectors.append(yvalvec);
                            }
                        }
                        //若该行数据缺失，则补0
                        for (int i = n; i < ncurve + 1; ++i)
                        {
                            QVector<double> yvalvec;
                            if (flag > 0)
                            {
                                yvalvec = tempVectors.at(i - n);
                                yvalvec.append(0);
                                tempVectors.replace(i - n, yvalvec);
                            }
                            else
                            {
                                yvalvec.append(0);
                                tempVectors.append(yvalvec);
                            }
                        }

                        //标识+1
                        ++flag;
                    }
                    //存储数据
                    QVector<QVector<double>> yValues{};
                    for (int i = 0; i < ncurve; ++i)
                    {
                        yValues.append(tempVectors.at(i));
                    }
                    xValue = xValues;
                    yValue = yValues;
                }
            }
        }
    }

    void mPostCurvePanel::slot_generateCurve()
    {
        // X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
        return;
	}

    void mPostCurvePanel::slot_exportCurve()
    {
        // X1 件2（mPostDataBase 退役）：成员 db 句柄自 1d-D 折回坍缩起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
        return;
    }

    PostData::mPostCurveData* mPostCurvePanel::getCurveData()
    {
        return getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getCurveData(_curViewName);
    }

    void mPostCurvePanel::hideEvent(QHideEvent* event)
    {
        clearhighlight();
    }

}
