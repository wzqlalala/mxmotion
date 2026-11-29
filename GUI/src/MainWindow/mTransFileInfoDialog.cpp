#include "mTransFileInfoDialog.h"
#include "ui_mTransFileInfoDialog.h"

//Qt
#include <QFile>
#include <QTextStream>
#include <QFileInfo>
#include <QDir>
#include <mAppConfiguration.h>


//MBasicFunction
#include "mOtherFunction.h"
#include "mGlobalSignals.h"
#include "mLanguageVarible.h"

#include "mIOFileManager.h"

using namespace MAppConfiguration;
using namespace MxFunctions;
//using namespace MechPreData;
namespace MechMainWindow
{
	mTransFileInfoDialog::mTransFileInfoDialog(QWidget *parent): mFramelessDialog(parent)
	{
		_ui = new Ui::mTransFileInfoDialog;
		//.ui 顶层布局装进内容容器再交给基类（基类 this 的布局已被标题栏占用，
		//直接 setupUi(this) 会被 Qt 拒绝挂载）
		QWidget* content = new QWidget(this);
		_ui->setupUi(content);
		setContentWidget(content);

		_solverProcess = new QProcess;
		connect(_solverProcess, SIGNAL(finished(int, QProcess::ExitStatus)), this, SLOT(slot_processFinished(int, QProcess::ExitStatus)));

		//初始化错误表格
		_ui->tableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_ui->tableWidget->setColumnCount(4);
		_ui->tableWidget->verticalHeader()->setHidden(true);
		_ui->tableWidget->resizeColumnsToContents();
		QStringList headerText1;
		headerText1 << QString("序号") << QString("文件行数") << QString("内容") << QString("错误原因");
		
		_ui->tableWidget->setHorizontalHeaderLabels(headerText1);
		_ui->tableWidget->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
		_ui->tableWidget->horizontalHeader()->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_ui->tableWidget->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
		_ui->tableWidget->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
		_ui->tableWidget->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
		_ui->tableWidget->horizontalHeader()->setHighlightSections(false);
		_ui->tableWidget->horizontalHeader()->setStyleSheet("QHeaderView:section{background:rgb(218,218,218);}");

		//初始化警告表格
		QStringList headerText2;
		headerText2 << QString("序号") << QString("文件行数") << QString("内容") << QString("警告原因");
		_ui->label_5->setText("文件");
		_ui->label->setText("转换完成，存在以下错误或警告信息，请查看！");
		_ui->label_2->setText("以上错误或警告信息可能导致文件转换不成功，是否继续？");
		_ui->tabWidget->setTabText(0, "错误");
		_ui->tabWidget->setTabText(1, "警告");
		_ui->pushButton->setText("是");
		_ui->pushButton_2->setText("否");

		//连接信号与槽
		connect(_ui->pushButton, SIGNAL(clicked()), this, SLOT(slot_okButton()));
		connect(_ui->pushButton_2, SIGNAL(clicked()), this, SLOT(slot_noButton()));
		connect(this, SIGNAL(readMxFileSig(const QString&)), MechIOFile::mIOFileManager::getInstance(), SLOT(slot_importSolveFile(const QString&)));
		connect(this, SIGNAL(readMeshFileSig(const QString&)), MechIOFile::mIOFileManager::getInstance(), SLOT(slot_importMeshFile(const QString&)));
	}

	mTransFileInfoDialog::~mTransFileInfoDialog()
	{
		if (_solverProcess != nullptr)
		{
			_solverProcess->terminate();
			_solverProcess->waitForFinished();
			delete _solverProcess;
			_solverProcess = nullptr;
		}

	}

	void mTransFileInfoDialog::transMxFile(const QString& fileName, bool isMeshFile)
	{
		//判断文件是否存在
		QFileInfo finfo(fileName);
		if (!finfo.exists())
		{
			mGlobalSignals::getInstance()->outputMessageSig(2, mLanguageVarible::FindLanguageValue("文件不存在!"));
			return;
		}
		_isMeshFile = isMeshFile;
		mGlobalSignals::getInstance()->outputMessageSig(0, mLanguageVarible::FindLanguageValue("开始转换文件..."));
		QString solverpath = QDir(qApp->applicationDirPath() + "/mxlibi/MxSim.exe").absolutePath();
		_fname = QDir::toNativeSeparators(fileName);
		QStringList cmdparas = QStringList{ "-i", _fname, "-trans" };
		if (_solverProcess->state() == QProcess::NotRunning)
		{
			_solverProcess->start(solverpath, cmdparas);
		}
	}

	void mTransFileInfoDialog::mousePressEvent(QMouseEvent * event)
	{
		if (event->button() == Qt::MiddleButton)
		{
			//确定
			this->slot_okButton();
		}
	}

	void mTransFileInfoDialog::showTableInfo(const QString& filename)
	{
		_ui->tableWidget->setRowCount(0);

		//显示文件名
		QFileInfo finfo(filename);
		QString fname = finfo.baseName().remove("_tranform");
		_ui->label_4->setText(fname);

		//读取文件中的信息
		QFile file(filename);
		if (file.open(QIODevice::ReadOnly | QIODevice::Text))
		{
			QString linetext;
			QTextStream reader(&file);
			while (!reader.atEnd())
			{
				linetext = reader.readLine();
				if (linetext.contains("*ERROR"))
				{
					linetext = reader.readLine();
					QString lineindex = mOtherFunction::getParenthesesContent(linetext);
					QString content;
					QStringList linelist = linetext.split(")");
					if (linelist.size() > 1)
					{
						QString str1 = linelist.at(1).simplified();
						QStringList str1list = str1.split(":");
						if (str1list.size() > 1)
						{
							content = str1list.at(1).simplified();
						}
						else
						{
							content = str1;
						}
					}
					else
					{
						content = linetext;
					}

					int nrow = _ui->tableWidget->rowCount();
					_ui->tableWidget->insertRow(nrow);
					_ui->tableWidget->setItem(nrow, 0, new QTableWidgetItem(MxFunctions::mNumberToString(nrow + 1)));
					_ui->tableWidget->setItem(nrow, 1, new QTableWidgetItem(lineindex));
					_ui->tableWidget->setItem(nrow, 2, new QTableWidgetItem(content));

					linetext = reader.readLine();
					_ui->tableWidget->setItem(nrow, 3, new QTableWidgetItem(linetext));
				}
			}
		}
	}

	void mTransFileInfoDialog::sendReadMxFileSig()
	{
		if (_isMeshFile)
		{
			emit readMeshFileSig(_mxFileName);
		}
		else
		{
			emit readMxFileSig(_mxFileName);
		}
	}

	void mTransFileInfoDialog::slot_okButton()
	{
		sendReadMxFileSig();
		this->close();
	}

	void mTransFileInfoDialog::slot_noButton()
	{
		this->close();
	}

	void mTransFileInfoDialog::slot_processFinished(int exitCode, QProcess::ExitStatus exitStatus)
	{
		if (exitStatus == QProcess::NormalExit)
		{
			mGlobalSignals::getInstance()->outputMessageSig(0, mLanguageVarible::FindLanguageValue("文件转换完成"));
			int index = _fname.lastIndexOf(".");
			QString fileName = _fname.left(index) + ".mx";
			_mxFileName = QDir::fromNativeSeparators(fileName);

			QFileInfo finfo(_fname);
			//判断是否有错误信息文件生成
			QString infofile = finfo.baseName() + "_tranform.msg";
			QFileInfoList list = finfo.absoluteDir().entryInfoList(QStringList{ infofile });
			if (list.size() > 0)
			{
				QString listfile = list.at(0).absoluteFilePath();
				QFile ifn(listfile);
				if (ifn.size() > 0)
				{
					showTableInfo(listfile);
				}
			}

			sendReadMxFileSig();
		}
		else
		{
			mGlobalSignals::getInstance()->outputMessageSig(0, mLanguageVarible::FindLanguageValue("文件转换失败"));
		}
	}
}