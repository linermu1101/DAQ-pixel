/******************************************************************************
 *
 * @file       configmanager.cpp
 * @brief      配置加载、保存与参数管理
 *
 * @author     linermu
 * @date       2025/10/28
 * @history
 *****************************************************************************/
#include "configmanager.h"
#include <QFile>
#include <QJsonDocument>
#include <QDir>
#include <QDebug>


ConfigManager::ConfigManager(QObject *parent) : QObject(parent) {}
ConfigManager::~ConfigManager() {}


bool ConfigManager::load(const QString &filePath) {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    if (doc.isObject()) { m_conf = doc.object(); return true; }
    return false;
}


bool ConfigManager::save(const QString &filePath) {
    QFile f(filePath);
    if (!f.open(QIODevice::WriteOnly)) return false;
    QJsonDocument doc(m_conf);
    f.write(doc.toJson());
    f.close();
    return true;
}


QJsonObject ConfigManager::config() const { return m_conf; }


bool ConfigManager::loadIniConfig(const QString &iniPath, QList<ConfigItem> &configItems,
                               uint32_t &arrResetAddr, uint8_t &arrResetVal,
                               uint32_t &arrStartAddr, uint8_t &arrStartVal,
                               int &startDelay, int &rows, int &cols,
                               uint32_t &perAddr1, uint8_t &perVal1,
                               uint32_t &perAddr2, uint8_t &perVal2,
                               uint32_t &perAddr3, uint8_t &perVal3,
                               uint32_t &perAddr4, uint8_t &perVal4,
                               uint32_t &commitAddr, uint8_t &commitVal,
                               uint32_t &endAddr, uint8_t &endVal, int &endDelay,
                               uint32_t &gateAddr, uint8_t &gateVal)
{
    QString path = iniPath;
    if (!QFile::exists(path)) {
        path = QDir::current().filePath("configure.ini");
        if (!QFile::exists(path)) {
            qDebug() << "configure.ini not found:" << iniPath;
            return false;
        }
    }

    QSettings s(path, QSettings::IniFormat);
    
    // 清空配置项列表
    configItems.clear();

    // ChipReset
    s.beginGroup("ChipReset");
    arrResetAddr = hexToAddr(s.value("addr", "0x00000003").toString());
    arrResetVal = hexToByte(s.value("val", "0x01").toString());
    int chipDelay = s.value("delay_ms", 500).toInt();
    configItems.append({arrResetAddr, arrResetVal, chipDelay});
    s.endGroup();

    // ConfigReset
    s.beginGroup("ConfigReset");
    uint32_t cfgAddr = hexToAddr(s.value("addr", "0x00000001").toString());
    uint8_t cfgVal = hexToByte(s.value("val", "0x01").toString());
    int cfgDelay = s.value("delay_ms", 100).toInt();
    configItems.append({cfgAddr, cfgVal, cfgDelay});
    s.endGroup();

    // DAC sequence
    s.beginGroup("DAC");
    for (int i=1; ; ++i) {
        QString ak = QString("addr%1").arg(i);
        QString vk = QString("val%1").arg(i);
        if (!s.contains(ak) || !s.contains(vk)) break;
        uint32_t a = hexToAddr(s.value(ak).toString());
        uint8_t v = hexToByte(s.value(vk).toString());
        configItems.append({a, v, 0}); // DAC写入后不需要额外延迟
    }
    s.endGroup();

    // DAC commit
    s.beginGroup("DacCommit");
    uint32_t dacCommitAddr = hexToAddr(s.value("addr", "0x0001001F").toString());
    uint8_t dacCommitVal = hexToByte(s.value("val", "0x01").toString());
    configItems.append({dacCommitAddr, dacCommitVal, 0});
    s.endGroup();

    // Array config - 准备数组配置参数
    s.beginGroup("Array");
    rows = s.value("rows", 128).toInt();
    cols = s.value("cols", 24).toInt();
    arrResetAddr = hexToAddr(s.value("reset_addr", "0x0002001F").toString());
    arrResetVal = hexToByte(s.value("reset_val", "0x00").toString());
    arrStartAddr = hexToAddr(s.value("start_addr", "0x0002001F").toString());
    arrStartVal = hexToByte(s.value("start_val", "0x02").toString());
    startDelay = s.value("start_delay_ms", 150).toInt();
    perAddr1 = hexToAddr(s.value("per_pixel_addr1", "0x00020003").toString());
    perVal1 = hexToByte(s.value("per_pixel_val1", "0x00").toString());
    perAddr2 = hexToAddr(s.value("per_pixel_addr2", "0x00020004").toString());
    perVal2 = hexToByte(s.value("per_pixel_val2", "0x00").toString());
    perAddr3 = hexToAddr(s.value("per_pixel_addr3", "0x00020005").toString());
    perVal3 = hexToByte(s.value("per_pixel_val3", "0x00").toString());
    perAddr4 = hexToAddr(s.value("per_pixel_addr4", "0x00020006").toString());
    perVal4 = hexToByte(s.value("per_pixel_val4", "0x00").toString());
    commitAddr = hexToAddr(s.value("commit_addr", "0x0002001F").toString());
    commitVal = hexToByte(s.value("commit_val", "0x03").toString());
    endAddr = hexToAddr(s.value("end_addr", "0x0002001F").toString());
    endVal = hexToByte(s.value("end_val", "0x00").toString());
    endDelay = s.value("end_delay_ms", 50).toInt();
    s.endGroup();

    // Gate
    s.beginGroup("Gate");
    gateAddr = hexToAddr(s.value("addr", "0x00000002").toString());
    gateVal = hexToByte(s.value("val", "0x01").toString());
    s.endGroup();

    return true;
}


uint32_t ConfigManager::hexToAddr(const QString &hex)
{
    QString t = hex.trimmed();
    if (t.startsWith("0x", Qt::CaseInsensitive)) t = t.mid(2);
    bool ok = false;
    uint32_t a = t.toUInt(&ok, 16);
    return a;
}


uint8_t ConfigManager::hexToByte(const QString &hex)
{
    QString t = hex.trimmed();
    if (t.startsWith("0x", Qt::CaseInsensitive)) t = t.mid(2);
    bool ok = false;
    uint v = t.toUInt(&ok, 16);
    return static_cast<uint8_t>(ok ? v : 0);
}
