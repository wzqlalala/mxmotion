#include "mOThirdFile.h"
#include "mOMxFile.h"


//QT
#include <QCoreApplication>
#include <QFileInfo>

namespace MechIOFile
{
	mOThirdFile::mOThirdFile(const QString& filename) :_fileName(filename)
	{
		_isSuccessWrite = false;
		_mxFile = nullptr;
	}

	mOThirdFile::mOThirdFile(const QString& filename, const QString& jobname) : _fileName(filename), _jobName(jobname)
	{
		_isSuccessWrite = false;
		_mxFile = nullptr;
	}

	mOThirdFile::~mOThirdFile()
	{
		if (_mxFile != nullptr)
		{
			delete _mxFile;
			_mxFile = nullptr;
		}
	}

	bool mOThirdFile::isWriteSuccess()
	{
		return _isSuccessWrite;
	}

	QString mOThirdFile::getOutFilePath()
	{
		return _fileName;
	}

	void mOThirdFile::run()
	{
		//判断文件是否存在
		QFileInfo finfo(_fileName);

		//判断分析模块
		bool iswrite = false;

		//判断文件类型
		QString fsuffix = finfo.suffix();
		if (fsuffix == QString("mx"))
		{
			_mxFile = new mOMxFile(_fileName, _jobName);
			iswrite = _mxFile->writeMxFile();
		}

		if (iswrite)
		{
			emit writeFileSuccessSig(_fileName);
			_isSuccessWrite = true;
		}
	}
}