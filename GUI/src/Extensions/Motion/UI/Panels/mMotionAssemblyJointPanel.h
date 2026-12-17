#pragma once
#pragma execution_character_set("utf-8")

#include "MotionAssemblyJointBuilder.h"
#include "MotionBaseCompat.h"
#include "mCalcLineEdit.h"
#include "mPanelBase.h"

#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QTableWidget;
class QVBoxLayout;

namespace MechMainWindow
{
    /**
     * @brief 基于三维 CAD 装配几何配合关系智能建立运动副面板（兼容 <= 250 px 窄参数停靠栏）
     */
    class MX_EXT_MOTION_EXPORT mMotionAssemblyJointPanel : public mPanelBase
    {
        Q_OBJECT

    public:
        explicit mMotionAssemblyJointPanel(QWidget* parent = nullptr);
        ~mMotionAssemblyJointPanel() override;

        void openAssemblyJointPanel();
        void closeAssemblyJointPanel();

        // 供快速向导、自动化脚本及回归自测直接驱动的公开接口
        int runAutoDiscover();
        int applyCheckedJoints(std::vector<int>* outCreatedIds = nullptr);
        int undoLastCreatedBatch();

        int candidateCount() const { return static_cast<int>(m_candidates.size()); }
        int checkedCandidateCount() const;
        const std::vector<MxMotionExt::AssemblyJointCandidate>& candidates() const { return m_candidates; }

        void setRowJointType(int row, MxFunctions::JointType newType);
        void flipRowAxis(int row);

    signals:
        void assemblyJointsCreated(int createdCount);

    private:
        void refreshScopeBodyList();
        void rebuildCandidateTable();
        void updateSummaryLabel();
        void syncSelectedRowEditor(int row);
        MxMotionExt::AssemblyJointSearchOptions collectSearchOptionsFromUi() const;
        MxMotionExt::AssemblyJointCreateParams collectCreateParamsFromUi() const;
        void highlightCandidateRow(int row);
        void clearCandidateHighlights();

    private:
        QVBoxLayout* m_mainLayout = nullptr;

        // 1. 装配配合识别设置
        QComboBox* m_cmbScope = nullptr;
        QListWidget* m_listScopeBodies = nullptr;
        MxFunctions::mCalcLineEdit* m_spbRadialTol = nullptr;
        MxFunctions::mCalcLineEdit* m_spbCoaxialTol = nullptr;
        MxFunctions::mCalcLineEdit* m_spbAngleTol = nullptr;
        MxFunctions::mCalcLineEdit* m_spbFaceGapTol = nullptr;
        QComboBox* m_cmbCoaxialMode = nullptr;
        QCheckBox* m_chkFloatBearing = nullptr;
        QCheckBox* m_chkAutoBodies = nullptr;
        QCheckBox* m_chkSinglePlanar = nullptr;
        QPushButton* m_btnDiscover = nullptr;

        // 2. 候选装配运动副列表与单行快速微调
        QLabel* m_lblSummary = nullptr;
        QTableWidget* m_tableCandidates = nullptr;
        QLabel* m_lblRowFeature = nullptr;
        QComboBox* m_cmbRowJointType = nullptr;
        QPushButton* m_btnFlipAxis = nullptr;
        QPushButton* m_btnSelectAll = nullptr;
        QPushButton* m_btnInvertSelect = nullptr;
        QPushButton* m_btnClearSelect = nullptr;

        // 3. 摩擦半径预填与附加项
        QCheckBox* m_chkPrefillRadius = nullptr;
        QCheckBox* m_chkEnableFriction = nullptr;
        MxFunctions::mCalcLineEdit* m_spbStaticMu = nullptr;
        MxFunctions::mCalcLineEdit* m_spbDynamicMu = nullptr;

        // 4. 底部操作行
        QPushButton* m_btnCreate = nullptr;
        QPushButton* m_btnUndo = nullptr;
        QPushButton* m_btnClose = nullptr;

        std::vector<MxMotionExt::AssemblyJointCandidate> m_candidates;
        std::vector<int> m_lastCreatedIds;
        int m_lastCreatedModelId = -1;
        bool m_updatingUi = false;
    };
} // namespace MechMainWindow
