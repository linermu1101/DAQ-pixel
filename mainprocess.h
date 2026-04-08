#ifndef MAINPROCESS_H
#define MAINPROCESS_H

#include <QMainWindow>
#include <QGraphicsPixmapItem>
#include <QBoxLayout>
#include <QImage>
#include <QPoint>
#include <QRect>
class AppCore;
class QLabel;
class QLineEdit;
class QPushButton;
class QComboBox;
class QCheckBox;
class QGraphicsView;
class QGraphicsScene;
class QTextEdit;
class ThreadPool;

namespace Ui {
class MainProcess;
}

class MainProcess : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainProcess(QWidget *parent = nullptr);
    ~MainProcess();

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    // UI setup
    void setupUI();
    void setupMenuBar();
    void setupToolBar();
    void setupStatusBar();
    void setupControlPanel();
    void setupImageDisplay();

    // helpers
    void handlePixelClick(int x, int y);
    
    // colorbar相关
    QImage generateColorbar(int width, int height, const QVector<int> &ticks, const QStringList &tickLabels);
    // 获取自适应刻度，完全按照MATLAB代码实现
    void getAdaptiveTicks(const QImage &image, int maxPixelVal, int minPixelVal, QVector<int> &ticks, QStringList &tickLabels);
    // 创建带有标题信息的图像
    QImage createImageWithTitle(const QImage &originalImage, const QString &imageType, int frameId, double validRatio, uint16_t fixedExpectedVal);
    // 保存图像与colorbar的方法
    void saveImageWithColorbar();
    QImage combineImageWithColorbar(const QImage &image, const QImage &colorbar);


    // UI widgets (a subset used in your provided UI)
    QWidget *centralWidget = nullptr;
    QVBoxLayout *mainLayout = nullptr;
    // 新增：左右分栏根布局与列容器
    QHBoxLayout *rootHL = nullptr;
    QWidget *leftColumn = nullptr;
    QVBoxLayout *leftColumnLayout = nullptr;
    QWidget *rightColumn = nullptr;
    QVBoxLayout *rightColumnLayout = nullptr;

    // status bar widgets
    QLabel *pixelValueLabel = nullptr;
    QLabel *zoomStatusLabel = nullptr;
    QLabel *fpsStatusLabel = nullptr; // 帧率显示标签
    QTimer *fpsUpdateTimer = nullptr; // 用于更新帧率显示的定时器

    // control panel widgets
    QPushButton *resetButton = nullptr;
    QPushButton *gateButton = nullptr;
    QPushButton *workDebugButton = nullptr;
    QPushButton *collectButton = nullptr;
    QPushButton *writeConfigButton = nullptr;
    QPushButton *writeBoardConfigButton = nullptr;
    QPushButton *writeUdpDataButton = nullptr; // 新按钮：写入UDP数据
    QPushButton *viewFrameButton = nullptr; // 查看指定帧按钮
    QPushButton *accumulateFramesButton = nullptr; // 多帧累积按钮
    QComboBox *modeSelectComboBox = nullptr; // 工作/调试模式选择下拉框
    
    // 采集相关变量
    int m_targetFrameCount = 0; // 目标采集帧数
    int m_currentFrameCount = 0; // 当前已采集帧数
    int m_currentDisplayFrameId = -1; // 当前显示的帧ID
    QLineEdit *testCounterEdit = nullptr;

    QLineEdit *vth1Dac[4];
    QLineEdit *vth2Dac[4];
    QLineEdit *vthTestEdit = nullptr;
    QComboBox *digitalTestPattern = nullptr;
    QLineEdit *ldacVth1Edit = nullptr;
    QLineEdit *ldacVth2Edit = nullptr;
    QComboBox *polComboBox = nullptr;
    QCheckBox *calEnableCheck = nullptr;

    // network inputs
    QLineEdit *ipEdit = nullptr;

    // image widgets
    QGraphicsView *graphicsView = nullptr;
    QGraphicsScene *graphicsScene = nullptr;
    QGraphicsPixmapItem *pixmapItem = nullptr;
    QLabel *vth1ImageLabel = nullptr;
    QLabel *vth1ColorbarLabel = nullptr; // 通道1颜色条标签
    QLabel *vth2ImageLabel = nullptr;
    QLabel *vth2ColorbarLabel = nullptr; // 通道2颜色条标签
    QLabel *currentModeLabel = nullptr; // 添加当前模式显示标签
    QLabel *connectionStatusLabel = nullptr; // 连接状态显示标签
    QLabel *rubberBandLabel = nullptr;
    
    // 缩放和像素数据支持
    QImage originalImage; // 单通道模式下的图像
    QImage channelAImage; // 双通道模式下的A通道图像
    QImage channelBImage; // 双通道模式下的B通道图像
    
    // colorbar相关成员变量
    QVector<uint16_t> m_currentTicks; // 当前的刻度值
    QStringList m_currentTickLabels; // 当前的刻度标签
    
    // 多帧累积相关变量
    QImage accumulatedChannelA; // 累积后的A通道图像
    QImage accumulatedChannelB; // 累积后的B通道图像
    QVector<QVector<uint32_t>> integralAData32; // A通道的32位积分数据
    QVector<QVector<uint32_t>> integralBData32; // B通道的32位积分数据
    QRect currentZoomRect; // 当前缩放区域
    bool isZoomed = false; // 是否处于缩放状态
    
    // 鼠标拖动支持
    bool isDragging = false;
    QPoint dragStartPos;
    QRect rubberBandRect;

    // log widgets
    QTextEdit *logTextEdit = nullptr;
    QPushButton *clearLogButton = nullptr;
    
    // toolbar actions
    QAction *connectAction = nullptr;

    // core
    class AppCore *core = nullptr;
    ThreadPool *pool = nullptr;

private slots:
    // 按钮点击事件
    void onResetClicked();
    void onGateClicked();
    void onWorkDebugClicked();
    void onCollectClicked();
    void onWriteConfigClicked();
    void onWriteBoardConfigClicked();
    void onWriteUdpDataClicked(); // 新槽函数：写入UDP数据
    void onViewFrameClicked(); // 查看指定帧槽函数
    void onAccumulateFramesClicked(); // 多帧累积槽函数
    void onConnectDeviceClicked();
    void onDisconnectDeviceClicked();
    void onClearLogClicked();
    // colorbar数据更新槽函数
    void onColorbarDataUpdated(const QVector<uint16_t> &ticks, const QStringList &labels);
    void resetFrameCounter(); // 重置帧数计数器

    // AppCore callbacks
    void onFrameUpdated(const QImage &img, int frameId, double validRatio, uint16_t fixedExpectedVal); // 单通道图像更新
    void onDualFrameUpdated(const QImage &channelA, const QImage &channelB, int frameId, double validRatioA, double validRatioB, uint16_t fixedExpectedVal, uint16_t maxPixelVal = 4095, uint16_t minPixelVal = 0, const QVector<uint16_t> &ticksA = QVector<uint16_t>(), const QStringList &labelsA = QStringList(), const QVector<uint16_t> &ticksB = QVector<uint16_t>(), const QStringList &labelsB = QStringList()); // 双通道图像更新
    void onLogMessage(const QString &msg);
    void handleLabelPixelClick(QObject *labelObj, const QPoint &labelPos);
    QPoint mapLabelToImagePoint(QLabel *label, const QPoint &labelPos);
    QRect mapLabelToImage(QObject *labelObj, const QRect &labelRect);
    void zoomToRegion(const QRect &imageRegion);
    void resetZoom();
    void updateImageDisplay(const QImage &image, bool updateColorbar = true);
    void showImageContextMenu(const QPoint &pos);
    void updateConnectionStatus(bool connected); // 更新连接状态显示
    void onIniConfigApplied(bool success);

};  

#endif // MAINPROCESS_H

