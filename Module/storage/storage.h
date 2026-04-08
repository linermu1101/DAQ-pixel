#include <QObject>
#include <QImage>


class Storage : public QObject {
    Q_OBJECT
public:
    explicit Storage(QObject *parent=nullptr);
    ~Storage();


    void saveRaw(const QByteArray &raw, const QString &folder);
    bool saveTiff(const QImage &img, const QString &path);


signals:
    void saved(const QString &path);
    void error(const QString &msg);
};
