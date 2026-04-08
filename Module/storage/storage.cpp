/******************************************************************************
 *
 * @file       storage.cpp
 * @brief      数据存储与文件写入
 *
 * @author     linermu
 * @date       2025/10/28
 * @history
 *****************************************************************************/
#include "storage.h"
#include <QFile>
#include <QDir>
#include <QImageWriter>
#include <QDebug>


Storage::Storage(QObject *parent) : QObject(parent) {}
Storage::~Storage() {}


void Storage::saveRaw(const QByteArray &raw, const QString &folder) {
    QDir dir(folder);
    if (!dir.exists()) dir.mkpath(folder);
    QString file = dir.filePath(QString::number(QDateTime::currentMSecsSinceEpoch()) + ".raw");
    QFile f(file);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(raw);
        f.close();
        emit saved(file);
    } else emit error(QString("Cannot write raw file %1").arg(file));
}


bool Storage::saveTiff(const QImage &img, const QString &path) {
    QImageWriter writer(path, "tiff");
    bool ok = writer.write(img);
    if (ok) emit saved(path); else emit error(QString("saveTiff failed %1").arg(path));
    return ok;
}
