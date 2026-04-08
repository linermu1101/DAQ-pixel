#pragma once


#include <QObject>
#include <QDebug>
#include "singleton.h"

class Logger : public QObject, public Singleton<Logger> {
    Q_OBJECT
// 让Singleton模板可以访问Logger的私有成员
friend class Singleton<Logger>;

public:
    // 删除公共构造函数，只能通过instance()获取实例
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;
    
public:
    // 只接受一个参数的log方法，用于匹配AppCore的logMessage信号
    void log(const QString &msg);
    // 重载版本，支持级别参数
    void log(const QString &msg, const QString &level);
    
protected:
    // 保护构造函数，防止外部直接实例化
    explicit Logger(QObject *parent=nullptr);
    // 保护析构函数，允许Singleton管理生命周期
    ~Logger();


signals:
    void newLog(const QString &msg, const QString &level);
};
