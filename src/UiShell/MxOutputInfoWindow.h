#pragma once

#include <QFile>
#include <QHash>
#include <QList>
#include <QPair>
#include <QSet>
#include <QSplitter>
#include <QSplitterHandle>
#include <QString>
#include <QStringList>
#include <QTextEdit>
#include <QWidget>

#include <functional>
#include <utility>

class QCheckBox;
class QContextMenuEvent;
class QKeyEvent;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QToolButton;

namespace MxUi
{
    class MxMainWindow;

    // 1:1 对齐原版 outputInfoData 结构（类型 / 模块 / 对象 / 说明 / 实体 ID）
    struct MxStructuredOutputEntry
    {
        QString type;     // "错误" 或 "警告"
        QString module;   // "运动体" / "运动副" / "驱动" / "力元" / "网格" / "几何" / "文件" / "求解" 等
        QString object;   // 对象名称
        QString explain;  // 详细诊断或提示说明
        int entityId = -1;
        QString collectionKey; // 可选：双击表格行直接打开对应参数编辑面板
    };

    // 1:1 对齐原版 mChineseTextEdit：采用 mUiMenu 自绘右键菜单（复制 / 全选 / 清空输出），适配三套主题对比度
    class MxOutputConsoleTextEdit final : public QTextEdit
    {
        Q_OBJECT
    public:
        explicit MxOutputConsoleTextEdit(QWidget* parent = nullptr);

    protected:
        void contextMenuEvent(QContextMenuEvent* event) override;
    };

    // 1:1 对齐原版 CollapsibleSplitterHandle：中线随主题（悬停高亮主色），悬停浮现 > / < 右栏折叠按钮
    class MxCollapsibleSplitterHandle final : public QSplitterHandle
    {
        Q_OBJECT
    public:
        MxCollapsibleSplitterHandle(Qt::Orientation orientation, QSplitter* parent);

        void updateArrow();
        Q_INVOKABLE void applyTheme();

    protected:
        void paintEvent(QPaintEvent* event) override;
        void resizeEvent(QResizeEvent* event) override;
        void enterEvent(QEvent* event) override;
        void leaveEvent(QEvent* event) override;

    private:
        QToolButton* m_btn = nullptr;
        bool m_hover = false;
    };

    class MxCollapsibleSplitter final : public QSplitter
    {
        Q_OBJECT
    public:
        explicit MxCollapsibleSplitter(QWidget* parent = nullptr);

    protected:
        QSplitterHandle* createHandle() override;
    };

    // 1:1 复刻原版 MechMainWindow::mOutputInfoWindow（「信息输出」双栏停靠窗口）：
    // 左栏：顶部「请输入Python命令」交互命令行（含历史命令回溯与脚本落盘） + 底部带时间戳彩色富文本控制台
    // 右栏：顶部「错误 / 警告 / 常态信息 / 动态信息」四复选过滤 + 「清空常态信息」按钮 + 五列结构化诊断信息表
    class MxOutputInfoWindow final : public QWidget
    {
        Q_OBJECT
    public:
        enum MessageLevel
        {
            NormalMessage = 0,
            WarningMessage = 1,
            ErrorMessage = 2,
            PythonCommandMessage = 3
        };

        explicit MxOutputInfoWindow(MxMainWindow* hostWindow, QWidget* parent = nullptr);
        ~MxOutputInfoWindow() override;

        QTextEdit* consoleTextEdit() const { return m_textEdit; }
        QLineEdit* commandLineEdit() const { return m_commandEdit; }
        QTableWidget* infoTableWidget() const { return m_table; }

        // 输出文本消息到左栏富文本控制台（自动按原版 ">>  消息  [  hh:mm:ss  ]" 格式组装并落盘日志）
        // 同时对包含错误/警告语义的流程日志自动同步到右栏「常态信息」表格
        void appendConsoleMessage(int level,
                                  const QString& message,
                                  bool notifyStatusBar = false,
                                  bool withTimestamp = true,
                                  bool syncNormalTableIfAlert = true);

        // 执行一条 Python / 工作台脚本命令（回车或外部脚本调用共用）
        bool executePythonCommand(const QString& rawCommand);

        // 右栏结构化信息表数据维护（常态信息 + 动态模型检查信息）
        void addNormalInfoEntry(const MxStructuredOutputEntry& entry);
        void addNormalInfoEntries(const QList<MxStructuredOutputEntry>& entries);
        void clearNormalInfoEntries();

        void replaceDynamicInfoEntries(const QList<MxStructuredOutputEntry>& entries);
        void updateDynamicEntityEntries(const QString& module,
                                        const QSet<int>& removedIds,
                                        const QList<MxStructuredOutputEntry>& addedEntries);
        void renameDynamicEntityObject(const QString& module, int entityId, const QString& newName);
        void clearAllStructuredEntries();

        // 重置左栏文本控制台并重新输出原版两行启动就绪回显
        void resetConsoleToStartupBanner();

        // 统计当前表格可见/缓存的（警告数, 错误数），供底部状态栏「消息: 空 / X 警告，Y 错误」实时联动
        std::pair<int, int> warningAndErrorCount() const;

        // 强制勾选错误/警告/动态信息并展开右侧表格栏（供模型诊断与状态栏点击联动）
        void revealStructuredTablePane();

        // 主题与字号档位同步
        Q_INVOKABLE void applyTheme();

    signals:
        void statusBarTransientMessageRequested(const QString& message);
        void structuredAlertCountChanged(int warningCount, int errorCount);
        void entityJumpRequested(const QString& collectionKey, const QString& module, int entityId);

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;

    private slots:
        void onCommandReturnPressed();
        void rebuildFilteredTable();
        void onClearNormalInfoClicked();
        void onTableCellDoubleClicked(int row, int column);

    private:
        void initSessionLogFiles();
        void writeSessionLogLine(const QString& line);
        void writePythonCommandRecord(const QString& cmd);
        void updateClearButtonState();
        bool tryInferAlertFromLogLine(const QString& message, MxStructuredOutputEntry& outEntry) const;

        MxMainWindow* m_hostWindow = nullptr;

        MxCollapsibleSplitter* m_splitter = nullptr;
        QWidget* m_leftPane = nullptr;
        QLineEdit* m_commandEdit = nullptr;
        MxOutputConsoleTextEdit* m_textEdit = nullptr;

        QWidget* m_rightPane = nullptr;
        QCheckBox* m_chkError = nullptr;
        QCheckBox* m_chkWarning = nullptr;
        QCheckBox* m_chkNormalInfo = nullptr;
        QCheckBox* m_chkDynamicInfo = nullptr;
        QPushButton* m_btnClearNormal = nullptr;
        QTableWidget* m_table = nullptr;

        QList<MxStructuredOutputEntry> m_normalEntries;
        QList<MxStructuredOutputEntry> m_dynamicEntries;
        int m_visibleWarningCount = 0;
        int m_visibleErrorCount = 0;

        QStringList m_commandHistory;
        int m_historyCursor = -1;
        QHash<QString, double> m_pyVars;

        QFile m_sessionLogFile;
        QFile m_pyRecordFile;
    };
} // namespace MxUi
