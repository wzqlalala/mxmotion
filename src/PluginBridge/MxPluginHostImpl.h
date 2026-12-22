#pragma once
#pragma execution_character_set("utf-8")

#include "MxPluginSdk/MxWorkbenchPluginSdk.h"
#include "MxPluginSdk/MxSurfacePreviewSdk.h"
#include "MxPluginSdk/MxModelSurfaceSdk.h"

#include <QList>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <memory>

namespace MxUi
{
    class MxMainWindow;
}

namespace MechCommon
{
    class IWorkbenchModule;
    class IModelStreamParticipant;
}

namespace MxPlugin
{
    // =========================================================================
    // 宿主侧 IMxPluginHost 唯一运行时实现（驻留于 MxMotion.exe 内部）
    // 将公共零耦合插件 SDK 请求桥接至 MxMainWindow、MxModelBrowserDock、
    // MxMotionWorkbench、V1.3 参数控件库及撤销/持久化基础设施
    // =========================================================================
    class MxPluginHostImpl final : public QObject,
                                   public MxPluginSdk::IMxPluginHost,
                                   public MxPluginSdk::IMxSurfacePreviewHost,
                                   public MxPluginSdk::IMxModelSurfaceHost
    {
        Q_OBJECT
    public:
        static MxPluginHostImpl& instance();

        void bindHostWindow(MxUi::MxMainWindow* mainWindow);
        MxUi::MxMainWindow* hostMainWindow() const noexcept { return m_mainWindow; }

        const QList<MxPluginSdk::PluginDescriptor>& registeredPlugins() const noexcept { return m_plugins; }
        const QList<MxPluginSdk::IMxPluginTreeContributor*>& treeContributors() const noexcept { return m_treeContributors; }
        const QList<MxPluginSdk::IMxPluginModelPersistence*>& persistenceParticipants() const noexcept { return m_persistenceList; }

        MxPluginSdk::IMxPluginTreeContributor* findTreeContributorForType(int treeType) const;

        // .motion.json 顶层 "pluginExtensions" 字段双向同步辅助（空数据时不写入字段）
        void exportPluginsToMotionJsonRoot(QJsonObject& inOutRoot, int modelId = 1) const;
        void importPluginsFromMotionJsonRoot(const QJsonObject& root, int modelId = 1);
        void clearAllPluginsModelData(int modelId = 1);

        // ==================== MxPluginSdk::IMxPluginHost ====================
        int hostApiVersion() const override;
        QMainWindow* mainWindow() const override;
        MxPluginSdk::UiDesignTokens uiTokens() const override;
        QIcon resolveIcon(const QString& iconPathOrResource) const override;

        void registerPluginMetadata(const MxPluginSdk::PluginDescriptor& descriptor) override;
        void registerRibbonBuilder(const QString& moduleId,
                                   std::function<void()> buildCallback) override;
        bool registerTreeContributor(MxPluginSdk::IMxPluginTreeContributor* contributor) override;
        bool registerBodyLoadProvider(const MxPluginSdk::IBodyLoadProvider* provider) override;
        QStringList motionReferenceUsers(const QString& collection,int id) const override;
        QDialog* createToolDialog(const QString& title,QWidget* content) override;
        bool registerModelPersistence(MxPluginSdk::IMxPluginModelPersistence* persistence) override;
        void registerPanelUneditCallback(std::function<void(bool clearPicked)> callback) override;

        void ensureRibbonPage(const QString& pageTitle,
                              bool isPlannedPage = false,
                              const QString& insertBeforePage = QString()) override;
        void ensureRibbonGroup(const QString& pageTitle, const QString& groupTitle) override;
        QToolButton* addRibbonCommand(const MxPluginSdk::RibbonCommandSpec& spec) override;
        void switchToRibbonPage(const QString& pageTitle) override;
        QAction* addFileImportAction(const QString& text,
                                     const QString& iconPath,
                                     std::function<void()> onTriggered) override;
        QAction* addFileExportAction(const QString& text,
                                     const QString& iconPath,
                                     std::function<void()> onTriggered) override;

        MxPluginSdk::IMxActionPanelHandle* createActionPanel(const QString& panelTitle,
                                                             const QString& objectName,
                                                             bool showHeaderBar = false,
                                                             bool showCommitBar = true,
                                                             bool showApplyButton = true) override;
        MxPluginSdk::IMxNumberEditHandle* createNumberEdit(double initialValue,
                                                           const QString& unitText = QString(),
                                                           bool nonNegative = false,
                                                           QWidget* parent = nullptr) override;
        QComboBox* createCompactCombo(QWidget* parent = nullptr) override;
        QLineEdit* createCompactLineEdit(const QString& initialText = QString(),
                                         const QString& placeholder = QString(),
                                         QWidget* parent = nullptr) override;
        void styleActionButton(QPushButton* button, bool isPrimary = false) override;

        MxPluginSdk::IMxBodyPickerHandle* createBodyPicker(MxPluginSdk::PluginBodyRole role,
                                                           const QString& emptyText = QStringLiteral("未选择"),
                                                           int initialBodyId = -1,
                                                           bool excludeFixed = false,
                                                           QWidget* parent = nullptr) override;
        MxPluginSdk::IMxPointPickerHandle* createPointPicker(const QString& groupTitle = QString(),
                                                             const QString& pickLabelText = QStringLiteral("模型拾取"),
                                                             QWidget* parent = nullptr) override;
        MxPluginSdk::IMxDirectionPickerHandle* createDirectionPicker(
            const QString& groupTitle = QStringLiteral("轴线方向"),
            QWidget* parent = nullptr) override;

        void showPanelInInspectorDock(MxPluginSdk::IMxActionPanelHandle* panel) override;
        void closeActiveInspectorPanel() override;
        QWidget* activeInspectorPanelWidget() const override;

        void requestTreeRefresh() override;
        bool updatePluginTreeItemInPlace(int treeType,
                                         int entityId,
                                         const QString& newTitle,
                                         const QString& newBadge = QString(),
                                         const QString& newWarning = QString(),
                                         int checkedState = -1) override;
        bool selectPluginTreeItem(int treeType, int entityId) override;

        QVector<MxPluginSdk::MotionBodySummary> listMotionBodies() const override;
        QVector<MxPluginSdk::MotionJointSummary> listMotionJoints() const override;
        QJsonObject motionDocumentRootJson() const override;
        int upsertMotionEntity(const QString& collection,
                               const QJsonObject& entityObj,
                               const QString& undoTitle = QString()) override;
        bool removeMotionEntity(const QString& collection, int entityId) override;
        bool buildParameterizedDrivetrainTemplate(int templateKind,
                                                  const QVector<double>& params,
                                                  QString* outError = nullptr) override;

        void highlightBodiesInViewport(int actionBodyId,
                                       int baseBodyId = -1,
                                       int extraRefBodyId = -1) override;
        void previewPanelSurface(int columns,const QVector<QVector3D>& points) override;
        void replaceModelSurfaces(const QString& owner,const QVector<MxPluginSdk::ModelSurface>& surfaces) override;
        void selectModelSurface(const QString& owner,int entityId) override;
        void setViewportTransientMarkers(const QVector<MxPluginSdk::PluginPointMarker3D>& points,
                                         const QVector<MxPluginSdk::PluginDirectionMarker3D>& directions = {}) override;
        void clearViewportTransientHighlights() override;
        void fitAllViewports() override;
        void requestViewportFrame() override;

        void pushUndoCommand(const QString& title,
                             std::function<void()> redoFn,
                             std::function<void()> undoFn) override;
        void appendLog(const QString& message) override;
        void appendDiagnostic(const QString& severity,
                              const QString& moduleName,
                              const QString& targetName,
                              const QString& detail) override;
        void setStatusBanner(const QString& statusText) override;

        void showFramelessInfo(const QString& title, const QString& message) override;
        void showFramelessWarning(const QString& title, const QString& message) override;
        QString promptFramelessText(const QString& windowTitle,
                                    const QString& fieldLabel,
                                    const QString& currentText,
                                    bool* outAccepted = nullptr) override;

    private:
        explicit MxPluginHostImpl(QObject* parent = nullptr);
        ~MxPluginHostImpl() override;

        MxUi::MxMainWindow* m_mainWindow = nullptr;
        QList<MxPluginSdk::PluginDescriptor> m_plugins;
        QList<MxPluginSdk::IMxPluginTreeContributor*> m_treeContributors;
        QList<MxPluginSdk::IMxPluginModelPersistence*> m_persistenceList;
        std::vector<std::unique_ptr<MechCommon::IWorkbenchModule>> m_moduleAdapters;
        std::vector<std::unique_ptr<MechCommon::IModelStreamParticipant>> m_streamAdapters;
    };
} // namespace MxPlugin
