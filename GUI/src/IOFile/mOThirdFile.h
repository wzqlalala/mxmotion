#pragma once
#include "miofile_global.h"
#include "mIOEnum.h"
#include "mBasicEnum.h"

//QT
#include <QThread>

namespace MechIOFile
{
	class mOMxFile;
	class MIOFILE_EXPORT mOThirdFile : public QThread
	{
		Q_OBJECT

	public:
		/*
		* 默认构造函数
		*/
		mOThirdFile(const QString& filename);

		/*
		* 重载构造函数
		*/
		mOThirdFile(const QString& filename, const QString& jobname);

		/*
		* 析构函数
		*/
		~mOThirdFile();

		/*
		* 是否写入成功
		*/
		bool isWriteSuccess();

		/*
		* 获取文件名
		*/
		QString getOutFilePath();

	private:
		/*
		* 重载run函数
		*/
		void run() override;

	signals:
		/*
		* 发送信号，反馈文件写入错误情况
		*/
		void writeFileErrorSig(MechCommon::IOFileErrorType type = MechCommon::UnknownError);

		/*
		* 发送信号，反馈文件写入成功情况
		*/
		void writeFileSuccessSig(const QString& name);

	private:
		//写入的文件名
		QString _fileName;

		//任务名
		QString _jobName;

		//是否导出成功
		bool _isSuccessWrite;

		//场的名称
		QString _fieldName;

		//写入mx文件(隐式模块)
		mOMxFile* _mxFile;
	};
}