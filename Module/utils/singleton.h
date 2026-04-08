#pragma once

#include <mutex>
#include <memory>

/**
 * @brief 线程安全的单例模式模板类
 * @tparam T 需要实现单例的类
 */
template <typename T>
class Singleton {
private:
    // 自定义删除器，能够访问protected析构函数
    struct Deleter {
        void operator()(T* ptr) const {
            if (ptr) {
                // 使用特殊方法删除，避免protected析构函数访问问题
                delete ptr;
            }
        }
    };

public:
    /**
     * @brief 获取单例实例
     * @return T* 单例实例指针
     */
    static T* instance() {
        // 双重检查锁定模式，确保线程安全
        if (!m_instance) {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (!m_instance) {
                m_instance.reset(new T());
            }
        }
        return m_instance.get();
    }

    /**
     * @brief 释放单例实例
     * 注意：通常不需要手动调用，程序结束时会自动释放
     */
    static void release() {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_instance.reset();
    }

protected:
    // 保护构造函数，防止外部直接实例化
    Singleton() = default;
    // 保护析构函数，防止外部直接删除
    ~Singleton() = default;
    // 禁止拷贝构造
    Singleton(const Singleton&) = delete;
    // 禁止赋值操作
    Singleton& operator=(const Singleton&) = delete;

private:
    // 使用自定义删除器的unique_ptr
    static std::unique_ptr<T, Deleter> m_instance;
    static std::mutex m_mutex;             // 互斥锁，保证线程安全
};

// 静态成员初始化
template <typename T>
std::unique_ptr<T, typename Singleton<T>::Deleter> Singleton<T>::m_instance = nullptr;

template <typename T>
std::mutex Singleton<T>::m_mutex;