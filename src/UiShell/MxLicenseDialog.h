#pragma once

#include "Foundation/MxLicenseManager.h"
#include "mFramelessDialog.h"

class QLabel;
class QLineEdit;
class QPushButton;
class QToolButton;

namespace MxUi
{
    class MxLicenseTimerRingLabel;

    // 1:1 复用原版 mFloatingLicenseTest (浮动管理IP/端口连接) 对话框界面与交互
    class MxFloatingLicenseTestDialog final : public MechMainWindow::mFramelessDialog
    {
        Q_OBJECT
    public:
        explicit MxFloatingLicenseTestDialog(QWidget* parent = nullptr);
        ~MxFloatingLicenseTestDialog() override = default;

    private:
        static QString detectLocalIpv4();

        QLineEdit*   m_lineEditIp   = nullptr;
        QLineEdit*   m_lineEditPort = nullptr;
        QPushButton* m_btnTest      = nullptr;
        QPushButton* m_btnSave      = nullptr;
        bool         m_testPassed   = false;
    };

    // 1:1 复用原版 mMenuWidget::initLicense + TimerWidget + MyLabel 许可证弹窗界面
    class MxLicenseDialog final : public MechMainWindow::mFramelessDialog
    {
        Q_OBJECT
    public:
        explicit MxLicenseDialog(QWidget* parent = nullptr);
        ~MxLicenseDialog() override = default;

        void refreshFromManager();

    private:
        bool applySelectedLicenseFile(bool closeOnSuccess);

        MxLicenseTimerRingLabel* m_timerRing = nullptr;
        QLabel*      m_lblLicType   = nullptr;
        QLineEdit*   m_editReactive = nullptr;
        QToolButton* m_btnBrowse    = nullptr;
        QPushButton* m_btnFloating  = nullptr;
        QPushButton* m_btnOk        = nullptr;
        QPushButton* m_btnApply     = nullptr;
    };
} // namespace MxUi
