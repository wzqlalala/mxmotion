#pragma once

#include "MotionMigration.h"
#include <QRegularExpression>
#include <QDir>
#include <QFileInfo>
#include <QCryptographicHash>
#include <cmath>

namespace MxMotionExt::Migration {

constexpr int maxBytes = 32 * 1024 * 1024;
constexpr int maxRecords = 100000;
constexpr int maxRecordBytes = 512 * 1024;

QString unquote(QString s);
QString normalized(const QString& key);
QString modelPath(const QString& key, const QString& parent);
QStringList splitList(const QString& text, const QString& delimiters=QStringLiteral(","));
bool number(QString s, double& value, double angleUnit=0);
bool fingerprint(const QString& path, InputFile& file, QString& error);
bool safeReference(const QString& baseFile, const QString& root, const QString& ref,
                   QString& resolved, QString& reason);
bool readText(const QString& name, Preview& out, QStringList& lines);
bool classifyCable(Entry& row, const QString& verb);
void indexCableRoutes(Preview& out);
void parseCommands(Preview& out, int file, const QStringList& lines, const Options& options);
void parseDataset(Preview& out, int file, const QStringList& lines, bool analysis=false);
void mapDocument(Preview& out, const Options& options);
void checkFields(Entry& row, const QString& allowed);
void checkFlags(Entry& row, const QString& allowed);
void putField(Entry& row, const QString& name, const QString& value);
QString shortName(const QString& path);
QString planCableExpansion(const Preview& input,QByteArray& program,QJsonObject& attributes);
QString verifyCableExpansion(const Preview& original,Preview& expanded,QJsonObject info);
bool isControlCommand(const QString& text);
QString titleFor(const QString& type);
} // namespace MxMotionExt::Migration
