#pragma once

#include <QObject>
#include <QThreadPool>
#include <QRunnable>
#include <functional>
#include <QMutex>
#include <QQueue>
#include <QHash>
#include <QString>
#include <QTimer>
#include "singleton.h"

class ThreadPool : public QObject, public Singleton<ThreadPool> {
    Q_OBJECT
// 让Singleton模板可以访问ThreadPool的私有成员
friend class Singleton<ThreadPool>;

public:
    // 删除公共构造函数，只能通过instance()获取实例
    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;
    
public:
    void setMaxThreadCount(int n);
    void enqueue(const std::function<void()> &fn);
    
    // 日志限流和缓冲相关功能
    void logMessage(const QString &message, bool force=false);
    void setLogThrottleEnabled(bool enabled);
    void setLogThrottleRate(int msPerBatch);
    void setLogBatchSize(int maxBatchSize);
    
signals:
    // 批量发送日志信号
    void batchLogsReady(const QStringList &logs);
    
protected:
    // 保护构造函数，防止外部直接实例化
    explicit ThreadPool(QObject *parent=nullptr);
    // 保护析构函数，允许Singleton管理生命周期
    ~ThreadPool();
    
private slots:
    // 处理日志批发送
    void processLogBatch();

private:
    QThreadPool m_pool;
    
    // 日志限流和缓冲相关成员
    QMutex m_logMutex;
    QQueue<QString> m_logQueue;
    QTimer *m_logTimer;
    bool m_logThrottleEnabled;
    int m_logThrottleRate; // 每批次间隔毫秒数
    int m_logBatchSize;   // 每批次最大日志数量
    
    // 用于跟踪重复日志的计数器
    QHash<QString, int> m_repeatedLogCounters;
    QMutex m_repeatedLogMutex;
};