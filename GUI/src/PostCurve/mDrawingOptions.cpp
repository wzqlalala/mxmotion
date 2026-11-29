#include "mDrawingOptions.h"
#include "CurveWidgets/mCurveEditorWidgets.h"   //attachColorPick（库色块取色统一接线）

#include "CurveCore/CurveDefine.h"
#include "mDlgGeometry.h"
#include "ThemeManager.h"   //自样式弹窗豁免标记（kSelfStyledProp）

#include <QSizeGrip>
#include <QToolButton>

namespace PostCurve
{
    mDrawingOptions::mDrawingOptions(QWidget* parent)
        //白卡弹窗族窗体（对齐 mApplyStyleDlg/mLayerManageDlg）：Qt::Window+无边框，
        //标题带自绘（20261125 拍板：去标题带下横线、四周留白 20/20/20/10），
        //拖动/缩放见本类 mouse*/resizeEvent
        : QDialog(parent, Qt::Window | Qt::FramelessWindowHint)
    {
        //自样式弹窗：豁免 ThemeManager 整窗重发，保留自带设计稿 QSS。缺此标记时
        //Show 懒补发/切档整窗补发的 applyDialogTheme 会整表替换本弹窗样式表，
        //左列表回落全局 QListWidget 规则现出四边框（只留右边框丢失）、保存钮褪成通用白钮
        setProperty(MechMainWindow::ThemeManager::kSelfStyledProp, true);
        InitUI();
        InitConnct();
    }

    mDrawingOptions::~mDrawingOptions()
    {
    }

    const DrawingOptionsStr& mDrawingOptions::getDrawOption()
    {
        //实时取当前界面状态：弹窗为非模态（mOpenCurveDlg::slot_drawOptions 用 show
        //打开），用户改完控件可能不点"保存"直接回主对话框建曲线；此时读到的选项
        //必须反映已改的值，否则绘图选项设置的字体/对齐等不生效
        syncDrawOptionFromUi();
        return drawoption;
    }

    int mDrawingOptions::headerAlignIndex() const
    {
        return headerAlignCombo ? headerAlignCombo->currentIndex() : 1;
    }

    int mDrawingOptions::footerAlignIndex() const
    {
        return footerAlignCombo ? footerAlignCombo->currentIndex() : 1;
    }

    void mDrawingOptions::setCoordinateAxisTitle(CoordinateAxisTitle t)
    {
        title = t;

        drawoption.xTitle = spliceTitle(xSelected);
        drawoption.yTitle = spliceTitle(ySelected);
    }

    void mDrawingOptions::InitUI()
    {
        setWindowTitle("绘图选项");
        resize(640, 400);
        DlgGeom::bind(this, "DrawingOptions");   //记住大小/位置：恢复上次值，隐藏时自动保存

        //白色背景 + 白卡家族细边框（无边框窗没有系统描边，1px #D9DCE0 保证弹窗
        //轮廓可辨识；须用 objectName 选择器——本类在 PostCurve 命名空间内，QSS
        //裸类名按 metaObject className 匹配不上，规则整体失效。内容区在
        //QStackedWidget 里，需显式刷白盖过全局 qss 的 QStackedWidget#F0F3F6 底色）
        setObjectName("drawingOptionsDlg");
        setAttribute(Qt::WA_StyledBackground, true);
        setStyleSheet(R"(
        QWidget#drawingOptionsDlg{
            background-color:#FFFFFF;
            border:1px solid #D9DCE0;
        }
        QDialog{
            background-color:#FFFFFF;
        }
        QStackedWidget{
            background-color:#FFFFFF;
        }
        QListWidget{
            background-color:#FFFFFF;
            border:none;
            border-right:1px solid #dbe5ee;
        }
        QComboBox{
            background-color:#FFFFFF;
        }
        QPushButton#btnSave{
            background-color:#1385F6;
            color:#FFFFFF;
            border:none;
            border-radius:4px;
            padding:0px;
        }
        QPushButton#btnSave:hover{
            background-color:#3D9EF8;
        }
        QPushButton#btnSave:pressed{
            background-color:#0F6ACB;
        }
    )");

        //白卡家族标题带（对齐 mLayerManageDlg/mTemplateCurveDlg，20261125 拍板）：
        //M 徽标 14×16 + 13px/600 标题 + 右侧 close3x 关闭钮，四周留白 20/20/20/10，
        //无下分隔线（替换原 mFramelessDialog 窗口头档的"图标下方横线"）
        //"mWindowTitleBar" 为 ui-spec §2 约定名：ThemeManager 整树补发按此名跳过
        //标题带及其直接子件（logo/标题/✗ 的 QSS 不被运行时抹除；本框另挂
        //kSelfStyledProp 整窗豁免，双保险）
        _titleBar = new QWidget(this);
        _titleBar->setObjectName("mWindowTitleBar");
        _titleBar->setFixedHeight(52);
        _titleBar->setStyleSheet("background:#FFFFFF;");
        QHBoxLayout* titleLayout = new QHBoxLayout(_titleBar);
        titleLayout->setContentsMargins(20, 20, 20, 10);
        titleLayout->setSpacing(3);
        QLabel* logoLabel = new QLabel(_titleBar);
        logoLabel->setPixmap(QPixmap(":/mMainWidgets/Icon/logo.png")
            .scaled(14, 16, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        QLabel* titleLabel = new QLabel(QStringLiteral("绘图选项"), _titleBar);
        titleLabel->setStyleSheet(
            "QLabel{color:#333333; font-size:13px; font-weight:600; background:transparent;}");
        QToolButton* closeBtn = new QToolButton(_titleBar);
        closeBtn->setIcon(QIcon(QStringLiteral(":/mMainWidgets/Icon/close3x.png")));
        closeBtn->setIconSize(QSize(24, 24));
        closeBtn->setToolTip(QStringLiteral("关闭"));
        closeBtn->setStyleSheet(R"(
            QToolButton{ background:transparent; border:none; }
            QToolButton:hover{ background:#EFF1F2; border-radius:2px; }
        )");
        //✕ 语义同"取消"：不保存直接收窗（reject 会隐藏并置拒绝结果）
        connect(closeBtn, &QToolButton::clicked, this, &QDialog::reject);
        titleLayout->addWidget(logoLabel);
        titleLayout->addWidget(titleLabel, 1);
        titleLayout->addWidget(closeBtn);

        QListWidget* listWidget = new QListWidget(this);
        listWidget->addItems({ "页眉", "页脚", "横轴", "纵轴", "曲线选项" });
        listWidget->setFixedWidth(120);

        QStackedWidget* stackedWidget = new QStackedWidget(this);

        // 1. 创建页眉页面
        QWidget* headerPage = new QWidget(this);
        QVBoxLayout* headerLayout = new QVBoxLayout(headerPage);
        headerCheck = new QCheckBox("显示页眉:", headerPage);
        headerCheck->setChecked(true);
        headerLayout->addWidget(headerCheck);
        headerFontLabel = new QLabel("字体设置");
        headerAlignLabel = new QLabel("对齐方式");
        QFormLayout* headerForm = new QFormLayout();
        headerForm->setVerticalSpacing(10);

        QHBoxLayout* headerFontRow = new QHBoxLayout();
        headerFontBtn = new QPushButton(" 默认");
        headerFontBtn->setStyleSheet("text-align: left;");
        headerFontRow->addWidget(headerFontBtn);

        headerAlignCombo = new QComboBox(headerPage); headerAlignCombo->addItems({ "左对齐", "居中", "右对齐" });
        headerAlignCombo->setCurrentIndex(1);
        headerForm->addRow(headerFontLabel, headerFontRow);
        headerForm->addRow(headerAlignLabel, headerAlignCombo);
        headerLayout->addLayout(headerForm);
        headerLayout->addStretch();
        stackedWidget->addWidget(headerPage);

        // 2. 创建页脚页面
        QWidget* footerPage = new QWidget(this);
        QVBoxLayout* footerLayout = new QVBoxLayout(footerPage);
        footerCheck = new QCheckBox("显示页脚:", footerPage);
        footerCheck->setChecked(false);
        footerLayout->addWidget(footerCheck);
        footerFontLabel = new QLabel("字体设置");
        footerAlignLabel = new QLabel("对齐方式");
        QFormLayout* footerForm = new QFormLayout();
        footerForm->setVerticalSpacing(10);
        QHBoxLayout* footerFontRow = new QHBoxLayout();
        footerFontBtn = new QPushButton(" 默认");
        footerFontBtn->setStyleSheet("text-align: left;");
        footerFontRow->addWidget(footerFontBtn);

        footerAlignCombo = new QComboBox(footerPage); footerAlignCombo->addItems({ "左对齐", "居中", "右对齐" });
        footerAlignCombo->setCurrentIndex(1);
        footerForm->addRow(footerFontLabel, footerFontRow);
        footerForm->addRow(footerAlignLabel, footerAlignCombo);
        footerLayout->addLayout(footerForm);
        footerLayout->addStretch();
        stackedWidget->addWidget(footerPage);

        //不勾选会禁用
        footerFontLabel->setEnabled(false);
        footerAlignLabel->setEnabled(false);
        footerFontBtn->setEnabled(false);
        footerAlignCombo->setEnabled(false);

        // 3. 创建横轴页面
        QWidget* xPage = new QWidget(this);
        QVBoxLayout* xLayout = new QVBoxLayout(xPage);
        QFormLayout* xForm = new QFormLayout();
        xForm->setVerticalSpacing(10);

        xTitleCombo = new MechMainWindow::mMultiSelectComboBox(xPage);
        xTitleCombo->addItems({ "X File Path","X File Name","X Subcase","X Type","X Request","X Component","Y File Path","Y File Name","Y Subcase","Y Type","Y Request","Y Component" });
        xTitleCombo->setBaseStr("X");
        xTitleCombo->setCheckedItems({ "X Type" });
        QHBoxLayout* xFontRow = new QHBoxLayout();
        xFontBtn = new QPushButton(" 默认");
        xFontBtn->setStyleSheet("text-align: left;");
        xFontRow->addWidget(xFontBtn);
        xScaleCombo = new QComboBox(xPage); xScaleCombo->addItems({ "Linear", "Logarithmic", "dB20", "dB10" });
        xWeightCombo = new QComboBox(xPage); xWeightCombo->addItems({ "无", "A", "B", "C", "U" });
        xForm->addRow("标题设置", xTitleCombo);
        xForm->addRow("字体设置", xFontRow);
        xForm->addRow("刻度类型", xScaleCombo);
        xForm->addRow("加    权", xWeightCombo);
        xLayout->addLayout(xForm); xLayout->addStretch();
        stackedWidget->addWidget(xPage);

        // 4. 创建纵轴页面
        QWidget* yPage = new QWidget(this);
        QVBoxLayout* yLayout = new QVBoxLayout(yPage);
        QFormLayout* yForm = new QFormLayout();
        yForm->setVerticalSpacing(10);
        yTitleCombo = new MechMainWindow::mMultiSelectComboBox(yPage);
        yTitleCombo->addItems({ "X File Path","X File Name","X Subcase","X Type","X Request","X Component","Y File Path","Y File Name","Y Subcase","Y Type","Y Request","Y Component" });
        yTitleCombo->setBaseStr("Y");
        yTitleCombo->setCheckedItems({ "Y Type" });
        QHBoxLayout* yFontRow = new QHBoxLayout();
        yFontBtn = new QPushButton(" 默认");
        yFontBtn->setStyleSheet("text-align: left;");
        yFontRow->addWidget(yFontBtn);
        yScaleCombo = new QComboBox(yPage); yScaleCombo->addItems({ "Linear", "Logarithmic", "dB20", "dB10" });
        yWeightCombo = new QComboBox(yPage); yWeightCombo->addItems({ "无", "A", "B", "C", "U" });
        yForm->addRow("标题设置", yTitleCombo);
        yForm->addRow("字体设置", yFontRow);
        yForm->addRow("刻度类型", yScaleCombo);
        yForm->addRow("加    权", yWeightCombo);
        yLayout->addLayout(yForm); yLayout->addStretch();
        stackedWidget->addWidget(yPage);

        // 5. 创建曲线选项页面
        QWidget* curvePage = new QWidget(this);
        QVBoxLayout* curveLayout = new QVBoxLayout(curvePage);
        QFormLayout* curveForm = new QFormLayout();
        curveForm->setVerticalSpacing(10);
        colorSchemeCombo = new QComboBox(curvePage); colorSchemeCombo->addItems({ "默认", "全部统一颜色" });
        lineColorBtn = new MxFunctions::mColorButton(QColor(230, 170, 170), curvePage);
        lineColorBtn->setFixedSize(MxFunctions::UiMetrics::controlHeight(), MxFunctions::UiMetrics::controlHeight());
        attachColorPick(lineColorBtn, {});
        lineStyleSchemeCombo = new QComboBox(curvePage); lineStyleSchemeCombo->addItems({ "默认", "全部统一线型" });
        lineStyleCombo = new QComboBox(curvePage);
        lineStyleCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/实线.svg"), "");
        lineStyleCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/虚线.svg"), "");
        lineStyleCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/点划线1.svg"), "");
        lineStyleCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/点划线2.svg"), "");

        lineWidthSchemeCombo = new QComboBox(curvePage);
        lineWidthSchemeCombo->addItems({ "默认", "全部统一线宽" });
        lineWidthCombo = new QComboBox(curvePage);
        lineWidthCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/1px.svg"), "");
        lineWidthCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/2px.svg"), "");
        lineWidthCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/3px.svg"), "");
        lineWidthCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/4px.svg"), "");

        symbolSchemeCombo = new QComboBox(curvePage);
        symbolSchemeCombo->addItems({ "默认", "全部统一符号" });
        symbolCombo = new QComboBox(curvePage);
        //索引即模型符号样式值（0无 1圆 2方 3菱 4三角 5十字 6倒三角 7星(五角星)
        //8交叉 9点），与属性编辑器/曲线属性页下拉一致；米字 Star1 仅库内保留
        symbolCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/标识无.svg"), "");
        symbolCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/添加.svg"), "");
        symbolCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/方.svg"), "");
        symbolCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/菱形.svg"), "");
        symbolCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/三角.svg"), "");
        symbolCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/十字.svg"), "");
        symbolCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/倒三角.svg"), "");
        symbolCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/星形.svg"), "");
        symbolCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/交叉.svg"), "");
        symbolCombo->addItem(QIcon(":/mMainWidgets/Icon/NVH/圆点.svg"), "");

        symbolColorBtn = new MxFunctions::mColorButton(QColor(230, 170, 170), curvePage);
        symbolColorBtn->setFixedSize(MxFunctions::UiMetrics::controlHeight(), MxFunctions::UiMetrics::controlHeight());
        attachColorPick(symbolColorBtn, {});
        lineColorLabel = new QLabel("线条颜色");
        lineStyleLabel = new QLabel("线型");
        lineWidthLabel = new QLabel("线宽");
        symbolLabel = new QLabel("符号");
        symbolColorLabel = new QLabel("符号颜色");

        curveForm->addRow("线条颜色方案", colorSchemeCombo);
        curveForm->addRow(lineColorLabel, lineColorBtn);
        curveForm->addRow("线型方案", lineStyleSchemeCombo);
        curveForm->addRow(lineStyleLabel, lineStyleCombo);
        curveForm->addRow("线宽方案", lineWidthSchemeCombo);
        curveForm->addRow(lineWidthLabel, lineWidthCombo);
        curveForm->addRow("符号方案", symbolSchemeCombo);
        curveForm->addRow(symbolLabel, symbolCombo);
        curveForm->addRow(symbolColorLabel, symbolColorBtn);
        curveLayout->addLayout(curveForm); curveLayout->addStretch();
        stackedWidget->addWidget(curvePage);
        //默认状态需要禁用
        lineColorLabel->setEnabled(false);
        lineStyleLabel->setEnabled(false);
        lineWidthLabel->setEnabled(false);
        symbolLabel->setEnabled(false);
        symbolColorLabel->setEnabled(false);
        lineColorBtn->setEnabled(false);
        lineStyleCombo->setEnabled(false);
        lineWidthCombo->setEnabled(false);
        symbolCombo->setEnabled(false);
        symbolColorBtn->setEnabled(false);

        // 总布局
        QHBoxLayout* mainLayout = new QHBoxLayout();
        mainLayout->addWidget(listWidget);
        mainLayout->addWidget(stackedWidget, 1);

        QPushButton* saveBtn = new QPushButton("保存", this);
        QPushButton* cancelBtn = new QPushButton("取消", this);
        saveBtn->setObjectName("btnSave");   //蓝色主按钮样式见本弹窗样式表（同主弹窗"绘图"钮）
        saveBtn->setFixedSize(44, 26);
        cancelBtn->setFixedSize(44, 26);
        QHBoxLayout* btnLayout = new QHBoxLayout();
        btnLayout->addStretch();                // 弹簧，把按钮推到最右边
        btnLayout->addWidget(cancelBtn);
        btnLayout->addWidget(saveBtn);
        btnLayout->setSpacing(10);

        // 总布局装进内容容器，与标题带一起交给窗外层布局
        QWidget* content = new QWidget(this);
        QVBoxLayout* topLayout = new QVBoxLayout(content);
        //左/上 12 贴近旧默认留白；右/下 16 给 QSizeGrip 缩放手柄留位（不盖保存钮）
        topLayout->setContentsMargins(12, 12, 16, 16);
        topLayout->addLayout(mainLayout);
        topLayout->addLayout(btnLayout);

        //窗外层：1px 内衬留给窗口描边（QWidget#drawingOptionsDlg border），
        //标题带在上、内容容器在下（家族形态，对齐 mApplyStyleDlg/mLayerManageDlg）
        QVBoxLayout* outer = new QVBoxLayout(this);
        outer->setContentsMargins(1, 1, 1, 1);
        outer->setSpacing(0);
        outer->addWidget(_titleBar);
        outer->addWidget(content, 1);

        //右下角缩放手柄：不占布局行——单独成行会把按钮行抬高，改为覆盖子件贴角，
        //resizeEvent 跟随（对齐 mApplyStyleDlg）
        _grip = new QSizeGrip(this);
        _grip->setFixedSize(_grip->sizeHint());

        listWidget->setCurrentRow(0);

        //字体成员预设为各"默认"字体（否则为默认构造的 QFont，约 9pt 常规体，
        //经 syncDrawOptionFromUi 建图后会渲染成小字号）：既作 sync 的兜底值，
        //也作字体对话框的预选值；用户选过则被覆盖
        headerFont = headerDefaultFont();
        footerFont = footerDefaultFont();
        xFont = axisTitleDefaultFont();
        yFont = axisTitleDefaultFont();

        syncDrawOptionFromUi();

        QTimer::singleShot(0, this, [this]() {
            const auto combos = this->findChildren<QComboBox*>();
            for (QComboBox* combo : combos) {
                QListView* view = qobject_cast<QListView*>(combo->view());
                if (view) {
                    view->setUniformItemSizes(true);
                    view->setGridSize(QSize(24, 24));
                }
                //选择框不参与焦点链：聚焦中的选择框会把弹层"选中项"的灰底绘制成
                //本体当前项底色（实测选中后底 #F0F3F6 而文字仍深色、失焦即恢复
                //白底，故灰色=选中+聚焦共同触发），NoFocus 后该路径永不触发，
                //本体恒为白底；弹层各行底色保持全局 qss 原状。本弹窗全鼠标操作，
                //无 :focus 形态诉求（标题设置多选下拉为自定义控件，保持原状不参与）
                if (!qobject_cast<MechMainWindow::mMultiSelectComboBox*>(combo))
                    combo->setFocusPolicy(Qt::NoFocus);
            }
            });

        // 5. 连接信号
        connect(saveBtn, &QPushButton::clicked, this, &mDrawingOptions::onSaveClicked);
        connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
        connect(listWidget, &QListWidget::currentRowChanged, stackedWidget, &QStackedWidget::setCurrentIndex);

        connect(headerFontBtn, &QPushButton::clicked, this, &mDrawingOptions::openFontDlg);
        connect(footerFontBtn, &QPushButton::clicked, this, &mDrawingOptions::openFontDlg);
        connect(xFontBtn, &QPushButton::clicked, this, &mDrawingOptions::openFontDlg);
        connect(yFontBtn, &QPushButton::clicked, this, &mDrawingOptions::openFontDlg);
    }

    void mDrawingOptions::InitConnct()
    {
        connect(headerCheck, &QAbstractButton::toggled, this, [this](bool check) {
            if (check)
            {
                headerFontLabel->setEnabled(true);
                headerAlignLabel->setEnabled(true);
                headerFontBtn->setEnabled(true);
                headerAlignCombo->setEnabled(true);
            }
            else {
                headerFontLabel->setEnabled(false);
                headerAlignLabel->setEnabled(false);
                headerFontBtn->setEnabled(false);
                headerAlignCombo->setEnabled(false);
            }});
        connect(footerCheck, &QAbstractButton::toggled, this, [this](bool check) {
            if (check)
            {
                footerFontLabel->setEnabled(true);
                footerAlignLabel->setEnabled(true);
                footerFontBtn->setEnabled(true);
                footerAlignCombo->setEnabled(true);
            }
            else {
                footerFontLabel->setEnabled(false);
                footerAlignLabel->setEnabled(false);
                footerFontBtn->setEnabled(false);
                footerAlignCombo->setEnabled(false);
            }});
        connect(colorSchemeCombo, &QComboBox::currentTextChanged, this, [this](QString text) {
            if (text == "默认")
            {
                lineColorLabel->setEnabled(false);
                lineColorBtn->setEnabled(false);
                lineColorBtn->setColor(QColor(230, 170, 170));
            }
            else {
                lineColorLabel->setEnabled(true);
                lineColorBtn->setEnabled(true);
                lineColorBtn->setColor(QColor(255, 100, 100));
            }});
        connect(lineStyleSchemeCombo, &QComboBox::currentTextChanged, this, [this](QString text) {
            if (text == "默认") {
                lineStyleLabel->setEnabled(false);
                lineStyleCombo->setEnabled(false);
            }
            else {
                lineStyleLabel->setEnabled(true);
                lineStyleCombo->setEnabled(true);
            }});
        connect(lineWidthSchemeCombo, &QComboBox::currentTextChanged, this, [this](QString text) {
            if (text == "默认") {
                lineWidthCombo->setEnabled(false);
                lineWidthLabel->setEnabled(false);
            }
            else {
                lineWidthCombo->setEnabled(true);
                lineWidthLabel->setEnabled(true);
            }});
        connect(symbolSchemeCombo, &QComboBox::currentTextChanged, this, [this](QString text) {
            if (text == "默认") {
                symbolLabel->setEnabled(false);
                symbolColorLabel->setEnabled(false);
                symbolCombo->setEnabled(false);
                symbolColorBtn->setEnabled(false);
                symbolColorBtn->setColor(QColor(230, 170, 170));
            }
            else {
                symbolLabel->setEnabled(true);
                symbolColorLabel->setEnabled(true);
                symbolCombo->setEnabled(true);
                symbolColorBtn->setEnabled(true);
                symbolColorBtn->setColor(QColor(255, 100, 100));
            }});
    }

    void mDrawingOptions::openFontDlg() {
        // 1. 获取当前点击的按钮
        QPushButton* btn = qobject_cast<QPushButton*>(sender());
        if (!btn) return;

        // 2. 判断是哪个页面的按钮，取出对应的 QFont 成员变量
        QFont* targetFont = nullptr;
        if (btn == headerFontBtn)      targetFont = &headerFont;
        else if (btn == footerFontBtn) targetFont = &footerFont;
        else if (btn == xFontBtn)      targetFont = &xFont;
        else if (btn == yFontBtn)      targetFont = &yFont;
        if (!targetFont) return;

        // 3. 弹出字体选择框
        bool ok;
        QFont font = QFontDialog::getFont(&ok, *targetFont, this, "选择字体");

        if (ok) {
            // 更新保存的字体对象
            *targetFont = font;

            // 处理字号
            int size = font.pointSize();
            if (size <= 0) size = font.pixelSize();

            // 更新按钮文字
            btn->setText(font.family());
            btn->setFont(*targetFont);
        }
    }

    QString mDrawingOptions::spliceTitle(QList<int>& list)
    {
        QStringList parts;
        for (auto i : list)
        {
            QString t;
            switch (i)
            {
            case 0:
                t = title.xFilePath; break;
            case 1:
                t = title.xFileName; break;
            case 2:
                t = title.xSubcase; break;
            case 3:
                t = title.xType; break;
            case 4:
                t = title.xRequest; break;
            case 5:
                t = title.xComponent; break;
            case 6:
                t = title.yFilePath; break;
            case 7:
                t = title.yFileName; break;
            case 8:
                t = title.ySubcase; break;
            case 9:
                t = title.yType; break;
            case 10:
                t = title.yRequest; break;
            case 11:
                t = title.yComponent; break;
            default:
                break;
            }
            if (!t.isEmpty())
                parts << t;
        }
        return parts.join("-");
    }

    void mDrawingOptions::onSaveClicked()
    {
        syncDrawOptionFromUi();
        accept();
    }

    void mDrawingOptions::syncDrawOptionFromUi()
    {
        drawoption.header = headerCheck->isChecked();
        //按钮为"默认"时用预写默认字体（CurveDefine 同源，属性页回显基准一致）；
        //用户选过则用所选字体。按钮初始文本含前导空格（" 默认"），须去空白后比较
        drawoption.headerFont = (headerFontBtn->text().trimmed() == QStringLiteral("默认"))
            ? headerDefaultFont() : headerFont;


        drawoption.headerAlign = headerAlignCombo->currentText();

        drawoption.footer = footerCheck->isChecked();
        drawoption.footerFont = (footerFontBtn->text().trimmed() == QStringLiteral("默认"))
            ? footerDefaultFont() : footerFont;


        drawoption.footerAlign = footerAlignCombo->currentText();
        xSelected = xTitleCombo->checkedIndexes();
        drawoption.xFont = (xFontBtn->text().trimmed() == QStringLiteral("默认"))
            ? axisTitleDefaultFont() : xFont;

        drawoption.xScale = xScaleCombo->currentText();
        drawoption.xWeight = xWeightCombo->currentText();

        ySelected = yTitleCombo->checkedIndexes();
        drawoption.yFont = (yFontBtn->text().trimmed() == QStringLiteral("默认"))
            ? axisTitleDefaultFont() : yFont;

        drawoption.yScale = yScaleCombo->currentText();
        drawoption.yWeight = yWeightCombo->currentText();

        if (colorSchemeCombo->currentText() == "默认") drawoption.selectLineColor = false;
        else drawoption.selectLineColor = true;
        drawoption.lineColor = lineColorBtn->getColor().name();

        if (lineStyleSchemeCombo->currentText() == "默认") drawoption.selectLineStyleScheme = false;
        else drawoption.selectLineStyleScheme = true;
        drawoption.lineStyleScheme = lineStyleCombo->currentIndex();

        if (lineWidthSchemeCombo->currentText() == "默认") drawoption.selectLineWidthScheme = false;
        else drawoption.selectLineWidthScheme = true;
        drawoption.lineWidthScheme = lineWidthCombo->currentIndex();

        if (symbolSchemeCombo->currentText() == "默认") drawoption.selectSymbol = false;
        else drawoption.selectSymbol = true;

        drawoption.symbol = symbolCombo->currentIndex();
        drawoption.symbolColor = symbolColorBtn->getColor().name();
    }

    /*************************** 拖动/缩放（对齐 mApplyStyleDlg） ***************************/

    void mDrawingOptions::mousePressEvent(QMouseEvent* event)
    {
        //仅记录按下点：拖动延迟到 mouseMoveEvent 中移动超过系统拖动阈值后才
        //真正开始（双击微动不再挪动弹窗，见 mouseDoubleClickEvent）
        if (event->button() == Qt::LeftButton && _titleBar->underMouse())
            _pressPos = event->globalPos();
        QDialog::mousePressEvent(event);
    }

    void mDrawingOptions::mouseMoveEvent(QMouseEvent* event)
    {
        //只有用户拖动才改变位置：左键按住且自按下点（双击则自双击点）移动超过
        //系统拖动阈值才进入拖动并固定偏移，此后跟随手部移动
        if ((event->buttons() & Qt::LeftButton) && !_dragging
            && _titleBar->underMouse()
            && (event->globalPos() - _pressPos).manhattanLength()
                >= QApplication::startDragDistance())
        {
            _dragging = true;
            _dragOffset = event->globalPos() - frameGeometry().topLeft();
        }
        if (_dragging && (event->buttons() & Qt::LeftButton))
            move(event->globalPos() - _dragOffset);
        QDialog::mouseMoveEvent(event);
    }

    void mDrawingOptions::mouseReleaseEvent(QMouseEvent* event)
    {
        _dragging = false;   //松手结束拖动（双击的第二击不延续上一次拖动态）
        QDialog::mouseReleaseEvent(event);
    }

    void mDrawingOptions::mouseDoubleClickEvent(QMouseEvent* event)
    {
        //双击不进入拖动链路：默认实现会转发 mousePressEvent 重新置位拖动状态，
        //配合手部微动会挪动弹窗；此处仅刷新阈值起算点，绘图选项双击无其他语义
        if (event->button() == Qt::LeftButton)
            _pressPos = event->globalPos();
    }

    void mDrawingOptions::resizeEvent(QResizeEvent* event)
    {
        if (_grip)
            _grip->move(width() - _grip->width(), height() - _grip->height());
        QDialog::resizeEvent(event);
    }
}