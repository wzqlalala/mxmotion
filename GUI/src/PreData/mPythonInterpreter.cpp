//Python
#include <Python.h>
#include "mPythonInterpreter.h"
#include "mPythonAgent.h"


//MBasicFunction
#include "mOutputMessage.h"
#include "mGlobalSignals.h"
#include "mBasicEnum.h"
#include "mAppConfiguration.h"

//QT
#include <QDir>
#include <QCoreApplication>
#include <QFileInfoList>

using namespace MxFunctions;

namespace MechPreData
{
	mPythonInterpreter::mPythonInterpreter()
	{
	}

	mPythonInterpreter::~mPythonInterpreter()
	{
	}

	bool mPythonInterpreter::initPythonInterpreter()
	{
		if (!Py_IsInitialized())
		{
			return false;
		}

		//异常处理函数
		PyErr_PrintEx(1);
        
		//指定Python文件所在的文件夹

		this->execPythonCommand("import sys");
		this->execPythonCommand("print(sys.path)");
		this->execPythonCommand("import os");

		// py 目录优先级：运行目录下的 py/ 子目录，
		// 未找到则回退源码目录 src/Py（开发调试时直接使用源码脚本）
		QString pyPath = QDir::cleanPath(qApp->applicationDirPath() + "/py");
		if (!QDir(pyPath).exists())
		{
			const QString srcPyPath = QDir::cleanPath(qApp->applicationDirPath() + "/../../src/Py");
			if (QDir(srcPyPath).exists())
				pyPath = srcPyPath;
		}
		QString pyCmd = QString("sys.path.append(\"%1\")").arg(pyPath);
		this->execPythonCommand(pyCmd);

		//加载Python文件
		QDir pyDir(pyPath);
		QStringList pySuffix = { "*.py" };
		pyDir.setNameFilters(pySuffix);
		QFileInfoList pyFileInfos = pyDir.entryInfoList(pySuffix);
		const int fileCount = pyFileInfos.size();
		for (int i = 0; i < fileCount; ++i)
		{
			QFileInfo fileInfo = pyFileInfos.at(i);
			QString fileName = fileInfo.baseName();
			QString cmd = QString("import %1").arg(fileName);
			this->execPythonCommand(cmd);
		}
		return true;
	}

	bool mPythonInterpreter::execPythonCommand(QString cmd)
	{
		std::string str = cmd.toStdString();
		const char* ch = str.c_str();

		//先按表达式求值（Py_eval_input）：带返回值的命令（callAPI/查询族）把非 None
		//结果回显到信息窗——交互命令行此前只回显命令文本，PyRun_SimpleString 丢弃
		//返回值，API 失败也"无任何反应"（2026-11-26 用户真机反馈）；SyntaxError 回退
		//整段执行（语句/多行粘贴同旧行为），非语法异常走下方统一异常回显
		QString resultEcho;
		int flag = -1;
		bool evaluated = false;
		{
			PyGILState_STATE gstate = PyGILState_Ensure();
			PyObject* mainModule = PyImport_AddModule("__main__");
			PyObject* globals = mainModule ? PyModule_GetDict(mainModule) : nullptr;
			if (globals != nullptr)
			{
				PyObject* result = PyRun_String(ch, Py_eval_input, globals, globals);
				if (result != nullptr)
				{
					flag = 0;
					evaluated = true;
					if (result != Py_None)
					{
						PyObject* repr = PyObject_Repr(result);
						if (repr != nullptr)
						{
							const char* reprCStr = PyUnicode_AsUTF8(repr);
							if (reprCStr != nullptr)
							{
								resultEcho = QString::fromUtf8(reprCStr);
								if (resultEcho.size() > 2000)
									resultEcho = resultEcho.left(2000) + QStringLiteral(" ...");
							}
							Py_XDECREF(repr);
						}
						PyErr_Clear();   //Repr 次生异常不掩盖命令本身成功
					}
					Py_XDECREF(result);
				}
				else if (PyErr_ExceptionMatches(PyExc_SyntaxError))
				{
					PyErr_Clear();
					flag = PyRun_SimpleStringFlags(ch, NULL);
				}
				//非语法异常：保留 PyErr，落入下方统一取错回显
			}
			else
			{
				flag = PyRun_SimpleStringFlags(ch, NULL);
			}
			PyGILState_Release(gstate);
		}
		if (flag == -1 && !evaluated)
		{
			// 取 Python 真实异常信息输出到信息窗口（PyErr_Print 只打 stderr，VS 调试时看不到）
			QString pyErr;
			PyObject *ptype = nullptr, *pvalue = nullptr, *ptraceback = nullptr;
			PyErr_Fetch(&ptype, &pvalue, &ptraceback);
			if (ptype)
			{
				PyObject* typeStr = PyObject_Str(ptype);
				PyObject* valueStr = pvalue ? PyObject_Str(pvalue) : nullptr;
				const char* typeCStr = typeStr ? PyUnicode_AsUTF8(typeStr) : "";
				const char* valueCStr = valueStr ? PyUnicode_AsUTF8(valueStr) : "";
				pyErr = QString::fromUtf8("%1: %2").arg(typeCStr, valueCStr ? valueCStr : "");
				Py_XDECREF(typeStr);
				Py_XDECREF(valueStr);
				Py_XDECREF(ptype);
				Py_XDECREF(pvalue);
				Py_XDECREF(ptraceback);
			}
			PyErr_Clear();

			if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
			{
				mGlobalSignals::getInstance()->outputMessageSig(ErrorMessage,
					pyErr.isEmpty() ? tr("未声明的命令行:%1").arg(cmd)
					                : tr("命令执行失败:%1\n%2").arg(cmd, pyErr));
			}
			else
			{
				mGlobalSignals::getInstance()->outputMessageSig(ErrorMessage,
					pyErr.isEmpty() ? tr("Undeclared Command Line:%1").arg(cmd)
					                : tr("Command failed:%1\n%2").arg(cmd, pyErr));
			}

			return false;
		}

		// 执行成功：命令行单条执行回显到信息窗口；脚本批量执行与解释器初始化不回显
		mPythonAgent* agent = mPythonAgent::getInstance();
		if (!agent->isScriptFileRunning() && !agent->_initializing)
		{
			mGlobalSignals::getInstance()->outputMessageSig(PythonCommand, cmd);
			//表达式命令的返回值回显（">= "前缀区分命令行；失败信封一眼可见，长文本截断）
			if (!resultEcho.isEmpty())
			{
				mGlobalSignals::getInstance()->outputMessageSig(PythonCommand,
					QStringLiteral(">= ") + resultEcho);
			}
		}
		return true;
	}
}