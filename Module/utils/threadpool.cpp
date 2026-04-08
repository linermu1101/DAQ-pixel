#include "threadpool.h"
#include <QDebug>

struct FunctorRunnable : public QRunnable {
    std::function<void()> fn;
    void run() override {
        if (fn) fn();
    }
};

ThreadPool::ThreadPool(QObject *parent) : QObject(parent) {
    // 根据CPU核心数设置默认线程数，保留一个核心给主线程
    int threadCount = QThread::idealThreadCount();
    m_pool.setMaxThreadCount(threadCount > 1 ? threadCount - 1 : 2);
    
    // 初始化日志限流和缓冲功能
    m_logTimer = new QTimer(this);
    connect(m_logTimer, &QTimer::timeout, this, &ThreadPool::processLogBatch);
    
    // 默认配置：启用限流，每100ms发送一批，每批最多100条
    m_logThrottleEnabled = true;
    m_logThrottleRate = 100;  // 100ms
    m_logBatchSize = 100;    // 最多100条
    
    // 启动日志批处理定时器
    m_logTimer->start(m_logThrottleRate);
}

ThreadPool::~ThreadPool() {
    m_pool.waitForDone();
    
    // 确保在析构前处理完所有剩余的日志
    if (m_logThrottleEnabled) {
        processLogBatch();
    }
    
    delete m_logTimer;
}

void ThreadPool::setMaxThreadCount(int n) {
    m_pool.setMaxThreadCount(n > 0 ? n : 1);
}

void ThreadPool::enqueue(const std::function<void()> &fn) {
    auto r = new FunctorRunnable();
    r->fn = fn;
    r->setAutoDelete(true);
    m_pool.start(r);
}

// 日志处理函数，支持限流和缓冲
void ThreadPool::logMessage(const QString &message, bool force) {
    // 不启用限流或强制发送时，直接发送
    if (!m_logThrottleEnabled || force) {
        QStringList singleLog;
        singleLog.append(message);
        emit batchLogsReady(singleLog);
        return;
    }
    
    // 检查是否为重复日志
    {   
        QMutexLocker repeatedLock(&m_repeatedLogMutex);
        // 如果是重复日志，增加计数器并返回（暂不处理）
        if (m_repeatedLogCounters.contains(message)) {
            m_repeatedLogCounters[message]++;
            return;
        }
    }
    
    // 添加到日志队列
    {   
        QMutexLocker lock(&m_logMutex);
        m_logQueue.enqueue(message);
        
        // 如果队列超过阈值，立即处理一批
        if (m_logQueue.size() >= m_logBatchSize) {
            // 异步处理，避免在锁内阻塞
            QMetaObject::invokeMethod(this, &ThreadPool::processLogBatch, Qt::QueuedConnection);
        }
    }
}

// 设置是否启用日志限流
void ThreadPool::setLogThrottleEnabled(bool enabled) {
    m_logThrottleEnabled = enabled;
    
    // 使用invokeMethod确保在定时器所属线程中操作定时器
    if (thread() != QThread::currentThread()) {
        if (enabled) {
            QMetaObject::invokeMethod(this, [this]() {
                m_logTimer->start(m_logThrottleRate);
            }, Qt::QueuedConnection);
        } else {
            QMetaObject::invokeMethod(this, [this]() {
                m_logTimer->stop();
            }, Qt::QueuedConnection);
        }
    } else {
        // 在同一线程中直接操作
        if (enabled) {
            m_logTimer->start(m_logThrottleRate);
        } else {
            m_logTimer->stop();
        }
    }
    
    // 处理所有剩余日志（可以在任何线程执行）
    processLogBatch();
}

// 设置日志限流速率
void ThreadPool::setLogThrottleRate(int msPerBatch) {
    m_logThrottleRate = msPerBatch;
    
    if (m_logThrottleEnabled) {
        // 使用invokeMethod确保在定时器所属线程中操作定时器
        if (thread() != QThread::currentThread()) {
            QMetaObject::invokeMethod(this, [this]() {
                m_logTimer->setInterval(m_logThrottleRate);
            }, Qt::QueuedConnection);
        } else {
            // 在同一线程中直接操作
            m_logTimer->setInterval(msPerBatch);
        }
    }
}

// 设置每批次最大日志数量
void ThreadPool::setLogBatchSize(int maxBatchSize) {
    m_logBatchSize = maxBatchSize;
}

// 处理日志批次，发送到主线程
void ThreadPool::processLogBatch() {
    QStringList logsToSend;
    
    // 获取当前需要发送的日志批次
    {   
        QMutexLocker lock(&m_logMutex);
        int count = 0;
        while (!m_logQueue.isEmpty() && count < m_logBatchSize) {
            logsToSend.append(m_logQueue.dequeue());
            count++;
        }
    }
    
    // 处理重复日志的计数器
    {   
        QMutexLocker repeatedLock(&m_repeatedLogMutex);
        for (auto it = m_repeatedLogCounters.begin(); it != m_repeatedLogCounters.end();) {
            if (it.value() > 1) {
                // 如果同一日志重复多次，添加一条汇总日志
                logsToSend.append(QString("[%1次重复] %2").arg(it.value()).arg(it.key()));
            }
            it = m_repeatedLogCounters.erase(it);
        }
    }
    
    // 发送批次日志
    if (!logsToSend.isEmpty()) {
        emit batchLogsReady(logsToSend);
    }
}