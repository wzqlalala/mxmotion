#include "mStrengthReportContainerProbe.h"

#include "mStrengthReportEngineRunner.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTimer>

#include <cstring>

namespace StrengthReport
{
	namespace
	{
		//EOCD/中央目录签名（zip 规范，little-endian）
		const char ZIP_EOCD_SIG[] = { '\x50', '\x4B', '\x05', '\x06' };
		const char ZIP_CENHDR_SIG[] = { '\x50', '\x4B', '\x01', '\x02' };

		quint16 readU16(const uchar* p) { return quint16(p[0]) | (quint16(p[1]) << 8); }
		quint32 readU32(const uchar* p)
		{
			return quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) | (quint32(p[3]) << 24);
		}

		//CB-11：校验子进程看门狗超时（与引擎 Runner 同 120s 口径——python 挂死时
		//旧实现 _running 恒 true，重校验/状态机永久阻塞，仅重启恢复）
		const int PROBE_WATCHDOG_MS = 120000;
	}

	mStrengthReportContainerProbe::mStrengthReportContainerProbe(QObject* parent)
		: QObject(parent)
	{
	}

	mStrengthReportContainerProbe::~mStrengthReportContainerProbe()
	{
		//CB-11：析构先停看门狗并断开子进程→本对象全部信号，再 kill 运行中子进程——
		//Qt5 QProcess 析构不终止子进程（孤儿 python）；且 waitForFinished 期间 finished
		//同步派发会回调 Dlg 触碰 UI（与 Runner 析构 CB-06 同型脆弱依赖，先断开消除）
		if (_watchdog != nullptr)
			_watchdog->stop();
		const QList<QProcess*> procs = findChildren<QProcess*>();
		for (QProcess* proc : procs)
		{
			proc->disconnect(this);
			if (proc->state() != QProcess::NotRunning)
			{
				proc->kill();
				proc->waitForFinished(2000);
			}
		}
	}

	void mStrengthReportContainerProbe::startWatchdog()
	{
		if (_watchdog == nullptr)
		{
			_watchdog = new QTimer(this);
			_watchdog->setSingleShot(true);
			connect(_watchdog, &QTimer::timeout, this, [this]()
				{
					_timedOut = true;
					if (_activeProcess != nullptr && _activeProcess->state() != QProcess::NotRunning)
						_activeProcess->kill();   //kill 后由对应 finished 回调收尾汇报
				});
		}
		_watchdog->start(PROBE_WATCHDOG_MS);
	}

	QString mStrengthReportContainerProbe::resolveToolsDir(QString& err)
	{
		err.clear();
		//两级确定性定位（与 Runner 的 python 探测同构，无"回溯几层"模糊语义）：
		//①发布形态 appDir=Application → Application/tdr_tools（T-02-a 布局修订=用户指示
		//2026-11-13：随包落盘位由包根/tools/ 迁至 Application/ 下，与 exe 同级）；
		//②开发树 appDir=bin/Debug → 模块根 resource/scripts/tdr_tools（批次 1 源树落位）
		const QStringList candidates
		{
			QCoreApplication::applicationDirPath() + QStringLiteral("/tdr_tools"),
			QCoreApplication::applicationDirPath() + QStringLiteral("/../../resource/scripts/tdr_tools")
		};
		for (const QString& dir : candidates)
		{
			if (QFile::exists(dir + QStringLiteral("/tdr_validate.py")))
				return QDir::cleanPath(dir);
		}
		err = QStringLiteral("未找到容器检查工具目录（tdr_tools，已探测：%1）").arg(candidates.join("; "));
		return QString();
	}

	bool mStrengthReportContainerProbe::structuralCheck(const QString& path,
		QStringList& entryNames, QString& err)
	{
		entryNames.clear();
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly))
		{
			err = QStringLiteral("规则模板文档无法读取：%1（%2）").arg(path, file.errorString());
			return false;
		}
		const QByteArray tail = file.readAll();
		file.close();
		const uchar* base = reinterpret_cast<const uchar*>(tail.constData());
		const qsizetype size = tail.size();

		//EOCD 定位：从尾部反向扫描签名（zip 注释区最长 65535，窗口取 min(22+65535, size)）
		qsizetype eocd = -1;
		const qsizetype window = qMin<qsizetype>(size, 22 + 65535);
		for (qsizetype i = size - 22; i >= size - window && i >= 0; --i)
		{
			if (std::memcmp(base + i, ZIP_EOCD_SIG, 4) == 0)
			{
				eocd = i;
				break;
			}
		}
		if (eocd < 0)
		{
			//【FR-D2 docx-report-5fixes #37】5 处结构层文案仅补容器路径+固定指引句式
			//（原因描述零改写——编排者裁决 §8 决策 4"不全量重写"；判定逻辑零改动）
			err = QStringLiteral("完整性检查失败：文件损坏或非规则模板容器（zip 结构缺失）；"
				"请用最初的 Word 模板在提炼向导重新提炼后再加载；模板包文件：%1").arg(path);
			return false;
		}
		const quint16 entryCount = readU16(base + eocd + 10);
		const quint32 centralOffset = readU32(base + eocd + 16);
		if (centralOffset == 0 || centralOffset >= quint32(size))
		{
			err = QStringLiteral("完整性检查失败：容器 zip 目录损坏；"
				"请用最初的 Word 模板在提炼向导重新提炼后再加载；模板包文件：%1").arg(path);
			return false;
		}
		//中央目录条目名枚举（条目名区内嵌于容器，无需解压）
		qsizetype pos = qsizetype(centralOffset);
		for (quint16 n = 0; n < entryCount && pos + 46 <= size; ++n)
		{
			if (std::memcmp(base + pos, ZIP_CENHDR_SIG, 4) != 0)
			{
				err = QStringLiteral("完整性检查失败：容器目录条目损坏；"
					"请用最初的 Word 模板在提炼向导重新提炼后再加载；模板包文件：%1").arg(path);
				return false;
			}
			const quint16 nameLen = readU16(base + pos + 28);
			if (pos + 46 + nameLen > size)
			{
				err = QStringLiteral("完整性检查失败：容器目录越界；"
					"请用最初的 Word 模板在提炼向导重新提炼后再加载；模板包文件：%1").arg(path);
				return false;
			}
			entryNames.append(QString::fromUtf8(reinterpret_cast<const char*>(base + pos + 46), nameLen));
			//定长头 46+名称+额外区+注释区（额外/注释长度在此不参与后续解析——只按名称链推进需读取它们）
			const quint16 extraLen = readU16(base + pos + 30);
			const quint16 commentLen = readU16(base + pos + 32);
			pos += 46 + nameLen + extraLen + commentLen;
		}
		//关键部件在位核对（02 §2.1.2 容器结构：manifest+规则层）
		if (!entryNames.contains(QStringLiteral("manifest.json"))
			|| !entryNames.contains(QStringLiteral("rules/rules.json")))
		{
			err = QStringLiteral("完整性检查失败：容器缺少 manifest.json 或规则层；"
				"请用最初的 Word 模板在提炼向导重新提炼后再加载；模板包文件：%1").arg(path);
			return false;
		}
		return true;
	}

	void mStrengthReportContainerProbe::probe(const QString& containerPath,
		const QString& datasetJsonPath, QString& err)
	{
		if (_running)
		{
			err = QStringLiteral("容器检查正在进行中");
			return;
		}
		err.clear();
		_pending = Result();
		_timedOut = false;   //CB-11：超时标志随新探测复位
		_containerPath = containerPath;
		_datasetJsonPath = datasetJsonPath;
		if (containerPath.isEmpty() || !QFile::exists(containerPath))
		{
			_pending.status = NotLoaded;
			_pending.message = QStringLiteral("未加载——请选择规则模板文档(.rtdoc)");
			emitResult(_pending);
			return;
		}
		//①结构层（同步快检）：失败=容器损坏立即出结果，不起子进程
		QStringList entryNames;
		QString structErr;
		if (!structuralCheck(containerPath, entryNames, structErr))
		{
			_pending.status = IntegrityFailed;
			_pending.message = structErr;
			emitResult(_pending);
			return;
		}
		runValidateStep();
	}

	void mStrengthReportContainerProbe::runValidateStep()
	{
		//②内容层：tdr_validate.py（全量校验仍由引擎 M1 同套逻辑负责，此处为状态栏快检）
		QString toolsErr;
		const QString toolsDir = resolveToolsDir(toolsErr);
		if (toolsDir.isEmpty())
		{
			_pending.status = IntegrityFailed;
			_pending.message = toolsErr;
			emitResult(_pending);
			return;
		}
		QStringList searched;
		const QString pythonExe = mStrengthReportEngineRunner::resolvePythonExe(&searched);
		if (pythonExe.isEmpty())
		{
			_pending.status = IntegrityFailed;
			_pending.message = QStringLiteral("未找到可用的 python 解释器（已探测：%1）").arg(searched.join("; "));
			emitResult(_pending);
			return;
		}
		//【BUG-01 docx-report-5fixes】捆绑 python 先过 import 冒烟自检再启动校验子进程：
		//捆绑判定=解析结果落在 app 目录旁（appDir/python 开发树两级、appDir/../tools/python
		//发布形态同级）；系统 python3（Linux 兜底）不属软件部署责任，不冒烟直接进入校验
		const QString appDir = QCoreApplication::applicationDirPath();
		const QString toolsPythonDir = QDir::cleanPath(appDir + QStringLiteral("/../tools/python"));
		const bool bundledPython = pythonExe.startsWith(appDir + QLatin1Char('/'))
			|| pythonExe.startsWith(toolsPythonDir + QLatin1Char('/'));
		if (bundledPython)
		{
			runPythonSmokeStep(pythonExe, toolsDir);
			return;
		}
		launchValidateStep(pythonExe, toolsDir);
	}

	void mStrengthReportContainerProbe::runPythonSmokeStep(const QString& pythonExe,
		const QString& toolsDir)
	{
		//冒烟自检本体：<python> -c "import pyexpat"（BUG-01 实证缺口=部署树 DLLs/
		//pyexpat_d.pyd 被删→校验子进程启动即 ModuleNotFoundError 崩，被归因成"容器坏"）。
		//失败=专属归因文案（归 IntegrityFailed 态=复用本批"检查程序运行异常"通道与
		//detailTail 渲染管线，不新增第五出口）；成功=原样进入校验段。
		//实测成本：捆绑 python_d.exe 冷启动 ~1.1s/热态 ~0.18s（2026-11-24 实测），每容器
		//装载一次，相对校验子进程本身耗时可忽略
		QProcess* smoke = new QProcess(this);
		smoke->setProcessChannelMode(QProcess::SeparateChannels);
		const QString containerPath = _containerPath;   //与规则层取出段同款过期结果丢弃口径
		connect(smoke, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
			this, [this, smoke, pythonExe, toolsDir, containerPath](int exitCode, QProcess::ExitStatus exitStatus)
			{
				const QString errText = QString::fromUtf8(smoke->readAllStandardError());
				smoke->deleteLater();
				_running = false;
				_activeProcess = nullptr;
				if (_watchdog != nullptr)
					_watchdog->stop();
				if (_containerPath != containerPath)
					return;   //冒烟期间用户已换容器：丢弃过期结果（_pending 已被新探测重置）
				//CB-11：冒烟段同样受看门狗保护（超时=捆绑环境异常态，按检查超时口径收尾）
				if (_timedOut)
				{
					_timedOut = false;
					_pending.status = IntegrityFailed;
					_pending.message = QStringLiteral("容器检查超时（超过 120 秒未完成），已终止检查进程");
					emitResult(_pending);
					return;
				}
					if (exitCode != 0 || exitStatus != QProcess::NormalExit)
					{
						//缺件归因：ModuleNotFoundError: No module named 'X' 提取模块名；
						//提取不到（解释器崩溃等）给无模块名变体——同一文案族
						QString module;
						const int key = errText.indexOf(QStringLiteral("No module named '"));
						if (key >= 0)
						{
							const int beg = key + QString::fromUtf8("No module named '").size();
							const int end = errText.indexOf(QLatin1Char('\''), beg);
							if (end > beg)
								module = errText.mid(beg, end - beg);
						}
						_pending.status = IntegrityFailed;
						_pending.message = module.isEmpty()
							? QStringLiteral("捆绑检查环境不完整（python 环境自检未通过）"
								"——请重新部署/修复软件安装目录，模板包本身未检出问题")
							: QStringLiteral("捆绑检查环境不完整（缺 %1）"
								"——请重新部署/修复软件安装目录，模板包本身未检出问题").arg(module);
						//detailTail 与"检查程序运行异常"态同款：stderr 尾部≤3 行非空行
						//【BUG-01 顺修】换行分隔（原 prepend 直拼无分隔=渲染成糅行长串）
						QStringList tailLines;
						const QStringList errLines = errText.split(QLatin1Char('\n'));
						for (int i = errLines.size() - 1; i >= 0 && tailLines.count() < 3; --i)
						{
							const QString l = errLines.at(i).trimmed();
							if (!l.isEmpty())
								tailLines.prepend(l);
						}
						_pending.detailTail = tailLines.join(QLatin1Char('\n'));
						emitResult(_pending);
						return;
					}
				//冒烟通过 → 原样进入校验段（链路零变化）
				launchValidateStep(pythonExe, toolsDir);
			});
		_running = true;
		smoke->start(pythonExe, QStringList{ QStringLiteral("-c"), QStringLiteral("import pyexpat") });
		if (!smoke->waitForStarted(5000))
		{
			const QString startErr = smoke->errorString();
			smoke->deleteLater();
			_running = false;
			_activeProcess = nullptr;
			_pending.status = IntegrityFailed;
			_pending.message = QStringLiteral("容器检查进程启动失败：%1").arg(startErr);
			emitResult(_pending);
			return;
		}
		//CB-11：冒烟段挂同款 120s 看门狗（_activeProcess 供超时 kill 与析构定位）
		_activeProcess = smoke;
		startWatchdog();
	}

	void mStrengthReportContainerProbe::launchValidateStep(const QString& pythonExe,
		const QString& toolsDir)
	{
		if (_process == nullptr)
		{
			_process = new QProcess(this);
			_process->setProcessChannelMode(QProcess::SeparateChannels);
			connect(_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
				this, [this](int exitCode, QProcess::ExitStatus exitStatus)
				{
					_running = false;
					_activeProcess = nullptr;
					if (_watchdog != nullptr)
						_watchdog->stop();
					const QByteArray out = _process->readAllStandardOutput();
					const QString text = QString::fromUtf8(out);
					//【FR-D2 docx-report-5fixes】stderr 并入归因材料（此前只读 stdout——
					//校验失败行走 stdout 可解析，但 python 崩溃 Traceback/解释器错误恒走
					//stderr，兜底吞因的根因信息源）
					const QString errText = QString::fromUtf8(_process->readAllStandardError());
					//CB-11：看门狗超时如实汇报（kill→CrashExit，与异常退出区分文案）
					if (_timedOut)
					{
						_timedOut = false;
						_pending.status = IntegrityFailed;
						_pending.message = QStringLiteral("容器检查超时（超过 120 秒未完成），已终止检查进程");
						emitResult(_pending);
						return;
					}
					if (exitStatus != QProcess::NormalExit)
					{
						_pending.status = IntegrityFailed;
						_pending.message = QStringLiteral("容器检查进程异常退出");
						emitResult(_pending);
						return;
					}
					if (exitCode == 0)
					{
						_pending.status = Loaded;
						//"[validate] 模板=<template_id> | 部件=N | 块=N | 槽=N" 取模板名做状态行回显
						const QStringList lines = text.split(QLatin1Char('\n'));
						for (const QString& line : lines)
						{
							const int idx = line.indexOf(QStringLiteral("[validate] 模板="));
							if (idx >= 0)
							{
								const QString seg = line.mid(idx + QString::fromUtf8("[validate] 模板=").size());
								const int end = seg.indexOf(QLatin1Char('|'));
								_pending.templateName = (end >= 0 ? seg.left(end) : seg).trimmed();
								break;
							}
						}
						_pending.message = QStringLiteral("已加载·检查通过");
						runRulesStep();
						return;
					}
					//exitCode!=0："[validate] 校验失败：<msg>"+"  - <条目>" bullets（FR-13 条目级定位）
					QString failMsg;
					QString abnTail;   //【FR-D2】"检查程序运行异常"态的 stderr 尾部摘要
					                   //（仅最终 IntegrityFailed 态并入 Result.detailTail）
					QStringList bullets;
					const QStringList lines = text.split(QLatin1Char('\n'));
					for (const QString& line : lines)
					{
						const int idx = line.indexOf(QStringLiteral("[validate] 校验失败："));
						if (idx >= 0)
							failMsg = line.mid(idx + QString::fromUtf8("[validate] 校验失败：").size()).trimmed();
						const int bullet = line.indexOf(QStringLiteral("  - "));
						if (bullet >= 0)
							bullets.append(line.mid(bullet + 4).trimmed());
					}
					if (failMsg.isEmpty())
					{
						//【FR-D2 docx-report-5fixes】归因分级（替换原无差别兜底"完整性
						//检查失败，请重新提炼"吞因文案）。判定序严格分层（R6）：本分支仅
						//NormalExit+exitCode≠0 且 stdout 无"校验失败："行进入；下方版本
						//特判/bullets 通道判定序不动=E2E 三既有通道零漂移。
						//①python 异常特征（O-8 特征面：Traceback/SyntaxError/usage:/解释器
						//致命输出）→"检查程序运行异常"（容器状态未知，非"容器被改"）；
						//②全无可解析输出→"检查程序未返回原因（退出码 N）"
						QString combined = errText;
						if (!combined.isEmpty() && !text.isEmpty())
							combined += QLatin1Char('\n');
						combined += text;
						static const QStringList s_abnormalFeat{
							QStringLiteral("Traceback (most recent call last)"),
							QStringLiteral("SyntaxError"),
							QStringLiteral("usage:") };
						bool abnormal = false;
						for (const QString& feat : s_abnormalFeat)
						{
							if (combined.contains(feat))
							{
								abnormal = true;
								break;
							}
						}
						if (abnormal)
						{
							failMsg = QStringLiteral("检查程序运行异常，无法确认模板包状态");
							//【BUG-01 顺修】尾部摘要以换行连接（原 prepend 直拼无分隔，
							//detailTail 渲染为糅行长串）
							QStringList tailLines;
							const QStringList errLines = errText.split(QLatin1Char('\n'));
							for (int i = errLines.size() - 1; i >= 0 && tailLines.count() < 3; --i)
							{
								const QString l = errLines.at(i).trimmed();
								if (!l.isEmpty())
									tailLines.prepend(l);
							}
							abnTail = tailLines.join(QLatin1Char('\n'));
						}
						else
						{
							failMsg = QStringLiteral("检查程序未返回原因（已退出，退出码 %1）")
								.arg(exitCode);
						}
					}
					if (failMsg.contains(QStringLiteral("版本不符")))
					{
						//NFR-6：format_version 大版本不符（FR-12④"版本不符"提示口径）
						_pending.status = VersionMismatch;
						_pending.message = QStringLiteral("格式版本不符，请升级程序或按新格式重新提炼");
					}
					else if (!bullets.isEmpty())
					{
						_pending.status = ValidationFailed;
						_pending.message = QStringLiteral("检查失败 %1 条").arg(bullets.size());
						_pending.errors = bullets;
					}
					else
					{
						_pending.status = IntegrityFailed;
						_pending.message = failMsg;
						_pending.detailTail = abnTail;   //仅本态并入（"未返回原因"=空串）
					}
					emitResult(_pending);
				});
		}
		_running = true;
		QStringList args{ toolsDir + QStringLiteral("/tdr_validate.py"), _containerPath };
		if (!_datasetJsonPath.isEmpty())
			args.append(_datasetJsonPath);   //S5-2 instance_key 数组存在性探测需要数据集
		_process->start(pythonExe, args);
		if (!_process->waitForStarted(5000))
		{
			_running = false;
			_activeProcess = nullptr;
			_pending.status = IntegrityFailed;
			_pending.message = QStringLiteral("容器检查进程启动失败：%1").arg(_process->errorString());
			emitResult(_pending);
			return;
		}
		//CB-11：启动成功后挂 120s 看门狗（挂死 python 不再永久阻塞状态机）
		_activeProcess = _process;
		startWatchdog();
	}

	void mStrengthReportContainerProbe::runRulesStep()
	{
		//③槽位清单层：tdr_rules.py get（批次 1 工具的规则层取出子命令）→临时 JSON→QJsonDocument。
		//失败降级为"已加载但槽位清单为空"（校验已过，仅 UI 槽位清单缺数据，不阻断导出）
		QString toolsErr;
		const QString toolsDir = resolveToolsDir(toolsErr);
		const QString pythonExe = mStrengthReportEngineRunner::resolvePythonExe();
		const QString outJson = QDir::temp().absoluteFilePath(
			QStringLiteral("mx_strength_report_tmp/rules_extracted.json"));
		QDir().mkpath(QFileInfo(outJson).absolutePath());
		QFile::remove(outJson);
		if (toolsDir.isEmpty() || pythonExe.isEmpty())
		{
			_pending.message = QStringLiteral("已加载·检查通过（规则层取出失败，槽位清单为空）");
			emitResult(_pending);
			return;
		}
		_running = true;
		const QString containerPath = _containerPath;
		QProcess* getProc = new QProcess(this);
		getProc->setProcessChannelMode(QProcess::SeparateChannels);
		connect(getProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
			this, [this, getProc, outJson, containerPath](int exitCode, QProcess::ExitStatus exitStatus)
			{
				_running = false;
				_activeProcess = nullptr;
				if (_watchdog != nullptr)
					_watchdog->stop();
				getProc->deleteLater();
				if (_containerPath != containerPath)
					return;   //探测期间用户已换容器：丢弃过期结果（_pending 已被新探测重置）
				//CB-11：规则层取出超时降级文案（校验已过，仅槽位清单缺数据，不阻断导出）
				if (_timedOut)
				{
					_timedOut = false;
					_pending.message = QStringLiteral("已加载·检查通过（规则层取出超时，槽位清单为空）");
					emitResult(_pending);
					return;
				}
				if (exitCode != 0 || exitStatus != QProcess::NormalExit)
				{
					_pending.message = QStringLiteral("已加载·检查通过（规则层取出失败，槽位清单为空）");
					emitResult(_pending);
					return;
				}
				QFile file(outJson);
				if (file.open(QIODevice::ReadOnly))
				{
					//CB-16：tdr_rules get 输出为 rules 原文（可含整行 '#' 注释头——
					//tdr_rules.py:37-46 _load_rules_text 原样落盘；引擎 tdrrules.load_rules
					//同口径剥整行注释后消费）。QJsonDocument 不认注释，先剥整行注释再解析，
					//草稿容器（digest 草稿态 rules）也能正常出槽位清单（JSON 字符串值内 '#' 
					//不可能出现在行首——字符串内换行恒为 \n 转义，整行判据安全）
					const QStringList rawLines =
						QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
					QStringList jsonLines;
					jsonLines.reserve(rawLines.size());
					for (const QString& line : rawLines)
					{
						if (!line.trimmed().startsWith(QLatin1Char('#')))
							jsonLines.append(line);
					}
					file.close();
					_pending.rulesDocument =
						QJsonDocument::fromJson(jsonLines.join(QLatin1Char('\n')).toUtf8());
				}
				emitResult(_pending);
			});
		getProc->start(pythonExe,
			QStringList{ QStringLiteral("-u"), toolsDir + QStringLiteral("/tdr_rules.py"),
				QStringLiteral("get"), _containerPath, outJson });
		if (!getProc->waitForStarted(5000))
		{
			_running = false;
			_activeProcess = nullptr;
			getProc->deleteLater();
			_pending.message = QStringLiteral("已加载·检查通过（规则层取出失败，槽位清单为空）");
			emitResult(_pending);
			return;
		}
		//CB-11：第二段（tdr_rules get）同样挂 120s 看门狗
		_activeProcess = getProc;
		startWatchdog();
	}

	void mStrengthReportContainerProbe::emitResult(const Result& result)
	{
		emit finished(result);
	}

	bool mStrengthReportContainerProbe::isRunning() const
	{
		return _running;
	}
}
