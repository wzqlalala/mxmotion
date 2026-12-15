#include "UiShell/MxLicenseDialog.h"

#include "ThemeManager.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mFramelessMessageBox.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHostAddress>
#include <QHostInfo>
#include <QIcon>
#include <QLabel>
#include <QLinearGradient>
#include <QLineEdit>
#include <QNetworkInterface>
#include <QPainter>
#include <QPen>
#include <QPushButton>
#include <QStandardPaths>
#include <QTextStream>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace MxUi
{
    using MxFoundation::LicenseMode;
    using MxFoundation::LicenseStateInfo;
    using MxFoundation::LicenseStatus;
    using MxFoundation::MxLicenseManager;
    using MxFunctions::UiMetrics;
    using MxFunctions::UiPalette;

    // 1:1 复刻原版 GUI/src/MainWindow/mylabel.{h,cpp} + TimerWidget 环形剩余天数仪表控件
    class MxLicenseTimerRingLabel final : public QLabel
    {
    public:
        explicit MxLicenseTimerRingLabel(QWidget* parent = nullptr)
            : QLabel(parent)
        {
            setObjectName(QStringLiteral("m_timer"));
            setFixedSize(250, 250);
        }

        void setTime(double days)
        {
            m_days = std::max(0.0, days);
            update();
        }

        double days() const { return m_days; }

    protected:
        void paintEvent(QPaintEvent* ev) override
        {
            Q_UNUSED(ev);
            QPainter p(this);
            p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);

            QRect rcOut = rect().adjusted(14, 14, -14, -14);
            QRect rcInt = rect().adjusted(20, 86, -20, -86);

            // 1. 原版背景灰环 (QColor(230, 230, 230), width=10, RoundCap)
            const QColor trackCol = (UiPalette::theme() == UiPalette::Theme::Dark)
                ? QColor(64, 76, 94)
                : QColor(230, 230, 230);
            p.setPen(QPen(trackCol, 10, Qt::SolidLine, Qt::RoundCap));
            p.drawEllipse(rcOut);

            // 2. 中心剩余天数大号数字读数（原版 45pt，四位数自动适配 34pt 防越界）
            const int dayInt = static_cast<int>(std::lround(m_days));
            QString dayText;
            if (dayInt <= 0)
                dayText = QStringLiteral("00");
            else if (dayInt < 10)
                dayText = QStringLiteral("0%1").arg(dayInt);
            else
                dayText = QString::number(dayInt);

            QFont numFont(UiMetrics::uiFontFamily());
            numFont.setPointSize(dayText.size() >= 4 ? 34 : 45);
            p.setFont(numFont);
            p.setPen(QPen(UiPalette::text(), 1, Qt::SolidLine));
            p.drawText(rcInt, Qt::AlignCenter, dayText);

            // 3. 原版橙绿渐变圆弧进度条 (#E3521B -> #8BE31B, width=15, RoundCap, 12 点钟顺时针)
            if (dayInt > 0)
            {
                const int startAngle = 90 * 16;
                const double ratio = (m_days <= 99.0)
                    ? (m_days / 99.0)
                    : std::min(1.0, m_days / 365.0);
                const int spanAngle = static_cast<int>(std::lround(ratio * (-360.0 * 16.0)));

                QLinearGradient gradient(rcOut.x(), rcOut.y(), rcOut.x() + rcOut.height(), rcOut.y());
                gradient.setColorAt(0.0, QColor(QStringLiteral("#E3521B")));
                gradient.setColorAt(1.0, QColor(QStringLiteral("#8BE31B")));

                QPen penFg;
                penFg.setBrush(gradient);
                penFg.setWidth(15);
                penFg.setJoinStyle(Qt::RoundJoin);
                penFg.setCapStyle(Qt::RoundCap);
                p.setPen(penFg);
                p.drawArc(rcOut, startAngle, spanAngle);
            }
        }

    private:
        double m_days = 0.0;
    };

    // ==================== 原版 mFloatingLicenseTest 对话框 ====================
    QString MxFloatingLicenseTestDialog::detectLocalIpv4()
    {
        const QList<QNetworkInterface> ifaces = QNetworkInterface::allInterfaces();
        for (const QNetworkInterface& iface : ifaces)
        {
            if (iface.flags().testFlag(QNetworkInterface::IsUp) &&
                !iface.flags().testFlag(QNetworkInterface::IsLoopBack))
            {
                for (const QNetworkAddressEntry& entry : iface.addressEntries())
                {
                    if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol)
                        return entry.ip().toString();
                }
            }
        }
        const QHostInfo hi = QHostInfo::fromName(QHostInfo::localHostName());
        for (const QHostAddress& addr : hi.addresses())
        {
            if (addr.protocol() == QAbstractSocket::IPv4Protocol)
                return addr.toString();
        }
        return QStringLiteral("127.0.0.1");
    }

    MxFloatingLicenseTestDialog::MxFloatingLicenseTestDialog(QWidget* parent)
        : MechMainWindow::mFramelessDialog(parent)
    {
        setObjectName(QStringLiteral("mFloatingLicenseTest"));
        setProperty(MechMainWindow::ThemeManager::kSelfStyledProp, true);
        setWindowTitle(QStringLiteral("浮动管理IP与端口连接 · 本机IP:") + detectLocalIpv4());
        resize(456, 162);
        setFixedWidth(456);

        const QString fontFam = UiMetrics::uiFontFamily();
        const int bodyPx = std::max(12, UiMetrics::bodyFontSize());
        const int rad    = UiMetrics::zoneRadius();

        auto* content = new QWidget(this);
        content->setObjectName(QStringLiteral("mxFloatLicContent"));
        content->setStyleSheet(QStringLiteral(
            "QWidget#mxFloatLicContent { background-color:%1; color:%2; font-family:'%3'; font-size:%4px; }"
            "QLabel { font-family:'%3'; font-size:%4px; color:%2; background:transparent; border:none; }"
            "QLineEdit { font-family:'%3'; font-size:%4px; min-height:30px; padding:0 8px; background-color:%1; color:%2; border:1px solid %5; border-radius:%6px; }"
            "QLineEdit:focus { border:1px solid %7; }"
            "QPushButton { width:84px; min-width:84px; min-height:30px; font-family:'%3'; font-size:%4px; padding:0 10px; background-color:%8; color:%2; border:1px solid %5; border-radius:%6px; }"
            "QPushButton:hover { border-color:%7; background-color:%9; }")
            .arg(UiPalette::surfaceHex(),
                 UiPalette::textHex(),
                 fontFam)
            .arg(bodyPx)
            .arg(UiPalette::borderHex())
            .arg(rad)
            .arg(UiPalette::primaryHex(),
                 UiPalette::panelHex(),
                 UiPalette::hoverHex()));
        setContentWidget(content);

        auto* rootVl = new QVBoxLayout(content);
        rootVl->setContentsMargins(14, 14, 14, 14);
        rootVl->setSpacing(14);

        auto* row1 = new QHBoxLayout();
        row1->setSpacing(6);
        row1->addWidget(new QLabel(QStringLiteral("服务器IP："), content));
        m_lineEditIp = new QLineEdit(content);
        m_lineEditIp->setObjectName(QStringLiteral("lineEdit_IP"));
        row1->addWidget(m_lineEditIp, 1);

        row1->addWidget(new QLabel(QStringLiteral("服务器端口："), content));
        m_lineEditPort = new QLineEdit(content);
        m_lineEditPort->setObjectName(QStringLiteral("lineEdit_PORT"));
        m_lineEditPort->setFixedWidth(84);
        row1->addWidget(m_lineEditPort);
        rootVl->addLayout(row1);

        const QString ep = MxLicenseManager::instance().currentState().floatingServerEndpoint;
        if (ep.contains(QLatin1Char(':')))
        {
            const QStringList hp = ep.split(QLatin1Char(':'));
            m_lineEditIp->setText(hp.value(0));
            m_lineEditPort->setText(hp.value(1));
        }
        else
        {
            m_lineEditIp->setText(QStringLiteral("127.0.0.1"));
            m_lineEditPort->setText(QStringLiteral("27000"));
        }

        auto* row2 = new QHBoxLayout();
        m_btnTest = new QPushButton(QStringLiteral("测试连接"), content);
        m_btnTest->setObjectName(QStringLiteral("pushButton_test"));
        m_btnTest->setToolTip(QStringLiteral("测试与浮动许可服务端的网络连通性"));
        m_btnSave = new QPushButton(QStringLiteral("保存"), content);
        m_btnSave->setObjectName(QStringLiteral("pushButton_save"));
        m_btnSave->setToolTip(QStringLiteral("保存浮动许可服务器配置并立即签出并发许可"));
        row2->addWidget(m_btnTest);
        row2->addStretch(1);
        row2->addWidget(m_btnSave);
        rootVl->addLayout(row2);

        connect(m_lineEditIp,   &QLineEdit::textChanged, this, [this] { m_testPassed = false; });
        connect(m_lineEditPort, &QLineEdit::textChanged, this, [this] { m_testPassed = false; });

        connect(m_btnTest, &QPushButton::clicked, this, [this] {
            const QString ip   = m_lineEditIp->text().trimmed();
            const int     port = m_lineEditPort->text().trimmed().toInt();
            if (ip.isEmpty() || port <= 0 || port > 65535)
            {
                MechMainWindow::mFramelessMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请输入服务器IP和端口号"));
                return;
            }
            QString msg;
            if (MxLicenseManager::instance().testFloatingServer(ip, static_cast<uint16_t>(port), msg))
            {
                m_testPassed = true;
                MechMainWindow::mFramelessMessageBox::information(this, QStringLiteral("提示"), msg);
            }
            else
            {
                m_testPassed = false;
                MechMainWindow::mFramelessMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("连接失败，请联系管理员"));
            }
        });

        connect(m_btnSave, &QPushButton::clicked, this, [this] {
            const QString ip   = m_lineEditIp->text().trimmed();
            const int     port = m_lineEditPort->text().trimmed().toInt();
            if (ip.isEmpty() || port <= 0 || port > 65535)
            {
                MechMainWindow::mFramelessMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("未输入服务器的IP或端口号"));
                return;
            }
            if (!m_testPassed)
            {
                MechMainWindow::mFramelessMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先测试连接成功后再保存"));
                return;
            }
            QString msg;
            if (MxLicenseManager::instance().activateFloatingLicense(ip, static_cast<uint16_t>(port), true, msg))
            {
                // 同步写入原版 FloatLicense/floateServer.txt 保持双轨兼容
                const QString floatDir = QCoreApplication::applicationDirPath() + QStringLiteral("/../FloatLicense");
                QDir().mkpath(floatDir);
                QFile f(floatDir + QStringLiteral("/floateServer.txt"));
                if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
                {
                    QTextStream out(&f);
                    out << ip << "\n" << port << "\n";
                    f.close();
                }
                MechMainWindow::mFramelessMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("保存并连接浮动许可成功"));
                accept();
            }
            else
            {
                MechMainWindow::mFramelessMessageBox::information(this, QStringLiteral("提示"), msg);
            }
        });
    }

    // ==================== 1:1 原版 mMenuWidget::initLicense 许可证弹窗 ====================
    MxLicenseDialog::MxLicenseDialog(QWidget* parent)
        : MechMainWindow::mFramelessDialog(parent)
    {
        setObjectName(QStringLiteral("mxLicenseDialog"));
        setProperty(MechMainWindow::ThemeManager::kSelfStyledProp, true);
        setWindowTitle(QStringLiteral("许可证"));
        setFixedWidth(324);

        const QString fontFam = UiMetrics::uiFontFamily();
        const int bodyPx = std::max(12, UiMetrics::bodyFontSize());
        const int ctrlH  = std::max(28, UiMetrics::controlHeight());
        const int rad    = UiMetrics::zoneRadius();

        auto* content = new QWidget(this);
        content->setObjectName(QStringLiteral("mxLicContent"));
        content->setStyleSheet(QStringLiteral(
            "QWidget#mxLicContent { background-color:%1; color:%2; font-family:'%3'; font-size:%4px; }"
            "QLabel { font-family:'%3'; font-size:%4px; color:%2; background:transparent; border:none; }"
            "QLineEdit { font-family:'%3'; font-size:%4px; min-height:%5px; padding:0 8px; background-color:%1; color:%2; border:1px solid %6; border-radius:%7px; }"
            "QLineEdit:focus { border:1px solid %8; }"
            "QToolButton { width:28px; min-width:28px; height:%5px; background-color:%9; border:1px solid %6; border-radius:%7px; }"
            "QToolButton:hover { border-color:%8; background-color:%10; }"
            "QPushButton#mxLicFloatBtn { width:74px; min-width:74px; min-height:%5px; font-family:'%3'; font-size:%4px; padding:0 6px; background-color:%9; color:%2; border:1px solid %6; border-radius:%7px; }"
            "QPushButton#mxLicOkBtn, QPushButton#mxLicApplyBtn { width:60px; min-width:60px; min-height:%5px; font-family:'%3'; font-size:%4px; padding:0 6px; background-color:%9; color:%2; border:1px solid %6; border-radius:%7px; }"
            "QPushButton:hover { border-color:%8; background-color:%10; }")
            .arg(UiPalette::surfaceHex(),
                 UiPalette::textHex(),
                 fontFam)
            .arg(bodyPx)
            .arg(ctrlH)
            .arg(UiPalette::borderHex())
            .arg(rad)
            .arg(UiPalette::primaryHex(),
                 UiPalette::panelHex(),
                 UiPalette::hoverHex()));
        setContentWidget(content);

        auto* lic_v1 = new QVBoxLayout(content);
        lic_v1->setContentsMargins(12, 12, 12, 12);
        lic_v1->setSpacing(10);

        // 1. 顶部居中标题：许可剩余天数
        auto* lic_h4 = new QHBoxLayout();
        auto* lic_label1 = new QLabel(QStringLiteral("许可剩余天数"), content);
        lic_h4->addStretch(1);
        lic_h4->addWidget(lic_label1);
        lic_h4->addStretch(1);

        // 2. 原版 300x300 TimerWidget + 250x250 MyLabel 环形剩余天数仪表
        auto* timerWrap = new QWidget(content);
        timerWrap->setObjectName(QStringLiteral("TimerWidget"));
        timerWrap->setFixedSize(300, 266);
        auto* timerLay = new QVBoxLayout(timerWrap);
        timerLay->setContentsMargins(0, 8, 0, 8);
        timerLay->setAlignment(Qt::AlignCenter);
        m_timerRing = new MxLicenseTimerRingLabel(timerWrap);
        timerLay->addWidget(m_timerRing, 0, Qt::AlignCenter);

        auto* lic_h3 = new QHBoxLayout();
        lic_h3->addStretch(1);
        lic_h3->addWidget(timerWrap);
        lic_h3->addStretch(1);

        // 3. 许可证类型
        m_lblLicType = new QLabel(QStringLiteral("许可证类型：单机许可"), content);

        // 4. 重新激活行（标签 + 路径框 + 打开文件夹图标按钮）
        auto* lic_h1 = new QHBoxLayout();
        lic_h1->setSpacing(6);
        auto* lic_reactive = new QLabel(QStringLiteral("重新激活"), content);
        m_editReactive = new QLineEdit(content);
        m_editReactive->setPlaceholderText(QStringLiteral("导入许可证文件"));
        m_btnBrowse = new QToolButton(content);
        m_btnBrowse->setIcon(QIcon(QStringLiteral(":/mMainWidgets/Icon/homepage/dakai.png")));
        m_btnBrowse->setFixedSize(ctrlH, ctrlH);
        m_btnBrowse->setToolTip(QStringLiteral("打开并导入许可证文件"));
        lic_h1->addWidget(lic_reactive);
        lic_h1->addWidget(m_editReactive, 1);
        lic_h1->addWidget(m_btnBrowse);

        // 5. 底部按钮行（浮动许可 + 确定 + 应用）
        auto* lic_h2 = new QHBoxLayout();
        lic_h2->setSpacing(8);
        m_btnFloating = new QPushButton(QStringLiteral("浮动许可"), content);
        m_btnFloating->setObjectName(QStringLiteral("mxLicFloatBtn"));
        m_btnFloating->setToolTip(QStringLiteral("打开浮动管理IP与端口连接配置窗口"));
        m_btnOk = new QPushButton(QStringLiteral("确定"), content);
        m_btnOk->setObjectName(QStringLiteral("mxLicOkBtn"));
        m_btnOk->setToolTip(QStringLiteral("校验许可证并关闭窗口"));
        m_btnApply = new QPushButton(QStringLiteral("应用"), content);
        m_btnApply->setObjectName(QStringLiteral("mxLicApplyBtn"));
        m_btnApply->setToolTip(QStringLiteral("立即校验并应用所选许可证文件"));
        lic_h2->addWidget(m_btnFloating);
        lic_h2->addStretch(1);
        lic_h2->addWidget(m_btnOk);
        lic_h2->addWidget(m_btnApply);

        lic_v1->addLayout(lic_h4);
        lic_v1->addLayout(lic_h3);
        lic_v1->addWidget(m_lblLicType);
        lic_v1->addLayout(lic_h1);
        lic_v1->addLayout(lic_h2);

        // 选择并导入许可证文件至运行期 License 目录
        connect(m_btnBrowse, &QToolButton::clicked, this, [this] {
            const QString startDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
            const QString filePath = QFileDialog::getOpenFileName(
                this,
                QStringLiteral("打开文件"),
                startDir.isEmpty() ? MxLicenseManager::instance().licenseDirectoryPath() : startDir,
                QStringLiteral("许可证文件 (*.lic);;所有文件 (*.*)"));
            if (filePath.isEmpty())
                return;
            m_editReactive->setText(filePath);
            m_editReactive->setCursorPosition(0);
        });

        connect(m_btnFloating, &QPushButton::clicked, this, [this] {
            MxFloatingLicenseTestDialog floatDlg(this);
            floatDlg.setWindowIcon(windowIcon());
            if (floatDlg.exec() == QDialog::Accepted)
                refreshFromManager();
        });

        connect(m_btnApply, &QPushButton::clicked, this, [this] {
            applySelectedLicenseFile(false);
        });

        connect(m_btnOk, &QPushButton::clicked, this, [this] {
            applySelectedLicenseFile(true);
        });

        refreshFromManager();
    }

    bool MxLicenseDialog::applySelectedLicenseFile(bool closeOnSuccess)
    {
        const QString picked = m_editReactive->text().trimmed();
        if (picked.isEmpty())
        {
            MxLicenseManager::instance().revalidateCurrentLicense();
            refreshFromManager();
            if (!MxLicenseManager::instance().isLicensed())
            {
                MechMainWindow::mFramelessMessageBox::warning(
                    this,
                    QStringLiteral("提示"),
                    QStringLiteral("当前未检测到有效许可证，请先导入许可证文件或配置浮动许可"));
                return false;
            }
            if (closeOnSuccess)
                accept();
            return true;
        }
        if (!QFileInfo::exists(picked))
        {
            MechMainWindow::mFramelessMessageBox::warning(this, QStringLiteral("失败"), QStringLiteral("许可证文件路径不存在"));
            return false;
        }
        QString msg;
        if (!MxLicenseManager::instance().importAndActivateLicenseFile(picked, msg))
        {
            refreshFromManager();
            MechMainWindow::mFramelessMessageBox::warning(this, QStringLiteral("失败"), msg);
            return false;
        }
        m_editReactive->clear();
        refreshFromManager();
        MechMainWindow::mFramelessMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("许可证激活成功，") + msg);
        if (closeOnSuccess)
            accept();
        return true;
    }

    void MxLicenseDialog::refreshFromManager()
    {
        MxLicenseManager::instance().revalidateCurrentLicense();
        const LicenseStateInfo& st = MxLicenseManager::instance().currentState();
        const bool valid = (st.status == LicenseStatus::Valid);
        const int days = valid ? (st.isPermanent ? 365 : std::max(0, st.remainingDays)) : 0;
        if (m_timerRing)
            m_timerRing->setTime(days);

        if (m_lblLicType)
        {
            if (!valid)
                m_lblLicType->setText(QStringLiteral("许可证类型：未授权 · ") + MxLicenseManager::statusDisplayName(st.status));
            else if (st.mode == LicenseMode::FloatingNetwork)
                m_lblLicType->setText(QStringLiteral("许可证类型：浮动许可"));
            else
                m_lblLicType->setText(QStringLiteral("许可证类型：单机许可"));
        }
    }
} // namespace MxUi
