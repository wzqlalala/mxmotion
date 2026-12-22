#include "PluginBridge/MxPluginHostImpl.h"
#include "MotionCore/Engine/NativeBodyLoads.h"
#include "MotionCore/Engine/NativeMeasurementReplay.h"

#include "MotionCore/MxNextMotionBridge.h"
#include "MotionWorkbench/MxMotionBodyPickerWidget.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "PluginBridge/MxHostProviders.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "UiShell/MxMainWindow.h"
#include "UiShell/MxModelBrowserDock.h"
#include "UiShell/MxOutputInfoWindow.h"
#include "UiShell/MxParamWidgets.h"

#include "NativeMotionTypedPanels.h"
#include "ThemeManager.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mCalcLineEdit.h"
#include "mFoldSection.h"
#include "mFramelessDialog.h"
#include "mFramelessMessageBox.h"
#include "mRibbonWidget.h"
#include "mWorkbenchExtensionProvider.h"

#include <QApplication>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QVBoxLayout>

extern "C" void mxHostNotifyDynamicExtensionLoaded(const char* pluginId, const char* version);

namespace MxPlugin
{
    namespace
    {
        using MxFunctions::UiMetrics;
        using MxFunctions::UiPalette;

        QVector3D vec3FromJsonVal(const QJsonValue& v, const QVector3D& fallback = QVector3D(0, 0, 0))
        {
            if (v.isObject())
            {
                const QJsonObject o = v.toObject();
                return QVector3D(static_cast<float>(o.value(QStringLiteral("x")).toDouble(fallback.x())),
                                 static_cast<float>(o.value(QStringLiteral("y")).toDouble(fallback.y())),
                                 static_cast<float>(o.value(QStringLiteral("z")).toDouble(fallback.z())));
            }
            if (v.isArray())
            {
                const QJsonArray a = v.toArray();
                if (a.size() >= 3)
                {
                    return QVector3D(static_cast<float>(a[0].toDouble(fallback.x())),
                                     static_cast<float>(a[1].toDouble(fallback.y())),
                                     static_cast<float>(a[2].toDouble(fallback.z())));
                }
            }
            return fallback;
        }

        class SdkRibbonModuleAdapter final : public MechCommon::IWorkbenchModule
        {
        public:
            SdkRibbonModuleAdapter(QString id, std::function<void()> builder)
                : m_id(std::move(id))
                , m_builder(std::move(builder))
            {
            }

            QString moduleId() const override { return m_id; }

            void onMainWindowCreated(QMainWindow* /*mainWindow*/,
                                     MechMainWindow::IRibbonHost* /*ribbonHost*/) override
            {
                if (m_builder)
                    m_builder();
            }

        private:
            QString m_id;
            std::function<void()> m_builder;
        };

        class SdkModelStreamAdapter final : public MechCommon::IModelStreamParticipant
        {
        public:
            explicit SdkModelStreamAdapter(MxPluginSdk::IMxPluginModelPersistence* target)
                : m_target(target)
            {
            }

            QString participantId() const override
            {
                return m_target ? m_target->participantId() : QString();
            }

            QByteArray serializeModel(int modelID) const override
            {
                if (!m_target || !m_target->hasModelData(modelID))
                    return QByteArray();
                return m_target->serializeModelBinary(modelID);
            }

            void deserializeModel(int modelID, const QByteArray& payload) override
            {
                if (m_target)
                    m_target->deserializeModelBinary(modelID, payload);
            }

            void clearModel(int modelID) override
            {
                if (m_target)
                    m_target->clearModel(modelID);
            }

        private:
            MxPluginSdk::IMxPluginModelPersistence* m_target = nullptr;
        };

        class FoldSectionHandleImpl final : public QObject,
                                            public MxPluginSdk::IMxFoldSectionHandle
        {
        public:
            explicit FoldSectionHandleImpl(MechMainWindow::FoldSection* sec)
                : QObject(sec)
                , m_sec(sec)
            {
            }

            QWidget* widget() const override { return m_sec; }

            void addRow(QWidget* fullRowWidget) override
            {
                if (m_sec && fullRowWidget)
                    m_sec->addRow(fullRowWidget);
            }

            void addRow(const QString& labelText, QWidget* fieldWidget) override
            {
                if (m_sec && fieldWidget)
                    m_sec->addRow(labelText, fieldWidget);
            }

            void setRowVisible(QWidget* fieldOrRowWidget, bool visible) override
            {
                if (m_sec && fieldOrRowWidget)
                    m_sec->setRowVisible(fieldOrRowWidget, visible);
            }

            void setExpanded(bool expanded) override
            {
                if (m_sec)
                    m_sec->setExpanded(expanded);
            }

            void refreshLayout() override
            {
                if (m_sec)
                    m_sec->refreshLayout();
            }

        private:
            MechMainWindow::FoldSection* m_sec = nullptr;
        };

        class NumberEditHandleImpl final : public QObject,
                                           public MxPluginSdk::IMxNumberEditHandle
        {
        public:
            explicit NumberEditHandleImpl(MxFunctions::mCalcLineEdit* edit)
                : QObject(edit)
                , m_edit(edit)
            {
            }

            QLineEdit* widget() const override { return m_edit; }

            double value() const override { return m_edit ? m_edit->value() : 0.0; }

            void setValue(double val) override
            {
                if (m_edit)
                    m_edit->setValue(val);
            }

            void setUnit(const QString& unitText) override
            {
                if (m_edit)
                    m_edit->setUnit(unitText);
            }

            void setNonNegative(bool nonNegative) override
            {
                if (m_edit)
                    m_edit->setNonNegative(nonNegative);
            }

            void setWidgetEnabled(bool enabled) override
            {
                if (m_edit)
                    m_edit->setEnabled(enabled);
            }

            void onValueChanged(std::function<void(double)> callback) override
            {
                if (!m_edit || !callback)
                    return;
                QObject::connect(m_edit, &QLineEdit::editingFinished, m_edit, [ed = m_edit, cb = std::move(callback)] {
                    cb(ed->value());
                });
            }

        private:
            MxFunctions::mCalcLineEdit* m_edit = nullptr;
        };

        class BodyPickerHandleImpl final : public QObject,
                                           public MxPluginSdk::IMxBodyPickerHandle
        {
        public:
            explicit BodyPickerHandleImpl(MxMotionUi::MxMotionBodyPickerWidget* picker)
                : QObject(picker)
                , m_picker(picker)
            {
            }

            MxMotionUi::MxMotionBodyPickerWidget* rawPicker() const noexcept { return m_picker; }

            QWidget* widget() const override { return m_picker; }

            int bodyId(int fallback) const override
            {
                return m_picker ? m_picker->bodyId(fallback) : fallback;
            }

            bool setBodyId(int targetBodyId, bool emitSignal) override
            {
                return m_picker ? m_picker->setBodyId(targetBodyId, emitSignal) : false;
            }

            void refreshCandidates(int preserveOrSelectBodyId) override
            {
                if (m_picker)
                    m_picker->refreshCandidates(preserveOrSelectBodyId);
            }

            void activatePick() override
            {
                if (m_picker)
                    m_picker->activatePick();
            }

            void deactivatePick() override
            {
                if (m_picker)
                    m_picker->deactivatePick();
            }

            bool isPickActive() const override
            {
                return m_picker && m_picker->isPickActive();
            }

            void pairWithBasePicker(MxPluginSdk::IMxBodyPickerHandle* basePicker,
                                    bool chainEvenWhenBaseValid) override
            {
                auto* baseImpl = dynamic_cast<BodyPickerHandleImpl*>(basePicker);
                if (m_picker && baseImpl && baseImpl->rawPicker())
                {
                    MxMotionUi::MxMotionBodyPickerWidget::pairActionAndBase(
                        m_picker, baseImpl->rawPicker(), chainEvenWhenBaseValid);
                }
            }

            void onBodyChanged(std::function<void(int)> callback) override
            {
                if (!m_picker || !callback)
                    return;
                QObject::connect(m_picker, &MxMotionUi::MxMotionBodyPickerWidget::bodyIdChanged,
                                 m_picker, std::move(callback));
            }

        private:
            MxMotionUi::MxMotionBodyPickerWidget* m_picker = nullptr;
        };

        class PointPickerHandleImpl final : public QObject,
                                            public MxPluginSdk::IMxPointPickerHandle
        {
        public:
            explicit PointPickerHandleImpl(MxUi::MxPointPickerWidget* picker)
                : QObject(picker)
                , m_picker(picker)
            {
            }

            QWidget* widget() const override { return m_picker; }

            QVector3D coordinate() const override
            {
                return m_picker ? m_picker->coordinate() : QVector3D(0.0f, 0.0f, 0.0f);
            }

            void setCoordinate(const QVector3D& pt, bool emitSignal) override
            {
                if (m_picker)
                    m_picker->setCoordinate(pt, emitSignal);
            }

            void setSnapArcOrAxisCenter(bool snapCenter) override
            {
                if (m_picker)
                {
                    m_picker->setOriginSnapMode(snapCenter
                        ? MxUi::MxPointPickerWidget::OriginSnapMode::ArcOrAxisCenter
                        : MxUi::MxPointPickerWidget::OriginSnapMode::GeometricCenter);
                }
            }

            void activatePick() override
            {
                if (m_picker)
                    m_picker->activatePick();
            }

            void deactivatePick() override
            {
                if (m_picker)
                    m_picker->deactivatePick();
            }

            void setWidgetEnabled(bool enabled) override
            {
                if (m_picker)
                    m_picker->setWidgetEnabled(enabled);
            }

            void onCoordinateChanged(std::function<void(const QVector3D&)> callback) override
            {
                if (!m_picker || !callback)
                    return;
                QObject::connect(m_picker, &MxUi::MxPointPickerWidget::coordinateChanged,
                                 m_picker, std::move(callback));
            }

        private:
            MxUi::MxPointPickerWidget* m_picker = nullptr;
        };

        class DirectionPickerHandleImpl final : public QObject,
                                                public MxPluginSdk::IMxDirectionPickerHandle
        {
        public:
            explicit DirectionPickerHandleImpl(MxUi::MxDirectionPickerWidget* picker)
                : QObject(picker)
                , m_picker(picker)
            {
            }

            QWidget* widget() const override { return m_picker; }

            QVector3D direction() const override
            {
                return m_picker ? m_picker->direction() : QVector3D(0.0f, 0.0f, 1.0f);
            }

            void setDirection(const QVector3D& dir) override
            {
                if (m_picker)
                    m_picker->setDirection(dir, true);
            }

            void activateObjectPick() override
            {
                if (m_picker)
                    m_picker->activateObjectPick();
            }

            void setWidgetEnabled(bool enabled) override
            {
                if (m_picker)
                    m_picker->setWidgetEnabled(enabled);
            }

            void onDirectionChanged(std::function<void(const QVector3D&)> callback) override
            {
                if (!m_picker || !callback)
                    return;
                QObject::connect(m_picker, &MxUi::MxDirectionPickerWidget::directionChanged,
                                 m_picker, std::move(callback));
            }

        private:
            MxUi::MxDirectionPickerWidget* m_picker = nullptr;
        };

        class ActionPanelHandleImpl final : public QObject,
                                            public MxPluginSdk::IMxActionPanelHandle
        {
        public:
            explicit ActionPanelHandleImpl(MxUi::MxActionPanelFrame* panel)
                : QObject(panel)
                , m_panel(panel)
            {
            }

            QWidget* widget() const override { return m_panel; }
            QWidget* bodyWidget() const override { return m_panel ? m_panel->bodyWidget() : nullptr; }

            void setHeaderTitle(const QString& title) override
            {
                if (m_panel)
                    m_panel->setPanelHeaderTitle(title);
            }

            void setHeaderVisible(bool visible) override
            {
                if (m_panel)
                    m_panel->setHeaderBarVisible(visible);
            }

            void setCommitBarVisible(bool visible) override
            {
                if (m_panel)
                    m_panel->setCommitBarVisible(visible);
            }

            MxPluginSdk::IMxFoldSectionHandle* addFoldSection(const QString& title, bool expanded) override
            {
                if (!m_panel)
                    return nullptr;
                auto* sec = new MechMainWindow::FoldSection(title, m_panel->bodyWidget());
                sec->setExpanded(expanded);
                m_panel->addSection(sec);
                return new FoldSectionHandleImpl(sec);
            }

            void addCustomWidget(QWidget* customWidget) override
            {
                if (m_panel && customWidget && m_panel->bodyLayout())
                    m_panel->bodyLayout()->addWidget(customWidget);
            }

            QPushButton* addExtraActionButton(const QString& text,
                                              const QString& tooltip,
                                              std::function<void()> onClick) override
            {
                if (!m_panel)
                    return nullptr;
                QPushButton* btn = m_panel->addExtraActionButton(text, std::move(onClick));
                if (btn)
                    btn->setToolTip(tooltip.isEmpty() ? text : tooltip);
                return btn;
            }

            void setCommitCallbacks(std::function<bool(bool isOkClose)> onCommit,
                                    std::function<void()> onCancel) override
            {
                if (m_panel)
                    m_panel->setCommitCallbacks(std::move(onCommit), std::move(onCancel));
            }

            void setTeardownCallback(std::function<void()> onTeardown) override
            {
                if (m_panel)
                    m_panel->setTeardownCallback(std::move(onTeardown));
            }

        private:
            MxUi::MxActionPanelFrame* m_panel = nullptr;
        };
    } // namespace

    MxPluginHostImpl& MxPluginHostImpl::instance()
    {
        static MxPluginHostImpl s_inst;
        return s_inst;
    }

    MxPluginHostImpl::MxPluginHostImpl(QObject* parent)
        : QObject(parent)
    {
    }

    MxPluginHostImpl::~MxPluginHostImpl() = default;

    void MxPluginHostImpl::bindHostWindow(MxUi::MxMainWindow* mainWindow)
    {
        m_mainWindow = mainWindow;
        MechCommon::setPluginSdkHostPointer(static_cast<MxPluginSdk::IMxPluginHost*>(this));
    }

    MxPluginSdk::IMxPluginTreeContributor* MxPluginHostImpl::findTreeContributorForType(int treeType) const
    {
        for (auto* c : m_treeContributors)
        {
            if (c && c->ownsTreeType(treeType))
                return c;
        }
        return nullptr;
    }

    void MxPluginHostImpl::exportPluginsToMotionJsonRoot(QJsonObject& inOutRoot, int modelId) const
    {
        // 原样保留当前机器未安装的扩展，禁止在另存时丢掉其行业数据。
        QJsonObject extRoot=inOutRoot.value("pluginExtensions").toObject();
        for (const auto* p : m_persistenceList)
        {
            if (!p) continue;
            const QString key = p->jsonSectionKey().trimmed();
            extRoot.remove(key);
            const auto* display = dynamic_cast<const MxPluginSdk::IMxModelDisplayPersistence*>(p);
            if (display) inOutRoot.remove(display->displayRootKey());
            if (!p->hasModelData(modelId)) continue;
            if (key.isEmpty())
                continue;
            QJsonObject sec = p->exportModelJson(modelId);
            if (display && sec.contains("display"))
                inOutRoot.insert(display->displayRootKey(), sec.take("display"));
            if (!sec.isEmpty())
                extRoot.insert(key, sec);
        }

        if (extRoot.isEmpty())
            inOutRoot.remove(QStringLiteral("pluginExtensions"));
        else
            inOutRoot.insert(QStringLiteral("pluginExtensions"), extRoot);
    }

    void MxPluginHostImpl::importPluginsFromMotionJsonRoot(const QJsonObject& root, int modelId)
    {
        for (auto* p : m_persistenceList)
        {
            if (p)
                p->clearModel(modelId);
        }
        const QJsonObject extRoot = root.value(QStringLiteral("pluginExtensions")).toObject();
        if (extRoot.isEmpty())
            return;

        for (auto* p : m_persistenceList)
        {
            if (!p)
                continue;
            const QString key = p->jsonSectionKey().trimmed();
            if (!key.isEmpty() && extRoot.contains(key) && extRoot.value(key).isObject())
            {
                auto section = extRoot.value(key).toObject();
                const auto* display = dynamic_cast<const MxPluginSdk::IMxModelDisplayPersistence*>(p);
                if (display && root.contains(display->displayRootKey()))
                    section.insert("display", root.value(display->displayRootKey()));
                p->importModelJson(modelId, section);
            }
        }
    }

    void MxPluginHostImpl::clearAllPluginsModelData(int modelId)
    {
        for (auto* p : m_persistenceList)
        {
            if (p)
                p->clearModel(modelId);
        }
    }

    bool MxPluginHostImpl::registerBodyLoadProvider(const MxPluginSdk::IBodyLoadProvider* provider)
    {
        return MotionOcc::registerBodyLoadProvider(provider);
    }

    QStringList MxPluginHostImpl::motionReferenceUsers(const QString& collection,int id) const
    {
        if (!m_mainWindow || !m_mainWindow->motionWorkbench()) return {};
        return MotionOcc::expressionDependents(m_mainWindow->motionWorkbench()->motionDocument(),collection,id);
    }

    QDialog* MxPluginHostImpl::createToolDialog(const QString& title,QWidget* content)
    {
        auto* dlg=new MechMainWindow::mFramelessDialog(m_mainWindow);
        dlg->setWindowTitle(title);
        dlg->setTitleBarCloseOnly(true);
        dlg->setContentWidget(content);
        return dlg;
    }

    int MxPluginHostImpl::hostApiVersion() const
    {
        return MxPluginSdk::kPluginSdkApiVersion;
    }

    QMainWindow* MxPluginHostImpl::mainWindow() const
    {
        return m_mainWindow;
    }

    MxPluginSdk::UiDesignTokens MxPluginHostImpl::uiTokens() const
    {
        MxPluginSdk::UiDesignTokens t;
        t.controlHeight      = UiMetrics::controlHeight();
        t.baseGap            = UiMetrics::baseG();
        t.rowGap             = UiMetrics::rowGap();
        t.fieldInset         = UiMetrics::fieldInset();
        t.foldSideGap        = UiMetrics::foldSideGap();
        t.bodyFontSize       = UiMetrics::bodyFontSize();
        t.groupTitleFontSize = UiMetrics::groupTitleFontSize();
        t.zoneRadius         = UiMetrics::zoneRadius();
        t.uiFontFamily       = UiMetrics::uiFontFamily();

        t.backgroundHex   = UiPalette::workspaceHex();
        t.surfaceHex      = UiPalette::surfaceHex();
        t.panelHex        = UiPalette::panelHex();
        t.borderHex       = UiPalette::borderHex();
        t.textHex         = UiPalette::textHex();
        t.labelHex        = UiPalette::labelHex();
        t.mutedHex        = UiPalette::mutedHex();
        t.primaryHex      = UiPalette::primaryHex();
        t.selectedHex     = UiPalette::selectedHex();
        t.selectedTextHex = UiPalette::selectedTextHex();
        t.hoverHex        = UiPalette::hoverHex();
        t.errorHex        = UiPalette::errorHex();
        t.warningHex      = UiPalette::warningHex();
        t.successHex      = UiPalette::successHex();
        return t;
    }

    QIcon MxPluginHostImpl::resolveIcon(const QString& iconPathOrResource) const
    {
        const QString clean = iconPathOrResource.trimmed();
        if (clean.isEmpty())
            return QIcon();
        if (clean.startsWith(QLatin1String(":/")) || QFileInfo::exists(clean))
            return QIcon(clean);
        const QString mainRes = QStringLiteral(":/mMainWidgets/Icon/") + clean;
        QIcon ic(mainRes);
        if (!ic.isNull())
            return ic;
        return QIcon(clean);
    }

    void MxPluginHostImpl::registerPluginMetadata(const MxPluginSdk::PluginDescriptor& descriptor)
    {
        if (descriptor.pluginId.trimmed().isEmpty())
            return;
        for (const auto& existing : m_plugins)
        {
            if (existing.pluginId == descriptor.pluginId)
                return;
        }
        m_plugins.push_back(descriptor);
        const QByteArray idUtf8  = descriptor.pluginId.toUtf8();
        const QByteArray verUtf8 = descriptor.version.toUtf8();
        mxHostNotifyDynamicExtensionLoaded(idUtf8.constData(),
                                           verUtf8.isEmpty() ? nullptr : verUtf8.constData());
    }

    void MxPluginHostImpl::registerRibbonBuilder(const QString& moduleId,
                                                 std::function<void()> buildCallback)
    {
        if (moduleId.trimmed().isEmpty() || !buildCallback)
            return;
        auto adapter = std::make_unique<SdkRibbonModuleAdapter>(moduleId, std::move(buildCallback));
        MechCommon::registerWorkbenchModule(adapter.get());
        m_moduleAdapters.push_back(std::move(adapter));
    }

    bool MxPluginHostImpl::registerTreeContributor(MxPluginSdk::IMxPluginTreeContributor* contributor)
    {
        if (!contributor || contributor->treeTypeMin() > contributor->treeTypeMax() || contributor->treeTypeMin() < 20000)
            return false;

        // 强制校验多插件树节点类型号段不发生碰撞（CAE-UI-07）
        for (const auto* existing : m_treeContributors)
        {
            if (!existing)
                continue;
            if (existing == contributor || existing->contributorId() == contributor->contributorId())
                return false;
            const bool overlaps = !(contributor->treeTypeMax() < existing->treeTypeMin() ||
                                    contributor->treeTypeMin() > existing->treeTypeMax());
            if (overlaps)
            {
                appendLog(QStringLiteral("插件树号段冲突：%1 与 %2 的节点类型区间发生重叠，已拒绝重复注册")
                    .arg(contributor->contributorId(), existing->contributorId()));
                return false;
            }
        }
        m_treeContributors.push_back(contributor);
        return true;
    }

    bool MxPluginHostImpl::registerModelPersistence(MxPluginSdk::IMxPluginModelPersistence* persistence)
    {
        if (!persistence || persistence->participantId().trimmed().isEmpty())
            return false;
        for (const auto* existing : m_persistenceList)
        {
            if (existing == persistence || existing->participantId() == persistence->participantId())
                return false;
        }
        m_persistenceList.push_back(persistence);
        auto streamAdapter = std::make_unique<SdkModelStreamAdapter>(persistence);
        MechCommon::registerModelStreamParticipant(streamAdapter.get());
        m_streamAdapters.push_back(std::move(streamAdapter));
        return true;
    }

    void MxPluginHostImpl::registerPanelUneditCallback(std::function<void(bool clearPicked)> callback)
    {
        if (callback)
            MechCommon::registerPanelUneditCallback(std::move(callback));
    }

    void MxPluginHostImpl::ensureRibbonPage(const QString& pageTitle,
                                            bool isPlannedPage,
                                            const QString& insertBeforePage)
    {
        if (!m_mainWindow || pageTitle.trimmed().isEmpty())
            return;
        m_mainWindow->createRibbonPageAt(pageTitle, insertBeforePage);
        if (isPlannedPage)
            m_mainWindow->registerPlannedRibbonPage(pageTitle);
    }

    void MxPluginHostImpl::ensureRibbonGroup(const QString& pageTitle, const QString& groupTitle)
    {
        if (!m_mainWindow || pageTitle.trimmed().isEmpty() || groupTitle.trimmed().isEmpty())
            return;
        if (auto* grp = m_mainWindow->addGroup(pageTitle, groupTitle))
            grp->updateLayout();
    }

    QToolButton* MxPluginHostImpl::addRibbonCommand(const MxPluginSdk::RibbonCommandSpec& spec)
    {
        if (!m_mainWindow || spec.pageTitle.trimmed().isEmpty() || spec.groupTitle.trimmed().isEmpty())
            return nullptr;

        MechMainWindow::RibbonPage* page = m_mainWindow->createRibbonPage(spec.pageTitle);
        if (!page)
            return nullptr;

        MechMainWindow::mGroupWidget* targetGrp = nullptr;
        for (auto* g : page->groups())
        {
            if (g && g->m_groupTitleLabel_ && g->m_groupTitleLabel_->text() == spec.groupTitle)
            {
                targetGrp = g;
                break;
            }
        }
        if (!targetGrp)
            targetGrp = m_mainWindow->addGroup(spec.pageTitle, spec.groupTitle);
        if (!targetGrp)
            return nullptr;

        QToolButton* btn = targetGrp->addToolBtn(
            spec.text,
            QString(),
            spec.row,
            spec.col,
            spec.isLarge ? 2 : 1,
            1,
            spec.isLarge ? QSize(28, 28) : QSize(18, 18));
        if (!btn)
            return nullptr;

        QString imgPath = spec.iconPath.trimmed();
        if (!imgPath.isEmpty() && !imgPath.startsWith(QLatin1String(":/")) && !QFileInfo::exists(imgPath))
            imgPath = QStringLiteral(":/mMainWidgets/Icon/") + imgPath;

        QString effTip = spec.tooltip.trimmed();
        if (effTip.isEmpty())
        {
            effTip = spec.isPlanned
                ? QStringLiteral("%1 · 规划功能，当前版本暂未开放").arg(spec.text)
                : spec.text;
        }

        m_mainWindow->setQToolButton(
            btn,
            spec.text,
            imgPath,
            effTip,
            spec.isLarge ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonTextBesideIcon);

        if (!spec.commandId.isEmpty())
            btn->setProperty("mxPluginCommandId", spec.commandId);

        if (spec.isPlanned)
        {
            btn->setEnabled(false);
            m_mainWindow->registerPlannedRibbonWidget(btn, targetGrp);
        }
        else if (spec.onTriggered)
        {
            QObject::connect(btn, &QToolButton::clicked, btn, spec.onTriggered);
        }

        targetGrp->updateLayout();
        page->updateMenuGeometry();
        return btn;
    }

    void MxPluginHostImpl::switchToRibbonPage(const QString& pageTitle)
    {
        if (m_mainWindow && !pageTitle.isEmpty())
            m_mainWindow->switchToPage(pageTitle);
    }

    QAction* MxPluginHostImpl::addFileImportAction(const QString& text,
                                                   const QString& iconPath,
                                                   std::function<void()> onTriggered)
    {
        if (!m_mainWindow || !m_mainWindow->fileImportMenu() || text.trimmed().isEmpty())
            return nullptr;
        QAction* act = m_mainWindow->fileImportMenu()->addAction(resolveIcon(iconPath), text);
        if (act && onTriggered)
            QObject::connect(act, &QAction::triggered, m_mainWindow, std::move(onTriggered));
        return act;
    }

    QAction* MxPluginHostImpl::addFileExportAction(const QString& text,
                                                   const QString& iconPath,
                                                   std::function<void()> onTriggered)
    {
        if (!m_mainWindow || !m_mainWindow->fileExportMenu() || text.trimmed().isEmpty())
            return nullptr;
        QAction* act = m_mainWindow->fileExportMenu()->addAction(resolveIcon(iconPath), text);
        if (act && onTriggered)
            QObject::connect(act, &QAction::triggered, m_mainWindow, std::move(onTriggered));
        return act;
    }

    MxPluginSdk::IMxActionPanelHandle* MxPluginHostImpl::createActionPanel(const QString& panelTitle,
                                                                           const QString& objectName,
                                                                           bool showHeaderBar,
                                                                           bool showCommitBar,
                                                                           bool showApplyButton)
    {
        auto* panel = new MxUi::MxActionPanelFrame(panelTitle, showApplyButton);
        if (!objectName.isEmpty())
            panel->setObjectName(objectName);
        panel->setHeaderBarVisible(showHeaderBar);
        panel->setCommitBarVisible(showCommitBar);
        if (panel->okButton())
            panel->okButton()->setToolTip(QStringLiteral("校验并保存当前参数且收起面板"));
        if (panel->applyButton())
            panel->applyButton()->setToolTip(QStringLiteral("保存当前参数并保持面板开启以便连续设置"));
        if (panel->cancelButton())
            panel->cancelButton()->setToolTip(QStringLiteral("放弃未提交的修改并退出当前面板"));
        return new ActionPanelHandleImpl(panel);
    }

    MxPluginSdk::IMxNumberEditHandle* MxPluginHostImpl::createNumberEdit(double initialValue,
                                                                         const QString& unitText,
                                                                         bool nonNegative,
                                                                         QWidget* parent)
    {
        auto* ed = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard, parent);
        ed->setNonNegative(nonNegative);
        if (!unitText.isEmpty())
            ed->setUnit(unitText);
        ed->setValue(initialValue);
        ed->setFixedHeight(UiMetrics::controlHeight());
        ed->setMinimumWidth(48);
        ed->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        return new NumberEditHandleImpl(ed);
    }

    QComboBox* MxPluginHostImpl::createCompactCombo(QWidget* parent)
    {
        auto* cmb = new QComboBox(parent);
        cmb->setFixedHeight(UiMetrics::controlHeight());
        cmb->setMinimumWidth(48);
        cmb->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        cmb->setMinimumContentsLength(4);
        cmb->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        return cmb;
    }

    QLineEdit* MxPluginHostImpl::createCompactLineEdit(const QString& initialText,
                                                       const QString& placeholder,
                                                       QWidget* parent)
    {
        auto* ed = new QLineEdit(initialText, parent);
        if (!placeholder.isEmpty())
            ed->setPlaceholderText(placeholder);
        ed->setFixedHeight(UiMetrics::controlHeight());
        ed->setMinimumWidth(48);
        ed->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        return ed;
    }

    void MxPluginHostImpl::styleActionButton(QPushButton* button, bool isPrimary)
    {
        if (!button)
            return;
        button->setFixedHeight(UiMetrics::controlHeight());
        button->setMinimumWidth(44);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        if (isPrimary)
        {
            button->setProperty("mxBtnNoTheme", true);
            button->setStyleSheet(QStringLiteral(
                "QPushButton { background-color:%1; color:%2; border:1px solid %1; border-radius:%3px;"
                " padding:0 8px; font-size:%4px; font-weight:600; }"
                "QPushButton:hover { background-color:%5; border-color:%5; }"
                "QPushButton:disabled { background-color:%6; color:%7; border-color:%8; }")
                .arg(UiPalette::primaryHex(),
                     UiPalette::onActionHex())
                .arg(UiMetrics::zoneRadius())
                .arg(UiMetrics::bodyFontSize())
                .arg(UiPalette::actionHoverHex(),
                     UiPalette::panelHex(),
                     UiPalette::disabledHex(),
                     UiPalette::borderHex()));
        }
        else
        {
            button->setObjectName(QStringLiteral("mxActionBtn"));
        }
    }

    MxPluginSdk::IMxBodyPickerHandle* MxPluginHostImpl::createBodyPicker(MxPluginSdk::PluginBodyRole role,
                                                                         const QString& emptyText,
                                                                         int initialBodyId,
                                                                         bool excludeFixed,
                                                                         QWidget* parent)
    {
        MxMotionUi::MxMotionWorkbench* wb = m_mainWindow ? m_mainWindow->motionWorkbench() : nullptr;
        MxMotionUi::BodyPickerRole hostRole = MxMotionUi::BodyPickerRole::ActionPrimary;
        if (role == MxPluginSdk::PluginBodyRole::BaseSecondary)
            hostRole = MxMotionUi::BodyPickerRole::BaseSecondary;
        else if (role == MxPluginSdk::PluginBodyRole::ReferenceAux)
            hostRole = MxMotionUi::BodyPickerRole::ReferenceAux;

        auto* picker = new MxMotionUi::MxMotionBodyPickerWidget(
            wb, hostRole, emptyText, initialBodyId, excludeFixed, parent);
        return new BodyPickerHandleImpl(picker);
    }

    MxPluginSdk::IMxPointPickerHandle* MxPluginHostImpl::createPointPicker(const QString& groupTitle,
                                                                           const QString& pickLabelText,
                                                                           QWidget* parent)
    {
        auto* picker = new MxUi::MxPointPickerWidget(groupTitle, pickLabelText, parent);
        return new PointPickerHandleImpl(picker);
    }

    MxPluginSdk::IMxDirectionPickerHandle* MxPluginHostImpl::createDirectionPicker(const QString& groupTitle,
                                                                                   QWidget* parent)
    {
        auto* picker = new MxUi::MxDirectionPickerWidget(groupTitle, false, QStringLiteral("大小:"), QString(), parent);
        return new DirectionPickerHandleImpl(picker);
    }

    void MxPluginHostImpl::showPanelInInspectorDock(MxPluginSdk::IMxActionPanelHandle* panel)
    {
        if (!m_mainWindow || !panel || !panel->widget())
            return;
        m_mainWindow->setMainWidget(panel->widget());
        m_mainWindow->activatePanelDock();
    }

    void MxPluginHostImpl::closeActiveInspectorPanel()
    {
        if (m_mainWindow)
            m_mainWindow->unEditInfoWindow();
    }

    QWidget* MxPluginHostImpl::activeInspectorPanelWidget() const
    {
        return m_mainWindow ? m_mainWindow->mainWidget() : nullptr;
    }

    void MxPluginHostImpl::requestTreeRefresh()
    {
        if (m_mainWindow)
            m_mainWindow->refreshAssemblyTree();
    }

    bool MxPluginHostImpl::updatePluginTreeItemInPlace(int treeType,
                                                       int entityId,
                                                       const QString& newTitle,
                                                       const QString& newBadge,
                                                       const QString& newWarning,
                                                       int checkedState)
    {
        if (!m_mainWindow || !m_mainWindow->modelBrowser())
            return false;
        return m_mainWindow->modelBrowser()->updatePluginTreeItemInPlace(
            treeType, entityId, newTitle, newBadge, newWarning, checkedState);
    }

    bool MxPluginHostImpl::selectPluginTreeItem(int treeType, int entityId)
    {
        if (!m_mainWindow || !m_mainWindow->modelBrowser())
            return false;
        return m_mainWindow->modelBrowser()->selectPluginTreeItem(treeType, entityId);
    }

    QVector<MxPluginSdk::MotionBodySummary> MxPluginHostImpl::listMotionBodies() const
    {
        QVector<MxPluginSdk::MotionBodySummary> out;
        if (!m_mainWindow || !m_mainWindow->motionWorkbench())
            return out;

        const auto& doc = m_mainWindow->motionWorkbench()->motionDocument();
        for (const auto& v : doc.collection(QStringLiteral("bodies")))
        {
            const QJsonObject o = v.toObject();
            MxPluginSdk::MotionBodySummary b;
            b.bodyId         = o.value(QStringLiteral("id")).toInt(-1);
            b.name           = o.value(QStringLiteral("name")).toString(QStringLiteral("运动体_%1").arg(b.bodyId + 1));
            b.isFixed        = o.value(QStringLiteral("isFixed")).toBool(false);
            b.massKg         = o.value(QStringLiteral("mass")).toDouble(1.0);
            b.centerOfMassMm = vec3FromJsonVal(o.value(QStringLiteral("centerOfMass")));
            for (int pid : doc.bodyPartBindings.value(b.bodyId))
            {
                if (pid > 0)
                    b.partNodeIds.push_back(static_cast<uint32_t>(pid));
            }
            out.push_back(std::move(b));
        }
        return out;
    }

    QVector<MxPluginSdk::MotionJointSummary> MxPluginHostImpl::listMotionJoints() const
    {
        QVector<MxPluginSdk::MotionJointSummary> out;
        if (!m_mainWindow || !m_mainWindow->motionWorkbench())
            return out;

        const auto& doc = m_mainWindow->motionWorkbench()->motionDocument();
        for (const auto& v : doc.collection(QStringLiteral("joints")))
        {
            const QJsonObject o = v.toObject();
            MxPluginSdk::MotionJointSummary j;
            j.jointId      = o.value(QStringLiteral("id")).toInt(-1);
            j.name         = o.value(QStringLiteral("name")).toString(QStringLiteral("运动副_%1").arg(j.jointId + 1));
            j.jointType    = o.value(QStringLiteral("jointType")).toString(QStringLiteral("Revolute"));
            j.actionBodyId = o.value(QStringLiteral("actionBodyId")).toInt(-1);
            j.baseBodyId   = o.value(QStringLiteral("baseBodyId")).toInt(-1);
            j.originMm     = vec3FromJsonVal(o.value(QStringLiteral("origin")));
            j.axis         = vec3FromJsonVal(o.value(QStringLiteral("axis")), QVector3D(0, 0, 1));
            out.push_back(std::move(j));
        }
        return out;
    }

    QJsonObject MxPluginHostImpl::motionDocumentRootJson() const
    {
        if (!m_mainWindow || !m_mainWindow->motionWorkbench())
            return QJsonObject();
        return m_mainWindow->motionWorkbench()->motionDocument().root;
    }

    int MxPluginHostImpl::upsertMotionEntity(const QString& collection,
                                             const QJsonObject& entityObj,
                                             const QString& undoTitle)
    {
        if (!m_mainWindow || !m_mainWindow->motionWorkbench() || collection.trimmed().isEmpty())
            return -1;

        auto* wb = m_mainWindow->motionWorkbench();
        MotionOcc::NativeMotionDocument next = wb->motionDocument();
        QJsonObject row = entityObj;
        if (!row.contains(QStringLiteral("id")) || row.value(QStringLiteral("id")).toInt(-1) < 0)
            row[QStringLiteral("id")] = MxMotionCore::MxNextMotionBridge::allocateEntityId(next, collection);
        MotionOcc::completeNativeTypedRecord(row, collection, next);
        const int id = MxMotionCore::MxNextMotionBridge::upsertEntity(next, collection, row);
        wb->commitMotionDocument(std::move(next),
                                 undoTitle.isEmpty() ? QStringLiteral("更新多体对象") : undoTitle);
        return id;
    }

    bool MxPluginHostImpl::removeMotionEntity(const QString& collection, int entityId)
    {
        if (!m_mainWindow || !m_mainWindow->motionWorkbench() || entityId < 0)
            return false;
        return m_mainWindow->motionWorkbench()->deleteMotionEntityWithCleanup(collection, entityId);
    }

    bool MxPluginHostImpl::buildParameterizedDrivetrainTemplate(int templateKind,
                                                                const QVector<double>& params,
                                                                QString* outError)
    {
        if (!m_mainWindow || !m_mainWindow->motionWorkbench())
        {
            if (outError)
                *outError = QStringLiteral("宿主多体工作台尚未就绪");
            return false;
        }
        return m_mainWindow->motionWorkbench()->buildParameterizedDrivetrainTemplate(templateKind, params, outError);
    }

    void MxPluginHostImpl::highlightBodiesInViewport(int actionBodyId, int baseBodyId, int extraRefBodyId)
    {
        if (m_mainWindow && m_mainWindow->motionWorkbench())
        {
            m_mainWindow->motionWorkbench()->highlightDualBodiesInViewport(
                actionBodyId, baseBodyId,
                QColor(228, 58, 58, 122),
                QColor(36, 128, 255, 122),
                extraRefBodyId);
        }
    }

    void MxPluginHostImpl::selectModelSurface(const QString& owner,int entityId)
    {
        auto* bench=m_mainWindow?m_mainWindow->motionWorkbench():nullptr;
        auto* state=bench?bench->hostBindings().selectionState:nullptr;
        if(!state || (entityId<0 && owner!=state->selectedSymbolOwner))return;
        if(state->selectedSymbolOwner!=owner || state->selectedSymbolId!=entityId)state->showSelectedSurfaceGrid=false;
        state->selectedSymbolOwner=owner;
        state->selectedSymbolId=entityId;
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxPluginHostImpl::replaceModelSurfaces(const QString& owner,const QVector<MxPluginSdk::ModelSurface>& surfaces)
    {
        auto* bench=m_mainWindow?m_mainWindow->motionWorkbench():nullptr;
        auto* state=bench?bench->hostBindings().selectionState:nullptr;
        if(!state)return;
        auto& symbols=state->modelSymbols;
        const bool emptyScene=symbols.empty() && bench->hostBindings().assemblyDoc &&
            bench->hostBindings().assemblyDoc->totalLeafInstanceCount()==0;
        std::unordered_map<int,QMatrix4x4> poses;
        for(const auto& s:symbols)if(s.bodyId>=0)poses[s.bodyId]=s.pose;
        symbols.erase(std::remove_if(symbols.begin(),symbols.end(),
            [&](const auto& s){return s.owner==owner;}),symbols.end());
        for(const auto& input:surfaces) {
            const int cols=input.columns;
            const auto& pts=input.points;
            if(pts.isEmpty() || pts.size()>65536 || (cols==0 ? pts.size()%2!=0 :
                cols<2 || pts.size()%cols || pts.size()/cols<2))continue;
            if(std::any_of(pts.begin(),pts.end(),[](const QVector3D& p){
                return !qIsFinite(p.x()) || !qIsFinite(p.y()) || !qIsFinite(p.z());
            }))continue;
            auto& s=symbols.emplace_back();
            s.owner=owner;s.entityId=input.entityId;s.bodyId=input.bodyId;
            if(poses.count(s.bodyId))s.pose=poses.at(s.bodyId);
            for(const auto& p:pts)s.bounds.expand(p);
            auto line=[&](int a,int b,bool border) {
                auto& lines=border?s.outline:s.grid;
                const uint32_t color=!cols?0xff886424u:border?0xff5f542eu:0x885f542eu;
                for(int i:{a,b})lines.push_back({pts[i].x(),pts[i].y(),pts[i].z(),color,0.f,0.f});
            };
            if(!cols) {
                for(int i=0;i<pts.size();i+=2)line(i,i+1,true);
                continue;
            }
            const int rows=pts.size()/cols;
            const int dx=std::max(1,(cols-1)/14),dy=std::max(1,(rows-1)/6);
            s.vertices.reserve(pts.size());
            s.indices.reserve((rows-1)*(cols-1)*6);
            for(int j=0;j<rows;++j)for(int i=0;i<cols;++i) {
                const int a=j*cols+i,b=a+cols;
                const auto& p=pts[a];
                const auto n=QVector3D::normal(pts[a+(i+1<cols)]-pts[a-(i>0)],
                    pts[a+(j+1<rows?cols:0)]-pts[a-(j>0?cols:0)]);
                s.vertices.push_back({p.x(),p.y(),p.z(),n.x(),n.y(),n.z(),0xffffffffu,0.f,0.f});
                if(i+1<cols && j+1<rows)
                    for(int k:{a,a+1,b+1,a,b+1,b})s.indices.push_back(uint16_t(k));
                const bool endRow=j==0 || j+1==rows,endCol=i==0 || i+1==cols;
                if(i+1<cols && (endRow || j%dy==0))line(a,a+1,endRow);
                if(j+1<rows && (endCol || i%dx==0))line(a,b,endCol);
            }
        }
        // 回放中重载插件数据后，新建轮胎需要当前帧的位姿，不能回到初始坐标。
        if(!symbols.empty() && state->postState && state->postState->postAnimationActive && poses.empty())
            bench->syncViewportSymbolsAndPostFrame();
        if(emptyScene && !symbols.empty())fitAllViewports();
        else MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxPluginHostImpl::previewPanelSurface(int columns,const QVector<QVector3D>& points)
    {
        auto* bench=m_mainWindow?m_mainWindow->motionWorkbench():nullptr;
        auto* state=bench?bench->hostBindings().selectionState:nullptr;
        if(!state)return;
        auto& preview=state->featurePreview;
        // 特征预览被其他编辑器接管时，不覆盖它的几何。
        state->showSelectedSurfaceGrid=false;
        constexpr int surfaceStyle=4;
        if(preview.active && preview.booleanPreviewStyle!=surfaceStyle)return;
        preview.clear();
        MxRender::MxBgfxContext::instance().requestFrame();
        if(columns<2 || points.size()>65536 || points.size()%columns!=0 || points.size()/columns<2)return;
        for(const auto& v:points)
            if(!qIsFinite(v.x()) || !qIsFinite(v.y()) || !qIsFinite(v.z()))return;
        const int rows=points.size()/columns;
        // 打开原对象时保留带深度的选中实体，仅在网格变化后切换为临时预览。
        for(const auto& s:state->modelSymbols) {
            if(!state->symbolSelected(s) || s.vertices.size()!=size_t(points.size()) ||
                s.indices.size()!=size_t(6*(rows-1)*(columns-1)))continue;
            if(std::equal(points.cbegin(),points.cend(),s.vertices.cbegin(),[](const auto& p,const auto& v){
                return p==QVector3D(v.px,v.py,v.pz);
            })){
                state->showSelectedSurfaceGrid=true;
                return;
            }
        }
        preview.active=true;preview.booleanPreviewStyle=surfaceStyle;
        auto line=[&](const QVector3D& a,const QVector3D& b,bool border) {
            const uint32_t color=border?0xf5996a11u:0xb0b88b44u;
            for(auto pt:{a,b})preview.edgeLines.push_back({pt.x(),pt.y(),pt.z(),color,0.f,0.f});
        };
        auto triangle=[&](const QVector3D& a,const QVector3D& b,const QVector3D& c) {
            const auto n=QVector3D::normal(b-a,c-a);
            for(auto pt:{a,b,c})preview.solidTris.push_back({pt.x(),pt.y(),pt.z(),n.x(),n.y(),n.z(),0xffffffff,0.f,0.f});
        };
        const int columnStep=std::max(1,(columns-1)/14),rowStep=std::max(1,(rows-1)/6);
        for(int j=0;j<rows;++j)for(int i=0;i<columns;++i) {
            const int a=j*columns+i,b=a+columns;
            if(i+1<columns && j+1<rows) {
                triangle(points[a],points[a+1],points[b+1]);
                triangle(points[a],points[b+1],points[b]);
            }
            const bool endRow=j==0 || j+1==rows,endCol=i==0 || i+1==columns;
            if(i+1<columns && (endRow || j%rowStep==0))line(points[a],points[a+1],endRow);
            if(j+1<rows && (endCol || i%columnStep==0))line(points[a],points[b],endCol);
        }
    }

    void MxPluginHostImpl::setViewportTransientMarkers(const QVector<MxPluginSdk::PluginPointMarker3D>& points,
                                                       const QVector<MxPluginSdk::PluginDirectionMarker3D>& directions)
    {
        if (!m_mainWindow || !m_mainWindow->motionWorkbench())
            return;
        std::vector<MxRender::TransientPointMarker3D> hostPts;
        hostPts.reserve(static_cast<std::size_t>(points.size()));
        for (const auto& p : points)
        {
            MxRender::TransientPointMarker3D hp;
            hp.worldPos = p.worldPos;
            hp.color    = p.color;
            hp.radiusPx = p.radiusPx;
            hostPts.push_back(std::move(hp));
        }
        std::vector<MxRender::TransientDirectionMarker3D> hostDirs;
        hostDirs.reserve(static_cast<std::size_t>(directions.size()));
        for (const auto& d : directions)
        {
            const QVector3D normDir = (d.worldDir.lengthSquared() > 1.0e-8f)
                ? d.worldDir.normalized()
                : QVector3D(0.0f, 0.0f, 1.0f);
            MxRender::TransientDirectionMarker3D hd;
            hd.worldStart    = d.worldOrigin;
            hd.worldEnd      = d.worldOrigin + normDir * 36.0f;
            hd.color         = d.color;
            hd.drawArrowHead = true;
            hostDirs.push_back(std::move(hd));
        }
        m_mainWindow->motionWorkbench()->setPanelTransientMarkers(hostPts, hostDirs);
    }

    void MxPluginHostImpl::clearViewportTransientHighlights()
    {
        if (m_mainWindow && m_mainWindow->motionWorkbench())
            m_mainWindow->motionWorkbench()->clearPanelTransientHighlights();
    }

    void MxPluginHostImpl::fitAllViewports()
    {
        if (!m_mainWindow)
            return;
        if (auto* vp = m_mainWindow->primaryViewport())
            vp->fitAll();
        if (auto* vp2 = m_mainWindow->secondaryViewport())
            vp2->fitAll();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxPluginHostImpl::requestViewportFrame()
    {
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxPluginHostImpl::pushUndoCommand(const QString& title,
                                           std::function<void()> redoFn,
                                           std::function<void()> undoFn)
    {
        if (!m_mainWindow || !redoFn || !undoFn)
            return;
        m_mainWindow->undoStack().push(title, std::move(redoFn), std::move(undoFn));
    }

    void MxPluginHostImpl::appendLog(const QString& message)
    {
        if (m_mainWindow)
            m_mainWindow->appendLog(message);
    }

    void MxPluginHostImpl::appendDiagnostic(const QString& severity,
                                            const QString& moduleName,
                                            const QString& targetName,
                                            const QString& detail)
    {
        if (!m_mainWindow || !m_mainWindow->outputInfoWindow())
            return;
        MxUi::MxStructuredOutputEntry entry;
        entry.type    = (severity == QLatin1String("错误")) ? QStringLiteral("错误") : QStringLiteral("警告");
        entry.module  = moduleName;
        entry.object  = targetName;
        entry.explain = detail;
        m_mainWindow->outputInfoWindow()->addNormalInfoEntry(entry);
    }

    void MxPluginHostImpl::setStatusBanner(const QString& statusText)
    {
        if (m_mainWindow)
            m_mainWindow->workspaceSession().setStatus(statusText);
    }

    void MxPluginHostImpl::showFramelessInfo(const QString& title, const QString& message)
    {
        if (qApp && qApp->property("mxmotion_silent_ui").toBool())
            return;
        MechMainWindow::mFramelessMessageBox::information(m_mainWindow, title, message);
    }

    void MxPluginHostImpl::showFramelessWarning(const QString& title, const QString& message)
    {
        if (qApp && qApp->property("mxmotion_silent_ui").toBool())
            return;
        MechMainWindow::mFramelessMessageBox::warning(m_mainWindow, title, message);
    }

    QString MxPluginHostImpl::promptFramelessText(const QString& windowTitle,
                                                  const QString& fieldLabel,
                                                  const QString& currentText,
                                                  bool* outAccepted)
    {
        if (outAccepted)
            *outAccepted = false;
        if (qApp && qApp->property("mxmotion_silent_ui").toBool())
            return currentText;

        MechMainWindow::mFramelessDialog dlg(m_mainWindow);
        dlg.setWindowTitle(windowTitle);
        dlg.setTitleBarCloseOnly(true);

        auto* content = new QWidget(&dlg);
        auto* rootLay = new QVBoxLayout(content);
        const int pad = UiMetrics::fieldInset() + 4;
        rootLay->setContentsMargins(pad, pad, pad, pad);
        rootLay->setSpacing(UiMetrics::rowGap() + 4);

        auto* rowLay = new QHBoxLayout();
        rowLay->setSpacing(UiMetrics::rowGap());
        auto* lbl = new QLabel(fieldLabel, content);
        auto* ed  = new QLineEdit(currentText, content);
        ed->setFixedHeight(UiMetrics::controlHeight());
        ed->setMinimumWidth(220);
        ed->selectAll();
        rowLay->addWidget(lbl);
        rowLay->addWidget(ed, 1);
        rootLay->addLayout(rowLay);

        auto* btnLay = new QHBoxLayout();
        btnLay->addStretch(1);
        auto* btnCancel = new QPushButton(QStringLiteral("取消"), content);
        auto* btnOk     = new QPushButton(QStringLiteral("确定"), content);
        btnCancel->setToolTip(QStringLiteral("取消修改并关闭窗口"));
        btnOk->setToolTip(QStringLiteral("确认输入并应用"));
        styleActionButton(btnCancel, false);
        styleActionButton(btnOk, true);
        btnCancel->setFixedWidth(68);
        btnOk->setFixedWidth(68);
        btnLay->addWidget(btnCancel);
        btnLay->addWidget(btnOk);
        rootLay->addLayout(btnLay);

        QObject::connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);
        QObject::connect(btnOk, &QPushButton::clicked, &dlg, &QDialog::accept);
        QObject::connect(ed, &QLineEdit::returnPressed, &dlg, &QDialog::accept);

        dlg.setContentWidget(content);
        MechMainWindow::ThemeManager::instance()->applyDialogTheme(content);
        styleActionButton(btnOk, true);

        if (dlg.exec() == QDialog::Accepted)
        {
            if (outAccepted)
                *outAccepted = true;
            return ed->text().trimmed();
        }
        return currentText;
    }
} // namespace MxPlugin
