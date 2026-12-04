#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "MotionContactBatchBuilder.h"
#include "mCalcLineEdit.h"
#include "mDirectionSelectorWidget.h"
#include "mPanelBase.h"
#include "mPointPickerWidget.h"

#include <QVector3D>
#include <array>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QStackedWidget;
class QTableWidget;
class QVBoxLayout;

namespace MechMainWindow
{
    /**
     * @brief 单个运动体求解后位移/速度/加速度响应读取摘要
     */
    struct MX_EXT_MOTION_EXPORT BodyKinematicReadout
    {
        int bodyId = -1;
        QString bodyName;
        double maxDispMm = 0.0;
        double endDispMm = 0.0;
        double maxSpeedMmS = 0.0;
        double endSpeedMmS = 0.0;
        double maxAccMmS2 = 0.0;
        double endAccMmS2 = 0.0;
        double maxOverloadG = 0.0;
    };

    /**
     * @brief CAD 极简四步快速建模与冲击响应读取向导面板（主页 -> 快速建模向导，适配 <= 250 px 窄停靠栏）
     *
     * 步骤流：
     *   ① 导入继承一键建体 -> ② 视口选孔面快捷建副 -> ③ 搜索候选接触并勾选建对 -> ④ 一键求解与运动响应读取
     */
    class MX_EXT_MOTION_EXPORT mMotionQuickWizardPanel : public mPanelBase
    {
        Q_OBJECT

    public:
        explicit mMotionQuickWizardPanel(QWidget* parent = nullptr);
        ~mMotionQuickWizardPanel() override;

        void openWizardPanel(int stepIndex = 0);
        void closeWizardPanel();

        void setCurrentStep(int stepIndex);
        int currentStep() const { return m_currentStep; }

        // 供交互按钮与无头自检统一调用的四步核心入口
        int executeOneKeyCadBodies();
        int createQuickJointFromFaces(const std::vector<int>& geoFaceIds, int overrideJointType = -1);

        // Step 3: 先搜索候选接触对 -> 用户人工勾选/调整 -> 按勾选项批量创建接触对
        int searchContactCandidates(double overrideGapMm = -1.0);
        int createCheckedContactPairs(std::vector<int>* outCreatedIds = nullptr);
        bool addManualContactCandidate(int actionBodyId, int baseBodyId);
        void setCandidatePairChecked(int row, bool checked);
        void setAllCandidatesChecked(bool checked);
        int candidateContactCount() const { return static_cast<int>(m_contactCandidates.size()); }
        int checkedContactCount() const;
        int executeOneKeyBatchContacts(double overrideGapMm = -1.0);

        bool executeOneKeySolveAndRead(QString* outError = nullptr);

        void refreshWizardState();
        std::vector<BodyKinematicReadout> currentBodyReadouts() const { return m_readouts; }

    private:
        void buildStep1CadBodies(QWidget* page);
        void buildStep2QuickJoints(QWidget* page);
        void buildStep3BatchContacts(QWidget* page);
        void buildStep4SolveAndReadout(QWidget* page);

        void refreshStepButtonsStyle();
        void refreshStep1BodyTable();
        void refreshStep2BodyCombos();
        void inspectPickedFacesForJoint();

        void refreshStep3BodyCombos();
        void rebuildStep3CandidateTable();
        void updateStep3ContactSummary();
        void highlightStep3CandidatePair(int row);
        void clearStep3PairHighlights();

        void refreshStep4ReadoutTable();

    private:
        QVBoxLayout* m_mainLayout = nullptr;
        std::array<QPushButton*, 4> m_stepBtns{{nullptr, nullptr, nullptr, nullptr}};
        QPushButton* m_btnPrev = nullptr;
        QPushButton* m_btnNext = nullptr;
        QLabel* m_lblModelStats = nullptr;
        QStackedWidget* m_stack = nullptr;
        int m_currentStep = 0;
        bool m_updatingUi = false;

        // Step 1: 导入继承一键建体
        QComboBox* m_cmbBodyGroupMode = nullptr;
        QCheckBox* m_chkInheritMat = nullptr;
        QCheckBox* m_chkAutoFixBase = nullptr;
        MxFunctions::mCalcLineEdit* m_spbFallbackRho = nullptr;
        QPushButton* m_btnOneKeyBodies = nullptr;
        QTableWidget* m_tblBodies = nullptr;

        // Step 2: 视口选孔面快捷建副
        mPickWidgetController* m_facePickCtrl = nullptr;
        QLabel* m_lblFaceDetect = nullptr;
        QComboBox* m_cmbJointType = nullptr;
        QComboBox* m_cmbJointActionBody = nullptr;
        QComboBox* m_cmbJointBaseBody = nullptr;
        QPushButton* m_btnQuickCreateJoint = nullptr;
        QVector3D m_detectedJointOrigin{0.0f, 0.0f, 0.0f};
        QVector3D m_detectedJointAxis{0.0f, 0.0f, 1.0f};
        bool m_hasDetectedJointPose = false;

        // Step 3: 搜索候选接触对 -> 勾选确认 -> 生成接触对 & 前处理速度曲线快捷入口
        QComboBox* m_cmbContactScope = nullptr;
        QComboBox* m_cmbContactScopeBody = nullptr;
        QWidget* m_rowContactScopeBody = nullptr;
        MxFunctions::mCalcLineEdit* m_spbContactGap = nullptr;
        QCheckBox* m_chkContactSkipJointed = nullptr;
        QPushButton* m_btnSearchContacts = nullptr;
        QLabel* m_lblContactStatus = nullptr;
        QTableWidget* m_tblContactCandidates = nullptr;
        QPushButton* m_btnContactSelectAll = nullptr;
        QPushButton* m_btnContactInvertSelect = nullptr;
        QPushButton* m_btnContactClearSelect = nullptr;
        QComboBox* m_cmbManualActionBody = nullptr;
        QComboBox* m_cmbManualBaseBody = nullptr;
        QPushButton* m_btnAddManualPair = nullptr;
        QComboBox* m_cmbContactPreset = nullptr;
        QPushButton* m_btnOneKeyContacts = nullptr;
        std::vector<MxMotionExt::ContactBatchCandidatePair> m_contactCandidates;
        int m_lastContactSearchModelId = -1;

        // Step 4: 一键求解与各运动体位移/速度/加速度响应读取
        MxFunctions::mCalcLineEdit* m_spbEndTime = nullptr;
        MxFunctions::mCalcLineEdit* m_spbStepSize = nullptr;
        QComboBox* m_cmbGravity = nullptr;
        QComboBox* m_cmbReadoutMode = nullptr;
        QPushButton* m_btnOneKeySolve = nullptr;
        QLabel* m_lblSolveStatus = nullptr;
        QTableWidget* m_tblReadout = nullptr;
        std::vector<BodyKinematicReadout> m_readouts;
    };
} // namespace MechMainWindow
