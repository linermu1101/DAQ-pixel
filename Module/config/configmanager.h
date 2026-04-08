#pragma once


#include <QObject>
#include <QJsonObject>
#include <QSettings>
#include <QList>

// 配置项结构体定义
typedef struct {
    uint32_t addr;
    uint8_t val;
    int delayAfter; // 写入后延迟的毫秒数
} ConfigItem;


class ConfigManager : public QObject {
    Q_OBJECT
public:
    explicit ConfigManager(QObject *parent=nullptr);
    ~ConfigManager();

    // JSON配置相关
    bool load(const QString &filePath);
    bool save(const QString &filePath);
    QJsonObject config() const;
    
    // INI配置文件处理接口
    bool loadIniConfig(const QString &iniPath, QList<ConfigItem> &configItems,
                      uint32_t &arrResetAddr, uint8_t &arrResetVal,
                      uint32_t &arrStartAddr, uint8_t &arrStartVal,
                      int &startDelay, int &rows, int &cols,
                      uint32_t &perAddr1, uint8_t &perVal1,
                      uint32_t &perAddr2, uint8_t &perVal2,
                      uint32_t &perAddr3, uint8_t &perVal3,
                      uint32_t &perAddr4, uint8_t &perVal4,
                      uint32_t &commitAddr, uint8_t &commitVal,
                      uint32_t &endAddr, uint8_t &endVal, int &endDelay,
                      uint32_t &gateAddr, uint8_t &gateVal);
    
    // 十六进制转换辅助函数
    static uint32_t hexToAddr(const QString &hex);
    static uint8_t hexToByte(const QString &hex);


private:
    QJsonObject m_conf;
};
