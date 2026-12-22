#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "MotionModelStore.h"
#include "MultiphysicsSchematicDialog.h"
#include "mPanelBase.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <functional>

class QWidget;
class QVBoxLayout;

namespace MechMainWindow
{
    class mPointPickerWidget;
    class mDirectionSelectorWidget;
}

namespace MxMotionExt
{
    // 为 26 个原有面板在编辑态动态挂载最新求解引擎能力（静力平衡/预载、位置投影、斜齿轮啮合角、
    // 关节黏性摩擦、弹簧非线性查表、解析球/盒接触、执行器限幅、独立接口全有限元与真实模态检查等）
    MX_EXT_MOTION_EXPORT void appendMotionEngineExtensions(QWidget* panel, const QString& collection, int id);

    // 打开自动柔性体独立接口运动副分组配置对话框
    MX_EXT_MOTION_EXPORT void editAutoFlexInterfaceGroupsDialog(QWidget* parent, int flexId);

    // 创建扩展实体默认 JSON 记录（供 Ribbon、模型树及机电液原理图共用）
    MX_EXT_MOTION_EXPORT QJsonObject createDefaultExtendedEntity(const MotionOcc::NativeMotionDocument& doc,
                                            const QString& collection,
                                            const QString& subType = {});

    MX_EXT_MOTION_EXPORT QString extendedCollectionLabel(const QString& collection);
    MX_EXT_MOTION_EXPORT QString extendedEnumLabel(const QString& token);
    MX_EXT_MOTION_EXPORT bool isMultiphysicsCircuitCollection(const QString& collection);
    MX_EXT_MOTION_EXPORT QString multiphysicsConnectionSummary(const MotionOcc::NativeMotionDocument& doc,
                                          const QString& collection,
                                          const QJsonObject& row);

    // 表达式与时间采样表联合编辑弹窗
    MX_EXT_MOTION_EXPORT bool editExpressionAndTableDialog(QWidget* parent,
                                      QString& inOutExpression,
                                      QJsonArray& inOutTableX,
                                      QJsonArray& inOutTableY,
                                      const QString& unitLabel = {},
                                      double durationSec = 5.0, bool timeOnly = false);

    // 扩展实体统一参数面板（运动体驱动、止挡、只拉绳索、液压缸/马达/节点/13类元件、电源/逆变器/伺服电机/EHA/EMA、外部MNF）
    class MX_EXT_MOTION_EXPORT MotionExtendedEntityPanel final : public MechMainWindow::mPanelBase
    {
        Q_OBJECT
    public:
        explicit MotionExtendedEntityPanel(QWidget* parent = nullptr);
        ~MotionExtendedEntityPanel() override;

        void openNewEntity(const QString& collection, const QString& subType = {});
        void openEditEntity(const QString& collection, int id);
        void uneditExtendedPanel();

        QString currentCollection() const { return m_collection; }
        int currentEntityId() const { return m_entityId; }

    private:
        void rebuildEditor(const QJsonObject& row, bool isCreate);
        void clearPickersAndWidgets();
        void updateViewportReferenceHighlight(const QJsonObject& row);
        void clearViewportReferenceHighlight();

        QVBoxLayout* m_outerLayout = nullptr;
        QPointer<QWidget> m_bodyContainer;
        QList<QPointer<MechMainWindow::mPointPickerWidget>> m_pointPickers;
        QList<QPointer<MechMainWindow::mDirectionSelectorWidget>> m_dirPickers;
        QSet<int> m_highlightedJointIds;
        bool m_hasHighlightedParts = false;
        QString m_collection;
        int m_entityId = -1;
    };

    // 全局液压油物性与系统油源设置参数面板
    class MX_EXT_MOTION_EXPORT MotionHydraulicFluidPanel final : public MechMainWindow::mPanelBase
    {
        Q_OBJECT
    public:
        explicit MotionHydraulicFluidPanel(QWidget* parent = nullptr);
        ~MotionHydraulicFluidPanel() override = default;

        void openFluidPanel();
        void uneditFluidPanel();

    private:
        QVBoxLayout* m_outerLayout = nullptr;
        QPointer<QWidget> m_bodyContainer;
    };

    // 原生多体结果、主流有限元接口（Abaqus INP / ANSYS CDB / Nastran BDF）与特征载荷工况导出面板
    class MX_EXT_MOTION_EXPORT MotionNativeLoadExportPanel final : public MechMainWindow::mPanelBase
    {
        Q_OBJECT
    public:
        explicit MotionNativeLoadExportPanel(QWidget* parent = nullptr);
        ~MotionNativeLoadExportPanel() override;

        void openExportPanel(int scenarioId = -1, const QString& preferredVendor = {});
        void uneditExportPanel();

    private:
        QVBoxLayout* m_outerLayout = nullptr;
        QPointer<QWidget> m_bodyContainer;
        QPointer<MechMainWindow::mPointPickerWidget> m_targetPointPicker;
    };
}
