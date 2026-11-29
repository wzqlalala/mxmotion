#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

//Qt
#include <QString>
#include <QStringList>
#include <QVector>

/*
* 后处理面板目录表（视口上下文恢复计划 D7，2026-11-26；面板现状盘点=PostWindow.md §9）：
* mPostInfoHub 全部 37 个面板成员各一行，键（ASCII 稳定标识，不用 objectName）+ 中文名 +
* 类别。三类：
*   Restorable 可恢复参数面板（21）——视口切换包络结束按记忆编辑态重开；
*   Tool       工具类面板（3）——动作入口/独立视口形态，不恢复，回落激活链结果；
*   Retired    入口已隐藏/走不到（13）——代码保留，不恢复。
* 唯一口径约束：新增/退役面板必须同步 PostWindow.md §9 与本表（无头用例
* PostPanelCatalogTests 锁总数与三类成员数），否则恢复与 E2E 会漂移。
*/
namespace PostWindow::mPostPanelCatalog
{
	enum class PanelClass { Restorable, Tool, Retired };

	struct Entry
	{
		const char* key;    //稳定 ASCII 键（视口记忆与 E2E 用）
		const char* name;   //中文显示名（面板按钮/树分支口径）
		PanelClass cls;
	};

	inline const QVector<Entry>& entries()
	{
		static const QVector<Entry> table = {
			//—— 可恢复 21（mPostInfoHub 编辑态重开一一对应）——
			{ "cloud",          "云图",          PanelClass::Restorable },
			{ "vectorplot",     "向量图",        PanelClass::Restorable },
			{ "deformation",    "变形控制",      PanelClass::Restorable },
			{ "isosurface",     "等值面图",      PanelClass::Restorable },
			{ "parray",         "阵列与回转",    PanelClass::Restorable },
			{ "explode",        "爆炸视图",      PanelClass::Restorable },
			{ "sectioncut",     "截面剖切",      PanelClass::Restorable },
			{ "sectionforce",   "截面力",        PanelClass::Restorable },
			{ "measure",        "测量工具",      PanelClass::Restorable },
			{ "tag",            "标签",          PanelClass::Restorable },
			{ "query",          "查询",          PanelClass::Restorable },
			{ "advancedquery",  "高级查询",      PanelClass::Restorable },
			{ "curveextract",   "曲线提取",      PanelClass::Restorable },
			{ "export",         "分析报告",      PanelClass::Restorable },
			{ "stepsequence",   "步序列",        PanelClass::Restorable },
			{ "envelope",       "包络",          PanelClass::Restorable },
			{ "linear",         "线性叠加",      PanelClass::Restorable },
			{ "scalar",         "标量运算",      PanelClass::Restorable },
			{ "streamline",     "流线图",        PanelClass::Restorable },
			{ "set",            "后处理-集合",   PanelClass::Restorable },
			{ "coordinate",     "坐标系",        PanelClass::Restorable },
			//—— 工具类 3（D10 不恢复）——
			{ "customscreenshot", "自定义截屏",  PanelClass::Tool },
			{ "customvideo",      "视频导出",    PanelClass::Tool },
			{ "compvideo",        "对比视频",    PanelClass::Tool },
			//—— 已退役 13（入口隐藏/走不到，代码保留）——
			{ "animation",        "动画",        PanelClass::Retired },
			{ "generateanimation","自定义动画",  PanelClass::Retired },
			{ "section",          "切面图",      PanelClass::Retired },
			{ "curve",            "后处理曲线",  PanelClass::Retired },
			{ "note",             "注释",        PanelClass::Retired },
			{ "path",             "路径",        PanelClass::Retired },
			{ "resultpath",       "结果路径",    PanelClass::Retired },
			{ "pathcontribution", "路径贡献量",  PanelClass::Retired },
			{ "vector",           "旧矢量图",    PanelClass::Retired },
			{ "line",             "二维线",      PanelClass::Retired },
			{ "arrow",            "二维箭头",    PanelClass::Retired },
			{ "text",             "二维文本",    PanelClass::Retired },
			{ "log",              "Log",        PanelClass::Retired },
		};
		return table;
	}

	//全部键（37）
	inline QStringList allKeys()
	{
		QStringList keys;
		for (const Entry& e : entries())
			keys << QString::fromLatin1(e.key);
		return keys;
	}

	//可恢复键全集（21；视口上下文恢复的门据入参）
	inline QStringList restorableKeys()
	{
		QStringList keys;
		for (const Entry& e : entries())
			if (e.cls == PanelClass::Restorable)
				keys << QString::fromLatin1(e.key);
		return keys;
	}

	//键是否在目录表（任意类别）
	inline bool isKnownKey(const QString& key)
	{
		return allKeys().contains(key);
	}

	//键是否可恢复
	inline bool isRestorable(const QString& key)
	{
		return restorableKeys().contains(key);
	}

	//键的中文显示名（未命中返回空串）
	inline QString displayName(const QString& key)
	{
		for (const Entry& e : entries())
			if (QString::fromLatin1(e.key) == key)
				return QString::fromUtf8(e.name);
		return QString();
	}
}
