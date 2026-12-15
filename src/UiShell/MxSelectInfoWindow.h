#pragma once

#include <QMap>
#include <QString>
#include <QStringList>
#include <QStyledItemDelegate>
#include <QVector3D>
#include <QWidget>

#include <vector>

class QAction;
class QCheckBox;
class QScrollArea;
class QTableWidget;

namespace MxUi
{
    class MxMainWindow;
    class MxWorkspaceSession;

    // 1:1 对齐原版 CenterAlignDelegate：选择信息表全部单元格居中显示
    class MxSelectCenterAlignDelegate final : public QStyledItemDelegate
    {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;
        void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
        {
            QStyledItemDelegate::initStyleOption(option, index);
            option->displayAlignment = Qt::AlignCenter;
        }
    };

    // 1:1 复刻原版 MechMainWindow::mSelectInfoWindow（「选择信息」停靠窗口）：
    // - 前处理态：实时计算并展示所选几何点 / 几何线 / 几何面 / 几何体 / 部件与有限元网格的精确坐标、
    //   长度、面积、体积、半径、形心/质心、双对象质心间距与空间夹角、三点夹角、节点数与单元数；
    // - 后处理云图态：自动展开顶部 7 项列显隐复选栏（序号/ID/节点坐标/单元包含的节点/结果值/部件名称/工况名称）；
    // - 右键自绘菜单支持「复制」「刷新」「重新选择」，并与底部状态栏「选择: ...」实时双向联动。
    class MxSelectInfoWindow final : public QWidget
    {
        Q_OBJECT
    public:
        explicit MxSelectInfoWindow(MxWorkspaceSession& session,
                                    MxMainWindow* hostWindow,
                                    QWidget* parent = nullptr);
        ~MxSelectInfoWindow() override = default;

        QTableWidget* tableWidget() const { return m_table; }
        QWidget* postControlsBar() const { return m_controlsWidget; }
        QString currentStatusSummary() const { return m_lastStatusSummary; }

        // 根据当前三维视口拾取集合 / 模型树选中部件 / 后处理云图状态实时刷新选择信息表
        void refreshFromCurrentSelection(bool force = false);

        // 单位制切换联动（默认 mm，scaleFromMm = 1.0）
        void setLengthUnit(const QString& lengthUnitSymbol, double scaleFromMm);

        // 主题与字号档位重发
        Q_INVOKABLE void applyTheme();

    signals:
        void updateStatusBarSelectInfo(const QString& summaryText);

    private slots:
        void onTableContextMenuRequested(const QPoint& pos);

    private:
        void resetEmptyTable(const QString& statusText = QStringLiteral("无"));
        void setTableHorizontalHeaderRow(const QStringList& headers);
        void setTableVerticalEntityColumn(const QStringList& labels, const std::vector<int>& hitIndices = {});
        void setTableRowVector3D(int row, int startCol, const QVector3D& vec);
        void populatePostContourSelection();

        MxWorkspaceSession& m_session;
        MxMainWindow* m_hostWindow = nullptr;

        QWidget* m_controlsWidget = nullptr;
        QVector<QCheckBox*> m_postColChecks;
        QMap<int, bool> m_postCheckedState;

        QScrollArea* m_scrollArea = nullptr;
        QTableWidget* m_table = nullptr;

        QAction* m_copyAction = nullptr;
        QAction* m_refreshAction = nullptr;
        QAction* m_reselectAction = nullptr;

        QString m_lengthUnit = QStringLiteral("mm");
        double m_scale = 1.0;
        QString m_lastStatusSummary = QStringLiteral("无");
        uint64_t m_lastSelectionFingerprint = 0;
        bool m_hasFingerprint = false;
    };
} // namespace MxUi
