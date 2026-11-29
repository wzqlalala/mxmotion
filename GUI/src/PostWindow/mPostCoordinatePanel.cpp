#include "mPostCoordinatePanel.h"
#include "mPostCoordinatePoints.h"


//MxFunctions 公共控件（PostWindow 隔离禁令下以库内控件组合替代前处理
//mPointPickerWidget/mDirectionSelectorWidget——两者均在 MainWindow 模块下）
#include "mChoiceGroup.h"
#include "mCheckComboBox.h"
#include "mGroupBox.h"
#include "mGeneralPickButton.h"
#include "mAxisCoordRow.h"
#include "UiMetrics.h"
#include "mAppConfiguration.h"
#include "mGlobalSignals.h"

//GUI 公共
#include "mMechGlobalSignals.h"     //createUpdateCoordinateSig（树"坐标系"分支重建总线）

//P2 视口拾取与轴符号渲染（标签/量测面板同款链路）
#include "mViewportModelManager.h"          // getCVM/VMManager
#include "mViewportModel.h"                 // viewportPrivate/ViewportPost3D
#include "mxr/view/REBUILD_PostRend.h"
#include "mxr/view/PostSelectionCalculator.h"
#include "mxr/label/SymbolDescription.h"    // Arrow_Font_Axis_Implicit
#include "mxr/label/mSymbolController.h"
#include "mxr/view/mShapeRender.h"         // mCommonShapeRender（定义点标记）
#include "mPostGUIData.h"                   // guidata->_cloudFrame（拾取取值帧）
#include "mIMxdbFileNewChain.h"             // MIOFile::findPostCorpusQuery（节点参考坐标）
#include "PostBridge/PostCorpusQuery.h"     // q 薄壳完整定义（node/position；云图同源）

//QT
#include <QLineEdit>
#include <QLabel>
#include <QCheckBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QFormLayout>
#include <QTimer>

namespace
{
    //当前语言（0=中文，对齐 MAppConfiguration::_language 口径）
    bool isCN()
    {
        return MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
    }

    //全局单位轴（方向行"全局X/Y/Z轴"档位的矢量取值）
    const QVector3D kUnitAxes[3] = { QVector3D(1, 0, 0), QVector3D(0, 1, 0), QVector3D(0, 0, 1) };

    //方向行自定义矢量三格取值（档位无关原样读；反向不在此应用，存储与回填解耦）
    QVector3D axisCoordValue(MxFunctions::mAxisCoordRow* coord)
    {
        if (coord == nullptr)
            return QVector3D();
        double x = 0, y = 0, z = 0;
        coord->values(x, y, z);
        return QVector3D(float(x), float(y), float(z));
    }

    //定义点标记的屏幕像素尺寸（mCommonShapeRender::appendPoint 的 size；圆点、不做深度
    //检测，被模型挡住的定义点也要看得见）与白描边外扩量
    const float kPointMarkerSize = 10.0f;
    const float kPointHaloWidth = 5.0f;
}

namespace PostWindow
{
    /*
    * ============================ 组合行 ============================
    */

    void mPostCoordinatePanel::PointRow::setCoord(const QVector3D& v)
    {
        if (coord)
            coord->setValues(v.x(), v.y(), v.z());
    }

    QVector3D mPostCoordinatePanel::PointRow::coordValue() const
    {
        if (coord == nullptr)
            return QVector3D();
        double x = 0, y = 0, z = 0;
        coord->values(x, y, z);
        return QVector3D(float(x), float(y), float(z));
    }

    QVector3D mPostCoordinatePanel::DirRow::vectorValue() const
    {
        const int idx = combo ? combo->currentIndex() : 0;
        QVector3D v;
        if (idx >= 0 && idx < 3)
        {
            v = kUnitAxes[idx];
        }
        else if (coord)
        {
            double x = 0, y = 0, z = 0;
            coord->values(x, y, z);
            v = QVector3D(float(x), float(y), float(z));
        }
        if (reverse && reverse->isChecked())
            v = -v;
        return v;
    }

    /*
    * ============================ 构造 ============================
    */

    mPostCoordinatePanel::mPostCoordinatePanel(QWidget* parent) : mPanelBase(parent)
    {
        setupUI();
        connectUI();

        //初始定义方式=三点（原型口径）：归位行显隐/标题/快速创建行
        updatePosFoldLayout();

        //语言切换全量刷新（构造后按当前语言重发一遍文案，保证非中文环境首帧正确）
        connect(MxFunctions::mGlobalSignals::getInstance(), SIGNAL(updateTranslator(int)),
            this, SLOT(slot_changeLanguage(int)));
        slot_changeLanguage(MAppConfiguration::mAppConfiguration::getInstance()->_language);

        //Esc 退出拾取武装态（resetPickArmedState 内经 applyPickFilterState 落视口 PickNothing）
        bindShortcut(Qt::Key_Escape, [this]() { resetPickArmedState(false); });
    }

    void mPostCoordinatePanel::setupUI()
    {
        _mainLayout = new QVBoxLayout(this);
        _mainLayout->setContentsMargins(4, 6, 4, 0);
        _mainLayout->setSpacing(MxFunctions::UiMetrics::rowGap());

        /* ========== 基本信息折叠框 ========== */
        _foldBasic = new FoldSection(QStringLiteral(u"基本信息"), this);

        // 名称（默认名随新建生成；空名红框校验，重名校验待功能接入补）
        _nameEdit = new QLineEdit(this);
        _nameEdit->setObjectName(QStringLiteral("coordNameEdit"));
        _nameEdit->setPlaceholderText(QStringLiteral(u"坐标系名称"));
        _nameLabel = new PanelLabel(QStringLiteral(u"名称"));
        _foldBasic->addRow(_nameLabel, _nameEdit);

        // 名称校验错误行（名称下方跨列，按需插拔不占行位）
        _nameErrorLabel = new QLabel(this);
        _nameErrorLabel->setObjectName(QStringLiteral("coordNameError"));
        _nameErrorLabel->setStyleSheet(QStringLiteral("color:#d95151;font-size:11px;"));
        _foldBasic->addRow(_nameErrorLabel);
        _foldBasic->setRowVisible(_nameErrorLabel, false);

        // 类型（直角/柱/球；离散坐标系不在后处理常规类型之列）
        _comboType = new MxFunctions::mCheckComboBox(this);
        _comboType->setObjectName(QStringLiteral("coordTypeCombo"));
        _comboType->addItems({ QStringLiteral(u"直角坐标系"), QStringLiteral(u"柱坐标系"), QStringLiteral(u"球坐标系") });
        _typeLabel = new PanelLabel(QStringLiteral(u"类型"));
        _foldBasic->addRow(_typeLabel, _comboType);

        // 定义方式（三点/基准轴）
        _defineChoice = new MxFunctions::mChoiceGroup({ QStringLiteral(u"三点"), QStringLiteral(u"基准轴") }, this);
        _defineLabel = new PanelLabel(QStringLiteral(u"定义方式"));
        _foldBasic->addRow(_defineLabel, _defineChoice);

        /*
        * 快速创建（默认勾选：拾取到点自动应用并接力下一个拾取）：
        * 跨列行内按 标签列宽+列间距 缩进，与定义方式 mChoiceGroup 左对齐
        */
        _quickCreate = new QCheckBox(QStringLiteral(u"快速创建"), this);
        _quickCreate->setObjectName(QStringLiteral("coordQuickCreate"));
        _quickCreate->setToolTip(QStringLiteral(u"拾取到点后自动应用，并按 原点→轴正向点→平面点 接力"));
        _quickCreate->setChecked(true);
        _quickRow = new QWidget(this);
        _quickRow->setObjectName(QStringLiteral("coordQuickRow"));
        QHBoxLayout* quickLay = new QHBoxLayout(_quickRow);
        quickLay->setContentsMargins(0, 0, 0, 0);
        quickLay->setSpacing(0);
        quickLay->addSpacing(MxFunctions::UiMetrics::labelWidth() + MxFunctions::UiMetrics::columnGap());
        quickLay->addWidget(_quickCreate);
        _foldBasic->addRow(_quickRow);

        m_foldWidgets.append(_foldBasic);
        _mainLayout->addWidget(_foldBasic);

        /* ========== 位置与方向折叠框 ========== */
        _foldPos = new FoldSection(QStringLiteral(u"位置与方向"), this);

        // 坐标系主轴（X/Y/Z 轴，仅直角显示；柱/球固定 Z 为主轴）
        _mainAxisChoice = new MxFunctions::mChoiceGroup({ QStringLiteral(u"X轴"), QStringLiteral(u"Y轴"), QStringLiteral(u"Z轴") }, this);
        _mainAxisChoice->setObjectName(QStringLiteral("coordMainAxis"));
        _mainAxisLabel = new PanelLabel(QStringLiteral(u"坐标系主轴"));
        _foldPos->addRow(_mainAxisLabel, _mainAxisChoice);

        // 第二个轴（基准轴方式；选项随坐标系主轴联动为其余两轴）
        _secondAxisChoice = new MxFunctions::mChoiceGroup({ QStringLiteral(u"Y轴"), QStringLiteral(u"Z轴") }, this);
        _secondAxisChoice->setObjectName(QStringLiteral("coordSecondAxis"));
        _secondAxisLabel = new PanelLabel(QStringLiteral(u"第二个轴"));
        _foldPos->addRow(_secondAxisLabel, _secondAxisChoice);

        // 参考平面（XOY/XOZ，三点方式；选项随主轴联动）
        _planeChoice = new MxFunctions::mChoiceGroup({ QStringLiteral(u"XOY"), QStringLiteral(u"XOZ") }, this);
        _planeChoice->setObjectName(QStringLiteral("coordPlane"));
        _planeLabel = new PanelLabel(QStringLiteral(u"参考平面"));
        _foldPos->addRow(_planeLabel, _planeChoice);

        // 点拾取组合行（外层 mGroupBox 标题=业务名，随类型/主轴联动）
        auto makePointRow = [this](PointRow& row, const QString& objectStem) {
            row.group = new MxFunctions::mGroupBox(QString(), QPixmap(), QPixmap(), this);
            row.group->setObjectName(objectStem + QStringLiteral("Group"));
            QGridLayout* grid = row.group->grid();
            grid->setVerticalSpacing(MxFunctions::UiMetrics::rowGap());

            row.pickBtn = new MxFunctions::mGeneralPickButton(MxFunctions::mGeneralPickButton::JoinMode::Standalone, row.group);
            row.pickBtn->setObjectName(objectStem + QStringLiteral("Pick"));
            row.pickBtn->setCheckable(true);

            row.coord = new MxFunctions::mAxisCoordRow(row.group);
            row.coord->setObjectName(objectStem + QStringLiteral("Coord"));

            row.applyBtn = new QPushButton(QStringLiteral(u"应用"), row.group);
            row.applyBtn->setObjectName(objectStem + QStringLiteral("Apply"));
            row.applyBtn->setFixedSize(40, MxFunctions::UiMetrics::baseH());
            row.applyBtn->setToolTip(QStringLiteral(u"确认当前坐标输入（快速创建勾选时拾取即应用）"));

            grid->addWidget(row.pickBtn, 0, 0);
            grid->addWidget(row.coord, 1, 0);
            grid->addWidget(row.applyBtn, 2, 0, Qt::AlignLeft);
            };
        makePointRow(_originRow, QStringLiteral("coordOrigin"));
        makePointRow(_pt1Row, QStringLiteral("coordPt1"));
        makePointRow(_pt2Row, QStringLiteral("coordPt2"));

        // 方向组合行（基准轴方式；下拉档=全局X/Y/Z轴/自定义矢量，矢量三格仅自定义档显示）
        auto makeDirRow = [this](DirRow& row, const QString& objectStem) {
            row.group = new MxFunctions::mGroupBox(QString(), QPixmap(), QPixmap(), this);
            row.group->setObjectName(objectStem + QStringLiteral("Group"));
            QGridLayout* grid = row.group->grid();
            grid->setVerticalSpacing(MxFunctions::UiMetrics::rowGap());

            row.combo = new MxFunctions::mCheckComboBox(row.group);
            row.combo->setObjectName(objectStem + QStringLiteral("Combo"));
            row.combo->addItems({ QStringLiteral(u"全局X轴"), QStringLiteral(u"全局Y轴"), QStringLiteral(u"全局Z轴"), QStringLiteral(u"自定义矢量") });

            row.coord = new MxFunctions::mAxisCoordRow(row.group);
            row.coord->setObjectName(objectStem + QStringLiteral("Coord"));
            row.coord->setVisible(false);   //默认全局X轴档

            row.reverse = new QCheckBox(QStringLiteral(u"反向"), row.group);
            row.reverse->setObjectName(objectStem + QStringLiteral("Reverse"));

            grid->addWidget(row.combo, 0, 0);
            grid->addWidget(row.coord, 1, 0);
            grid->addWidget(row.reverse, 2, 0, Qt::AlignLeft);
            };
        makeDirRow(_dir1Row, QStringLiteral("coordDir1"));
        makeDirRow(_dir2Row, QStringLiteral("coordDir2"));

        _foldPos->addRow(_originRow.group);
        _foldPos->addRow(_pt1Row.group);
        _foldPos->addRow(_pt2Row.group);
        _foldPos->addRow(_dir1Row.group);
        _foldPos->addRow(_dir2Row.group);

        // 球坐标 θ/φ 说明行（仅球类型显示）
        _sphereNoteLabel = new QLabel(this);
        _sphereNoteLabel->setObjectName(QStringLiteral("coordSphereNote"));
        _sphereNoteLabel->setStyleSheet(QStringLiteral("color:#788391;font-size:11px;"));
        _sphereNoteLabel->setWordWrap(true);
        _foldPos->addRow(_sphereNoteLabel);
        _foldPos->setRowVisible(_sphereNoteLabel, false);

        m_foldWidgets.append(_foldPos);
        _mainLayout->addWidget(_foldPos);

        _mainLayout->addStretch();
    }

    void mPostCoordinatePanel::connectUI()
    {
        //名称：即时校验（空名/重名红框+错误行）；回车提交（查重后会话记录改名）；
        //textChanged 同时作为用户输入痕迹（新建草稿复用判定，程序化回填均屏蔽信号）
        connect(_nameEdit, &QLineEdit::textChanged, this, &mPostCoordinatePanel::slot_onNameTextChanged);
        connect(_nameEdit, &QLineEdit::textChanged, this, [this]() { markDraftTouched(); });
        connect(_nameEdit, &QLineEdit::editingFinished, this, &mPostCoordinatePanel::slot_commitName);

        //类型切换：per-type 草稿保存/恢复 + 行显隐重排
        connect(_comboType, &MxFunctions::mCheckComboBox::currentIndexChanged, this, &mPostCoordinatePanel::slot_onTypeChanged);

        //定义方式切换（三点<->基准轴：方式级缓存保存/恢复）
        connect(_defineChoice, &MxFunctions::mChoiceGroup::currentTextChanged, this, &mPostCoordinatePanel::slot_onDefineChanged);

        //主轴/参考平面/第二轴联动
        connect(_mainAxisChoice, &MxFunctions::mChoiceGroup::currentTextChanged, this, &mPostCoordinatePanel::slot_onMainAxisChanged);
        connect(_planeChoice, &MxFunctions::mChoiceGroup::currentTextChanged, this, &mPostCoordinatePanel::slot_onPlaneChoiceChanged);
        connect(_secondAxisChoice, &MxFunctions::mChoiceGroup::currentTextChanged, this, &mPostCoordinatePanel::slot_onSecondAxisChanged);

        //快速创建勾选态：切换各点行应用钮显隐（勾选=拾取即应用，无需手动点）
        connect(_quickCreate, &QCheckBox::toggled, this, [this](bool) { updateQuickRowVisibility(); });

        /*
        * 拾取钮武装态（互斥点亮）+ 视口拾取落位（P2）：
        * UI 勾选态变化后经 applyPickFilterState 统一落视口
        * （PickMeshNode 过滤器 + FinishPick 连接 + 武装广播）
        */
        auto bindPickButton = [this](PointRow& row, QVector<PointRow*> others) {
            connect(row.pickBtn, &QPushButton::clicked, this, [this, &row, others](bool checked) {
                row.pickBtn->setChecked(checked);
                if (checked)
                {
                    for (PointRow* other : others)
                    {
                        if (other && other != &row && other->pickBtn && other->pickBtn->isChecked())
                        {
                            other->pickBtn->setChecked(false);
                            other->pickBtn->setText(pickButtonLabel(false));
                        }
                    }
                }
                row.pickBtn->setText(pickButtonLabel(checked));
                applyPickFilterState();
                });
            };
        bindPickButton(_originRow, { &_pt1Row, &_pt2Row });
        bindPickButton(_pt1Row, { &_originRow, &_pt2Row });
        bindPickButton(_pt2Row, { &_originRow, &_pt1Row });

        //方向档位切换：自定义矢量三格仅"自定义矢量"档显示；用户输入痕迹标记
        auto bindDirCombo = [this](DirRow& row) {
            connect(row.combo, &MxFunctions::mCheckComboBox::currentIndexChanged, this, [&row](int index) {
                if (row.coord)
                    row.coord->setVisible(index == 3);
                });
            connect(row.combo, &MxFunctions::mCheckComboBox::currentIndexChanged, this, [this](int) {
                markDraftTouched();
                });
            };
        bindDirCombo(_dir1Row);
        bindDirCombo(_dir2Row);

        //反向/自定义矢量编辑：用户输入痕迹标记（真实数据写入随数据层立项接入）
        for (DirRow* row : { &_dir1Row, &_dir2Row })
        {
            connect(row->reverse, &QCheckBox::toggled, this, [this](bool) { markDraftTouched(); });
            connect(row->coord, &MxFunctions::mAxisCoordRow::editingFinished, this, [this]() { markDraftTouched(); });
        }

        //点行坐标手输确认（回车/失焦）：该点置位为定义点 + 用户输入痕迹标记。
        //程序化回填不发行内 editingFinished；置位须在 _restoringInputs 守卫内拦下；
        //拾取回填的置位在 slot_finishPick 里直接做
        for (PointRow* row : { &_originRow, &_pt1Row, &_pt2Row })
        {
            connect(row->coord, &MxFunctions::mAxisCoordRow::editingFinished, this, [this, row]() {
                if (_restoringInputs)
                    return;
                _pointSet |= mCoordinatePoints::slotBit(pointSlotOf(row));
                markDraftTouched();
                });
        }

        //应用钮：确认当前行输入（快速创建勾选时拾取即应用，按钮隐藏）
        auto bindApply = [this](PointRow& row) {
            connect(row.applyBtn, &QPushButton::clicked, this, [this, &row]() {
                _pointSet |= mCoordinatePoints::slotBit(pointSlotOf(&row));
                markDraftTouched();
                });
            };
        bindApply(_originRow);
        bindApply(_pt1Row);
        bindApply(_pt2Row);
    }

    /*
    * ============================ 新建 ============================
    */

    void mPostCoordinatePanel::newCoordinatePanel(int coordType)
    {
        const int typeIdx = qBound(0, coordType, 2);

        //P2：进入创建即解析后处理视口上下文（拾取/轴符号渲染依据）
        refreshContext();

        //换编辑对象：上一个坐标系的定义点标记撤除（标记只属于当前选中的坐标系）
        releasePointMarkers();

        /*
        * 复用守卫（保留并发演进语义）：面板正编辑"未提交过编辑"的新建草稿时不再新建，
        * 把草稿重置为所点类型——重复点击创建入口（含直角/柱/球间切换）不连建多个
        * "坐标系N"；已编辑过的草稿正常另起新建
        */
        if (isEditing() && _isNewDraft && !_draftTouched && _curCoordId >= 0)
        {
            if (CoordRecord* rec = recordById(_curCoordId))
                rec->typeIdx = typeIdx;
            _typeDrafts.clear();
            _methodThreePoints.clear();
            _methodThreePointsSet = 0;
            _methodBasisValid = false;
            _methodBasisDir1 = _methodBasisDir2 = 0;
            _methodBasisRev1 = _methodBasisRev2 = false;
            _methodBasisXLine = _methodBasisYLine = QVector3D();
            fillNameAndType(_nameEdit->text(), typeIdx);
            resetInputDefaults();
            resetPickArmedState(false);
            updatePosFoldLayout();
            syncRecordFromUI();   //复位后输入快照入记录（草稿复用同新建）
            _draftTouched = false;
            return;
        }

        /*
        * 会话记录登记（界面操作数据载体）：后处理与前处理数据完全分离（用户裁定
        * 2026-11-18，禁止复用前处理 CoordinateData 格式），真实数据格式后续立项——
        * 届时把本段替换为后处理数据层创建即可，树/编辑链无需变动
        */
        CoordRecord rec;
        rec.id = _nextCoordId++;
        rec.name = QStringLiteral(u"坐标系_%1").arg(rec.id);
        rec.typeIdx = typeIdx;
        _records.append(rec);
        _curCoordId = rec.id;
        setEditing(true);
        _isNewDraft = true;
        _draftTouched = true;   //先按已编辑计，下方归一化后复位为草稿态

        //新建=全新输入：复位 per-type 草稿/方式级缓存（对齐参考实现"每次新建独立数据"）
        _typeDrafts.clear();
        _methodThreePoints.clear();
        _methodThreePointsSet = 0;
        _methodBasisValid = false;
        _methodBasisDir1 = _methodBasisDir2 = 0;
        _methodBasisRev1 = _methodBasisRev2 = false;
        _methodBasisXLine = _methodBasisYLine = QVector3D();

        fillNameAndType(rec.name, typeIdx);
        resetInputDefaults();
        _draftTouched = false;   //归一化复位不算用户编辑，草稿回到"未编辑"可复用态

        //拾取武装态复位后归位首个可见拾取钮
        resetPickArmedState(false);
        updatePosFoldLayout();
        syncRecordFromUI();   //P1：新建即快照默认输入（三点全零→axesValid=false，待拾取/输入）

        mGlobalSignals::getInstance()->outputMessageSig(
            QString::fromUtf8("成功创建坐标系 %1").arg(rec.name), true);
        emit MechCommon::mMechGlobalSignals::getInstance()->createUpdateCoordinateSig(true, rec.id);
    }

    void mPostCoordinatePanel::editCoordinatePanel(int coordinateId)
    {
        //P2：进入编辑即解析后处理视口上下文（拾取/轴符号渲染依据）
        refreshContext();

        /*
        * 全局坐标系（id=-1）：只读展示——基本信息禁用、位置与方向隐藏
        * （固有定义不提供编辑；无会话记录，面板按固定口径呈现）
        */
        if (coordinateId == -1)
        {
            releasePointMarkers();
            _curCoordId = -1;
            setEditing(true);
            _isNewDraft = false;   //全局只读不参与新建复用
            _draftTouched = false;
            _typeDrafts.clear();
            _methodThreePoints.clear();
            _methodThreePointsSet = 0;
            _methodBasisValid = false;
            _methodBasisDir1 = _methodBasisDir2 = 0;
            _methodBasisRev1 = _methodBasisRev2 = false;
            _methodBasisXLine = _methodBasisYLine = QVector3D();
            fillNameAndType(isCN() ? QStringLiteral(u"全局坐标系") : QStringLiteral("Global CS"), 0);
            resetInputDefaults();
            _foldBasic->setEnabled(false);
            _foldPos->setVisible(false);
            resetPickArmedState(false);
            updatePosFoldLayout();
            return;
        }

        const CoordRecord* rec = recordById(coordinateId);
        if (rec == nullptr)
            return;

        //换编辑对象：上一个坐标系的定义点标记撤除，新对象的随下方回填上屏
        releasePointMarkers();
        _curCoordId = rec->id;
        setEditing(true);
        _isNewDraft = false;   //编辑既有记录，不参与新建复用
        _draftTouched = false;

        //进入编辑=全新草稿（跨编辑不保留上一对象的输入缓存）
        _typeDrafts.clear();
        _methodThreePoints.clear();
        _methodThreePointsSet = 0;
        _methodBasisValid = false;
        _methodBasisDir1 = _methodBasisDir2 = 0;
        _methodBasisRev1 = _methodBasisRev2 = false;
        _methodBasisXLine = _methodBasisYLine = QVector3D();

        fillNameAndType(rec->name, rec->typeIdx);
        //P1：编辑=记录全量回填（定义方式/点位/方向/主轴与平面档，含归一化轴系复核）
        fillInputsFromRecord(*rec);

        _foldBasic->setEnabled(true);
        _foldPos->setVisible(true);
        resetPickArmedState(false);
        updatePosFoldLayout();
    }

    void mPostCoordinatePanel::uneditCoordinatePanel()
    {
        if (!isEditing())
            return;
        releasePointMarkers();   //退出编辑=选中离开，定义点标记随撤
        setEditing(false);
        _curCoordId = -1;
        _isNewDraft = false;   //退出编辑后草稿状态失效（下次新建不复用旧记录）
        _draftTouched = false;
        //面板控件保留最后状态（下次 new/edit 走 fillNameAndType+resetInputDefaults 全量重置）
    }

    void mPostCoordinatePanel::onCoordinateRenamedExternally(int coordinateId, const QString& newName)
    {
        CoordRecord* rec = recordById(coordinateId);
        if (rec == nullptr)
            return;
        rec->name = newName;
        if (_curCoordId != coordinateId)
            return;
        //面板正编辑该记录：名称行跟随（屏蔽信号防触发校验/提交），再重估校验行
        _nameEdit->blockSignals(true);
        _nameEdit->setText(newName);
        _nameEdit->blockSignals(false);
        slot_onNameTextChanged(newName);
    }

    /*
    * ============================ 会话记录访问（树联动单一数据源） ============================
    */

    mPostCoordinatePanel::CoordRecord* mPostCoordinatePanel::recordById(int id)
    {
        for (CoordRecord& rec : _records)
            if (rec.id == id)
                return &rec;
        return nullptr;
    }

    const mPostCoordinatePanel::CoordRecord* mPostCoordinatePanel::recordById(int id) const
    {
        for (const CoordRecord& rec : _records)
            if (rec.id == id)
                return &rec;
        return nullptr;
    }

    bool mPostCoordinatePanel::coordinateNameExists(const QString& name, int excludeId) const
    {
        for (const CoordRecord& rec : _records)
            if (rec.id != excludeId && rec.name == name)
                return true;
        //结果文件带来的坐标系名（树侧文件坐标系，hub 注入的钩子）同样算重名
        if (externalNameExists && externalNameExists(name))
            return true;
        return false;
    }

    QVector<QPair<int, QString>> mPostCoordinatePanel::coordinateTreeRecords() const
    {
        QVector<QPair<int, QString>> out;
        out.reserve(_records.size());
        for (const CoordRecord& rec : _records)
            out.append({ rec.id, rec.name });
        return out;
    }

    bool mPostCoordinatePanel::deleteCoordinateRecords(const QList<int>& ids)
    {
        bool removed = false;
        for (int id : ids)
        {
            for (auto it = _records.begin(); it != _records.end(); ++it)
            {
                if (it->id == id)
                {
                    //编辑对象被删时先退出编辑态（当前编辑引用即将失效）
                    if (_curCoordId == id)
                    {
                        setEditing(false);
                        _curCoordId = -1;
                        _isNewDraft = false;
                        _draftTouched = false;
                    }
                    removeCoordinateSymbol(it->id);   //P2：轴符号随记录撤除
                    _records.erase(it);
                    removed = true;
                    break;
                }
            }
        }
        if (removed)
            emit MechCommon::mMechGlobalSignals::getInstance()->createUpdateCoordinateSig(false, -1);
        return removed;
    }

    int mPostCoordinatePanel::copyCoordinateRecord(int id)
    {
        const CoordRecord* src = recordById(id);
        if (src == nullptr)
            return -1;

        CoordRecord rec = *src;   //P1：几何输入与归一化轴系随副本完整复制
        rec.visible = true;              //A2：副本默认可见（显隐是视图态不随复制）
        rec.id = _nextCoordId++;
        //副本命名：源名_副本 起步，重名递增后缀
        QString base = src->name + QStringLiteral(u"_副本");
        QString name = base;
        for (int n = 2; coordinateNameExists(name, -1); ++n)
            name = base + QString("_%1").arg(n);
        rec.name = name;
        _records.append(rec);
        updateCoordinateSymbol(rec);   //P2：副本（含轴系）即时上屏

        emit MechCommon::mMechGlobalSignals::getInstance()->createUpdateCoordinateSig(true, rec.id);
        return rec.id;
    }

    void mPostCoordinatePanel::clearCoordinateRecords()
    {
        if (_records.isEmpty())
            return;
        setEditing(false);
        _curCoordId = -1;
        _isNewDraft = false;
        _draftTouched = false;
        for (const CoordRecord& rec : _records)
            removeCoordinateSymbol(rec.id);   //P2：轴符号随清空撤除
        _records.clear();
        emit MechCommon::mMechGlobalSignals::getInstance()->createUpdateCoordinateSig(false, -1);
    }

    void mPostCoordinatePanel::renameCoordinateRecord(int coordinateId, const QString& newName)
    {
        //查重由调用方（树 renameValidator）完成，此处为最终写入+面板跟随
        onCoordinateRenamedExternally(coordinateId, newName);
    }

    int mPostCoordinatePanel::coordinateRecordType(int id) const
    {
        const CoordRecord* rec = recordById(id);
        return rec ? rec->typeIdx : 0;
    }

    bool mPostCoordinatePanel::coordinateVisible(int id) const
    {
        const CoordRecord* rec = recordById(id);
        return rec ? rec->visible : true;
    }

    void mPostCoordinatePanel::setCoordinateVisible(int id, bool visible)
    {
        //A2：记录（单一源）+ 轴符号显隐；上下文失效时仅记 visible（重建/重放按记录回放）
        if (CoordRecord* rec = recordById(id))
            rec->visible = visible;
        if (_postRend == nullptr)
            return;
        //定义点标记随记录显隐：只切已上屏的键（本视口没画过的不新建）
        const CoordRecord* rec = recordById(id);
        std::shared_ptr<mxr::mCommonShapeRender> shape = _postRend->getCommonShapeRender();
        if (rec != nullptr && shape != nullptr)
        {
            const quint8 shown = mCoordinatePoints::shownSlots(rec->method, rec->pointSet);
            for (int slot = 0; slot < 3; ++slot)
            {
                if (shown & mCoordinatePoints::slotBit(slot))
                {
                    shape->setPointIsShow(mCoordinatePoints::markerKey(id, slot), visible);
                    shape->setPointIsShow(mCoordinatePoints::markerHaloKey(id, slot), visible);
                }
            }
        }
        mxr::mSymbolController* controller = _postRend->GetSymbolController();
        if (controller == nullptr)
            return;
        controller->setSymbolShowState(std::vector<QString>{ symbolKeyOf(id) }, visible);
        controller->UpdateAllSymbol();
        _postRend->updatePaint();
    }

    void mPostCoordinatePanel::applyAllVisibilityToViewport()
    {
        //视口符号回放（2026-11-26 显隐态驱动，hub 视口切换包络→树 replayAllCoordinateSymbols
        //路由）：切回视口后 _postRend 已失效，先重解析上下文；逐记录按 rec.visible
        //upsert/隐藏轴符号（visible=false 经 getOrCreate 新建的键 _showState=false
        //等价不上屏；axesValid=false 记录按 updateCoordinateSymbol 原口径只撤符号）
        refreshContext();
        if (!_isCurrStateValid || _postRend == nullptr)
            return;
        for (const CoordRecord& rec : _records)
            updateCoordinateSymbol(rec);
        //定义点标记是选中反馈：回放期无选中，清空不亮点（重新选中坐标系时回画）
        releasePointMarkers();
    }

    bool mPostCoordinatePanel::coordinateDefinitionByName(const QString& name, double origin[3],
        double axes[9], int& typeIdx) const
    {
        for (const CoordRecord& rec : _records)
        {
            if (rec.name != name)
                continue;
            if (!rec.axesValid)
                return false;   // 输入不完整/共线：不携带定义（消费端按名查无处理）
            origin[0] = rec.origin.x();
            origin[1] = rec.origin.y();
            origin[2] = rec.origin.z();
            // 行主序、列=局部轴（值层 CoordinateSystemDefinition::axes 布局）
            axes[0] = rec.axisX.x(); axes[1] = rec.axisY.x(); axes[2] = rec.axisZ.x();
            axes[3] = rec.axisX.y(); axes[4] = rec.axisY.y(); axes[5] = rec.axisZ.y();
            axes[6] = rec.axisX.z(); axes[7] = rec.axisY.z(); axes[8] = rec.axisZ.z();
            typeIdx = rec.typeIdx;
            return true;
        }
        return false;
    }

    /*
    * ============================ P1 数据链：输入↔记录 ============================
    */

    void mPostCoordinatePanel::syncRecordFromUI()
    {
        CoordRecord* rec = (isEditing() && _curCoordId >= 0) ? recordById(_curCoordId) : nullptr;
        if (rec == nullptr)
            return;   //全局坐标系(id=-1 只读)/未编辑：无会话记录可写

        rec->typeIdx = _curTypeIdx;
        rec->method = _defineChoice->currentIndex();
        rec->origin = _originRow.coordValue();
        rec->pt1 = _pt1Row.coordValue();
        rec->pt2 = _pt2Row.coordValue();
        rec->pointSet = _pointSet;
        rec->dirMode1 = _dir1Row.combo->currentIndex();
        rec->dirMode2 = _dir2Row.combo->currentIndex();
        rec->customVec1 = axisCoordValue(_dir1Row.coord);
        rec->customVec2 = axisCoordValue(_dir2Row.coord);
        rec->rev1 = _dir1Row.reverse->isChecked();
        rec->rev2 = _dir2Row.reverse->isChecked();
        rec->mainIndex = _mainIndex;
        rec->dirIndex = _dirIndex;
        computeAxes(*rec);
        updateCoordinateSymbol(*rec);   //P2：轴系变化实时刷新视口三轴符号（无效则撤符号）
    }

    void mPostCoordinatePanel::fillInputsFromRecord(const CoordRecord& rec)
    {
        _restoringInputs = true;

        //定义方式/主轴/平面或第二轴档（屏蔽信号防连锁；口径同 restoreTypeDraft）
        _defineChoice->blockSignals(true);
        _defineChoice->setCurrentIndex(rec.method == 1 ? 1 : 0);
        _defineChoice->blockSignals(false);

        _mainIndex = rec.mainIndex;
        _mainAxisChoice->blockSignals(true);
        _mainAxisChoice->setCurrentIndex(rec.mainIndex);
        _mainAxisChoice->blockSignals(false);
        applyAxisReferences();   //选项集随主轴重算（内部 _dirIndex 置 0）
        _dirIndex = rec.dirIndex;
        _planeChoice->blockSignals(true);
        _planeChoice->setCurrentIndex(rec.dirIndex);
        _planeChoice->blockSignals(false);
        _secondAxisChoice->blockSignals(true);
        _secondAxisChoice->setCurrentIndex(rec.dirIndex);
        _secondAxisChoice->blockSignals(false);

        //点位回填（置位随记录：哪些点是定义点只在面板会话里产生，记录是唯一留存处）
        _pointSet = rec.pointSet;
        _originRow.setCoord(rec.origin);
        _pt1Row.setCoord(rec.pt1);
        _pt2Row.setCoord(rec.pt2);

        //方向行回填：自定义矢量三格先归位再切档（combo 不屏蔽信号——
        //档位切换连带的矢量三格显隐走既有 lambda，写记录被守卫拦下）
        _dir1Row.coord->setValues(rec.customVec1.x(), rec.customVec1.y(), rec.customVec1.z());
        _dir2Row.coord->setValues(rec.customVec2.x(), rec.customVec2.y(), rec.customVec2.z());
        _dir1Row.combo->setCurrentIndex(rec.dirMode1);
        _dir2Row.combo->setCurrentIndex(rec.dirMode2);
        _dir1Row.reverse->setChecked(rec.rev1);
        _dir2Row.reverse->setChecked(rec.rev2);

        updatePointGroupTitles();

        _restoringInputs = false;
        //记录为权威数据源，回填后按 UI 复核一次（等值重算，轴系口径自洽）
        syncRecordFromUI();
    }

    void mPostCoordinatePanel::computeAxes(CoordRecord& rec) const
    {
        rec.axesValid = false;
        rec.axesError.clear();

        /*
        * 主轴方向 a / 第二方向 b 的取得：
        * 三点方式 a=pt1-origin 归一化，b=pt2-origin 去掉 a 向分量后归一化；
        * 基准轴方式 a/b=方向行矢量（全局单位轴或自定义矢量，反向在此应用）
        */
        QVector3D a, b;
        if (rec.method == 0)
        {
            const QVector3D p1 = rec.pt1 - rec.origin;
            const QVector3D p2 = rec.pt2 - rec.origin;
            if (p1.length() < 1e-9f)
            {
                rec.axesError = isCN() ? QStringLiteral(u"轴正向点与原点重合，无法构建坐标系")
                                       : QStringLiteral("Axis point coincides with origin");
                return;
            }
            a = p1.normalized();
            const QVector3D bPerp = p2 - a * QVector3D::dotProduct(a, p2);
            if (bPerp.length() < 1e-6f)
            {
                rec.axesError = isCN() ? QStringLiteral(u"平面参考点与主轴共线，无法构建坐标系")
                                       : QStringLiteral("Plane point is collinear with primary axis");
                return;
            }
            b = bPerp.normalized();
        }
        else
        {
            a = (rec.dirMode1 >= 0 && rec.dirMode1 < 3) ? kUnitAxes[rec.dirMode1] : rec.customVec1;
            if (rec.rev1)
                a = -a;
            if (a.length() < 1e-9f)
            {
                rec.axesError = isCN() ? QStringLiteral(u"主轴方向为零矢量，无法构建坐标系")
                                       : QStringLiteral("Primary axis direction is a zero vector");
                return;
            }
            a = a.normalized();
            QVector3D bRaw = (rec.dirMode2 >= 0 && rec.dirMode2 < 3) ? kUnitAxes[rec.dirMode2] : rec.customVec2;
            if (rec.rev2)
                bRaw = -bRaw;
            const QVector3D bPerp = bRaw - a * QVector3D::dotProduct(a, bRaw);
            if (bPerp.length() < 1e-6f)
            {
                rec.axesError = isCN() ? QStringLiteral(u"第二轴方向与主轴平行，无法构建坐标系")
                                       : QStringLiteral("Second axis direction parallels primary axis");
                return;
            }
            b = bPerp.normalized();
        }

        /*
        * 槽位编排：直角按 主轴 mainIndex×第二轴档 dirIndex（第二轴由平面/档位推导）；
        * 柱/球固定 主轴=Z、第二轴=X（与行标题口径一致：坐标系Z轴/坐标系X轴、
        * Z轴正向点/零角径向；定义点标记的轴配色同此映射）。第三轴按右手系补全：
        * 两已知轴槽位 (i,j) 为 (X,Y,Z) 循环序时 third=a×b，逆序时 third=b×a——
        * 六种主/次组合下 det 恒正
        */
        const int mainSlot = mCoordinatePoints::axisSlotOf(rec.typeIdx, rec.mainIndex, rec.dirIndex,
            mCoordinatePoints::AxisPoint);
        const int secondSlot = mCoordinatePoints::axisSlotOf(rec.typeIdx, rec.mainIndex, rec.dirIndex,
            mCoordinatePoints::PlanePoint);
        QVector3D axisSlots[3];   //忌名 slots——Qt 关键字宏，MSVC 下直接 ICE
        axisSlots[mainSlot] = a;
        axisSlots[secondSlot] = b;
        const int thirdSlot = 3 - mainSlot - secondSlot;
        axisSlots[thirdSlot] = ((secondSlot - mainSlot + 3) % 3 == 1)
            ? QVector3D::crossProduct(a, b)
            : QVector3D::crossProduct(b, a);

        rec.axisX = axisSlots[0];
        rec.axisY = axisSlots[1];
        rec.axisZ = axisSlots[2];
        rec.axesValid = true;
    }

    /*
    * ============================ 面板回填辅助 ============================
    */

    void mPostCoordinatePanel::fillNameAndType(const QString& name, int typeIdx)
    {
        //名称（屏蔽信号防触发校验/痕迹标记）
        _nameEdit->blockSignals(true);
        _nameEdit->setText(name);
        _nameEdit->blockSignals(false);

        //类型
        const int idx = qBound(0, typeIdx, 2);
        _comboType->blockSignals(true);
        _comboType->setCurrentIndex(idx);
        _comboType->blockSignals(false);
        _curTypeIdx = idx;
    }

    void mPostCoordinatePanel::resetInputDefaults()
    {
        //定义方式/主轴复位默认（三点、X轴；屏蔽信号防连锁）
        _defineChoice->blockSignals(true);
        _defineChoice->setCurrentIndex(0);
        _defineChoice->blockSignals(false);
        _mainIndex = 0;
        _mainAxisChoice->blockSignals(true);
        _mainAxisChoice->setCurrentIndex(0);
        _mainAxisChoice->blockSignals(false);
        applyAxisReferences();   //参考平面/第二轴选项归位（_dirIndex 置 0）

        //点位/方向复位默认
        _originRow.setCoord(QVector3D(0, 0, 0));
        _pt1Row.setCoord(QVector3D(0, 0, 0));
        _pt2Row.setCoord(QVector3D(0, 0, 0));
        _pointSet = 0;   //全零是默认值，不是定义点
        _dir1Row.combo->setCurrentIndex(0);
        _dir2Row.combo->setCurrentIndex(0);
        _dir1Row.reverse->setChecked(false);
        _dir2Row.reverse->setChecked(false);

        updatePointGroupTitles();
        slot_onNameTextChanged(_nameEdit->text());
    }

    void mPostCoordinatePanel::slot_debugNextType()
    {
        //ui-shot 状态驱动：走真实下拉切换链（含 per-type 草稿/行显隐联动）
        const int next = (_comboType->currentIndex() + 1) % 3;
        _comboType->setCurrentIndex(next);
    }

    void mPostCoordinatePanel::slot_debugToggleDefine()
    {
        //ui-shot 状态驱动：走真实定义方式切换链（三点↔基准轴方式级缓存+行显隐联动）
        _defineChoice->setCurrentIndex(_defineChoice->currentIndex() == 0 ? 1 : 0);
    }

    void mPostCoordinatePanel::slot_debugInjectPoints()
    {
        //ui-shot 状态驱动：注入三个有效点（原点保持当前值），走真实记录写入+
        //computeAxes+轴符号+定义点标记链——直角 主轴X/平面XOY；柱/球 Z轴正向点/零角参考点
        CoordRecord* rec = (isEditing() && _curCoordId >= 0) ? recordById(_curCoordId) : nullptr;
        if (rec == nullptr)
            return;
        if (_defineChoice->currentIndex() != 0)
            _defineChoice->setCurrentIndex(0);   //切回三点（连带方式级缓存恢复）
        const bool cartesian = (_curTypeIdx == 0);
        _pt1Row.setCoord(cartesian ? QVector3D(100, 0, 0) : QVector3D(0, 0, 100));
        _pt2Row.setCoord(cartesian ? QVector3D(0, 100, 0) : QVector3D(100, 0, 0));
        _pointSet = mCoordinatePoints::slotBit(mCoordinatePoints::Origin)
            | mCoordinatePoints::slotBit(mCoordinatePoints::AxisPoint)
            | mCoordinatePoints::slotBit(mCoordinatePoints::PlanePoint);
        syncRecordFromUI();
    }

    void mPostCoordinatePanel::slot_debugInjectRotatedPoints()
    {
        //ui-shot 状态驱动（变形坐标系接入走查用）：直角三点注入绕 Z 90° 旋转
        //系——X正向点=全局Y、平面点=全局X（局部X轴=全局Y、局部Y=全局X、
        //k=i×j=-Z 右手）。走与 slot_debugInjectPoints 同一条真实记录写入+
        //computeAxes+轴符号链；identity 轴系与全局系逐位等价视觉不可分辨，
        //旋转系可分辨——折叠矩阵旋转语义由此验证
        CoordRecord* rec = (isEditing() && _curCoordId >= 0) ? recordById(_curCoordId) : nullptr;
        if (rec == nullptr)
            return;
        if (_defineChoice->currentIndex() != 0)
            _defineChoice->setCurrentIndex(0);
        if (_curTypeIdx != 0)
            return;   //旋转三点仅直角态有意义（柱/球走 slot_debugInjectPoints）
        _pt1Row.setCoord(QVector3D(0, 100, 0));
        _pt2Row.setCoord(QVector3D(100, 0, 0));
        _pointSet = mCoordinatePoints::slotBit(mCoordinatePoints::Origin)
            | mCoordinatePoints::slotBit(mCoordinatePoints::AxisPoint)
            | mCoordinatePoints::slotBit(mCoordinatePoints::PlanePoint);
        syncRecordFromUI();
    }


    /*
    * ============================ 类型/定义方式联动 ============================
    */

    void mPostCoordinatePanel::slot_onTypeChanged(int index)
    {
        if (index < 0 || index > 2)
            return;
        const int prev = _curTypeIdx;
        _curTypeIdx = index;

        //类型独立草稿：切换前保存当前类型输入(原型三类型各自draft)
        saveTypeDraft(prev);
        restoreTypeDraft(index);

        //布局刷新须在草稿恢复之后：restore 屏蔽信号不触发定义方式槽，
        //在前刷新会按上一类型遗留的方式摆布局
        updatePosFoldLayout();
        //类型入会话记录（树复制语义需保留类型）；用户输入痕迹标记（连带写记录）
        CoordRecord* rec = (_curCoordId >= 0 ? recordById(_curCoordId) : nullptr);
        if (rec)
            rec->typeIdx = _curTypeIdx;
        markDraftTouched();
        //类型切换即时刷新树分图（名称未变也需换 直角/柱/球 图标）
        if (rec)
            emit MechCommon::mMechGlobalSignals::getInstance()->createUpdateCoordinateSig(false, rec->id);
    }

    void mPostCoordinatePanel::slot_onDefineChanged(const QString& text)
    {
        Q_UNUSED(text);
        /*
        * 三点<->基准轴切换输入各自保存恢复(原型 basisData/threeData)：
        * 离开三点时缓存三点坐标；离开基准轴时缓存方向档位/反向；
        * 恢复无缓存时保留原点、清空另两点(原型 points=[origin,null,null])
        */
        const bool toBasis = (_defineChoice->currentIndex() == 1);
        if (toBasis)
        {
            _methodThreePoints = { _originRow.coordValue(), _pt1Row.coordValue(), _pt2Row.coordValue() };
            _methodThreePointsSet = _pointSet;
            if (_methodBasisValid)
            {
                _dir1Row.combo->setCurrentIndex(_methodBasisDir1);
                _dir2Row.combo->setCurrentIndex(_methodBasisDir2);
                _dir1Row.reverse->setChecked(_methodBasisRev1);
                _dir2Row.reverse->setChecked(_methodBasisRev2);
            }
            _pt1Row.setCoord(QVector3D(0, 0, 0));
            _pt2Row.setCoord(QVector3D(0, 0, 0));
            _pointSet &= mCoordinatePoints::slotBit(mCoordinatePoints::Origin);   //基准轴方式只有原点是定义点
        }
        else
        {
            _methodBasisDir1 = _dir1Row.combo->currentIndex();
            _methodBasisDir2 = _dir2Row.combo->currentIndex();
            _methodBasisRev1 = _dir1Row.reverse->isChecked();
            _methodBasisRev2 = _dir2Row.reverse->isChecked();
            _methodBasisValid = true;
            if (_methodThreePoints.size() == 3)
            {
                _originRow.setCoord(_methodThreePoints.at(0));
                _pt1Row.setCoord(_methodThreePoints.at(1));
                _pt2Row.setCoord(_methodThreePoints.at(2));
                _pointSet = _methodThreePointsSet;
            }
            else
            {
                _pt1Row.setCoord(QVector3D(0, 0, 0));
                _pt2Row.setCoord(QVector3D(0, 0, 0));
                _pointSet &= mCoordinatePoints::slotBit(mCoordinatePoints::Origin);
            }
        }
        updatePosFoldLayout();
        markDraftTouched();   //用户输入痕迹（真实数据写入随数据层立项接入）
    }

    void mPostCoordinatePanel::slot_onMainAxisChanged(const QString& text)
    {
        Q_UNUSED(text);
        /*
        * 参考平面/第二个轴选项=包含主轴的两平面(第二轴由平面推导)，
        * 主轴切换后无条件重选第一项(原型 selected=referencePlanes[0])
        */
        _mainIndex = _mainAxisChoice->currentIndex();
        applyAxisReferences();
        markDraftTouched();   //用户输入痕迹（真实数据写入随数据层立项接入）
    }

    void mPostCoordinatePanel::slot_onPlaneChoiceChanged(const QString& text)
    {
        Q_UNUSED(text);
        _dirIndex = _planeChoice->currentIndex();
        updatePointGroupTitles();
        markDraftTouched();
    }

    void mPostCoordinatePanel::slot_onSecondAxisChanged(const QString& text)
    {
        Q_UNUSED(text);
        _dirIndex = _secondAxisChoice->currentIndex();
        updatePointGroupTitles();
        markDraftTouched();
    }

    /*
    * ============================ 草稿 ============================
    */

    void mPostCoordinatePanel::saveTypeDraft(int typeIdx)
    {
        if (typeIdx < 0 || typeIdx > 2)
            return;
        TypeDraft& d = _typeDrafts[typeIdx];
        d.valid = true;
        d.method = (_defineChoice->currentIndex() == 0) ? QStringLiteral(u"三点") : QStringLiteral(u"基准轴");
        d.origin = _originRow.coordValue();
        d.xPoint = _pt1Row.coordValue();
        d.xyPoint = _pt2Row.coordValue();
        d.pointSet = _pointSet;
        d.dirMode1 = _dir1Row.combo->currentIndex();
        d.dirMode2 = _dir2Row.combo->currentIndex();
        d.customVec1 = axisCoordValue(_dir1Row.coord);
        d.customVec2 = axisCoordValue(_dir2Row.coord);
        d.rev1 = _dir1Row.reverse->isChecked();
        d.rev2 = _dir2Row.reverse->isChecked();
        d.mainIndex = _mainIndex;
        d.dirIndex = _dirIndex;
    }

    void mPostCoordinatePanel::restoreTypeDraft(int typeIdx)
    {
        auto it = _typeDrafts.find(typeIdx);
        if (it == _typeDrafts.end() || !it.value().valid)
            return;
        const TypeDraft d = it.value();

        //回填守卫：方向行 combo 切档的连带信号（markDraftTouched→写记录）拦下，
        //防半恢复态被 syncRecordFromUI 读走污染记录（P1 数据链）
        _restoringInputs = true;

        //面板控件同步(屏蔽信号避免连锁触发)
        _defineChoice->blockSignals(true);
        _defineChoice->setCurrentIndex(d.method == QStringLiteral(u"三点") ? 0 : 1);
        _defineChoice->blockSignals(false);

        _mainIndex = d.mainIndex;
        _mainAxisChoice->blockSignals(true);
        _mainAxisChoice->setCurrentIndex(d.mainIndex);
        _mainAxisChoice->blockSignals(false);
        applyAxisReferences();   //选项集随主轴重算(内部 _dirIndex 置 0)

        _dirIndex = d.dirIndex;
        _planeChoice->blockSignals(true);
        _planeChoice->setCurrentIndex(d.dirIndex);
        _planeChoice->blockSignals(false);
        _secondAxisChoice->blockSignals(true);
        _secondAxisChoice->setCurrentIndex(d.dirIndex);
        _secondAxisChoice->blockSignals(false);

        _originRow.setCoord(d.origin);
        _pt1Row.setCoord(d.xPoint);
        _pt2Row.setCoord(d.xyPoint);
        _pointSet = d.pointSet;
        _dir1Row.coord->setValues(d.customVec1.x(), d.customVec1.y(), d.customVec1.z());
        _dir2Row.coord->setValues(d.customVec2.x(), d.customVec2.y(), d.customVec2.z());
        _dir1Row.combo->setCurrentIndex(d.dirMode1);
        _dir2Row.combo->setCurrentIndex(d.dirMode2);
        _dir1Row.reverse->setChecked(d.rev1);
        _dir2Row.reverse->setChecked(d.rev2);
        updatePointGroupTitles();
        _restoringInputs = false;
    }

    /*
    * ============================ 行显隐/标题联动 ============================
    */

    void mPostCoordinatePanel::updatePosFoldLayout()
    {
        const bool isCartesian = _comboType->currentIndex() == 0;
        const bool threePoints = (_defineChoice->currentIndex() == 0);

        /*
        * 行显隐走 FoldSection::setRowVisible（行级摘除/按 addRow 逻辑行序插回，
        * 并同步内容区高度帽）——隐藏行不留残距、插回不漂移
        */
        _foldPos->setRowVisible(_mainAxisChoice, isCartesian);                    //主轴行仅直角
        _foldPos->setRowVisible(_secondAxisChoice, isCartesian && !threePoints);  //第二轴=直角+基准轴
        _foldPos->setRowVisible(_planeChoice, isCartesian && threePoints);        //参考平面=直角+三点
        _foldPos->setRowVisible(_pt1Row.group, threePoints);                      //轴正向点=三点
        _foldPos->setRowVisible(_pt2Row.group, threePoints);                      //平面点=三点
        _foldPos->setRowVisible(_dir1Row.group, !threePoints);                    //主轴方向=基准轴
        _foldPos->setRowVisible(_dir2Row.group, !threePoints);                    //第二轴方向=基准轴
        _foldPos->setRowVisible(_sphereNoteLabel, _comboType->currentIndex() == 2); //球面说明仅球

        updatePointGroupTitles();
        updateQuickRowVisibility();

        _foldPos->refreshLayout();
        _foldBasic->refreshLayout();

        //行显隐变化后刷新拾取武装归位（隐藏行的拾取钮不再占武装态）
        activateFirstVisiblePickButton();
    }

    void mPostCoordinatePanel::updatePointGroupTitles()
    {
        /*
        * 原型 legend 联动：三点标题随主轴/参考平面/类型；基准轴随主轴/第二轴/类型
        * （柱/球固定 Z 为主轴、X 为第二轴语义）
        */
        const int typeIdx = _comboType->currentIndex();
        const bool threePoints = (_defineChoice->currentIndex() == 0);
        const bool cn = isCN();

        _originRow.group->setTitle(cn ? QStringLiteral(u"原点") : QStringLiteral("Origin"));
        if (threePoints)
        {
            if (typeIdx == 0)
            {
                const QString ax = axLetter(_mainIndex);
                _pt1Row.group->setTitle(cn ? ax + QStringLiteral(u"轴正向点") : ax + QStringLiteral(" Axis Point"));
                const QString plane = _planeChoice->currentText();   //XOY/XOZ 语言无关
                _pt2Row.group->setTitle(cn ? plane + QStringLiteral(u"平面") : plane + QStringLiteral(" Plane"));
            }
            else if (typeIdx == 2)
            {
                _pt1Row.group->setTitle(cn ? QStringLiteral(u"极轴正向点") : QStringLiteral("Polar Axis Point"));
                _pt2Row.group->setTitle(cn ? QStringLiteral(u"零经度参考点") : QStringLiteral("Zero-longitude Point"));
            }
            else
            {
                _pt1Row.group->setTitle(cn ? QStringLiteral(u"Z轴正向点") : QStringLiteral("Z Axis Point"));
                _pt2Row.group->setTitle(cn ? QStringLiteral(u"零角径向") : QStringLiteral("Zero-angle Radial"));
            }
            //方向组随基准轴口径预设（该方式下隐藏，标题保持规范值）
            _dir1Row.group->setTitle(cn ? QStringLiteral(u"坐标系Z轴") : QStringLiteral("CS Z Axis"));
            _dir2Row.group->setTitle(cn ? QStringLiteral(u"坐标系X轴") : QStringLiteral("CS X Axis"));
        }
        else
        {
            if (typeIdx == 0)
            {
                const QString ax = axLetter(_mainIndex);
                const QString ax2 = _secondAxisChoice->currentText().left(1);
                _dir1Row.group->setTitle(cn ? QStringLiteral(u"坐标系") + ax + QStringLiteral(u"轴") : QStringLiteral("CS ") + ax + QStringLiteral(" Axis"));
                _dir2Row.group->setTitle(cn ? QStringLiteral(u"坐标系") + ax2 + QStringLiteral(u"轴") : QStringLiteral("CS ") + ax2 + QStringLiteral(" Axis"));
            }
            else
            {
                _dir1Row.group->setTitle(cn ? QStringLiteral(u"坐标系Z轴") : QStringLiteral("CS Z Axis"));
                _dir2Row.group->setTitle(cn ? QStringLiteral(u"坐标系X轴") : QStringLiteral("CS X Axis"));
            }
            //点组随三点口径预设（该方式下隐藏，标题保持规范值）
            _pt1Row.group->setTitle(cn ? QStringLiteral(u"Z轴正向点") : QStringLiteral("Z Axis Point"));
            _pt2Row.group->setTitle(cn ? QStringLiteral(u"零角径向") : QStringLiteral("Zero-angle Radial"));
        }
    }

    void mPostCoordinatePanel::applyAxisReferences()
    {
        /*
        * referencePlanes 口径：选项=包含主轴的两平面(X→XOY/XOZ、Y→XOY/YOZ、Z→XOZ/YOZ)，
        * 第二轴由平面推导；主轴切换后无条件取第一项(原型 selected=referencePlanes[0])
        */
        const QString axis = axLetter(_mainIndex);
        const bool cn = isCN();
        QStringList planes, seconds;
        const QString codes[3] = { QStringLiteral("XY"), QStringLiteral("XZ"), QStringLiteral("YZ") };
        for (const QString& code : codes)
        {
            if (code.contains(axis))
            {
                QString sec = code;
                sec.remove(axis);
                planes << (code.left(1) + QStringLiteral("O") + code.right(1));
                seconds << (cn ? sec + QStringLiteral(u"轴") : sec + QStringLiteral(" Axis"));
            }
        }
        _planeChoice->blockSignals(true);
        _planeChoice->setOptions(planes);
        _planeChoice->setCurrentIndex(0);
        _planeChoice->blockSignals(false);
        _secondAxisChoice->blockSignals(true);
        _secondAxisChoice->setOptions(seconds);
        _secondAxisChoice->setCurrentIndex(0);
        _secondAxisChoice->blockSignals(false);
        _dirIndex = 0;
        updatePointGroupTitles();
    }

    void mPostCoordinatePanel::updateQuickRowVisibility()
    {
        //快速创建仅"三点"定义方式提供（基准轴方式为方向定义，无拾取接力语义）
        const bool showQuick = (_defineChoice->currentIndex() == 0);
        _foldBasic->setRowVisible(_quickRow, showQuick);
        _foldBasic->refreshLayout();
        //应用按钮：快速创建可用且勾选时隐藏(拾取即应用)，其余手动点应用
        const bool manualApply = !showQuick || !_quickCreate->isChecked();
        for (PointRow* row : { &_originRow, &_pt1Row, &_pt2Row })
        {
            if (row && row->applyBtn)
                row->applyBtn->setVisible(manualApply);
        }
    }

    /*
    * ============================ 拾取武装态（UI + 视口落位） ============================
    */

    void mPostCoordinatePanel::activateFirstVisiblePickButton()
    {
        PointRow* const allRows[3] = { &_originRow, &_pt1Row, &_pt2Row };

        /*
        * 可见性判定用 isHidden()（自身是否被行显隐刻意隐藏）而非 isVisible()：
        * 后者在任一祖先未 show 时恒为 false（ui-shot invoke 时序/宿主切换瞬间），
        * 会把已点亮的拾取钮误熄灭且无法再点亮（踩坑 17 原样场景）
        */
        auto rowActive = [](const PointRow* row) -> bool
            {
                return row && row->group && !row->group->isHidden() && row->group->isEnabled();
            };

        //失活所有不可见行的拾取钮（避免隐藏行占用武装态）
        for (PointRow* row : allRows)
        {
            if (row && row->pickBtn && !rowActive(row) && row->pickBtn->isChecked())
            {
                row->pickBtn->setChecked(false);
                row->pickBtn->setText(pickButtonLabel(false));
            }
        }

        //按 原点→轴正向点→平面点 点亮首个可见行的拾取钮
        for (PointRow* row : allRows)
        {
            if (rowActive(row) && row->pickBtn)
            {
                if (!row->pickBtn->isChecked())
                {
                    row->pickBtn->setChecked(true);
                    row->pickBtn->setText(pickButtonLabel(true));
                }
                break;
            }
        }

        //武装态变化统一落视口（P2）
        applyPickFilterState();
    }

    void mPostCoordinatePanel::resetPickArmedState(bool keepFirstVisible)
    {
        for (PointRow* row : { &_originRow, &_pt1Row, &_pt2Row })
        {
            if (row && row->pickBtn)
            {
                row->pickBtn->setChecked(false);
                row->pickBtn->setText(pickButtonLabel(false));
            }
        }
        if (keepFirstVisible)
        {
            activateFirstVisiblePickButton();   //内部自带落视口
            return;
        }
        applyPickFilterState();   //全熄 → 视口 PickNothing
    }

    /*
    * ============================ P2 视口拾取与轴符号 ============================
    */

    void mPostCoordinatePanel::refreshContext()
    {
        _isCurrStateValid = false;
        _postRend = nullptr;

        //坐标系为后处理专属：当前视口非后处理 3D（前处理/曲线等）即上下文无效
        auto viewportPrivate = VMManager->getCurrentViewportPrivate();
        if (viewportPrivate == nullptr || viewportPrivate->getViewportType() != ViewportPost3D)
            return;
        mxr::REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
        if (postRend == nullptr)
            return;
        _postRend = postRend;
        _isCurrStateValid = true;
    }

    mPostCoordinatePanel::PointRow* mPostCoordinatePanel::armedPointRow()
    {
        for (PointRow* row : { &_originRow, &_pt1Row, &_pt2Row })
            if (row && row->pickBtn && row->pickBtn->isChecked())
                return row;
        return nullptr;
    }

    mPostCoordinatePanel::PointRow* mPostCoordinatePanel::nextPickRow(PointRow* after)
    {
        PointRow* const ordered[3] = { &_originRow, &_pt1Row, &_pt2Row };
        int start = 0;
        for (int i = 0; i < 3; ++i)
        {
            if (ordered[i] == after)
            {
                start = i + 1;
                break;
            }
        }
        //可见性判定与 activateFirstVisiblePickButton 同口径（isHidden+isEnabled）
        for (int i = start; i < 3; ++i)
        {
            PointRow* row = ordered[i];
            if (row && row->group && !row->group->isHidden() && row->group->isEnabled())
                return row;
        }
        return nullptr;
    }

    void mPostCoordinatePanel::applyPickFilterState()
    {
        //每次统一重解析上下文：视口可能已切换/关闭（QPointer 已置空）
        refreshContext();
        if (!_isCurrStateValid || _postRend == nullptr)
            return;   //无后处理视口：视口侧无从落位，UI 勾选态保持

        //拾取会话期间换了视口：共享选中容器挂在新渲染器上，旧会话作废
        if (_pickSessionRend != _postRend)
        {
            _pickSessionRend = _postRend;
            _pickSessionOwnsContainer = false;
        }

        if (PointRow* armed = armedPointRow())
        {
            auto sc = _postRend->getSelectionCaculator();
            if (sc != nullptr)
            {
                if (_pickConn)
                    disconnect(_pickConn);
                _pickConn = connect(sc, &mxr::PostSelectionCalculator::signals_FinishPick,
                    this, &mPostCoordinatePanel::slot_finishPick);
            }
            _postRend->setPickFilter(mxr::PickFilter::PickMeshNode);
            if (!_pickSessionOwnsContainer)
            {
                //拾取会话起点：清共享选中容器（别的面板留下的拾取不串入本坐标系）
                getCVM->clearPick();
                _pickSessionOwnsContainer = true;
            }

            //武装态广播（工具栏拾取按钮组同步点亮；仅上升沿发，标签面板同款口径 5=节点）
            if (!_pickActiveBroadcast)
            {
                MechCommon::mMechGlobalSignals::getInstance()->activePickSig(5);
                _pickActiveBroadcast = true;
            }
        }
        else
        {
            _postRend->setPickFilter(mxr::PickFilter::PickNothing);
            _pickActiveBroadcast = false;
            if (_pickSessionOwnsContainer)
            {
                //拾取会话结束：撤本会话的拾取高亮——定义点已由持久标记呈现，
                //不在共享容器里留已选节点
                _pickSessionOwnsContainer = false;
                getCVM->clearPick();
            }
        }
    }

    void mPostCoordinatePanel::slot_finishPick(mxr::FinishPickInfo info)
    {
        //预览态拾取不消费（标签/量测同款）
        if (info.pick_operate == mxr::PickOperate::PreView)
            return;

        QTimer::singleShot(0, this, [this]() {
            //在途信号防护：singleShot 期间面板可能已隐藏/切上下文，复检后再写
            if (!_isCurrStateValid || _postRend == nullptr)
                return;
            PointRow* row = armedPointRow();
            if (row == nullptr)
                return;
            QVector3D pos;
            if (!pickedNodeCoordinate(pos))
                return;

            row->setCoord(pos);
            _pointSet |= mCoordinatePoints::slotBit(pointSlotOf(row));   //拾到即置位：定义点标记随本点上屏
            markDraftTouched();   //痕迹+记录写入+computeAxes+轴符号+定义点标记刷新

            //快速创建接力：本点视为已应用，点亮下一可拾取行；末点收工退武装
            if (_quickCreate && _quickCreate->isChecked())
            {
                if (PointRow* next = nextPickRow(row))
                {
                    row->pickBtn->setChecked(false);
                    row->pickBtn->setText(pickButtonLabel(false));
                    next->pickBtn->setChecked(true);
                    next->pickBtn->setText(pickButtonLabel(true));
                    applyPickFilterState();
                }
                else
                {
                    resetPickArmedState(false);   //三点拾取完毕（内部落 PickNothing）
                }
            }
            });
    }

    bool mPostCoordinatePanel::pickedNodeCoordinate(QVector3D& out)
    {
        out = QVector3D();
        if (!_isCurrStateValid || _postRend == nullptr)
            return false;

        /*
        * 取"刚发生的这一次拾取"的节点（号域=真实号：渲染侧节点图元 entityId 直取
        * nodeSourceIds——量测 nodeCoordinate/标签 postTagNodePos 同口径）。
        * 拾取会话期内共享选中容器不清（已拾点的高亮要留着），里面累积着本会话全部
        * 已拾节点，不能取容器首项；拾取计算器的命中集每次 startPick 先清后算，恒为
        * 最新一次拾取——取其中深度最浅（离视点最近）的节点，与单选落容器的取法一致。
        * 计算器无节点命中时回落容器末项（最近追加）
        */
        int nodeId = -1;
        bool hitFound = false;
        if (mxr::PostSelectionCalculator* calculator = _postRend->getSelectionCaculator())
        {
            const auto computeData = calculator->getMeshSelectComputeData();
            const auto nodeHits = computeData.find(mxr::SelectionInfoType::MeshNode);
            if (nodeHits != computeData.end())
            {
                float nearest = 0.0f;
                for (const mxr::MeshSelectInfoData& hit : nodeHits->second)
                {
                    if (!hitFound || hit.depth < nearest)
                    {
                        nearest = hit.depth;
                        nodeId = hit.data_id.node_id;
                        hitFound = true;
                    }
                }
            }
        }
        if (!hitFound)
        {
            mxr::SelectionDataContainer* selectionContainer = _postRend->getSelectionContainer();
            if (selectionContainer == nullptr || selectionContainer->getMeshSelectData() == nullptr)
                return false;
            const std::vector<mxr::MeshSelectInfoData>& selectDatas =
                selectionContainer->getMeshSelectData()->getSelectDataByType(mxr::SelectionInfoType::MeshNode);
            if (selectDatas.empty())
                return false;
            nodeId = selectDatas.back().data_id.node_id;
        }

        //真实号→参考构形位置（云图 q3Coordinates 同源：findPostCorpusQuery；q.node 内部
        //自折连续号，查无号 position 返 false）。拾取号已是真实号，不得再套 realIdOf
        //（realIdOf 入参是连续号，节点号非 0 起恒等时必取错/越界取不到）
        const QString postName = _postRend->getPostDataName();
        const auto q = MIOFile::findPostCorpusQuery(postName);
        if (!q || !q->valid())
            return false;
        int frame = 0;
        if (MechPreData::mPostGUIData* guidata = getCVM->getGUIDataByPostRender(_postRend))
            frame = guidata->_cloudFrame;
        if (frame < 1 && _postRend->getPostRender() != nullptr)
            frame = _postRend->getPostRender()->currentFrame();   //云图帧号未就绪（未出云图）：按视口当前帧
        MxPostStruct::Vec3 pos;
        if (!q->node(nodeId).position(frame, pos))
            return false;
        out = QVector3D(float(pos.x), float(pos.y), float(pos.z));
        return true;
    }

    QString mPostCoordinatePanel::symbolKeyOf(int id)
    {
        return QString("coordinate_%1").arg(id);
    }

    void mPostCoordinatePanel::updateCoordinateSymbol(const CoordRecord& rec)
    {
        //上下文失效时先重解析一次（编辑期间视口可能切换）；仍无效则本轮不上屏
        if (!_isCurrStateValid || _postRend == nullptr)
            refreshContext();
        if (!_isCurrStateValid || _postRend == nullptr)
            return;

        //定义点标记先行：拾到几个点就显示几个，不等轴系有效
        updatePointMarkers(rec);

        mxr::mSymbolController* controller = _postRend->GetSymbolController();
        if (controller == nullptr)
            return;

        if (!rec.axesValid)
        {
            //输入不完整/共线：只撤轴符号（名字不存在时删除为空操作），定义点标记保留
            controller->deleteSymbol(std::vector<QString>{ symbolKeyOf(rec.id) });
            controller->UpdateAllSymbol();
            _postRend->updatePaint();
            return;
        }

        //三轴符号（旧 mExCoordinatePanel::updateCoordinateData 同款链）：
        //_vec_x/_vec_xy=局部 X/Y 轴（渲染端柱画 R/T/Z、球画 R/T/P 标签由 _type 决定）
        const auto& arrow = controller->getOrCreateSymbolData<mxr::Arrow_Font_Axis_Implicit>(symbolKeyOf(rec.id));
        arrow->_point_origin = rec.origin;
        arrow->_depthState = false;
        arrow->_vec_x = rec.axisX;
        arrow->_vec_xy = rec.axisY;
        arrow->_type = static_cast<mxr::LocalAxisType>(qBound(0, rec.typeIdx, 2));
        arrow->_showState = rec.visible;   // A2：随记录显隐（树勾选）
        controller->createSymbol(arrow);
        //后处理视口需显式重建渲染数据+重绘（截面力符号同款收尾；前处理视口旧链无此步）
        controller->UpdateAllSymbol();
        _postRend->updatePaint();
    }

    void mPostCoordinatePanel::updatePointMarkers(const CoordRecord& rec)
    {
        if (_postRend == nullptr)
            return;
        //标记只属于当前选中的坐标系：别的记录（如复制出的副本随 updateCoordinateSymbol
        //走到这里）不画点，误留的也顺带清掉；轴符号照常
        if (rec.id != _curCoordId)
        {
            removePointMarkers(rec.id);
            return;
        }
        std::shared_ptr<mxr::mCommonShapeRender> shape = _postRend->getCommonShapeRender();
        if (shape == nullptr)
            return;

        const quint8 shown = mCoordinatePoints::shownSlots(rec.method, rec.pointSet);
        const QVector3D pos[3] = { rec.origin, rec.pt1, rec.pt2 };
        for (int slot = 0; slot < 3; ++slot)
        {
            const QString key = mCoordinatePoints::markerKey(rec.id, slot);
            const QString haloKey = mCoordinatePoints::markerHaloKey(rec.id, slot);
            if (!(shown & mCoordinatePoints::slotBit(slot)))
            {
                shape->deletePoint(key);        //未置位，或基准轴方式下的轴正向点/平面点
                shape->deletePoint(haloKey);
                continue;
            }
            const int axisSlot = mCoordinatePoints::axisSlotOf(rec.typeIdx, rec.mainIndex, rec.dirIndex, slot);
            const QVector3D color = (axisSlot >= 0) ? mCoordinatePoints::axisColor(axisSlot)
                                                    : mCoordinatePoints::originColor();
            //先描边后彩点：槽内同序号按创建先后绘制，后建的彩点才盖在描边上
            shape->appendPoint(haloKey, { pos[slot] }, mCoordinatePoints::haloColor(),
                kPointMarkerSize + kPointHaloWidth);
            shape->appendPoint(key, { pos[slot] }, color, kPointMarkerSize);
            shape->setPointIsShow(haloKey, rec.visible);   // A2：随记录显隐（树勾选）
            shape->setPointIsShow(key, rec.visible);
        }
        _postRend->updatePaint();
    }

    void mPostCoordinatePanel::removePointMarkers(int id)
    {
        if (_postRend == nullptr)
            return;
        std::shared_ptr<mxr::mCommonShapeRender> shape = _postRend->getCommonShapeRender();
        if (shape == nullptr)
            return;
        for (int slot = 0; slot < 3; ++slot)
        {
            shape->deletePoint(mCoordinatePoints::markerKey(id, slot));
            shape->deletePoint(mCoordinatePoints::markerHaloKey(id, slot));
        }
        _postRend->updatePaint();
    }

    void mPostCoordinatePanel::releasePointMarkers()
    {
        //标记只属于当前选中的坐标系：换编辑对象/退出编辑/面板切走时撤，重新选中回画
        if (_curCoordId >= 0)
            removePointMarkers(_curCoordId);
    }

    void mPostCoordinatePanel::removeCoordinateSymbol(int id)
    {
        removePointMarkers(id);   //轴符号与定义点标记随记录一并撤除
        if (_postRend == nullptr)
            return;
        mxr::mSymbolController* controller = _postRend->GetSymbolController();
        if (controller == nullptr)
            return;
        controller->deleteSymbol(std::vector<QString>{ symbolKeyOf(id) });
        controller->UpdateAllSymbol();
        _postRend->updatePaint();
    }

    int mPostCoordinatePanel::pointSlotOf(const PointRow* row) const
    {
        return row == &_pt1Row ? mCoordinatePoints::AxisPoint
             : row == &_pt2Row ? mCoordinatePoints::PlanePoint
             : mCoordinatePoints::Origin;
    }

    QString mPostCoordinatePanel::pickButtonLabel(bool armed) const
    {
        return armed
            ? (isCN() ? QStringLiteral(u"正在拾取节点…") : QStringLiteral("Picking node..."))
            : (isCN() ? QStringLiteral(u"拾取节点") : QStringLiteral("Pick Node"));
    }

    QString mPostCoordinatePanel::axLetter(int axisIdx)
    {
        static const QString letters[3] = { QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z") };
        return letters[qBound(0, axisIdx, 2)];
    }

    /*
    * ============================ 名称校验 ============================
    */

    void mPostCoordinatePanel::slot_onNameTextChanged(const QString& text)
    {
        Q_UNUSED(text);
        QString err;
        const QString name = _nameEdit->text().trimmed();
        const CoordRecord* rec = (_curCoordId >= 0 && isEditing()) ? recordById(_curCoordId) : nullptr;
        if (name.isEmpty())
        {
            err = isCN() ? QStringLiteral(u"名称不能为空") : QStringLiteral("Name cannot be empty");
        }
        else if (rec != nullptr && name != rec->name)
        {
            //重名即时校验（会话记录查重，排除自身当前名）
            if (coordinateNameExists(name, rec->id))
                err = isCN() ? QStringLiteral(u"该名称已存在，请使用其他名称")
                             : QStringLiteral("Name already exists");
        }
        _nameEdit->setStyleSheet(err.isEmpty() ? QString() : QStringLiteral("border:1px solid #d95151;"));
        _nameErrorLabel->setText(err);
        _foldBasic->setRowVisible(_nameErrorLabel, !err.isEmpty());
        _foldBasic->refreshLayout();
    }

    void mPostCoordinatePanel::slot_commitName()
    {
        CoordRecord* rec = (_curCoordId >= 0 && isEditing()) ? recordById(_curCoordId) : nullptr;
        if (rec == nullptr)
            return;
        const auto rollback = [this](const QString& cur)
        {
            //空名/重名回滚当前名（校验行同步消除）
            _nameEdit->blockSignals(true);
            _nameEdit->setText(cur);
            _nameEdit->blockSignals(false);
            slot_onNameTextChanged(cur);
        };
        const QString next = _nameEdit->text().trimmed();
        if (next.isEmpty() || next == rec->name)
        {
            rollback(rec->name);
            return;
        }
        //重名拒绝并回滚（即时校验已提示过，此处兜底）
        if (coordinateNameExists(next, rec->id))
        {
            rollback(rec->name);
            return;
        }
        rec->name = next;
        emit MechCommon::mMechGlobalSignals::getInstance()->createUpdateCoordinateSig(false, rec->id);
    }

    /*
    * ============================ 语言切换 ============================
    */

    void mPostCoordinatePanel::slot_changeLanguage(int language)
    {
        Q_UNUSED(language);
        const bool cn = isCN();

        //折叠组标题
        _foldBasic->setTitle(cn ? QStringLiteral(u"基本信息") : QStringLiteral("Basic Info"));
        _foldPos->setTitle(cn ? QStringLiteral(u"位置与方向") : QStringLiteral("Position & Orientation"));

        //行标签
        _nameLabel->setText(cn ? QStringLiteral(u"名称") : QStringLiteral("Name"));
        _typeLabel->setText(cn ? QStringLiteral(u"类型") : QStringLiteral("Type"));
        _defineLabel->setText(cn ? QStringLiteral(u"定义方式") : QStringLiteral("Definition"));
        _mainAxisLabel->setText(cn ? QStringLiteral(u"坐标系主轴") : QStringLiteral("Primary Axis"));
        _secondAxisLabel->setText(cn ? QStringLiteral(u"第二个轴") : QStringLiteral("Second Axis"));
        _planeLabel->setText(cn ? QStringLiteral(u"参考平面") : QStringLiteral("Ref Plane"));

        //名称占位与快速创建
        _nameEdit->setPlaceholderText(cn ? QStringLiteral(u"坐标系名称") : QStringLiteral("Coordinate system name"));
        _quickCreate->setText(cn ? QStringLiteral(u"快速创建") : QStringLiteral("Quick Create"));
        _quickCreate->setToolTip(cn ? QStringLiteral(u"拾取到点后自动应用，并按 原点→轴正向点→平面点 接力")
            : QStringLiteral("Auto-apply on pick, relaying origin → axis point → plane point"));
        _sphereNoteLabel->setText(cn
            ? QStringLiteral(u"球坐标系：θ 为极角（与 +Z 轴夹角），φ 为方位角（XOY 面内自 +X 轴起）")
            : QStringLiteral("Spherical: θ = polar angle (from +Z), φ = azimuth (from +X in XOY)"));

        //类型下拉（blockSignals 保选重灌，防 currentIndexChanged 触发类型切换槽）
        int idx = _comboType->currentIndex();
        _comboType->blockSignals(true);
        _comboType->clear();
        _comboType->addItems(cn
            ? QStringList{ QStringLiteral(u"直角坐标系"), QStringLiteral(u"柱坐标系"), QStringLiteral(u"球坐标系") }
            : QStringList{ QStringLiteral("Cartesian"), QStringLiteral("Cylindrical"), QStringLiteral("Spherical") });
        _comboType->setCurrentIndex(idx);
        _comboType->blockSignals(false);

        //定义方式（setOptions 按文字保选中会回落第 0 项并发信号——先 blockSignals+索引回置）
        idx = _defineChoice->currentIndex();
        _defineChoice->blockSignals(true);
        _defineChoice->setOptions(cn
            ? QStringList{ QStringLiteral(u"三点"), QStringLiteral(u"基准轴") }
            : QStringList{ QStringLiteral("3 Points"), QStringLiteral("Datum Axes") });
        _defineChoice->setCurrentIndex(idx);
        _defineChoice->blockSignals(false);

        //主轴（选项文字随语言重建；平面/第二轴选项在 applyAxisReferences 内按语言重算）
        idx = _mainAxisChoice->currentIndex();
        _mainAxisChoice->blockSignals(true);
        _mainAxisChoice->setOptions(cn
            ? QStringList{ QStringLiteral(u"X轴"), QStringLiteral(u"Y轴"), QStringLiteral(u"Z轴") }
            : QStringList{ QStringLiteral("X Axis"), QStringLiteral("Y Axis"), QStringLiteral("Z Axis") });
        _mainAxisChoice->setCurrentIndex(idx);
        _mainAxisChoice->blockSignals(false);
        const int keepDir = _dirIndex;
        applyAxisReferences();   //重灌平面/第二轴（内部 _dirIndex 置 0）
        _dirIndex = keepDir;
        _planeChoice->blockSignals(true);
        _planeChoice->setCurrentIndex(keepDir);
        _planeChoice->blockSignals(false);
        _secondAxisChoice->blockSignals(true);
        _secondAxisChoice->setCurrentIndex(keepDir);
        _secondAxisChoice->blockSignals(false);

        //方向行下拉与附属件
        for (DirRow* row : { &_dir1Row, &_dir2Row })
        {
            if (!row || !row->combo)
                continue;
            idx = row->combo->currentIndex();
            row->combo->blockSignals(true);
            row->combo->clear();
            row->combo->addItems(cn
                ? QStringList{ QStringLiteral(u"全局X轴"), QStringLiteral(u"全局Y轴"), QStringLiteral(u"全局Z轴"), QStringLiteral(u"自定义矢量") }
                : QStringList{ QStringLiteral("Global X"), QStringLiteral("Global Y"), QStringLiteral("Global Z"), QStringLiteral("Custom Vector") });
            row->combo->setCurrentIndex(idx);
            row->combo->blockSignals(false);
            if (row->reverse)
                row->reverse->setText(cn ? QStringLiteral(u"反向") : QStringLiteral("Reverse"));
        }

        //点行应用钮/拾取钮文案
        for (PointRow* row : { &_originRow, &_pt1Row, &_pt2Row })
        {
            if (!row)
                continue;
            if (row->applyBtn)
                row->applyBtn->setText(cn ? QStringLiteral(u"应用") : QStringLiteral("Apply"));
            if (row->pickBtn)
                row->pickBtn->setText(pickButtonLabel(row->pickBtn->isChecked()));
        }

        //组标题与错误行按新语言重估
        updatePointGroupTitles();
        slot_onNameTextChanged(_nameEdit->text());
    }

    /*
    * ============================ 生命周期 ============================
    */

    void mPostCoordinatePanel::showEvent(QShowEvent* event)
    {
        /*
        * 与 hideEvent 对称：面板重显（宿主挂载序的 hide→show、dock 切回）时
        * 恢复首个可见拾取钮的武装态——hide 侧熄灭而 show 侧不恢复会造成
        * "面板其实一直可见、武装态却丢了"的不对称（ui-shot 挂载序列实证）
        */
        activateFirstVisiblePickButton();
        //面板重显（hide 侧撤了的定义点标记）随选中回画——正编辑哪个坐标系就画哪个
        if (isEditing() && _curCoordId >= 0)
        {
            if (const CoordRecord* rec = recordById(_curCoordId))
                updatePointMarkers(*rec);
        }
        mPanelBase::showEvent(event);
    }

    void mPostCoordinatePanel::hideEvent(QHideEvent* event)
    {
        //面板切走（共享 dock 切页/总复位）时退出拾取武装态
        //（resetPickArmedState 内经 applyPickFilterState 落视口 PickNothing）
        resetPickArmedState(false);
        //选中离开：定义点标记随撤（showEvent 按当前编辑对象回画）
        releasePointMarkers();
        //断开 FinishPick 连接（宿主/视口对象判空后再用——QPointer 可能已置空）
        if (_pickConn)
        {
            disconnect(_pickConn);
            _pickConn = QMetaObject::Connection{};
        }
        _pickActiveBroadcast = false;
        if (_isCurrStateValid && _postRend)
            _postRend->setPickFilter(mxr::PickFilter::PickNothing);
        mPanelBase::hideEvent(event);
    }
}
