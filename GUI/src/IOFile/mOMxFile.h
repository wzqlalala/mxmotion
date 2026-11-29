#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")
#include "miofile_global.h"

//QT
#include <QFileInfoList>
#include <set>
#include <iostream>
#include <QTextStream>

//MxFunctions
#include "mBasicEnum.h"
#include "mPhysicalFieldEnum.h"
#include "mModelStruct.h"

namespace ModelData
{
	class mModelData;
}

namespace MaterialData
{
	class mMaterialBase;
}

namespace ContactData
{
	class mContactBase;
}

namespace SetData
{
	class mSetBase;
}

namespace PropertyData
{
	class mPropertyBase;
}

class QTextStream;
class mMeshData;
class RenderPickResultData;
namespace MechIOFile
{
	class mOMxFile
	{
	public:
		/*
		* 默认构造函数
		*/
		mOMxFile();

		/*
		 * 重载构造函数
		 */
		mOMxFile(QString jobName);

		/*
		* 重载构造函数
		*/
		mOMxFile(const QString& fname, const QString& jobname);


		/*
		 * 析构函数
		 */
		~mOMxFile();

		/*
		* 写mx文件
		*/
		bool writeMxFile();

		/*
		* 获取是否成功写文件
		*/
		bool isSuccessWriteFile() = delete;

	private:
		/*
		* 写节点数据
		*/
		bool writeNodeData();

		//写节点数据
		void writeNodeData(std::map<int, int> NodeId);

		/*
		 * 写网格单元数据
		 */
		bool writeElementData();

	private:
		//数据库
		ModelData::mModelData* _modelData;
		mMeshData* _meshData;

		//写文件的文件名
		QString _outputFileName;

		//场名字
		QString _fieldName;

		//需要写文件的计算任务名称
		QString _jobName;

		//重命名集合索引
		int _index = 1;

		QFile _file;
		QTextStream _out;
	};
}
