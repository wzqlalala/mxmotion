#include "UiShell/MxCaseLibraryDialog.h"

#include "UiShell/MxMainWindow.h"

#include "UiMetrics.h"
#include "UiPalette.h"
#include "mFramelessDialog.h"
#include "mFramelessMessageBox.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSplitter>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextEdit>
#include <QUrl>
#include <QVBoxLayout>

using MxFunctions::UiMetrics;
using MxFunctions::UiPalette;

namespace MxUi
{
    namespace
    {
        QString stripLeadingIndexPrefix(const QString& folderName)
        {
            static const QRegularExpression kRe(QStringLiteral("^\\d+[\\._\\-\\s]+"));
            QString out = folderName.trimmed();
            out.remove(kRe);
            return out.trimmed().isEmpty() ? folderName.trimmed() : out.trimmed();
        }

        QString cleanMarkdownToPlain(const QString& rawMd, QString* outHeadingTitle = nullptr)
        {
            const QStringList lines = rawMd.split(QLatin1Char('\n'));
            QStringList outLines;
            bool capturedHeading = false;
            for (QString line : lines)
            {
                if (line.endsWith(QLatin1Char('\r')))
                    line.chop(1);
                const QString trimmed = line.trimmed();
                if (trimmed.startsWith(QLatin1Char('#')))
                {
                    QString heading = trimmed;
                    while (heading.startsWith(QLatin1Char('#')))
                        heading.remove(0, 1);
                    heading = heading.trimmed();
                    if (!capturedHeading && !heading.isEmpty())
                    {
                        capturedHeading = true;
                        if (outHeadingTitle)
                            *outHeadingTitle = heading;
                        continue;
                    }
                    outLines.push_back(heading);
                    continue;
                }
                line.replace(QStringLiteral("**"), QString());
                line.replace(QLatin1Char('`'), QString());
                outLines.push_back(line);
            }
            return outLines.join(QLatin1Char('\n')).trimmed();
        }

        QString summarizeMotionJsonFeatures(const QString& jsonFilePath)
        {
            QFile f(jsonFilePath);
            if (!f.open(QIODevice::ReadOnly))
                return QStringLiteral("多体动力学模型");
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
            if (!doc.isObject())
                return QStringLiteral("多体动力学模型");

            const QJsonObject root = doc.object();
            const QJsonObject md = root.contains(QStringLiteral("motionData"))
                ? root.value(QStringLiteral("motionData")).toObject()
                : root;

            const int nBodies   = md.value(QStringLiteral("bodies")).toArray().size();
            const int nJoints   = md.value(QStringLiteral("joints")).toArray().size()
                                + md.value(QStringLiteral("gearCouplings")).toArray().size()
                                + md.value(QStringLiteral("rackPinionCouplings")).toArray().size()
                                + md.value(QStringLiteral("cableCouplings")).toArray().size();
            const int nFlex     = md.value(QStringLiteral("autoFlexBodies")).toArray().size()
                                + md.value(QStringLiteral("importedMnfBodies")).toArray().size();
            const int nContacts = md.value(QStringLiteral("contacts")).toArray().size();
            const int nSprForce = md.value(QStringLiteral("springs")).toArray().size()
                                + md.value(QStringLiteral("vectorForces")).toArray().size()
                                + md.value(QStringLiteral("scalarForces")).toArray().size();
            const int nElectro  = md.value(QStringLiteral("hydraulicCylinders")).toArray().size()
                                + md.value(QStringLiteral("hydraulicMotors")).toArray().size()
                                + md.value(QStringLiteral("hydraulicComponents")).toArray().size()
                                + md.value(QStringLiteral("servoMotors")).toArray().size()
                                + md.value(QStringLiteral("ehaActuators")).toArray().size()
                                + md.value(QStringLiteral("emaActuators")).toArray().size()
                                + md.value(QStringLiteral("electroImports")).toArray().size();

            QStringList tags;
            if (nBodies > 0)   tags << QStringLiteral("运动体 %1").arg(nBodies);
            if (nJoints > 0)   tags << QStringLiteral("约束副 %1").arg(nJoints);
            if (nFlex > 0)     tags << QStringLiteral("柔性体 %1").arg(nFlex);
            if (nContacts > 0) tags << QStringLiteral("接触 %1").arg(nContacts);
            if (nElectro > 0)  tags << QStringLiteral("机电液 %1").arg(nElectro);
            else if (nSprForce > 0) tags << QStringLiteral("力元 %1").arg(nSprForce);

            return tags.isEmpty() ? QStringLiteral("多体动力学模型") : tags.join(QStringLiteral(" · "));
        }

        bool buildEntryFromCaseFolder(const QDir& folderDir, const QString& categoryLabel, CaseLibraryEntry& outEntry)
        {
            const QFileInfoList files = folderDir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
            if (files.isEmpty())
                return false;

            QString primaryPath;
            int bestRank = 999;
            QString formatLabel;
            QString readmeRaw;
            QStringList assets;

            for (const QFileInfo& fi : files)
            {
                const QString fnLow = fi.fileName().toLower();
                if (fnLow.endsWith(QStringLiteral(".md")) || fnLow.endsWith(QStringLiteral(".txt")))
                {
                    if (readmeRaw.isEmpty())
                    {
                        QFile rf(fi.absoluteFilePath());
                        if (rf.open(QIODevice::ReadOnly))
                            readmeRaw = QString::fromUtf8(rf.readAll());
                    }
                    continue;
                }

                assets.push_back(fi.fileName());

                int rank = 999;
                QString fmt;
                if (fnLow.endsWith(QStringLiteral(".motion.json")))
                {
                    rank = 1;
                    fmt = QStringLiteral("多体仿真模型");
                }
                else if (fnLow.endsWith(QStringLiteral(".mxcae")) || fnLow.endsWith(QStringLiteral(".mxmotion")))
                {
                    rank = 2;
                    fmt = QStringLiteral("多体工程归档");
                }
                else if (fnLow.endsWith(QStringLiteral(".step")) || fnLow.endsWith(QStringLiteral(".stp")) ||
                         fnLow.endsWith(QStringLiteral(".brep")) || fnLow.endsWith(QStringLiteral(".igs")) ||
                         fnLow.endsWith(QStringLiteral(".iges")))
                {
                    rank = 3;
                    fmt = QStringLiteral("三维几何装配");
                }
                else if (fnLow.endsWith(QStringLiteral(".zip")))
                {
                    rank = 4;
                    fmt = QStringLiteral("便携算例包");
                }

                if (rank < bestRank)
                {
                    bestRank = rank;
                    primaryPath = fi.absoluteFilePath();
                    formatLabel = fmt;
                }
            }

            if (primaryPath.isEmpty())
                return false;

            QString mdHeading;
            const QString cleanDesc = cleanMarkdownToPlain(readmeRaw, &mdHeading);
            const QString folderDisplay = stripLeadingIndexPrefix(folderDir.dirName());

            outEntry.title = folderDisplay.isEmpty() ? mdHeading : folderDisplay;
            if (outEntry.title.isEmpty())
                outEntry.title = QFileInfo(primaryPath).completeBaseName();
            outEntry.category = categoryLabel.isEmpty() ? QStringLiteral("通用工程案例") : categoryLabel;
            outEntry.primaryFilePath = primaryPath;
            outEntry.caseFolderPath = folderDir.absolutePath();
            outEntry.formatLabel = formatLabel;
            outEntry.assetFileNames = assets;

            if (primaryPath.endsWith(QStringLiteral(".motion.json"), Qt::CaseInsensitive))
                outEntry.featureSummary = summarizeMotionJsonFeatures(primaryPath);
            else
                outEntry.featureSummary = formatLabel;

            if (!cleanDesc.isEmpty())
            {
                outEntry.descriptionText = cleanDesc;
            }
            else
            {
                outEntry.descriptionText = QStringLiteral("主模型文件：%1\n包含文件：%2")
                    .arg(QFileInfo(primaryPath).fileName(), assets.join(QStringLiteral("、")));
            }
            return true;
        }
    } // namespace

    QString resolveCaseLibraryRootDir()
    {
        const QString appDir = QCoreApplication::applicationDirPath();
        const QStringList candidates = {
            QDir(appDir + QStringLiteral("/../案例库")).absolutePath(),
            QDir(appDir + QStringLiteral("/案例库")).absolutePath(),
            QDir(appDir + QStringLiteral("/../../案例库")).absolutePath(),
            QDir(appDir + QStringLiteral("/../../../mxmotion-next/案例库")).absolutePath(),
        };
        for (const QString& cand : candidates)
        {
            if (QFileInfo::exists(cand) && QFileInfo(cand).isDir())
                return cand;
        }
        const QString fallback = QDir(appDir + QStringLiteral("/../案例库")).absolutePath();
        QDir().mkpath(fallback);
        return fallback;
    }

    QVector<CaseLibraryEntry> scanCaseLibraryEntries(const QString& customRootDir)
    {
        QVector<CaseLibraryEntry> out;
        const QString rootPath = customRootDir.trimmed().isEmpty() ? resolveCaseLibraryRootDir() : customRootDir.trimmed();
        QDir rootDir(rootPath);
        if (!rootDir.exists())
            return out;

        const QFileInfoList topDirs = rootDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo& catInfo : topDirs)
        {
            QDir catDir(catInfo.absoluteFilePath());
            const QString catLabel = stripLeadingIndexPrefix(catDir.dirName());
            const QFileInfoList subDirs = catDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);

            if (!subDirs.isEmpty())
            {
                for (const QFileInfo& caseInfo : subDirs)
                {
                    CaseLibraryEntry entry;
                    if (buildEntryFromCaseFolder(QDir(caseInfo.absoluteFilePath()), catLabel, entry))
                        out.push_back(entry);
                }
            }
            else
            {
                // 用户直接放在案例库一级子文件夹内的单套案例
                CaseLibraryEntry entry;
                if (buildEntryFromCaseFolder(catDir, QStringLiteral("自定义案例"), entry))
                    out.push_back(entry);
            }
        }

        // 同时兼容用户直接丢在《案例库》根目录下的独立 .motion.json / .mxcae / .mxmotion 文件
        const QFileInfoList rootFiles = rootDir.entryInfoList(
            {QStringLiteral("*.motion.json"), QStringLiteral("*.mxcae"), QStringLiteral("*.mxmotion")},
            QDir::Files | QDir::NoDotAndDotDot,
            QDir::Name);
        for (const QFileInfo& rf : rootFiles)
        {
            CaseLibraryEntry entry;
            entry.title = rf.completeBaseName();
            entry.category = QStringLiteral("自定义案例");
            entry.primaryFilePath = rf.absoluteFilePath();
            entry.caseFolderPath = rootDir.absolutePath();
            entry.formatLabel = rf.fileName().endsWith(QStringLiteral(".motion.json"), Qt::CaseInsensitive)
                ? QStringLiteral("多体仿真模型")
                : QStringLiteral("多体工程归档");
            entry.featureSummary = rf.fileName().endsWith(QStringLiteral(".motion.json"), Qt::CaseInsensitive)
                ? summarizeMotionJsonFeatures(rf.absoluteFilePath())
                : entry.formatLabel;
            entry.assetFileNames = QStringList{rf.fileName()};
            entry.descriptionText = QStringLiteral("用户放入案例库根目录的工程模型文件：%1").arg(rf.fileName());
            out.push_back(entry);
        }

        return out;
    }

    void openCaseLibraryFolderInExplorer(MxMainWindow* hostWindow)
    {
        const QString dirPath = resolveCaseLibraryRootDir();
        if (hostWindow)
            hostWindow->appendLog(QStringLiteral("案例库：打开本地案例库目录 %1").arg(QDir::toNativeSeparators(dirPath)));
        if (!(qApp && qApp->property("mxmotion_silent_ui").toBool()))
            QDesktopServices::openUrl(QUrl::fromLocalFile(dirPath));
    }

    QDialog* createCaseLibraryDialog(MxMainWindow* hostWindow)
    {
        auto* dlg = new MechMainWindow::mFramelessDialog(hostWindow);
        dlg->setObjectName(QStringLiteral("mxCaseLibraryDialog"));
        dlg->setWindowTitle(QStringLiteral("内置工程案例库"));
        if (hostWindow)
            dlg->setWindowIcon(hostWindow->windowIcon());
        dlg->resize(920, 560);

        const int g = UiMetrics::baseG();
        const int h = UiMetrics::controlHeight();
        const int bodyFont = UiMetrics::bodyFontSize();

        auto* content = new QWidget(dlg);
        auto* rootLay = new QVBoxLayout(content);
        rootLay->setContentsMargins(2 * g, 2 * g, 2 * g, 2 * g);
        rootLay->setSpacing(g);

        auto makeDialogBtn = [&](const QString& text, const QString& objName, int minW, const QString& tip, QWidget* p) {
            auto* b = new QPushButton(text, p);
            b->setObjectName(objName);
            b->setProperty("mxBtnNoMinCap", true);
            b->setProperty("mxBtnNoTheme", true);
            b->setFixedHeight(h);
            b->setMinimumWidth(minW);
            b->setStyleSheet(QStringLiteral(
                "QPushButton { font-family:'%9'; font-size:%11px; color:%1;"
                " background:%2; border:1px solid %3; border-radius:%10px;"
                " width:auto; min-width:%12px; padding:0 12px; }"
                "QPushButton:hover { background:%4; }"
                "QPushButton:pressed, QPushButton:checked { background:%5; color:%6; }"
                "QPushButton:disabled { color:%7; background:%8; }")
                .arg(UiPalette::textHex(),
                     UiPalette::surfaceHex(),
                     UiPalette::borderHex(),
                     UiPalette::hoverHex(),
                     UiPalette::selectedHex(),
                     UiPalette::selectedTextHex(),
                     UiPalette::disabledHex(),
                     UiPalette::panelHex(),
                     UiMetrics::uiFontFamily())
                .arg(UiMetrics::zoneRadius())
                .arg(bodyFont)
                .arg(minW));
            b->setToolTip(tip);
            return b;
        };

        // ================= 1. 顶部领域筛选、关键字检索与案例库文件夹直达栏 =================
        auto* topLay = new QHBoxLayout();
        topLay->setContentsMargins(0, 0, 0, 0);
        topLay->setSpacing(g);

        auto* lblCat = new QLabel(QStringLiteral("所属领域:"), content);
        auto* cmbCat = new QComboBox(content);
        cmbCat->setObjectName(QStringLiteral("mxCaseLibCategoryCombo"));
        cmbCat->setFixedHeight(h);
        cmbCat->setMinimumWidth(168);
        cmbCat->setToolTip(QStringLiteral("按工程应用领域筛选内置案例"));

        auto* lblSearch = new QLabel(QStringLiteral("检索:"), content);
        auto* edSearch = new QLineEdit(content);
        edSearch->setObjectName(QStringLiteral("mxCaseLibSearchEdit"));
        edSearch->setFixedHeight(h);
        edSearch->setClearButtonEnabled(true);
        edSearch->setPlaceholderText(QStringLiteral("输入案例名称、机构类型或物理特征筛选"));

        auto* btnRefresh = makeDialogBtn(
            QStringLiteral("刷新列表"),
            QStringLiteral("mxCaseLibRefreshBtn"),
            84,
            QStringLiteral("重新扫描本地案例库文件夹并刷新可用案例清单"),
            content);
        auto* btnOpenRoot = makeDialogBtn(
            QStringLiteral("打开案例库文件夹"),
            QStringLiteral("mxCaseLibOpenRootBtn"),
            136,
            QStringLiteral("在系统文件管理器中打开内置案例库文件夹，查看或放入新案例"),
            content);

        topLay->addWidget(lblCat, 0);
        topLay->addWidget(cmbCat, 0);
        topLay->addSpacing(g);
        topLay->addWidget(lblSearch, 0);
        topLay->addWidget(edSearch, 1);
        topLay->addWidget(btnRefresh, 0);
        topLay->addWidget(btnOpenRoot, 0);
        rootLay->addLayout(topLay);

        // ================= 2. 中部左右分栏：左侧案例清单表 + 右侧案例工程说明与资产详情 =================
        auto* splitter = new QSplitter(Qt::Horizontal, content);
        splitter->setChildrenCollapsible(false);
        splitter->setHandleWidth(g);

        auto* table = new QTableWidget(splitter);
        table->setObjectName(QStringLiteral("mxCaseLibraryTable"));
        table->setColumnCount(3);
        table->setHorizontalHeaderLabels({
            QStringLiteral("案例名称"),
            QStringLiteral("所属领域"),
            QStringLiteral("模型要素")
        });
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->verticalHeader()->setVisible(false);
        table->verticalHeader()->setDefaultSectionSize(h);
        table->horizontalHeader()->setFixedHeight(h);
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
        table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
        table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        table->setColumnWidth(0, 210);
        table->setColumnWidth(1, 148);
        table->setStyleSheet(QStringLiteral(
            "QTableWidget { border:1px solid %1; border-radius:0px; background:%2; color:%3; gridline-color:%1; font-size:%4px; }"
            "QHeaderView::section { background:%5; color:%3; border:none; border-right:1px solid %1; border-bottom:1px solid %1; padding:0 6px; font-size:%4px; }")
            .arg(UiPalette::borderHex(), UiPalette::surfaceHex(), UiPalette::textHex())
            .arg(bodyFont)
            .arg(UiPalette::headerHex()));

        auto* detailPane = new QWidget(splitter);
        detailPane->setObjectName(QStringLiteral("mxCaseDetailPane"));
        detailPane->setStyleSheet(QStringLiteral(
            "QWidget#mxCaseDetailPane { background:%1; border:1px solid %2; border-radius:0px; }")
            .arg(UiPalette::surfaceHex(), UiPalette::borderHex()));
        auto* detailLay = new QVBoxLayout(detailPane);
        detailLay->setContentsMargins(2 * g, 2 * g, 2 * g, 2 * g);
        detailLay->setSpacing(g);

        auto* lblDetailTitle = new QLabel(QStringLiteral("选择左侧案例查看说明"), detailPane);
        lblDetailTitle->setObjectName(QStringLiteral("mxCaseDetailTitleLbl"));
        lblDetailTitle->setWordWrap(true);
        lblDetailTitle->setStyleSheet(QStringLiteral("font-size:%1px; font-weight:600; color:%2; border:none;")
            .arg(bodyFont + 2)
            .arg(UiPalette::textHex()));

        auto* lblDetailMeta = new QLabel(detailPane);
        lblDetailMeta->setObjectName(QStringLiteral("mxCaseDetailMetaLbl"));
        lblDetailMeta->setWordWrap(true);
        lblDetailMeta->setStyleSheet(QStringLiteral("font-size:%1px; color:%2; border:none;")
            .arg(bodyFont)
            .arg(UiPalette::mutedHex()));

        auto* txtDetailDesc = new QTextEdit(detailPane);
        txtDetailDesc->setObjectName(QStringLiteral("mxCaseDetailDescEdit"));
        txtDetailDesc->setReadOnly(true);
        txtDetailDesc->setStyleSheet(QStringLiteral(
            "QTextEdit { background:%1; color:%2; border:1px solid %3; border-radius:0px; padding:6px; font-size:%4px; }")
            .arg(UiPalette::panelHex(), UiPalette::textHex(), UiPalette::borderHex())
            .arg(bodyFont));

        auto* pathRowLay = new QHBoxLayout();
        pathRowLay->setContentsMargins(0, 0, 0, 0);
        pathRowLay->setSpacing(g);
        auto* edCaseDir = new QLineEdit(detailPane);
        edCaseDir->setObjectName(QStringLiteral("mxCaseFolderPathEdit"));
        edCaseDir->setReadOnly(true);
        edCaseDir->setFixedHeight(h);
        edCaseDir->setToolTip(QStringLiteral("当前所选案例在本地磁盘上的文件夹路径，可直接选中复制"));
        auto* btnLocateCase = makeDialogBtn(
            QStringLiteral("打开此案例目录"),
            QStringLiteral("mxCaseLocateSubdirBtn"),
            120,
            QStringLiteral("在系统文件管理器中打开当前选中案例所在的子文件夹"),
            detailPane);
        pathRowLay->addWidget(edCaseDir, 1);
        pathRowLay->addWidget(btnLocateCase, 0);

        detailLay->addWidget(lblDetailTitle, 0);
        detailLay->addWidget(lblDetailMeta, 0);
        detailLay->addWidget(txtDetailDesc, 1);
        detailLay->addLayout(pathRowLay);

        splitter->addWidget(table);
        splitter->addWidget(detailPane);
        splitter->setStretchFactor(0, 58);
        splitter->setStretchFactor(1, 42);
        rootLay->addWidget(splitter, 1);

        // ================= 3. 底部统计摘要与加载确认栏 =================
        auto* bottomLay = new QHBoxLayout();
        bottomLay->setContentsMargins(0, 0, 0, 0);
        bottomLay->setSpacing(g);

        auto* lblCountSummary = new QLabel(content);
        lblCountSummary->setObjectName(QStringLiteral("mxCaseLibSummaryLbl"));
        lblCountSummary->setStyleSheet(QStringLiteral("font-size:%1px; color:%2;")
            .arg(bodyFont)
            .arg(UiPalette::mutedHex()));

        auto* btnLoadCase = makeDialogBtn(
            QStringLiteral("加载所选案例"),
            QStringLiteral("mxCaseLibLoadBtn"),
            112,
            QStringLiteral("在当前工作台打开所选内置案例的三维几何与多体仿真模型"),
            content);
        auto* btnClose = makeDialogBtn(
            QStringLiteral("关闭"),
            QStringLiteral("mxCaseLibCloseBtn"),
            72,
            QStringLiteral("关闭内置工程案例库窗口"),
            content);

        bottomLay->addWidget(lblCountSummary, 0);
        bottomLay->addStretch(1);
        bottomLay->addWidget(btnLoadCase, 0);
        bottomLay->addWidget(btnClose, 0);
        rootLay->addLayout(bottomLay);

        dlg->setContentWidget(content);

        struct DialogState
        {
            QVector<CaseLibraryEntry> allEntries;
        };
        auto st = std::make_shared<DialogState>();

        auto applyFilterToTable = [=] {
            const QString selCat = cmbCat->currentText();
            const bool filterCat = (cmbCat->currentIndex() > 0 && !selCat.isEmpty());
            const QString kw = edSearch->text().trimmed();

            table->setRowCount(0);
            for (int i = 0; i < st->allEntries.size(); ++i)
            {
                const auto& e = st->allEntries[i];
                if (filterCat && e.category != selCat)
                    continue;
                if (!kw.isEmpty() &&
                    !e.title.contains(kw, Qt::CaseInsensitive) &&
                    !e.category.contains(kw, Qt::CaseInsensitive) &&
                    !e.featureSummary.contains(kw, Qt::CaseInsensitive) &&
                    !e.descriptionText.contains(kw, Qt::CaseInsensitive) &&
                    !e.primaryFilePath.contains(kw, Qt::CaseInsensitive))
                {
                    continue;
                }

                const int r = table->rowCount();
                table->insertRow(r);
                auto* c0 = new QTableWidgetItem(e.title);
                c0->setData(Qt::UserRole, i);
                c0->setToolTip(e.title);
                auto* c1 = new QTableWidgetItem(e.category);
                c1->setToolTip(e.category);
                auto* c2 = new QTableWidgetItem(e.featureSummary);
                c2->setToolTip(e.featureSummary);
                table->setItem(r, 0, c0);
                table->setItem(r, 1, c1);
                table->setItem(r, 2, c2);
            }

            lblCountSummary->setText(QStringLiteral("案例库目录：%1 · 当前显示 %2 / %3 套案例")
                .arg(QDir::toNativeSeparators(resolveCaseLibraryRootDir()))
                .arg(table->rowCount())
                .arg(st->allEntries.size()));

            const bool hasRows = table->rowCount() > 0;
            btnLoadCase->setEnabled(hasRows);
            btnLocateCase->setEnabled(hasRows);
            if (hasRows)
            {
                table->selectRow(0);
            }
            else
            {
                lblDetailTitle->setText(QStringLiteral("未匹配到符合筛选条件的案例"));
                lblDetailMeta->clear();
                txtDetailDesc->setPlainText(QStringLiteral("可清空上方检索词，或点击右上角打开案例库文件夹放入新的工程案例。"));
                edCaseDir->clear();
            }
        };

        auto rescanDiskCatalog = [=] {
            const QString prevCat = cmbCat->currentText();
            st->allEntries = scanCaseLibraryEntries();

            QStringList cats;
            for (const auto& e : st->allEntries)
            {
                if (!cats.contains(e.category))
                    cats.push_back(e.category);
            }

            cmbCat->blockSignals(true);
            cmbCat->clear();
            cmbCat->addItem(QStringLiteral("全部领域"));
            cmbCat->addItems(cats);
            const int prevIdx = cmbCat->findText(prevCat);
            cmbCat->setCurrentIndex(prevIdx >= 0 ? prevIdx : 0);
            cmbCat->blockSignals(false);

            applyFilterToTable();
        };

        QObject::connect(table, &QTableWidget::itemSelectionChanged, dlg, [=] {
            const int r = table->currentRow();
            if (r < 0 || !table->item(r, 0))
                return;
            const int idx = table->item(r, 0)->data(Qt::UserRole).toInt();
            if (idx < 0 || idx >= st->allEntries.size())
                return;
            const auto& e = st->allEntries[idx];
            lblDetailTitle->setText(e.title);
            lblDetailMeta->setText(QStringLiteral("领域：%1   |   类型：%2\n主文件：%3   |   资产：%4")
                .arg(e.category,
                     e.formatLabel,
                     QFileInfo(e.primaryFilePath).fileName(),
                     e.assetFileNames.join(QStringLiteral("、"))));
            txtDetailDesc->setPlainText(e.descriptionText);
            edCaseDir->setText(QDir::toNativeSeparators(e.caseFolderPath));
        });

        QObject::connect(cmbCat, qOverload<int>(&QComboBox::currentIndexChanged), dlg, [=](int) { applyFilterToTable(); });
        QObject::connect(edSearch, &QLineEdit::textChanged, dlg, [=](const QString&) { applyFilterToTable(); });
        QObject::connect(btnRefresh, &QPushButton::clicked, dlg, rescanDiskCatalog);
        QObject::connect(btnOpenRoot, &QPushButton::clicked, dlg, [=] { openCaseLibraryFolderInExplorer(hostWindow); });

        QObject::connect(btnLocateCase, &QPushButton::clicked, dlg, [=] {
            const int r = table->currentRow();
            if (r < 0 || !table->item(r, 0))
                return;
            const int idx = table->item(r, 0)->data(Qt::UserRole).toInt();
            if (idx < 0 || idx >= st->allEntries.size())
                return;
            const QString subDir = st->allEntries[idx].caseFolderPath;
            if (!(qApp && qApp->property("mxmotion_silent_ui").toBool()))
                QDesktopServices::openUrl(QUrl::fromLocalFile(subDir));
        });

        auto loadSelectedCase = [=] {
            if (!hostWindow)
                return;
            const int r = table->currentRow();
            if (r < 0 || !table->item(r, 0))
                return;
            const int idx = table->item(r, 0)->data(Qt::UserRole).toInt();
            if (idx < 0 || idx >= st->allEntries.size())
                return;
            const CaseLibraryEntry chosen = st->allEntries[idx];
            if (hostWindow->openProjectOrCadFile(chosen.primaryFilePath))
            {
                hostWindow->appendLog(QStringLiteral("案例库：已加载内置案例 %1 — %2")
                    .arg(chosen.title, QDir::toNativeSeparators(chosen.primaryFilePath)));
                dlg->accept();
            }
            else if (!(qApp && qApp->property("mxmotion_silent_ui").toBool()))
            {
                MechMainWindow::mFramelessMessageBox::warning(
                    dlg,
                    QStringLiteral("加载案例失败"),
                    QStringLiteral("未能打开案例文件：%1").arg(QDir::toNativeSeparators(chosen.primaryFilePath)));
            }
        };

        QObject::connect(btnLoadCase, &QPushButton::clicked, dlg, loadSelectedCase);
        QObject::connect(table, &QTableWidget::cellDoubleClicked, dlg, [=](int, int) { loadSelectedCase(); });
        QObject::connect(btnClose, &QPushButton::clicked, dlg, &QDialog::reject);

        rescanDiskCatalog();
        return dlg;
    }

    void openCaseLibraryDialog(MxMainWindow* hostWindow)
    {
        if (!hostWindow)
            return;
        if (qApp && qApp->property("mxmotion_silent_ui").toBool())
            return;
        std::unique_ptr<QDialog> dlg(createCaseLibraryDialog(hostWindow));
        dlg->exec();
    }
} // namespace MxUi
