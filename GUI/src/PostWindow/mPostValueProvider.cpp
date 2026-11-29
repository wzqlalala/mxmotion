#include "mPostValueProvider.h"
//解决中文乱码
#pragma execution_character_set("utf-8")

#include "mPostInfoHub.h"
#include "mPost3DResult.h"

#include "mPostDataBase.h"
#include "mPostModelData.h"
#include "mPostResultDataStruct.h"
//包含顺序约束：mIMxdbFile1.h 必须先于 mIONativeFile.h——前者在 PostIOFile 目录内
//同名引索命中本目录 mIOEnum.h（MIOFile 命名空间）钉住 IOFileErrorType；否则
//mIONativeFile.h 的 #include "mIOEnum.h" 在全量构建的 -I 序下会被 src/Common 的
//同名异义文件（MechCommon 命名空间）抢解析，信号声明报 C2039
#include "mIMxdbFile1.h"
#include "mMxdbThread.h"
#include "NativeReadersIO/mIONativeFile.h"
#include "VtkIO/mIOVtkFile.h"

namespace PostWindow
{
	namespace
	{
		/*
		* 键域归一（fetch 专属，publish 不动）：节点位（flag==0）才换算 value1/value2
		* 的键，单元位四链路均为真实单元id 不动，仅按位形回填 isNodeFace=（flag==0）
		* （原查询面板/自动测试换算补丁的布局语义泛化到四链路）。源键域由 source 决定
		* （MxdbNew=真实id，其余=连续id），只在源域≠目标域时换算——真实id 与连续id
		* 数值重叠，对已是目标域的键二次映射会错换；映射缺失的键保留原值（不静默丢数据）
		*/
		void applyFetchKeyDomain(PostData::Compones& compone, PostData::mPostDataBase* db,
			int frame, IPostValueProvider::KeyDomain domain, IPostValueProvider::SourceKind source)
		{
			if (domain == IPostValueProvider::KeyDomain::AsIs)
				return;
			compone.isNodeFace = (compone.flag == 0);
			if (compone.flag != 0 || db == nullptr)
				return;
			const bool sourceIsContinuous = source != IPostValueProvider::SourceKind::MxdbNew;
			const bool needConvert = (domain == IPostValueProvider::KeyDomain::RealId) == sourceIsContinuous;
			if (!needConvert)
				return;
			QPointer<PostData::mPostModelData> md = db->getModelData(frame);
			if (md == nullptr && frame == 0)
				md = db->getModelData(1);   //初始帧注册在 [1]（mMxdbThread 出参重载同口径）
			if (md == nullptr)
				return;
			if (sourceIsContinuous)
			{
				//连续id→真实id：帧模型 ids 表换算（越界键保留原值，补丁口径）
				const int nodeCount = md->_nodedata.nodeamount;
				const int* realIds = md->_nodedata.ids;
				auto rekey = [nodeCount, realIds](const QHash<int, double>& src)
				{
					QHash<int, double> dst;
					dst.reserve(src.size());
					for (auto it = src.cbegin(); it != src.cend(); ++it)
					{
						const int k = it.key();
						dst.insert(k >= 0 && k < nodeCount ? realIds[k] : k, it.value());
					}
					return dst;
				};
				compone.value1 = rekey(compone.value1);
				compone.value2 = rekey(compone.value2);
			}
			else
			{
				//真实id→连续id：nodeidmap 反查（缺失键保留原值），与位移/矢量哈希同域
				const QHash<int, int>& idMap = md->_nodedata.nodeidmap;
				auto rekey = [&idMap](const QHash<int, double>& src)
				{
					QHash<int, double> dst;
					dst.reserve(src.size());
					for (auto it = src.cbegin(); it != src.cend(); ++it)
						dst.insert(idMap.value(it.key(), it.key()), it.value());
					return dst;
				};
				compone.value1 = rekey(compone.value1);
				compone.value2 = rekey(compone.value2);
			}
		}

		/*
		* 原生格式（OP2/RST·RTH/d3plot/H3D/ODB）适配器：readVarDatas 只有发布式
		* （从常驻 Dataset 按需摊平写库），fetch 按原查询面板口径=发布后回取快照。
		* reader 来自面板注册表（导入期常驻，isModelAlive 由注册表兜底）
		*/
		class NativeValueProvider : public IPostValueProvider
		{
		public:
			explicit NativeValueProvider(MIOFile::mIONativeFile* reader, PostData::mPostDataBase* db)
				: _reader(reader), _db(db) {}

			SourceKind sourceKind() const override { return SourceKind::Native; }

			bool publish(const ValueRequest& req) override
			{
				return _reader != nullptr
					&& _reader->readVarDatas(req.frame, req.var, req.compo, req.complexMode, req.layer);
			}

			bool fetch(const ValueRequest& req, PostData::Compones& out, KeyDomain keys) override
			{
				if (!publish(req))
					return false;
				out = _db->getComponeValues();
				applyFetchKeyDomain(out, _db, req.frame, keys, SourceKind::Native);
				return true;
			}

		private:
			MIOFile::mIONativeFile* _reader;
			PostData::mPostDataBase* _db;
		};

		//VTK 适配器：与 native 同形态（readVarDatas 发布式，fetch 回取快照）
		class VtkValueProvider : public IPostValueProvider
		{
		public:
			explicit VtkValueProvider(MIOFile::mIOVtkFile* reader, PostData::mPostDataBase* db)
				: _reader(reader), _db(db) {}

			SourceKind sourceKind() const override { return SourceKind::Vtk; }

			bool publish(const ValueRequest& req) override
			{
				return _reader != nullptr
					&& _reader->readVarDatas(req.frame, req.var, req.compo, req.complexMode, req.layer);
			}

			bool fetch(const ValueRequest& req, PostData::Compones& out, KeyDomain keys) override
			{
				if (!publish(req))
					return false;
				out = _db->getComponeValues();
				applyFetchKeyDomain(out, _db, req.frame, keys, SourceKind::Vtk);
				return true;
			}

		private:
			MIOFile::mIOVtkFile* _reader;
			PostData::mPostDataBase* _db;
		};

		/*
		* 老格式 mxdb（.mxdb0+分帧文件）适配器：reader 经面板老格式池取（池键=getFile()
		* 即 .mxdb0，兼作 setInitFileName 入参，池内已配置）；readCloudData 首参用库名。
		* publish 含 ElementNodalForce 4 参特判与磨平应力分支（对齐 slot_showCloud 口径）
		*/
		class MxdbLegacyValueProvider : public IPostValueProvider
		{
		public:
			MxdbLegacyValueProvider(PostData::mPostDataBase* db, mPost3DResultPanel* panel)
				: _db(db), _panel(panel) {}

			SourceKind sourceKind() const override { return SourceKind::MxdbLegacy; }

			bool publish(const ValueRequest& req) override
			{
				MIOFile::mIMxdbFile1* reader = pooledReader();
				if (reader == nullptr || _db == nullptr)
					return false;
				const QString postName = _db->getName();
				if (req.var == QStringLiteral("ElementNodalForce"))
					return reader->readCloudData(postName, req.frame, req.var, req.compo);
				if (req.flattenStress)
					return reader->readFlattenStress(postName, req.frame, req.var, req.compo,
						req.layer, req.complexMode, req.coordinateName, req.userCoord);
				return reader->readCloudData(postName, req.frame, req.var, req.compo,
					req.layer, req.complexMode, req.coordinateName, req.userCoord);
			}

			bool fetch(const ValueRequest& req, PostData::Compones& out, KeyDomain keys) override
			{
				MIOFile::mIMxdbFile1* reader = pooledReader();
				if (reader == nullptr || _db == nullptr)
					return false;
				const bool ok = reader->readCloudData(_db->getName(), req.frame, req.var, req.compo,
					req.layer, req.complexMode, req.coordinateName, req.userCoord, out);
				if (ok)
					applyFetchKeyDomain(out, _db, req.frame, keys, SourceKind::MxdbLegacy);
				return ok;
			}

		private:
			MIOFile::mIMxdbFile1* pooledReader()
			{
				return (_panel != nullptr && _db != nullptr)
					? _panel->mxdbOldReaderFor(_db->getFile())
					: nullptr;
			}

			PostData::mPostDataBase* _db;
			mPost3DResultPanel* _panel;
		};

		/*
		* 新格式 mxdb（601/602 单文件）适配器：reader 经面板新格式池取（首次 open 全文件
		* 扫描建帧索引后复用）；publish 磨平分支无坐标系参数（mMxdbThread 形参面如此）
		*/
		class MxdbNewValueProvider : public IPostValueProvider
		{
		public:
			MxdbNewValueProvider(PostData::mPostDataBase* db, mPost3DResultPanel* panel)
				: _db(db), _panel(panel) {}

			SourceKind sourceKind() const override { return SourceKind::MxdbNew; }

			bool publish(const ValueRequest& req) override
			{
				MIOFile::mMxdbThread* reader = pooledReader();
				if (reader == nullptr || _db == nullptr)
					return false;
				const QString filePath = _db->getFile();
				if (req.flattenStress)
					return reader->readFlattenStress(filePath, req.frame, req.var, req.compo,
						req.layer, req.complexMode, req.userCoord);
				return reader->readVarDatas(filePath, req.frame, req.var, req.compo,
					req.layer, req.complexMode, req.userCoord);
			}

			bool fetch(const ValueRequest& req, PostData::Compones& out, KeyDomain keys) override
			{
				MIOFile::mMxdbThread* reader = pooledReader();
				if (reader == nullptr || _db == nullptr)
					return false;
				const bool ok = reader->readVarDatas(_db->getFile(), req.frame, req.var, req.compo,
					req.layer, req.complexMode, out, req.userCoord);
				if (ok)
					applyFetchKeyDomain(out, _db, req.frame, keys, SourceKind::MxdbNew);
				return ok;
			}

		private:
			MIOFile::mMxdbThread* pooledReader()
			{
				return (_panel != nullptr && _db != nullptr)
					? _panel->mxdbNewReaderFor(_db->getFile(), _db)
					: nullptr;
			}

			PostData::mPostDataBase* _db;
			mPost3DResultPanel* _panel;
		};
	}

	IPostValueProvider* valueProviderFor(PostData::mPostDataBase* postDB)
	{
		if (postDB == nullptr)
			return nullptr;
		mPost3DResultPanel* panel = mPostInfoHub::getInstance()->cloudResultPanel().get();
		const QString postFile = postDB->getFile();
		if (panel != nullptr)
		{
			if (MIOFile::mIONativeFile* nativeReader = panel->nativeReaderFor(postFile))
				return new NativeValueProvider(nativeReader, postDB);
			if (MIOFile::mIOVtkFile* vtkReader = panel->vtkReaderFor(postFile))
				return new VtkValueProvider(vtkReader, postDB);
		}
		if (postDB->getDataFlag())
			return new MxdbLegacyValueProvider(postDB, panel);
		return new MxdbNewValueProvider(postDB, panel);
	}
}
