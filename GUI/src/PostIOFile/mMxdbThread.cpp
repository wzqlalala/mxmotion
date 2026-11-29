#include "mMxdbThread.h"

#include "mPostDataManager.h"
#include "mAppConfiguration.h"
#include "mModelData.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mGlobalSignals.h"

#include "MxdbReaderCore/NewSingleMxdbReader.h"
#include "mIMxdbFileNewChain.h" // 新链：桥翻译+搬运层（D 阶段替换 MxdbDataBuilder）
#include "mPostBridgeAttach.h"  // X1 1d-B：registerPostBridgeValueSelection/invalidate（登记-only 收缩件）
#include "PostBridge/PostCorpusQuery.h" // X1 1d-B：q 薄壳（readNewFormatScalarValues 节点域换算）
#include "LowCPlusDefine.h"

#include <QFileInfo>
#include <QDebug>
#include <QVector3D>
#include <QFile>
#include <QApplication>
#include <QDateTime>
#include <QMatrix4x4>
#include <QSet>
#include <climits>
#include <cfloat>
#include "mOtherFunction.h"
using namespace PostData;

//#define TESTCODE

namespace MIOFile
{
	using namespace MxdbReader;

	// 全局按文件路径缓存 varByte -> MxdbVariable，避免按需读取时每个新 mMxdbThread
	// 实例都重新 readInitialFrame() 重建该映射。导入时填充一次，后续共享。
	static QHash<QString, QHash<long long, MxdbReader::MxdbVariable>> g_varByteCacheByFile;

	// 与 mIMxdbFile1.cpp:162 相同的静态文案翻译函数（内部链接，同名不冲突）
	static QString translateMxdbMessage(MxdbMessageCode code, const std::vector<std::string>& args)
	{
		const bool isChinese = MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
		switch (code) {
		case MxdbMessageCode::ReadingModelData:
			return isChinese ? QStringLiteral("正在读取模型数据...") : QStringLiteral("Reading model data...");
		case MxdbMessageCode::ReadingResultFrameVariables:
			return isChinese ? QStringLiteral("正在读取结果帧变量信息...") : QStringLiteral("Reading variable information from result frame...");
		case MxdbMessageCode::ResultFrameReadSuccess:
			return isChinese ? QStringLiteral("结果帧文件数据读取成功！") : QStringLiteral("The result frame file data is read successfully!");
		case MxdbMessageCode::FileNotFound:
			return isChinese ? QString("文件%1不存在！").arg(QString::fromStdString(args.empty() ? std::string() : args[0])) : QString("File %1 does not exist!").arg(QString::fromStdString(args.empty() ? std::string() : args[0]));
		case MxdbMessageCode::FileOpenFailed:
			return isChinese ? QString("文件%1打开失败！").arg(QString::fromStdString(args.empty() ? std::string() : args[0])) : QString("File %1 open failed!").arg(QString::fromStdString(args.empty() ? std::string() : args[0]));
		case MxdbMessageCode::FileVersionInvalid:
			return isChinese ? QString("文件%1版本错误！").arg(QString::fromStdString(args.empty() ? std::string() : args[0])) : QString("File %1 version error!").arg(QString::fromStdString(args.empty() ? std::string() : args[0]));
		case MxdbMessageCode::NodeCountZero:
			return isChinese ? QStringLiteral("节点总数为0！") : QStringLiteral("The total number of nodes is 0!");
		case MxdbMessageCode::PartCountZero:
			return isChinese ? QStringLiteral("部件总数为0！") : QStringLiteral("The total part number of nodes is 0!");
		case MxdbMessageCode::PartCount:
			return isChinese ? QString("部件数：%1！").arg(QString::fromStdString(args.empty() ? std::string() : args[0])) : QString("Part Number:%1").arg(QString::fromStdString(args.empty() ? std::string() : args[0]));
		case MxdbMessageCode::ReadingPartInfo:
			return isChinese ? QString("正在读取零件%1信息！").arg(QString::fromStdString(args.empty() ? std::string() : args[0])) : QString("Reading information for part %1!").arg(QString::fromStdString(args.empty() ? std::string() : args[0]));
		case MxdbMessageCode::ElementTypeUnknown:
			return isChinese ? QString("不存在的单元类型为 (%1); 第%2个零件(%3)的第%4个单元")
				.arg(QString::fromStdString(args.size() > 0 ? args[0] : std::string()))
				.arg(QString::fromStdString(args.size() > 1 ? args[1] : std::string()))
				.arg(QString::fromStdString(args.size() > 2 ? args[2] : std::string()))
				.arg(QString::fromStdString(args.size() > 3 ? args[3] : std::string()))
				: QString("Unknown element type (%1); part %2 (%3), element %4")
				.arg(QString::fromStdString(args.size() > 0 ? args[0] : std::string()))
				.arg(QString::fromStdString(args.size() > 1 ? args[1] : std::string()))
				.arg(QString::fromStdString(args.size() > 2 ? args[2] : std::string()))
				.arg(QString::fromStdString(args.size() > 3 ? args[3] : std::string()));
		case MxdbMessageCode::ElementTypeEmpty:
			return isChinese ? QString("单元类型为空; 第%1个零件(%2)的第%3个单元")
				.arg(QString::fromStdString(args.size() > 0 ? args[0] : std::string()))
				.arg(QString::fromStdString(args.size() > 1 ? args[1] : std::string()))
				.arg(QString::fromStdString(args.size() > 2 ? args[2] : std::string()))
				: QString("Element type is empty; part %1 (%2), element %3")
				.arg(QString::fromStdString(args.size() > 0 ? args[0] : std::string()))
				.arg(QString::fromStdString(args.size() > 1 ? args[1] : std::string()))
				.arg(QString::fromStdString(args.size() > 2 ? args[2] : std::string()));
		case MxdbMessageCode::CountOutOfRange:
			return isChinese ? QString("结果文件数据块%1的数量%2非法（超出文件剩余字节），文件可能已损坏！")
				.arg(QString::fromStdString(args.size() > 0 ? args[0] : std::string()))
				.arg(QString::fromStdString(args.size() > 1 ? args[1] : std::string()))
				: QString("Result file block %1 count %2 is invalid (exceeds remaining file bytes); the file may be corrupted!")
				.arg(QString::fromStdString(args.size() > 0 ? args[0] : std::string()))
				.arg(QString::fromStdString(args.size() > 1 ? args[1] : std::string()));
		default:
			// 库内通用告警（code=None）的文案放在 args[0]：透出给输出窗口，避免
			// 集合块错位、objectCount 语义兼容等告警被静默吞掉
			if (!args.empty() && !args[0].empty())
				return QString::fromStdString(args[0]);
			return QString();
		}
	}


	//迁移辅助：calcu* 统一返回 double 容器后，float 输出容器在此转换
	static QHash<int, float> toFloatHashF(const QHash<int, double>& src)
	{
		QHash<int, float> dst;
		dst.reserve(src.size());
		for (auto it = src.constBegin(); it != src.constEnd(); ++it)
			dst.insert(it.key(), static_cast<float>(it.value()));
		return dst;
	}

	// 通用矢量变量 Mag 推断：包含 X/Y/Z 三矢量分量且不含 vonMises 等量时应启用 Mag
	static bool inferMagFromComponents(const QString& varName, const QStringList& compoNames)
	{
		if (compoNames.size() < 2)
			return false;
		static const QSet<QString> vectorCompos = { QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z") };
		static const QSet<QString> scalarMarkers = { QStringLiteral("vonMises"), QStringLiteral("mises"),
			QStringLiteral("Tresca"), QStringLiteral("tresca"), QStringLiteral("MaxPrincipal"),
			QStringLiteral("MidPrincipal"), QStringLiteral("MinPrincipal"), QStringLiteral("MaxShear"),
			QStringLiteral("Intensity"), QStringLiteral("Equivalent") };
		for (const QString& marker : scalarMarkers)
		{
			if (varName.contains(marker, Qt::CaseInsensitive))
				return false;
		}
		int vectorHits = 0;
		for (const QString& c : compoNames)
		{
			if (vectorCompos.contains(c.trimmed()))
				++vectorHits;
		}
		return vectorHits >= 3;
	}

	mMxdbThread::mMxdbThread(const QString& inp_file, QObject* parent)
		: QThread(parent)
	{
		_inpFlag = false;

		mPathName = inp_file;
		QFileInfo file(mPathName);
		mModelName = file.baseName();
        _fileSize = file.size();
		connect(this, SIGNAL(finished()), this, SLOT(slot_readVarValue()));

	}

	mMxdbThread::~mMxdbThread()
	{
	}

	bool mMxdbThread::isReadSuccess()
	{
		return _inpFlag;
	}

	QString mMxdbThread::getPathName()
	{
		return mPathName;
	}

	QString mMxdbThread::getModelName()
	{
		return mModelName;
	}


    bool mMxdbThread::readModelAndFrameInfo()
    {
        // 新版记录式格式（601/602）open() 需全文件扫描建帧索引（记录无长度字段、
        // 单元变量值区逐单元推进，大文件耗时较长），先读文件头给一条提示，
        // 避免"正在读取模型数据"出现前界面长时间静默；仅在导入链路发一次，
        // 按需读取的重复 open 不提示
        {
            unsigned int headVersion = 0;
            std::ifstream headStream;
#ifdef _WIN32
            headStream.open(mPathName.trimmed().toStdWString(), std::ios::in | std::ios::binary);
#else
            headStream.open(mPathName.trimmed().toLocal8Bit().constData(), std::ios::in | std::ios::binary);
#endif
            if (headStream)
                headStream.read(reinterpret_cast<char*>(&headVersion), sizeof(headVersion));
            if (headVersion == 0xA1B1C601 || headVersion == 0xA1B1C602)
            {
                //仅大文件提示（小文件扫描毫秒级完成，提示反而是噪音）
                if (_notifyScanHint && QFileInfo(mPathName).size() > 50LL * 1024 * 1024)
                {
                    const bool isChinese = MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
                    mGlobalSignals::getInstance()->outputMessageSig(0,
                        isChinese ? QStringLiteral("正在扫描新版格式文件建立帧索引（仅首次，文件较大时约需半分钟），请稍候…")
                                  : QStringLiteral("Scanning new-format file to build frame index (first open only; may take up to half a minute for large files), please wait..."),
                        true);
                }
            }
        }
        if (!openFileStatus(mPathName))
            return false;

        // 601/602（新版记录式格式）走通用基类接口；201/202 需要 legacy 专有接口（装配树等）
        auto* newFormatReader = isNewFormatFile()
            ? dynamic_cast<MxdbReader::NewFormatMxdbReader*>(_reader.get()) : nullptr;
        auto* legacyReader = newFormatReader != nullptr
            ? nullptr : dynamic_cast<NewSingleMxdbReader*>(_reader.get());
        if (newFormatReader == nullptr && legacyReader == nullptr)
            return false;
        MxdbReader::MxdbReaderBase* reader = _reader.get();

        // X1 1d（P4-b 收口）：201/202 旧单文件格式断供（裁定②——与 native/vtk
        // 同口径：入口保留报错，601/602 团队新格式全功能在）。legacy 专有数据面
        //（装配树/初始帧变量预登记/位移预读）无 corpus 对接口；断供门收口全部
        // 入口（单文件导入+懒读器构造），失败经 finished 信号走普通失败路径。
        // W3/W4 恢复点=本门+git 历史中的装配树段/convertFrameVariables legacy
        // 实参分支/fillLegacyDisplacement（X1 前最后提交）
        if (legacyReader != nullptr)
        {
            const bool isCn = MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
            mGlobalSignals::getInstance()->outputMessageSig(2, isCn
                ? QStringLiteral("201/202 旧格式结果导入暂不可用，将在后续版本恢复。")
                : QStringLiteral("Legacy 201/202 result file import is temporarily unavailable and will be restored in a later version."),
                true);
            return false;
        }

        // D 阶段切新链：桥翻译+搬运层（chunks 传空=与旧链"值不进 build、
        // convertFrameVariables 自理"逐位对齐；201/202 平价对账见战役档案
        // d_legacy_parity，N2 语料红=0——该链已随 1d 断供下课）。
        // 团队新版记录式格式（601/602）同样经 newChain 投影：reader 层统一解析，
        // 帧数取自 newFormatReader（团队 c7502f162 的进账，团队原在旧翻译器
        // MxdbDataBuilder 里做的 v07 落库，由新链 projectInitial/projectResult 承接）
        MxNewChainSession newChain;
        const int totalFrames = newFormatReader != nullptr
            ? static_cast<int>(newFormatReader->frameCount())
            : static_cast<int>(legacyReader->frameCount());

        // 第 0 帧：初始帧（模型 + 变量信息）
        {
            MxdbReader::MxdbInitialFrame initFrame;
            try {
                initFrame = reader->readInitialFrame();
            } catch (const std::exception& e) {
                // 损坏文件可抛 bad_alloc 等（垃圾数量字段触发超大 resize）
                qWarning() << "mMxdbThread: legacy initial frame read exception:" << e.what();
                mGlobalSignals::getInstance()->outputMessageSig(2,
                    tr("初始帧读取异常（%1），文件可能已损坏！").arg(e.what()), true);
                return false;
            }
            if (!newChain.projectInitial(initFrame))
                return false;
            // 新格式初始帧无变量（readVariableInfos 返回空）；201/202 初始帧
            // 可带变量的预登记随断供下课（X1 1d）
            convertFrameVariables(reader->readVariableInfos(), 1);
            mGlobalSignals::getInstance()->setProgressBarValue(0);
        }

        // 结果帧：1 .. totalFrames-1（初始帧占 [1]，结果帧从 [2] 开始，与旧版一致）
        for (int fi = 1; fi < totalFrames; ++fi)
        {
            MxdbReader::MxdbResultFrame frame;
            try {
                frame = reader->readResultFrame();
            } catch (const std::exception& e) {
                // 损坏文件可抛 bad_alloc 等；跳过该帧而非让线程崩溃
                qWarning() << "mMxdbThread: legacy result frame" << (fi + 1) << "read exception:" << e.what();
                mGlobalSignals::getInstance()->outputMessageSig(2,
                    tr("结果帧%1读取异常（%2），该帧已跳过，文件可能已损坏！").arg(fi + 1).arg(e.what()), true);
                continue;
            }
            if (!newChain.projectResult(frame, mPathName, fi + 1))
            {
                // S6 帧装载回归诊断（2026-11-09）：失败透出到输出窗口，防结果帧
                // 静默丢失后切帧死等（H2 类失败弹窗由适配器 reportProjectError 发出）
                mGlobalSignals::getInstance()->outputMessageSig(2,
                    tr("结果帧%1构建失败，该帧已跳过（详见调试日志）").arg(fi + 1), true);
                continue;
            }

			// X1 1d-C：db 帧登记段（getModelData/帧名帧文件覆写/appendModelData）随 session-only 化删除——
			// 帧元数据由帧表登记处按名供给。

            // 引用帧（sameFrame=0/n）的拓扑与被引用帧完全一致（cloneModelData 克隆而来），
            // 统一记 0/n，不在导入期单独做网格面解析；显示期经跨帧面缓存复用
            _flag.insert(fi + 1, frame.sameFrame);

            convertFrameVariables(frame.variables, fi + 1);
            mGlobalSignals::getInstance()->setProgressBarValue(totalFrames > 0 ? 90 * fi / totalFrames : 0);
        }

		// X1 1d-C：db 网格面解析段（ParseMesh/buildUniqueFaceTopology/跨帧面缓存）随 session-only 化删除
		//（产物只服务旧桥渲染；V2 面拓扑由渲染侧自算）。

        // T1b（P4-b 稳定组）：本链是单文件导入（201/202 断供后仅 601/602），
        // 收尾处把桥会话按名双键入册
        // 入册，与 mIMxdbFile1 多文件链（T1a 恒化）同款。桥会话
        // （postbridge::PostCorpus，导入语料的终态数据源）的初始模型与逐帧
        // 翻译件在 projectInitial/projectResult 内部已恒化积累（两链共用
        // MxNewChainSession 同一份代码），本链此前只差收尾不入册——不登记则
        // 面板批经 findPostCorpusQuery(QString()) 领查询句柄 q 时，该导入形态恒领到
        // 空 q。帧文件表按在场事实登记：本链每一帧都来自同一个单文件
        // mPathName；读取异常被跳过的帧在表中留空槽位，与 db 缺帧一一对应，
        // 那些帧的值装载失败时按 fail-soft 处理。会话非空的前提是初始模型已
        // 投影成功（makeBridgeSessionOpaque 内部判 model0）；构建失败=无登记
        //（fail-soft 不变）。
        std::shared_ptr<void> bridgeSession = newChain.makeBridgeSessionOpaque();
        if (bridgeSession)
            MIOFile::storePostBridgeSession(mPathName, mModelName, std::move(bridgeSession)); // X1 1d-C：名键自推（file=路径，name=baseName——与旧 db 构造同规则）
        // X1 1d-B：帧表随会话一并登记（懒读器元数据源——本链 read* 族换源
        // 在后续笔落，先登记不破坏现行 db 读路径）
        {
            QVector<MIOFile::MxFrameEntryInfo> frameTable;
            newChain.exportFrameTable(frameTable);
            MIOFile::storePostFrameTable(mPathName, mModelName, std::move(frameTable));
        // X1 1d-C：集合四桶随导入完成侧直投（旧投影层 buildSets 的 GUI 侧
        // 对应物，集合数据流不再经过 db；partSets 恒空=与旧 db 侧逐位等价）
        MIOFile::storePostSetStore(mPathName, mModelName, newChain.makeSetStore());
        }

        return true;
    }

	bool mMxdbThread::readVarDatas(const QString& filePath, int f, const QString& varName, const QString& compoName, const QString& layer, const QString& complex, Compones& componeData, QVector<double> local)
	{
		bool isSuccess = openFileStatus(filePath);
		if (!isSuccess)
			return false;

		// X1 1d-B：元数据源换帧表登记处（db 退役）；201/202 值区解析体随断供
		// 删除——601/602 经 readNewFormatScalarValues 直读（varByte 全局缓存
		// 键不变）。f==0 折到初始帧 [1] 与旧 db 取帧口径一致。
		const int frameSlot = (f == 0) ? 1 : f;
		MIOFile::MxFrameEntryInfo entry;
		if (!MIOFile::findPostFrameEntry(filePath, frameSlot, entry))
			return false;
		const auto corpusQuery = MIOFile::findPostCorpusQuery(filePath);
		MIOFile::MxFrameVarInfo curVarInfo;
		bool varFound = false;
		for (const auto& v : entry.vars)
		{
			if (v.varName == varName)
			{
				curVarInfo = v;   // X1 步骤 3：过渡桥撤（MxFrameVarInfo 直用）
				varFound = true;
				break;
			}
		}
		if (!varFound)
			return false; // 该帧不存在此变量（如 SolidColor 伪变量），避免无效偏移解析越界

		componeData.isD = true;
		componeData.frameID = f;

		// 新格式（601/602）：值布局由 reader 返回结构携带，统一按分量名/截面
		// 点层/复数方式取标量（键契约=节点连续 cid/单元真实 id，经 q 换算）
		if (!isNewFormatFile())
			return false; // 201/202 断供（X1 1d-A），legacy 解析体已删
		QHash<int, double> vals;
		int valueType = -1;
		if (!readNewFormatScalarValues(curVarInfo, compoName, layer, complex, vals, valueType, corpusQuery))
			return false;
		componeData.isD = true;
		componeData.frameID = f;
		componeData.flag = valueType; // 0 节点 / 1 单元
		componeData.isNodeFace = false;
		componeData.value1 = vals;    // addResultValue 合并 value1/value2，新格式单元值统一进 value1
		return true;
	}

	bool mMxdbThread::readVarDatas(const QString& filePath, int f, const QString& varName, const QString& compoName, const QString& layer, const QString& complex, QVector<double> local)
	{
		Q_UNUSED(local);
		// X1 1d-B：单文件链云图/动画读值——值只写 db（旧桥渲染消费），v2 无
		// 消费，与 mIMxdbFile1 八参重载同口径收缩为登记-only（201/202 值区解
		// 析体随断供删除；601/602 登记查询条件后由 V2 值层 MxValueSource 直读）。
		const int frameSlot = (f == 0) ? 1 : f;
		MIOFile::MxFrameEntryInfo entry;
		if (!MIOFile::findPostFrameEntry(filePath, frameSlot, entry))
			return false;
		const int nvar = entry.vars.size();
		for (int i = 0; i < nvar; ++i)
		{
			if (entry.vars.at(i).varName == varName)
			{
				MIOFile::registerPostBridgeValueSelection(filePath, f, varName, compoName,
					layer, complex, entry.vars.at(i).varType);
				MIOFile::invalidatePostRenderValueCaches(filePath, f);
				return true;
			}
		}
		return false;
	}

	bool mMxdbThread::readVarDatas(const QString & filePath, int f, const QString & varName, const QStringList & compos, const QString & layer, const QString & complex, QVector<double> local, std::set<int> selids, QHash<QString, QHash<int, double>>& allVals, int & flag)
	{
		// X1 1d-B：输出结果族读链（201/202 legacy 解析体）随断供退役，生产
		// 调用面为零（仅 verify 测试）。保留签名供 verify 编译，恒 false。
		Q_UNUSED(filePath); Q_UNUSED(f); Q_UNUSED(varName); Q_UNUSED(compos);
		Q_UNUSED(layer); Q_UNUSED(complex); Q_UNUSED(local); Q_UNUSED(selids);
		Q_UNUSED(allVals); Q_UNUSED(flag);
		return false;
	}

	bool mMxdbThread::readVarDatas(const QString & filePath, int f, const QString & varName, const QStringList & compos, const QString & layer, const QString & complex, QVector<double> local, QHash<QString, QHash<int, double>>& allVals, int& flag)
	{
		// X1 1d-B：同上（九参重载注）——legacy 输出族断供桩，仅 verify 编译面。
		Q_UNUSED(filePath); Q_UNUSED(f); Q_UNUSED(varName); Q_UNUSED(compos);
		Q_UNUSED(layer); Q_UNUSED(complex); Q_UNUSED(local);
		Q_UNUSED(allVals); Q_UNUSED(flag);
		return false;
	}

	bool mMxdbThread::readElemData(const QString & filePath, int f, const QString & varName, const QString & compoName, const QString & layer, const QString & complex, QVector<double> local, std::set<int> eleids)
	{
		// X1 1d-B：单元含节点查询为 legacy（201/202）专有读链，随断供退役
		//（生产调用面为零，仅 verify 测试）。保留签名供 verify 编译，恒 false。
		Q_UNUSED(filePath); Q_UNUSED(f); Q_UNUSED(varName); Q_UNUSED(compoName);
		Q_UNUSED(layer); Q_UNUSED(complex); Q_UNUSED(local); Q_UNUSED(eleids);
		return false;
	}

	bool mMxdbThread::readFlattenStress(const QString& filePath, int f, const QString& varName, const QString& compoName, const QString& layer, const QString& complex, QVector<double> local)
	{
		Q_UNUSED(compoName);
		Q_UNUSED(layer);
		Q_UNUSED(complex);
		Q_UNUSED(local);
		// X1 1d-B：磨平值链（读值→散布/平均→写 db）只服务旧桥渲染，v2 无磨
		// 平口——与 mIMxdbFile1 同款收缩为查帧表验变量在场即返回（不登记新选
		// 择，磨平显示本就不经 V2 值层；known-diff 随写回族修复批处置）。
		const int frameSlot = (f == 0) ? 1 : f;
		MIOFile::MxFrameEntryInfo entry;
		if (!MIOFile::findPostFrameEntry(filePath, frameSlot, entry))
			return false;
		const int nvar = entry.vars.size();
		for (int i = 0; i < nvar; ++i)
		{
			if (entry.vars.at(i).varName == varName)
				return true;
		}
		return false;
	}

	bool mMxdbThread::readVectorData(const QString& filePath, int f, const QString& varName)
	{
		// X1 1d-B：矢量场 db 写链只服务旧桥（值存 db _vectorData 供旧代理取）；
		// 生产调用面已随 mPostVector 换源删除，仅 verify 测试。恒 false。
		Q_UNUSED(filePath); Q_UNUSED(f); Q_UNUSED(varName);
		return false;
	}

	void mMxdbThread::readCurveData(const QString& pname, const QString& var, const QStringList& compos, const QString& layer, const QString& complex, const QVector<int>& ids, const std::set<int>& frameIds, QStringList& cnames, QHash<QString, QHash<int, double >> &yvaluesD, QHash<QString, QHash<int, float>>& yvaluesF, QString caseName)
	{
		// X1 1d-B（曲线五件·余量）：帧×ID 曲线读链是 legacy 值链（db 帧模型
		// + readLegacyVarValues 解析体），生产调用面为零（仅 verify 测试与注释
		// 行）；201/202 断供后帧表无 legacy 帧，db 读源随 PostData 退役。保留
		// 签名供 verify 编译，输出容器保持传入状态不写入（恒空结果）。
		Q_UNUSED(pname); Q_UNUSED(var); Q_UNUSED(compos); Q_UNUSED(layer);
		Q_UNUSED(complex); Q_UNUSED(ids); Q_UNUSED(frameIds); Q_UNUSED(cnames);
		Q_UNUSED(yvaluesD); Q_UNUSED(yvaluesF); Q_UNUSED(caseName);
	}

	void mMxdbThread::readTimeVarCurveData(const QString& pname, const QString& var, const QStringList& compos, const QString& layer, const QString& complex, const QVector<int>& ids, QStringList& cnames, QVector<double>& xvalues, QHash<QString, QVector<double>>& yvaluesD, QHash<QString, QVector<float>>& yvaluesF, QString caseName)
	{
		// X1 1d-B（曲线五件·余量）：时间历程曲线读链是 legacy 值链（db 帧模型
		// + readLegacyVarValues 解析体），生产调用面为零（仅 verify 测试与注释
		// 行）；201/202 断供后帧表无 legacy 帧，db 读源随 PostData 退役。保留
		// 签名供 verify 编译，输出容器保持传入状态不写入（恒空结果）。
		Q_UNUSED(pname); Q_UNUSED(var); Q_UNUSED(compos); Q_UNUSED(layer);
		Q_UNUSED(complex); Q_UNUSED(ids); Q_UNUSED(cnames); Q_UNUSED(xvalues);
		Q_UNUSED(yvaluesD); Q_UNUSED(yvaluesF); Q_UNUSED(caseName);
	}

	void mMxdbThread::readVarVarCurveData(const QString& pname, const QString& varx, const QString& compox, const QString& layerx, const QString& complexx, const QString& vary, const QStringList& composy, const QString& layery, const QString& complexy, const QVector<int>& ids, QStringList& cnames, QVector<double>& xvaluesD, QVector<float>& xvaluesF, QHash<QString, QVector<double>>& yvaluesD, QHash<QString, QVector<float>>& yvaluesF, QString caseName)
	{
		// X1 1d-B（曲线五件·余量）：变量-变量曲线读链是 legacy 值链（db 帧模型
		// + readLegacyVarValues 解析体），生产调用面为零（仅 verify 测试与注释
		// 行）；201/202 断供后帧表无 legacy 帧，db 读源随 PostData 退役。保留
		// 签名供 verify 编译，输出容器保持传入状态不写入（恒空结果）。
		Q_UNUSED(pname); Q_UNUSED(varx); Q_UNUSED(compox); Q_UNUSED(layerx);
		Q_UNUSED(complexx); Q_UNUSED(vary); Q_UNUSED(composy); Q_UNUSED(layery);
		Q_UNUSED(complexy); Q_UNUSED(ids); Q_UNUSED(cnames); Q_UNUSED(xvaluesD);
		Q_UNUSED(xvaluesF); Q_UNUSED(yvaluesD); Q_UNUSED(yvaluesF); Q_UNUSED(caseName);
	}

	void mMxdbThread::readTimeVarCurve(const QString& pname, const QString& var, QList<CurveKey> timeCurves, const QVector<int>& ids, QStringList& cnames, QVector<double>& xvalues, QHash<QString, QVector<double>>& yvaluesD, QHash<QString, QVector<float>>& yvaluesF)
	{
		QFileInfo file(pname);
		// X1 1d-B（曲线五件）：元数据源换帧表登记处（db 退役）——逐帧取
		// 文件/时间/变量表；无登记或空表=旧链 db 无库/无帧，直接返回。
		QVector<MIOFile::MxFrameEntryInfo> frameTable;
		if (!MIOFile::findPostFrameTable(pname, frameTable) || frameTable.isEmpty())
			return;
		int nframe = frameTable.size();
		for (int i = 1; i <= nframe; ++i)
		{
			// 帧号=下标+1；失败/跳帧槽位 file 为空（与 db 缺帧 1:1）——旧链
			// null 帧整体返回，此处同口径处理。
			const MIOFile::MxFrameEntryInfo& info = frameTable.at(i - 1);
			if (info.file.isEmpty())
				return;
			int nvar = info.vars.size();
			for (int p = 0; p < nvar; ++p)
			{
				// 过渡桥：帧表变量信息 -> PostVariableInfo（曲线族换源临时件，随 PostData 退役）
				const MIOFile::MxFrameVarInfo varInfo = info.vars.at(p);
				if (var == varInfo.varName)
				{
					bool isSuccess = openFileStatus(info.file);
					if (!isSuccess)
						return;

                    bool isD = DataPrecisionIsDouble();

					//生成X数据
					xvalues.append(info.frameTime);

					//获取当前变量的字节位置
					unsigned long long pos = varInfo.varByte;
					// 预读：块头（type+varName），值在各分支内按需读
					std::vector<int> lbIds1, lbIds2;
					std::vector<double> lbReal1, lbImag1, lbReal2, lbImag2;
					int type = -1;
					std::string lbVarName;
					if (!readLegacyVarHead(pos, type, lbVarName))
						continue;

					const char* varName = lbVarName.c_str();
					if (QString(varName) == "Stress(E)" || QString(varName) == "Strain(E)" || QString(varName) == "PSD Stress(E)" || QString(varName) == "PSD Strain(E)"
						|| QString(varName) == "RMS Stress(E)" || QString(varName) == "1 Segalman RMS Stress(E)" || QString(varName) == "2 Segalman RMS Stress(E)" || QString(varName) == "3 Segalman RMS Stress(E)"
						|| QString(varName) == "PSD Stress(E)" || QString(varName) == "1 Segalman RMS Element Stress(E, Simple Average)(68.269%)")
					{
						// 预读：实体块 + 壳块全部值
						if (!readLegacyVarValues(20, 16, type == 1, lbIds1, lbReal1, lbImag1, lbIds2, lbReal2, lbImag2))
							continue;
						//变量具体信息
						//实体个数
						int nums1 = static_cast<int>(lbIds1.size());
						QStringList componeName = _varStringList1.value(varName);
						int componeNums = componeName.size();
						int count1 = 20 * nums1;
						int* idsR = lbIds1.data();
						double* valRealD1 = lbReal1.empty() ? nullptr : lbReal1.data();
						double* valRealF1 = lbReal1.empty() ? nullptr : lbReal1.data();
						double* valVirD1 = lbImag1.empty() ? nullptr : lbImag1.data();
						double* valVirF1 = lbImag1.empty() ? nullptr : lbImag1.data();
						if (nums1 > 0)
						{
							int* idsR = lbIds1.data();
							//实部
							if (isD)
							{

							}
							else
							{
							}
							//虚部
							if (type == 1)
							{
								if (isD)
								{
								}
								else
								{
								}
							}
						}
						//壳单元
						int nums2 = static_cast<int>(lbIds2.size());
						int count2 = 16 * nums2;
						int* idsQ = lbIds2.data();
						double* valRealD2 = lbReal2.empty() ? nullptr : lbReal2.data();
						double* valRealF2 = lbReal2.empty() ? nullptr : lbReal2.data();
						double* valVirD2 = lbImag2.empty() ? nullptr : lbImag2.data();
						double* valVirF2 = lbImag2.empty() ? nullptr : lbImag2.data();
						if (nums2 > 0)
						{
							//idsQ = new int[nums2];
							//实部
							if (isD)
							{
							}
							else
							{
							}
							//虚部
							if (type == 1)
							{
								if (isD)
								{
								}
								else
								{
								}
							}
						}

						for (CurveKey timeCurve : timeCurves)
						{
							//实体
							for (int i = 0; i < nums1; ++i)
							{
								if (ids.contains(idsR[i]))
								{
									//曲线名称
									QString cname = QString("Time-%1_%2-ID%3").arg(var).arg(timeCurve.toString()).arg(idsR[i]);
									if (!cnames.contains(cname))
										cnames.append(cname);
									//获取当前分量索引
									int compoIndex = componeName.indexOf(timeCurve.component);
									QHash<int, double> valD1{};
									QHash<int, double> valD2{};
									QHash<int, float> valD3{};
									QHash<int, float> valD4{};

									if (isD)
									{
										valD1 = calcuComponeValues(valRealD1, nums1, componeName, idsR, compoIndex);
										valD2 = calcuComponeValues(valVirD1, nums1, componeName, idsR, compoIndex);
									}
									else
									{
										valD3 = toFloatHashF(calcuComponeValues(valRealF1, nums1, componeName, idsR, compoIndex));
										valD4 = toFloatHashF(calcuComponeValues(valVirF1, nums1, componeName, idsR, compoIndex));
									}

									if (timeCurve.cplx == QString("虚部") || timeCurve.cplx == QString("Img"))
									{
										if (isD)
										{
											//存储
											QVector<double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(valD2.value(idsR[i]));
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											//存储
											QVector<float> tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(valD4.value(idsR[i]));
											yvaluesF.insert(cname, tempvec);
										}
									}
									else if (timeCurve.cplx == QString("幅值") || timeCurve.cplx == QString("Amplitude"))
									{
										if (isD)
										{
											double v0 = valD1.value(idsR[i]);
											double v1 = valD2.value(idsR[i]);
											//存储
											QVector<double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(sqrt(v0 * v0 + v1 * v1));
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											float v0 = valD3.value(idsR[i]);
											float v1 = valD4.value(idsR[i]);
											//存储
											QVector<float > tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(sqrt(v0 * v0 + v1 * v1));
											yvaluesF.insert(cname, tempvec);
										}

									}
									else if (timeCurve.cplx == QString("相位") || timeCurve.cplx == QString("Phase"))
									{
										if (isD)
										{
											double v0 = valD1.value(idsR[i]);
											double v1 = valD2.value(idsR[i]);
											//存储

											QVector<double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);

											const double PI = std::acos(-1);

											double phase_rad = std::atan2(v1, v0);
											double phase_deg = phase_rad * 180.0 / PI;
											phase_deg = std::fmod(phase_deg, 360.0);
											if (phase_deg < 0) {
												phase_deg += 360.0;
											}
											if (std::abs(phase_deg - 360.0) < 1e-10) {
												phase_deg = 0.0;
											}
											tempvec.append(phase_deg);

											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											float v0 = valD3.value(idsR[i]);
											float v1 = valD4.value(idsR[i]);
											//存储
											QVector<float > tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);

											const float PI = std::acos(-1);

											float phase_rad = std::atan2(v1, v0);
											float phase_deg = phase_rad * 180.0 / PI;
											phase_deg = std::fmod(phase_deg, 360.0);
											if (phase_deg < 0) {
												phase_deg += 360.0;
											}
											if (std::abs(phase_deg - 360.0) < 1e-10) {
												phase_deg = 0.0;
											}

											tempvec.append(phase_deg);
											yvaluesF.insert(cname, tempvec);
										}
									}
									else
									{
										if (isD)
										{
											//存储
											QVector< double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(valD1.value(idsR[i]));
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											//存储
											QVector<float> tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(valD3.value(idsR[i]));
											yvaluesF.insert(cname, tempvec);
										}
									}

								}
							}
							//壳
							for (int i = 0; i < nums2; ++i)
							{
								if (ids.contains(idsQ[i]))
								{
									//曲线名称
									QString cname = QString("Time-%1_%2-ID%3").arg(var).arg(timeCurve.toString()).arg(idsQ[i]);
									if (!cnames.contains(cname))
										cnames.append(cname);
									//获取当前分量索引
									int compoIndex = componeName.indexOf(timeCurve.component);
									QHash<int, double> valD1{};
									QHash<int, double> valD2{};
									QHash<int, float> valD3{};
									QHash<int, float> valD4{};

									if (isD)
									{
										valD1 = calcuComponeValues1(valRealD2, nums2, componeName, timeCurve.layer, idsQ, compoIndex);
										valD2 = calcuComponeValues1(valVirD2, nums2, componeName, timeCurve.layer, idsQ, compoIndex);
									}
									else
									{
										valD3 = toFloatHashF(calcuComponeValues1(valRealF2, nums2, componeName, timeCurve.layer, idsQ, compoIndex));
										valD4 = toFloatHashF(calcuComponeValues1(valVirF2, nums2, componeName, timeCurve.layer, idsQ, compoIndex));
									}

									if (timeCurve.cplx == QString("虚部") || timeCurve.cplx == QString("Img"))
									{
										if (isD)
										{
											//存储
											QVector<double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(valD2.value(idsQ[i]));
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											//存储
											QVector<float> tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(valD4.value(idsQ[i]));
											yvaluesF.insert(cname, tempvec);
										}
									}
									else if (timeCurve.cplx == QString("幅值") || timeCurve.cplx == QString("Amplitude"))
									{
										if (isD)
										{
											double v0 = valD1.value(idsQ[i]);
											double v1 = valD2.value(idsQ[i]);
											//存储
											QVector<double > tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(sqrt(v0 * v0 + v1 * v1));
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											float v0 = valD3.value(idsQ[i]);
											float v1 = valD4.value(idsQ[i]);
											//存储
											QVector<float > tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(sqrt(v0 * v0 + v1 * v1));
											yvaluesF.insert(cname, tempvec);
										}

									}
									else if (timeCurve.cplx == QString("相位") || timeCurve.cplx == QString("Phase"))
									{
										if (isD)
										{
											double v0 = valD1.value(idsQ[i]);
											double v1 = valD2.value(idsQ[i]);
											//存储
											QVector<double > tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);

											const double PI = std::acos(-1);

											double phase_rad = std::atan2(v1, v0);
											double phase_deg = phase_rad * 180.0 / PI;
											phase_deg = std::fmod(phase_deg, 360.0);
											if (phase_deg < 0) {
												phase_deg += 360.0;
											}
											if (std::abs(phase_deg - 360.0) < 1e-10) {
												phase_deg = 0.0;
											}

											tempvec.append(phase_deg);
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											float v0 = valD3.value(idsQ[i]);
											float v1 = valD4.value(idsQ[i]);
											//存储
											QVector<float > tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);

											const float PI = std::acos(-1);

											float phase_rad = std::atan2(v1, v0);
											float phase_deg = phase_rad * 180.0 / PI;
											phase_deg = std::fmod(phase_deg, 360.0);
											if (phase_deg < 0) {
												phase_deg += 360.0;
											}
											if (std::abs(phase_deg - 360.0) < 1e-10) {
												phase_deg = 0.0;
											}
											tempvec.append(phase_deg);

											yvaluesF.insert(cname, tempvec);
										}
									}
									else
									{
										if (isD)
										{
											//存储
											QVector<double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(valD1.value(idsQ[i]));
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											//存储
											QVector<float> tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(valD3.value(idsQ[i]));
											yvaluesF.insert(cname, tempvec);
										}
									}

								}
							}
						}

						if (idsR != nullptr)
						{
						}
						if (valRealD1 != nullptr)
						{
						}
						if (valRealF1 != nullptr)
						{
						}
						if (valVirD1 != nullptr)
						{
						}
						if (valVirF1 != nullptr)
						{
						}

						if (idsQ != nullptr)
						{
						}
						if (valRealD2 != nullptr)
						{
						}
						if (valRealF2 != nullptr)
						{
						}
						if (valVirD2 != nullptr)
						{
						}
						if (valVirF2 != nullptr)
						{
						}
					}
					else if (QString(varName) == "Stress(N)")
					{
						//变量具体信息
						//实体个数
						int nums1 = static_cast<int>(lbIds1.size());
						QStringList componeName = _varStringList1.value(varName);
						int componeNums = componeName.size();

						int* idsR = lbIds1.data();
						double* valRealD1 = lbReal1.empty() ? nullptr : lbReal1.data();
						double* valRealF1 = lbReal1.empty() ? nullptr : lbReal1.data();
						double* valVirD1 = lbImag1.empty() ? nullptr : lbImag1.data();
						double* valVirF1 = lbImag1.empty() ? nullptr : lbImag1.data();
						if (nums1 > 0)
						{
							int* idsR = lbIds1.data();

							// X1 1d-B（曲线五件）：单元节点数统计原经 db modelData 查单元类型，其
							// 消费方是紧随其后的空壳段（count1/count2 无人读取）；legacy 值链不
							// 可达，随换源删除。

							//实部
							if (isD)
							{

							}
							else
							{
							}
							//虚部
							if (type == 1)
							{
								if (isD)
								{
								}
								else
								{
								}
							}
						}
						//壳单元
						int nums2 = static_cast<int>(lbIds2.size());

						int* idsQ = lbIds2.data();
						double* valRealD2 = lbReal2.empty() ? nullptr : lbReal2.data();
						double* valRealF2 = lbReal2.empty() ? nullptr : lbReal2.data();
						double* valVirD2 = lbImag2.empty() ? nullptr : lbImag2.data();
						double* valVirF2 = lbImag2.empty() ? nullptr : lbImag2.data();
						if (nums2 > 0)
						{
							int* idsQ = lbIds2.data();

							// X1 1d-B（曲线五件）：单元节点数统计原经 db modelData 查单元类型，其
							// 消费方是紧随其后的空壳段（count1/count2 无人读取）；legacy 值链不
							// 可达，随换源删除。

							//实部
							if (isD)
							{
							}
							else
							{
							}
							//虚部
							if (type == 1)
							{
								if (isD)
								{
								}
								else
								{
								}
							}
						}

						for (CurveKey timeCurve : timeCurves)
						{
							//实体
							for (int i = 0; i < nums1; ++i)
							{
								if (ids.contains(idsR[i]))
								{
									//曲线名称
									QString cname = QString("Time-%1_%2-ID%3").arg(var).arg(timeCurve.toString()).arg(idsR[i]);
									if (!cnames.contains(cname))
										cnames.append(cname);
									//获取当前分量索引
									int compoIndex = componeName.indexOf(timeCurve.component);
									QHash<int, QHash<int, double>> valD1{};
									QHash<int, QHash<int, double>> valD2{};
									QHash<int, QHash<int, float>> valD3{};
									QHash<int, QHash<int, float>> valD4{};
									if (isD)
									{
										// X1 1d-B（曲线五件）：角点分量值原经 db modelData 查部件单元行，仅
										// legacy 值链可达——201/202 断供后帧表无 legacy 帧、新格式在
										// readLegacyVarHead 安全失败，本块不可达；值保持空表（默认 0）。
									}
									else
									{
									}

									if (timeCurve.cplx == QString("虚部") || timeCurve.cplx == QString("Img"))
									{
										if (isD)
										{
											QHash<int, double> ndata = valD2[idsR[i]];
											int nsize = ndata.size();
											double sum = 0;
											QHash<int, double>::const_iterator it;
											for (it = ndata.constBegin(); it != ndata.constEnd(); ++it)
											{
												sum += it.value();
											}
											double value = sum / nsize;

											//存储
											QVector<double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(value);
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											QHash<int, float> ndata = valD4[idsR[i]];
											int nsize = ndata.size();
											double sum = 0;
											QHash<int, float>::const_iterator it;
											for (it = ndata.constBegin(); it != ndata.constEnd(); ++it)
											{
												sum += it.value();
											}
											double value = sum / nsize;
											//存储
											QVector<float> tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(value);
											yvaluesF.insert(cname, tempvec);
										}
									}
									else if (timeCurve.cplx == QString("幅值") || timeCurve.cplx == QString("Amplitude"))
									{
										if (isD)
										{
											//实部
											QHash<int, double> rdata = valD1[idsR[i]];
											int rsize = rdata.size();
											double rsum = 0;
											QHash<int, double>::const_iterator rit;
											for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
											{
												rsum += rit.value();
											}
											double v0 = rsum / rsize;

											//虚部
											QHash<int, double> vdata = valD2[idsR[i]];
											int vsize = vdata.size();
											double vsum = 0;
											QHash<int, double>::const_iterator vit;
											for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
											{
												vsum += vit.value();
											}
											double v1 = vsum / vsize;

											//存储
											QVector<double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(sqrt(v0 * v0 + v1 * v1));
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											//实部
											QHash<int, float> rdata = valD3[idsR[i]];
											int rsize = rdata.size();
											float rsum = 0;
											QHash<int, float>::const_iterator rit;
											for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
											{
												rsum += rit.value();
											}
											float v0 = rsum / rsize;

											//虚部
											QHash<int, float> vdata = valD4[idsR[i]];
											int vsize = vdata.size();
											float vsum = 0;
											QHash<int, float>::const_iterator vit;
											for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
											{
												vsum += vit.value();
											}
											float v1 = vsum / vsize;

											//存储
											QVector<float > tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(sqrt(v0 * v0 + v1 * v1));
											yvaluesF.insert(cname, tempvec);
										}

									}
									else if (timeCurve.cplx == QString("相位") || timeCurve.cplx == QString("Phase"))
									{
										if (isD)
										{
											//实部
											QHash<int, double> rdata = valD1[idsR[i]];
											int rsize = rdata.size();
											double rsum = 0;
											QHash<int, double>::const_iterator rit;
											for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
											{
												rsum += rit.value();
											}
											double v0 = rsum / rsize;

											//虚部
											QHash<int, double> vdata = valD2[idsR[i]];
											int vsize = vdata.size();
											double vsum = 0;
											QHash<int, double>::const_iterator vit;
											for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
											{
												vsum += vit.value();
											}
											double v1 = vsum / vsize;

											//存储
											QVector<double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);

											const double PI = std::acos(-1);

											double phase_rad = std::atan2(v1, v0);
											double phase_deg = phase_rad * 180.0 / PI;
											phase_deg = std::fmod(phase_deg, 360.0);
											if (phase_deg < 0) {
												phase_deg += 360.0;
											}
											if (std::abs(phase_deg - 360.0) < 1e-10) {
												phase_deg = 0.0;
											}

											tempvec.append(phase_deg);
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											//实部
											QHash<int, float> rdata = valD3[idsR[i]];
											int rsize = rdata.size();
											float rsum = 0;
											QHash<int, float>::const_iterator rit;
											for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
											{
												rsum += rit.value();
											}
											float v0 = rsum / rsize;

											//虚部
											QHash<int, float> vdata = valD4[idsR[i]];
											int vsize = vdata.size();
											float vsum = 0;
											QHash<int, float>::const_iterator vit;
											for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
											{
												vsum += vit.value();
											}
											float v1 = vsum / vsize;

											//存储
											QVector<float > tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											const float PI = std::acos(-1);

											float phase_rad = std::atan2(v1, v0);
											float phase_deg = phase_rad * 180.0 / PI;
											phase_deg = std::fmod(phase_deg, 360.0);
											if (phase_deg < 0) {
												phase_deg += 360.0;
											}
											if (std::abs(phase_deg - 360.0) < 1e-10) {
												phase_deg = 0.0;
											}

											tempvec.append(phase_deg);
											yvaluesF.insert(cname, tempvec);
										}
									}
									else
									{
										if (isD)
										{
											QHash<int, double> rdata = valD1[idsR[i]];
											int rsize = rdata.size();
											double rsum = 0;
											QHash<int, double>::const_iterator it;
											for (it = rdata.constBegin(); it != rdata.constEnd(); ++it)
											{
												rsum += it.value();
											}
											double value = rsum / rsize;

											//存储
											QVector< double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(value);
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											QHash<int, float> rdata = valD3[idsR[i]];
											int rsize = rdata.size();
											float rsum = 0;
											QHash<int, float>::const_iterator it;
											for (it = rdata.constBegin(); it != rdata.constEnd(); ++it)
											{
												rsum += it.value();
											}
											float value = rsum / rsize;

											//存储
											QVector<float> tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(value);
											yvaluesF.insert(cname, tempvec);
										}
									}

								}
							}
							//壳
							for (int i = 0; i < nums2; ++i)
							{
								if (ids.contains(idsQ[i]))
								{
									//曲线名称
									QString cname = QString("Time-%1_%2-ID%3").arg(var).arg(timeCurve.toString()).arg(idsQ[i]);
									if (!cnames.contains(cname))
										cnames.append(cname);
									//获取当前分量索引
									int compoIndex = componeName.indexOf(timeCurve.component);
									QHash<int, QHash<int, double>> valD1{};
									QHash<int, QHash<int, double>> valD2{};
									QHash<int, QHash<int, float>> valD3{};
									QHash<int, QHash<int, float>> valD4{};
									if (isD)
									{
										// X1 1d-B（曲线五件）：角点分量值原经 db modelData 查部件单元行，仅
										// legacy 值链可达——201/202 断供后帧表无 legacy 帧、新格式在
										// readLegacyVarHead 安全失败，本块不可达；值保持空表（默认 0）。
									}
									else
									{
									}

									if (timeCurve.cplx == QString("虚部") || timeCurve.cplx == QString("Img"))
									{
										if (isD)
										{
											QHash<int, double> vdata = valD2[idsQ[i]];
											int vsize = vdata.size();
											double vsum = 0;
											QHash<int, double>::const_iterator it;
											for (it = vdata.constBegin(); it != vdata.constEnd(); ++it)
											{
												vsum += it.value();
											}
											double value = vsum / vsize;
											//存储
											QVector<double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(value);
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											QHash<int, float> vdata = valD4[idsQ[i]];
											int vsize = vdata.size();
											float vsum = 0;
											QHash<int, float>::const_iterator it;
											for (it = vdata.constBegin(); it != vdata.constEnd(); ++it)
											{
												vsum += it.value();
											}

											float value = vsum / vsize;
											//存储
											QVector<float> tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(value);
											yvaluesF.insert(cname, tempvec);
										}
									}
									else if (timeCurve.cplx == QString("幅值") || timeCurve.cplx == QString("Amplitude"))
									{
										if (isD)
										{
											//实部
											QHash<int, double> rdata = valD1[idsQ[i]];
											int rsize = rdata.size();
											double rsum = 0;
											QHash<int, double>::const_iterator rit;
											for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
											{
												rsum += rit.value();
											}
											double v0 = rsum / rsize;

											//虚部
											QHash<int, double> vdata = valD2[idsQ[i]];
											int vsize = vdata.size();
											double vsum = 0;
											QHash<int, double>::const_iterator vit;
											for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
											{
												vsum += vit.value();
											}
											double v1 = vsum / vsize;

											//存储
											QVector<double > tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(sqrt(v0 * v0 + v1 * v1));
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											//实部
											QHash<int, float> rdata = valD3[idsQ[i]];
											int rsize = rdata.size();
											float rsum = 0;
											QHash<int, float>::const_iterator rit;
											for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
											{
												rsum += rit.value();
											}
											float v0 = rsum / rsize;

											//虚部
											QHash<int, float> vdata = valD4[idsQ[i]];
											int vsize = vdata.size();
											float vsum = 0;
											QHash<int, float>::const_iterator vit;
											for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
											{
												vsum += vit.value();
											}
											float v1 = vsum / vsize;
											//存储
											QVector<float > tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(sqrt(v0 * v0 + v1 * v1));
											yvaluesF.insert(cname, tempvec);
										}

									}
									else if (timeCurve.cplx == QString("相位") || timeCurve.cplx == QString("Phase"))
									{
										if (isD)
										{
											//实部
											QHash<int, double> rdata = valD1[idsQ[i]];
											int rsize = rdata.size();
											double rsum = 0;
											QHash<int, double>::const_iterator rit;
											for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
											{
												rsum += rit.value();
											}
											double v0 = rsum / rsize;

											//虚部
											QHash<int, double> vdata = valD2[idsQ[i]];
											int vsize = vdata.size();
											double vsum = 0;
											QHash<int, double>::const_iterator vit;
											for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
											{
												vsum += vit.value();
											}
											double v1 = vsum / vsize;
											//存储
											QVector<double > tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);

											const double PI = std::acos(-1);

											double phase_rad = std::atan2(v1, v0);
											double phase_deg = phase_rad * 180.0 / PI;
											phase_deg = std::fmod(phase_deg, 360.0);
											if (phase_deg < 0) {
												phase_deg += 360.0;
											}
											if (std::abs(phase_deg - 360.0) < 1e-10) {
												phase_deg = 0.0;
											}

											tempvec.append(phase_deg);
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											//实部
											QHash<int, float> rdata = valD3[idsQ[i]];
											int rsize = rdata.size();
											float rsum = 0;
											QHash<int, float>::const_iterator rit;
											for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
											{
												rsum += rit.value();
											}
											float v0 = rsum / rsize;

											//虚部
											QHash<int, float> vdata = valD4[idsQ[i]];
											int vsize = vdata.size();
											float vsum = 0;
											QHash<int, float>::const_iterator vit;
											for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
											{
												vsum += vit.value();
											}
											float v1 = vsum / vsize;
											//存储
											QVector<float > tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											const float PI = std::acos(-1);

											float phase_rad = std::atan2(v1, v0);
											float phase_deg = phase_rad * 180.0 / PI;
											phase_deg = std::fmod(phase_deg, 360.0);
											if (phase_deg < 0) {
												phase_deg += 360.0;
											}
											if (std::abs(phase_deg - 360.0) < 1e-10) {
												phase_deg = 0.0;
											}

											tempvec.append(phase_deg);
											yvaluesF.insert(cname, tempvec);
										}
									}
									else
									{
										if (isD)
										{
											QHash<int, double> rdata = valD1[idsQ[i]];
											int rsize = rdata.size();
											double rsum = 0;
											QHash<int, double>::const_iterator it;
											for (it = rdata.constBegin(); it != rdata.constEnd(); ++it)
											{
												rsum += it.value();
											}
											double value = rsum / rsize;
											//存储
											QVector<double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(value);
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											//实部
											QHash<int, float> rdata = valD3[idsQ[i]];
											int rsize = rdata.size();
											float rsum = 0;
											QHash<int, float>::const_iterator it;
											for (it = rdata.constBegin(); it != rdata.constEnd(); ++it)
											{
												rsum += it.value();
											}
											float value = rsum / rsize;
											//存储
											QVector<float> tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(value);
											yvaluesF.insert(cname, tempvec);
										}
									}

								}
							}
						}

						if (idsR != nullptr)
						{
						}
						if (valRealD1 != nullptr)
						{
						}
						if (valRealF1 != nullptr)
						{
						}
						if (valVirD1 != nullptr)
						{
						}
						if (valVirF1 != nullptr)
						{
						}

						if (idsQ != nullptr)
						{
						}
						if (valRealD2 != nullptr)
						{
						}
						if (valRealF2 != nullptr)
						{
						}
						if (valVirD2 != nullptr)
						{
						}
						if (valVirF2 != nullptr)
						{
						}
					}
					else if (QString(varName) == "Beam Stress(N)" || QString(varName) == "Rod Stress")
					{
						//变量具体信息
						//实体个数
						int nums1 = static_cast<int>(lbIds1.size());
						QStringList componeName = _varStringList1.value(varName);
						int componeNums = componeName.size();

						int* idsR = lbIds1.data();
						double* valRealD1 = lbReal1.empty() ? nullptr : lbReal1.data();
						double* valRealF1 = lbReal1.empty() ? nullptr : lbReal1.data();
						double* valVirD1 = lbImag1.empty() ? nullptr : lbImag1.data();
						double* valVirF1 = lbImag1.empty() ? nullptr : lbImag1.data();
						if (nums1 > 0)
						{
							int* idsR = lbIds1.data();

							// X1 1d-B（曲线五件）：单元节点数统计原经 db modelData 查单元类型，其
							// 消费方是紧随其后的空壳段（count1/count2 无人读取）；legacy 值链不
							// 可达，随换源删除。

							//实部
							if (isD)
							{

							}
							else
							{
							}
							//虚部
							if (type == 1)
							{
								if (isD)
								{
								}
								else
								{
								}
							}
						}
						//壳单元
						int nums2 = static_cast<int>(lbIds2.size());

						for (CurveKey timeCurve : timeCurves)
						{
							//实体
							for (int i = 0; i < nums1; ++i)
							{
								if (ids.contains(idsR[i]))
								{
									//曲线名称
									QString cname = QString("Time-%1_%2-ID%3").arg(var).arg(timeCurve.toString()).arg(idsR[i]);
									if (!cnames.contains(cname))
										cnames.append(cname);
									//获取当前分量索引
									int compoIndex = componeName.indexOf(timeCurve.component);
									QHash<int, QHash<int, double>> valD1{};
									QHash<int, QHash<int, double>> valD2{};
									QHash<int, QHash<int, float>> valD3{};
									QHash<int, QHash<int, float>> valD4{};
									if (isD)
									{
										// X1 1d-B（曲线五件）：角点分量值原经 db modelData 查部件单元行，仅
										// legacy 值链可达——201/202 断供后帧表无 legacy 帧、新格式在
										// readLegacyVarHead 安全失败，本块不可达；值保持空表（默认 0）。
									}
									else
									{
									}

									if (timeCurve.cplx == QString("虚部") || timeCurve.cplx == QString("Img"))
									{
										if (isD)
										{
											QHash<int, double> ndata = valD2[idsR[i]];
											int nsize = ndata.size();
											double sum = 0;
											QHash<int, double>::const_iterator it;
											for (it = ndata.constBegin(); it != ndata.constEnd(); ++it)
											{
												sum += it.value();
											}
											double value = sum / nsize;

											//存储
											QVector<double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(value);
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											QHash<int, float> ndata = valD4[idsR[i]];
											int nsize = ndata.size();
											double sum = 0;
											QHash<int, float>::const_iterator it;
											for (it = ndata.constBegin(); it != ndata.constEnd(); ++it)
											{
												sum += it.value();
											}
											double value = sum / nsize;
											//存储
											QVector<float> tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(value);
											yvaluesF.insert(cname, tempvec);
										}
									}
									else if (timeCurve.cplx == QString("幅值") || timeCurve.cplx == QString("Amplitude"))
									{
										if (isD)
										{
											//实部
											QHash<int, double> rdata = valD1[idsR[i]];
											int rsize = rdata.size();
											double rsum = 0;
											QHash<int, double>::const_iterator rit;
											for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
											{
												rsum += rit.value();
											}
											double v0 = rsum / rsize;

											//虚部
											QHash<int, double> vdata = valD2[idsR[i]];
											int vsize = vdata.size();
											double vsum = 0;
											QHash<int, double>::const_iterator vit;
											for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
											{
												vsum += vit.value();
											}
											double v1 = vsum / vsize;

											//存储
											QVector<double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(sqrt(v0 * v0 + v1 * v1));
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											//实部
											QHash<int, float> rdata = valD3[idsR[i]];
											int rsize = rdata.size();
											float rsum = 0;
											QHash<int, float>::const_iterator rit;
											for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
											{
												rsum += rit.value();
											}
											float v0 = rsum / rsize;

											//虚部
											QHash<int, float> vdata = valD4[idsR[i]];
											int vsize = vdata.size();
											float vsum = 0;
											QHash<int, float>::const_iterator vit;
											for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
											{
												vsum += vit.value();
											}
											float v1 = vsum / vsize;

											//存储
											QVector<float > tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(sqrt(v0 * v0 + v1 * v1));
											yvaluesF.insert(cname, tempvec);
										}

									}
									else if (timeCurve.cplx == QString("相位") || timeCurve.cplx == QString("Phase"))
									{
										if (isD)
										{
											//实部
											QHash<int, double> rdata = valD1[idsR[i]];
											int rsize = rdata.size();
											double rsum = 0;
											QHash<int, double>::const_iterator rit;
											for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
											{
												rsum += rit.value();
											}
											double v0 = rsum / rsize;

											//虚部
											QHash<int, double> vdata = valD2[idsR[i]];
											int vsize = vdata.size();
											double vsum = 0;
											QHash<int, double>::const_iterator vit;
											for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
											{
												vsum += vit.value();
											}
											double v1 = vsum / vsize;

											//存储
											QVector<double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											const double PI = std::acos(-1);

											double phase_rad = std::atan2(v1, v0);
											double phase_deg = phase_rad * 180.0 / PI;
											phase_deg = std::fmod(phase_deg, 360.0);
											if (phase_deg < 0) {
												phase_deg += 360.0;
											}
											if (std::abs(phase_deg - 360.0) < 1e-10) {
												phase_deg = 0.0;
											}

											tempvec.append(phase_deg);
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											//实部
											QHash<int, float> rdata = valD3[idsR[i]];
											int rsize = rdata.size();
											float rsum = 0;
											QHash<int, float>::const_iterator rit;
											for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
											{
												rsum += rit.value();
											}
											float v0 = rsum / rsize;

											//虚部
											QHash<int, float> vdata = valD4[idsR[i]];
											int vsize = vdata.size();
											float vsum = 0;
											QHash<int, float>::const_iterator vit;
											for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
											{
												vsum += vit.value();
											}
											float v1 = vsum / vsize;

											//存储
											QVector<float > tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											const float PI = std::acos(-1);

											float phase_rad = std::atan2(v1, v0);
											float phase_deg = phase_rad * 180.0 / PI;
											phase_deg = std::fmod(phase_deg, 360.0);
											if (phase_deg < 0) {
												phase_deg += 360.0;
											}
											if (std::abs(phase_deg - 360.0) < 1e-10) {
												phase_deg = 0.0;
											}

											tempvec.append(phase_deg);
											yvaluesF.insert(cname, tempvec);
										}
									}
									else
									{
										if (isD)
										{
											QHash<int, double> rdata = valD1[idsR[i]];
											int rsize = rdata.size();
											double rsum = 0;
											QHash<int, double>::const_iterator it;
											for (it = rdata.constBegin(); it != rdata.constEnd(); ++it)
											{
												rsum += it.value();
											}
											double value = rsum / rsize;

											//存储
											QVector< double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(value);
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											QHash<int, float> rdata = valD3[idsR[i]];
											int rsize = rdata.size();
											float rsum = 0;
											QHash<int, float>::const_iterator it;
											for (it = rdata.constBegin(); it != rdata.constEnd(); ++it)
											{
												rsum += it.value();
											}
											float value = rsum / rsize;

											//存储
											QVector<float> tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(value);
											yvaluesF.insert(cname, tempvec);
										}
									}

								}
							}
						}

						if (idsR != nullptr)
						{
						}
						if (valRealD1 != nullptr)
						{
						}
						if (valRealF1 != nullptr)
						{
						}
						if (valVirD1 != nullptr)
						{
						}
						if (valVirF1 != nullptr)
						{
						}
					}
					else
					{
						//变量具体信息
						//实体个数
						int nums1 = static_cast<int>(lbIds1.size());
						QStringList componeName = _varStringList1.value(varName);
						int componeNums = componeName.size();
						int count = componeNums * nums1;
						int* idsR = lbIds1.data();
						double* valRealD1 = lbReal1.empty() ? nullptr : lbReal1.data();
						double* valRealF1 = lbReal1.empty() ? nullptr : lbReal1.data();
						double* valVirD1 = lbImag1.empty() ? nullptr : lbImag1.data();
						double* valVirF1 = lbImag1.empty() ? nullptr : lbImag1.data();
						if (nums1 > 0)
						{
							int* idsR = lbIds1.data();
							//实部
							if (isD)
							{
							}
							else
							{
							}
							//虚部
							if (type == 1)
							{
								if (isD)
								{
								}
								else
								{
								}
							}
						}
						for (CurveKey timeCurve : timeCurves)
						{
							//实体
							for (int i = 0; i < nums1; ++i)
							{
								if (ids.contains(idsR[i]))
								{
									//曲线名称
									QString cname = QString("Time-%1_%2-ID%3").arg(var).arg(timeCurve.toString()).arg(idsR[i]);
									if (!cnames.contains(cname))
										cnames.append(cname);
									//获取当前分量索引
									int compoIndex = componeName.indexOf(timeCurve.component);
									if (timeCurve.cplx == QString("虚部") || timeCurve.cplx == QString("Img"))
									{
										if (isD)
										{
											//存储
											QVector<double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(valVirD1[i * componeName.size() + compoIndex]);
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											//存储
											QVector<float> tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(valVirF1[i * componeName.size() + compoIndex]);
											yvaluesF.insert(cname, tempvec);
										}
									}
									else if (timeCurve.cplx == QString("幅值") || timeCurve.cplx == QString("Amplitude"))
									{
										if (isD)
										{
											double v0 = valRealD1[i * componeName.size() + compoIndex];
											double v1 = valVirD1[i * componeName.size() + compoIndex];
											//存储
											QVector<double > tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(sqrt(v0 * v0 + v1 * v1));
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											float v0 = valRealF1[i * componeName.size() + compoIndex];
											float v1 = valVirF1[i * componeName.size() + compoIndex];
											//存储
											QVector<float > tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(sqrt(v0 * v0 + v1 * v1));
											yvaluesF.insert(cname, tempvec);
										}

									}
									else if (timeCurve.cplx == QString("相位") || timeCurve.cplx == QString("Phase"))
									{
										if (isD)
										{
											double v0 = valRealD1[i * componeName.size() + compoIndex];
											double v1 = valVirD1[i * componeName.size() + compoIndex];
											//存储
											QVector<double > tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											const double PI = std::acos(-1);

											double phase_rad = std::atan2(v1, v0);
											double phase_deg = phase_rad * 180.0 / PI;
											phase_deg = std::fmod(phase_deg, 360.0);
											if (phase_deg < 0) {
												phase_deg += 360.0;
											}
											if (std::abs(phase_deg - 360.0) < 1e-10) {
												phase_deg = 0.0;
											}

											tempvec.append(phase_deg);
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											float v0 = valRealF1[i * componeName.size() + compoIndex];
											float v1 = valVirF1[i * componeName.size() + compoIndex];
											//存储
											QVector<float > tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											const float PI = std::acos(-1);

											float phase_rad = std::atan2(v1, v0);
											float phase_deg = phase_rad * 180.0 / PI;
											phase_deg = std::fmod(phase_deg, 360.0);
											if (phase_deg < 0) {
												phase_deg += 360.0;
											}
											if (std::abs(phase_deg - 360.0) < 1e-10) {
												phase_deg = 0.0;
											}

											tempvec.append(phase_deg);
											yvaluesF.insert(cname, tempvec);
										}
									}
									else
									{
										if (isD)
										{
											//存储
											QVector<double> tempvec;
											if (yvaluesD.contains(cname))
												tempvec = yvaluesD.value(cname);
											tempvec.append(valRealD1[i * componeName.size() + compoIndex]);
											yvaluesD.insert(cname, tempvec);
										}
										else
										{
											//存储
											QVector<float> tempvec;
											if (yvaluesF.contains(cname))
												tempvec = yvaluesF.value(cname);
											tempvec.append(valRealF1[i * componeName.size() + compoIndex]);
											yvaluesF.insert(cname, tempvec);
										}
									}
								}
							}
						}
						if (idsR != nullptr)
						if (valRealD1 != nullptr)
						{
						}
						if (valRealF1 != nullptr)
						{
						}
						if (valVirD1 != nullptr)
						{
						}
						if (valVirF1 != nullptr)
						{
						}
					}
				}
			}
		}
	}

	void mMxdbThread::readIDVarCurve(const QString& pname, const QString& var, QList<CurveKey> idCurves, const QVector<int>& ids, const std::set<int>& frameIds, QStringList& cnames, QHash<QString, QHash<int, double>>& yvaluesD, QHash<QString, QHash<int, float>>& yvaluesF, QString caseName)
	{
		QFileInfo file(pname);
		// X1 1d-B（曲线五件）：元数据源换帧表登记处（db 退役）——逐帧取
		// 文件/工况/帧号/变量表；无登记或空表=旧链 db 无库/无帧，直接返回。
		QVector<MIOFile::MxFrameEntryInfo> frameTable;
		if (!MIOFile::findPostFrameTable(pname, frameTable) || frameTable.isEmpty())
			return;
		int nframe = frameTable.size();
		for (int i = 1; i <= nframe; ++i)
		{
			// 帧号=下标+1；失败/跳帧槽位 file 为空（与 db 缺帧 1:1）——旧链
			// null 帧整体返回，此处同口径处理。
			const MIOFile::MxFrameEntryInfo& info = frameTable.at(i - 1);
			if (info.file.isEmpty())
				return;
			if (frameIds.find(i) != frameIds.end())
			{
				if (caseName.compare(info.caseName) == 0)
				{
					if (frameIds.find(info.frameNum) != frameIds.end())
					{
						int nvar = info.vars.size();
						for (int p = 0; p < nvar; ++p)
						{
							// 过渡桥：帧表变量信息 -> PostVariableInfo（曲线族换源临时件，随 PostData 退役）
							const MIOFile::MxFrameVarInfo varInfo = info.vars.at(p);
							if (var == varInfo.varName)
							{
								bool isSuccess = openFileStatus(info.file);
								if (!isSuccess)
									return;

                                bool isD = DataPrecisionIsDouble();

								//获取当前变量的字节位置
								unsigned long long pos = varInfo.varByte;
								// 预读：块头（type+varName），值在各分支内按需读
								std::vector<int> lbIds1, lbIds2;
								std::vector<double> lbReal1, lbImag1, lbReal2, lbImag2;
								int type = -1;
								std::string lbVarName;
								if (!readLegacyVarHead(pos, type, lbVarName))
									continue;

								const char* varName = lbVarName.c_str();
								if (QString(varName) == "Stress(E)" || QString(varName) == "Strain(E)" || QString(varName) == "PSD Stress(E)" || QString(varName) == "PSD Strain(E)"
									|| QString(varName) == "RMS Stress(E)" || QString(varName) == "1 Segalman RMS Stress(E)" || QString(varName) == "2 Segalman RMS Stress(E)" || QString(varName) == "3 Segalman RMS Stress(E)"
									|| QString(varName) == "PSD Stress(E)" || QString(varName) == "1 Segalman RMS Element Stress(E, Simple Average)(68.269%)")
								{
									// 预读：实体块 + 壳块全部值
									if (!readLegacyVarValues(20, 16, type == 1, lbIds1, lbReal1, lbImag1, lbIds2, lbReal2, lbImag2))
										continue;
									//变量具体信息
									//实体个数
									int nums1 = static_cast<int>(lbIds1.size());
									QStringList componeName = _varStringList1.value(varName);
									int componeNums = componeName.size();
									int count1 = 20 * nums1;
									int* idsR = lbIds1.data();
									double* valRealD1 = lbReal1.empty() ? nullptr : lbReal1.data();
									double* valRealF1 = lbReal1.empty() ? nullptr : lbReal1.data();
									double* valVirD1 = lbImag1.empty() ? nullptr : lbImag1.data();
									double* valVirF1 = lbImag1.empty() ? nullptr : lbImag1.data();
									if (nums1 > 0)
									{
										int* idsR = lbIds1.data();
										//实部
										if (isD)
										{

										}
										else
										{
										}
										//虚部
										if (type == 1)
										{
											if (isD)
											{
											}
											else
											{
											}
										}
									}
									//壳单元
									int nums2 = static_cast<int>(lbIds2.size());
									int count2 = 16 * nums2;
									int* idsQ = lbIds2.data();
									double* valRealD2 = lbReal2.empty() ? nullptr : lbReal2.data();
									double* valRealF2 = lbReal2.empty() ? nullptr : lbReal2.data();
									double* valVirD2 = lbImag2.empty() ? nullptr : lbImag2.data();
									double* valVirF2 = lbImag2.empty() ? nullptr : lbImag2.data();
									if (nums2 > 0)
									{
										int* idsQ = lbIds2.data();
										//实部
										if (isD)
										{
										}
										else
										{
										}
										//虚部
										if (type == 1)
										{
											if (isD)
											{
											}
											else
											{
											}
										}
									}
									//
									for (CurveKey idCurve : idCurves)
									{
										//实体
										for (int i = 0; i < nums1; ++i)
										{
											if (ids.contains(idsR[i]))
											{
												//曲线名称
												QString cname = QString("ID-%1_%2-f%3").arg(var).arg(idCurve.toString()).arg(info.frameNum);
												if (!cnames.contains(cname))
													cnames.append(cname);
												//获取当前分量索引
												int compoIndex = componeName.indexOf(idCurve.component);
												QHash<int, double> valD1{};
												QHash<int, double> valD2{};
												QHash<int, float> valD3{};
												QHash<int, float> valD4{};

												if (isD)
												{
													valD1 = calcuComponeValues(valRealD1, nums1, componeName, idsR, compoIndex);
													valD2 = calcuComponeValues(valVirD1, nums1, componeName, idsR, compoIndex);
												}
												else
												{
													valD3 = toFloatHashF(calcuComponeValues(valRealF1, nums1, componeName, idsR, compoIndex));
													valD4 = toFloatHashF(calcuComponeValues(valVirF1, nums1, componeName, idsR, compoIndex));
												}

												if (idCurve.cplx == QString("虚部") || idCurve.cplx == QString("Img"))
												{
													if (isD)
													{
														//存储
														QHash<int, double> tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsR[i], valD2.value(idsR[i]));
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														//存储
														QHash<int, float> tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsR[i], valD4.value(idsR[i]));
														yvaluesF.insert(cname, tempvec);
													}
												}
												else if (idCurve.cplx == QString("幅值") || idCurve.cplx == QString("Amplitude"))
												{
													if (isD)
													{
														double v0 = valD1.value(idsR[i]);
														double v1 = valD2.value(idsR[i]);
														//存储
														QHash<int, double > tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsR[i], sqrt(v0 * v0 + v1 * v1));
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														float v0 = valD3.value(idsR[i]);
														float v1 = valD4.value(idsR[i]);
														//存储
														QHash<int, float > tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsR[i], sqrt(v0 * v0 + v1 * v1));
														yvaluesF.insert(cname, tempvec);
													}

												}
												else if (idCurve.cplx == QString("相位") || idCurve.cplx == QString("Phase"))
												{
													if (isD)
													{
														double v0 = valD1.value(idsR[i]);
														double v1 = valD2.value(idsR[i]);
														//存储
														QHash<int, double > tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														const double PI = std::acos(-1);
														double phase_rad = std::atan2(v1, v0);
														double phase_deg = phase_rad * 180.0 / PI;
														phase_deg = std::fmod(phase_deg, 360.0);
														if (phase_deg < 0) {
															phase_deg += 360.0;
														}
														if (std::abs(phase_deg - 360.0) < 1e-10) {
															phase_deg = 0.0;
														}

														tempvec.insert(idsR[i], phase_deg);
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														float v0 = valD3.value(idsR[i]);
														float v1 = valD4.value(idsR[i]);
														//存储
														QHash<int, float > tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsR[i], atan(v1 / v0) * 180 / 3.1415926 + 180);
														yvaluesF.insert(cname, tempvec);
													}
												}
												else
												{
													if (isD)
													{
														//存储
														QHash<int, double> tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsR[i], valD1.value(idsR[i]));
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														//存储
														QHash<int, float> tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsR[i], valD3.value(idsR[i]));
														yvaluesF.insert(cname, tempvec);
													}
												}

											}
										}
										//壳
										for (int i = 0; i < nums2; ++i)
										{
											if (ids.contains(idsQ[i]))
											{
												//曲线名称
												QString cname = QString("ID-%1_%2-f%3").arg(var).arg(idCurve.toString()).arg(info.frameNum);
												if (!cnames.contains(cname))
													cnames.append(cname);
												//获取当前分量索引
												int compoIndex = componeName.indexOf(idCurve.component);
												QHash<int, double> valD1{};
												QHash<int, double> valD2{};
												QHash<int, float> valD3{};
												QHash<int, float> valD4{};

												if (isD)
												{
													valD1 = calcuComponeValues1(valRealD2, nums2, componeName, idCurve.layer, idsQ, compoIndex);
													valD2 = calcuComponeValues1(valVirD2, nums2, componeName, idCurve.layer, idsQ, compoIndex);
												}
												else
												{
													valD3 = toFloatHashF(calcuComponeValues1(valRealF2, nums2, componeName, idCurve.layer, idsQ, compoIndex));
													valD4 = toFloatHashF(calcuComponeValues1(valVirF2, nums2, componeName, idCurve.layer, idsQ, compoIndex));
												}

												if (idCurve.cplx == QString("虚部") || idCurve.cplx == QString("Img"))
												{
													if (isD)
													{
														//存储
														QHash<int, double> tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsQ[i], valD2.value(idsQ[i]));
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														//存储
														QHash<int, float> tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsQ[i], valD4.value(idsQ[i]));
														yvaluesF.insert(cname, tempvec);
													}
												}
												else if (idCurve.cplx == QString("幅值") || idCurve.cplx == QString("Amplitude"))
												{
													if (isD)
													{
														double v0 = valD1.value(idsQ[i]);
														double v1 = valD2.value(idsQ[i]);
														//存储
														QHash<int, double > tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsQ[i], sqrt(v0 * v0 + v1 * v1));
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														float v0 = valD3.value(idsQ[i]);
														float v1 = valD4.value(idsQ[i]);
														//存储
														QHash<int, float > tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsQ[i], sqrt(v0 * v0 + v1 * v1));
														yvaluesF.insert(cname, tempvec);
													}

												}
												else if (idCurve.cplx == QString("相位") || idCurve.cplx == QString("Phase"))
												{
													if (isD)
													{
														double v0 = valD1.value(idsQ[i]);
														double v1 = valD2.value(idsQ[i]);
														//存储
														QHash<int, double > tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														const double PI = std::acos(-1);
														double phase_rad = std::atan2(v1, v0);
														double phase_deg = phase_rad * 180.0 / PI;
														phase_deg = std::fmod(phase_deg, 360.0);
														if (phase_deg < 0) {
															phase_deg += 360.0;
														}
														if (std::abs(phase_deg - 360.0) < 1e-10) {
															phase_deg = 0.0;
														}
														tempvec.insert(idsQ[i], phase_deg);
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														float v0 = valD3.value(idsQ[i]);
														float v1 = valD4.value(idsQ[i]);
														//存储
														QHash<int, float > tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsQ[i], atan(v1 / v0) * 180 / 3.1415926 + 180);
														yvaluesF.insert(cname, tempvec);
													}
												}
												else
												{
													if (isD)
													{
														//存储
														QHash<int, double> tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsQ[i], valD1.value(idsQ[i]));
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														//存储
														QHash<int, float> tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsQ[i], valD3.value(idsQ[i]));
														yvaluesF.insert(cname, tempvec);
													}
												}

											}
										}
									}

									if (idsR != nullptr)
									{
									}
									if (valRealD1 != nullptr)
									{
									}
									if (valRealF1 != nullptr)
									{
									}
									if (valVirD1 != nullptr)
									{
									}
									if (valVirF1 != nullptr)
									{
									}

									if (idsQ != nullptr)
									{
									}
									if (valRealD2 != nullptr)
									{
									}
									if (valRealF2 != nullptr)
									{
									}
									if (valVirD2 != nullptr)
									{
									}
									if (valVirF2 != nullptr)
									{
									}
								}
								else if (QString(varName) == "Stress(N)")
								{
									//变量具体信息
									//实体个数
									int nums1 = static_cast<int>(lbIds1.size());
									QStringList componeName = _varStringList1.value(varName);
									int componeNums = componeName.size();

									int* idsR = lbIds1.data();
									double* valRealD1 = lbReal1.empty() ? nullptr : lbReal1.data();
									double* valRealF1 = lbReal1.empty() ? nullptr : lbReal1.data();
									double* valVirD1 = lbImag1.empty() ? nullptr : lbImag1.data();
									double* valVirF1 = lbImag1.empty() ? nullptr : lbImag1.data();
									if (nums1 > 0)
									{
										int* idsR = lbIds1.data();

										// X1 1d-B（曲线五件）：单元节点数统计原经 db modelData 查单元类型，其
										// 消费方是紧随其后的空壳段（count1/count2 无人读取）；legacy 值链不
										// 可达，随换源删除。

										//实部
										if (isD)
										{

										}
										else
										{
										}
										//虚部
										if (type == 1)
										{
											if (isD)
											{
											}
											else
											{
											}
										}
									}
									//壳单元
									int nums2 = static_cast<int>(lbIds2.size());

									int* idsQ = lbIds2.data();
									double* valRealD2 = lbReal2.empty() ? nullptr : lbReal2.data();
									double* valRealF2 = lbReal2.empty() ? nullptr : lbReal2.data();
									double* valVirD2 = lbImag2.empty() ? nullptr : lbImag2.data();
									double* valVirF2 = lbImag2.empty() ? nullptr : lbImag2.data();
									if (nums2 > 0)
									{
										int* idsQ = lbIds2.data();

										// X1 1d-B（曲线五件）：单元节点数统计原经 db modelData 查单元类型，其
										// 消费方是紧随其后的空壳段（count1/count2 无人读取）；legacy 值链不
										// 可达，随换源删除。

										//实部
										if (isD)
										{
										}
										else
										{
										}
										//虚部
										if (type == 1)
										{
											if (isD)
											{
											}
											else
											{
											}
										}
									}
									for (CurveKey idCurve : idCurves)
									{
										//实体
										for (int i = 0; i < nums1; ++i)
										{
											if (ids.contains(idsR[i]))
											{
												//曲线名称
												QString cname = QString("ID-%1_%2-f%3").arg(var).arg(idCurve.toString()).arg(info.frameNum);
												if (!cnames.contains(cname))
													cnames.append(cname);
												//获取当前分量索引
												int compoIndex = componeName.indexOf(idCurve.component);
												QHash<int, QHash<int, double>> valD1{};
												QHash<int, QHash<int, double>> valD2{};
												QHash<int, QHash<int, float>> valD3{};
												QHash<int, QHash<int, float>> valD4{};
												if (isD)
												{
													// X1 1d-B（曲线五件）：角点分量值原经 db modelData 查部件单元行，仅
													// legacy 值链可达——201/202 断供后帧表无 legacy 帧、新格式在
													// readLegacyVarHead 安全失败，本块不可达；值保持空表（默认 0）。
												}
												else
												{
												}

												if (idCurve.cplx == QString("虚部") || idCurve.cplx == QString("Img"))
												{
													if (isD)
													{
														QHash<int, double> ndata = valD2[idsR[i]];
														int nsize = ndata.size();
														double sum = 0;
														QHash<int, double>::const_iterator it;
														for (it = ndata.constBegin(); it != ndata.constEnd(); ++it)
														{
															sum += it.value();
														}
														double value = sum / nsize;
														//存储
														QHash<int, double> tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsR[i], value);
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														QHash<int, float> ndata = valD4[idsR[i]];
														int nsize = ndata.size();
														float sum = 0;
														QHash<int, float>::const_iterator it;
														for (it = ndata.constBegin(); it != ndata.constEnd(); ++it)
														{
															sum += it.value();
														}
														float value = sum / nsize;
														//存储
														QHash<int, float> tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsR[i], value);
														yvaluesF.insert(cname, tempvec);
													}
												}
												else if (idCurve.cplx == QString("幅值") || idCurve.cplx == QString("Amplitude"))
												{
													if (isD)
													{
														//实部
														QHash<int, double> rdata = valD1[idsR[i]];
														int rsize = rdata.size();
														double rsum = 0;
														QHash<int, double>::const_iterator rit;
														for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
														{
															rsum += rit.value();
														}
														double v0 = rsum / rsize;

														//虚部
														QHash<int, double> vdata = valD2[idsR[i]];
														int vsize = vdata.size();
														double vsum = 0;
														QHash<int, double>::const_iterator vit;
														for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
														{
															vsum += vit.value();
														}
														double v1 = vsum / vsize;

														//存储
														QHash<int, double > tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsR[i], sqrt(v0 * v0 + v1 * v1));
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														//实部
														QHash<int, float> rdata = valD3[idsR[i]];
														int rsize = rdata.size();
														float rsum = 0;
														QHash<int, float>::const_iterator rit;
														for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
														{
															rsum += rit.value();
														}
														float v0 = rsum / rsize;

														//虚部
														QHash<int, float> vdata = valD4[idsR[i]];
														int vsize = vdata.size();
														float vsum = 0;
														QHash<int, float>::const_iterator vit;
														for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
														{
															vsum += vit.value();
														}
														float v1 = vsum / vsize;

														//存储
														QHash<int, float > tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsR[i], sqrt(v0 * v0 + v1 * v1));
														yvaluesF.insert(cname, tempvec);
													}

												}
												else if (idCurve.cplx == QString("相位") || idCurve.cplx == QString("Phase"))
												{
													if (isD)
													{
														//实部
														QHash<int, double> rdata = valD1[idsR[i]];
														int rsize = rdata.size();
														double rsum = 0;
														QHash<int, double>::const_iterator rit;
														for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
														{
															rsum += rit.value();
														}
														double v0 = rsum / rsize;

														//虚部
														QHash<int, double> vdata = valD2[idsR[i]];
														int vsize = vdata.size();
														double vsum = 0;
														QHash<int, double>::const_iterator vit;
														for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
														{
															vsum += vit.value();
														}
														double v1 = vsum / vsize;
														//存储
														QHash<int, double > tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														const double PI = std::acos(-1);
														double phase_rad = std::atan2(v1, v0);
														double phase_deg = phase_rad * 180.0 / PI;
														phase_deg = std::fmod(phase_deg, 360.0);
														if (phase_deg < 0) {
															phase_deg += 360.0;
														}
														if (std::abs(phase_deg - 360.0) < 1e-10) {
															phase_deg = 0.0;
														}
														tempvec.insert(idsR[i], phase_deg);
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														//实部
														QHash<int, float> rdata = valD3[idsR[i]];
														int rsize = rdata.size();
														float rsum = 0;
														QHash<int, float>::const_iterator rit;
														for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
														{
															rsum += rit.value();
														}
														float v0 = rsum / rsize;

														//虚部
														QHash<int, float> vdata = valD4[idsR[i]];
														int vsize = vdata.size();
														float vsum = 0;
														QHash<int, float>::const_iterator vit;
														for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
														{
															vsum += vit.value();
														}
														float v1 = vsum / vsize;

														//存储
														QHash<int, float > tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsR[i], atan(v1 / v0) * 180 / 3.1415926 + 180);
														yvaluesF.insert(cname, tempvec);
													}
												}
												else
												{
													if (isD)
													{
														QHash<int, double> rdata = valD1[idsR[i]];
														int rsize = rdata.size();
														double rsum = 0;
														QHash<int, double>::const_iterator it;
														for (it = rdata.constBegin(); it != rdata.constEnd(); ++it)
														{
															rsum += it.value();
														}
														double value = rsum / rsize;
														//存储
														QHash<int, double> tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsR[i], value);
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														QHash<int, float> rdata = valD3[idsR[i]];
														int rsize = rdata.size();
														float rsum = 0;
														QHash<int, float>::const_iterator it;
														for (it = rdata.constBegin(); it != rdata.constEnd(); ++it)
														{
															rsum += it.value();
														}
														float value = rsum / rsize;
														//存储
														QHash<int, float> tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsR[i], value);
														yvaluesF.insert(cname, tempvec);
													}
												}

											}
										}
										//壳
										for (int i = 0; i < nums2; ++i)
										{
											if (ids.contains(idsQ[i]))
											{
												//曲线名称
												QString cname = QString("ID-%1_%2-f%3").arg(var).arg(idCurve.toString()).arg(info.frameNum);
												if (!cnames.contains(cname))
													cnames.append(cname);
												//获取当前分量索引
												int compoIndex = componeName.indexOf(idCurve.component);
												QHash<int, QHash<int, double>> valD1{};
												QHash<int, QHash<int, double>> valD2{};
												QHash<int, QHash<int, float>> valD3{};
												QHash<int, QHash<int, float>> valD4{};
												if (isD)
												{
													// X1 1d-B（曲线五件）：角点分量值原经 db modelData 查部件单元行，仅
													// legacy 值链可达——201/202 断供后帧表无 legacy 帧、新格式在
													// readLegacyVarHead 安全失败，本块不可达；值保持空表（默认 0）。
												}
												else
												{
												}

												if (idCurve.cplx == QString("虚部") || idCurve.cplx == QString("Img"))
												{
													if (isD)
													{
														QHash<int, double> vdata = valD2[idsQ[i]];
														int vsize = vdata.size();
														double vsum = 0;
														QHash<int, double>::const_iterator it;
														for (it = vdata.constBegin(); it != vdata.constEnd(); ++it)
														{
															vsum += it.value();
														}
														double value = vsum / vsize;
														//存储
														QHash<int, double> tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsQ[i], value);
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														QHash<int, float> vdata = valD4[idsQ[i]];
														int vsize = vdata.size();
														float vsum = 0;
														QHash<int, float>::const_iterator it;
														for (it = vdata.constBegin(); it != vdata.constEnd(); ++it)
														{
															vsum += it.value();
														}
														float value = vsum / vsize;
														//存储
														QHash<int, float> tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsQ[i], value);
														yvaluesF.insert(cname, tempvec);
													}
												}
												else if (idCurve.cplx == QString("幅值") || idCurve.cplx == QString("Amplitude"))
												{
													if (isD)
													{
														//实部
														QHash<int, double> rdata = valD1[idsQ[i]];
														int rsize = rdata.size();
														double rsum = 0;
														QHash<int, double>::const_iterator rit;
														for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
														{
															rsum += rit.value();
														}
														double v0 = rsum / rsize;

														//虚部
														QHash<int, double> vdata = valD2[idsQ[i]];
														int vsize = vdata.size();
														double vsum = 0;
														QHash<int, double>::const_iterator vit;
														for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
														{
															vsum += vit.value();
														}
														double v1 = vsum / vsize;

														//存储
														QHash<int, double > tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsQ[i], sqrt(v0 * v0 + v1 * v1));
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														//实部
														QHash<int, float> rdata = valD3[idsQ[i]];
														int rsize = rdata.size();
														float rsum = 0;
														QHash<int, float>::const_iterator rit;
														for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
														{
															rsum += rit.value();
														}
														float v0 = rsum / rsize;

														//虚部
														QHash<int, float> vdata = valD4[idsQ[i]];
														int vsize = vdata.size();
														float vsum = 0;
														QHash<int, float>::const_iterator vit;
														for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
														{
															vsum += vit.value();
														}
														float v1 = vsum / vsize;

														//存储
														QHash<int, float > tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsQ[i], sqrt(v0 * v0 + v1 * v1));
														yvaluesF.insert(cname, tempvec);
													}

												}
												else if (idCurve.cplx == QString("相位") || idCurve.cplx == QString("Phase"))
												{
													if (isD)
													{
														//实部
														QHash<int, double> rdata = valD1[idsQ[i]];
														int rsize = rdata.size();
														double rsum = 0;
														QHash<int, double>::const_iterator rit;
														for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
														{
															rsum += rit.value();
														}
														double v0 = rsum / rsize;

														//虚部
														QHash<int, double> vdata = valD2[idsQ[i]];
														int vsize = vdata.size();
														double vsum = 0;
														QHash<int, double>::const_iterator vit;
														for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
														{
															vsum += vit.value();
														}
														double v1 = vsum / vsize;

														//存储
														QHash<int, double > tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														const double PI = std::acos(-1);
														double phase_rad = std::atan2(v1, v0);
														double phase_deg = phase_rad * 180.0 / PI;
														phase_deg = std::fmod(phase_deg, 360.0);
														if (phase_deg < 0) {
															phase_deg += 360.0;
														}
														if (std::abs(phase_deg - 360.0) < 1e-10) {
															phase_deg = 0.0;
														}
														tempvec.insert(idsQ[i], phase_deg);
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														//实部
														QHash<int, float> rdata = valD3[idsQ[i]];
														int rsize = rdata.size();
														float rsum = 0;
														QHash<int, float>::const_iterator rit;
														for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
														{
															rsum += rit.value();
														}
														float v0 = rsum / rsize;

														//虚部
														QHash<int, float> vdata = valD4[idsQ[i]];
														int vsize = vdata.size();
														float vsum = 0;
														QHash<int, float>::const_iterator vit;
														for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
														{
															vsum += vit.value();
														}
														float v1 = vsum / vsize;

														//存储
														QHash<int, float > tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsQ[i], atan(v1 / v0) * 180 / 3.1415926 + 180);
														yvaluesF.insert(cname, tempvec);
													}
												}
												else
												{
													if (isD)
													{
														QHash<int, double> rdata = valD1[idsQ[i]];
														int rsize = rdata.size();
														double rsum = 0;
														QHash<int, double>::const_iterator it;
														for (it = rdata.constBegin(); it != rdata.constEnd(); ++it)
														{
															rsum += it.value();
														}
														double value = rsum / rsize;

														//存储
														QHash<int, double> tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsQ[i], value);
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														//实部
														QHash<int, float> rdata = valD3[idsQ[i]];
														int rsize = rdata.size();
														float rsum = 0;
														QHash<int, float>::const_iterator it;
														for (it = rdata.constBegin(); it != rdata.constEnd(); ++it)
														{
															rsum += it.value();
														}
														float value = rsum / rsize;

														//存储
														QHash<int, float> tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsQ[i], value);
														yvaluesF.insert(cname, tempvec);
													}
												}
											}
										}
									}

									if (idsR != nullptr)
									{
									}
									if (valRealD1 != nullptr)
									{
									}
									if (valRealF1 != nullptr)
									{
									}
									if (valVirD1 != nullptr)
									{
									}
									if (valVirF1 != nullptr)
									{
									}

									if (idsQ != nullptr)
									{
									}
									if (valRealD2 != nullptr)
									{
									}
									if (valRealF2 != nullptr)
									{
									}
									if (valVirD2 != nullptr)
									{
									}
									if (valVirF2 != nullptr)
									{
									}
								}
								else if (QString(varName) == "Beam Stress(N)" || QString(varName) == "Rod Stress(N)")
								{
									//变量具体信息
									//实体个数
									int nums1 = static_cast<int>(lbIds1.size());
									QStringList componeName = _varStringList1.value(varName);
									int componeNums = componeName.size();

									int* idsR = lbIds1.data();
									double* valRealD1 = lbReal1.empty() ? nullptr : lbReal1.data();
									double* valRealF1 = lbReal1.empty() ? nullptr : lbReal1.data();
									double* valVirD1 = lbImag1.empty() ? nullptr : lbImag1.data();
									double* valVirF1 = lbImag1.empty() ? nullptr : lbImag1.data();
									if (nums1 > 0)
									{
										int* idsR = lbIds1.data();

										// X1 1d-B（曲线五件）：单元节点数统计原经 db modelData 查单元类型，其
										// 消费方是紧随其后的空壳段（count1/count2 无人读取）；legacy 值链不
										// 可达，随换源删除。

										//实部
										if (isD)
										{

										}
										else
										{
										}
										//虚部
										if (type == 1)
										{
											if (isD)
											{
											}
											else
											{
											}
										}
									}
									//壳单元
									int nums2 = static_cast<int>(lbIds2.size());

									for (CurveKey idCurve : idCurves)
									{
										//实体
										for (int i = 0; i < nums1; ++i)
										{
											if (ids.contains(idsR[i]))
											{
												//曲线名称
												QString cname = QString("ID-%1_%2-f%3").arg(var).arg(idCurve.toString()).arg(info.frameNum);
												if (!cnames.contains(cname))
													cnames.append(cname);
												//获取当前分量索引
												int compoIndex = componeName.indexOf(idCurve.component);
												QHash<int, QHash<int, double>> valD1{};
												QHash<int, QHash<int, double>> valD2{};
												QHash<int, QHash<int, float>> valD3{};
												QHash<int, QHash<int, float>> valD4{};
												if (isD)
												{
													// X1 1d-B（曲线五件）：角点分量值原经 db modelData 查部件单元行，仅
													// legacy 值链可达——201/202 断供后帧表无 legacy 帧、新格式在
													// readLegacyVarHead 安全失败，本块不可达；值保持空表（默认 0）。
												}
												else
												{
												}

												if (idCurve.cplx == QString("虚部") || idCurve.cplx == QString("Img"))
												{
													if (isD)
													{
														QHash<int, double> ndata = valD2[idsR[i]];
														int nsize = ndata.size();
														double sum = 0;
														QHash<int, double>::const_iterator it;
														for (it = ndata.constBegin(); it != ndata.constEnd(); ++it)
														{
															sum += it.value();
														}
														double value = sum / nsize;
														//存储
														QHash<int, double> tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsR[i], value);
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														QHash<int, float> ndata = valD4[idsR[i]];
														int nsize = ndata.size();
														float sum = 0;
														QHash<int, float>::const_iterator it;
														for (it = ndata.constBegin(); it != ndata.constEnd(); ++it)
														{
															sum += it.value();
														}
														float value = sum / nsize;
														//存储
														QHash<int, float> tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsR[i], value);
														yvaluesF.insert(cname, tempvec);
													}
												}
												else if (idCurve.cplx == QString("幅值") || idCurve.cplx == QString("Amplitude"))
												{
													if (isD)
													{
														//实部
														QHash<int, double> rdata = valD1[idsR[i]];
														int rsize = rdata.size();
														double rsum = 0;
														QHash<int, double>::const_iterator rit;
														for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
														{
															rsum += rit.value();
														}
														double v0 = rsum / rsize;

														//虚部
														QHash<int, double> vdata = valD2[idsR[i]];
														int vsize = vdata.size();
														double vsum = 0;
														QHash<int, double>::const_iterator vit;
														for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
														{
															vsum += vit.value();
														}
														double v1 = vsum / vsize;

														//存储
														QHash<int, double > tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsR[i], sqrt(v0 * v0 + v1 * v1));
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														//实部
														QHash<int, float> rdata = valD3[idsR[i]];
														int rsize = rdata.size();
														float rsum = 0;
														QHash<int, float>::const_iterator rit;
														for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
														{
															rsum += rit.value();
														}
														float v0 = rsum / rsize;

														//虚部
														QHash<int, float> vdata = valD4[idsR[i]];
														int vsize = vdata.size();
														float vsum = 0;
														QHash<int, float>::const_iterator vit;
														for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
														{
															vsum += vit.value();
														}
														float v1 = vsum / vsize;

														//存储
														QHash<int, float > tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsR[i], sqrt(v0 * v0 + v1 * v1));
														yvaluesF.insert(cname, tempvec);
													}

												}
												else if (idCurve.cplx == QString("相位") || idCurve.cplx == QString("Phase"))
												{
													if (isD)
													{
														//实部
														QHash<int, double> rdata = valD1[idsR[i]];
														int rsize = rdata.size();
														double rsum = 0;
														QHash<int, double>::const_iterator rit;
														for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
														{
															rsum += rit.value();
														}
														double v0 = rsum / rsize;

														//虚部
														QHash<int, double> vdata = valD2[idsR[i]];
														int vsize = vdata.size();
														double vsum = 0;
														QHash<int, double>::const_iterator vit;
														for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
														{
															vsum += vit.value();
														}
														double v1 = vsum / vsize;
														//存储
														QHash<int, double > tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														const double PI = std::acos(-1);
														double phase_rad = std::atan2(v1, v0);
														double phase_deg = phase_rad * 180.0 / PI;
														phase_deg = std::fmod(phase_deg, 360.0);
														if (phase_deg < 0) {
															phase_deg += 360.0;
														}
														if (std::abs(phase_deg - 360.0) < 1e-10) {
															phase_deg = 0.0;
														}
														tempvec.insert(idsR[i], phase_deg);
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														//实部
														QHash<int, float> rdata = valD3[idsR[i]];
														int rsize = rdata.size();
														float rsum = 0;
														QHash<int, float>::const_iterator rit;
														for (rit = rdata.constBegin(); rit != rdata.constEnd(); ++rit)
														{
															rsum += rit.value();
														}
														float v0 = rsum / rsize;

														//虚部
														QHash<int, float> vdata = valD4[idsR[i]];
														int vsize = vdata.size();
														float vsum = 0;
														QHash<int, float>::const_iterator vit;
														for (vit = vdata.constBegin(); vit != vdata.constEnd(); ++vit)
														{
															vsum += vit.value();
														}
														float v1 = vsum / vsize;

														//存储
														QHash<int, float > tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsR[i], atan(v1 / v0) * 180 / 3.1415926 + 180);
														yvaluesF.insert(cname, tempvec);
													}
												}
												else
												{
													if (isD)
													{
														QHash<int, double> rdata = valD1[idsR[i]];
														int rsize = rdata.size();
														double rsum = 0;
														QHash<int, double>::const_iterator it;
														for (it = rdata.constBegin(); it != rdata.constEnd(); ++it)
														{
															rsum += it.value();
														}
														double value = rsum / rsize;
														//存储
														QHash<int, double> tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsR[i], value);
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														QHash<int, float> rdata = valD3[idsR[i]];
														int rsize = rdata.size();
														float rsum = 0;
														QHash<int, float>::const_iterator it;
														for (it = rdata.constBegin(); it != rdata.constEnd(); ++it)
														{
															rsum += it.value();
														}
														float value = rsum / rsize;
														//存储
														QHash<int, float> tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsR[i], value);
														yvaluesF.insert(cname, tempvec);
													}
												}

											}
										}
									}

									if (idsR != nullptr)
									{
									}
									if (valRealD1 != nullptr)
									{
									}
									if (valRealF1 != nullptr)
									{
									}
									if (valVirD1 != nullptr)
									{
									}
									if (valVirF1 != nullptr)
									{
									}
								}
								else
								{
									//变量具体信息
									//实体个数
									int nums1 = static_cast<int>(lbIds1.size());
									QStringList componeName = _varStringList1.value(varName);
									int componeNums = componeName.size();
									int count = componeNums * nums1;
									int* idsR = lbIds1.data();
									double* valRealD1 = lbReal1.empty() ? nullptr : lbReal1.data();
									double* valRealF1 = lbReal1.empty() ? nullptr : lbReal1.data();
									double* valVirD1 = lbImag1.empty() ? nullptr : lbImag1.data();
									double* valVirF1 = lbImag1.empty() ? nullptr : lbImag1.data();
									if (nums1 > 0)
									{
										int* idsR = lbIds1.data();
										//实部
										if (isD)
										{
										}
										else
										{
										}
										//虚部
										if (type == 1)
										{
											if (isD)
											{
											}
											else
											{
											}
										}
									}
									for (CurveKey idCurve : idCurves)
									{
										//实体
										for (int i = 0; i < nums1; ++i)
										{
											if (ids.contains(idsR[i]))
											{
												//曲线名称
												QString cname = QString("ID-%1_%2-f%3").arg(var).arg(idCurve.toString()).arg(info.frameNum);
												if (!cnames.contains(cname))
													cnames.append(cname);
												//获取当前分量索引
												int compoIndex = componeName.indexOf(idCurve.component);
												if (idCurve.cplx == QString("虚部") || idCurve.cplx == QString("Img"))
												{
													if (isD)
													{
														//存储
														QHash<int, double> tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsR[i], valVirD1[i * componeName.size() + compoIndex]);
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														//存储
														QHash<int, float> tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsR[i], valVirF1[i * componeName.size() + compoIndex]);
														yvaluesF.insert(cname, tempvec);
													}
												}
												else if (idCurve.cplx == QString("幅值") || idCurve.cplx == QString("Amplitude"))
												{
													if (isD)
													{
														double v0 = valRealD1[i * componeName.size() + compoIndex];
														double v1 = valVirD1[i * componeName.size() + compoIndex];
														//存储
														QHash<int, double > tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														tempvec.insert(idsR[i], sqrt(v0 * v0 + v1 * v1));
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														float v0 = valRealF1[i * componeName.size() + compoIndex];
														float v1 = valVirF1[i * componeName.size() + compoIndex];
														//存储
														QHash<int, float > tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														tempvec.insert(idsR[i], sqrt(v0 * v0 + v1 * v1));
														yvaluesF.insert(cname, tempvec);
													}

												}
												else if (idCurve.cplx == QString("相位") || idCurve.cplx == QString("Phase"))
												{
													if (isD)
													{
														double v0 = valRealD1[i * componeName.size() + compoIndex];
														double v1 = valVirD1[i * componeName.size() + compoIndex];
														//存储
														QHash<int, double > tempvec;
														if (yvaluesD.contains(cname))
															tempvec = yvaluesD.value(cname);
														const double PI = std::acos(-1);
														double phase_rad = std::atan2(v1, v0);
														double phase_deg = phase_rad * 180.0 / PI;
														phase_deg = std::fmod(phase_deg, 360.0);
														if (phase_deg < 0) {
															phase_deg += 360.0;
														}
														if (std::abs(phase_deg - 360.0) < 1e-10) {
															phase_deg = 0.0;
														}
														tempvec.insert(idsR[i], phase_deg);
														yvaluesD.insert(cname, tempvec);
													}
													else
													{
														float v0 = valRealF1[i * componeName.size() + compoIndex];
														float v1 = valVirF1[i * componeName.size() + compoIndex];
														//存储
														QHash<int, float > tempvec;
														if (yvaluesF.contains(cname))
															tempvec = yvaluesF.value(cname);
														const float PI = std::acos(-1);
														float phase_rad = std::atan2(v1, v0);
														float phase_deg = phase_rad * 180.0 / PI;
														phase_deg = std::fmod(phase_deg, 360.0);
														if (phase_deg < 0) {
															phase_deg += 360.0;
														}
														if (std::abs(phase_deg - 360.0) < 1e-10) {
															phase_deg = 0.0;
														}
														tempvec.insert(idsR[i], phase_deg);
														yvaluesF.insert(cname, tempvec);
													}
												}
												else
												{
													if (isD)
													{
														//存储
														QHash<int, double> tempvec;
														// 三个分量，且分量值没有在存储当中则为mag
														if (componeNums == 3 && compoIndex == -1)
														{
															int componeIndex = 0;
															double x = valRealD1[i * componeNums + componeIndex];
															double y = valRealD1[i * componeNums + componeIndex + 1];
															double z = valRealD1[i * componeNums + componeIndex + 2];
															if (yvaluesD.contains(cname))
																tempvec = yvaluesD.value(cname);
															tempvec.insert(idsR[i], sqrt(x * x + y * y + z * z));
															yvaluesD.insert(cname, tempvec);
														}
														else
														{
															if (yvaluesD.contains(cname))
																tempvec = yvaluesD.value(cname);
															tempvec.insert(idsR[i], valRealD1[i * componeName.size() + compoIndex]);
															yvaluesD.insert(cname, tempvec);
														}
													}
													else
													{
														//存储
														QHash<int, float> tempvec;
														// 三个分量，且分量值没有在存储当中则为mag
														if (componeNums == 3 && compoIndex == -1)
														{
															int componeIndex = 0;
															double x = valRealF1[i * componeNums + componeIndex];
															double y = valRealF1[i * componeNums + componeIndex + 1];
															double z = valRealF1[i * componeNums + componeIndex + 2];
															if (yvaluesF.contains(cname))
																tempvec = yvaluesF.value(cname);
															tempvec.insert(idsR[i], sqrt(x * x + y * y + z * z));
															yvaluesF.insert(cname, tempvec);
														}
														else
														{
															if (yvaluesF.contains(cname))
																tempvec = yvaluesF.value(cname);
															tempvec.insert(idsR[i], valRealF1[i * componeName.size() + compoIndex]);
															yvaluesF.insert(cname, tempvec);
														}
													}
												}
											}
										}
									}
									if (idsR != nullptr)
									{
									}
									if (valRealD1 != nullptr)
									{
									}
									if (valRealF1 != nullptr)
									{
									}
									if (valVirD1 != nullptr)
									{
									}
									if (valVirF1 != nullptr)
									{
									}
									//壳单元
									int nums2 = static_cast<int>(lbIds2.size());
								}
							}
						}
					}
				}
			}
		}
	}

	void mMxdbThread::slot_readVarValue()
	{
		//readVarDatas(mPathName, 1, "Displacement", "X", "");
		//_modeldb;
	}

	QVector3D mMxdbThread::transVector(const QVector3D& x, const QVector3D& a, const QVector3D& b, const QVector3D& c)
	{
		QVector3D i = b - a;
		QVector3D j = c - a;
		QVector3D k = i.crossProduct(i, j);        // 右手坐标系，如果是左手调换i、j位置

		QMatrix4x4 A(i.x(), j.x(), k.x(), 0.0,
			i.y(), j.y(), k.y(), 0.0,
			i.z(), j.z(), k.z(), 0.0,
			0.0, 0.0, 0.0, 1.0);
		A = A.inverted();

		QVector4D x4(x, 1.0);
		x4 = A * x4;

		return x4.toVector3D();
	}

    bool mMxdbThread::DataPrecisionIsDouble()
    {
		return _version == 0xA1B1C202 || _version == 0xA1B1C602;
    }

    void mMxdbThread::setProgressBarValue(std::streampos pos)
    {
        double num = (double)pos / (double)_fileSize;
        quint64 tempNum = num * 90;
        int value = tempNum;
        mGlobalSignals::getInstance()->setProgressBarValue(value);
    }

    QHash<int, double> mMxdbThread::calcuComponeValues(const double* values, int nums, const QStringList& lis, int* ids, int varIndex)
	{
		QHash<int, double> comPoneval{};
		if (lis.size() != 14)
			return comPoneval;
		for (int p = 0; p < nums; ++p)
		{
			switch (varIndex)
			{
			case 0:
			{
				double XX = values[p * 20];
				comPoneval.insert(ids[p], XX);
			}
			break;
			case 1:
			{
				double YY = values[p * 20 + 8];
				comPoneval.insert(ids[p], YY);
			}
			break;
			case 2:
			{
				double ZZ = values[p * 20 + 14];
				comPoneval.insert(ids[p], ZZ);
			}
			break;
			case 3:
			{
				double YZ = values[p * 20 + 9];
				comPoneval.insert(ids[p], YZ);
			}
			break;
			case 4:
			{
				double XZ = values[p * 20 + 15];
				comPoneval.insert(ids[p], XZ);
			}
			break;
			case 5:
			{
				double XY = values[p * 20 + 1];
				comPoneval.insert(ids[p], XY);
			}
			break;
			case 6:
			{
				double vonMises = values[p * 20 + 7];
				comPoneval.insert(ids[p], vonMises);
			}
			break;
			case 7:
			{
				double MaxPrincipal = values[p * 20 + 2];
				comPoneval.insert(ids[p], MaxPrincipal);
			}
			break;
			case 8:
			{
				double MidPrincipal = values[p * 20 + 10];
				comPoneval.insert(ids[p], MidPrincipal);
			}
			break;
			case 9:
			{
				double MinPrincipal = values[p * 20 + 16];
				comPoneval.insert(ids[p], MinPrincipal);
			}
			break;
			case 10:
			{
				double Max = values[p * 20 + 2];
				double mid = values[p * 20 + 10];
				double min = values[p * 20 + 16];
				double val = abs(Max) > abs(mid) ? Max : mid;
				double MaxPrincipalabs = abs(val) > abs(min) ? val : min;
				comPoneval.insert(ids[p], MaxPrincipalabs);
			}
			break;
			case 11:
			{
				double Max = values[p * 20 + 2];
				double min = values[p * 20 + 16];
				double MaxShear = (Max - min) / 2;
				comPoneval.insert(ids[p], MaxShear);
			}
			break;
			case 12:
			{
				double Max = values[p * 20 + 2];
				double min = values[p * 20 + 16];
				double Tresca = Max - min;
				comPoneval.insert(ids[p], Tresca);
			}
			break;
			case 13:
			{
				double XX = values[p * 20];
				double YY = values[p * 20 + 8];
				double ZZ = values[p * 20 + 14];
				double Pressure = -(XX + YY + ZZ) / 3;
				comPoneval.insert(ids[p], Pressure);
			}
			break;
			default:
				break;
			}
		}
		return comPoneval;
	}

	QHash<int, float> mMxdbThread::calcuComponeValues(float* values, int nums, const QStringList& lis, int* ids, int varIndex)
	{
		QHash<int, float> comPoneval{};
		if (lis.size() != 14)
			return comPoneval;
		for (int p = 0; p < nums; ++p)
		{
			switch (varIndex)
			{
			case 0:
			{
				float XX = values[p * 20];
				comPoneval.insert(ids[p], XX);
			}
			break;
			case 1:
			{
				float YY = values[p * 20 + 8];
				comPoneval.insert(ids[p], YY);
			}
			break;
			case 2:
			{
				float ZZ = values[p * 20 + 14];
				comPoneval.insert(ids[p], ZZ);
			}
			break;
			case 3:
			{
				float YZ = values[p * 20 + 9];
				comPoneval.insert(ids[p], YZ);
			}
			break;
			case 4:
			{
				float XZ = values[p * 20 + 15];
				comPoneval.insert(ids[p], XZ);
			}
			break;
			case 5:
			{
				float XY = values[p * 20 + 1];
				comPoneval.insert(ids[p], XY);
			}
			break;
			case 6:
			{
				float vonMises = values[p * 20 + 7];
				comPoneval.insert(ids[p], vonMises);
			}
			break;
			case 7:
			{
				float MaxPrincipal = values[p * 20 + 2];
				comPoneval.insert(ids[p], MaxPrincipal);
			}
			break;
			case 8:
			{
				float MidPrincipal = values[p * 20 + 10];
				comPoneval.insert(ids[p], MidPrincipal);
			}
			break;
			case 9:
			{
				float MinPrincipal = values[p * 20 + 16];
				comPoneval.insert(ids[p], MinPrincipal);
			}
			break;
			case 10:
			{
				float Max = values[p * 20 + 2];
				float mid = values[p * 20 + 10];
				float min = values[p * 20 + 16];
				float val = abs(Max) > abs(mid) ? Max : mid;
				float MaxPrincipalabs = abs(val) > abs(min) ? val : min;
				comPoneval.insert(ids[p], MaxPrincipalabs);
			}
			break;
			case 11:
			{
				float Max = values[p * 20 + 2];
				float min = values[p * 20 + 16];
				float MaxShear = (Max - min) / 2;
				comPoneval.insert(ids[p], MaxShear);
			}
			break;
			case 12:
			{
				float Max = values[p * 20 + 2];
				float min = values[p * 20 + 16];
				float Tresca = Max - min;
				comPoneval.insert(ids[p], Tresca);
			}
			break;
			case 13:
			{
				float XX = values[p * 20];
				float YY = values[p * 20 + 8];
				float ZZ = values[p * 20 + 14];
				float Pressure = -(XX + YY + ZZ) / 3;
				comPoneval.insert(ids[p], Pressure);
			}
			break;
			default:
				break;
			}
		}
		return comPoneval;
	}

	QHash<int, double> mMxdbThread::calcuComponeValues(const double* values, int nums, const QStringList& lis, int* ids, int varIndex, QVector<double> local)
	{
		QHash<int, double> comPoneval{};

		if (lis.size() >0 && lis.size() != 14)
		{
			int num = lis.size();
			for (int p = 0; p < nums; ++p)
			{
				comPoneval.insert(ids[p], values[p * num + varIndex]);
			}
			return comPoneval;
		}

		if (lis.size() != 14)
			return comPoneval;

		if (local.size() > 0 && local.size() % 3 != 0)
		{
			return comPoneval;
		}

		QVector3D newVec;
		for (int p = 0; p < nums; ++p)
		{
			if (local.size() > 0)
			{
				QVector3D oldVec;
				oldVec.setX(values[p * 20]);
				oldVec.setY(values[p * 20 + 8]);
				oldVec.setZ(values[p * 20 + 14]);

				QVector<QVector3D> vector3Ds;
				int numVectors = local.size() / 3;
				for (int i = 0; i < numVectors; ++i)
				{
					int index = i * 3;
					double x = local[index];
					double y = local[index + 1];
					double z = local[index + 2];
					vector3Ds.append(QVector3D(x, y, z));
				}

				newVec = transVector(oldVec, vector3Ds[0], vector3Ds[1], vector3Ds[2]);
			}

			switch (varIndex)
			{
			case 0:
			{
				double XX;
				if (local.size() > 0)
				{
					XX = newVec[0];
				}
				else
				{
					XX = values[p * 20];
				}
				comPoneval.insert(ids[p], XX);
			}
			break;
			case 1:
			{
				double YY;
				if (local.size() > 0)
				{
					YY = newVec[1];
				}
				else
				{
					YY = values[p * 20 + 8];
				}
				comPoneval.insert(ids[p], YY);
			}
			break;
			case 2:
			{
				double ZZ;
				if (local.size() > 0)
				{
					ZZ = newVec[2];
				}
				else
				{
					ZZ = values[p * 20 + 14];
				}
				comPoneval.insert(ids[p], ZZ);
			}
			break;
			case 3:
			{
				double YZ;
				if (local.size() > 0)
				{
					YZ = sqrt(newVec[1] * newVec[1] + newVec[2] * newVec[2]);
				}
				else
				{
					YZ = values[p * 20 + 9];
				}
				comPoneval.insert(ids[p], YZ);
			}
			break;
			case 4:
			{
				double XZ;
				if (local.size() > 0)
				{
					XZ = sqrt(newVec[0] * newVec[0] + newVec[2] * newVec[2]);
				}
				else
				{
					XZ = values[p * 20 + 15];
				}
				comPoneval.insert(ids[p], XZ);
			}
			break;
			case 5:
			{
				double XY;
				if (local.size() > 0)
				{
					XY = sqrt(newVec[0] * newVec[0] + newVec[1] * newVec[1]);
				}
				else
				{
					XY = values[p * 20 + 1];
				}
				comPoneval.insert(ids[p], XY);
			}
			break;
			case 6:
			{
				double vonMises = values[p * 20 + 7];
				comPoneval.insert(ids[p], vonMises);
			}
			break;
			case 7:
			{
				double MaxPrincipal = values[p * 20 + 2];
				comPoneval.insert(ids[p], MaxPrincipal);
			}
			break;
			case 8:
			{
				double MidPrincipal = values[p * 20 + 10];
				comPoneval.insert(ids[p], MidPrincipal);
			}
			break;
			case 9:
			{
				double MinPrincipal = values[p * 20 + 16];
				comPoneval.insert(ids[p], MinPrincipal);
			}
			break;
			case 10:
			{
				double Max = values[p * 20 + 2];
				double mid = values[p * 20 + 10];
				double min = values[p * 20 + 16];
				double val = abs(Max) > abs(mid) ? Max : mid;
				double MaxPrincipalabs = abs(val) > abs(min) ? val : min;
				comPoneval.insert(ids[p], MaxPrincipalabs);
			}
			break;
			case 11:
			{
				double Max = values[p * 20 + 2];
				double min = values[p * 20 + 16];
				double MaxShear = (Max - min) / 2;
				comPoneval.insert(ids[p], MaxShear);
			}
			break;
			case 12:
			{
				double Max = values[p * 20 + 2];
				double min = values[p * 20 + 16];
				double Tresca = Max - min;
				comPoneval.insert(ids[p], Tresca);
			}
			break;
			case 13:
			{
				double XX = values[p * 20];
				double YY = values[p * 20 + 8];
				double ZZ = values[p * 20 + 14];
				double Pressure = -(XX + YY + ZZ) / 3;
				comPoneval.insert(ids[p], Pressure);
			}
			break;
			default:
				break;
			}
		}
		return comPoneval;
	}

	QHash<int, float> mMxdbThread::calcuComponeValues(float* values, int nums, const QStringList& lis, int* ids, int varIndex, QVector<double> local)
	{
		QHash<int, float> comPoneval{};

		if (lis.size() > 0 && lis.size() != 14)
		{
			int num = lis.size();
			for (int p = 0; p < nums; ++p)
			{
				comPoneval.insert(ids[p], values[p * num + varIndex]);
			}
			return comPoneval;
		}

		if (lis.size() != 14)
			return comPoneval;

		if (local.size() > 0 && local.size() % 3 != 0)
		{
			return comPoneval;
		}

		QVector3D newVec;
		for (int p = 0; p < nums; ++p)
		{
			if (local.size() > 0)
			{
				QVector3D oldVec;
				oldVec.setX(values[p * 20]);
				oldVec.setY(values[p * 20 + 8]);
				oldVec.setZ(values[p * 20 + 14]);

				QVector<QVector3D> vector3Ds;
				int numVectors = local.size() / 3;
				for (int i = 0; i < numVectors; ++i)
				{
					int index = i * 3;
					double x = local[index];
					double y = local[index + 1];
					double z = local[index + 2];
					vector3Ds.append(QVector3D(x, y, z));
				}

				newVec = transVector(oldVec, vector3Ds[0], vector3Ds[1], vector3Ds[2]);
			}

			switch (varIndex)
			{
			case 0:
			{
				float XX;
				if (local.size() > 0)
				{
					XX = newVec[0];
				}
				else
				{
					XX = values[p * 20];
				}
				comPoneval.insert(ids[p], XX);
			}
			break;
			case 1:
			{
				float YY;
				if (local.size() > 0)
				{
					YY = newVec[1];
				}
				else
				{
					YY = values[p * 20 + 8];
				}
				comPoneval.insert(ids[p], YY);
			}
			break;
			case 2:
			{
				float ZZ;
				if (local.size() > 0)
				{
					ZZ = newVec[2];
				}
				else
				{
					ZZ = values[p * 20 + 14];
				}
				comPoneval.insert(ids[p], ZZ);
			}
			break;
			case 3:
			{
				float YZ;
				if (local.size() > 0)
				{
					YZ = sqrt(newVec[1] * newVec[1] + newVec[2] * newVec[2]);
				}
				else
				{
					YZ = values[p * 20 + 9];
				}
				comPoneval.insert(ids[p], YZ);
			}
			break;
			case 4:
			{
				float XZ;
				if (local.size() > 0)
				{
					XZ = sqrt(newVec[0] * newVec[0] + newVec[2] * newVec[2]);
				}
				else
				{
					XZ = values[p * 20 + 15];
				}
				comPoneval.insert(ids[p], XZ);
			}
			break;
			case 5:
			{
				float XY;
				if (local.size() > 0)
				{
					XY = sqrt(newVec[0] * newVec[0] + newVec[1] * newVec[1]);
				}
				else
				{
					XY = values[p * 20 + 1];
				}
				comPoneval.insert(ids[p], XY);
			}
			break;
			case 6:
			{
				float vonMises = values[p * 20 + 7];
				comPoneval.insert(ids[p], vonMises);
			}
			break;
			case 7:
			{
				float MaxPrincipal = values[p * 20 + 2];
				comPoneval.insert(ids[p], MaxPrincipal);
			}
			break;
			case 8:
			{
				float MidPrincipal = values[p * 20 + 10];
				comPoneval.insert(ids[p], MidPrincipal);
			}
			break;
			case 9:
			{
				float MinPrincipal = values[p * 20 + 16];
				comPoneval.insert(ids[p], MinPrincipal);
			}
			break;
			case 10:
			{
				float Max = values[p * 20 + 2];
				float mid = values[p * 20 + 10];
				float min = values[p * 20 + 16];
				float val = abs(Max) > abs(mid) ? Max : mid;
				float MaxPrincipalabs = abs(val) > abs(min) ? val : min;
				comPoneval.insert(ids[p], MaxPrincipalabs);
			}
			break;
			case 11:
			{
				float Max = values[p * 20 + 2];
				float min = values[p * 20 + 16];
				float MaxShear = (Max - min) / 2;
				comPoneval.insert(ids[p], MaxShear);
			}
			break;
			case 12:
			{
				float Max = values[p * 20 + 2];
				float min = values[p * 20 + 16];
				float Tresca = Max - min;
				comPoneval.insert(ids[p], Tresca);
			}
			break;
			case 13:
			{
				float XX = values[p * 20];
				float YY = values[p * 20 + 8];
				float ZZ = values[p * 20 + 14];
				float Pressure = -(XX + YY + ZZ) / 3;
				comPoneval.insert(ids[p], Pressure);
			}
			break;
			default:
				break;
			}
		}
		return comPoneval;
	}

	QHash<int, double> mMxdbThread::calcuComponeValues1(double* values, int nums, const QStringList& lis, const QString& layer, int* ids, int varIndex)
	{
		QHash<int, double> comPoneVals{};
		if (lis.size() != 14 || values == nullptr)
			return comPoneVals;
		QVector<double> valuesTop{};
		QVector<double> valuesBottom{};
		valuesTop.reserve(nums);
		valuesBottom.reserve(nums);
		//计算top层分量值
		for (int p = 0; p < nums; ++p)
		{
			switch (varIndex)
			{
			case 0:
			{
				double XX = values[p * 16 + 1];
				valuesTop.push_back(XX);
			}
			break;
			case 1:
			{
				double YY = values[p * 16 + 2];
				valuesTop.push_back(YY);
			}
			break;
			case 2:
			case 3:
			case 4:
				valuesTop.push_back(0);
				break;
			case 5:
			{
				double XY = values[p * 16 + 3];
				valuesTop.push_back(XY);
			}
			break;
			case 6:
			{
				double vonMises = values[p * 16 + 7];
				valuesTop.push_back(vonMises);
			}
			break;
			case 7:
			{
				double MaxPrincipal = values[p * 16 + 5];
				valuesTop.push_back(MaxPrincipal);
			}
			break;
			case 8:
				valuesTop.push_back(0);
				break;
			case 9:
			{
				double MinPrincipal = values[p * 16 + 6];
				valuesTop.push_back(MinPrincipal);
			}
			break;
			case 10:
			{
				//double MaxPrincipalabs = max(abs(values[p * 16 + 5]), abs(values[p * 16 + 6]));
				double MaxPrincipalabs = abs(values[p * 16 + 5]) > abs(values[p * 16 + 6]) ? values[p * 16 + 5] : values[p * 16 + 6];
				valuesTop.push_back(MaxPrincipalabs);
			}
			break;
			case 11:
			{
				double MaxShear = sqrt((values[p * 16 + 1] - values[p * 16 + 2]) * (values[p * 16 + 1] - values[p * 16 + 2]) / 4.0 + values[p * 16 + 3] * values[p * 16 + 3]);
				valuesTop.push_back(MaxShear);
			}
			break;
			case 12:
			{
				double val = max(abs(values[p * 16 + 5] - 0), abs(values[p * 16 + 5] - values[p * 16 + 6]));
				double Tresca = max(val, abs(0 - values[p * 16 + 6]));
				valuesTop.push_back(Tresca);
			}
			break;
			case 13:
			{
				double Pressure = -(values[p * 16 + 5] + values[p * 16 + 6]) / 3.0;
				valuesTop.push_back(Pressure);
			}
			break;
			default:
				break;
			}
		}

		//计算bottom层分量值
		for (int p = 0; p < nums; ++p)
		{
			switch (varIndex)
			{
			case 0:
			{
				double XX = values[p * 16 + 9];
				valuesBottom.push_back(XX);
			}
			break;
			case 1:
			{
				double YY = values[p * 16 + 10];
				valuesBottom.push_back(YY);
			}
			break;
			case 2:
			case 3:
			case 4:
				valuesBottom.push_back(0);
				break;
			case 5:
			{
				double XY = values[p * 16 + 11];
				valuesBottom.push_back(XY);
			}
			break;
			case 6:
			{
				double vonMises = values[p * 16 + 15];
				valuesBottom.push_back(vonMises);
			}
			break;
			case 7:
			{
				double MaxPrincipal = values[p * 16 + 13];
				valuesBottom.push_back(MaxPrincipal);
			}
			break;
			case 8:
				valuesBottom.push_back(0);
				break;
			case 9:
			{
				double MinPrincipal = values[p * 16 + 14];
				valuesBottom.push_back(MinPrincipal);
			}
			break;
			case 10:
			{
				//double MaxPrincipalabs = max(abs(values[p * 16 + 13]), abs(values[p * 16 + 14]));
				double MaxPrincipalabs = abs(values[p * 16 + 13]) > abs(values[p * 16 + 14]) ? values[p * 16 + 13] : abs(values[p * 16 + 14]);
				valuesBottom.push_back(MaxPrincipalabs);
			}
			break;
			case 11:
			{
				double MaxShear = sqrt((values[p * 16 + 9] - values[p * 16 + 10]) * (values[p * 16 + 9] - values[p * 16 + 10]) / 4.0 + values[p * 16 + 11] * values[p * 16 + 11]);
				valuesBottom.push_back(MaxShear);
			}
			break;
			case 12:
			{
				double val = max(abs(values[p * 16 + 13] - 0), abs(values[p * 16 + 13] - values[p * 16 + 14]));
				double Tresca = max(val, abs(0 - values[p * 16 + 14]));
				valuesBottom.push_back(Tresca);
			}
			break;
			case 13:
			{
				double Pressure = -(values[p * 16 + 13] + values[p * 16 + 14]) / 3.0;
				valuesBottom.push_back(Pressure);
			}
			break;
			default:
				break;
			}
		}

		if (layer == "Top")
		{
			for (int p = 0; p < nums; ++p)
			{
				comPoneVals.insert(ids[p], valuesTop[p]);
			}
			return comPoneVals;
		}
		else if (layer == "Bottom")
		{
			for (int p = 0; p < nums; ++p)
			{
				comPoneVals.insert(ids[p], valuesBottom[p]);
			}
			return comPoneVals;
		}
		else if (layer == "Middle")
		{
			for (int p = 0; p < nums; ++p)
			{
				//double val = (valuesTop[p] + valuesBottom[p]) / 2;
				comPoneVals.insert(ids[p], 0);
			}
			return comPoneVals;
		}
		else if (layer == "Max")
		{
			for (int p = 0; p < nums; ++p)
			{
				double val = max(valuesTop[p], valuesBottom[p]);
				comPoneVals.insert(ids[p], val);
			}
			return comPoneVals;
		}

		return QHash<int, double>();
	}

	QHash<int, float> mMxdbThread::calcuComponeValues1(float* values, int nums, const QStringList& lis, const QString& layer, int* ids, int varIndex)
	{
		QHash<int, float> comPoneVals{};
		if (lis.size() != 14 || values == nullptr)
			return comPoneVals;
		QVector<float> valuesTop{};
		QVector<float> valuesBottom{};
		//计算top层分量值
		valuesTop.reserve(nums);
		valuesBottom.reserve(nums);
		for (int p = 0; p < nums; ++p)
		{
			switch (varIndex)
			{
			case 0:
			{
				float XX = values[p * 16 + 1];
				valuesTop.push_back(XX);
			}
			break;
			case 1:
			{
				float YY = values[p * 16 + 2];
				valuesTop.push_back(YY);
			}
			break;
			case 2:
			case 3:
			case 4:
				valuesTop.push_back(0);
				break;
			case 5:
			{
				float XY = values[p * 16 + 3];
				valuesTop.push_back(XY);
			}
			break;
			case 6:
			{
				float vonMises = values[p * 16 + 7];
				valuesTop.push_back(vonMises);
			}
			break;
			case 7:
			{
				float MaxPrincipal = values[p * 16 + 5];
				valuesTop.push_back(MaxPrincipal);
			}
			break;
			case 8:
				valuesTop.push_back(0);
				break;
			case 9:
			{
				float MinPrincipal = values[p * 16 + 6];
				valuesTop.push_back(MinPrincipal);
			}
			break;
			case 10:
			{
				//float MaxPrincipalabs = max(abs(values[p * 16 + 5]), abs(values[p * 16 + 6]));
				float MaxPrincipalabs = abs(values[p * 16 + 5]) > abs(values[p * 16 + 6]) ? values[p * 16 + 5] : values[p * 16 + 6];
				valuesTop.push_back(MaxPrincipalabs);
			}
			break;
			case 11:
			{
				float MaxShear = sqrt((values[p * 16 + 1] - values[p * 16 + 2]) * (values[p * 16 + 1] - values[p * 16 + 2]) / 4.0 + values[p * 16 + 3] * values[p * 16 + 3]);
				valuesTop.push_back(MaxShear);
			}
			break;
			case 12:
			{
				float val = max(abs(values[p * 16 + 5] - 0), abs(values[p * 16 + 5] - values[p * 16 + 6]));
				float Tresca = max(val, abs(0 - values[p * 16 + 6]));
				valuesTop.push_back(Tresca);
			}
			break;
			case 13:
			{
				float Pressure = -(values[p * 16 + 5] + values[p * 16 + 6]) / 3.0;
				valuesTop.push_back(Pressure);
			}
			break;
			default:
				break;
			}
		}

		//计算bottom层分量值
		for (int p = 0; p < nums; ++p)
		{
			switch (varIndex)
			{
			case 0:
			{
				float XX = values[p * 16 + 9];
				valuesBottom.push_back(XX);
			}
			break;
			case 1:
			{
				float YY = values[p * 16 + 10];
				valuesBottom.push_back(YY);
			}
			break;
			case 2:
			case 3:
			case 4:
				valuesBottom.push_back(0);
				break;
			case 5:
			{
				float XY = values[p * 16 + 11];
				valuesBottom.push_back(XY);
			}
			break;
			case 6:
			{
				float vonMises = values[p * 16 + 15];
				valuesBottom.push_back(vonMises);
			}
			break;
			case 7:
			{
				float MaxPrincipal = values[p * 16 + 13];
				valuesBottom.push_back(MaxPrincipal);
			}
			break;
			case 8:
				valuesBottom.push_back(0);
				break;
			case 9:
			{
				float MinPrincipal = values[p * 16 + 14];
				valuesBottom.push_back(MinPrincipal);
			}
			break;
			case 10:
			{
				//float MaxPrincipalabs = max(abs(values[p * 16 + 13]), abs(values[p * 16 + 14]));
				float MaxPrincipalabs = abs(values[p * 16 + 13]) > abs(values[p * 16 + 14]) ? values[p * 16 + 13] : values[p * 16 + 14];
				valuesBottom.push_back(MaxPrincipalabs);
			}
			break;
			case 11:
			{
				float MaxShear = sqrt((values[p * 16 + 9] - values[p * 16 + 10]) * (values[p * 16 + 9] - values[p * 16 + 10]) / 4.0 + values[p * 16 + 11] * values[p * 16 + 11]);
				valuesBottom.push_back(MaxShear);
			}
			break;
			case 12:
			{
				float val = max(abs(values[p * 16 + 13] - 0), abs(values[p * 16 + 13] - values[p * 16 + 14]));
				float Tresca = max(val, abs(0 - values[p * 16 + 14]));
				valuesBottom.push_back(Tresca);
			}
			break;
			case 13:
			{
				float Pressure = -(values[p * 16 + 13] + values[p * 16 + 14]) / 3.0;
				valuesBottom.push_back(Pressure);
			}
			break;
			default:
				break;
			}
		}

		if (layer == "Top")
		{
			for (int p = 0; p < nums; ++p)
			{
				comPoneVals.insert(ids[p], valuesTop[p]);
			}
			return comPoneVals;
		}
		else if (layer == "Bottom")
		{
			for (int p = 0; p < nums; ++p)
			{
				comPoneVals.insert(ids[p], valuesBottom[p]);
			}
			return comPoneVals;
		}
		else if (layer == "Middle")
		{
			for (int p = 0; p < nums; ++p)
			{
				//float val = (valuesTop[p] + valuesBottom[p]) / 2;
				comPoneVals.insert(ids[p], 0);
			}
			return comPoneVals;
		}
		else if (layer == "Max")
		{
			for (int p = 0; p < nums; ++p)
			{
				float val = max(valuesTop[p], valuesBottom[p]);
				comPoneVals.insert(ids[p], val);
			}
			return comPoneVals;
		}

		return QHash<int, float>();
	}

	bool mMxdbThread::ensureReaderOpen(const QString& filename)
	{
		if (filename.trimmed().isEmpty())
			return false;
		//同文件已打开：直接复用（帧索引/版本/消息回调均有效；重复 open 会全文件重扫建索引）
		if (_reader && _openedReaderFile == filename.trimmed())
			return true;
		if (!_reader) {
			// 先读文件头版本号决定 reader：601/602 为新版记录式格式（v07.mxdb 规范，
			// 与产品线无关），其余（201/202）为旧版单文件格式
			unsigned int headVersion = 0;
			{
				std::ifstream headStream;
#ifdef _WIN32
				headStream.open(filename.trimmed().toStdWString(), std::ios::in | std::ios::binary);
#else
				headStream.open(filename.trimmed().toLocal8Bit().constData(), std::ios::in | std::ios::binary);
#endif
				if (headStream)
					headStream.read(reinterpret_cast<char*>(&headVersion), sizeof(headVersion));
			}
			if (headVersion == 0xA1B1C601 || headVersion == 0xA1B1C602)
				_reader = std::make_unique<MxdbReader::NewFormatMxdbReader>(_mxdbStream);
			else
				_reader = std::make_unique<NewSingleMxdbReader>(_mxdbStream);
		}
		if (!_reader->open(filename.trimmed().toStdWString()))
		{
			qWarning() << "mMxdbThread::ensureReaderOpen: failed to open" << filename;
			_openedReaderFile.clear();
			return false;
		}
		_version = _reader->version();
		_openedReaderFile = filename.trimmed();

		_reader->setMessageCallback([](MxdbMessageLevel level, MxdbMessageCode code, const std::vector<std::string>& args) {
			if (level == MxdbMessageLevel::Info && code == MxdbMessageCode::ReadingPartInfo) return;
			const QString msg = translateMxdbMessage(code, args);
			if (msg.isEmpty()) return;
			int messageType = 0;
			if (level == MxdbMessageLevel::Warning) messageType = 1;
			else if (level == MxdbMessageLevel::Error) messageType = 2;
			mGlobalSignals::getInstance()->outputMessageSig(messageType, msg, true);
		});
		return true;
	}

	void mMxdbThread::convertFrameVariables(const std::vector<MxdbReader::MxdbVariable>& vars, int frameId)
	{
		Q_UNUSED(frameId);
		// X1 1d-C：变量信息进 db _frameVars 的写段随 session-only 化删除（帧表
		// 登记处由 NewChain exportFrameTable 提供同源元数据）。本函数仅剩的职责
		// 是 varByte 全局缓存填充——readLegacyVarHead/Values 按需读取的委托查表
		// 键（跨帧 varByte 全局唯一），与帧表双轨并存。
		auto& fileCache = g_varByteCacheByFile[mPathName];
		const bool newFormat = isNewFormatFile();
		for (const auto& v : vars)
		{
			if (v.resultType != 0)   // 特殊/载荷变量不在变量表中
				continue;
			// 新格式整体变量（target=2，如总能量）首版不注册显示，仅提示一次
			if (newFormat && v.varType == 2) {
				if (!_newFormatWholeVarWarned) {
					_newFormatWholeVarWarned = true;
					mGlobalSignals::getInstance()->outputMessageSig(1,
						tr("整体变量（如%1）暂不支持显示，已跳过。").arg(QString::fromStdString(v.name)), true);
				}
				continue;
			}
			// 定位键：节点变量为值区偏移（varByte）；新格式单元变量 varByte=0，
			// 借首分组值区偏移（dataOffset，全文件唯一）做键，供 readLegacyVarHead
			// 按需读取时查回完整变量头（含 resultGroups）
			long long varKey = static_cast<long long>(v.varByte);
			if (newFormat && v.varType == 1 && !v.resultGroups.empty() && varKey <= 0)
				varKey = static_cast<long long>(v.resultGroups.front().dataOffset);
			// 填充 readLegacyVarHead/Values 委托缓存（跨帧 varByte 全局唯一）
			fileCache.insert(varKey, v);
		}
	}

	MxdbReader::MxdbVariable mMxdbThread::convertToMxdbVariable(const MIOFile::MxFrameVarInfo& info) const
	{
		MxdbReader::MxdbVariable var;
		var.resultType = 0;
		var.name = info.varName.toStdString();
		var.varType = info.varType;
		var.componentCount = info.nCompo;
		var.isMag = info.isMag;
		var.varByte = info.varByte;

		const int shapeCount = info.varCount;
		var.shapes.resize(shapeCount);
		for (int s = 0; s < shapeCount; ++s) {
			const int layerCount = info.varLayer.at(s);
			var.shapes[s].layers.resize(layerCount);
			for (int l = 0; l < layerCount; ++l) {
				if (l < info.varLayerNames1.at(s).size())
					var.shapes[s].layers[l].name = info.varLayerNames1.at(s).at(l).toStdString();
			}
		}

		const int compoCount = info.compoNames.size();
		var.components.resize(compoCount);
		for (int c = 0; c < compoCount; ++c) {
			var.components[c].name = info.compoNames.at(c).toStdString();
			var.components[c].isComplex = info.compoComplex.value(info.compoNames.at(c), false);
		}
		return var;
	}

	bool mMxdbThread::readVariableValuesCore(const MIOFile::MxFrameVarInfo& varInfo,
		const std::vector<int>& entityIds,
		std::vector<MxdbReader::MxdbVariableValue>& outValues)
	{
		if (!_reader)
			return false;
		// 新格式：convertToMxdbVariable 反构会丢单元变量 resultGroups（值定位必需），
		// 优先用导入期缓存的完整变量头（键 = _varByte，单元变量为首分组 dataOffset）
		MxdbReader::MxdbVariable var;
		const auto& fileCache = g_varByteCacheByFile[mPathName];
		const auto cached = fileCache.constFind(varInfo.varByte);
		if (cached != fileCache.constEnd() &&
			cached.value().name == varInfo.varName.toStdString())
		{
			var = cached.value();
		}
		else
		{
			var = convertToMxdbVariable(varInfo);
		}
		try {
			outValues = _reader->readVariableValues(var, entityIds);
		} catch (const std::exception& e) {
			// 损坏文件可抛 bad_alloc 等（垃圾 entityCount 触发超大分配）；判损坏报错而非让按需读取崩溃
			qWarning() << "mMxdbThread::readVariableValuesCore: readVariableValues exception:" << e.what();
			mGlobalSignals::getInstance()->outputMessageSig(2,
				tr("变量%1数值段读取异常（%2），文件可能已损坏！").arg(varInfo.varName).arg(e.what()), true);
			return false;
		}
		return true;
	}

	bool mMxdbThread::readNewFormatScalarValues(const MIOFile::MxFrameVarInfo& varInfo,
		const QString& compoName, const QString& layer, const QString& complex,
		QHash<int, double>& outVals, int& valueType,
		const std::shared_ptr<postbridge::PostCorpusQuery>& corpusQuery)
	{
		outVals.clear();
		valueType = varInfo.varType; // 0 节点 / 1 单元
		if (!_reader)
			return false;
		const auto& fileCache = g_varByteCacheByFile[mPathName];
		const auto it = fileCache.constFind(varInfo.varByte);
		if (it == fileCache.constEnd())
		{
			qWarning().noquote() << QString::fromUtf8(
				"readNewFormatScalarValues: 缓存未命中 var=%1 key=%2 桶大小=%3 全局键数=%4 file=%5")
				.arg(varInfo.varName).arg(varInfo.varByte).arg(fileCache.size())
				.arg(g_varByteCacheByFile.size()).arg(mPathName);
			return false;
		}
		const MxdbReader::MxdbVariable& var = it.value();
		const int cIdx = varInfo.compoNames.indexOf(compoName);
		// "Mag" 为 UI 派生分量（getVariableCompos 对 isMag 变量自动追加），按矢量模合成
		const bool wantMag = (cIdx < 0 && compoName == QString("Mag"));
		if (cIdx < 0 && !wantMag)
			return false;
		std::vector<MxdbReader::MxdbVariableValue> values;
		try {
			values = _reader->readVariableValues(var, {});
		} catch (const std::exception& e) {
			qWarning() << "mMxdbThread::readNewFormatScalarValues: readVariableValues exception:" << e.what();
			mGlobalSignals::getInstance()->outputMessageSig(2,
				tr("变量%1数值段读取异常（%2），文件可能已损坏！").arg(varInfo.varName).arg(e.what()), true);
			return false;
		}
		// 复数合成方式（口径与旧链路一致：相位 = atan(虚/实)*180/π + 180）
		enum ComplexMode { CReal, CImag, CMag, CPhase };
		ComplexMode mode = CReal;
		if (complex == QString("虚部") || complex == QString("Img"))
			mode = CImag;
		else if (complex == QString("幅值") || complex == QString("Amplitude"))
			mode = CMag;
		else if (complex == QString("相位") || complex == QString("Phase"))
			mode = CPhase;
		const bool isCellVar = var.varType == 1 && !var.resultGroups.empty();
		for (const auto& val : values) {
			// 取值区间 [base, base+count)：
			//   节点变量：每实体平铺 [ncomp]，Mag 时聚合全部分量
			//   单元变量：值区 = 结果位置 × [截面点数×分组分量数]；首版取第一结果位置，
			//             本截面点段为 [sectionIdx*ncomp, (sectionIdx+1)*ncomp)，
			//             组内无该分量（分量并集超出本组）时填 0
			int base = -1;
			int count = 1;
			if (isCellVar) {
				const auto& grp = (val.blockIndex >= 0 &&
					val.blockIndex < static_cast<int>(var.resultGroups.size()))
					? var.resultGroups[static_cast<size_t>(val.blockIndex)]
					: var.resultGroups.front();
				int inGroupIdx = -1;
				for (size_t c = 0; c < grp.components.size(); ++c) {
					if (QString::fromStdString(grp.components[c].name) == compoName) {
						inGroupIdx = static_cast<int>(c);
						break;
					}
				}
				if (inGroupIdx < 0 && !wantMag) {
					outVals.insert(val.entityId, 0.0);
					continue;
				}
				int sectionIdx = 0;
				if (!grp.sectionPointNames.empty()) {
					int idx = 0;
					sectionIdx = -1;
					for (const auto& sp : grp.sectionPointNames) {
						QString name = QString::fromStdString(sp);
						if (name.isEmpty())
							name = tr("截面点%1").arg(idx + 1);
						if (name == layer) {
							sectionIdx = idx;
							break;
						}
						++idx;
					}
					if (sectionIdx < 0)
						sectionIdx = 0; // 层名不匹配取第一截面点
				}
				const int ncomp = static_cast<int>(grp.components.size());
				base = sectionIdx * ncomp;
				if (wantMag)
					count = ncomp;
				else
					base += inGroupIdx;
			} else {
				// Mag（矢量模）从第 0 分量起聚合全部分量；普通分量用分量序
				base = wantMag ? 0 : cIdx;
				if (wantMag)
					count = std::max(1, static_cast<int>(var.components.size()));
			}
			const int nReal = static_cast<int>(val.realValues.size());
			const bool isComplex = !val.imagValues.empty();
			const int nImag = isComplex ? static_cast<int>(val.imagValues.size()) : 0;
			double out = 0.0;
			if (wantMag) {
				// 矢量模（口径与旧链路一致：复数时实虚部共同计入模）
				double sum = 0.0;
				for (int k = base; k >= 0 && k < base + count && k < nReal; ++k) {
					const double rv = val.realValues[static_cast<size_t>(k)];
					sum += rv * rv;
					if (isComplex && k < nImag) {
						const double iv = val.imagValues[static_cast<size_t>(k)];
						sum += iv * iv;
					}
				}
				out = std::sqrt(sum);
			} else {
				const double rv = (base >= 0 && base < nReal)
					? val.realValues[static_cast<size_t>(base)] : 0.0;
				const double iv = (isComplex && base >= 0 && base < nImag)
					? val.imagValues[static_cast<size_t>(base)] : 0.0;
				switch (mode) {
				case CImag:  out = iv; break;
				case CMag:   out = isComplex ? std::sqrt(rv * rv + iv * iv) : rv; break;
				case CPhase: out = isComplex ? std::atan(iv / rv) * 180.0 / 3.1415926 + 180.0 : 0.0; break;
				default:     out = rv; break;
				}
			}
			// 键契约：节点值用连续 cid（v07 节点 ID 可稀疏，渲染端 _raw_value 按
			// cid 下标直取，文件 ID 必须经 nodeidmap 转换）；单元值用文件单元 ID
			// （消费端按 cell_rid 哈希查找）
			if (!isCellVar && corpusQuery && corpusQuery->valid()) {
				const int cid = corpusQuery->node(val.entityId).continuousId(); // nodeidmap 等价（缺号 -1 同构）
				if (cid < 0)
					continue;
				outVals.insert(cid, out);
			} else {
				outVals.insert(val.entityId, out);
			}
		}
		return !outVals.isEmpty();
	}

	bool mMxdbThread::readVarValuesToArrays(const MIOFile::MxFrameVarInfo& curVarInfo,
		const std::vector<int>& entityIds,
		std::vector<int>& ids,
		std::vector<double>& real,
		std::vector<double>& imag)
	{
		std::vector<MxdbReader::MxdbVariableValue> values;
		if (!readVariableValuesCore(curVarInfo, entityIds, values))
			return false;
		const int ncompo = curVarInfo.nCompo > 0 ? curVarInfo.nCompo : 1;
		ids.reserve(values.size());
		real.reserve(values.size() * ncompo);
		imag.reserve(values.size() * ncompo);
		for (const auto& v : values) {
			ids.push_back(v.entityId);
			for (int c = 0; c < ncompo; ++c) {
				real.push_back(c < (int)v.realValues.size() ? v.realValues[c] : 0.0);
				if (!v.imagValues.empty())
					imag.push_back(c < (int)v.imagValues.size() ? v.imagValues[c] : 0.0);
			}
		}
		return true;
	}



	// 损坏文件防御：GUI 直读的计数字段（如两段式块头的实体数）超出文件剩余字节
	// 能容纳的上限时判文件损坏并报错，避免按垃圾计数 assign/分配内存抛 bad_alloc
	// 使按需读取（曲线/云图等）直接崩溃。minBytesPerRecord 为每条记录的最小字节数。
	// 文件大小用流自身 seek 探测（保存/恢复当前位置），与实际打开的文件严格一致。
	static bool countFitsRemainingBytes(std::ifstream& stream,
		const QString& what, long long count, unsigned long long minBytesPerRecord)
	{
		if (count < 0 || minBytesPerRecord == 0)
			return false;
		const std::streampos cur = stream.tellg();
		if (cur < 0)
			return true; // 流位置不可用时放行，维持旧路径行为
		stream.seekg(0, std::ios::end);
		const std::streampos endPos = stream.tellg();
		stream.seekg(cur);
		if (endPos < 0)
		{
			stream.clear();
			stream.seekg(cur);
			return true;
		}
		const unsigned long long curOff = static_cast<unsigned long long>(static_cast<std::streamoff>(cur));
		const unsigned long long endOff = static_cast<unsigned long long>(static_cast<std::streamoff>(endPos));
		const unsigned long long remaining = endOff > curOff ? endOff - curOff : 0ull;
		if (static_cast<unsigned long long>(count) <= remaining / minBytesPerRecord)
			return true;
		const bool isChinese = MAppConfiguration::mAppConfiguration::getInstance()->_language == 0;
		mGlobalSignals::getInstance()->outputMessageSig(2,
			isChinese ? QString("结果文件数据块%1的数量%2非法（超出文件剩余字节），文件可能已损坏！").arg(what).arg(count)
				: QString("Result file block %1 count %2 is invalid (exceeds remaining file bytes); the file may be corrupted!").arg(what).arg(count),
			true);
		return false;
	}

	bool mMxdbThread::readLegacyVarHead(long long varByte, int& typeOut, std::string& nameOut)
	{
		typeOut = -1;
		nameOut.clear();
		// 新格式（601/602）不走旧版两段式块头委托（值布局不同，直接套用会错位取值）；
		// 已分流的新格式入口统一走 readNewFormatScalarValues，未分流路径在此安全失败
		if (isNewFormatFile())
			return false;
		auto& fileCache = g_varByteCacheByFile[mPathName];
		// 按需读取时 MainWindow 新建 mMxdbThread，全局缓存可能尚未填充。
		// 仅当按文件路径的缓存也为空时才回退到读初始帧（导入后不会走到这里）。
		if (fileCache.isEmpty() && _reader) {
			auto* legacyReader = dynamic_cast<MxdbReader::NewSingleMxdbReader*>(_reader.get());
			if (legacyReader != nullptr) {
				try {
					legacyReader->readInitialFrame();
				} catch (const std::exception& e) {
					// 损坏文件可抛 bad_alloc 等（垃圾数量字段触发超大 resize）；判损坏返回空而非崩溃
					qWarning() << "mMxdbThread::readLegacyVarHead: readInitialFrame exception:" << e.what();
					return false;
				}
				for (const auto& v : legacyReader->currentFrameVariables()) {
					if (v.resultType == 0)
						fileCache.insert(static_cast<long long>(v.varByte), v);
				}
			}
		}
		// 委托：从全局按文件路径缓存查询（跨帧 varByte 全局唯一）
		const auto it = fileCache.constFind(varByte);
		if (it == fileCache.constEnd())
			return false;
		nameOut = it->name;
		bool isComplex = false;
		for (const auto& comp : it->components) {
			if (comp.isComplex) { isComplex = true; break; }
		}
		typeOut = isComplex ? 1 : 0;
		// 记录当前变量供 readLegacyVarValues 使用
		_lastHeadVarByte = varByte;
		return true;
	}

	bool mMxdbThread::readLegacyVarValues(int vpE1, int vpE2, bool isComplex,
		std::vector<int>& ids1, std::vector<double>& real1, std::vector<double>& imag1,
		std::vector<int>& ids2, std::vector<double>& real2, std::vector<double>& imag2)
	{
		// (0,0) 两段式（Stress(N)/Beam Stress(N)）：201/202 该布局无样本无法确认，
		// 保持旧的流读取（readLegacyVarBlockHead/Values 保留至有样本后迁移）
		if (vpE1 == 0 && vpE2 == 0) {
			// readLegacyVarHead 委托后不再 seekg，此处补定位（跳过 varType + varName 块头）
			_mxdbStream.clear();
			_mxdbStream.seekg(_lastHeadVarByte, std::ios::beg);
			int headType = 0;
			_mxdbStream.read(reinterpret_cast<char*>(&headType), sizeof(int));
			int headNameLen = 0;
			_mxdbStream.read(reinterpret_cast<char*>(&headNameLen), sizeof(int));
			if (headNameLen > 0 && headNameLen <= 4096)
				_mxdbStream.seekg(headNameLen, std::ios::cur);
			int nums1 = 0;
			if (!readLegacyVarBlockHead(false, ids1, nums1))
				return false;
			int nums2 = 0;
			if (!readLegacyVarBlockHead(true, ids2, nums2))
				return false;
			return true;
		}
		// 委托：经 _reader 读取当前变量（readLegacyVarHead 记录），按 blockIndex 分实体/壳段摊平
		const auto& fileCache = g_varByteCacheByFile[mPathName];
		const auto it = fileCache.constFind(_lastHeadVarByte);
		if (it == fileCache.constEnd() || !_reader)
			return false;
		std::vector<MxdbReader::MxdbVariableValue> values;
		try {
			values = _reader->readVariableValues(*it, {});
		} catch (const std::exception& e) {
			// 损坏文件可抛 bad_alloc 等（垃圾 entityCount 触发超大分配）；判损坏报错而非让按需读取崩溃
			qWarning() << "mMxdbThread::readLegacyVarValues: readVariableValues exception:" << e.what();
			mGlobalSignals::getInstance()->outputMessageSig(2,
				tr("变量%1数值段读取异常（%2），文件可能已损坏！").arg(QString::fromStdString(it->name)).arg(e.what()), true);
			return false;
		}
		ids1.clear(); real1.clear(); imag1.clear();
		ids2.clear(); real2.clear(); imag2.clear();
		for (const auto& v : values) {
			const int vpE = (v.blockIndex == 0) ? vpE1 : vpE2;
			std::vector<int>& ids = (v.blockIndex == 0) ? ids1 : ids2;
			std::vector<double>& real = (v.blockIndex == 0) ? real1 : real2;
			std::vector<double>& imag = (v.blockIndex == 0) ? imag1 : imag2;
			ids.push_back(v.entityId);
			for (int c = 0; c < vpE; ++c) {
				real.push_back(c < static_cast<int>(v.realValues.size()) ? v.realValues[c] : 0.0);
			}
			if (isComplex) {
				for (int c = 0; c < vpE; ++c) {
					imag.push_back(c < static_cast<int>(v.imagValues.size()) ? v.imagValues[c] : 0.0);
				}
			}
		}
		return true;
	}

	bool mMxdbThread::readLegacyVarBlockHead(bool secondBlock, std::vector<int>& ids, int& numsOut)
	{
		numsOut = 0;
		_mxdbStream.clear();
		int nums = 0;
		_mxdbStream.read(reinterpret_cast<char*>(&nums), sizeof(int));
		if (!_mxdbStream || nums < 0)
			return false;
		// 损坏文件防御：实体数超出剩余字节可容纳上限（每实体至少 id 4 字节）时判损坏报错
		if (!countFitsRemainingBytes(_mxdbStream, QStringLiteral("entityCount"), nums, sizeof(int)))
			return false;
		numsOut = nums;
		ids.assign(nums, 0);
		if (nums > 0)
			_mxdbStream.read(reinterpret_cast<char*>(ids.data()), nums * sizeof(int));
		return static_cast<bool>(_mxdbStream);
	}

	bool mMxdbThread::readLegacyVarBlockValues(int count, bool isComplex, std::vector<double>& real, std::vector<double>& imag)
	{
		if (count < 0)
			return false;
		// 损坏文件防御：数量超出剩余字节可容纳上限（每值至少 4 字节）时判损坏报错
		if (!countFitsRemainingBytes(_mxdbStream, QStringLiteral("entityCount"), count, sizeof(float)))
			return false;
		real.assign(count, 0.0);
		const bool isD = DataPrecisionIsDouble();
		for (int i = 0; i < count; ++i) {
			if (isD) {
				double v = 0.0;
				_mxdbStream.read(reinterpret_cast<char*>(&v), sizeof(double));
				real[i] = v;
			} else {
				float v = 0.0f;
				_mxdbStream.read(reinterpret_cast<char*>(&v), sizeof(float));
				real[i] = static_cast<double>(v);
			}
		}
		if (isComplex) {
			imag.assign(count, 0.0);
			for (int i = 0; i < count; ++i) {
				if (isD) {
					double v = 0.0;
					_mxdbStream.read(reinterpret_cast<char*>(&v), sizeof(double));
					imag[i] = v;
				} else {
					float v = 0.0f;
					_mxdbStream.read(reinterpret_cast<char*>(&v), sizeof(float));
					imag[i] = static_cast<double>(v);
				}
			}
		} else {
			imag.clear();
		}
		return static_cast<bool>(_mxdbStream);
	}


	void mMxdbThread::run()
	{
		mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(true);

		//[pws]接入测试数据的地方
		bool isSuccess = false;
		try {
			isSuccess = readModelAndFrameInfo();
		} catch (const std::exception& e) {
			fprintf(stderr, "mMxdbThread::run: exception in readModelAndFrameInfo: %s\n", e.what());
			fflush(stderr);
		} catch (...) {
			fprintf(stderr, "mMxdbThread::run: unknown exception in readModelAndFrameInfo\n");
			fflush(stderr);
		}
		if (!isSuccess)
		{
			if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
			{
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, tr("后处理文件%1读取失败！").arg(mPathName), true);
			}
			else
			{
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, tr("Failed to read post-processing file %1!").arg(mPathName), true);
			}
			mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(false);
			return;
		}
		_inpFlag = true;

		QString currentTime{};

		currentTime = QDateTime::currentDateTime().toString("hh:mm:ss");
		if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
		{
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0,tr("成功读取文件%1！").arg(mPathName));
		}
		else
		{
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0,tr("File %1 was successfully read!").arg(mPathName));
		}
		emit mxdbReadFinished(mModelName, mPathName);

		mGlobalSignals::getInstance()->modelDataThreadStatusChangedSig(false);
	}


	bool mMxdbThread::isMatchedVersion()
	{
		return _reader != nullptr && (_version == 0xA1B1C201 || _version == 0xA1B1C202
			|| _version == 0xA1B1C601 || _version == 0xA1B1C602);
	}

	void mMxdbThread::moveReader(int f)
	{
		Q_UNUSED(f);
	}
	bool mMxdbThread::openFileStatus(const QString& filename)
	{
		return ensureReaderOpen(filename);
	}
}
