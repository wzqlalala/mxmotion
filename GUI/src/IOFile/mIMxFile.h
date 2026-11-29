#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include "mBasicEnum.h"

#include <QString>
#include <QObject>
#include <QVector>
#include <vector>
#include <QFileInfoList>
#include <QFile>
#include <QSet>
#include <QHash>
#include <QList>
#include <QRunnable>
#include <set>
#include <QTextCodec>

#include "mModelStruct.h"
#include "mModelData.h"
#include "mElementFunction.h"

using namespace std;
using namespace MxFunctions;

namespace MaterialData
{
	class mMaterialBase;
}

namespace ContactData
{
	class mContactBase;
}

namespace MechIOFile
{
	class mIMeshThread;
	class mIMxFile : public QObject
	{
		Q_OBJECT
	public:

		~mIMxFile();

		/*
		* 扫描文件
		*/
		void scanMxFile(const QString& filename);

		/*
		* 读取文件
		*/
		bool readMxFile(const QString& filename);

	/*
	* 设置该文件类型为网格文件
	*/
	void setIsMeshFile();

private:
		//读取网格信息
		MxElementMessage GetElementMessage(QString list);

		/*
		*截取关键字名称
		*/
		QString getKeyValue(const QString& str_line, const QString& key);

		/*
		*截取关键字名称
		*/
		QString getKeyValue(const QString& str_line, const QString& key, const QString& interval);

		/*
		* 截取第几个参数
		*/
		QString getQStringListIndexValue(const QStringList& list, const int& index);

		/*
		 * 读取节点数据（累加）,仅在单场调用
		 */
		void ReadNodeData();

		/*
		* 读取单元数据
		*/
		void readElementData();

        /*
        * 设置单元额外的数据
        */
        void setElementExtraData(int elementId, ElementType elementType, QString currentline);

        /*
        * 进度条显示
        */
		void setProgressBarValue(int pos);

		QString ExistRenamePhysicalName(MxFunctions::PhysicalFieldType type, const QString& name);
		QHash<MxFunctions::PhysicalFieldType,QHash<QString, QString>> _readPhyName;

		void appendMapPhysical(MxFunctions::PhysicalFieldType phyType1, int id1, MxFunctions::PhysicalFieldType type2, QString name2);

		QHash<MxFunctions::PhysicalFieldType, QHash<int, QHash<MxFunctions::PhysicalFieldType, QString>>> _mapPhysical;
	private:
		//模型数据
		ModelData::mModelData* _modeldata;

		//网格数据
		mMeshData* _meshData;

		//当前行
		QString currentline{ "" };

		//文件名字
		QString _filename;

		//存储之前的网格最大编号
		int _lastMaxMeshID;

		//存储之前的节点最大编号
		int _lastMaxNodeID;

		//节点连续id
		int _curnodenum;

		//读完单元
		quint64 _elementEndLine;

		//文件大小
		quint64 _fileSize;

		bool _isMeshFile = false;

		//单元对应部件id
		QHash<int, int> _elementIDToPartID;

		QFile _file;
		QStringList _linelist;
	};
}
