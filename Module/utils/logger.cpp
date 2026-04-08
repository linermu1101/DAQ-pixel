/******************************************************************************
 *
 * @file       logger.cpp
 * @brief      日志工具与输出
 *
 * @author     linermu
 * @date       2025/10/28
 * @history
 *****************************************************************************/
#include "logger.h"

Logger::Logger(QObject *parent) : QObject(parent) {}
Logger::~Logger() {}
void Logger::log(const QString &msg) {
    // 默认级别为INFO
    log(msg, "INFO");
}

void Logger::log(const QString &msg, const QString &level) {
    qDebug() << level << msg; 
    emit newLog(msg, level); 
}
