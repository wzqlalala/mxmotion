#pragma once

#include "GeoKernel/MxAssemblyDocument.h"
#include "RenderBgfx/MxBgfxContext.h"

#include "mCalcLineEdit.h"
#include "mFoldSection.h"
#include "mGroupBox.h"
#include "mParamPanelBase.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStyleOptionFrame>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVector3D>
#include <QWidget>

#include <functional>
#include <vector>

namespace MxUi
{
    // 保留编辑器的实际输入和单位边距，只在失焦绘制时压缩数值。
    bool paintFittedNumbers(QLineEdit* edit, const QStyleOptionFrame& frame, const QStringList& numbers);

    // =========================================================================
    // 1. 全局视口拾取目标互斥路由器（对标 mPickWidgetController 互斥激活协议）
    // =========================================================================
    class MxPickTargetHub final : public QObject
    {
        Q_OBJECT
    public:
        using PickCallback = std::function<bool(const MxGeo::MxAssemblyDocument& doc,
                                                const MxGeo::SmartPickHit& hit,
                                                float explosionFactor)>;
        using DeactivateCallback = std::function<void()>;

        static MxPickTargetHub& instance();

        void bindSceneSelection(MxRender::SceneSelectionState* selState)
        {
            m_selState = selState;
        }
        bool hasSceneSelection() const { return m_selState != nullptr; }

        void setViewportFilterSync(std::function<void(MxRender::PickFilterMode)> filterSync)
        {
            m_filterSync = std::move(filterSync);
        }

        // 多拾取控件“激活态拾取高亮 vs 非激活态临时高亮”实时联动快照协议
        struct PickerHighlightSnapshot
        {
            std::vector<MxGeo::SmartPickHit> pickedTopoHits;
            // 当同控件内部有子槽位时（如方向控件“起点-终点”仅激活起点，终点走临时高亮）
            std::vector<MxGeo::SmartPickHit> extraTempTopoHits;
            QColor inactiveTempColor{56, 148, 236};
            QColor activeSurfaceColor;
            QColor activeEdgeColor;
            bool showTempTopoWhenInactive = true;
            // 运动体拾取控件专用：以角色语义色直接渲染真实三维实体表面高亮（动作体=红、基本体=蓝、参考体=青绿，激活态强化亮度并点亮特征边）
            bool partAsRoleSurface = false;
            bool tempPartAsWireBox = false;
            bool hasActivePoint = false;
            QVector3D activePointWorld{0.0f, 0.0f, 0.0f};
        };
        using HighlightProvider = std::function<PickerHighlightSnapshot()>;

        void registerHighlightContributor(QObject* owner, HighlightProvider provider);
        void unregisterHighlightContributor(const QObject* owner);
        void clearContributorsInSubtree(const QObject* subtreeRoot);
        bool hasRegisteredContributors() const { return !m_contributors.empty(); }
        void syncViewportPickerHighlights();

        struct SavedSession
        {
            QPointer<QObject> owner;
            PickCallback onPick;
            DeactivateCallback onDeactivate;
            MxRender::PickFilterMode filter = MxRender::PickFilterMode::SmartAll;
            bool isValid() const { return !owner.isNull() && static_cast<bool>(onPick); }
        };

        void activateReceiver(QObject* owner,
                              PickCallback onPick,
                              DeactivateCallback onDeactivate = {},
                              MxRender::PickFilterMode preferredFilter = MxRender::PickFilterMode::SmartAll);

        void deactivateReceiver(const QObject* owner);
        void clearActiveReceiver();
        QObject* activeOwner() const { return m_activeOwner.data(); }
        MxRender::PickFilterMode activeFilter() const { return m_activeFilter; }
        bool isOwnedBySubtree(const QObject* subtreeRoot) const;
        void clearReceiverIfOwnedBySubtree(const QObject* subtreeRoot);
        SavedSession detachIfOwnedBySubtree(const QObject* subtreeRoot);
        void restoreDetachedSession(SavedSession&& session);
        bool isActiveOwner(const QObject* owner) const { return m_activeOwner.data() == owner && owner != nullptr; }
        bool hasActiveReceiver() const { return !m_activeOwner.isNull() && static_cast<bool>(m_onPick); }

        bool dispatchViewportHit(const MxGeo::MxAssemblyDocument& doc,
                                 const MxGeo::SmartPickHit& hit,
                                 float explosionFactor);

    private:
        explicit MxPickTargetHub(QObject* parent = nullptr) : QObject(parent) {}

        QPointer<QObject> m_activeOwner;
        PickCallback m_onPick;
        DeactivateCallback m_onDeactivate;
        MxRender::PickFilterMode m_activeFilter = MxRender::PickFilterMode::SmartAll;
        std::function<void(MxRender::PickFilterMode)> m_filterSync;
        MxRender::SceneSelectionState* m_selState = nullptr;
        struct ContributorEntry
        {
            QPointer<QObject> owner;
            HighlightProvider provider;
        };
        std::vector<ContributorEntry> m_contributors;
        std::vector<uint32_t> m_contributorBoxNodes;
        std::vector<uint32_t> m_contributorSurfaceNodes;
    };

    // =========================================================================
    // 2. 标准参数面板宿主框架（继承 MechMainWindow::mPanelBase，带标题条与 确定/应用/取消 栏）
    // =========================================================================
    class MxActionPanelFrame : public MechMainWindow::mPanelBase
    {
        Q_OBJECT
    public:
        explicit MxActionPanelFrame(const QString& panelTitle,
                                    bool showApplyButton = true,
                                    QWidget* parent = nullptr);
        ~MxActionPanelFrame() override;

        void setPanelHeaderTitle(const QString& title);
        QWidget* bodyWidget() const { return m_bodyHost; }
        QVBoxLayout* bodyLayout() const { return m_bodyLayout; }
        void addSection(MechMainWindow::FoldSection* section);

        // 提交与取消回调：onCommit 返回 true 表示校验通过；点击“确定”将在成功后自动退出面板，点击“应用”保持面板开启
        void setCommitCallbacks(std::function<bool(bool isOkClose)> onCommit,
                                std::function<void()> onCancel = {});

        // 面板销毁或切出时的清理钩子（自动清理半透明预览、部件表面异色高亮与拾取器会话）
        void setTeardownCallback(std::function<void()> onTeardown);
        void notifyTeardown() { runTeardownOnce(); }

        QPushButton* addExtraActionButton(const QString& text, std::function<void()> onClick);
        QPushButton* okButton() const { return m_okBtn; }
        QPushButton* applyButton() const { return m_applyBtn; }
        QPushButton* cancelButton() const { return m_cancelBtn; }

        void setHeaderBarVisible(bool visible);
        void setCommitBarVisible(bool visible);

    protected:
        void hideEvent(QHideEvent* event) override;
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        void runTeardownOnce();

        QWidget* m_headerBar = nullptr;
        QLabel* m_headerTitleLbl = nullptr;
        QScrollArea* m_scrollArea = nullptr;
        QWidget* m_bodyHost = nullptr;
        QVBoxLayout* m_bodyLayout = nullptr;
        QWidget* m_commitBar = nullptr;
        QHBoxLayout* m_commitLayout = nullptr;
        QPushButton* m_okBtn = nullptr;
        QPushButton* m_applyBtn = nullptr;
        QPushButton* m_cancelBtn = nullptr;

        std::function<bool(bool)> m_onCommit;
        std::function<void()> m_onCancel;
        std::function<void()> m_onTeardown;
        bool m_tornDown = false;
        bool m_headerExplicitlySet = false;
    };

    // =========================================================================
    // 3. 运动体已分配部件多选列表控件（1:1 还原 mMotionBodyPanel“运动体对象”分组）
    //    多选 QListWidget + 右侧竖排 4 枚图标按钮（全部/增加/减少/清空）+ 双色三维表面实时高亮
    // =========================================================================
    class MxPartAssignmentWidget : public QWidget
    {
        Q_OBJECT
    public:
        explicit MxPartAssignmentWidget(const MxGeo::MxAssemblyDocument* doc,
                                        MxRender::SceneSelectionState* selState,
                                        QWidget* parent = nullptr);
        ~MxPartAssignmentWidget() override;

        void setAssignedNodeIds(const std::vector<uint32_t>& nodeIds);
        std::vector<uint32_t> assignedNodeIds() const;

        void activatePickSession();
        void deactivatePickSession();
        void clearSurfaceHighlights();
        void refreshSurfaceHighlights();

        QListWidget* listWidget() const { return m_listAssignPart; }

    signals:
        void assignedPartsChanged();
        void pickSessionActivated();

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        void updateActiveBorderStyle(bool active);
        void addAllLeafParts();
        void openInlineCompleterAddRow();
        void removeSelectedParts();
        void clearAllParts();
        void toggleOrAddPartFromViewport(uint32_t nodeId);

        const MxGeo::MxAssemblyDocument* m_doc = nullptr;
        MxRender::SceneSelectionState* m_selState = nullptr;
        QListWidget* m_listAssignPart = nullptr;
        QToolButton* m_btnAllPart = nullptr;
        QToolButton* m_btnAddPart = nullptr;
        QToolButton* m_btnReducePart = nullptr;
        QToolButton* m_btnClearPart = nullptr;
        QLineEdit* m_inlineSearchEdit = nullptr;
        bool m_pickActive = false;
    };

    // =========================================================================
    // 4. 空间点坐标拾取复合控件（1:1 还原 mPointPickerWidget：请选择框 + 逗号分隔 x, y, z 单行框）
    // =========================================================================
    class MxPointPickerWidget : public QWidget
    {
        Q_OBJECT
    public:
        enum class OriginSnapMode
        {
            ArcOrAxisCenter = 0, // 圆心 / 回转轴心智能吸附
            GeometricCenter = 1  // 所选拓扑/部件几何中心
        };

        explicit MxPointPickerWidget(const QString& groupTitle = QString(),
                                     const QString& pickLabelText = QStringLiteral("模型拾取"),
                                     QWidget* parent = nullptr);
        ~MxPointPickerWidget() override;

        QVector3D coordinate() const;
        void setCoordinate(const QVector3D& pt, bool emitSignal = false);
        void setPreciseCoordinate(double x, double y, double z);

        const MxGeo::SmartPickHit& lastPickedHit() const { return m_lastHit; }
        void activatePick();
        void deactivatePick();
        void setWidgetEnabled(bool enabled);
        void setSnapCenterDefault(bool snapCenter);
        void setOriginSnapMode(OriginSnapMode mode) { m_snapMode = mode; m_snapCenter = (mode == OriginSnapMode::ArcOrAxisCenter); }
        OriginSnapMode originSnapMode() const { return m_snapMode; }
        void setApplyButtonVisible(bool visible);
        void clearPickBadge();

        static QString vectorToString(const QVector3D& v);
        static bool parseVectorString(const QString& text, QVector3D& outVec);

    signals:
        void coordinateChanged(const QVector3D& pt);
        void pointPicked(const MxGeo::SmartPickHit& hit, const QVector3D& resolvedPt);
        void pickerActivated();

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        void updatePickButtonStyle(bool active);
        void emitCurrentCoord();
        void refreshCoordinateTip();

        MxFunctions::mGroupBox* m_groupBox = nullptr;
        QWidget* m_pickFrame = nullptr;
        QPushButton* m_pickBtn = nullptr;
        QToolButton* m_clearBtn = nullptr;
        QToolButton* m_applyBtn = nullptr;
        QLineEdit* m_coordEdit = nullptr;
        QHBoxLayout* m_coordRow = nullptr;
        QString m_preciseCoordText;
        QVector3D m_cachedCoord{0.0f, 0.0f, 0.0f};
        bool m_snapCenter = true;
        bool m_hasPickedBadge = false;
        OriginSnapMode m_snapMode = OriginSnapMode::ArcOrAxisCenter;
        MxGeo::SmartPickHit m_lastHit;
    };

    // =========================================================================
    // 5. 空间方向矢量选择复合控件（1:1 还原 mDirectionSelectorWidget）
    // =========================================================================
    class MxDirectionPickerWidget : public QWidget
    {
        Q_OBJECT
    public:
        enum Mode
        {
            PosX = 0,
            PosY = 1,
            PosZ = 2,
            SelectObject = 3,
            TwoPoints = 4,
            DirectInput = 5
        };

        enum ColorBlock
        {
            CBNone   = 0,
            CBRed    = 1,
            CBBlue   = 2,
            CBGreen  = 3,
            CBYellow = 4
        };

        explicit MxDirectionPickerWidget(const QString& groupTitle = QStringLiteral("方向"),
                                         bool showMagnitude = false,
                                         const QString& magnitudeLabel = QStringLiteral("大小:"),
                                         const QString& unitText = QString(),
                                         QWidget* parent = nullptr);
        ~MxDirectionPickerWidget() override;

        QVector3D direction() const;
        void setDirection(const QVector3D& dir, bool switchToDirectIfArbitrary = true);
        void setDirectionVectorMode(const QVector3D& dir);
        void setObjectColorBlock(ColorBlock cb);

        bool isReversed() const { return m_reversed; }
        void setReversed(bool rev);

        double magnitude() const;
        void setMagnitude(double val);
        void setMagnitudeRange(double minVal, double maxVal);
        void setWidgetEnabled(bool enabled);

        void activateObjectPick();
        void activateTwoPointPick(bool pickEnd = false);

    signals:
        void directionChanged(const QVector3D& dir);
        void magnitudeChanged(double val);

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        void syncModeStack();
        void updateObjectPickStyle(bool active);
        void updateTwoPointPickStyle(int activeEndpoint);
        void notifyDirectionChanged();

        MxFunctions::mGroupBox* m_groupBox = nullptr;
        QComboBox* m_modeCombo = nullptr;
        QToolButton* m_reverseBtn = nullptr;
        QStackedWidget* m_stack = nullptr;
        QPushButton* m_objPickBtn = nullptr;
        QPushButton* m_ptStartBtn = nullptr;
        QPushButton* m_ptEndBtn = nullptr;
        QLineEdit* m_ptStartEdit = nullptr;
        QLineEdit* m_ptEndEdit = nullptr;
        QLineEdit* m_vecEdit = nullptr;
        MxFunctions::mCalcLineEdit* m_magEdit = nullptr;

        QVector3D m_pickedObjAxis{0.0f, 0.0f, 1.0f};
        QVector3D m_twoPtStart{0.0f, 0.0f, 0.0f};
        QVector3D m_twoPtEnd{0.0f, 0.0f, 1.0f};
        QVector3D m_directVec{0.0f, 0.0f, 1.0f};
        MxGeo::SmartPickHit m_pickedObjHit;
        MxGeo::SmartPickHit m_twoPtStartHit;
        MxGeo::SmartPickHit m_twoPtEndHit;
        int m_activeTwoPtEndpoint = 0;
        ColorBlock m_colorBlock = CBRed;
        bool m_hasStartPt = false;
        bool m_reversed = false;
    };

    // =========================================================================
    // 6. B-Rep 子拓扑选择器（支持 面/边/部件 多选、相切边链自动追踪、同径孔组一键扩展）
    // =========================================================================
    class MxTopoPickRowWidget : public QWidget
    {
        Q_OBJECT
    public:
        explicit MxTopoPickRowWidget(MxRender::PickFilterMode filterMode,
                                     bool allowMultiSelect = true,
                                     bool showTangentChainOption = false,
                                     bool showCoplanarHoleExpand = false,
                                     QWidget* parent = nullptr);
        ~MxTopoPickRowWidget() override;

        void bindSceneSelection(MxRender::SceneSelectionState* selState) { m_selState = selState; }

        const std::vector<MxGeo::SmartPickHit>& hits() const { return m_hits; }
        void setHits(const std::vector<MxGeo::SmartPickHit>& hits,
                     const MxGeo::MxAssemblyDocument* docForLabel = nullptr,
                     bool emitSig = false);
        void clearHits(bool emitSig = true);

        uint32_t primaryNodeId() const;
        std::vector<uint32_t> subIndicesForPrimaryNode() const;

        void activatePick();
        void deactivatePick();
        void setPromptText(const QString& prompt);

    signals:
        void hitsChanged();

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        void refreshBadgeText(const MxGeo::MxAssemblyDocument* doc);
        void updatePillStyle(bool active);
        void syncViewportHighlight();

        MxRender::PickFilterMode m_filterMode = MxRender::PickFilterMode::SmartAll;
        bool m_allowMulti = true;
        QString m_promptText = QStringLiteral("点击视口拾取几何对象");
        MxRender::SceneSelectionState* m_selState = nullptr;

        QPushButton* m_pickPillBtn = nullptr;
        QToolButton* m_clearBtn = nullptr;
        QCheckBox* m_tangentChainChk = nullptr;
        QPushButton* m_expandHoleBtn = nullptr;
        std::vector<MxGeo::SmartPickHit> m_hits;
        const MxGeo::MxAssemblyDocument* m_lastDoc = nullptr;
    };

    // =========================================================================
    // 7. 多体驱动与载荷函数表达式构建器（1:1 还原 mMotionExprBuilderWidget：
    //    多行编辑框 + 实时编译校验/单位栏 + 数学函数/变量插入 + 2x4 运算符键盘 + 预览曲线）
    // =========================================================================
    class MxExprBuilderWidget : public QWidget
    {
        Q_OBJECT
    public:
        explicit MxExprBuilderWidget(const QString& initialExpr = QStringLiteral("0"),
                                     QWidget* parent = nullptr,
                                     const QString& unitText = QString(),
                                     bool allowStateVars = false);

        QString expression() const;
        void setExpression(const QString& expr);
        void setUnitText(const QString& unitText);
        void setAllowStateVariables(bool allow);
        void setUnit(const QString& unitText, bool allowStateVars = false)
        {
            setUnitText(unitText);
            setAllowStateVariables(allowStateVars);
        }
        bool isValidSyntax() const { return m_syntaxValid; }
        bool isValid() const { return m_syntaxValid; }

        static void setCustomTimeEvaluator(std::function<double(const QString&, double, bool*)> evaluator);
        static void setCustomCompileValidator(std::function<bool(const QString&, bool, QString*)> validator);
        static void setCurveDockPreviewHandler(std::function<void(const QString& expr, const QString& unit, bool allowStateVars)> handler);
        static double evaluateAtTime(const QString& expr, double tSec, bool* outOk = nullptr);
        void openHighResPreviewDialog();

        // 模型变量由当前工作台提供，隔离不同窗口的工程与变量表。
        using ModelValidator = std::function<bool(const QString&, const QString&, QString*)>;
        using ModelEditor = std::function<void(const QString&, bool)>;
        void setModelFunctions(ModelValidator validator, ModelEditor editor);
        void applyEditedExpression(const QString& value);

    signals:
        void expressionChanged(const QString& expr);
        void expressionAccepted(const QString& expr);

    private:
        void rebuildFunctionCatalog();
        void refreshValidationStatus();
        void insertSelectedFunctionToken();

        QPlainTextEdit* m_exprEdit = nullptr;
        QLabel* m_statusBadge = nullptr;
        QLabel* m_unitLabel = nullptr;
        QComboBox* m_cmbCategory = nullptr;
        QComboBox* m_cmbFunction = nullptr;
        QPushButton* m_btnInsert = nullptr;
        QPushButton* m_btnPreview = nullptr;
        QPushButton* m_btnModel = nullptr;
        ModelValidator m_modelValidator;
        ModelEditor m_modelEditor;
        QString m_unitText;
        bool m_allowStateVars = false;
        bool m_syntaxValid = true;
    };
} // namespace MxUi
