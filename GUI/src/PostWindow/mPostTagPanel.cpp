#include "mPostCorpusUiHelpers.h"   // qDbByName/qCurrentPostDb 过渡折回（X1 1c；1d 末随 db 消亡）
#include "mIMxdbFileNewChain.h"   // findPostFrameTable（X1 件2）/findPostCorpusQuery（锚点死链重接）
#include "PostBridge/PostCorpusQuery.h"   // q 门面完整类型（值/节点/部件/帧四族只读查询）
#include "mPostTagPanel.h"
#include "mColorButton.h"
#include "mViewportModelManager.h"
#include "mxr/view/REBUILD_PostRend.h"
#include "mxr/view/REBUILD_PostRender.h"
#include "mxr/view/PostSelectionCalculator.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mViewportModel.h"
#include "mAppConfiguration.h"
#include "mMechGlobalSignals.h"
#include "mGroupBox.h"
#include "mChoiceGroup.h"
#include "mPanelTable.h"
#include "mPostGeneralPickUp.h"   //拾取对象通用拾取条工厂（云图/向量图对象选择同款；含控制器/视图/数据头）

//注释标签接入：样式结构与工具接口（InteractionCore install 树）
#include "InteractionCore/Controller/InteractionToolManager.h"
#include "InteractionCore/Tool/AnnotationLabelTool.h"
//实体依附锚点：节点世界坐标查询（后处理数据库/前处理几何引擎）
#include "mPostDataManager.h"
#include "mPostGUIData.h"
#include <mGeoManager.h>
#include "PostViewportWidget.h"
#include "PreViewportWidget.h"

#include <QComboBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QGridLayout>
#include <QTableWidget>
#include <QHeaderView>
#include <QLabel>
#include <QCheckBox>
#include <QLineEdit>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QPlainTextEdit>
#include <QStyledItemDelegate>
#include <QPainter>
#include <QStyle>
#include <QFontMetricsF>
#include <QShortcut>
#include <QTimer>
#include <QCursor>
#include <QScreen>
#include <QGuiApplication>
#include <QToolTip>
#include <algorithm>

using namespace MechCommon;
namespace PostWindow
{
    namespace
    {
        //“通用结构软件界面UI设计规则”标准档令牌（--std-*，与测量面板同源）
        const char* kText       = "#424B57";	//正文 --std-text
        const char* kMuted      = "#788391";	//辅助文字 --std-muted
        const char* kDisabled   = "#A6AFBB";	//禁用文字 --std-disabled
        const char* kCtrlBorder = "#DCE2E9";	//控件描边 --std-border
        const char* kLineBorder = "#E4E8EE";	//表格分隔线
        const char* kPrimary    = "#1890FF";	//主蓝 --std-primary
        const char* kSelBg      = "#E8F3FF";	//选中底色 --std-selected
        const char* kDanger     = "#BF3434";	//删除红 --std-error

        //名称表头排序箭头（图灰；SortArrowHeader 专用，2026-11-16 表格收编后唯一保留的表头私值）
        const char* kTagSort     = "#999999";	//名称表头排序箭头（图灰）

        //标准档尺寸令牌：控件 26 / 管理表格行 26 / 筛选 88 / 行距 6
        const int kControl = 26;			//--std-control
        const int kFilterW = 88;			//管理筛选宽 --std-manager-filter-width

        //主操作蓝按钮（创建）：蓝底白字，悬停深蓝，禁用灰（--std-action/-hover）
        const char* kPrimaryBtnQss =
            "QPushButton{background:#1677C8;border:1px solid #1677C8;color:#FFFFFF;border-radius:2px;}"
            "QPushButton:hover{background:#1267B0;border:1px solid #1267B0;}"
            "QPushButton:disabled{background:#F5F7FA;border:1px solid #DCE2E9;color:#A6AFBB;}";

        //表尾文字钮（全选/显示/隐藏/删除）：透明底、悬停浅蓝、禁用灰字
        const char* kFooterBtnQss =
            "QPushButton{border:0;background:transparent;color:#424B57;border-radius:2px;padding:0 6px;}"
            "QPushButton:hover{background:#F0F7FF;}"
            "QPushButton:disabled{color:#A6AFBB;background:transparent;}";

        //次操作描边钮（取消编辑）：白底常规描边，悬停浅蓝描边
        const QByteArray kSecondaryBtnQssBa = QString(
            "QPushButton{background:#FFFFFF;border:1px solid %1;color:#424B57;border-radius:2px;}"
            "QPushButton:hover{border-color:#1677C8;color:#1677C8;}"
            "QPushButton:disabled{background:#F5F7FA;border-color:#DCE2E9;color:#A6AFBB;}")
            .arg(kLineBorder).toUtf8();
        const char* kSecondaryBtnQss = kSecondaryBtnQssBa.constData();

        //数据字段选项（原型 note-field option 序）
        struct FieldDef { const char* cn; const char* en; };
        const FieldDef kFieldDefs[] = {
            { "当前帧",   "Current Frame" },
            { "仿真步",   "Sim Step" },
            { "模型名称", "Model Name" },
            { "工况名称", "Case Name" },
            { "对象编号", "Object ID" },
            { "对象名称", "Object Name" },
            { "对象坐标", "Object Coord" },
            { "结果数值", "Result Value" },
        };
        const int kFieldCount = sizeof(kFieldDefs) / sizeof(kFieldDefs[0]);

        //附着对象类型（表格"类型"列 + 拾取域）
        const char* kTypeCn[] = { "节点", "单元", "部件" };
        const char* kTypeEn[] = { "Node", "Element", "Part" };

        //名称表头排序箭头（2026-11-12 参考图2）：基类绘制后于"名称"标题文字右侧紧贴
        //叠画灰色 ⇅ 双向小箭头，纯装饰不接排序（图仅名称列有箭头，类型/显隐/颜色无）；
        //QHeaderView 绘制不走 itemDelegate，只能子类化 paintSection
        class SortArrowHeader : public QHeaderView
        {
        public:
            explicit SortArrowHeader(QWidget* parent = nullptr)
                : QHeaderView(Qt::Horizontal, parent) {}

        protected:
            void paintSection(QPainter* painter, const QRect& rect, int logicalIndex) const override
            {
                QHeaderView::paintSection(painter, rect, logicalIndex);
                if (logicalIndex != 1 || !model())
                    return;
                const QString text = model()->headerData(1, Qt::Horizontal, Qt::DisplayRole).toString();
                if (text.isEmpty())
                    return;
                //按 QSS 段字号 11px 量文字宽（字体族继承表头部件），箭头紧贴其后
                QFont f = font();
                f.setPixelSize(11);
                const qreal cx = rect.left() + 3	//QSS padding-left:3px
                    + QFontMetricsF(f).horizontalAdvance(text) + 4 + 4;
                const qreal cy = rect.center().y();
                const QPointF up[3] = {
                    QPointF(cx - 4, cy - 1), QPointF(cx + 4, cy - 1), QPointF(cx, cy - 5) };
                const QPointF down[3] = {
                    QPointF(cx - 4, cy + 1), QPointF(cx + 4, cy + 1), QPointF(cx, cy + 5) };
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing);
                painter->setPen(Qt::NoPen);
                painter->setBrush(QColor(kTagSort));
                painter->drawPolygon(up, 3);
                painter->drawPolygon(down, 3);
                painter->restore();
            }
        };

        //q 直读当前帧节点世界坐标（基准 position+原始位移；号域=真实号，q 内部
        //折连续号）——nodeWorldPos 后处理分支与单元/部件均值逐点共用的原子读；
        //换算口径与量测工具 nodeCoordinate/toQVector3D 同源（double 折 float，
        //桥投影写 db 时已折过一次，不引入新舍入口）
        bool postTagNodePos(const postbridge::PostCorpusQuery& q, int frameId,
            int nodeId, QVector3D& out)
        {
            MxPostStruct::Vec3 pv;
            if (!q.node(nodeId).position(frameId, pv))
                return false;
            const MxPostStruct::Vec3 dv = q.node(nodeId).displacement(frameId);
            out = QVector3D(float(pv.x + dv.x), float(pv.y + dv.y), float(pv.z + dv.z));
            return true;
        };

    }

    mPostTagPanel::mPostTagPanel(QWidget* parent)
        : mPanelBase(parent)
        , _preRend(nullptr)
        , _postRend(nullptr)
        , _isCurrPostViewport(true)
        , _isCurrStateValid(false)
    {
        setupUI();

        //折叠区注册到基类统一管理
        m_foldWidgets.append(_manageFold);
        m_foldWidgets.append(_toolFold);
        m_foldWidgets.append(_advFold);

        //通用拾取条激活/失活收口（用户点击条体与程序化武装共用；视口过滤器/
        //工具栏广播/文案随激活态联动——云图/向量图 slot_objectPickActiveChanged 同款）
        connect(_pickController, &mPostPickWidgetController::pickActiveChanged,
            this, &mPostTagPanel::slot_objectPickActiveChanged);
        connect(_btnCancelEdit, &QPushButton::clicked, this, &mPostTagPanel::slot_cancelEditClicked);
        connect(_btnApplyEdit, &QPushButton::clicked, this, &mPostTagPanel::slot_applyEditClicked);
        connect(_btnInsertField, &QPushButton::clicked, this, &mPostTagPanel::slot_insertFieldClicked);

        //即时保存（勾选态）：任意面板编辑 → slot_instantEditChanged（同轮合并）
        //转"保存修改"同效应用（文字+样式+附着参数；未勾选内部直接返回）
        connect(_contentEdit, &QPlainTextEdit::textChanged,
            this, &mPostTagPanel::slot_instantEditChanged);
        //标签内容多勾即时批量（2026-11-26 用户需求：批量生效范围加标签内容）：
        //即时保存勾选且多勾时，内容编辑即时作用到全部勾选标签（与显示样式/高级
        //设置多勾即时直达同口径；不勾即时保存走"保存修改"按钮批量）。只挂
        //textChanged——通用即时链 slot_instantEditChanged 还由附着方式/窗口参数/
        //名称提交等触发，多勾下不能借它批量改内容（切附着对象之类无关操作会把
        //表单内容盖到全部勾选标签上）
        connect(_contentEdit, &QPlainTextEdit::textChanged, this, [this]() {
            if (!_checkInstantSave || !_checkInstantSave->isChecked())
                return;
            if (checkedRecordIndexes().size() <= 1)
                return;		//未勾选/恰勾 1 个走通用即时链（单标签应用/不动作）
            applyContentToCheckedRecords();
            });
        //显示样式/高级设置族（2026-11-24 用户需求：字号/精度/格式/对齐/边框
        //不勾即时保存也即时同步）→ applyLiveStyleEdits 直达选中标签
        connect(_fontSizeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &mPostTagPanel::applyLiveStyleEdits);
        connect(_precisionSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &mPostTagPanel::applyLiveStyleEdits);
        connect(_formatCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &mPostTagPanel::applyLiveStyleEdits);
        connect(_alignChoice, &MxFunctions::mChoiceGroup::currentIndexChanged,
            this, &mPostTagPanel::applyLiveStyleEdits);
        connect(_checkBorder, &QCheckBox::toggled, this, &mPostTagPanel::applyLiveStyleEdits);
        connect(_borderCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &mPostTagPanel::applyLiveStyleEdits);
        //窗口/坐标条件行参数（对应"保存修改"的窗口重定位/坐标改绑分支）
        connect(_windowAnchorCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &mPostTagPanel::slot_instantEditChanged);
        connect(_windowXSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &mPostTagPanel::slot_instantEditChanged);
        connect(_windowYSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &mPostTagPanel::slot_instantEditChanged);
        connect(_systemCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &mPostTagPanel::slot_instantEditChanged);
        connect(_coordXSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &mPostTagPanel::slot_instantEditChanged);
        connect(_coordYSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &mPostTagPanel::slot_instantEditChanged);
        connect(_coordZSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &mPostTagPanel::slot_instantEditChanged);

        //即时保存勾选：操作行（取消编辑+保存修改）整行摘除/恢复——截面目共享
        //编辑控制器 mPostObjectEditController::refresh 的 _buttonRow->setVisible
        //(!immediate) 同款（面板侧行级摘插走 FoldSection::setRowVisible，行距
        //一并收起+折叠高度帽同步；应用全改走即时链，操作行只剩复选框行）
        connect(_checkInstantSave, &QCheckBox::toggled, this, [this](bool checked) {
            if (_actionRowHost)
                _toolFold->setRowVisible(_actionRowHost, !checked);
            //拾取对象常激活与即时保存解耦（2026-11-24：不勾也常激活）——勾选
            //状态不再驱动拾取武装/退出；手动取消（ESC/再点入口）仍可暂停拾取
        });

        //显示名称（全局显示设置，2026-11-24 用户需求：作用全部已创建标签而非
        //仅选中标签，与"底色"同口径）：勾选=全部标签文字首行拼各自标签名，
        //取消=全部还原为纯内容（逐记录重拼+重解析 {{字段}}，slot_showNameToggled）
        connect(_checkShowName, &QCheckBox::toggled, this, &mPostTagPanel::slot_showNameToggled);

        //名称编辑即时链走提交式（editingFinished=回车/失焦，非逐键）：渲染层
        //重命名是读全量属性建新删旧，逐键触发会闪烁抖动；手动模式经"保存
        //修改"按钮同链改名（2026-11-21 用户需求：改名同步列表名称列/模型树）
        connect(_nameEdit, &QLineEdit::editingFinished,
            this, &mPostTagPanel::slot_instantEditChanged);

        connect(_methodChoice, &MxFunctions::mChoiceGroup::currentIndexChanged,
            this, &mPostTagPanel::slot_attachMethodChanged);
        connect(_objectChoice, &MxFunctions::mChoiceGroup::currentIndexChanged,
            this, &mPostTagPanel::slot_attachObjectChanged);

        //管理列表：复选联动/显隐切换/颜色取色
        connect(_table, &QTableWidget::itemChanged, this, &mPostTagPanel::slot_itemChanged);
        //行选中=表单回填该行已存值（2026-11-25 起仅作查看回填：编辑目标由
        //勾选驱动，行选中不再作为作用目标）+模型树"标签"分支高亮跟随；树点击
        //selectRow/新建登记/勾选置当前 selectRow 同经本槽（回填幂等）
        connect(_table, &QTableWidget::itemSelectionChanged,
            this, &mPostTagPanel::slot_currentRecordChanged);
        connect(_table, &QTableWidget::cellClicked, this, [this](int row, int col) {
            if (col == 3)
            {
                QTableWidgetItem* nameIt = _table->item(row, 1);
                const int di = nameIt ? dataIndexById(nameIt->data(Qt::UserRole).toInt()) : -1;
                if (di < 0) return;
                _records[di].visible = !_records[di].visible;
                _table->setSortingEnabled(false);
                renderRow(row);
                _table->setSortingEnabled(true);
                _table->horizontalHeader()->setSortIndicatorShown(false);
                //同步渲染层单标签显隐（经统一评估：自动隐藏勾选时与遮挡态合成，
                //最终可见=记录可见 且 非遮挡；未勾选即记录可见位直达）
                updateAutoHideVisibility();
            }
            else if (col == 4)
            {
                slot_showColorPopup(row);
            }
            });
        connect(_btnSelectAll, &QPushButton::clicked, this, &mPostTagPanel::slot_selectAllClicked);
        connect(_btnShow, &QPushButton::clicked, this, &mPostTagPanel::slot_showSelectedClicked);
        connect(_btnHide, &QPushButton::clicked, this, &mPostTagPanel::slot_hideSelectedClicked);
        connect(_btnDelete, &QPushButton::clicked, this, &mPostTagPanel::slot_deleteButton);
        connect(_btnNew, &QPushButton::clicked, this, &mPostTagPanel::slot_newButton);
        connect(_searchEdit, &QLineEdit::textChanged, this, &mPostTagPanel::slot_searchChanged);
        connect(_typeFilterCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &mPostTagPanel::slot_typeFilterChanged);

        //名称行色块点击取色
        connect(_nameColorSwatch, &QToolButton::clicked, this, &mPostTagPanel::slot_nameColorClicked);

        //高级设置联动
        connect(_checkBorder, &QCheckBox::stateChanged, this, &mPostTagPanel::slot_borderEnabledChanged);

        //锚定到屏幕勾选即时切换勾选标签的锚定空间（引擎专用接口，切换瞬间
        //冻结屏幕位置无跳变；2026-11-25 勾选驱动：作用全部勾选标签，未勾选
        //不动作）——创建与"保存修改"经样式整包（currentLabelStyle().screenAnchored）
        //同字段生效；样式整包随 applyLiveStyleEdits 批量链跟进
        connect(_checkAnchor, &QCheckBox::toggled, this, [this](bool checked) {
            if (auto* tool = annotationLabelTool())
            {
                for (int bdi : checkedRecordIndexes())
                {
                    if (_records.at(bdi).pending)
                        continue;
                    tool->setAnnotationLabelScreenAnchored(_records.at(bdi).name, checked);
                }
            }
            applyLiveStyleEdits();
        });

        //自动隐藏（2026-11-24 用户需求）：勾选后实体锚标签随模型遮挡隐现（相机
        //变化即时重评）；取消勾选全部按记录可见位恢复
        connect(_checkAutoHide, &QCheckBox::toggled,
            this, &mPostTagPanel::updateAutoHideVisibility);

        //底色勾选实时作用于全部已有标签（全局显示设置；自动隐藏/显示名称为记录态，后者在创建时拼入文字）
        connect(_checkFill, &QCheckBox::stateChanged, this, [this](int state) {
            if (auto* tool = annotationLabelTool())
            {
                const bool hasBack = state == Qt::Checked;
                for (const QString& n : tool->getAnnotationLabelNames())
                {
                    mxr::AnnotationLabelStyle style;
                    if (tool->getAnnotationLabelStyle(n, style))
                    {
                        style.hasBack = hasBack;
                        tool->updateAnnotationLabelStyle(n, style);
                    }
                }
            }
            });

        //拾取行清空已并入拾取入口交互（再次点击退出拾取即清态）

        //Esc 取消拾取（面板隐藏时快捷键自动失效）
        QShortcut* escShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), this);
        escShortcut->setContext(Qt::WindowShortcut);
        connect(escShortcut, &QShortcut::activated, this, &mPostTagPanel::exitPickMode);

        //定义折叠组收起即退出拾取（对齐原型互斥模式）；展开且即时保存勾选时
        //重新武装拾取（常激活语义，收起期间的退出在展开时自动恢复）
        connect(_toolFold, &FoldSection::foldExpandChanged, this, [this](bool expand) {
            if (!expand)
                exitPickMode();
            else
                syncPickArming();
            });

        //切换界面语言（随全局语言信号刷新）
        connect(MxFunctions::mGlobalSignals::getInstance(), SIGNAL(updateTranslator(int)),
            this, SLOT(slot_changeLanguage(int)));
        slot_changeLanguage(MAppConfiguration::mAppConfiguration::getInstance()->_language);

        //换帧跟随（标注面板同款信号）：动画播放/云图切帧刷新含 {{字段}} 标签的文字
        connect(mMechGlobalSignals::getInstance(), SIGNAL(postCloudFrameChanged(int)),
            this, SLOT(slot_frameChanged(int)));

        //视图切换（换模型/换视图均发本信号）：标签记录按视口隔离，面板随当前
        //视图切换记录集与渲染上下文（否则沿用上一视图的标签数据）
        connect(VMManager, &MechPreData::mViewportModelManager::currentViewportChanged,
            this, &mPostTagPanel::slot_currentViewportChanged);
        //视口销毁：其暂存的标签记录集随之作废（渲染层标签随视口一并销毁）
        connect(VMManager, &MechPreData::mViewportModelManager::sig_viewportRemoved,
            this, [this](int viewportID) { _recordSets.remove(viewportID); });

        refreshEmptyState();
        syncManagerState();

        //（原 setMinimumWidth(319) 已删，2026-11-27 窄栏裁切排查：与"Info dock 最小宽 280"矛盾，下限回归内容最小宽）
    }

    mPostTagPanel::~mPostTagPanel()
    {
        if (_pickConn)
        {
            disconnect(_pickConn);
        }
    }

    void mPostTagPanel::setupUI()
    {
        _mainLayout = new QVBoxLayout(this);
        //原型 parameter-panel：内容左右 4、顶部 6（与测量面板同款）
        _mainLayout->setContentsMargins(4, 6, 4, 0);

        /********************标签数据列表********************/
        _manageFold = new FoldSection(QString::fromUtf8("标签数据列表"), this);
        //跨列行几何=表单边距（同测量面板管理组口径）：边距必须保持 0，底边距 4 补组间距
        if (auto* form = _manageFold->layout())
        {
            form->setContentsMargins(0, 10, 0, 4);
        }

        //筛选行：类型筛选 88 + 名称搜索占满（间距 10 同测量面板实测）
        QWidget* filterRow = new QWidget(this);
        QHBoxLayout* filterLayout = new QHBoxLayout(filterRow);
        filterLayout->setContentsMargins(0, 0, 0, 0);
        filterLayout->setSpacing(10);
        _typeFilterCombo = new QComboBox(filterRow);
        _typeFilterCombo->setObjectName("mTagTypeFilter");
        _typeFilterCombo->setFixedHeight(kControl);
        _typeFilterCombo->setFixedWidth(kFilterW);
        filterLayout->addWidget(_typeFilterCombo);
        _searchEdit = new QLineEdit(filterRow);
        _searchEdit->setObjectName("mTagSearchEdit");
        _searchEdit->setClearButtonEnabled(true);
        _searchEdit->setFixedHeight(kControl);
        filterLayout->addWidget(_searchEdit, 1);
        _manageFold->addRow(filterRow);

        //记录列表（复选/名称/类型/显隐/颜色；共享管理表格件 mPanelTable：样式/行高/
        //表头/网格线与颜色格、眼睛委托统一（UiPalette/UiMetrics 令牌归一），空态覆盖层内置；
        //2026-11-16 收编说明：原 #E9E9E9/#1A1A1A/#D0D0D0 表头专值与深灰眼睛、直角无描边
        //色块随之归一到共享口径——差异见 doc/管理表格共享控件替换差异表-20261116.md）
        _table = new MxFunctions::mPanelTable(0, 5, this);
        _table->setObjectName("mTagTable");
        //表头换 SortArrowHeader（名称列叠画 ⇅ 箭头）：须在下方表头配置前替换，
        //后续 setSectionResizeMode/列宽等作用于新实例
        _table->setHorizontalHeader(new SortArrowHeader(_table));
        _table->setGridMode(MxFunctions::mPanelTable::GridMode::GridLines);
        _table->setEyeColumn(3);
        _table->setColorColumn(4);
        _table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
        _table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        _table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
        _table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
        _table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
        //列宽（2026-11-12 参考图2比例 名称42/类型25/显隐16/颜色16）：复选 26 /
        //类型 72 / 显隐 45 / 颜色 45 固定，名称 Stretch 吃剩余（319 面板下约 119≈42%）
        _table->setColumnWidth(0, 26);
        _table->setColumnWidth(2, 72);
        _table->setColumnWidth(3, 45);
        _table->setColumnWidth(4, 45);
        _table->setSelectionBehavior(QAbstractItemView::SelectRows);
        _table->setSelectionMode(QAbstractItemView::SingleSelection);
        _table->horizontalHeader()->setSortIndicatorShown(false);

        QWidget* tableHost = new QWidget(this);
        QVBoxLayout* tableLay = new QVBoxLayout(tableHost);
        tableLay->setContentsMargins(0, 0, 0, 0);
        tableLay->addWidget(_table);
        tableHost->setFixedHeight(184);	//M2：表头 26 + 最小六行 26×6 + 边框 2
        _manageFold->addRow(tableHost);

        //表尾：[全选][已选 N 项]…[显示][隐藏][删除（红字）]
        QWidget* footerRow = new QWidget(this);
        QHBoxLayout* footerLayout = new QHBoxLayout(footerRow);
        footerLayout->setContentsMargins(0, 0, 0, 0);
        footerLayout->setSpacing(6);
        _btnSelectAll = new QPushButton(footerRow);
        _btnSelectAll->setStyleSheet(kFooterBtnQss);
        _btnSelectAll->setFixedSize(40, kControl);	//全局 QSS width:80 会撑宽，钉死 40
        _btnSelectAll->setEnabled(false);
        footerLayout->addWidget(_btnSelectAll);
        //已选计数（原型 note-selected-count：紧随全选钮自然宽，flex 由其后弹簧承担）
        _managerStatusLabel = new QLabel(footerRow);
        _managerStatusLabel->setStyleSheet(
            QString("QLabel{color:%1;font-size:11px;border:0;background:transparent;}").arg(kMuted));
        footerLayout->addWidget(_managerStatusLabel);
        footerLayout->addSpacing(2);
        footerLayout->addStretch();
        _btnShow = new QPushButton(footerRow);
        _btnShow->setStyleSheet("QPushButton{padding:0 6px;}");
        _btnShow->setFixedSize(40, kControl);
        _btnShow->setEnabled(false);
        footerLayout->addWidget(_btnShow);
        _btnHide = new QPushButton(footerRow);
        _btnHide->setStyleSheet("QPushButton{padding:0 6px;}");
        _btnHide->setFixedSize(40, kControl);
        _btnHide->setEnabled(false);
        footerLayout->addWidget(_btnHide);
        _btnDelete = new QPushButton(footerRow);
        _btnDelete->setStyleSheet(
            QString("QPushButton{padding:0 6px;}QPushButton:enabled{color:%1;}").arg(kDanger));
        _btnDelete->setFixedSize(40, kControl);
        _btnDelete->setEnabled(false);
        footerLayout->addWidget(_btnDelete);
        //新建（2026-11-13 用户参考图：最右侧蓝实心主操作钮）——点击新增
        //标签_N 占位条目并回填标签定义区名称，编辑后经"保存修改"落地视口
        _btnNew = new QPushButton(footerRow);
        _btnNew->setObjectName("mTagNewBtn");
        _btnNew->setStyleSheet(kPrimaryBtnQss);
        _btnNew->setFixedSize(40, kControl);
        footerLayout->addWidget(_btnNew);
        _manageFold->addRow(footerRow);

        //全部标签显示设置：三等分复选（原型 measurement-list-options 三列网格）
        QWidget* optionsRow = new QWidget(this);
        QHBoxLayout* optionsLayout = new QHBoxLayout(optionsRow);
        optionsLayout->setContentsMargins(0, 0, 0, 2);	//末行控件底边框余量（高分屏缩放裁边防御）
        optionsLayout->setSpacing(6);
        _checkAutoHide = new QCheckBox(optionsRow);
        _checkFill = new QCheckBox(optionsRow);
        _checkFill->setChecked(true);      //默认白底（参考图形态：白底+细边框）
        _checkShowName = new QCheckBox(optionsRow);
        for (QCheckBox* chk : { _checkAutoHide, _checkFill, _checkShowName })
        {
            optionsLayout->addWidget(chk, 1);
        }
        _manageFold->addRow(optionsRow);

        _mainLayout->addWidget(_manageFold);

        /********************标签定义********************/
        _toolFold = new FoldSection(QString::fromUtf8("标签定义"), this);
        if (auto* form = _toolFold->layout())
        {
            form->setContentsMargins(8, 6, 8, 0);
        }

        //标签名称 + 颜色（measurement-name-color：输入框占满 + 26×26 色块，间距 6）
        _nameEdit = new QLineEdit(this);
        _nameEdit->setObjectName("mTagNameEdit");
        _nameEdit->setFixedHeight(kControl);
        _nameEdit->setText(QString::fromUtf8("Note 1"));	//原型 value="Note 1"
        _nameColorSwatch = new mColorButton(QColor(0, 0, 0), this);
        _nameColorSwatch->setObjectName("mTagNameColor");
        _nameColorSwatch->setFixedSize(MxFunctions::UiMetrics::controlHeight(), MxFunctions::UiMetrics::controlHeight());
        _nameColorSwatch->setCursor(Qt::PointingHandCursor);
        _nameColorSwatch->setToolTip(QString::fromUtf8("标签文字颜色"));	//原型默认 #000000
        QWidget* nameRow = new QWidget(this);
        QHBoxLayout* nameLay = new QHBoxLayout(nameRow);
        nameLay->setContentsMargins(0, 0, 0, 0);
        nameLay->setSpacing(6);
        nameLay->addWidget(_nameEdit, 1);
        nameLay->addWidget(_nameColorSwatch);
        _nameRowLabel = new PanelLabel(QString::fromUtf8("标签名称"), this);
        _toolFold->addRow(_nameRowLabel, nameRow);

        //数据字段 + 插入（note-field-insert-pair：下拉占满 + ＋26×26）
        _fieldCombo = new QComboBox(this);
        _fieldCombo->setObjectName("mTagFieldCombo");
        _fieldCombo->setFixedHeight(kControl);
        for (int i = 0; i < kFieldCount; ++i)
            _fieldCombo->addItem(QString::fromUtf8(kFieldDefs[i].cn));
        _btnInsertField = new QPushButton(this);
        _btnInsertField->setObjectName("mTagInsertField");
        _btnInsertField->setFixedSize(kControl, kControl);
        _btnInsertField->setCursor(Qt::PointingHandCursor);
        _btnInsertField->setText(QString::fromUtf8("＋"));
        _btnInsertField->setToolTip(QString::fromUtf8("插入数据字段"));
        _btnInsertField->setStyleSheet(
            "QPushButton{background:#FFFFFF;border:1px solid #DCE2E9;border-radius:2px;"
            "color:#424B57;padding:0;}"
            "QPushButton:hover{background:#F0F7FF;}");
        QWidget* fieldRow = new QWidget(this);
        QHBoxLayout* fieldLay = new QHBoxLayout(fieldRow);
        fieldLay->setContentsMargins(0, 0, 0, 0);
        fieldLay->setSpacing(6);
        fieldLay->addWidget(_fieldCombo, 1);
        fieldLay->addWidget(_btnInsertField);
        _fieldRowLabel = new PanelLabel(QString::fromUtf8("数据字段"), this);
        _toolFold->addRow(_fieldRowLabel, fieldRow);

        //标签内容（多行 4 行 ≈ 88px 高，原型 textarea rows=4）
        _contentEdit = new QPlainTextEdit(this);
        _contentEdit->setObjectName("mTagContentEdit");
        _contentEdit->setFixedHeight(88);
        _contentEdit->setStyleSheet(
            "QPlainTextEdit{background:#FFFFFF;border:1px solid #DCE2E9;border-radius:2px;"
            "color:#424B57;padding:2px 4px;}");
        _contentRowLabel = new PanelLabel(QString::fromUtf8("标签内容"), this);
        _toolFold->addRow(_contentRowLabel, _contentEdit);

        //附着方式 / 附着对象（三选共框组：RebuildFunctions mChoiceGroup，
        //原型 mirror-planes 圆点+文字等分连体）
        _methodChoice = new MxFunctions::mChoiceGroup(this);
        _methodChoice->setObjectName("mTagMethodChoice");
        _methodRowLabel = new PanelLabel(QString::fromUtf8("附着方式"), this);
        _toolFold->addRow(_methodRowLabel, _methodChoice);

        _objectChoice = new MxFunctions::mChoiceGroup(this);
        _objectChoice->setObjectName("mTagObjectChoice");
        _objectRowLabel = new PanelLabel(QString::fromUtf8("附着对象"), this);
        _toolFold->addRow(_objectRowLabel, _objectChoice);

        //拾取对象（2026-11-25 用户需求：换通用拾取控件 mPostGeneralPickUp——云图/
        //向量图对象选择拾取条同款，CBBlue 色块，统一各板块拾取控件）：点击条体
        //激活拾取/再点停止（开关语义），详情弹窗/清空/收割/高亮/重入回显由拾取栈
        //控制器自管；视口过滤器与工具栏广播经 slot_objectPickActiveChanged 收口。
        //标签功能与操作逻辑不变：实体域常激活（syncPickArming 程序化武装）、激活
        //态文案"正在拾取节点…/单元…/部件…"经空态提示承载、失活回"请选择"
        _pickController = mPostGeneralPickUp::createPickWidget(CBBlue, this);
        _pickController->widget()->setObjectName("mTagPickEntry");	//沿用旧名（样式/ui 定位）
        _pickController->setSelectSetBtnVisible(false);         //后处理无集合语义（云图同款）
        _pickController->setKeepHighlightOnDeactivate(false);   //解除拾取即清视口高亮（云图同口径）
        _pickController->setAllowedTypes([this]() {
            //激活时按当前附着对象发类型白名单（0节点/1单元/2部件）
            static const MxFunctions::PickDataType kTypes[3] = {
                MxFunctions::PickDataType::Node, MxFunctions::PickDataType::Element,
                MxFunctions::PickDataType::Part
            };
            QSet<MxFunctions::PickDataType> types;
            types.insert(kTypes[qBound(0, _objectChoice ? _objectChoice->currentIndex() : 0, 2)]);
            return types;
            });
        _pickController->setDefultTip(QString::fromUtf8("请选择"));
        _pickRowHost = _pickController->widget();	//行级显隐（附着方式=窗口/坐标时整行摘除）定位用
        _pickRowLabel = new PanelLabel(QString::fromUtf8("拾取对象"), this);
        _toolFold->addRow(_pickRowLabel, _pickController->widget());

        //窗口定位条件行（附着方式=窗口时可见）
        _windowAnchorCombo = new QComboBox(this);
        _windowAnchorCombo->setObjectName("mTagWindowAnchor");
        _windowAnchorCombo->setFixedHeight(kControl);
        for (const char* a : { "左上", "上中", "右上", "左中", "居中", "右中", "左下", "下中", "右下" })
            _windowAnchorCombo->addItem(QString::fromUtf8(a));
        _windowAnchorLabel = new PanelLabel(QString::fromUtf8("窗口定位"), this);
        _toolFold->addRow(_windowAnchorLabel, _windowAnchorCombo);
        _windowXSpin = new QSpinBox(this);
        _windowXSpin->setObjectName("mTagWindowX");
        _windowXSpin->setFixedHeight(kControl);
        _windowXSpin->setRange(0, 100);
        _windowXSpin->setValue(10);	//默认 10%（2026-11-13 用户指定）
        _windowXSpin->setSuffix(QString("%"));
        _windowXLabel = new PanelLabel(QString::fromUtf8("水平位置"), this);
        _toolFold->addRow(_windowXLabel, _windowXSpin);
        _windowYSpin = new QSpinBox(this);
        _windowYSpin->setObjectName("mTagWindowY");
        _windowYSpin->setFixedHeight(kControl);
        _windowYSpin->setRange(0, 100);
        _windowYSpin->setValue(10);	//默认 10%（2026-11-13 用户指定）
        _windowYSpin->setSuffix(QString("%"));
        _windowYLabel = new PanelLabel(QString::fromUtf8("垂直位置"), this);
        _toolFold->addRow(_windowYLabel, _windowYSpin);

        //坐标条件行（附着方式=坐标时可见）
        _systemCombo = new QComboBox(this);
        _systemCombo->setObjectName("mTagSystem");
        _systemCombo->setFixedHeight(kControl);
        _systemCombo->addItem(QString::fromUtf8("全局坐标系"));
        _systemLabel = new PanelLabel(QString::fromUtf8("坐标系"), this);
        _toolFold->addRow(_systemLabel, _systemCombo);
        _coordXSpin = new QDoubleSpinBox(this);
        _coordXSpin->setObjectName("mTagCoordX");
        _coordXSpin->setFixedHeight(kControl);
        _coordXSpin->setDecimals(6);
        _coordXSpin->setRange(-1e12, 1e12);
        _coordXLabel = new PanelLabel(QString("X"), this);
        _toolFold->addRow(_coordXLabel, _coordXSpin);
        _coordYSpin = new QDoubleSpinBox(this);
        _coordYSpin->setObjectName("mTagCoordY");
        _coordYSpin->setFixedHeight(kControl);
        _coordYSpin->setDecimals(6);
        _coordYSpin->setRange(-1e12, 1e12);
        _coordYLabel = new PanelLabel(QString("Y"), this);
        _toolFold->addRow(_coordYLabel, _coordYSpin);
        _coordZSpin = new QDoubleSpinBox(this);
        _coordZSpin->setObjectName("mTagCoordZ");
        _coordZSpin->setFixedHeight(kControl);
        _coordZSpin->setDecimals(6);
        _coordZSpin->setRange(-1e12, 1e12);
        _coordZLabel = new PanelLabel(QString("Z"), this);
        _toolFold->addRow(_coordZLabel, _coordZSpin);

        //即时保存勾选行（2026-11-13 用户参考图2：复选框位于按钮行上方，左对齐，
        //默认不勾选）——勾选=操作行整行摘除、任意面板编辑即时走"保存修改"
        //同效应用（slot_instantEditChanged 统一调度）；创建标签走"新建"占位
        //条目后编辑转正（无选中不自动建签，防半输入逐键落成残签）
        QWidget* instantRow = new QWidget(this);
        QHBoxLayout* instantLayout = new QHBoxLayout(instantRow);
        instantLayout->setContentsMargins(0, 0, 0, 0);
        _checkInstantSave = new QCheckBox(instantRow);
        _checkInstantSave->setObjectName("mTagInstantSaveCheck");
        instantLayout->addWidget(_checkInstantSave);
        instantLayout->addStretch();
        _toolFold->addRow(instantRow);

        //操作行（图2：取消编辑+保存修改两钮等宽排布）——取消编辑=表单回退到
        //列表选中标签的已存值；保存修改=应用到选中标签的文字+文字框+背景，
        //无选中=创建新标签（转 slot_createButton）；行宿主登记供即时保存
        //勾选时整行摘除（_actionRowHost）
        QWidget* createRow = new QWidget(this);
        QHBoxLayout* createLayout = new QHBoxLayout(createRow);
        createLayout->setContentsMargins(0, 0, 0, 0);
        createLayout->setSpacing(6);
        _btnCancelEdit = new QPushButton(createRow);
        _btnCancelEdit->setObjectName("mTagCancelEditBtn");
        _btnCancelEdit->setStyleSheet(kSecondaryBtnQss);
        _btnCancelEdit->setFixedHeight(kControl);
        createLayout->addWidget(_btnCancelEdit, 1);
        _btnApplyEdit = new QPushButton(createRow);
        _btnApplyEdit->setObjectName("mTagApplyEditBtn");
        _btnApplyEdit->setStyleSheet(kPrimaryBtnQss);	//主操作蓝底
        _btnApplyEdit->setFixedHeight(kControl);
        createLayout->addWidget(_btnApplyEdit, 1);
        _actionRowHost = createRow;
        _toolFold->addRow(createRow);

        //状态行（note-status；空文案整行收起，行级摘/插同步折叠高度帽）
        _statusLabel = new QLabel(this);
        _statusLabel->setStyleSheet(
            QString("QLabel{color:%1;font-size:11px;border:0;background:transparent;}").arg(kMuted));
        _statusLabel->setVisible(false);
        _toolFold->addRow(_statusLabel);

        //显示样式细线框（annotation-measurementDisplayStyleWire：骑线标题点击折叠，
        //RebuildFunctions mGroupBox 空图标=无勾选指示；标题色经 API 设，不走 QSS）
        _styleBox = new MxFunctions::mGroupBox(QString::fromUtf8("显示样式"), QPixmap(), QPixmap(), this);
        _styleBox->setObjectName("mTagStyleBox");
        _styleBox->setTitleColor(QColor(kText));
        QGridLayout* styleGrid = _styleBox->grid();
        styleGrid->setHorizontalSpacing(6);
        styleGrid->setVerticalSpacing(6);
        _fontStyleLabel = new PanelLabel(QString::fromUtf8("字号字体"), _styleBox->contentWidget());
        _fontSizeCombo = new QComboBox(_styleBox->contentWidget());
        _fontSizeCombo->setFixedHeight(kControl);
        for (const char* s : { "12", "14", "16", "18", "20", "24", "32" })
            _fontSizeCombo->addItem(QString::fromLatin1(s));
        _fontFamilyCombo = new QComboBox(_styleBox->contentWidget());
        _fontFamilyCombo->setFixedHeight(kControl);
        for (const char* f : { "宋体", "微软雅黑", "Arial" })
            _fontFamilyCombo->addItem(QString::fromUtf8(f));
        styleGrid->addWidget(_fontStyleLabel, 0, 0);
        styleGrid->addWidget(makeJoinedPair(_fontSizeCombo, _fontFamilyCombo), 0, 1);
        _precisionStyleLabel = new PanelLabel(QString::fromUtf8("数值精度"), _styleBox->contentWidget());
        _precisionSpin = new QSpinBox(_styleBox->contentWidget());
        _precisionSpin->setFixedHeight(kControl);
        _precisionSpin->setRange(0, 15);
        _precisionSpin->setValue(3);	//原型默认 3
        _formatCombo = new QComboBox(_styleBox->contentWidget());
        _formatCombo->setFixedHeight(kControl);
        for (const char* fmt : { "科学计数", "小数表示", "通用" })
            _formatCombo->addItem(QString::fromUtf8(fmt));
        styleGrid->addWidget(_precisionStyleLabel, 1, 0);
        styleGrid->addWidget(makeJoinedPair(_precisionSpin, _formatCombo), 1, 1);
        _alignStyleLabel = new PanelLabel(QString::fromUtf8("文字对齐"), _styleBox->contentWidget());
        _alignChoice = new MxFunctions::mChoiceGroup(_styleBox->contentWidget());
        _alignChoice->setObjectName("mTagAlignChoice");
        styleGrid->addWidget(_alignStyleLabel, 2, 0);
        styleGrid->addWidget(_alignChoice, 2, 1);
        //显示样式细线框跨整行（原型 fieldset 占 grid-column 1/-1，内部标签列与
        //外层表单标签列同线）：addRow(widget, nullptr) 走 QFormLayout 单部件跨列分支
        _styleBox->grid()->setContentsMargins(0, 2, 2, 2);
        _toolFold->addRow(static_cast<QWidget*>(_styleBox), static_cast<QWidget*>(nullptr));
        _toolFold->refreshLayout();

        //窗口/坐标条件行初始隐藏（原型默认附着方式=实体）
        const QList<QWidget*> conditionalRows = { _windowAnchorCombo, _windowXSpin, _windowYSpin,
            _systemCombo, _coordXSpin, _coordYSpin, _coordZSpin };
        for (QWidget* w : conditionalRows)
        {
            _toolFold->setRowVisible(w, false);
        }

        _mainLayout->addWidget(_toolFold);

        /********************高级设置（默认收起）********************/
        _advFold = new FoldSection(QString::fromUtf8("高级设置"), this);
        _advFold->setExpanded(false);
        if (auto* form = _advFold->layout())
        {
            form->setContentsMargins(8, 6, 8, 4);
        }

        //显示边框 + 边框样式（勾选联动可用性）
        QWidget* borderRow = new QWidget(this);
        QHBoxLayout* borderLay = new QHBoxLayout(borderRow);
        borderLay->setContentsMargins(0, 0, 0, 0);
        borderLay->setSpacing(6);
        _checkBorder = new QCheckBox(borderRow);
        _checkBorder->setObjectName("mTagBorderEnabled");
        _checkBorder->setChecked(true);    //默认显示外框（参考图形态：白底+细边框）
        _borderCombo = new QComboBox(borderRow);
        _borderCombo->setObjectName("mTagBorderStyle");
        _borderCombo->setFixedHeight(kControl);
        for (const char* b : { "无", "实线", "虚线" })
            _borderCombo->addItem(QString::fromUtf8(b));
        _borderCombo->setCurrentIndex(1);  //默认实线
        _borderCombo->setEnabled(true);
        borderLay->addWidget(_checkBorder);
        borderLay->addWidget(_borderCombo, 1);
        _advFold->addRow(borderRow);

        //锚定到屏幕（整行复选）
        _checkAnchor = new QCheckBox(this);
        _checkAnchor->setObjectName("mTagAnchor");
        //默认不勾选=锚定世界（跟随视图旋转/平移/缩放）；勾选=文字+框+背景相对
        //屏幕不动（2026-11-13 用户需求：不设为默认勾选）
        _advFold->addRow(_checkAnchor);

        //排列方式（原型恒禁用——待接入）
        _arrangeCombo = new QComboBox(this);
        _arrangeCombo->setObjectName("mTagArrange");
        _arrangeCombo->setFixedHeight(kControl);
        _arrangeCombo->setEnabled(false);
        for (const char* a : { "手动定位", "实体位置", "模型外侧排列" })
            _arrangeCombo->addItem(QString::fromUtf8(a));
        _arrangeLabel = new PanelLabel(QString::fromUtf8("排列方式"), this);
        _advFold->addRow(_arrangeLabel, _arrangeCombo);

        _mainLayout->addWidget(_advFold);

        _mainLayout->addStretch();

        //原型行距（控件 26 + 间距 6）：实例级覆写表单行距，不改共享 FoldSection 默认值；
        //标签垂直居中对齐原型（标签 y 比控件行顶 +4：84 标签列在 26 行内居中）
        for (FoldSection* fold : { _manageFold, _toolFold, _advFold })
        {
            if (auto* form = fold->findChild<QFormLayout*>())
            {
                form->setVerticalSpacing(6);
                form->setLabelAlignment(Qt::AlignVCenter);
            }
        }
    }

    QWidget* mPostTagPanel::makeJoinedPair(QWidget* first, QWidget* second)
    {
        //连体对（字号字体/数值精度等宽双拼）——S6 第 4 轮重构（用户走查测量面板
        //"外框四角断开"同族扩散）：改单容器连续框——pair 容器自画完整 1px 圆角框
        //（四角数学必然连接），子控件去边框透明底（不透明子件沿小边距起铺必盖断
        //容器弧线——坑 16；透明底结构性豁免），末控件 border-left:1px 作段间分隔。
        //原型依据（V1.3 harness live 实测 2026-11-19）：标签面板原型=注释侧
        //#annotation-measurementDisplayStyleWire，其 .measurement-font-size-pair/
        //.measurement-number-pair 即单容器形态——容器 computed border:1px #DCE2E9+
        //radius:4px+overflow:hidden，子件 border:0 高 24（容器 26 内缩 1px）、末子件
        //border-left:1px 分隔（cmp/r5fix/proto_wire_annotation.png）。旧"子控件各自
        //带边框+border-left:0 共缝+外露端圆角"口径废止（独立控件接缝四角像素级
        //对不齐）；等宽 Ignored 策略、spinbox 按钮 width/height:0（原型 number 输入
        //静止态无 spinner，键盘增减保留）保留不变
        QWidget* pair = new QWidget(this);
        pair->setAttribute(Qt::WA_StyledBackground, true);
        pair->setStyleSheet(
            "background:#FFFFFF;border:1px solid #DCE2E9;border-radius:4px;");
        first->setStyleSheet(
            "QComboBox,QSpinBox{border:0;background:transparent;}"
            "QAbstractSpinBox::up-button,QAbstractSpinBox::down-button{width:0;height:0;border:0;}");
        second->setStyleSheet(
            "QComboBox,QSpinBox{border:0;border-left:1px solid #DCE2E9;background:transparent;}"
            "QAbstractSpinBox::up-button,QAbstractSpinBox::down-button{width:0;height:0;border:0;}");
        first->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        second->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        pair->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        QHBoxLayout* lay = new QHBoxLayout(pair);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(0);
        first->setParent(pair);
        second->setParent(pair);
        lay->addWidget(first, 1);
        lay->addWidget(second, 1);
        return pair;
    }

    void mPostTagPanel::newTagPanel(int caseId)
    {
        //标签记录按视口隔离：面板入口先按当前视口同步记录集（同视口早退——重复
        //进入面板不重置列表/表单；视图已换而面板仍留着上一视图记录的场景在此兜底），
        //再绑定渲染上下文
        switchRecordContext(currentViewportId());

        rebindContext(caseId);
    }

    int mPostTagPanel::currentViewportId() const
    {
        auto* viewportPrivate = VMManager->getCurrentViewportPrivate();
        return viewportPrivate ? viewportPrivate->getViewportID() : -1;
    }

    bool mPostTagPanel::bindViewport(int caseId)
    {
        _isCurrStateValid = false;
        _caseId = caseId;

        auto viewportPrivate = VMManager->getCurrentViewportPrivate();
        if (viewportPrivate == nullptr)
            return false;

        _isCurrPostViewport = (viewportPrivate->getViewportType() == ViewportPost3D);

        if (_isCurrPostViewport)
        {
            mxr::REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
            if (postRend == nullptr)
                return false;
            _postRend = postRend;
        }
        else
        {
            _preRend = getCVM->getPreRenderWidget();
            if (!_preRend)
                return false;
        }

        //上下文切换后旧拾取对象失效，清空并退出拾取态
        _pickedIds.clear();
        //单元->节点缓存同随上下文重绑失效（拓扑属特定语料会话；指纹守卫兜底）
        _eleNodesCache.clear();
        _eleNodesFingerprint = -1;
        refreshPickEntryText();

        _isCurrStateValid = true;
        return true;
    }

    bool mPostTagPanel::rebindContext(int caseId)
    {
        if (!bindViewport(caseId))
            return false;

        //进入/重建面板上下文即激活注释标签工具（创建/拖拽/双击编辑的事件路由依赖活动工具）
        activateAnnotationLabelTool();

        //树点击标签会经 hub createTagPanel→本链重绑上下文：即时保存勾选时拾取
        //必须保持激活（2026-11-24 用户反馈：树点击标签后拾取对象失活），按当前域
        //重新武装；否则退出拾取态
        syncPickArming();

        //上下文绑定即重连拾取信号：createTagPanel 可能先于有效视口调用（其
        //setPanelPickAndSignal(true) 遇 !_isCurrStateValid 静默早退=未连接），
        //之后上下文经本链重绑恢复时若无人重连，拾取点击永远送达不了面板
        //——视口拾取标记可见而"保存修改"恒提示"实体依附需先拾取"。重连幂等
        //（连接前先断旧连接），hub 入口随后的显式调用同价无害
        setPanelPickAndSignal(true);
        return true;
    }

    void mPostTagPanel::switchRecordContext(int viewportId)
    {
        //无当前视口（-1）不切换：多为激活转移的中间态（先取消激活再激活回原视口），
        //此时保留原视口记录集与表单/勾选态，待新视口确定后再切；原视口已销毁
        //（如删除模型）则下次切换时作废
        if (viewportId < 0 || viewportId == _recordsViewportId)
            return;

        //旧视口工作集回存：记录与 id/编号计数、显隐去重态同属该视口；视口已销毁
        //则随之作废——渲染层标签已不在
        const bool fromOtherView = (_recordsViewportId >= 0);	//false=面板首次绑定
        if (fromOtherView && VMManager->getViewportPrivateByID(_recordsViewportId) != nullptr)
        {
            TagRecordSet set;
            set.records = _records;
            set.nextId = _nextId;
            set.nextLabelNum = _nextLabelNum;
            set.labelShownState = _labelShownState;
            _recordSets.insert(_recordsViewportId, set);
        }
        _recordsViewportId = viewportId;

        //新视口记录集载入（取出而非复制：当前视口的记录只以 _records 为准；
        //该视口尚无标签=空集，计数从 1 起）
        const TagRecordSet set = _recordSets.take(viewportId);
        _records = set.records;
        _nextId = set.nextId;
        _nextLabelNum = set.nextLabelNum;
        _labelShownState = set.labelShownState;

        //筛选条件复位：上一视图的搜索词/类型筛选不得把新视图记录过滤隐藏
        _searchEdit->blockSignals(true);
        _searchEdit->clear();
        _searchEdit->blockSignals(false);
        _typeFilterCombo->blockSignals(true);
        _typeFilterCombo->setCurrentIndex(0);
        _typeFilterCombo->blockSignals(false);

        rebuildRecordTable();
        applyManagerFilter();
        refreshEmptyState();
        syncManagerState();
        //表单复位仅从别的视口切来时执行（清掉上一视图标签回填的参数）；面板
        //首次绑定前表单即控件初值，保持不动
        if (fromOtherView)
            resetForm();
        setStatusLabel(QString());
    }

    void mPostTagPanel::rebuildRecordTable()
    {
        //按 _records 整表重建：行不勾选不选中（勾选/行选中是列表态不随记录存取，
        //切到新视图由用户重新勾选）；表格信号屏蔽防逐行触发计数/勾选联动
        _table->blockSignals(true);
        {
            MxFunctions::mPanelTable::RowUpdateGuard guard(_table);
            _table->setRowCount(0);
            for (int r = 0; r < _records.count(); ++r)
            {
                _table->insertRow(r);
                _table->setItem(r, 0, MxFunctions::mPanelTable::makeCheckItem());
                _table->setItem(r, 1, MxFunctions::mPanelTable::makeNameItem(QString(), _records.at(r).id));
                _table->setItem(r, 2, MxFunctions::mPanelTable::makeTextItem(QString()));
                _table->setItem(r, 3, MxFunctions::mPanelTable::makeTextItem(QString()));
                _table->setItem(r, 4, MxFunctions::mPanelTable::makeTextItem(QString()));
                renderRow(r);
            }
        }
        _table->blockSignals(false);
        _table->horizontalHeader()->setSortIndicatorShown(false);
    }

    void mPostTagPanel::resetForm()
    {
        //表单复位到控件初值（setupUI 口径）：全部 blockSignals——复位不得触发
        //即时链/样式直达/附着方式联动（formFromRecord 同款防御），回填后手动
        //同步条件行显隐
        _nameEdit->blockSignals(true);
        _nameEdit->clear();
        _nameEdit->blockSignals(false);
        _contentEdit->blockSignals(true);
        _contentEdit->clear();
        _contentEdit->blockSignals(false);
        _nameColorSwatch->setColor(QColor(0, 0, 0));
        //显示样式族
        _fontSizeCombo->blockSignals(true);
        _fontSizeCombo->setCurrentIndex(0);
        _fontSizeCombo->blockSignals(false);
        _precisionSpin->blockSignals(true);
        _precisionSpin->setValue(3);
        _precisionSpin->blockSignals(false);
        _formatCombo->blockSignals(true);
        _formatCombo->setCurrentIndex(0);
        _formatCombo->blockSignals(false);
        _alignChoice->blockSignals(true);
        _alignChoice->setCurrentIndex(0);
        _alignChoice->blockSignals(false);
        //高级设置族
        _checkBorder->blockSignals(true);
        _checkBorder->setChecked(true);
        _checkBorder->blockSignals(false);
        _borderCombo->blockSignals(true);
        _borderCombo->setCurrentIndex(1);
        _borderCombo->setEnabled(true);
        _borderCombo->blockSignals(false);
        _checkAnchor->blockSignals(true);
        _checkAnchor->setChecked(false);
        _checkAnchor->blockSignals(false);
        //附着方式/对象（实体/节点）
        _methodChoice->blockSignals(true);
        _methodChoice->setCurrentIndex(0);
        _methodChoice->blockSignals(false);
        _objectChoice->blockSignals(true);
        _objectChoice->setCurrentIndex(0);
        _objectChoice->blockSignals(false);
        //窗口/坐标条件行参数
        _windowAnchorCombo->blockSignals(true);
        _windowAnchorCombo->setCurrentIndex(0);
        _windowAnchorCombo->blockSignals(false);
        _windowXSpin->blockSignals(true);
        _windowXSpin->setValue(10);
        _windowXSpin->blockSignals(false);
        _windowYSpin->blockSignals(true);
        _windowYSpin->setValue(10);
        _windowYSpin->blockSignals(false);
        _systemCombo->blockSignals(true);
        _systemCombo->setCurrentIndex(0);
        _systemCombo->blockSignals(false);
        _coordXSpin->blockSignals(true);
        _coordXSpin->setValue(0.0);
        _coordXSpin->blockSignals(false);
        _coordYSpin->blockSignals(true);
        _coordYSpin->setValue(0.0);
        _coordYSpin->blockSignals(false);
        _coordZSpin->blockSignals(true);
        _coordZSpin->setValue(0.0);
        _coordZSpin->blockSignals(false);
        //即时保存随标签定义一并复位为未勾选：它是当前视图标签的编辑态，不跨视图
        //沿用（勾选态带进新视图，拾取会直接落成标签）。不屏蔽信号——toggled
        //连接负责把"取消编辑/保存修改"操作行放回来
        _checkInstantSave->setChecked(false);
        syncAttachRowsVisibility();
    }

    void mPostTagPanel::slot_currentViewportChanged(int viewportID)
    {
        Q_UNUSED(viewportID)
        //换模型/换视图：标签记录按视口隔离，面板跟随当前视图——不再沿用上一
        //视图的标签数据（新视图无标签即空态，切回原视图记录原样恢复）
        const int newViewportId = currentViewportId();

        //旧视口拾取态收尾，先于重绑执行：过滤器与拾取信号连接此刻仍挂在旧视口
        //渲染器上（面板已隐藏时 hideEvent 收过尾，此处重做幂等）
        if (_isCurrStateValid)
        {
            if (getCVM && _pickController && _pickController->isPickActive())
                _pickController->setPickActive(false);	//经 pickActiveChanged(false) 统一收口
            setPanelPickAndSignal(false);
        }

        if (isVisible())
        {
            //面板仍挂载显示：等同重新进入——记录集/上下文切到新视图并重新武装拾取
            //（记录集切换对同视口/无当前视口早退：激活转移的中间态不动列表与表单）
            newTagPanel(_caseId);
        }
        else
        {
            //面板未显示：只切记录集与数据上下文，不激活注释工具/不武装拾取
            //（隐藏面板不得占用新视口的工具与拾取态，进入面板时再完成）
            switchRecordContext(newViewportId);
            bindViewport(_caseId);
        }

        //模型树"标签"分支按当前视图记录重建。延后一轮执行：同一信号的其它接收端
        //（后处理树视口激活槽）先把树"当前模型"同步到新视图所属模型，此时重建才
        //落在正确的模型根上；上下文无效（无当前视口/非三维视口）不重建
        QTimer::singleShot(0, this, [this]()
            {
                if (_isCurrStateValid)
                    notifyTreeRecordsChanged();
            });
    }

    QVector<QPair<int, QString>> mPostTagPanel::tagTreeRecords() const
    {
        //树"标签"分支重建源：phyID=记录 id，节点名=记录名（占位条目同原态上树，
        //无"（待定义）"后缀——后缀仅管理表名称列展示，与原型树口径一致）
        QVector<QPair<int, QString>> records;
        records.reserve(_records.size());
        for (const TagRecord& rec : _records)
            records.push_back({ rec.id, rec.name });
        return records;
    }

    void mPostTagPanel::selectRecord(int recordId)
    {
        //树"标签"子节点点击路由（原型 #annotationParameters：树节点点击=管理表
        //行点击同一语义）——清搜索/类型筛选防目标行被过滤隐藏，选中行滚动可见，
        //表单回填该记录已存值（名称/内容/颜色，与"取消编辑"同款回填）
        const int di = dataIndexById(recordId);
        if (di < 0) return;

        _searchEdit->blockSignals(true);
        _searchEdit->clear();
        _searchEdit->blockSignals(false);
        _typeFilterCombo->blockSignals(true);
        _typeFilterCombo->setCurrentIndex(0);
        _typeFilterCombo->blockSignals(false);
        applyManagerFilter();

        for (int r = 0; r < _table->rowCount(); ++r)
        {
            QTableWidgetItem* nameIt = _table->item(r, 1);
            if (nameIt == nullptr || nameIt->data(Qt::UserRole).toInt() != recordId)
                continue;
            const int visualRow = _table->row(nameIt);
            if (visualRow >= 0 && !_table->isRowHidden(visualRow))
            {
                _table->selectRow(visualRow);
                _table->scrollToItem(_table->item(visualRow, 1));
            }
            break;
        }
        //规则3（2026-11-25 用户需求）：树选中=同规则1 且列表勾选对应标签——
        //清其余勾选仅勾目标行，使其成为恰勾 1 个的当前编辑记录
        soleCheckRecord(recordId);
        formFromRecord(_records.at(di));
    }

    void mPostTagPanel::notifyTreeRecordsChanged()
    {
        //记录结构变化（新建/转正/删除）→ 后处理树重建"标签"分支子节点
        MechCommon::mMechGlobalSignals::getInstance()->postTagRecordsChangedSig();
    }

    void mPostTagPanel::setPanelPickAndSignal(bool isshow)
    {
        if (!_isCurrStateValid) return;

        if (_isCurrPostViewport)
        {
            if (_postRend == nullptr) return;
            auto sc = _postRend->getSelectionCaculator();
            if (sc == nullptr) return;

            if (isshow)
            {
                if (_pickConn)
                    disconnect(_pickConn);
                _pickConn = connect(sc, &mxr::PostSelectionCalculator::signals_FinishPick,
                    this, &mPostTagPanel::slot_finishPick);
                //相机变化 → 自动隐藏标签按视点重评估（测量面板同款：Queued 出绘制
                //栈防内联嵌套；未勾选时评估仅按记录可见位恢复一次，代价可控）
                if (_autoHideCameraConn)
                    disconnect(_autoHideCameraConn);
                auto postRender = _postRend->getPostRender();
                if (postRender)
                {
                    _autoHideCameraConn = connect(postRender.get(),
                        &mxr::REBUILD_PostRender::cameraChanged,
                        this, &mPostTagPanel::updateAutoHideVisibility,
                        Qt::QueuedConnection);
                }
                updateAutoHideVisibility();
            }
            else
            {
                if (_pickConn)
                {
                    disconnect(_pickConn);
                    _pickConn = QMetaObject::Connection{};
                }
                _postRend->setPickFilter(mxr::PickFilter::PickNothing);
            }
        }
        else
        {
            if (_preRend == nullptr) return;
            auto sc = _preRend->getSelectionCaculator();
            if (sc == nullptr) return;

            if (isshow)
            {
                if (_pickConn)
                    disconnect(_pickConn);
                _pickConn = connect(sc, &mxr::SelectionCaculator::signals_FinishPick,
                    this, &mPostTagPanel::slot_finishPick);
            }
            else
            {
                if (_pickConn)
                {
                    disconnect(_pickConn);
                    _pickConn = QMetaObject::Connection{};
                }
                _preRend->setPickFilter(mxr::PickFilter::PickNothing);
            }
        }
    }

    void mPostTagPanel::hideEvent(QHideEvent* event)
    {
        //面板切走（共享 dock 切页/总复位）时退出拾取并断开拾取信号
        if (_isCurrStateValid)
        {
            exitPickMode();
            setPanelPickAndSignal(false);
        }
        mPanelBase::hideEvent(event);
    }

    void mPostTagPanel::showEvent(QShowEvent* event)
    {
        //进入标签面板即激活注释标签工具（面板常驻期间视口点击可落标签/拖拽/双击编辑）
        if (_isCurrStateValid)
        {
            activateAnnotationLabelTool();
            //hideEvent 断开的拾取信号在此对称重连：dock 页签切回面板不经
            //createTagPanel，不重连则拾取点击送达不了面板（视口拾取标记可见
            //而"保存修改"恒提示"实体依附需先拾取"）
            setPanelPickAndSignal(true);
            //即时保存勾选时拾取常激活：dock 切页 hideEvent 退拾取后回显重新武装
            syncPickArming();
        }
        mPanelBase::showEvent(event);
    }

    bool mPostTagPanel::eventFilter(QObject* watched, QEvent* event)
    {
        return mPanelBase::eventFilter(watched, event);
    }

    void mPostTagPanel::exitPickMode()
    {
        //必须在失活前捕获拾取态：失活后 isPickActive 恒为 false，下面的状态行
        //清空判断会永远走不到（测量面板实测 bug 同款防御）
        const bool wasPicking = _pickController && _pickController->isPickActive();
        if (wasPicking)
        {
            //失活经 pickActiveChanged(false) → slot_objectPickActiveChanged 统一收口
            //（过滤器/视口高亮/条体数据/文案/状态行）
            _pickController->setPickActive(false);
            return;
        }
        mxr::mBaseRend* pickRend = nullptr;
        if (_isCurrPostViewport)
            pickRend = _postRend;
        else
            pickRend = _preRend;
        if (pickRend)
            pickRend->setPickFilter(mxr::PickFilter::PickNothing);
        //退出拾取态同步清视口拾取高亮（2026-11-24 用户反馈：保存修改/即时保存
        //后模型上的拾取高亮未取消——此前仅重置过滤器，已选标记残留视口）
        getCVM->clearPick();
        refreshPickEntryText();
    }

    void mPostTagPanel::consumePicksAfterApply()
    {
        //拾取集消费（2026-11-24 用户需求：拾取对象常激活，不勾即时保存同样
        //生效）：仅清面板拾取集与视口拾取高亮，拾取保持激活连续拾取；通用拾取
        //条已拾数据同步反显清空（2026-11-25 换装后条体回到"正在拾取X…"空态
        //提示，与原按钮常显文案口径一致）
        _pickedIds.clear();
        getCVM->clearPick();
        if (_pickController)
            _pickController->displayData(PickWidgetData{});
    }

    void mPostTagPanel::createTagFromPick()
    {
        //即时保存拾取即建签（2026-11-24 用户需求）：恰勾选中占位条目=落地它
        //（2026-11-25 勾选驱动目标：名称沿用占位名/名称框现值，与"保存修改"
        //同链）；其余（无勾选占位/选中已落地标签/多勾态）=按"新建"同规则
        //自动命名建新签——同名会走更新语义不新建，连续拾取须每次递增新名；
        //列表/模型树随 slot_createButton 的 upsert 链同步
        const int di = selectedRecordIndex();
        const QVector<int> checkedPick = checkedRecordIndexes();
        if (di >= 0 && _records.at(di).pending
            && checkedPick.size() == 1 && checkedPick.first() == di)
        {
            slot_applyEditClicked();
            return;
        }
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        QString name;
        for (;;)
        {
            name = (lang == 0 ? QString::fromUtf8("标签_%1") : QString("Label_%1"))
                .arg(_nextLabelNum);
            bool clash = false;
            for (const TagRecord& r : _records)
            {
                if (r.name == name) { clash = true; break; }
            }
            if (!clash)
                break;
            ++_nextLabelNum;
        }
        ++_nextLabelNum;

        //自动名暂写名称框供 slot_createButton 取用（名称框接线为 editingFinished
        //提交式，程序化 setText 不触发改名链——与"新建"回填同口径）
        _nameEdit->setText(name);
        slot_createButton();
    }

    void mPostTagPanel::syncPickArming()
    {
        //拾取武装同步（2026-11-24 用户需求：拾取对象常激活，不勾即时保存同样
        //生效）：实体域=按当前附着域武装（面板内部流程不打断连续拾取）；
        //窗口/坐标无实体拾取=退出拾取态
        const bool entity = (_methodChoice == nullptr || _methodChoice->currentIndex() == 0);
        if (entity)
            slot_pickEntryClicked(true);
        else
            exitPickMode();
    }

    void mPostTagPanel::setStatusLabel(const QString& text)
    {
        if (!_statusLabel)
            return;
        _statusLabel->setText(text);
        //行级摘/插并同步 FoldSection 高度帽（直接 setVisible 会留旧帽不更新）
        _toolFold->setRowVisible(_statusLabel, !text.isEmpty());
    }

    QString mPostTagPanel::pickEntryLabel(bool armed, int lang) const
    {
        const QString objName = typeName(_objectChoice ? _objectChoice->currentIndex() : 0, lang);
        if (armed)
            return lang == 0
                ? QString::fromUtf8("正在拾取%1…").arg(objName)
                : QString("Picking %1...").arg(objName);
        //常态文案对齐原型 r-pick-caption："请选择"
        return lang == 0 ? QString::fromUtf8("请选择") : QString("Select");
    }

    void mPostTagPanel::refreshPickEntryText()
    {
        //通用拾取条文案经空态提示承载（原按钮 setText 同口径）：激活态=按当前
        //附着对象"正在拾取节点…/单元…/部件…"，失活态="请选择"；条体有已拾
        //数据时控制器自管显示拾取项（消费/失活即清空回到提示文案）
        if (!_pickController)
            return;
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        _pickController->setDefultTip(pickEntryLabel(_pickController->isPickActive(), lang));
    }

    int mPostTagPanel::selectedRecordIndex() const
    {
        const int row = _table->currentRow();
        QTableWidgetItem* nameIt = row >= 0 ? _table->item(row, 1) : nullptr;
        return nameIt ? dataIndexById(nameIt->data(Qt::UserRole).toInt()) : -1;
    }

    mxr::AnnotationLabelStyle mPostTagPanel::currentLabelStyle() const
    {
        mxr::AnnotationLabelStyle style;
        const QColor nameColor = _nameColorSwatch->getColor();
        //字号换算（2026-11-12 用户反馈 12 过小）：引擎 Common 通道字形的屏幕像素高
        //≈ size/2，面板字号按"屏幕像素"语义提交须 ×2；下拉 12~32 → 24~64，
        //落在引擎 6~200 钳制内（详见 slot_createButton 原注释）
        style.size = _fontSizeCombo->currentText().toInt() * 2;
        style.textColor = { float(nameColor.red()), float(nameColor.green()), float(nameColor.blue()) };
        style.hasFrame = _checkBorder->isChecked() && _borderCombo->currentIndex() > 0;  //"无"=不加框
        //外框线形（2026-11-13 接入引擎 AnnotationLabelFrameStyle）：下拉 无/实线/虚线
        //映射 Solid=0/Dashed=1（虚线段/空隔 6px/4px 固定屏幕像素，缩放下段长恒定）；
        //仅 hasFrame 时被绘制消费
        style.frameStyle = static_cast<mxr::AnnotationLabelFrameStyle>(
            _borderCombo ? qBound(0, _borderCombo->currentIndex() - 1, 1) : 0);
        style.frameColor = { 0, 0, 0 };
        style.frameWidth = 1.5f;
        style.hasBack = _checkFill->isChecked();
        style.backColor = { 255, 255, 255 };
        style.leaderColor = { 0, 0, 0 };
        style.leaderWidth = 1.5f;
        style.align = static_cast<mxr::AnnotationLabelTextAlign>(_alignChoice ? _alignChoice->currentIndex() : 0);
        //锚定空间：勾选"锚定到屏幕"=文字+框+背景相对屏幕不动（引擎切换瞬间冻结
        //屏幕位置无跳变）；不勾选=锚定世界跟随视图。创建时引擎按世界点投影冻结
        //屏幕位，样式整包更新时引擎自动做 capture/restore 换算（2026-11-13 接入）
        style.screenAnchored = _checkAnchor ? _checkAnchor->isChecked() : false;
        return style;
    }

    void mPostTagPanel::formFromRecord(const TagRecord& rec)
    {
        //表单全量回填（2026-11-24 用户需求：选中哪个标签，标签定义/显示样式/
        //高级设置即显示该标签参数）——全部 blockSignals：回填不得触发即时链/
        //样式直达，否则跨记录切换时旧控件值会经应用链写到新记录上（串参根因）
        _nameEdit->blockSignals(true);
        _nameEdit->setText(rec.name);
        _nameEdit->blockSignals(false);
        _contentEdit->blockSignals(true);
        _contentEdit->setPlainText(rec.content);
        _contentEdit->blockSignals(false);
        if (rec.color.isValid())
        {
            _nameColorSwatch->setColor(rec.color);
        }
        //显示样式族
        _fontSizeCombo->blockSignals(true);
        _fontSizeCombo->setCurrentText(QString::number(rec.fontSize));
        _fontSizeCombo->blockSignals(false);
        _precisionSpin->blockSignals(true);
        _precisionSpin->setValue(rec.precision);
        _precisionSpin->blockSignals(false);
        _formatCombo->blockSignals(true);
        _formatCombo->setCurrentIndex(qBound(0, rec.formatIndex, _formatCombo->count() - 1));
        _formatCombo->blockSignals(false);
        _alignChoice->blockSignals(true);
        _alignChoice->setCurrentIndex(qBound(0, rec.alignIndex, 2));
        _alignChoice->blockSignals(false);
        //高级设置族
        _checkBorder->blockSignals(true);
        _checkBorder->setChecked(rec.borderEnabled);
        _checkBorder->blockSignals(false);
        _borderCombo->blockSignals(true);
        _borderCombo->setCurrentIndex(qBound(0, rec.borderStyleIndex, _borderCombo->count() - 1));
        _borderCombo->setEnabled(rec.borderEnabled);
        _borderCombo->blockSignals(false);
        _checkAnchor->blockSignals(true);
        _checkAnchor->setChecked(rec.screenAnchored);
        _checkAnchor->blockSignals(false);
        //附着方式/对象随记录回填（显隐行手动同步——信号已屏蔽，不带退拾取/
        //即时链副作用）
        _methodChoice->blockSignals(true);
        _methodChoice->setCurrentIndex(qBound(0, rec.attachMethod, 2));
        _methodChoice->blockSignals(false);
        _objectChoice->blockSignals(true);
        _objectChoice->setCurrentIndex(qBound(0, rec.typeIndex, 2));
        _objectChoice->blockSignals(false);
        //窗口/坐标条件行参数随记录回填
        _windowAnchorCombo->blockSignals(true);
        _windowAnchorCombo->setCurrentIndex(qBound(0, rec.windowAnchorIndex, _windowAnchorCombo->count() - 1));
        _windowAnchorCombo->blockSignals(false);
        _windowXSpin->blockSignals(true);
        _windowXSpin->setValue(rec.windowXPercent);
        _windowXSpin->blockSignals(false);
        _windowYSpin->blockSignals(true);
        _windowYSpin->setValue(rec.windowYPercent);
        _windowYSpin->blockSignals(false);
        _systemCombo->blockSignals(true);
        _systemCombo->setCurrentIndex(0);
        _systemCombo->blockSignals(false);
        _coordXSpin->blockSignals(true);
        _coordXSpin->setValue(rec.coordX);
        _coordXSpin->blockSignals(false);
        _coordYSpin->blockSignals(true);
        _coordYSpin->setValue(rec.coordY);
        _coordYSpin->blockSignals(false);
        _coordZSpin->blockSignals(true);
        _coordZSpin->setValue(rec.coordZ);
        _coordZSpin->blockSignals(false);
        syncAttachRowsVisibility();
    }

    void mPostTagPanel::slot_instantEditChanged()
    {
        //即时保存调度（截面目 mPostObjectEditController::refresh 的 schedule 段
        //面板内等价）：未勾选不动作；同轮事件循环内多次变更合并为一次应用
        //（_instantApplyQueued）；_instantApplying 护栏防 applyEdit 回写表单
        //（占位转正 setText 等）自触发再调度；执行时复检勾选仍在。恰勾 1 个
        //才应用（2026-11-25 勾选驱动）：该勾选标签即"保存修改"同效目标；
        //未勾选不动作（防自动建签把半输入的名称/内容逐键落成残签，创建统一
        //走"新建"占位条目后编辑），多勾不动作（单标签语义操作无目标，批量
        //仅颜色/显示样式/高级设置族不经本链）
        if (!_checkInstantSave || !_checkInstantSave->isChecked())
            return;
        if (_instantApplyQueued || _instantApplying)
            return;
        _instantApplyQueued = true;
        QTimer::singleShot(0, this, [this]()
            {
                _instantApplyQueued = false;
                if (!_checkInstantSave || !_checkInstantSave->isChecked() || _instantApplying)
                    return;
                if (checkedRecordIndexes().size() != 1)
                    return;		//恰勾 1 个才动作（未勾/多勾即时链不应用）
                const QString text = _contentEdit->toPlainText();
                if (text.trimmed().isEmpty())
                    return;		//内容清空途中不动作（防把视口文字即时清掉，旧即时链同判）
                _instantApplying = true;
                slot_applyEditClicked();
                _instantApplying = false;
            });
    }

    void mPostTagPanel::slot_showNameToggled(bool checked)
    {
        Q_UNUSED(checked)
        //显示名称作用全部已创建标签（2026-11-24 用户需求：全局显示设置与"底色"
        //同口径）：勾选=全部标签文字首行拼各自标签名，取消=全部还原为纯内容。
        //逐记录按其名称+已存内容重拼并重解析 {{字段}}（记录内容恒存纯文本，
        //与创建链同口径）；占位条目渲染层尚无标签、空内容（创建校验已挡空，
        //防御外部场景）跳过；不勾即时保存同样生效（全局设置即时直达）
        mxr::InteractionAnnotationLabelTool* tool = annotationLabelTool();
        if (!tool || !_isCurrStateValid)
            return;
        const bool showName = _checkShowName && _checkShowName->isChecked();
        bool changed = false;
        for (const TagRecord& rec : _records)
        {
            if (rec.pending || rec.content.trimmed().isEmpty())
                continue;
            QString full = rec.content;
            if (showName)
                full = rec.name + QStringLiteral("\n") + full;
            tool->setAnnotationLabelText(rec.name,
                resolveFields(full, rec.typeIndex, rec.anchorId));
            changed = true;
        }
        //有变更才触发视口重绘（2026-11-24 用户反馈：文本只写渲染层数据不触发
        //重绘，须鼠标进视口被动刷新——主动 updatePaint 即时直出）
        if (changed && _isCurrPostViewport && _postRend)
            _postRend->updatePaint();
    }

    void mPostTagPanel::applyLiveStyleEdits()
    {
        //显示样式/高级设置即时直达（2026-11-25 勾选驱动目标）：作用于列表勾选
        //的标签——恰勾 1 个=该标签（规则1），多勾=全部勾选标签（规则2 批量），
        //未勾选不对任何标签起作用（规则1/2 同款收口）。行选中仅回填表单不再
        //作为作用目标；不经名称改签与内容校验门：内容为空时仍刷样式
        if (!_isCurrStateValid)
            return;
        mxr::InteractionAnnotationLabelTool* tool = annotationLabelTool();
        if (!tool)
            return;
        //批量（恰勾 1 个即批量为 1；占位条目渲染层尚无标签跳过）
        const bool changed = applyStyleToCheckedRecords();
        //样式/文字变更不自发出帧，主动重绘即时直出
        if (changed && _isCurrPostViewport && _postRend)
            _postRend->updatePaint();
    }

    QVector<int> mPostTagPanel::checkedRecordIndexes() const
    {
        //列表勾选行→记录下标集（含筛选隐藏行，与显示/隐藏/删除批量同口径；
        //行 UserRole 存记录 id，逐行反查）
        QVector<int> indexes;
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            if (!_table->item(r, 0) || _table->item(r, 0)->checkState() != Qt::Checked)
                continue;
            QTableWidgetItem* nameIt = _table->item(r, 1);
            const int di = nameIt ? dataIndexById(nameIt->data(Qt::UserRole).toInt()) : -1;
            if (di >= 0)
                indexes.append(di);
        }
        return indexes;
    }

    bool mPostTagPanel::applyStyleToCheckedRecords()
    {
        //显示样式/高级设置批量（2026-11-25 用户需求）：列表勾选的记录一并作用
        //——文字重解析+样式整包+记录样式字段落地（currentLabelStyle 单源）；
        //占位条目渲染层尚无标签跳过
        mxr::InteractionAnnotationLabelTool* tool = annotationLabelTool();
        if (!tool)
            return false;
        bool changed = false;
        for (int di : checkedRecordIndexes())
        {
            if (di >= _records.count() || _records.at(di).pending)
                continue;
            TagRecord& rec = _records[di];
            //文字重取：精度/格式变更改变 {{结果数值}} 的格式化输出（显示名称
            //勾选时首行拼名，与创建/应用链同口径）
            if (!rec.content.trimmed().isEmpty())
            {
                QString full = rec.content;
                if (_checkShowName && _checkShowName->isChecked())
                    full = rec.name + QStringLiteral("\n") + full;
                tool->setAnnotationLabelText(rec.name,
                    resolveFields(full, rec.typeIndex, rec.anchorId));
            }
            tool->updateAnnotationLabelStyle(rec.name, currentLabelStyle());
            storeStyleToRecord(rec);
            changed = true;
        }
        return changed;
    }

    int mPostTagPanel::applyContentToCheckedRecords()
    {
        //标签内容批量（2026-11-26 用户需求：批量生效范围加标签内容）：面板标签
        //内容作用到列表勾选的全部记录——各记录按自身数据锚重解析 {{字段}}
        //（节点坐标/结果数值逐标签取自己的值；显示名称勾选时首行拼各自标签名，
        //与创建/应用链同口径）。内容为空不动作（防把勾选标签文字批量清掉）；
        //占位条目渲染层尚无标签跳过。返回实际作用的记录数，有作用即重绘视口
        const QVector<int> checked = checkedRecordIndexes();
        const QString text = _contentEdit->toPlainText();
        if (checked.isEmpty() || text.trimmed().isEmpty())
            return 0;

        mxr::InteractionAnnotationLabelTool* tool = annotationLabelTool();
        int applied = 0;
        {
            MxFunctions::mPanelTable::RowUpdateGuard guard(_table);
            for (int di : checked)
            {
                if (di < 0 || di >= _records.count() || _records.at(di).pending)
                    continue;
                TagRecord& rec = _records[di];
                rec.content = text;
                QString full = text;
                if (_checkShowName && _checkShowName->isChecked())
                    full = rec.name + QStringLiteral("\n") + full;
                if (tool)
                    tool->setAnnotationLabelText(rec.name,
                        resolveFields(full, rec.typeIndex, rec.anchorId));
                ++applied;
                //名称列 tooltip=标签内容，随内容刷新
                for (int r = 0; r < _table->rowCount(); ++r)
                {
                    QTableWidgetItem* nameIt = _table->item(r, 1);
                    if (nameIt && nameIt->data(Qt::UserRole).toInt() == rec.id)
                    {
                        renderRow(r);
                        break;
                    }
                }
            }
        }
        _table->horizontalHeader()->setSortIndicatorShown(false);
        //文字只写渲染层数据不触发重绘，主动 updatePaint 即时直出（样式直达同款）
        if (applied > 0 && _isCurrPostViewport && _postRend)
            _postRend->updatePaint();
        return applied;
    }

    bool mPostTagPanel::labelNameTaken(const QString& name)
    {
        //多勾创建的命名判定：已落地记录同名，或渲染层已有该名标签（记录与渲染层
        //失配的防御，口径同 renameRecordTo 的冲突检查）；占位条目不算占用——
        //按其名创建会把占位条目转正
        for (const TagRecord& rec : _records)
        {
            if (!rec.pending && rec.name == name)
                return true;
        }
        mxr::InteractionAnnotationLabelTool* tool = annotationLabelTool();
        if (tool)
        {
            for (const QString& n : tool->getAnnotationLabelNames())
            {
                if (n == name)
                    return true;
            }
        }
        return false;
    }

    int mPostTagPanel::createLabelsFromPicks()
    {
        //拾取新建链（"保存修改"已拾取对象时调用，列表勾选与否无关）：名称框的
        //名字未被占用=以它为基名按创建分支出签（多对象 name_2/name_3…递增）；
        //已占用（名称框回显的是已有标签的名字——创建分支遇同名走更新语义不新建）
        //或为空=按"新建"同规则自动命名建新签。两条都走 slot_createButton（拾取集
        //由其消费）；返回视口实际新建的标签数
        mxr::InteractionAnnotationLabelTool* tool = annotationLabelTool();
        const int labelsBefore = tool ? int(tool->getAnnotationLabelNames().size()) : -1;
        const QString name = _nameEdit->text().trimmed();
        if (name.isEmpty() || labelNameTaken(name))
            createTagFromPick();
        else
            slot_createButton();
        return (tool && labelsBefore >= 0)
            ? int(tool->getAnnotationLabelNames().size()) - labelsBefore : 0;
    }

    void mPostTagPanel::applyColorToCheckedRecords(const QColor& color)
    {
        //标签定义颜色块批量（2026-11-25 用户需求）：换色作用到列表勾选的全部
        //记录——渲染层读改写整包仅换 textColor（与列表颜色格单改色同口径，
        //不整包覆盖其余样式）；记录颜色+列表颜色格同步刷新；占位条目跳过；
        //含筛选隐藏行
        if (!color.isValid())
            return;
        mxr::InteractionAnnotationLabelTool* tool = annotationLabelTool();
        bool changed = false;
        {
            MxFunctions::mPanelTable::RowUpdateGuard guard(_table);
            for (int r = 0; r < _table->rowCount(); ++r)
            {
                if (!_table->item(r, 0) || _table->item(r, 0)->checkState() != Qt::Checked) continue;
                QTableWidgetItem* nameIt = _table->item(r, 1);
                const int di = nameIt ? dataIndexById(nameIt->data(Qt::UserRole).toInt()) : -1;
                if (di < 0 || _records.at(di).pending) continue;
                _records[di].color = color;
                _table->setSortingEnabled(false);
                renderRow(r);
                _table->setSortingEnabled(true);
                //同步渲染层文字颜色（读改写整包，列表颜色格单改色同款用法）
                if (tool)
                {
                    mxr::AnnotationLabelStyle style;
                    if (tool->getAnnotationLabelStyle(_records.at(di).name, style))
                    {
                        style.textColor = { float(color.red()), float(color.green()), float(color.blue()) };
                        tool->updateAnnotationLabelStyle(_records.at(di).name, style);
                    }
                }
                changed = true;
            }
        }
        _table->horizontalHeader()->setSortIndicatorShown(false);
        //换色不自发出帧，主动重绘即时直出
        if (changed && _isCurrPostViewport && _postRend)
            _postRend->updatePaint();
    }

    void mPostTagPanel::syncCheckedCurrent()
    {
        //勾选驱动当前编辑记录（2026-11-25 用户需求规则1）：恰勾 1 个=置为当前
        //——选中其行（触发既有行选中链：表单回填+树高亮广播）并滚动可见；行
        //被筛选隐藏时直接回填+补发广播。0 个/多勾=无单一当前不动作（多勾为
        //批量态，批量族经 applyStyleToCheckedRecords/applyColorToCheckedRecords
        //按勾选集作用）
        const QVector<int> checked = checkedRecordIndexes();
        if (checked.size() != 1)
            return;
        const TagRecord& rec = _records.at(checked.first());
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            QTableWidgetItem* nameIt = _table->item(r, 1);
            if (!nameIt || nameIt->data(Qt::UserRole).toInt() != rec.id)
                continue;
            const int visualRow = _table->row(nameIt);
            if (visualRow >= 0 && !_table->isRowHidden(visualRow))
            {
                if (_table->currentRow() != visualRow)
                    _table->selectRow(visualRow);
                _table->scrollToItem(nameIt);
            }
            else
            {
                formFromRecord(rec);
                notifyEditingRecordChanged();
            }
            break;
        }
    }

    void mPostTagPanel::soleCheckRecord(int recordId)
    {
        //单勾指定记录（2026-11-25 用户需求规则3/新建链）：清其余勾选、仅勾
        //目标行——批量置态走信号屏蔽防逐行触发 syncCheckedCurrent，随后手动
        //同步勾选行高亮/计数；恰勾 1 个经 syncCheckedCurrent 置为当前
        _table->blockSignals(true);
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            if (!_table->item(r, 0))
                continue;
            QTableWidgetItem* nameIt = _table->item(r, 1);
            const bool hit = nameIt && nameIt->data(Qt::UserRole).toInt() == recordId;
            _table->item(r, 0)->setCheckState(hit ? Qt::Checked : Qt::Unchecked);
        }
        _table->blockSignals(false);
        for (int r = 0; r < _table->rowCount(); ++r)
            applyCheckedRowBackground(r);
        syncManagerState();
        syncCheckedCurrent();
    }

    void mPostTagPanel::slot_currentRecordChanged()
    {
        //行选中=置为当前编辑记录（2026-11-24 用户需求）：表单回填该行已存值
        //（与"取消编辑"同款回填），并广播编辑对象变化驱动模型树"标签"分支
        //高亮跟随；清除选中（点击空白/筛选后选中丢失）不动作，保留现表单
        const int di = selectedRecordIndex();
        if (di < 0)
            return;
        formFromRecord(_records.at(di));
        notifyEditingRecordChanged();
    }

    void mPostTagPanel::notifyEditingRecordChanged()
    {
        //当前编辑记录广播（树"标签"分支高亮跟随）：树子节点重建（记录结构变化
        //后 postTagRecordsChangedSig 链）会丢选中，创建/转正在重建之后再补发
        //本广播，保证树高亮与面板当前记录恒一致
        const int di = selectedRecordIndex();
        MechCommon::mMechGlobalSignals::getInstance()->tagEditingChangedSig(
            di >= 0 ? _records.at(di).id : -1);
    }

    void mPostTagPanel::storeStyleToRecord(TagRecord& rec)
    {
        //控件现值→记录样式字段（2026-11-24 用户需求：样式参数按记录存储——
        //创建落地、保存修改、样式直达三链共用本单源；选中切换时 formFromRecord
        //按记录回填控件，跨记录不再串参）
        rec.fontSize = _fontSizeCombo ? qBound(12, _fontSizeCombo->currentText().toInt(), 32) : 20;
        rec.precision = _precisionSpin ? _precisionSpin->value() : 3;
        rec.formatIndex = _formatCombo ? _formatCombo->currentIndex() : 1;
        rec.alignIndex = _alignChoice ? _alignChoice->currentIndex() : 0;
        rec.borderEnabled = _checkBorder ? _checkBorder->isChecked() : true;
        rec.borderStyleIndex = _borderCombo ? _borderCombo->currentIndex() : 1;
        rec.screenAnchored = _checkAnchor ? _checkAnchor->isChecked() : false;
        rec.windowAnchorIndex = _windowAnchorCombo ? _windowAnchorCombo->currentIndex() : 0;
        rec.windowXPercent = _windowXSpin ? _windowXSpin->value() : 10;
        rec.windowYPercent = _windowYSpin ? _windowYSpin->value() : 10;
        rec.coordX = _coordXSpin ? _coordXSpin->value() : 0.0;
        rec.coordY = _coordYSpin ? _coordYSpin->value() : 0.0;
        rec.coordZ = _coordZSpin ? _coordZSpin->value() : 0.0;
    }

    void mPostTagPanel::syncAttachRowsVisibility()
    {
        //附着方式条件行/对象行/拾取行显隐（slot_attachMethodChanged 拆出的纯显隐
        //同步）：表单回填（blockSignals 不发信号）后手动调用，不带退出拾取/即时
        //链副作用
        const int index = _methodChoice ? _methodChoice->currentIndex() : 0;
        _toolFold->setRowVisible(_windowAnchorCombo, index == 1);
        _toolFold->setRowVisible(_windowXSpin, index == 1);
        _toolFold->setRowVisible(_windowYSpin, index == 1);
        _toolFold->setRowVisible(_systemCombo, index == 2);
        _toolFold->setRowVisible(_coordXSpin, index == 2);
        _toolFold->setRowVisible(_coordYSpin, index == 2);
        _toolFold->setRowVisible(_coordZSpin, index == 2);
        const bool entity = (index == 0);
        _toolFold->setRowVisible(_objectChoice, entity);
        _toolFold->setRowVisible(_pickRowHost, entity);
    }

    int mPostTagPanel::appendRecordRow(const TagRecord& rec)
    {
        //按记录插入列表行（调用前记录须已入 _records——renderRow 按 id 反查）；
        //排序期间插入会错位，先关排序；新行滚动可见并选中
        QTableWidgetItem* nameIt = nullptr;
        {
            MxFunctions::mPanelTable::RowUpdateGuard guard(_table);
            const int r = _table->rowCount();
            _table->insertRow(r);
            _table->setItem(r, 0, MxFunctions::mPanelTable::makeCheckItem());
            nameIt = MxFunctions::mPanelTable::makeNameItem(QString(), rec.id);
            _table->setItem(r, 1, nameIt);
            _table->setItem(r, 2, MxFunctions::mPanelTable::makeTextItem(QString()));
            _table->setItem(r, 3, MxFunctions::mPanelTable::makeTextItem(QString()));
            _table->setItem(r, 4, MxFunctions::mPanelTable::makeTextItem(QString()));
            renderRow(r);
        }
        _table->horizontalHeader()->setSortIndicatorShown(false);

        //新行滚动可见并选中
        const int visualRow = _table->row(nameIt);
        if (visualRow >= 0 && !_table->isRowHidden(visualRow))
        {
            _table->selectRow(visualRow);
            _table->scrollToItem(_table->item(visualRow, 1));
        }
        return visualRow;
    }

    void mPostTagPanel::upsertRecordRow(const QString& labelName, int anchorId, const QString& content)
    {
        //创建路径记录写入（upsert）：同名记录（"新建"占位条目）转正——更新附着/
        //内容/颜色并清 pending（名称列"（待定义）"后缀随之去除），行重渲并保持
        //选中；无同名才按当前面板输入新增记录与列表行。内容取创建链的出签内容
        // （面板内容为空时=占位文字"标签内容"，与渲染层文字一致）
        for (int i = 0; i < _records.count(); ++i)
        {
            if (_records.at(i).name != labelName)
                continue;
            TagRecord& rec = _records[i];
            rec.typeIndex = _objectChoice ? _objectChoice->currentIndex() : 0;
            rec.anchorId = anchorId;
            rec.attachMethod = _methodChoice ? _methodChoice->currentIndex() : 0;
            rec.content = content;
            rec.color = _nameColorSwatch->getColor();
            if (!rec.color.isValid())
                rec.color = QColor(0, 0, 0);
            rec.pending = false;
            storeStyleToRecord(rec);	//控件现值落地记录样式字段（选中切换回显）
            for (int r = 0; r < _table->rowCount(); ++r)
            {
                QTableWidgetItem* nameIt = _table->item(r, 1);
                if (!nameIt || nameIt->data(Qt::UserRole).toInt() != rec.id)
                    continue;
                _table->setSortingEnabled(false);
                renderRow(r);
                _table->setSortingEnabled(true);
                _table->horizontalHeader()->setSortIndicatorShown(false);
                const int visualRow = _table->row(nameIt);
                if (visualRow >= 0 && !_table->isRowHidden(visualRow))
                {
                    _table->selectRow(visualRow);
                    _table->scrollToItem(_table->item(visualRow, 1));
                }
                break;
            }
            notifyTreeRecordsChanged();
            return;
        }

        TagRecord rec;
        rec.id = _nextId++;
        rec.name = labelName;
        rec.typeIndex = _objectChoice ? _objectChoice->currentIndex() : 0;
        rec.anchorId = anchorId;
        rec.attachMethod = _methodChoice ? _methodChoice->currentIndex() : 0;
        rec.color = _nameColorSwatch->getColor();
        if (!rec.color.isValid())
            rec.color = QColor(0, 0, 0);
        rec.visible = true;
        rec.content = content;
        storeStyleToRecord(rec);	//控件现值落地记录样式字段（选中切换回显）
        _records.append(rec);
        appendRecordRow(rec);
        notifyTreeRecordsChanged();
    }

    void mPostTagPanel::currentPickDomain(mxr::PickFilter& filter, int& pickKind,
        mxr::SelectionInfoType& selType) const
    {
        //拾取域随附着对象联动（后处理：网格点/网格单元/网格部件；前处理：几何点）
        const int obj = _objectChoice ? _objectChoice->currentIndex() : 0;
        if (_isCurrPostViewport)
        {
            switch (obj)
            {
            case 1: filter = mxr::PickFilter::PickMeshElement; pickKind = 8;
                selType = mxr::SelectionInfoType::MeshElement; break;
            case 2: filter = mxr::PickFilter::PickMeshPart; pickKind = 9;
                selType = mxr::SelectionInfoType::MeshPart; break;
            default: filter = mxr::PickFilter::PickMeshNode; pickKind = 5;
                selType = mxr::SelectionInfoType::MeshNode; break;
            }
        }
        else
        {
            filter = mxr::PickFilter::PickGeoPoint;
            pickKind = 1;
            selType = mxr::SelectionInfoType::GeoPoint;
        }
    }

    bool mPostTagPanel::getPickResultIDs(mxr::SelectionInfoType selType, std::vector<int>& outAllIds)
    {
        outAllIds.clear();
        if (!_isCurrStateValid) return false;

        if (_isCurrPostViewport)
        {
            if (_postRend == nullptr) return false;
            mxr::SelectionDataContainer* selectionContainer = _postRend->getSelectionContainer();
            if (selectionContainer)
            {
                mxr::MeshSelectMemoryData* meshSelData = selectionContainer->getMeshSelectData();
                if (meshSelData)
                {
                    const std::vector<mxr::MeshSelectInfoData>& selectDatas =
                        meshSelData->getSelectDataByType(selType);
                    for (const auto& selInfo : selectDatas)
                    {
                        if (selType == mxr::SelectionInfoType::MeshPart)
                            outAllIds.push_back(selInfo.part_id);
                        else if (selType == mxr::SelectionInfoType::MeshElement)
                            outAllIds.push_back(selInfo.data_id.element_id);
                        else
                            outAllIds.push_back(selInfo.data_id.node_id);
                    }
                }
            }
        }
        else
        {
            if (_preRend == nullptr) return false;
            mxr::SelectionDataContainer* selectionContainer = _preRend->getSelectionContainer();
            if (selectionContainer)
            {
                mxr::mGeoSelectData* geoSelData = selectionContainer->getGeoSelectData();
                if (geoSelData)
                    outAllIds = geoSelData->getSelectDataByType(selType);
            }
        }
        return true;
    }

    mxr::InteractionAnnotationLabelTool* mPostTagPanel::annotationLabelTool()
    {
        //上下文悬空（视口切换/结果重载后 QPointer 失效）时先重取一次再判（走
        //rebindContext 只重解析视口——各槽操作中途可能持有 _records 下标，不可
        //在此切换记录集；记录集只随面板入口与视图切换信号切换）
        if (!_isCurrStateValid)
            rebindContext(_caseId);
        if (!_isCurrStateValid)
            return nullptr;

        //与标注族面板（mPostArrow 等）同款路径：视口 widget -> InteractionSystem -> 工具管理器。
        //只取工具不激活——工具激活统一在进入面板时做（activateAnnotationLabelTool），
        //避免每次创建都切换活动工具
        if (_isCurrPostViewport)
        {
            auto* w = getCVM->getPostWidget();
            return (w && w->interaction())
                ? w->interaction()->getToolManager()
                    ->getTool<mxr::InteractionAnnotationLabelTool>(mxr::InteractionToolType::AnnotationLabel)
                : nullptr;
        }
        auto* w = getCVM->getPreViewportWidget();
        return (w && w->interaction())
            ? w->interaction()->getToolManager()
                ->getTool<mxr::InteractionAnnotationLabelTool>(mxr::InteractionToolType::AnnotationLabel)
            : nullptr;
    }

    void mPostTagPanel::activateAnnotationLabelTool()
    {
        //进入标签面板时激活注释标签工具：一击放置的落地点击与拖拽/双击编辑
        //的事件路由都依赖活动工具（激活同时装载工具的按键映射层）
        if (!_isCurrStateValid)
            rebindContext(_caseId);
        if (!_isCurrStateValid)
            return;

        if (_isCurrPostViewport)
        {
            if (auto* w = getCVM->getPostWidget())
                if (w->interaction())
                    w->interaction()->getToolManager()->setActive(mxr::InteractionToolType::AnnotationLabel);
        }
        else
        {
            if (auto* w = getCVM->getPreViewportWidget())
                if (w->interaction())
                    w->interaction()->getToolManager()->setActive(mxr::InteractionToolType::AnnotationLabel);
        }
    }

    bool mPostTagPanel::postQueryContext(std::shared_ptr<postbridge::PostCorpusQuery>& q,
        int& frameId) const
    {
        q.reset();
        frameId = -1;
        if (_postRend == nullptr) return false;

        MechPreData::mPostGUIData* guidata = getCVM->getGUIDataByPostRender(_postRend);
        if (guidata == nullptr || guidata->_cloudFrame < 0) return false;

        //按当前视口的结果库名领 q（云图面板同口径）：空名=登记表首条，多模型会话
        //下会领到别的导入模型的语料——拾取节点号按别的模型网格取坐标（标签落点
        //错位）、{{字段}} 取到别的模型数据；无登记=空句柄 fail-soft
        q = MIOFile::findPostCorpusQuery(postDataName());
        frameId = guidata->_cloudFrame;
        return q && q->valid();
    }

    QString mPostTagPanel::postDataName() const
    {
        return _postRend ? _postRend->getPostDataName() : QString();
    }

    bool mPostTagPanel::postElementNodeIds(int elementId, QVector<int>& outRealIds)
    {
        outRealIds.clear();
        std::shared_ptr<postbridge::PostCorpusQuery> q;
        int frameId = -1;
        if (!postQueryContext(q, frameId))
            return false;

        //指纹守卫：拓扑帧无关但属特定语料会话，重导入/换语料后 nodeCount/帧数/
        //部件数任一变即整体失效（newTagPanel 重绑为第一失效源，此处兜底
        //同会话内换语料的残余场景）；无符号移位拼装——有符号左移溢出是 UB
        const qint64 fp = static_cast<qint64>((quint64(q->nodeCount()) << 40)
            ^ (quint64(q->frames().count()) << 20)
            ^ quint64(q->parts(frameId).size()));
        if (fp != _eleNodesFingerprint)
        {
            _eleNodesCache.clear();
            _eleNodesFingerprint = fp;
        }
        const auto cached = _eleNodesCache.constFind(elementId);
        if (cached != _eleNodesCache.constEnd())
        {
            outRealIds = cached.value();
            return !outRealIds.isEmpty();
        }

        //q 无单元直查口：部件表顺扫 rid 匹配（量测拓扑建图 buildMeasureTopoGraph
        //同源遍历），ElementRow.nodes 连续号折真实号；查无记空表负缓存——换帧
        //跟随（slot_frameChanged 逐帧重取）只首帧付一次全表扫
        for (int pid : q->parts(frameId))
        {
            for (const postbridge::PostCorpusQuery::ElementRow& row
                : q->part(frameId, pid).elements())
            {
                if (row.rid != elementId)
                    continue;
                QVector<int> realIds;
                realIds.reserve(int(row.nodes.size()));
                for (int cid : row.nodes)
                {
                    const int rid = q->realIdOf(cid);
                    if (rid >= 0)
                        realIds.push_back(rid);
                }
                _eleNodesCache.insert(elementId, realIds);
                outRealIds = realIds;
                return !outRealIds.isEmpty();
            }
        }
        _eleNodesCache.insert(elementId, QVector<int>());
        return false;
    }

    bool mPostTagPanel::nodeWorldPos(int nodeId, QVector3D& out)
    {
        out = QVector3D();
        if (!_isCurrStateValid || nodeId < 0)
            return false;

        if (_isCurrPostViewport)
        {
            //死链重接（与量测工具 nodeCoordinate 同链路）：旧链 db 模型表+位移表
            //读（getModelData/getVectorById+nodeidmap 折号+getDisplacementDataByFrameID）
            //随 mPostDataBase 退役断供，X1 件2 起本分支恒早退——实体依附标签的
            //创建/保存修改/换帧跟随必失败（状态行"拾取对象坐标查询失败"且视口
            //无标签）。改经 q 门面同语义直读：基准 position(f)+原始位移
            //displacement(f)=当前帧坐标（真实位移，不受显示变形系数影响）；
            //q 空=该 db 无桥会话（native/vtk 语料、201/202 旧格式单文件链）→按
            //旧"modeldata==nullptr"失败路径同语义返回 false（状态行统一提示）
            std::shared_ptr<postbridge::PostCorpusQuery> q;
            int frameId = -1;
            if (!postQueryContext(q, frameId))
                return false;
            return postTagNodePos(*q, frameId, nodeId, out);
        }

        //前处理：几何引擎顶点属性
        ModelData::mModelData* modelData = getCVM->getModelData();
        if (!modelData || !modelData->getGeoManager()) return false;

        auto points = modelData->getGeoEngineDataMgr()->engine().geoCalculate().CalculateVertexAttr({ nodeId });
        if (points.size() <= 0) return false;
        out = points[0].m_coor;
        return true;
    }

    bool mPostTagPanel::pickAnchorWorld(int domain, int id, QVector3D& out)
    {
        //节点域沿用既有链路
        if (domain == 0)
            return nodeWorldPos(id, out);
        if (!_isCurrStateValid || id < 0)
            return false;

        if (_isCurrPostViewport)
        {
            //死链重接：旧链 db 部件/单元表读（getPartIDByEleID/getElementNodeId/
            //getPartData->getNodeIdSet）随 mPostDataBase 退役断供（X1 件2 起恒早退），
            //改经 q 门面同配方重组：1单元=全节点均值（含高阶中节点各计一次，旧
            //配方；节点集走 postElementNodeIds 缓存）；2部件=q nodeIds 不重复节点
            //集均值；均值逐点=postTagNodePos（基准+当前帧位移，与节点域同口径），
            //个别节点取不到按已取到子集求均值，全空才失败
            std::shared_ptr<postbridge::PostCorpusQuery> q;
            int frameId = -1;
            if (!postQueryContext(q, frameId))
                return false;
            QVector<int> nodes;
            if (domain == 1)
            {
                if (!postElementNodeIds(id, nodes) || nodes.isEmpty())
                    return false;
            }
            else if (domain == 2)
            {
                const std::vector<int> partNodes = q->part(frameId, id).nodeIds();
                nodes.reserve(int(partNodes.size()));
                for (int nid : partNodes)
                    nodes.push_back(nid);
                if (nodes.isEmpty())
                    return false;
            }
            else
            {
                return false;
            }
            QVector3D sum;
            int counted = 0;
            for (int nid : nodes)
            {
                QVector3D p;
                if (postTagNodePos(*q, frameId, nid, p))
                {
                    sum += p;
                    ++counted;
                }
            }
            if (counted == 0)
                return false;
            out = sum / float(counted);
            return true;
        }

        //前处理：部件=几何引擎形心；单元域几何引擎无对应接口（失败回退状态行提示）
        ModelData::mModelData* modelData = getCVM->getModelData();
        if (!modelData || !modelData->getGeoManager() || domain != 2) return false;
        const QVector3D c = modelData->getGeoEngineDataMgr()->engine().geoCalculate().getCentroid(id);
        if (c.isNull()) return false;
        out = c;
        return true;
    }

    QString mPostTagPanel::resolveFields(const QString& raw, int domain, int anchorId)
    {
        //全字段解析（2026-11-13 用户需求：数据字段全部要解析，不再显示 {{...}} 占位）。
        //全局字段与标注面板 getNoteContents 同源：模型=postDB 名 / 工况=getFrameCase /
        //当前帧=getFrameNameByFrameNum / 仿真步=getFrameTime；对象三字段需实体锚：
        //编号=锚对象 id、坐标=锚点世界坐标（当前帧含位移）、名称=部件名（节点/单元
        //无命名回退 N/A）；结果数值=当前变量当前帧值（实体+节点锚，链路同云图
        //"显示值"）；取不到的字段写 N/A
        QString out = raw;
        if (!out.contains(QStringLiteral("{{")))
            return out;

        MechPreData::mPostGUIData* guidata = nullptr;
        if (_isCurrPostViewport && _isCurrStateValid && _postRend)   // X1 件2：db 在场判退役
            guidata = getCVM->getGUIDataByPostRender(_postRend);
        const int frame = guidata ? guidata->_cloudFrame : -1;

        auto replaceField = [&out](const char* cn, const char* en, const QString& value)
        {
            out.replace(QStringLiteral("{{%1}}").arg(QString::fromUtf8(cn)), value);
            out.replace(QStringLiteral("{{%1}}").arg(QString::fromLatin1(en)), value);
        };
        const QString na = QStringLiteral("N/A");

        // X1 件2：标注字段源（db 帧名/时间/工况/库名）随库族退役——帧表供给
        //（按当前视口结果库名查，多模型会话不串到别的模型的帧表）
        if (frame >= 0)
        {
            QVector<MIOFile::MxFrameEntryInfo> ft;
            if (MIOFile::findPostFrameTable(postDataName(), ft) && frame >= 1 && frame <= ft.size())
            {
                const auto& fe = ft[frame - 1];
                replaceField("当前帧", "Current Frame", QString::number(fe.frameNum));
                replaceField("仿真步", "Sim Step", QString::number(fe.frameTime, 'f', 6));
                replaceField("工况名称", "Case Name", fe.caseName);
            }
        }
        replaceField("模型名称", "Model Name",
            (_postRend != nullptr) ? _postRend->getPostDataName() : na);

        if (domain >= 0 && anchorId >= 0)
        {
            replaceField("对象编号", "Object ID", QString::number(anchorId));
            QVector3D anchor;
            if (pickAnchorWorld(domain, anchorId, anchor))
            {
                replaceField("对象坐标", "Object Coord", QStringLiteral("%1, %2, %3")
                    .arg(QString::number(anchor.x(), 'f', 3),
                         QString::number(anchor.y(), 'f', 3),
                         QString::number(anchor.z(), 'f', 3)));
            }
            else
            {
                replaceField("对象坐标", "Object Coord", na);
            }
            QString objName = na;
            //死链重接：旧链 db getPartData(anchorId)->getPartName() 随 mPostDataBase
            //退役断供（X1 件2 起 if(false) 恒 N/A），改经 q v1.7 partName（旧
            //getPartNameByPartId 的 q 对等物，工程部件名原串）；仅部件锚有命名
            //（旧口径：节点/单元回退 N/A），空串=查无/无桥会话仍 N/A
            std::shared_ptr<postbridge::PostCorpusQuery> qName;
            int frameName = -1;
            if (domain == 2 && _isCurrPostViewport && postQueryContext(qName, frameName))
            {
                const std::string pn = qName->partName(frameName, anchorId);
                if (!pn.empty())
                    objName = QString::fromStdString(pn);
            }
            replaceField("对象名称", "Object Name", objName);
        }
        else
        {
            replaceField("对象编号", "Object ID", na);
            replaceField("对象名称", "Object Name", na);
            replaceField("对象坐标", "Object Coord", na);
        }

        //结果数值：实体+节点锚当前变量当前帧（getResultDataByFrameID+nodeidmap）
        static const char* kValueCn[] = { "结果数值", "Result Value" };
        bool wantsValue = false;
        for (const char* f : kValueCn)
        {
            if (out.contains(QStringLiteral("{{%1}}").arg(QString::fromUtf8(f))))
            {
                wantsValue = true;
                break;
            }
        }
        if (wantsValue)
        {
            QString valueText = na;
            //死链重接：旧链 db getResultDataByFrameID+nodeidmap 折号随 mPostDataBase
            //退役断供（X1 件2 起 if(false) 恒 N/A——原"X2 手测"遗留），改经 q 登记
            //值面同语义直读（量测工具 P0 Contour measure 同款口径）：value(f).
            //varType()=旧 flag 节点域门、node(锚).continuousId()=旧 nodeidmap 折号、
            //view.at(连续号)=旧 values.value(cId)（位移族由登记链从位移缓存派生，
            //即云图"显示值"同源）；仍仅节点锚取值（旧口径），q 空/值域非节点/
            //帧无装载=N/A
            std::shared_ptr<postbridge::PostCorpusQuery> qVal;
            int frameVal = -1;
            if (domain == 0 && anchorId >= 0 && _isCurrPostViewport
                && postQueryContext(qVal, frameVal))
            {
                const auto view = qVal->value(frameVal);
                const int cId = qVal->node(anchorId).continuousId();
                if (!view.empty() && view.varType() == 0 && cId >= 0)
                {
                    //格式随显示样式"数值精度+计数方式"（2026-11-13 用户需求：
                    //屏幕文字如 1.71e+03 的显示格式）：科学计数='e'（精度=有效位）、
                    //小数表示='f'（精度=小数位）、通用='g'（原固定 'g' 仅按精度）
                    const int prec = _precisionSpin ? _precisionSpin->value() : 6;
                    const int fmt = _formatCombo ? _formatCombo->currentIndex() : 2;
                    const char fmtChar = fmt == 0 ? 'e' : (fmt == 1 ? 'f' : 'g');
                    valueText = QString::number(view.at(cId), fmtChar, qMax(1, prec));
                }
            }
            for (const char* f : kValueCn)
                out.replace(QStringLiteral("{{%1}}").arg(QString::fromUtf8(f)), valueText);
        }
        return out;
    }

    QVector3D mPostTagPanel::sceneLabelOffset() const
    {
        //引线要有可见长度：取视口包围盒半径的一定比例做偏移；取不到时回退固定值
        mxr::AABB box = _isCurrPostViewport
            ? (_postRend ? _postRend->getAABBOfView() : mxr::AABB())
            : (_preRend ? _preRend->getAABBOfView() : mxr::AABB());
        if (!box.valid())
            return QVector3D(1.f, 1.f, 0.f);
        const float r = box.getDiagonal() * 0.5f;
        return QVector3D(r * 0.25f, r * 0.35f, 0.f);
    }

    bool mPostTagPanel::windowAnchorWorld(QVector3D& out) const
    {
        //窗口依附（图3）：九宫格基点 + 水平/垂直% 向窗内偏移（左/上/中=+、右/下=-，
        //0~50% 不出窗），像素 y 向下与引擎 screenToWorld（e.pos 同源）约定一致。
        //出屏钳制不在此做：创建流程改用引擎精确包围盒（getAnnotationLabelScreenBox）
        mxr::mBaseRend* rend = _isCurrPostViewport
            ? static_cast<mxr::mBaseRend*>(_postRend.data())
            : static_cast<mxr::mBaseRend*>(_preRend.data());
        if (!rend || rend->width() <= 0 || rend->height() <= 0)
            return false;
        auto ctrl = rend->getCameraController();
        if (!ctrl)
            return false;

        static const float kGrid[9][2] = {
            { 0.f, 0.f }, { 0.5f, 0.f }, { 1.f, 0.f },    //左上/上中/右上
            { 0.f, 0.5f }, { 0.5f, 0.5f }, { 1.f, 0.5f }, //左中/居中/右中
            { 0.f, 1.f }, { 0.5f, 1.f }, { 1.f, 1.f } };  //左下/下中/右下
        const int grid = _windowAnchorCombo ? _windowAnchorCombo->currentIndex() : 0;
        const float fx = kGrid[grid][0]
            + (grid % 3 == 2 ? -1.f : 1.f) * _windowXSpin->value() / 100.f;
        const float fy = kGrid[grid][1]
            + (grid / 3 == 2 ? -1.f : 1.f) * _windowYSpin->value() / 100.f;
        const float px = fx * rend->width();
        const float py = fy * rend->height();

        //深度取旋转中心视深（过相机目标点平行屏幕的平面，与引擎拾取空背景
        //回退同语义）：标签与模型群同深近似，屏幕分数即创建时的视口落点
        const QVector3D center = ctrl->getRotateCenter();
        const float depth = ctrl->worldToScreen({ center.x(), center.y(), center.z() }).z;
        const auto world = ctrl->screenToWorld(px, py, depth);
        out = { world.x, world.y, world.z };
        return true;
    }

    void mPostTagPanel::clampWindowLabelIntoView(mxr::InteractionAnnotationLabelTool* tool,
        const QString& name)
    {
        //窗口标签出屏钳制（2026-11-12 用户反馈 0% 只露一角）：锚点=首行基线左端点、
        //标签向右/向上展开，贴边百分比必越界——取引擎精确屏幕包围盒（文字/外框/
        //底框/命中同源度量，透视深度缩放已含）越界即原视深平移回屏；创建与
        //"保存修改"窗口重定位共用
        double bl = 0.0, bt = 0.0, br = 0.0, bb = 0.0;
        mxr::mBaseRend* rend = _isCurrPostViewport
            ? static_cast<mxr::mBaseRend*>(_postRend.data())
            : static_cast<mxr::mBaseRend*>(_preRend.data());
        auto ctrl = rend ? rend->getCameraController() : nullptr;
        if (!ctrl || !tool->getAnnotationLabelScreenBox(name, bl, bt, br, bb))
            return;
        double dx = 0.0, dy = 0.0;
        if (bl < 0.0) dx = -bl;
        else if (br > rend->width()) dx = rend->width() - br;
        if (bt < 0.0) dy = -bt;
        else if (bb > rend->height()) dy = rend->height() - bb;
        if (dx == 0.0 && dy == 0.0)
            return;
        QVector3D wPos;
        if (!tool->getAnnotationLabelPosition(name, wPos))
            return;
        //原视深平移：屏幕偏移反投影回世界，标签不随钳制改变远近
        const auto scr = ctrl->worldToScreen({ wPos.x(), wPos.y(), wPos.z() });
        const auto wNew = ctrl->screenToWorld(
            scr.x + static_cast<float>(dx), scr.y + static_cast<float>(dy), scr.z);
        tool->setAnnotationLabelPosition(name, QVector3D(wNew.x, wNew.y, wNew.z));
    }

    int mPostTagPanel::dataIndexById(int id) const
    {
        for (int i = 0; i < _records.count(); ++i)
        {
            if (_records.at(i).id == id)
                return i;
        }
        return -1;
    }

    QString mPostTagPanel::typeName(int typeIndex, int lang) const
    {
        if (typeIndex < 0 || typeIndex > 2)
            return QString();
        return lang == 0 ? QString::fromUtf8(kTypeCn[typeIndex])
            : QString::fromLatin1(kTypeEn[typeIndex]);
    }

    void mPostTagPanel::renderRow(int row)
    {
        QTableWidgetItem* nameIt = _table->item(row, 1);
        if (!nameIt) return;
        int di = dataIndexById(nameIt->data(Qt::UserRole).toInt());
        if (di < 0) return;
        const TagRecord& rec = _records.at(di);

        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;

        //名称列：占位条目带"（待定义）"后缀（图：标签_2（待定义）），转正后去除
        const QString displayName = rec.pending
            ? rec.name + (lang == 0 ? QString::fromUtf8("（待定义）") : QString(" (Undefined)"))
            : rec.name;
        nameIt->setText(displayName);
        nameIt->setToolTip(rec.content.isEmpty() ? displayName : rec.content);

        QTableWidgetItem* typeIt = _table->item(row, 2);
        typeIt->setText(typeName(rec.typeIndex, lang));
        typeIt->setForeground(QBrush(QColor(kMuted)));
        typeIt->setToolTip(typeName(rec.typeIndex, lang));

        QTableWidgetItem* visIt = _table->item(row, 3);
        //文本仅作排序键，显示由 EyeIconDelegate 覆盖绘制
        visIt->setText(lang == 0 ? (rec.visible ? QString::fromUtf8("显") : QString::fromUtf8("隐"))
            : (rec.visible ? QString("On") : QString("Off")));
        visIt->setData(Qt::UserRole + 1, rec.visible);
        visIt->setTextAlignment(Qt::AlignCenter);
        visIt->setToolTip(lang == 0 ? QString::fromUtf8("点击切换显隐") : QString("Click to toggle visibility"));

        //颜色格写入颜色值文本供表头排序（委托只画色块不画文本）
        QTableWidgetItem* colorIt = _table->item(row, 4);
        colorIt->setText(rec.color.name());
        colorIt->setBackground(QBrush(rec.color));
        colorIt->setToolTip(lang == 0 ? QString::fromUtf8("设置颜色") : QString("Set color"));

        applyCheckedRowBackground(row);
    }

    void mPostTagPanel::applyCheckedRowBackground(int row)
    {
        //对齐原型 tr:has(input:checked)：勾选行整行套选中底色（共享件口径；
        //颜色格 BackgroundRole 是色源数据，排除不参与高亮）
        if (!_table->item(row, 0))
            return;
        const bool checked = _table->item(row, 0)->checkState() == Qt::Checked;
        _table->setRowChecked(row, checked, 4);
    }

    void mPostTagPanel::refreshEmptyState()
    {
        //空态覆盖层由共享表格件内置（两文案区分"暂无标签数据"与"没有匹配"）
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        _table->setEmptyTexts(lang == 0 ? QString::fromUtf8("暂无标签数据") : QString("No labels"),
            lang == 0 ? QString::fromUtf8("没有匹配的标签数据") : QString("No matching labels"));
    }

    void mPostTagPanel::syncManagerState()
    {
        //已选计数（原型"已选 N 项"常显于全选钮之后）；显示/隐藏/删除随之启停
        int checkedAll = 0;
        int visibleCount = 0;
        int visibleChecked = 0;
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            const bool hidden = _table->isRowHidden(r);
            if (!hidden) ++visibleCount;
            if (_table->item(r, 0) && _table->item(r, 0)->checkState() == Qt::Checked)
            {
                ++checkedAll;
                if (!hidden) ++visibleChecked;
            }
        }

        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        _managerStatusLabel->setText(lang == 0
            ? QString::fromUtf8("已选 %1 项").arg(checkedAll)
            : QString("%1 selected").arg(checkedAll));
        _btnDelete->setEnabled(checkedAll > 0);
        _btnShow->setEnabled(checkedAll > 0);
        _btnHide->setEnabled(checkedAll > 0);
        _btnSelectAll->setEnabled(visibleCount > 0);

        //对齐原型：可见行全部勾选时全选按钮切换为"取消"
        const bool allSelected = visibleCount > 0 && visibleChecked == visibleCount;
        _btnSelectAll->setText(lang == 0
            ? (allSelected ? QString::fromUtf8("取消") : QString::fromUtf8("全选"))
            : (allSelected ? QString("None") : QString("All")));
    }

    void mPostTagPanel::applyManagerFilter()
    {
        const QString key = _searchEdit->text().trimmed();
        const int typeFilter = _typeFilterCombo->currentData().toInt();

        for (int r = 0; r < _table->rowCount(); ++r)
        {
            QTableWidgetItem* nameIt = _table->item(r, 1);
            const int di = nameIt ? dataIndexById(nameIt->data(Qt::UserRole).toInt()) : -1;
            bool hit = di >= 0;
            if (hit && typeFilter >= 0 && _records.at(di).typeIndex != typeFilter)
                hit = false;
            if (hit && !key.isEmpty() && !_records.at(di).name.contains(key, Qt::CaseInsensitive))
                hit = false;
            _table->setRowHidden(r, !hit);
        }
    }

    void mPostTagPanel::setCheckedRecordsVisible(bool visible)
    {
        bool changed = false;
        std::vector<QString> names;
        {
            MxFunctions::mPanelTable::RowUpdateGuard guard(_table);
            for (int r = 0; r < _table->rowCount(); ++r)
            {
                if (!_table->item(r, 0) || _table->item(r, 0)->checkState() != Qt::Checked) continue;
                QTableWidgetItem* nameIt = _table->item(r, 1);
                const int di = nameIt ? dataIndexById(nameIt->data(Qt::UserRole).toInt()) : -1;
                if (di < 0) continue;
                _records[di].visible = visible;
                renderRow(r);
                changed = true;
                names.push_back(_records.at(di).name);
            }
        }
        _table->horizontalHeader()->setSortIndicatorShown(false);
        if (changed)
            syncManagerState();

        //同步渲染层（视口标签一并显隐）
        if (!names.empty())
            if (auto* tool = annotationLabelTool())
                tool->showOrHideAnnotationLabel(names, visible);
    }

    void mPostTagPanel::popupUnder(QWidget* popup, QWidget* anchor)
    {
        //弹窗贴锚点控件下方显示（越界收回屏内）
        popup->adjustSize();
        QPoint pos = anchor->mapToGlobal(QPoint(0, anchor->height() + 6));
        if (QScreen* screen = QGuiApplication::screenAt(anchor->mapToGlobal(QPoint(0, 0))))
        {
            const QRect avail = screen->availableGeometry();
            if (pos.x() + popup->width() > avail.right())
                pos.setX(avail.right() - popup->width());
            if (pos.y() + popup->height() > avail.bottom())
                pos.setY(anchor->mapToGlobal(QPoint(0, 0)).y() - popup->height() - 6);
        }
        popup->move(pos);
        popup->show();
        popup->raise();
    }

    /******************** slots ********************/

    void mPostTagPanel::slot_changeLanguage(int language)
    {
        int lang = language;

        //折叠组标题
        _manageFold->setTitle(lang == 0 ? QString::fromUtf8("标签数据列表") : QString("Label List"));
        _toolFold->setTitle(lang == 0 ? QString::fromUtf8("标签定义") : QString("Label Definition"));
        _advFold->setTitle(lang == 0 ? QString::fromUtf8("高级设置") : QString("Advanced"));

        //筛选行
        {
            const int cur = _typeFilterCombo->currentIndex();
            _typeFilterCombo->blockSignals(true);
            _typeFilterCombo->clear();
            _typeFilterCombo->addItem(language == 0 ? QString::fromUtf8("全部类型") : QString("All Types"), -1);
            for (int t = 0; t < 3; ++t)
                _typeFilterCombo->addItem(typeName(t, language), t);
            _typeFilterCombo->setCurrentIndex(cur < 0 ? 0 : cur);
            _typeFilterCombo->blockSignals(false);
        }
        _searchEdit->setPlaceholderText(language == 0
            ? QString::fromUtf8("搜索标签名称") : QString("Search label name"));

        //表头（5 列）
        QStringList heads;
        if (language == 0)
            heads << QString() << QString::fromUtf8("名称") << QString::fromUtf8("类型")
                << QString::fromUtf8("显隐") << QString::fromUtf8("颜色");
        else
            heads << QString() << QString("Name") << QString("Type")
                << QString("Show") << QString("Color");
        _table->setHorizontalHeaderLabels(heads);

        //表尾按钮
        _btnSelectAll->setText(language == 0 ? QString::fromUtf8("全选") : QString("All"));
        _btnShow->setText(language == 0 ? QString::fromUtf8("显示") : QString("Show"));
        _btnHide->setText(language == 0 ? QString::fromUtf8("隐藏") : QString("Hide"));
        _btnDelete->setText(language == 0 ? QString::fromUtf8("删除") : QString("Delete"));
        _btnNew->setText(language == 0 ? QString::fromUtf8("新建") : QString("New"));

        //全部标签显示设置三项（tooltip 原文照录）
        _checkAutoHide->setText(language == 0 ? QString::fromUtf8("自动隐藏") : QString("Auto Hide"));
        _checkAutoHide->setToolTip(language == 0
            ? QString::fromUtf8("附着对象隐藏或不在视图内时隐藏标签，窗口标签不受影响")
            : QString("Hide label when its object is hidden or out of view; window labels unaffected"));
        _checkFill->setText(language == 0 ? QString::fromUtf8("底色") : QString("Fill"));
        _checkFill->setToolTip(language == 0
            ? QString::fromUtf8("当前模型全部标签统一使用公共底色")
            : QString("Use a common background color for all labels of the model"));
        _checkShowName->setText(language == 0 ? QString::fromUtf8("显示名称") : QString("Show Name"));
        _checkShowName->setToolTip(language == 0
            ? QString::fromUtf8("在标签内容前显示管理名称")
            : QString("Show manager name before label content"));

        //标签定义区
        _nameRowLabel->setText(lang == 0 ? QString::fromUtf8("标签名称") : QString("Name"));
        _fieldRowLabel->setText(lang == 0 ? QString::fromUtf8("数据字段") : QString("Data Field"));
        _contentRowLabel->setText(lang == 0 ? QString::fromUtf8("标签内容") : QString("Content"));
        _methodRowLabel->setText(lang == 0 ? QString::fromUtf8("附着方式") : QString("Attach To"));
        _objectRowLabel->setText(lang == 0 ? QString::fromUtf8("附着对象") : QString("Object"));
        _pickRowLabel->setText(lang == 0 ? QString::fromUtf8("拾取对象") : QString("Pick"));
        _windowAnchorLabel->setText(lang == 0 ? QString::fromUtf8("窗口定位") : QString("Anchor"));
        _windowXLabel->setText(lang == 0 ? QString::fromUtf8("水平位置") : QString("Horizontal"));
        _windowYLabel->setText(lang == 0 ? QString::fromUtf8("垂直位置") : QString("Vertical"));
        _systemLabel->setText(lang == 0 ? QString::fromUtf8("坐标系") : QString("System"));
        {
            const int cur = _fieldCombo->currentIndex();
            _fieldCombo->blockSignals(true);
            _fieldCombo->clear();
            for (int i = 0; i < kFieldCount; ++i)
                _fieldCombo->addItem(language == 0 ? QString::fromUtf8(kFieldDefs[i].cn)
                    : QString::fromLatin1(kFieldDefs[i].en));
            _fieldCombo->setCurrentIndex(cur < 0 ? 0 : cur);
            _fieldCombo->blockSignals(false);
        }
        _btnInsertField->setToolTip(language == 0
            ? QString::fromUtf8("插入数据字段") : QString("Insert data field"));
        _nameColorSwatch->setToolTip(language == 0
            ? QString::fromUtf8("标签文字颜色") : QString("Label text color"));

        //三选组：setOptions 按文字匹配保持选中，中英切换必失配——按索引手动保持
        {
            const int keepMethod = _methodChoice->currentIndex();
            _methodChoice->setOptions(language == 0
                ? QStringList{ QString::fromUtf8("实体"), QString::fromUtf8("窗口"), QString::fromUtf8("坐标") }
                : QStringList{ QString("Solid"), QString("Window"), QString("Coords") });
            if (keepMethod >= 0) _methodChoice->setCurrentIndex(keepMethod);
        }
        {
            const int keepObject = _objectChoice->currentIndex();
            _objectChoice->setOptions(language == 0
                ? QStringList{ QString::fromUtf8("节点"), QString::fromUtf8("单元"), QString::fromUtf8("部件") }
                : QStringList{ QString("Node"), QString("Element"), QString("Part") });
            if (keepObject >= 0) _objectChoice->setCurrentIndex(keepObject);
        }
        {
            const int keepAlign = _alignChoice->currentIndex();
            _alignChoice->setOptions(language == 0
                ? QStringList{ QString::fromUtf8("左"), QString::fromUtf8("中"), QString::fromUtf8("右") }
                : QStringList{ QString("Left"), QString("Center"), QString("Right") });
            if (keepAlign >= 0) _alignChoice->setCurrentIndex(keepAlign);
        }
        _styleBox->setTitle(lang == 0 ? QString::fromUtf8("显示样式") : QString("Display Style"));
        _fontStyleLabel->setText(lang == 0 ? QString::fromUtf8("字号字体") : QString("Font"));
        _precisionStyleLabel->setText(lang == 0 ? QString::fromUtf8("数值精度") : QString("Precision"));
        _alignStyleLabel->setText(lang == 0 ? QString::fromUtf8("文字对齐") : QString("Align"));

        _checkInstantSave->setText(language == 0 ? QString::fromUtf8("即时保存") : QString("Instant Save"));
        _btnCancelEdit->setText(language == 0 ? QString::fromUtf8("取消编辑") : QString("Cancel Edit"));
        _btnApplyEdit->setText(language == 0 ? QString::fromUtf8("保存修改") : QString("Apply Changes"));

        //窗口/坐标条件行
        {
            const int cur = _windowAnchorCombo->currentIndex();
            _windowAnchorCombo->blockSignals(true);
            _windowAnchorCombo->clear();
            if (language == 0)
                for (const char* a : { "左上", "上中", "右上", "左中", "居中", "右中", "左下", "下中", "右下" })
                    _windowAnchorCombo->addItem(QString::fromUtf8(a));
            else
                for (const char* a : { "Top Left", "Top Center", "Top Right", "Mid Left", "Center", "Mid Right", "Bottom Left", "Bottom Center", "Bottom Right" })
                    _windowAnchorCombo->addItem(QString::fromLatin1(a));
            _windowAnchorCombo->setCurrentIndex(cur < 0 ? 0 : cur);
            _windowAnchorCombo->blockSignals(false);
        }
        _windowXSpin->setSuffix(QString("%"));
        _windowYSpin->setSuffix(QString("%"));

        //高级设置
        _checkBorder->setText(language == 0 ? QString::fromUtf8("显示边框") : QString("Border"));
        {
            const int cur = _borderCombo->currentIndex();
            _borderCombo->blockSignals(true);
            _borderCombo->clear();
            if (language == 0)
                for (const char* b : { "无", "实线", "虚线" })
                    _borderCombo->addItem(QString::fromUtf8(b));
            else
                for (const char* b : { "None", "Solid", "Dashed" })
                    _borderCombo->addItem(QString::fromLatin1(b));
            _borderCombo->setCurrentIndex(cur < 0 ? 0 : cur);
            _borderCombo->blockSignals(false);
        }
        _checkAnchor->setText(language == 0 ? QString::fromUtf8("锚定到屏幕") : QString("Anchor to Screen"));
        {
            const int cur = _arrangeCombo->currentIndex();
            _arrangeCombo->blockSignals(true);
            _arrangeCombo->clear();
            if (language == 0)
                for (const char* a : { "手动定位", "实体位置", "模型外侧排列" })
                    _arrangeCombo->addItem(QString::fromUtf8(a));
            else
                for (const char* a : { "Manual", "Solid Position", "Beside Model" })
                    _arrangeCombo->addItem(QString::fromLatin1(a));
            _arrangeCombo->setCurrentIndex(cur < 0 ? 0 : cur);
            _arrangeCombo->blockSignals(false);
        }

        //整表重渲（类型/显隐列文案）
        _table->setSortingEnabled(false);
        for (int r = 0; r < _table->rowCount(); ++r)
            renderRow(r);
        _table->setSortingEnabled(true);

        refreshEmptyState();
        syncManagerState();
        refreshPickEntryText();
    }

    void mPostTagPanel::slot_pickEntryClicked(bool checked)
    {
        //程序化武装/解除入口（原按钮语义：按目标态执行完整武装/解除）。目标态
        //与控制器现态一致时 setPickActive 不发信号——附着对象切换重武装（节点/
        //单元/部件域与文案联动）依赖本地执行收口；不一致时经 pickActiveChanged
        //落到同一收口槽（用户点击条体同链），逻辑单源不双写
        if (_pickController && _pickController->isPickActive() != checked)
            _pickController->setPickActive(checked);
        else
            slot_objectPickActiveChanged(checked);
    }

    void mPostTagPanel::slot_objectPickActiveChanged(bool active)
    {
        //通用拾取条激活/失活收口（云图/向量图 slot_objectPickActiveChanged 同款；
        //2026-11-25 拾取控件换装 mPostGeneralPickUp，原按钮 slot_pickEntryClicked
        //的武装/解除逻辑原样迁移，标签功能与操作逻辑不变）
        if (!_pickController)
            return;
        mxr::mBaseRend* pickRend = nullptr;
        if (_isCurrPostViewport)
            pickRend = _postRend;
        else
            pickRend = _preRend;
        if (active)
        {
            //激活前置校验（向量图同款）：上下文无效/无渲染器立即失活回弹，
            //避免条体卡在拾取假态（原按钮回弹口径）
            if (!_isCurrStateValid || pickRend == nullptr)
            {
                _pickController->setPickActive(false);
                return;
            }
            mxr::PickFilter filter = mxr::PickFilter::PickNothing;
            int pickKind = 0;
            mxr::SelectionInfoType selType = mxr::SelectionInfoType::MeshNode;
            currentPickDomain(filter, pickKind, selType);
            MechCommon::mMechGlobalSignals::getInstance()->activePickSig(pickKind);
            pickRend->setPickFilter(filter);
            getCVM->clearPick();

            //armed 文案经空态提示上条，状态行清空（对齐原型）
            refreshPickEntryText();
            setStatusLabel(QString());
        }
        else
        {
            if (pickRend != nullptr)
                pickRend->setPickFilter(mxr::PickFilter::PickNothing);
            getCVM->clearPick();	//手动退出拾取同步清视口高亮（原口径）
            //条体已拾数据同步清空（失活回"请选择"空态；标签拾取为一次性消费，
            //不保留跨失活数据——与 consumePicksAfterApply 同口径）
            _pickController->displayData(PickWidgetData{});
            refreshPickEntryText();
            setStatusLabel(QString());
        }
    }

    void mPostTagPanel::slot_finishPick(mxr::FinishPickInfo info)
    {
        if (info.pick_operate == mxr::PickOperate::PreView)
            return;

        if (!_isCurrStateValid) return;

        QTimer::singleShot(0, this, [this]() {
            //在途信号防护：singleShot 期间面板可能已被隐藏/切换上下文（hideEvent 已断信号，
            //但仍可能收到断开前最后一次拾取），复检有效性避免写入失效上下文
            if (!_isCurrStateValid) return;
            mxr::PickFilter filter = mxr::PickFilter::PickNothing;
            int pickKind = 0;
            mxr::SelectionInfoType selType = mxr::SelectionInfoType::MeshNode;
            currentPickDomain(filter, pickKind, selType);
            std::vector<int> ids;
            if (getPickResultIDs(selType, ids))
            {
                _pickedIds.clear();
                for (int id : ids)
                    _pickedIds.append(id);
                //已选对象编号不再回显状态行（多选时会把面板撑宽），拾取结果仅用于建标签
                //即时保存+实体：拾取即建签（连续创建，拾取保持激活）；窗口/坐标
                //即时链与非即时暂存维持原链（slot_instantEditChanged 未勾选自会早退）
                const int method = _methodChoice ? _methodChoice->currentIndex() : 0;
                if (_checkInstantSave && _checkInstantSave->isChecked() && method == 0)
                    createTagFromPick();
                else
                    slot_instantEditChanged();
            }
            });
    }

    //字体下拉暂不接线：渲染库 mFontRender 当前只加载默认思源黑体（无按标签
    //选字体的既有入口），字体设置待渲染侧提供机制后接入——下拉选项保留占位

    void mPostTagPanel::slot_createButton()
    {
        //上下文悬空（视口切换/结果重载后失效）时先重取一次，仍无效才放弃
        if (!_isCurrStateValid)
            rebindContext(_caseId);
        if (!_isCurrStateValid) return;

        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;

        //名称校验（原型：请输入标注名称——按面板语境对齐为"标签名称"）
        const QString name = _nameEdit->text().trimmed();
        if (name.isEmpty())
        {
            setStatusLabel(lang == 0 ? QString::fromUtf8("请输入标签名称")
                : QString("Enter a label name"));
            return;
        }

        //标签内容（显示名称勾选时首行拼标签名；{{字段}}占位暂按原文显示——字段值解析属后续轮次）。
        //内容为空不再拦截：按占位文字"标签内容"出签（2026-11-26 用户需求：内容为空
        // 也要能拾取新建，屏幕标签文字显示"标签内容"）。占位文字同时落为记录内容
        //（upsertRecordRow）——选中该标签回显/再编辑的就是它，与普通内容同链路；
        //同名更新是改已有标签的文字，内容为空仍按原校验拦截（见下）
        QString content = _contentEdit->toPlainText();
        const bool contentEmpty = content.trimmed().isEmpty();
        if (contentEmpty)
            content = lang == 0 ? QString::fromUtf8("标签内容") : QString("Label Content");
        QString text = content;
        if (_checkShowName && _checkShowName->isChecked())
            text = name + QStringLiteral("\n") + text;

        //渲染层工具与样式（工具不可用时尚可记录参数，视口不渲染）；
        //样式整包改走 currentLabelStyle()——与"保存修改"同口径单源维护
        //（字号×2 换算注释见其实现；含 screenAnchored：勾选"锚定到屏幕"时
        //创建即屏幕锚定，引擎按世界点投影冻结屏幕位置）
        mxr::InteractionAnnotationLabelTool* tool = annotationLabelTool();
        mxr::AnnotationLabelStyle style = currentLabelStyle();

        //创建计划：窗口=屏幕分数锚点反投影直建（无锚点无引线）；坐标=面板XYZ
        //锚点（引线）；实体=拾取节点代表点锚点（引线）。leader=有锚点（引线+锚点圆）；
        //anchorId=实体锚对象 id（{{字段}}解析与换帧刷新依据），窗口/坐标=-1
        struct Plan { QString name; QVector3D anchor; bool leader; int anchorId; };
        QList<Plan> plans;
        const int method = _methodChoice ? _methodChoice->currentIndex() : 0;   //0实体/1窗口/2坐标
        const int objType = _objectChoice ? _objectChoice->currentIndex() : 0;  //0节点/1单元/2部件

        if (method == 1)
        {
            //窗口依附（2026-11-12 用户反馈改直建）：原一击放置走 createAnnotationLabelV4
            //等待态（下次视口单击才落地），表现为"点了创建屏幕无文字"；现屏幕锚点
            //反投影立即落地——文字+底色+边框即完整形态，无锚点无引线（图3）
            QVector3D winPt;
            if (!windowAnchorWorld(winPt))
            {
                setStatusLabel(lang == 0
                    ? QString::fromUtf8("视口不可用，窗口标签创建失败")
                    : QString("Viewport unavailable, failed to create window label"));
                return;
            }
            plans.append({ name, winPt, false, -1 });
        }
        else if (method == 2)
        {
            plans.append({ name, QVector3D(float(_coordXSpin->value()),
                float(_coordYSpin->value()), float(_coordZSpin->value())), true, -1 });
        }
        else
        {
            if (_pickedIds.isEmpty())
            {
                //缺拾取时自动进入拾取模式引导操作
                //（顺序不能反——进入拾取模式会清状态行，提示要写在后面）
                slot_pickEntryClicked(true);
                setStatusLabel(lang == 0
                    ? QString::fromUtf8("实体依附需先拾取：请在视口点选对象，完成后回来再点“保存修改”")
                    : QString("Entity attach needs picking: select objects in viewport, then click Apply Changes"));
                return;
            }
            //一对象一签（2026-11-24 用户需求：即时保存连续拾取中点到已建签对象
            //不得在其上重复建签）：过滤掉已有实体锚标签（同对象类型同锚 id）的
            //对象，只对未建签对象出创建计划；全部已建签则消费拾取集收尾并提示
            QList<int> freshIds;
            for (int id : _pickedIds)
            {
                bool labeled = false;
                for (const TagRecord& r : _records)
                {
                    if (r.attachMethod == 0 && r.typeIndex == objType && r.anchorId == id)
                    {
                        labeled = true;
                        break;
                    }
                }
                if (!labeled)
                    freshIds.append(id);
            }
            if (freshIds.isEmpty())
            {
                //先消费拾取集再写提示（退出拾取会按拾取态清状态行，顺序不能反）
                consumePicksAfterApply();
                setStatusLabel(lang == 0
                    ? QString::fromUtf8("所选对象均已存在标签，未重复创建")
                    : QString("All picked objects already have labels"));
                return;
            }
            //多对象一签一个（2026-11-24 用户需求：拾取多个对象=创建多个标签，
            //不勾即时保存同样生效）：每个可查询对象各出一个创建计划；首个用
            //名称框现名，后续按 name_2/name_3…递增——后缀必须批内连续递增且
            //跳过现存记录重名（逐计划重置后缀会把后续对象全部重名成 name_2，
            //渲染层同名覆盖+记录同名转正后整批只剩一两个标签，2026-11-24 修复）
            QStringList usedNames;
            for (const TagRecord& r : _records)
                usedNames.append(r.name);
            int planned = 0;
            int suffix = 1;
            for (int id : freshIds)
            {
                QVector3D pt;
                //0节点=当前帧坐标 / 1单元=形心 / 2部件=部件节点均值（引线非文字端；
                //2026-11-12 用户需求：单元/部件以中心作锚，前处理单元域几何引擎
                //暂无接口，查询失败走下方统一提示）
                if (!pickAnchorWorld(objType, id, pt))
                    continue;
                QString planName = name;
                if (planned > 0)
                {
                    QString candidate;
                    do
                    {
                        candidate = QStringLiteral("%1_%2").arg(name).arg(++suffix);
                    } while (usedNames.contains(candidate));
                    planName = candidate;
                }
                usedNames.append(planName);
                plans.append({ planName, pt, true, id });
                ++planned;
            }
            if (planned == 0)
            {
                setStatusLabel(lang == 0 ? QString::fromUtf8("拾取对象坐标查询失败")
                    : QString("Failed to query picked object coordinates"));
                return;
            }
        }

        //同名创建=属性面板更新语义：改字体/字号/对齐/文字后再点"创建"，直接
        //刷新已有标签的文字与样式（位置/锚点不动——位置经拖拽、锚点经拾取）；
        //名字不存在才走新建
        int submitted = 0;
        if (tool)
        {
            const std::vector<QString> existing = tool->getAnnotationLabelNames();
            const QString& firstName = plans.first().name;
            if (std::find(existing.begin(), existing.end(), firstName) != existing.end())
            {
                //同名更新会改写已有标签的文字：内容为空不覆盖（占位文字只用于
                // 新建），维持"请输入标签内容"校验
                if (contentEmpty)
                {
                    setStatusLabel(lang == 0 ? QString::fromUtf8("请输入标签内容")
                        : QString("Enter label content"));
                    return;
                }
                //先查面板记录拿锚点供 {{字段}} 解析（{{结果数值}} 随更新重取当前帧值）
                int updDi = -1;
                for (int i = 0; i < _records.count(); ++i)
                {
                    if (_records.at(i).name == firstName) { updDi = i; break; }
                }
                tool->setAnnotationLabelText(firstName, updDi >= 0
                    ? resolveFields(text, _records.at(updDi).typeIndex, _records.at(updDi).anchorId)
                    : text);
                tool->updateAnnotationLabelStyle(firstName, style);

                //面板记录同步（内容/颜色）并刷新列表行
                if (updDi >= 0)
                {
                    _records[updDi].content = _contentEdit->toPlainText();
                    _records[updDi].color = _nameColorSwatch->getColor();
                    if (!_records[updDi].color.isValid())
                        _records[updDi].color = QColor(0, 0, 0);
                    _records[updDi].pending = false;	//渲染层已有同名标签即已定义（含外部创建场景）
                    for (int r = 0; r < _table->rowCount(); ++r)
                    {
                        QTableWidgetItem* nameIt = _table->item(r, 1);
                        if (nameIt && nameIt->data(Qt::UserRole).toInt() == _records.at(updDi).id)
                        {
                            _table->setSortingEnabled(false);
                            renderRow(r);
                            _table->setSortingEnabled(true);
                            _table->horizontalHeader()->setSortIndicatorShown(false);
                            break;
                        }
                    }
                }

                consumePicksAfterApply();
                setStatusLabel(lang == 0 ? QString::fromUtf8("已更新标签 [%1] 的文字与样式").arg(firstName)
                    : QString("Updated text and style of label [%1]").arg(firstName));
                return;
            }
            for (const auto& p : plans)
            {
                //窗口标签落点即锚点分数位（不加场景偏移、无引线）；实体/坐标标签
                //浮于锚点上方（sceneLabelOffset）并以锚点为端点出引线+锚点圆。
                //文字先过 {{字段}} 解析（{{结果数值}}=实体+节点锚当前帧值，非占位原样）
                const QString resolved = resolveFields(text, method == 0 ? objType : -1, p.anchorId);
                tool->createAnnotationLabelAt(p.name, resolved,
                    p.leader ? p.anchor + sceneLabelOffset() : p.anchor,
                    p.leader,
                    p.leader ? p.anchor : QVector3D(),
                    style);
                ++submitted;
            }

            //窗口标签出屏钳制（clampWindowLabelIntoView：与"保存修改"重定位共用；
            //任意水平/垂直百分比下文字+框+背景完整可见）
            if (method == 1)
                clampWindowLabelIntoView(tool, plans.first().name);
        }

        //记录与列表行（与渲染层标签一一对应；anchorId 供 {{字段}} 换帧重取；
        //upsert：同名"新建"占位条目转正，否则新增行）
        for (const auto& p : plans)
            upsertRecordRow(p.name, p.anchorId, content);

        applyManagerFilter();
        refreshEmptyState();
        syncManagerState();

        //先消费拾取集（即时保存=清高亮保持拾取激活续建；否则退出拾取态），随后
        //再写结果——顺序不能反（退出拾取会按拾取态清状态行）
        consumePicksAfterApply();

        if (tool == nullptr)
        {
            setStatusLabel(lang == 0
                ? QString::fromUtf8("标签参数已保存（视口工具未就绪）")
                : QString("Label saved (viewport tool unavailable)"));
        }
        else
        {
            //窗口/坐标/实体同为程序化直建，统一"已创建 N 个"
            setStatusLabel(lang == 0
                ? QString::fromUtf8("已创建 %1 个标签").arg(submitted)
                : QString("Created %1 label(s)").arg(submitted));
        }
        //新签创建即按当前视点做一次遮挡评估（自动隐藏勾选时被挡标签即刻隐藏）
        updateAutoHideVisibility();
        //新签已选为当前编辑对象，树"标签"分支高亮补发（upsert 内树重建丢选中）
        notifyEditingRecordChanged();
    }

    void mPostTagPanel::slot_cancelEditClicked()
    {
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        const int di = selectedRecordIndex();
        if (di < 0)
        {
            //无选中：表单清回空态
            _nameEdit->clear();
            _contentEdit->clear();
            setStatusLabel(lang == 0 ? QString::fromUtf8("已取消编辑")
                : QString("Edit cancelled"));
            return;
        }
        formFromRecord(_records.at(di));
        setStatusLabel(lang == 0
            ? QString::fromUtf8("已取消编辑，回退到标签 [%1] 的已存值").arg(_records.at(di).name)
            : QString("Edit cancelled, reverted to saved values of [%1]").arg(_records.at(di).name));
    }

    void mPostTagPanel::slot_applyEditClicked()
    {
        //保存修改（2026-11-13 用户需求；2026-11-25 目标改勾选驱动）：恰勾 1 个
        //标签时把面板编辑应用到该标签——文字+文字框+背景：setAnnotationLabelText
        //刷文字（含 {{字段}} 重解析）、updateAnnotationLabelStyle 刷样式
        //（currentLabelStyle 与创建同口径）；附着方式参数响应（2026-11-13 用户
        //需求：屏幕标签要响应附着方式的编辑）：窗口=按九宫格+水平/垂直%重定位
        //（文字+框+背景整体移动，窗口标签无引线，旧引线解绑）；坐标=仅改绑引线
        //锚点（文字位置不动）；实体=有新拾取时改绑锚点（换帧跟随与 {{对象字段}}
        //解析换到新对象），无拾取不动。按记录名寻址（名称编辑框改动不参与，
        //改名经创建分支同名更新）。
        //未勾选=创建分支：转 slot_createButton 按当前输入在视口创建新标签
        //（2026-11-13 用户反馈：此前仅提示"先选标签"导致屏幕不出现文字+框+背景）
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        //拾取新建（2026-11-26 用户需求）：只要已拾取对象（实体附着），点"保存修改"
        //一律为拾取对象新建标签，与列表勾选与否无关——勾选的标签照常保存表单
        //修改：恰勾 1 个=保存全部修改，但不再把拾取对象改绑到该标签；多勾=标签
        //内容批量。未拾取时各勾选态行为不变（见下）
        const int applyMethod = _methodChoice ? _methodChoice->currentIndex() : 0;
        const bool createForPicks = (applyMethod == 0) && !_pickedIds.isEmpty();

        //目标解析（2026-11-25 勾选驱动）：恰勾 1 个=当前编辑对象（标签定义/
        //高级设置全部操作作用其上，规则1）；未勾选不对既有标签起作用，转创建
        //分支（新建占位转正/手动命名创建不受影响）；多勾=颜色/显示样式/高级
        //设置经批量链作用于全部勾选（规则2），"保存修改"再批量应用标签内容
        //并为拾取对象新建标签（规则2 扩充，2026-11-26）
        const QVector<int> checkedApply = checkedRecordIndexes();
        if (checkedApply.size() > 1)
        {
            //多勾（2026-11-26 用户需求，替代原"仅提示不动作"）：①标签内容批量
            //作用全部勾选标签；②已拾取对象（或窗口/坐标附着）时照常创建新标签
            const int applied = applyContentToCheckedRecords();
            if (applyMethod == 0 && !createForPicks)
            {
                //无创建意图：只反馈批量结果
                setStatusLabel(lang == 0
                    ? (applied > 0
                        ? QString::fromUtf8("已批量应用标签内容到 %1 个标签").arg(applied)
                        : QString::fromUtf8("已勾选多个标签：输入标签内容后点“保存修改”即批量应用到勾选标签；拾取对象后保存将新建标签"))
                    : (applied > 0
                        ? QString("Content applied to %1 labels").arg(applied)
                        : QString("Multiple labels checked: enter content and apply to update all checked labels; pick objects and apply to create new labels")));
                return;
            }
            const int created = createLabelsFromPicks();
            //创建链已写结果提示；确有新建且批量也作用了记录时合并反馈（创建链的
            //失败提示不覆盖）
            if (applied > 0 && created > 0)
            {
                setStatusLabel(lang == 0
                    ? QString::fromUtf8("已批量应用标签内容到 %1 个标签，并新建 %2 个标签").arg(applied).arg(created)
                    : QString("Content applied to %1 labels, created %2 new labels").arg(applied).arg(created));
            }
            return;
        }
        const int di = checkedApply.isEmpty() ? -1 : checkedApply.first();
        if (di < 0)
        {
            //已拾取对象：为拾取对象新建标签——名称框回显的多是已有标签（行选中
            //回填）的名字，直接走创建分支遇同名会变成更新该标签而不新建
            if (createForPicks)
                createLabelsFromPicks();
            else
                slot_createButton();
            return;
        }
        if (_records.at(di).pending)
        {
            //选中占位条目（"新建"预建、渲染层尚无此标签）：按记录名走创建分支
            //落地视口并转正——名称编辑参与（2026-11-21 用户需求：改名同步列表/
            //模型树）：非空且无冲突先改记录名（upsert 按名匹配转正），空/纯空
            //白回退占位名（旧行为）
            if (_nameEdit->text().trimmed().isEmpty())
                _nameEdit->setText(_records.at(di).name);
            else if (!renameRecordTo(di, _nameEdit->text().trimmed()))
                return;
            slot_createButton();
            return;
        }
        if (!_isCurrStateValid)
            rebindContext(_caseId);
        if (!_isCurrStateValid)
        {
            setStatusLabel(lang == 0 ? QString::fromUtf8("视口不可用，无法应用修改")
                : QString("Viewport unavailable, cannot apply changes"));
            return;
        }

        const QString text = _contentEdit->toPlainText();
        if (text.trimmed().isEmpty())
        {
            //内容为空不改写勾选标签的文字（保留原校验）；但已拾取对象时仍为拾取
            //对象新建标签（占位文字"标签内容"由创建链处理，2026-11-26 用户需求）
            if (createForPicks)
            {
                createLabelsFromPicks();
            }
            else
            {
                setStatusLabel(lang == 0 ? QString::fromUtf8("请输入标签内容")
                    : QString("Enter label content"));
            }
            return;
        }

        TagRecord& rec = _records[di];
        //名称编辑参与应用（2026-11-21 用户需求）：非空且异于现名=改名同步
        //（渲染层/记录/列表名称列/模型树，renameRecordTo 单链）；空名视为
        //不改（保留"名称框改动不参与"的空值语义）。改名冲突不再中止整个
        //应用（2026-11-24 用户反馈：冲突提示残留名称框后字号/对齐等编辑
        //全部失灵）——保留原名继续应用文字与样式
        if (!_nameEdit->text().trimmed().isEmpty()
            && _nameEdit->text().trimmed() != rec.name)
        {
            renameRecordTo(di, _nameEdit->text().trimmed());
        }
        QString full = text;
        if (_checkShowName && _checkShowName->isChecked())
            full = rec.name + QStringLiteral("\n") + full;

        if (mxr::InteractionAnnotationLabelTool* tool = annotationLabelTool())
        {
            //附着方式参数先于文字解析应用——实体改绑后 {{对象编号/名称/坐标}} 即取新对象值。
            //放置方式与数据锚解耦（2026-11-13 用户反馈：切窗口/坐标后 {{结果数值}} 变
            //N/A 是错的——数据关联不清除，只改摆放；anchorId 仅供字段解析/换帧取值）
            const int method = _methodChoice ? _methodChoice->currentIndex() : 0;
            if (method == 1)
            {
                //窗口：重定位到新屏幕锚点（解绑旧引线——窗口标签无引线）；
                //数据锚保留（{{结果数值}} 等继续解析），换帧不再 re-bind 引线
                QVector3D winPt;
                if (windowAnchorWorld(winPt))
                {
                    tool->unbindAnnotationLabelAnchor(rec.name);
                    tool->setAnnotationLabelPosition(rec.name, winPt);
                    clampWindowLabelIntoView(tool, rec.name);
                    rec.attachMethod = 1;
                }
            }
            else if (method == 2)
            {
                //坐标：仅改绑引线锚点（文字+框+背景位置不动）；数据锚保留
                tool->bindAnnotationLabelAnchor(rec.name, QVector3D(float(_coordXSpin->value()),
                    float(_coordYSpin->value()), float(_coordZSpin->value())));
                rec.attachMethod = 2;
            }
            else
            {
                //实体：有新拾取=改绑数据锚到新对象（与创建同口径取第一个可
                //查询对象）；无拾取=回绑记录在案的数据锚（2026-11-25 用户需求：
                //实体锚点作为标签数据随记录存储——窗口/坐标回到实体时恢复
                //创建实体标签时的引线+锚点，bindAnnotationLabelAnchor 解绑后
                //再绑立即出线；文字/框/背景位置不动，与坐标改绑同口径；锚点
                //现值经 pickAnchorWorld 取当前帧坐标，查询失败时下一帧
                //slot_frameChanged 对 attachMethod==0 且有数据锚的标签兜底回绑）
                const int objType = _objectChoice ? _objectChoice->currentIndex() : 0;
                bool rebound = false;
                //已拾取对象要用于新建（createForPicks）时不改绑：拾取对象留给本
                //函数末尾的拾取新建链，锚点保持记录在案的数据锚（2026-11-26
                //用户需求：拾取后保存一律新建标签，不再改绑勾选的标签）
                if (!createForPicks)
                {
                    for (int id : _pickedIds)
                    {
                        QVector3D pt;
                        if (pickAnchorWorld(objType, id, pt))
                        {
                            tool->bindAnnotationLabelAnchor(rec.name, pt);
                            rec.anchorId = id;
                            rec.typeIndex = objType;
                            rebound = true;
                            break;
                        }
                    }
                }
                if (!rebound && rec.anchorId >= 0)
                {
                    QVector3D pt;
                    if (pickAnchorWorld(rec.typeIndex, rec.anchorId, pt))
                        tool->bindAnnotationLabelAnchor(rec.name, pt);
                }
                rec.attachMethod = 0;
            }

            tool->setAnnotationLabelText(rec.name,
                resolveFields(full, rec.typeIndex, rec.anchorId));
            tool->updateAnnotationLabelStyle(rec.name, currentLabelStyle());
        }

        //面板记录同步（内容/颜色）并刷新列表行
        rec.content = text;
        rec.color = _nameColorSwatch->getColor();
        if (!rec.color.isValid())
            rec.color = QColor(0, 0, 0);
        storeStyleToRecord(rec);	//控件现值落地记录样式字段（选中切换回显）
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            QTableWidgetItem* nameIt = _table->item(r, 1);
            if (nameIt && nameIt->data(Qt::UserRole).toInt() == rec.id)
            {
                _table->setSortingEnabled(false);
                renderRow(r);
                _table->setSortingEnabled(true);
                _table->horizontalHeader()->setSortIndicatorShown(false);
                break;
            }
        }
        //应用完成即消费拾取集（即时保存=清高亮保持拾取激活；否则退出拾取态清
        //高亮）；拾取对象还要新建时拾取集留给新建链消费。随后再写结果，顺序
        //不能反（退出拾取会按拾取态清状态行）
        if (!createForPicks)
            consumePicksAfterApply();
        const QString appliedText = lang == 0
            ? QString::fromUtf8("已应用修改到标签 [%1]").arg(rec.name)
            : QString("Applied changes to [%1]").arg(rec.name);
        setStatusLabel(appliedText);
        //占位转正走树重建丢选中，补发当前编辑记录广播（高亮与面板恒一致）；
        //2026-11-25 目标=勾选当前，广播应用目标本身而非行选中（行选中仅回填）
        MechCommon::mMechGlobalSignals::getInstance()->tagEditingChangedSig(rec.id);
        if (!createForPicks)
            return;

        //已拾取对象：勾选标签保存完后，照常为拾取对象新建标签（名称框此时是
        //勾选标签自己的名字=已占用，新建链按"新建"规则自动命名；新建链会选中
        //新行并消费拾取集）。rec 是 _records 的引用，新建追加记录会使它失效——
        //新建必须放在 rec 的全部使用之后
        setStatusLabel(QString());
        const int created = createLabelsFromPicks();
        const QString createText = _statusLabel->text();	//新建链的结果/未建提示
        setStatusLabel(created > 0
            ? (lang == 0 ? QString::fromUtf8("%1，并新建 %2 个标签").arg(appliedText).arg(created)
                : QString("%1, created %2 new labels").arg(appliedText).arg(created))
            : (createText.isEmpty() ? appliedText
                : appliedText + (lang == 0 ? QStringLiteral("；") : QStringLiteral("; ")) + createText));
    }

    bool mPostTagPanel::renameRenderLabel(const QString& oldName, const QString& newName)
    {
        //引擎无重命名口：读旧名全量属性→建新→删旧（先建后删，中途失败不丢
        //标签）。位置=label 世界位、锚点存在=有引线（与创建链
        //createAnnotationLabelAt 同参形态）；文字原样复制（含已解析字段值，
        //后续换帧/应用按新名重解析）
        mxr::InteractionAnnotationLabelTool* tool = annotationLabelTool();
        if (tool == nullptr)
            return false;
        const QString text = tool->getAnnotationLabelText(oldName);
        QVector3D pos;
        if (!tool->getAnnotationLabelPosition(oldName, pos))
            return false;	//旧名查无（记录与渲染层失配的防御：中止，保记录原名）
        QVector3D anchor;
        const bool hasAnchor = tool->getAnnotationLabelAnchor(oldName, anchor);
        mxr::AnnotationLabelStyle style;
        const bool hasStyle = tool->getAnnotationLabelStyle(oldName, style);
        const bool screenAnchored = tool->isAnnotationLabelScreenAnchored(oldName);
        tool->createAnnotationLabelAt(newName, text, pos, hasAnchor,
            hasAnchor ? anchor : QVector3D(), hasStyle ? style : mxr::AnnotationLabelStyle());
        if (screenAnchored)
            tool->setAnnotationLabelScreenAnchored(newName, true);
        tool->deleteAnnotationLabel({ oldName });
        return true;
    }

    bool mPostTagPanel::renameRecordTo(int di, const QString& newName)
    {
        if (di < 0 || di >= _records.count())
            return true;
        const QString want = newName.trimmed();
        TagRecord& rec = _records[di];
        if (want.isEmpty() || want == rec.name)
            return true;	//空名=不改（调用方按需回退占位名），同名=无动作

        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        auto nameTakenMsg = [this, lang, &want]()
        {
            setStatusLabel(lang == 0
                ? QString::fromUtf8("名称 [%1] 已被其他标签占用，未改名").arg(want)
                : QString("Name [%1] is already used by another label").arg(want));
        };
        //冲突检查：记录表（含占位条目——upsert 按名匹配转正，重名会错转正）
        for (int i = 0; i < _records.count(); ++i)
        {
            if (i != di && _records.at(i).name == want)
            {
                nameTakenMsg();
                return false;
            }
        }
        if (rec.pending)
        {
            //占位条目渲染层尚无标签：仅记录改名（列表行/树随转正 upsert 刷新；
            //此处先行刷新名称列，未编辑内容直接改名时列表/树也同步）
            rec.name = want;
        }
        else
        {
            //渲染层既有名冲突 + 重命名（工具不可用=改名会造成记录/渲染层失配，中止）
            mxr::InteractionAnnotationLabelTool* tool = annotationLabelTool();
            bool taken = false;
            if (tool)
                for (const QString& n : tool->getAnnotationLabelNames())
                    if (n == want) { taken = true; break; }
            if (taken)
            {
                nameTakenMsg();
                return false;
            }
            if (!tool || !renameRenderLabel(rec.name, want))
            {
                setStatusLabel(lang == 0
                    ? QString::fromUtf8("视口不可用或渲染层重命名失败，未改名")
                    : QString("Viewport unavailable or render rename failed"));
                return false;
            }
            rec.name = want;
        }
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            QTableWidgetItem* nameIt = _table->item(r, 1);
            if (nameIt && nameIt->data(Qt::UserRole).toInt() == rec.id)
            {
                _table->setSortingEnabled(false);
                renderRow(r);
                _table->setSortingEnabled(true);
                _table->horizontalHeader()->setSortIndicatorShown(false);
                break;
            }
        }
        notifyTreeRecordsChanged();
        return true;
    }

    void mPostTagPanel::slot_insertFieldClicked()
    {
        //把 {{当前字段}} 插入标签内容光标处（原型 setRangeText 同款语义）
        QTextCursor cursor = _contentEdit->textCursor();
        const QString token = QString("{{%1}}").arg(_fieldCombo->currentText());
        cursor.insertText(token);
        _contentEdit->setTextCursor(cursor);
        _contentEdit->setFocus();
    }

    void mPostTagPanel::slot_frameChanged(int frame)
    {
        Q_UNUSED(frame)
        //换帧跟随：①实体锚随节点位移移动——重算锚点世界坐标（节点/形心/部件均值
        //链路均叠加当前帧位移），仅重绑引线锚点，标签文字/框/背景位置不动
        //（2026-11-13 用户裁定：只锚点跟随，文字留在原地）；②实体+节点锚且含
        //{{字段}} 的标签重取当前帧值刷新文字（{{结果数值}} 跟随动画）；仅后处理视口生效
        if (!_isCurrPostViewport)
            return;
        mxr::InteractionAnnotationLabelTool* tool = annotationLabelTool();
        if (!tool)
            return;
        for (const TagRecord& rec : _records)
        {
            //①引线锚点跟随：仅实体放置方式（窗口标签无引线；坐标锚为用户固定坐标
            //不随帧动——放置方式与数据锚解耦，由 attachMethod 区分）；数据锚
            //anchorId 与放置无关，仍供②的字段重取
            if (rec.attachMethod == 0 && rec.anchorId >= 0)
            {
                QVector3D newAnchor;
                if (pickAnchorWorld(rec.typeIndex, rec.anchorId, newAnchor))
                {
                    tool->bindAnnotationLabelAnchor(rec.name, newAnchor);
                }
            }
            //②含 {{字段}} 的文字重解析（全局字段随帧/工况变化，任意附着方式都刷新）
            if (!rec.content.contains(QStringLiteral("{{")))
                continue;
            //与创建时同口径：显示名称勾选时文字首行拼标签名
            QString full = rec.content;
            if (_checkShowName && _checkShowName->isChecked())
                full = rec.name + QStringLiteral("\n") + full;
            tool->setAnnotationLabelText(rec.name,
                resolveFields(full, rec.typeIndex, rec.anchorId));
        }
        //③自动隐藏随帧重评（锚点随位移移动后遮挡关系可能翻转）
        updateAutoHideVisibility();
    }

    void mPostTagPanel::updateAutoHideVisibility()
    {
        //自动隐藏（2026-11-24 用户需求）：勾选后实体锚标签随模型遮挡隐现——锚点
        //不可见（渲染层 isWorldPointVisible 单像素深度回读：投影出视口或被模型
        //挡住均判不可见，测量面板 anchorOccluded 同款判据）即隐藏标签，转回可见
        //侧即恢复。最终可见=记录可见位（眼睛列） 且 非(自动隐藏且被挡)；窗口/
        //坐标标签无实体依附不参与判定；未勾选时全部按记录可见位恢复。
        //_labelShownState 去重：与渲染层现态一致的对象不重复提交
        mxr::InteractionAnnotationLabelTool* tool = annotationLabelTool();
        if (!tool || !_isCurrStateValid)
            return;
        const bool autoHide = _checkAutoHide && _checkAutoHide->isChecked();
        std::shared_ptr<mxr::REBUILD_PostRender> postRender;
        if (autoHide && _isCurrPostViewport && _postRend)
            postRender = _postRend->getPostRender();
        bool changed = false;
        for (int di = 0; di < _records.count(); ++di)
        {
            const TagRecord& rec = _records.at(di);
            if (rec.pending)
                continue;
            bool shown = rec.visible;
            if (autoHide && rec.attachMethod == 0 && rec.anchorId >= 0 && postRender)
            {
                QVector3D anchor;
                //锚点查询失败（上下文悬空等）维持记录可见位，不臆判遮挡
                if (pickAnchorWorld(rec.typeIndex, rec.anchorId, anchor)
                    && !postRender->isWorldPointVisible(anchor))
                    shown = false;
            }
            if (_labelShownState.value(rec.id, true) == shown)
                continue;
            _labelShownState.insert(rec.id, shown);
            tool->showOrHideAnnotationLabel({ rec.name }, shown);
            changed = true;
        }
        //有可见态翻转才触发视口重绘（复选框勾/取消勾选不经相机事件，渲染层
        //可见位变更不会自发出帧；相机链路上的重评本就有新帧，标记避免双渲染）
        if (changed && _isCurrPostViewport && _postRend)
            _postRend->updatePaint();
    }

    void mPostTagPanel::slot_attachMethodChanged(int index)
    {
        //条件行显隐（实体=窗口/坐标行隐藏，对象/拾取行仅实体显示）——显隐同步
        //拆至 syncAttachRowsVisibility（表单回填共用）
        syncAttachRowsVisibility();
        //离开实体域同时清掉已选集，切回实体时为干净态
        const bool entity = (index == 0);
        if (!entity)
        {
            _pickedIds.clear();
        }
        //即时保存勾选且切回/仍在实体域：拾取保持激活按新域重武装（连续创建跨
        //附着方式不中断）；否则退出拾取态（窗口/坐标无实体拾取）
        syncPickArming();
        refreshPickEntryText();
        //即时保存勾选时统一调度（附着方式=窗口/坐标的重定位/改绑即刻生效）
        slot_instantEditChanged();
    }

    void mPostTagPanel::slot_attachObjectChanged(int index)
    {
        Q_UNUSED(index)
        //拾取域联动：清空已选；即时保存勾选时拾取保持激活按新对象域重武装
        //(2026-11-24 用户需求：切换节点/单元/部件连续创建不中断)，否则退出拾取态
        _pickedIds.clear();
        syncPickArming();
        refreshPickEntryText();
        //即时保存勾选时统一调度（切换对象类型本身不改锚，但样式/文字同口径刷新）
        slot_instantEditChanged();
    }

    void mPostTagPanel::slot_searchChanged(const QString& text)
    {
        Q_UNUSED(text)
        applyManagerFilter();
        syncManagerState();
        refreshEmptyState();
    }

    void mPostTagPanel::slot_typeFilterChanged(int index)
    {
        Q_UNUSED(index)
        applyManagerFilter();
        syncManagerState();
        refreshEmptyState();
    }

    void mPostTagPanel::slot_selectAllClicked()
    {
        //存在未勾选则全勾，否则全不勾（仅可见行）
        bool anyUnchecked = false;
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            if (_table->isRowHidden(r)) continue;
            if (_table->item(r, 0) && _table->item(r, 0)->checkState() != Qt::Checked)
            {
                anyUnchecked = true;
                break;
            }
        }
        _table->blockSignals(true);
        for (int r = 0; r < _table->rowCount(); ++r)
        {
            if (_table->isRowHidden(r)) continue;
            if (_table->item(r, 0))
                _table->item(r, 0)->setCheckState(anyUnchecked ? Qt::Checked : Qt::Unchecked);
        }
        _table->blockSignals(false);
        for (int r = 0; r < _table->rowCount(); ++r)
            applyCheckedRowBackground(r);
        syncManagerState();
        syncCheckedCurrent();	//恰勾 1 个（可见行仅 1 行场景）=置为当前
    }

    void mPostTagPanel::slot_showSelectedClicked()
    {
        setCheckedRecordsVisible(true);
    }

    void mPostTagPanel::slot_hideSelectedClicked()
    {
        setCheckedRecordsVisible(false);
    }

    void mPostTagPanel::slot_deleteButton()
    {
        //删除勾选记录（含筛选隐藏行；从后往前删防下标漂移）
        std::vector<QString> names;
        for (int r = _table->rowCount() - 1; r >= 0; --r)
        {
            if (!_table->item(r, 0) || _table->item(r, 0)->checkState() != Qt::Checked) continue;
            QTableWidgetItem* nameIt = _table->item(r, 1);
            const int di = nameIt ? dataIndexById(nameIt->data(Qt::UserRole).toInt()) : -1;
            if (di >= 0)
            {
                names.push_back(_records.at(di).name);
                _records.removeAt(di);
            }
            _table->removeRow(r);
        }
        //同步渲染层（视口标签与引线一并删除）
        if (!names.empty())
            if (auto* tool = annotationLabelTool())
                tool->deleteAnnotationLabel(names);
        refreshEmptyState();
        syncManagerState();
        notifyTreeRecordsChanged();
    }

    void mPostTagPanel::slot_newButton()
    {
        //新建（2026-11-13 用户参考图：表尾最右蓝实心钮）——列表新增占位条目：
        //标签_N 递增命名（编号只增不回收；跳过与现存记录重名），选中该行并把
        //名称回填标签定义区"标签名称"；条目 pending 态（名称列"（待定义）"），
        //在标签定义区编辑内容后点"保存修改"按此名在视口创建文字+文字框+背景并转正
        int lang = MAppConfiguration::mAppConfiguration::getInstance()->_language;
        QString name;
        for (;;)
        {
            name = (lang == 0 ? QString::fromUtf8("标签_%1") : QString("Label_%1"))
                .arg(_nextLabelNum);
            bool clash = false;
            for (const TagRecord& r : _records)
            {
                if (r.name == name) { clash = true; break; }
            }
            if (!clash)
                break;
            ++_nextLabelNum;
        }
        ++_nextLabelNum;

        TagRecord rec;
        rec.id = _nextId++;
        rec.name = name;
        rec.typeIndex = _objectChoice ? _objectChoice->currentIndex() : 0;
        rec.anchorId = -1;
        rec.color = _nameColorSwatch->getColor();
        if (!rec.color.isValid())
            rec.color = QColor(0, 0, 0);
        rec.visible = true;
        rec.pending = true;
        rec.attachMethod = _methodChoice ? _methodChoice->currentIndex() : 0;
        storeStyleToRecord(rec);	//占位条目带当前控件样式（转正/选中回显一致）
        _records.append(rec);
        appendRecordRow(rec);
        //新建条目单勾置当前（2026-11-25 勾选驱动：恰勾 1 个=当前编辑记录，
        //后续编辑经"保存修改"/即时保存链落地转正；清其余勾选防多勾态吞掉
        //单标签创建链）
        soleCheckRecord(rec.id);

        applyManagerFilter();
        refreshEmptyState();
        syncManagerState();
        notifyTreeRecordsChanged();

        //名称回填标签定义区（图：标签名称输入框=新建条目名）
        _nameEdit->setText(name);
    }

    void mPostTagPanel::slot_itemChanged(QTableWidgetItem* item)
    {
        //复选列变化：同步整行高亮与计数，并按勾选驱动当前（恰勾 1 个=置为
        //当前：选行回填表单+树高亮，2026-11-25 用户需求规则1）
        if (item->column() != 0) return;
        applyCheckedRowBackground(item->row());
        syncManagerState();
        syncCheckedCurrent();
    }

    void mPostTagPanel::slot_showColorPopup(int row)
    {
        //按行记录取色（模态 QColorDialog）：_colorRecordId=-1 表示名称行色块
        QTableWidgetItem* nameIt = _table->item(row, 1);
        _colorRecordId = nameIt ? nameIt->data(Qt::UserRole).toInt() : -1;
        const int di = _colorRecordId >= 0 ? dataIndexById(_colorRecordId) : -1;
        const QColor current = di >= 0 ? _records.at(di).color
            : _nameColorSwatch->getColor();
        const QColor color = QColorDialog::getColor(current, this, QString("选择颜色"));
        if (!color.isValid())
            return;
        if (_colorRecordId >= 0 && di >= 0)
        {
            _records[di].color = color;
            for (int r = 0; r < _table->rowCount(); ++r)
            {
                QTableWidgetItem* rowNameIt = _table->item(r, 1);
                if (rowNameIt && rowNameIt->data(Qt::UserRole).toInt() == _colorRecordId)
                {
                    _table->setSortingEnabled(false);
                    renderRow(r);
                    _table->setSortingEnabled(true);
                    break;
                }
            }
            //同步渲染层文字颜色（读改写整包，GUI 面板同款用法）
            if (auto* tool = annotationLabelTool())
            {
                mxr::AnnotationLabelStyle style;
                if (tool->getAnnotationLabelStyle(_records.at(di).name, style))
                {
                    style.textColor = { float(color.red()), float(color.green()), float(color.blue()) };
                    tool->updateAnnotationLabelStyle(_records.at(di).name, style);
                }
            }
        }
        else
        {
            //标签名称行色块
            _nameColorSwatch->setColor(color);
            slot_instantEditChanged();	//即时保存勾选时颜色编辑即时生效
            applyColorToCheckedRecords(color);	//批量（2026-11-25 用户需求）：勾选标签一并换色
        }
    }

    void mPostTagPanel::slot_nameColorClicked()
    {
        //名称行色块取色（_colorRecordId=-1 表示名称色块）
        slot_showColorPopup(-1);
    }

    void mPostTagPanel::slot_borderEnabledChanged(int state)
    {
        //显示边框勾选 → 边框样式下拉可用（L6 复选联动：取消勾选禁用关联控件保留数据）
        _borderCombo->setEnabled(state == Qt::Checked);
    }
}
