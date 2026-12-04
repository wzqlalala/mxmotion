#include "mMotionMechElecHydPanel.h"
#include "MotionModelStore.h"
#include "MotionWorkbenchSignals.h"
#include "UiMetrics.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QSignalBlocker>

namespace MechMainWindow
{
    mMotionMechElecHydPanel::mMotionMechElecHydPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(0, 0, 0, 0);
        m_mainLayout->setSpacing(MxFunctions::UiMetrics::rowGap());

        // ==================== 基础信息 ====================
        FoldSection* foldBasic = new FoldSection("基础信息", this);
        m_edtName = new QLineEdit();
        m_edtName->setPlaceholderText("机电液系统名称");
        foldBasic->addRow(new PanelLabel("名称:"), m_edtName);

        m_cmbSystemType = new QComboBox();
        m_cmbSystemType->addItems({ "机电液伺服系统", "电液比例系统", "电液伺服阀控", "电液数字控制", "混合驱动系统" });
        foldBasic->addRow(new PanelLabel("系统类型:"), m_cmbSystemType);
        m_mainLayout->addWidget(foldBasic);

        // ==================== 电机参数 ====================
        FoldSection* foldMotor = new FoldSection("电机参数", this);
        m_spbMotorPower = new QDoubleSpinBox(); m_spbMotorPower->setRange(0, 1e6); m_spbMotorPower->setDecimals(2); m_spbMotorPower->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spbMotorSpeed = new QDoubleSpinBox(); m_spbMotorSpeed->setRange(0, 1e6); m_spbMotorSpeed->setDecimals(0); m_spbMotorSpeed->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spbMotorVoltage = new QDoubleSpinBox(); m_spbMotorVoltage->setRange(0, 1e6); m_spbMotorVoltage->setDecimals(1); m_spbMotorVoltage->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spbMotorCurrent = new QDoubleSpinBox(); m_spbMotorCurrent->setRange(0, 1e6); m_spbMotorCurrent->setDecimals(2); m_spbMotorCurrent->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spbMotorPolePairs = new QSpinBox(); m_spbMotorPolePairs->setRange(1, 100); m_spbMotorPolePairs->setButtonSymbols(QAbstractSpinBox::NoButtons);
        foldMotor->addRow(new PanelLabel("额定功率(kW):"), m_spbMotorPower);
        foldMotor->addRow(new PanelLabel("额定转速(rpm):"), m_spbMotorSpeed);
        foldMotor->addRow(new PanelLabel("额定电压(V):"), m_spbMotorVoltage);
        foldMotor->addRow(new PanelLabel("额定电流(A):"), m_spbMotorCurrent);
        foldMotor->addRow(new PanelLabel("极对数:"), m_spbMotorPolePairs);
        m_mainLayout->addWidget(foldMotor);

        // ==================== 液压参数 ====================
        FoldSection* foldHyd = new FoldSection("液压参数", this);
        m_spbHydFlow = new QDoubleSpinBox(); m_spbHydFlow->setRange(0, 1e6); m_spbHydFlow->setDecimals(2); m_spbHydFlow->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spbHydPressure = new QDoubleSpinBox(); m_spbHydPressure->setRange(0, 1e6); m_spbHydPressure->setDecimals(1); m_spbHydPressure->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spbHydTankVolume = new QDoubleSpinBox(); m_spbHydTankVolume->setRange(0, 1e6); m_spbHydTankVolume->setDecimals(1); m_spbHydTankVolume->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spbHydPumpDisplacement = new QDoubleSpinBox(); m_spbHydPumpDisplacement->setRange(0, 1e6); m_spbHydPumpDisplacement->setDecimals(2); m_spbHydPumpDisplacement->setButtonSymbols(QAbstractSpinBox::NoButtons);
        foldHyd->addRow(new PanelLabel("流量(L/min):"), m_spbHydFlow);
        foldHyd->addRow(new PanelLabel("压力(MPa):"), m_spbHydPressure);
        foldHyd->addRow(new PanelLabel("油箱容积(L):"), m_spbHydTankVolume);
        foldHyd->addRow(new PanelLabel("泵排量(mL/r):"), m_spbHydPumpDisplacement);
        m_mainLayout->addWidget(foldHyd);

        // ==================== 耦合配置 ====================
        FoldSection* foldCtrl = new FoldSection("耦合配置", this);
        m_cmbControlMode = new QComboBox();
        m_cmbControlMode->addItems({ "位置伺服", "力伺服", "速度伺服", "压力伺服", "复合控制" });
        m_cmbFeedbackMode = new QComboBox();
        m_cmbFeedbackMode->addItems({ "全闭环", "半闭环", "开环" });
        foldCtrl->addRow(new PanelLabel("控制模式:"), m_cmbControlMode);
        foldCtrl->addRow(new PanelLabel("反馈方式:"), m_cmbFeedbackMode);
        m_mainLayout->addWidget(foldCtrl);

        m_mainLayout->addStretch();
    }

    mMotionMechElecHydPanel::~mMotionMechElecHydPanel() {}

    void mMotionMechElecHydPanel::applyStateToWidgets(const MechElecHydState& st)
    {
        const QSignalBlocker bName(m_edtName);
        const QSignalBlocker bSys(m_cmbSystemType);
        const QSignalBlocker bPow(m_spbMotorPower);
        const QSignalBlocker bSpd(m_spbMotorSpeed);
        const QSignalBlocker bVol(m_spbMotorVoltage);
        const QSignalBlocker bCur(m_spbMotorCurrent);
        const QSignalBlocker bPole(m_spbMotorPolePairs);
        const QSignalBlocker bFlow(m_spbHydFlow);
        const QSignalBlocker bPres(m_spbHydPressure);
        const QSignalBlocker bTank(m_spbHydTankVolume);
        const QSignalBlocker bDisp(m_spbHydPumpDisplacement);
        const QSignalBlocker bCtrl(m_cmbControlMode);
        const QSignalBlocker bFb(m_cmbFeedbackMode);

        m_edtName->setText(st.name);
        m_cmbSystemType->setCurrentIndex(qBound(0, st.systemType, m_cmbSystemType->count() - 1));
        m_spbMotorPower->setValue(st.motorPower);
        m_spbMotorSpeed->setValue(st.motorSpeed);
        m_spbMotorVoltage->setValue(st.motorVoltage);
        m_spbMotorCurrent->setValue(st.motorCurrent);
        m_spbMotorPolePairs->setValue(st.motorPolePairs);
        m_spbHydFlow->setValue(st.hydFlow);
        m_spbHydPressure->setValue(st.hydPressure);
        m_spbHydTankVolume->setValue(st.hydTankVolume);
        m_spbHydPumpDisplacement->setValue(st.hydPumpDisplacement);
        m_cmbControlMode->setCurrentIndex(qBound(0, st.controlMode, m_cmbControlMode->count() - 1));
        m_cmbFeedbackMode->setCurrentIndex(qBound(0, st.feedbackMode, m_cmbFeedbackMode->count() - 1));
    }

    void mMotionMechElecHydPanel::saveCurrentState()
    {
        if (m_currentId < 0)
            return;
        MechElecHydState st;
        st.name = m_edtName->text().trimmed();
        st.systemType = m_cmbSystemType->currentIndex();
        st.motorPower = m_spbMotorPower->value();
        st.motorSpeed = m_spbMotorSpeed->value();
        st.motorVoltage = m_spbMotorVoltage->value();
        st.motorCurrent = m_spbMotorCurrent->value();
        st.motorPolePairs = m_spbMotorPolePairs->value();
        st.hydFlow = m_spbHydFlow->value();
        st.hydPressure = m_spbHydPressure->value();
        st.hydTankVolume = m_spbHydTankVolume->value();
        st.hydPumpDisplacement = m_spbHydPumpDisplacement->value();
        st.controlMode = m_cmbControlMode->currentIndex();
        st.feedbackMode = m_cmbFeedbackMode->currentIndex();
        m_records.insert(m_currentId, st);
    }

    void mMotionMechElecHydPanel::newMechElecHydPanel()
    {
        disconnectSig();
        setEditing(true);
        m_currentId = m_nextId++;
        MechElecHydState st;
        st.name = QStringLiteral("机电液系统-%1").arg(m_currentId);
        m_records.insert(m_currentId, st);
        applyStateToWidgets(st);
        connectSig();
    }

    void mMotionMechElecHydPanel::editMechElecHydPanel(int id)
    {
        disconnectSig();
        setEditing(true);
        m_currentId = id;
        if (!m_records.contains(id))
        {
            MechElecHydState st;
            st.name = QStringLiteral("机电液系统-%1").arg(id);
            m_records.insert(id, st);
        }
        applyStateToWidgets(m_records.value(id));
        connectSig();
    }

    void mMotionMechElecHydPanel::uneditMechElecHydPanel()
    {
        saveCurrentState();
        disconnectSig();
        setEditing(false);
        m_currentId = -1;
    }

    void mMotionMechElecHydPanel::connectSig()
    {
        disconnectSig();
        connect(m_edtName, &QLineEdit::editingFinished, this, &mMotionMechElecHydPanel::saveCurrentState);
        connect(m_cmbSystemType, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) { saveCurrentState(); });
        connect(m_spbMotorPower, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double) { saveCurrentState(); });
        connect(m_spbMotorSpeed, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double) { saveCurrentState(); });
        connect(m_spbMotorVoltage, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double) { saveCurrentState(); });
        connect(m_spbMotorCurrent, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double) { saveCurrentState(); });
        connect(m_spbMotorPolePairs, qOverload<int>(&QSpinBox::valueChanged), this, [this](int) { saveCurrentState(); });
        connect(m_spbHydFlow, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double) { saveCurrentState(); });
        connect(m_spbHydPressure, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double) { saveCurrentState(); });
        connect(m_spbHydTankVolume, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double) { saveCurrentState(); });
        connect(m_spbHydPumpDisplacement, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double) { saveCurrentState(); });
        connect(m_cmbControlMode, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) { saveCurrentState(); });
        connect(m_cmbFeedbackMode, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) { saveCurrentState(); });
    }

    void mMotionMechElecHydPanel::disconnectSig()
    {
        m_edtName->disconnect(this);
        m_cmbSystemType->disconnect(this);
        m_spbMotorPower->disconnect(this);
        m_spbMotorSpeed->disconnect(this);
        m_spbMotorVoltage->disconnect(this);
        m_spbMotorCurrent->disconnect(this);
        m_spbMotorPolePairs->disconnect(this);
        m_spbHydFlow->disconnect(this);
        m_spbHydPressure->disconnect(this);
        m_spbHydTankVolume->disconnect(this);
        m_spbHydPumpDisplacement->disconnect(this);
        m_cmbControlMode->disconnect(this);
        m_cmbFeedbackMode->disconnect(this);
    }
}
