#pragma once

#include "GeoKernel/MxAssemblyDocument.h"

#include <QColor>
#include <QComboBox>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QToolButton>
#include <QWidget>

#include <functional>

namespace MxMotionUi
{
    class MxMotionWorkbench;

    // 运动体拾取控件语义角色（严格对齐多体工作台三维高亮色系）
    enum class BodyPickerRole : int
    {
        ActionPrimary = 0, // 动作体 / 端点 I / 主受载构件：非激活临时高亮 = 鲜红 (255, 0, 0) PartAABB
        BaseSecondary = 1, // 基本体 / 端点 J / 参考体：非激活临时高亮 = 鲜蓝 (0, 0, 255) PartAABB
        ReferenceAux  = 2  // 第三参考体 / 测量轴参考体：非激活临时高亮 = 青蓝 (0, 180, 255) PartAABB
    };

    // =========================================================================
    // 多体工作台通用多模式运动体拾取复合控件（H=26px 紧凑单行，<=250px 窄停靠面板安全）
    // 支持 5 种选体方式 + MxPickTargetHub 激活态拾取高亮 <-> 非激活态语义临时高亮自动联动：
    //   1) 紧凑下拉选择（点击下拉框自动将本控件切换为当前激活控件，视口同步晋升为暖橙色拾取高亮）
    //   2) 三维视口直接点选几何零件（PartOnly 过滤，自动反查所属运动体）
    //   3) 模型树直接点选【运动体】节点或【几何零件】节点（不中断当前参数面板）
    //   4) 拾取尚未建体的几何零件时支持一键自动创建运动体（精确计算 B-Rep 质量惯量并同步同面板所有选体器）
    //   5) 快捷菜单：按运动体名/关联零件名模糊搜索弹窗、视口居中定位、配对体 I<->J 互换、设为大地/清空
    // =========================================================================
    class MxMotionBodyPickerWidget final : public QWidget
    {
        Q_OBJECT
    public:
        explicit MxMotionBodyPickerWidget(MxMotionWorkbench* workbench,
                                          BodyPickerRole role = BodyPickerRole::ActionPrimary,
                                          const QString& minusOneText = QStringLiteral("未选择"),
                                          int initialBodyId = -1,
                                          bool excludeFixed = false,
                                          QWidget* parent = nullptr);
        ~MxMotionBodyPickerWidget() override;

        int bodyId(int fallback = -1) const;
        bool setBodyId(int targetBodyId, bool emitSignal = false);

        // 重新拉取当前 NativeMotionDocument 中的运动体候选列表（默认保持当前已选 ID）
        void refreshCandidates(int preserveOrSelectBodyId = -999999);
        void refreshSiblingPickersInPanel();

        QComboBox* comboBox() const noexcept { return m_combo; }
        QToolButton* pickButton() const noexcept { return m_pickBtn; }
        QToolButton* modeMenuButton() const noexcept { return m_menuBtn; }

        void setComboObjectName(const QString& objName);
        // 用作折叠组的整行控件，标签与拾取器同时隐藏、恢复。
        MxMotionBodyPickerWidget* withRowLabel(const QString& label);
        int findData(int bodyId) const { return m_combo ? m_combo->findData(bodyId) : -1; }
        int count() const { return m_combo ? m_combo->count() : 0; }
        void setCurrentIndex(int index) { if (m_combo) m_combo->setCurrentIndex(index); }
        int currentIndex() const { return m_combo ? m_combo->currentIndex() : -1; }
        QVariant currentData() const { return m_combo ? m_combo->currentData() : QVariant(); }

        void activatePick();
        void deactivatePick();
        bool isPickActive() const;

        // 供模型树点击【运动体】节点或外部脚本直接注入选体结果
        bool acceptPickedBodyId(int pickedBodyId, const QString& sourceLabel = {});

        // 链式自动推进：如拾取完“动作体”且“基本体”仍为未选择时，自动将激活态推进至“基本体”
        void setNextChainPicker(MxMotionBodyPickerWidget* nextPicker, bool chainEvenWhenNextValid = false);
        void setPairedSwapPicker(MxMotionBodyPickerWidget* pairedPicker);
        static void pairActionAndBase(MxMotionBodyPickerWidget* actionPicker,
                                      MxMotionBodyPickerWidget* basePicker,
                                      bool chainEvenWhenBaseValid = false);

        void setAutoCreateBodyFromUnboundPart(bool enabled) noexcept { m_autoCreateFromPart = enabled; }
        bool autoCreateBodyFromUnboundPart() const noexcept { return m_autoCreateFromPart; }
        bool allowsGroundDefault() const noexcept;

        void openQuickSearchPopup();
        void focusCurrentBodyInViewport();

        // 静态路由：当 MxPickTargetHub 当前激活 owner 为单选或复选运动体拾取器时，拦截模型树【运动体】节点单击
        static bool tryDispatchTreeBodyPick(QObject* activeOwner, int pickedBodyId);

        // 为多运动体复选列表（如批量接触搜寻范围、动态间隙组 A/组 B）挂载带激活/临时高亮联动的【视口拾取】切换按钮
        static QPushButton* attachChecklistViewportPicker(MxMotionWorkbench* workbench,
                                                          QListWidget* checklist,
                                                          BodyPickerRole role,
                                                          QWidget* buttonParent,
                                                          std::function<void()> onChecklistMutated = {});

    signals:
        void bodyIdChanged(int newBodyId);
        void pickerActivated();
        void bodyPickedFromScene(int newBodyId, const MxGeo::SmartPickHit& hit);

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        void applyVisualState(bool active);
        void showQuickActionMenu();
        QColor roleInactiveSurfaceColor() const;
        QColor roleActiveSurfaceColor() const;
        QColor roleActiveEdgeColor() const;
        QString roleAccentHex() const;
        bool handleViewportPartHit(const MxGeo::MxAssemblyDocument& doc, const MxGeo::SmartPickHit& hit);

        MxMotionWorkbench* m_workbench = nullptr;
        BodyPickerRole m_role = BodyPickerRole::ActionPrimary;
        QString m_minusOneText;
        bool m_excludeFixed = false;
        bool m_autoCreateFromPart = true;
        bool m_chainEvenWhenNextValid = false;

        QComboBox* m_combo = nullptr;
        QToolButton* m_pickBtn = nullptr;
        QToolButton* m_menuBtn = nullptr;
        QPointer<MxMotionBodyPickerWidget> m_nextChainPicker;
        QPointer<MxMotionBodyPickerWidget> m_pairedSwapPicker;
    };
} // namespace MxMotionUi
