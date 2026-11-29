#pragma once

//解决中文乱码
#pragma execution_character_set("utf-8")

//白卡弹窗族（对齐 mApplyStyleDlg/mLayerManageDlg）：Qt::Window+无边框窗体，
//自绘标题带（去横线、留白 20/20/20/10）+ 手动拖动 + 右下角 QSizeGrip 缩放
#include <QDialog>
#include <QApplication>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QListWidget>
#include <QStackedWidget>
#include <QCheckBox>
#include <QComboBox>
#include <QSpinBox>
#include <QLabel>
#include <QDialogButtonBox>
#include <QMouseEvent>
#include <QPoint>
#include <QPushButton>
#include <QColorDialog>
#include <QDebug>
#include <QTimer>
#include <QFontDialog>
#include <QFontDatabase>
#include "mMultiSelectComboBox.h"
#include "mColorButton.h"

class QSizeGrip;

// =============================================================================
// 绘图选项（pch 出图样式配置）
//
// DrawingOptionsStr  ：样式值结构——页眉页脚（开关/字体/对齐）、X/Y轴
//                      （标题/字体/刻度/加权）、线条（统一线色、线型/线宽方案）、符号；
// CoordinateAxisTitle：轴标题拼装的来源信息（文件/工况/结果类型/对象/分量），
//                      spliceTitle 按用户勾选拼出 xTitle/yTitle；
// 线色/符号色色块    ：库控件 mColorButton + attachColorPick 取色接线
//                      （PostCurve/CurveWidgets/mCurveEditorWidgets.h）；
// mDrawingOptions    ：绘图选项对话框（mOpenCurveDlg 的子弹窗）。不置顶；以
//                     mOpenCurveDlg 为父（被其拥有，盖在其上）。
//
// 曲线模块框架落地后的映射关系（见 mOpenCurveDlg::createChartFromData）：
//   header           -> 图表 kHeaderVisible
//   xTitle / yTitle  -> XAxis/YAxis 节点 kTitle
//   selectLineColor+lineColor -> 全部曲线统一线色
// 其余字段（刻度/加权/字体方案等）暂由 PlotView 默认渲染，后续按需映射。
// =============================================================================

namespace PostCurve
{
struct DrawingOptionsStr
{
    bool header;
    QFont headerFont;
    QString headerAlign;

    bool footer;
    QFont footerFont;
    QString footerAlign;

    QString xTitle;
    QFont xFont;
    QString xScale;
    QString xWeight;

    QString yTitle;
    QFont yFont;
    QString yScale;
    QString yWeight;

    bool selectLineColor;
    QString lineColor;
    bool selectLineStyleScheme;
    int lineStyleScheme;
    bool selectLineWidthScheme;
    int lineWidthScheme;
    bool selectSymbol;
    int symbol;
    QString symbolColor;
};

struct CoordinateAxisTitle
{
    QString xFilePath;
    QString xFileName;
    QString xSubcase;
    QString xType;
    QString xRequest;
    QString xComponent;

    QString yFilePath;
    QString yFileName;
    QString ySubcase;
    QString yType;
    QString yRequest;
    QString yComponent;
};
}

namespace PostCurve
{
    class mDrawingOptions : public QDialog
    {
        Q_OBJECT

    public:
        mDrawingOptions(QWidget* parent = nullptr);
        ~mDrawingOptions();

        const DrawingOptionsStr& getDrawOption();

        void setCoordinateAxisTitle(CoordinateAxisTitle t);
        //页眉/页脚对齐下拉当前索引（0左对齐/1居中/2右对齐），
        //供曲线创建流程映射到模型 align 属性
        int headerAlignIndex() const;
        int footerAlignIndex() const;
    private slots:
        void onSaveClicked();

        //把当前界面状态（含各字体成员）同步进 drawoption：
        //onSaveClicked 与 getDrawOption 共用（弹窗非模态，读取时需反映未"保存"的改动）
        void syncDrawOptionFromUi();

        void InitUI();

        void InitConnct();

        void openFontDlg();

        QString spliceTitle(QList<int>& list);

    protected:
        //拖动/缩放（对齐 mApplyStyleDlg）：仅标题带热区可拖，阈值起算防双击微动
        void mousePressEvent(QMouseEvent* event) override;
        void mouseMoveEvent(QMouseEvent* event) override;
        void mouseReleaseEvent(QMouseEvent* event) override;
        void mouseDoubleClickEvent(QMouseEvent* event) override;
        void resizeEvent(QResizeEvent* event) override;

    private:
        // 页眉控件
        QLabel* headerFontLabel;
        QLabel* headerAlignLabel;
        QCheckBox* headerCheck;
        QPushButton* headerFontBtn;
        QFont headerFont;
        QComboBox* headerAlignCombo;
        // 页脚控件
        QLabel* footerFontLabel;
        QLabel* footerAlignLabel;
        QCheckBox* footerCheck;
        QPushButton* footerFontBtn;
        QFont footerFont;
        QComboBox* footerAlignCombo;

        // 横轴控件
        MechMainWindow::mMultiSelectComboBox* xTitleCombo;
        QPushButton* xFontBtn;
        QFont xFont;
        QComboBox* xScaleCombo;
        QComboBox* xWeightCombo;

        // 纵轴控件
        MechMainWindow::mMultiSelectComboBox* yTitleCombo;
        QPushButton* yFontBtn;
        QFont yFont;
        QComboBox* yScaleCombo;
        QComboBox* yWeightCombo;
        // 曲线选项控件
        QLabel* lineColorLabel;
        QLabel* lineStyleLabel;
        QLabel* lineWidthLabel;
        QLabel* symbolLabel;
        QLabel* symbolColorLabel;

        QComboBox* colorSchemeCombo;
        MxFunctions::mColorButton* lineColorBtn;
        QComboBox* lineStyleSchemeCombo;
        QComboBox* lineStyleCombo;
        QComboBox* lineWidthSchemeCombo;
        QComboBox* lineWidthCombo;
        QComboBox* symbolSchemeCombo;
        QComboBox* symbolCombo;
        MxFunctions::mColorButton* symbolColorBtn;

        DrawingOptionsStr drawoption;
        CoordinateAxisTitle title;

        QList<int> xSelected;
        QList<int> ySelected;

        //白卡窗体骨架：标题带（拖动热区）与右下角缩放手柄
        QWidget* _titleBar = nullptr;
        QPoint _pressPos;               //标题带按下点（拖动阈值起算，防双击微动挪窗）
        QPoint _dragOffset;             //拖动起始偏移
        bool _dragging = false;         //拖动中标志
        QSizeGrip* _grip = nullptr;     //右下角缩放手柄（覆盖贴角，不占布局行）
    };
}