#pragma once
#pragma execution_character_set("utf-8")

// =============================================================================
// MxWorkbenchPluginSdk.h
// MxSim.Motion 工作台动态扩展插件公共 SDK（纯 C++17 + Qt5 Core/Gui/Widgets 零内耦合）
//
// 设计原则：
// 1. ABI 安全与零静态单例分裂：外部插件动态库（MxExt_<Name>.dll / libMxExt_<Name>.so）
//    仅需编译链接 Qt5::Core、Qt5::Gui、Qt5::Widgets 与本头文件目录，无需依赖 OCCT、bgfx、
//    Eigen、oneTBB 或宿主内部静态库，彻底杜绝跨 EXE/DLL 静态单例副本分裂；
// 2. 宿主统一注入纯虚接口 IMxPluginHost*：涵盖 Ribbon 功能区页签/分组/按钮、文件导入导出菜单、
//    V1.3 标准参数面板与折叠分组、三维运动体/空间点/六模式方向拾取器、模型树节点与原位刷新、
//    .motion.json 与 .mxcae 双通道持久化、Ctrl+Z/Y 撤销重做栈、多体求解文档桥接及日志诊断；
// 3. 多插件树类型号段隔离（CAE-UI-07 步长 1000）：
//    - 传动专用模块 (MxExt_Drivetrain) : 31000 .. 31999
//    - 车辆专用模块 (MxExt_Vehicle)    : 32000 .. 32999
//    - 航空专用模块 (MxExt_Aerospace)  : 33000 .. 33999
//    - 机器人专用模块 (MxExt_Robotics) : 34000 .. 34999
// =============================================================================

#include <QByteArray>
#include <QColor>
#include <QComboBox>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QPushButton>
#include <QString>
#include <QStringList>
#include <QToolButton>
#include <QVector>
#include <QVector3D>
#include <QWidget>
#include "MxBodyLoadSdk.h"
#include <QDialog>

#include <cstdint>
#include <functional>

#if defined(MX_BUILDING_WORKBENCH_PLUGIN)
#  define MX_PLUGIN_API Q_DECL_EXPORT
#else
#  define MX_PLUGIN_API Q_DECL_IMPORT
#endif

namespace MxPluginSdk
{
    inline constexpr int kPluginSdkApiVersion = 101;

    // 行业专用插件标准模型树节点类型号段（步长 1000，严禁跨插件重叠）
    inline constexpr int kDrivetrainTreeTypeMin = 31000;
    inline constexpr int kDrivetrainTreeTypeMax = 31999;
    inline constexpr int kVehicleTreeTypeMin    = 32000;
    inline constexpr int kVehicleTreeTypeMax    = 32999;
    inline constexpr int kAerospaceTreeTypeMin  = 33000;
    inline constexpr int kAerospaceTreeTypeMax  = 33999;
    inline constexpr int kRoboticsTreeTypeMin   = 34000;
    inline constexpr int kRoboticsTreeTypeMax   = 34999;

    // 插件元信息描述结构
    struct PluginDescriptor
    {
        QString pluginId;
        QString displayName;
        QString version;
        QString vendor;
        QString description;
    };

    // V1.3 工业桌面动态尺寸与主题色彩令牌（随浅色 / 深色 / 护眼外观实时联动）
    struct UiDesignTokens
    {
        int controlHeight      = 26;
        int baseGap            = 6;
        int rowGap             = 6;
        int fieldInset         = 8;
        int foldSideGap        = 6;
        int bodyFontSize       = 12;
        int groupTitleFontSize = 12;
        int zoneRadius         = 4;
        QString uiFontFamily;

        QString backgroundHex;
        QString surfaceHex;
        QString panelHex;
        QString borderHex;
        QString textHex;
        QString labelHex;
        QString mutedHex;
        QString primaryHex;
        QString selectedHex;
        QString selectedTextHex;
        QString hoverHex;
        QString errorHex;
        QString warningHex;
        QString successHex;
    };

    // 功能区命令按钮装配规格（文案与提示禁止包含括号或引号，字号自动遵循 >=12px 规范）
    struct RibbonCommandSpec
    {
        QString pageTitle;
        QString groupTitle;
        QString commandId;
        QString text;
        QString iconPath;
        QString tooltip;
        int row = 0;
        int col = 0;
        bool isLarge   = true;
        bool isPlanned = false;
        std::function<void()> onTriggered;
    };

    // 运动体三维拾取角色语义（自动联动三维视口动作体红 / 基本体蓝 / 参考体青蓝表面高亮）
    enum class PluginBodyRole : int
    {
        ActionPrimary = 0, // 动作体 / 主动构件 / 轮毂或车身端 I（红色三维表面高亮）
        BaseSecondary = 1, // 基本体 / 支承构件 / 转向节或车架端 J（蓝色三维表面高亮）
        ReferenceAux  = 2  // 参考体 / 浮动行星架或副车架参考端（青蓝色三维表面高亮）
    };

    // 三维视口瞬态空间标记点与方向箭头叠加数据
    struct PluginPointMarker3D
    {
        QVector3D worldPos{0.0f, 0.0f, 0.0f};
        QColor color{228, 58, 58};
        QString label;
        float radiusPx = 5.0f;
    };

    struct PluginDirectionMarker3D
    {
        QVector3D worldOrigin{0.0f, 0.0f, 0.0f};
        QVector3D worldDir{0.0f, 0.0f, 1.0f};
        QColor color{36, 128, 255};
        QString label;
    };

    // 宿主当前多体文档中的刚体与运动副只读摘要
    struct MotionBodySummary
    {
        int bodyId = -1;
        QString name;
        bool isFixed = false;
        double massKg = 0.0;
        QVector3D centerOfMassMm{0.0f, 0.0f, 0.0f};
        QVector<uint32_t> partNodeIds;
    };

    struct MotionJointSummary
    {
        int jointId = -1;
        QString name;
        QString jointType;
        int actionBodyId = -1;
        int baseBodyId   = -1;
        QVector3D originMm{0.0f, 0.0f, 0.0f};
        QVector3D axis{0.0f, 0.0f, 1.0f};
    };

    // =========================================================================
    // V1.3 标准参数面板与三维拾取复合控件句柄族（生命周期跟随所属面板 QWidget 树自动释放）
    // =========================================================================
    class IMxFoldSectionHandle
    {
    public:
        virtual ~IMxFoldSectionHandle() = default;
        virtual QWidget* widget() const = 0;
        virtual void addRow(QWidget* fullRowWidget) = 0;
        virtual void addRow(const QString& labelText, QWidget* fieldWidget) = 0;
        virtual void setRowVisible(QWidget* fieldOrRowWidget, bool visible) = 0;
        virtual void setExpanded(bool expanded) = 0;
        virtual void refreshLayout() = 0;
    };

    class IMxNumberEditHandle
    {
    public:
        virtual ~IMxNumberEditHandle() = default;
        virtual QLineEdit* widget() const = 0;
        virtual double value() const = 0;
        virtual void setValue(double val) = 0;
        virtual void setUnit(const QString& unitText) = 0;
        virtual void setNonNegative(bool nonNegative) = 0;
        virtual void setWidgetEnabled(bool enabled) = 0;
        virtual void onValueChanged(std::function<void(double)> callback) = 0;
    };

    class IMxBodyPickerHandle
    {
    public:
        virtual ~IMxBodyPickerHandle() = default;
        virtual QWidget* widget() const = 0;
        virtual int bodyId(int fallback = -1) const = 0;
        virtual bool setBodyId(int targetBodyId, bool emitSignal = false) = 0;
        virtual void refreshCandidates(int preserveOrSelectBodyId = -999999) = 0;
        virtual void activatePick() = 0;
        virtual void deactivatePick() = 0;
        virtual bool isPickActive() const = 0;
        virtual void pairWithBasePicker(IMxBodyPickerHandle* basePicker,
                                        bool chainEvenWhenBaseValid = false) = 0;
        virtual void onBodyChanged(std::function<void(int newBodyId)> callback) = 0;
    };

    class IMxPointPickerHandle
    {
    public:
        virtual ~IMxPointPickerHandle() = default;
        virtual QWidget* widget() const = 0;
        virtual QVector3D coordinate() const = 0;
        virtual void setCoordinate(const QVector3D& pt, bool emitSignal = false) = 0;
        virtual void setSnapArcOrAxisCenter(bool snapCenter) = 0;
        virtual void activatePick() = 0;
        virtual void deactivatePick() = 0;
        virtual void setWidgetEnabled(bool enabled) = 0;
        virtual void onCoordinateChanged(std::function<void(const QVector3D&)> callback) = 0;
    };

    class IMxDirectionPickerHandle
    {
    public:
        virtual ~IMxDirectionPickerHandle() = default;
        virtual QWidget* widget() const = 0;
        virtual QVector3D direction() const = 0;
        virtual void setDirection(const QVector3D& dir) = 0;
        virtual void activateObjectPick() = 0;
        virtual void setWidgetEnabled(bool enabled) = 0;
        virtual void onDirectionChanged(std::function<void(const QVector3D&)> callback) = 0;
    };

    class IMxActionPanelHandle
    {
    public:
        virtual ~IMxActionPanelHandle() = default;
        virtual QWidget* widget() const = 0;
        virtual QWidget* bodyWidget() const = 0;
        virtual void setHeaderTitle(const QString& title) = 0;
        virtual void setHeaderVisible(bool visible) = 0;
        virtual void setCommitBarVisible(bool visible) = 0;
        virtual IMxFoldSectionHandle* addFoldSection(const QString& title, bool expanded = true) = 0;
        virtual void addCustomWidget(QWidget* customWidget) = 0;
        virtual QPushButton* addExtraActionButton(const QString& text,
                                                  const QString& tooltip,
                                                  std::function<void()> onClick) = 0;
        virtual void setCommitCallbacks(std::function<bool(bool isOkClose)> onCommit,
                                        std::function<void()> onCancel = {}) = 0;
        virtual void setTeardownCallback(std::function<void()> onTeardown) = 0;
    };

    // =========================================================================
    // 模型树扩展贡献协议（支持搜索过滤、升降序排序、勾选启停、警告角标与原位无闪烁刷新）
    // =========================================================================
    struct PluginTreeItemSpec
    {
        int treeType = 0;
        int entityId = -1;
        QString title;
        QString iconPath;
        QString badgeText;
        QString warningText;
        QString tooltip;
        bool checkable = true;
        bool checked   = true;
        QVector<PluginTreeItemSpec> children;
    };

    struct PluginTreeFolderSpec
    {
        int folderTreeType = 0;
        QString title;
        QString iconPath;
        QString badgeText;
        bool defaultExpanded = true;
        bool hideWhenEmpty   = true;
        QVector<PluginTreeItemSpec> items;
    };

    class IMxPluginTreeContributor
    {
    public:
        virtual ~IMxPluginTreeContributor() = default;

        virtual QString contributorId() const = 0;
        virtual int treeTypeMin() const = 0;
        virtual int treeTypeMax() const = 0;
        virtual QString associatedRibbonPage() const = 0;

        bool ownsTreeType(int treeType) const noexcept
        {
            return treeType >= treeTypeMin() && treeType <= treeTypeMax();
        }

        virtual QVector<PluginTreeFolderSpec> collectTreeFolders(int modelId,
                                                                 const QString& textFilter,
                                                                 int sortMode) const = 0;

        virtual bool onNodeSingleClicked(int modelId, int treeType, int entityId) = 0;

        virtual bool onNodeDoubleClicked(int modelId, int treeType, int entityId)
        {
            return onNodeSingleClicked(modelId, treeType, entityId);
        }

        virtual bool onNodeCheckToggled(int modelId, int treeType, int entityId, bool checked)
        {
            Q_UNUSED(modelId);
            Q_UNUSED(treeType);
            Q_UNUSED(entityId);
            Q_UNUSED(checked);
            return false;
        }

        virtual bool buildContextMenu(int modelId, int treeType, int entityId, QMenu* menu) = 0;

        virtual void extendModelRootContextMenu(int modelId, QMenu* menu)
        {
            Q_UNUSED(modelId);
            Q_UNUSED(menu);
        }

        virtual bool onKeyShortcut(int modelId, int treeType, int entityId, int qtKey)
        {
            Q_UNUSED(modelId);
            Q_UNUSED(treeType);
            Q_UNUSED(entityId);
            Q_UNUSED(qtKey);
            return false;
        }
    };

    // =========================================================================
    // 工程数据流双通道持久化协议（自动接入 .mxcae MXEX 零字节兼容二进制流 + .motion.json）
    // =========================================================================
    class IMxPluginModelPersistence
    {
    public:
        virtual ~IMxPluginModelPersistence() = default;

        virtual QString participantId() const = 0;
        virtual QString jsonSectionKey() const = 0;
        virtual bool hasModelData(int modelId) const = 0;

        virtual QJsonObject exportModelJson(int modelId) const = 0;
        virtual void importModelJson(int modelId, const QJsonObject& json) = 0;
        virtual void clearModel(int modelId) = 0;

        // 默认二进制流实现：空模型严格写入 0 字节，非空模型序列化紧凑 UTF-8 JSON
        virtual QByteArray serializeModelBinary(int modelId) const
        {
            if (!hasModelData(modelId))
                return QByteArray();
            const QJsonObject obj = exportModelJson(modelId);
            if (obj.isEmpty())
                return QByteArray();
            return QJsonDocument(obj).toJson(QJsonDocument::Compact);
        }

        virtual void deserializeModelBinary(int modelId, const QByteArray& payload)
        {
            clearModel(modelId);
            if (payload.isEmpty())
                return;
            const QJsonDocument doc = QJsonDocument::fromJson(payload);
            if (doc.isObject())
                importModelJson(modelId, doc.object());
        }
    };

    // =========================================================================
    // 宿主核心服务门面（由 MxMotion.exe 唯一实例化并在启动期注入插件入口）
    // =========================================================================
    class IMxPluginHost
    {
    public:
        virtual ~IMxPluginHost() = default;

        // --- 1. 基础环境与 V1.3 视觉设计令牌 ---
        virtual int hostApiVersion() const = 0;
        virtual QMainWindow* mainWindow() const = 0;
        virtual UiDesignTokens uiTokens() const = 0;
        virtual QIcon resolveIcon(const QString& iconPathOrResource) const = 0;

        // --- 2. 插件组件注册 ---
        virtual void registerPluginMetadata(const PluginDescriptor& descriptor) = 0;
        virtual void registerRibbonBuilder(const QString& moduleId,
                                           std::function<void()> buildCallback) = 0;
        virtual bool registerTreeContributor(IMxPluginTreeContributor* contributor) = 0;
        virtual bool registerModelPersistence(IMxPluginModelPersistence* persistence) = 0;
        virtual void registerPanelUneditCallback(std::function<void(bool clearPicked)> callback) = 0;

        // --- 3. 功能区页签、分组、按钮与文件导入导出菜单装配 ---
        virtual void ensureRibbonPage(const QString& pageTitle,
                                      bool isPlannedPage = false,
                                      const QString& insertBeforePage = QString()) = 0;
        virtual void ensureRibbonGroup(const QString& pageTitle, const QString& groupTitle) = 0;
        virtual QToolButton* addRibbonCommand(const RibbonCommandSpec& spec) = 0;
        virtual void switchToRibbonPage(const QString& pageTitle) = 0;
        virtual QAction* addFileImportAction(const QString& text,
                                             const QString& iconPath,
                                             std::function<void()> onTriggered) = 0;
        virtual QAction* addFileExportAction(const QString& text,
                                             const QString& iconPath,
                                             std::function<void()> onTriggered) = 0;

        // --- 4. V1.3 参数面板、紧凑输入控件与三维互斥拾取器工厂 ---
        virtual IMxActionPanelHandle* createActionPanel(const QString& panelTitle,
                                                        const QString& objectName,
                                                        bool showHeaderBar = false,
                                                        bool showCommitBar = true,
                                                        bool showApplyButton = true) = 0;
        virtual IMxNumberEditHandle* createNumberEdit(double initialValue,
                                                      const QString& unitText = QString(),
                                                      bool nonNegative = false,
                                                      QWidget* parent = nullptr) = 0;
        virtual QComboBox* createCompactCombo(QWidget* parent = nullptr) = 0;
        virtual QLineEdit* createCompactLineEdit(const QString& initialText = QString(),
                                                 const QString& placeholder = QString(),
                                                 QWidget* parent = nullptr) = 0;
        virtual void styleActionButton(QPushButton* button, bool isPrimary = false) = 0;

        virtual IMxBodyPickerHandle* createBodyPicker(PluginBodyRole role,
                                                      const QString& emptyText = QStringLiteral("未选择"),
                                                      int initialBodyId = -1,
                                                      bool excludeFixed = false,
                                                      QWidget* parent = nullptr) = 0;
        virtual IMxPointPickerHandle* createPointPicker(const QString& groupTitle = QString(),
                                                        const QString& pickLabelText = QStringLiteral("模型拾取"),
                                                        QWidget* parent = nullptr) = 0;
        virtual IMxDirectionPickerHandle* createDirectionPicker(
            const QString& groupTitle = QStringLiteral("轴线方向"),
            QWidget* parent = nullptr) = 0;

        virtual void showPanelInInspectorDock(IMxActionPanelHandle* panel) = 0;
        virtual void closeActiveInspectorPanel() = 0;
        virtual QWidget* activeInspectorPanelWidget() const = 0;

        // --- 5. 模型树全量刷新、原位无闪烁更新与节点定位 ---
        virtual void requestTreeRefresh() = 0;
        virtual bool updatePluginTreeItemInPlace(int treeType,
                                                 int entityId,
                                                 const QString& newTitle,
                                                 const QString& newBadge = QString(),
                                                 const QString& newWarning = QString(),
                                                 int checkedState = -1) = 0;
        virtual bool selectPluginTreeItem(int treeType, int entityId) = 0;

        // --- 6. 多体动力学文档、参数化模板建模与三维视口高亮桥接 ---
        virtual QVector<MotionBodySummary> listMotionBodies() const = 0;
        virtual QVector<MotionJointSummary> listMotionJoints() const = 0;
        virtual QJsonObject motionDocumentRootJson() const = 0;
        virtual int upsertMotionEntity(const QString& collection,
                                       const QJsonObject& entityObj,
                                       const QString& undoTitle = QString()) = 0;
        virtual bool removeMotionEntity(const QString& collection, int entityId) = 0;
        // templateKind: 0=平行轴外啮合齿轮副, 1=齿轮齿条直线传动, 2=精密行星齿轮减速器总成
        virtual bool buildParameterizedDrivetrainTemplate(int templateKind,
                                                          const QVector<double>& params,
                                                          QString* outError = nullptr) = 0;

        virtual void highlightBodiesInViewport(int actionBodyId,
                                               int baseBodyId = -1,
                                               int extraRefBodyId = -1) = 0;
        virtual void setViewportTransientMarkers(const QVector<PluginPointMarker3D>& points,
                                                 const QVector<PluginDirectionMarker3D>& directions = {}) = 0;
        virtual void clearViewportTransientHighlights() = 0;
        virtual void fitAllViewports() = 0;
        virtual void requestViewportFrame() = 0;

        // --- 7. 撤销重做事务、双栏信息输出与无边框标准弹窗 ---
        virtual void pushUndoCommand(const QString& title,
                                     std::function<void()> redoFn,
                                     std::function<void()> undoFn) = 0;
        virtual void appendLog(const QString& message) = 0;
        virtual void appendDiagnostic(const QString& severity,
                                      const QString& moduleName,
                                      const QString& targetName,
                                      const QString& detail) = 0;
        virtual void setStatusBanner(const QString& statusText) = 0;

        virtual void showFramelessInfo(const QString& title, const QString& message) = 0;
        virtual void showFramelessWarning(const QString& title, const QString& message) = 0;
        virtual QString promptFramelessText(const QString& windowTitle,
                                            const QString& fieldLabel,
                                            const QString& currentText,
                                            bool* outAccepted = nullptr) = 0;
        // 101 版追加到末尾，已有插件的虚函数顺序保持不变。
        virtual bool registerBodyLoadProvider(const IBodyLoadProvider* provider)=0;
        virtual QStringList motionReferenceUsers(const QString& collection,int id) const=0;
        virtual QDialog* createToolDialog(const QString& title,QWidget* content)=0;
    };

    using InitializeWorkbenchPluginFn = bool (*)(IMxPluginHost* host);
} // namespace MxPluginSdk

// 动态扩展库标准导出声明宏（PluginClass 需提供 `bool initialize(MxPluginSdk::IMxPluginHost* host)` 方法）
#define MX_DECLARE_WORKBENCH_PLUGIN(PluginClass)                                                    \
    extern "C" MX_PLUGIN_API bool mxInitializeWorkbenchPlugin(MxPluginSdk::IMxPluginHost* host)     \
    {                                                                                               \
        if (!host || host->hostApiVersion() < MxPluginSdk::kPluginSdkApiVersion)                    \
            return false;                                                                           \
        static PluginClass s_pluginInstance;                                                        \
        return s_pluginInstance.initialize(host);                                                   \
    }
