/******************************************************************************
 *
 * @file       mainprocess.cpp
 * @brief      上位机主进程
 *
 * @author     linermu
 * @date       2025/10/28
 * @history
 *****************************************************************************/
#include "mainprocess.h"
#include "appcore.h"
#include "Module/utils/threadpool.h"
#include <cmath>

#include <QApplication>
#include <QMessageBox>
#include <QPixmap>
#include <QPainter>
#include <QMouseEvent>
#include <QTimer>
#include <QGroupBox>
#include <QGridLayout>
#include <QGraphicsView>
#include <QGraphicsScene>
#include <QGraphicsPixmapItem>
#include <QLabel>
#include <QPushButton>
#include <QLineEdit>
#include <QComboBox>
#include <QCheckBox>
#include <QStatusBar>
#include <algorithm>  // 用于std::sort
#include <QToolBar>
#include <QMenuBar>
#include <QTextEdit>
#include <QDebug>
#include <QHBoxLayout>
#include <QFile>
#include <QDir>
#include <QInputDialog>
#include <QSpinBox>
#include <QListWidget>

// 统一的colorbar尺寸常量
const int DEFAULT_COLORBAR_WIDTH = 60;
const int DEFAULT_COLORBAR_HEIGHT = 300;
const int MAX_14BIT = 16383;

MainProcess::MainProcess(QWidget *parent)
    : QMainWindow(parent)
{
    // create core
    core = new AppCore(this);
    // 使用ThreadPool单例，不再创建新实例
    pool = ThreadPool::instance();
    // 确保线程池使用串行执行以保证设备指令顺序
    pool->setMaxThreadCount(1);



    setupUI();
    setupMenuBar();
    setupToolBar();
    setupStatusBar();

    // connect core signals with updated parameters
    connect(core, &AppCore::frameReady, this, &MainProcess::onFrameUpdated);
    // 连接双通道图像就绪信号，支持传递帧ID、有效占比和预期值
    connect(core, &AppCore::dualFrameReady, this, &MainProcess::onDualFrameUpdated);
    connect(core, &AppCore::logMessage, this, &MainProcess::onLogMessage);
    // 连接配置文件写入完成信号
    connect(core, &AppCore::iniConfigApplied, this, &MainProcess::onIniConfigApplied);
    // 连接采集完成信号
    connect(core, &AppCore::acquisitionCompleted, this, [this](int totalFrames) {
        statusBar()->showMessage(QString("数据采集已完成，实际采集帧数: %1").arg(totalFrames));
        if (collectButton) {
            collectButton->setStyleSheet("QPushButton { background-color: #4CAF50; color: white; } ");
            collectButton->setText("采集");
        }
    });
    // 注意：colorbar数据现在通过dualFrameReady信号一起传递，不再需要单独的colorbarDataReady信号
}

MainProcess::~MainProcess()
{
}

void MainProcess::setupUI()
{
    setWindowTitle("像素探测器上位机 - 无锡鉴微华芯科技有限公司");

    // 设置窗口图标，用于任务栏显示
    QString iconPath = QCoreApplication::applicationDirPath() + "/IcoResources/huaxin.png";
    if (QFile::exists(iconPath)) {
        QIcon windowIcon(iconPath);
        setWindowIcon(windowIcon);
    } else {
        // 备用路径
        iconPath = QCoreApplication::applicationDirPath() + "/huaxin.png";
        if (QFile::exists(iconPath)) {
            QIcon windowIcon(iconPath);
            setWindowIcon(windowIcon);
        }
    }

    centralWidget = new QWidget(this);
    setCentralWidget(centralWidget);

    // 设置窗口最小尺寸，确保所有控件都能完全显示
    setMinimumSize(1600, 900);

    // 顶层垂直布局
    mainLayout = new QVBoxLayout(centralWidget);
    mainLayout->setSpacing(10); // 设置主布局间距
    mainLayout->setContentsMargins(10, 10, 10, 10); // 设置主布局边距

    // 添加顶部的标题区域，包含logo和公司名称
    QHBoxLayout *titleLayout = new QHBoxLayout();

    // logo标签（靠左显示）
    QLabel *logoLabel = new QLabel();
    QString logoPath = QCoreApplication::applicationDirPath() + "/huaxin1.png";
    if (QFile::exists(logoPath)) {
        QPixmap logoPixmap(logoPath);
        // 缩放图像以适应标签，保持宽高比
        int maxWidth = 500;
        int maxHeight = 100;
        logoPixmap = logoPixmap.scaled(maxWidth, maxHeight, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        logoLabel->setPixmap(logoPixmap);
    }
    logoLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    logoLabel->setMinimumHeight(100);
    titleLayout->addWidget(logoLabel);

    // 添加弹簧，使右侧保持空白
    titleLayout->addStretch();

    // 将标题布局添加到主布局
    mainLayout->addLayout(titleLayout);

    rootHL = new QHBoxLayout();
    rootHL->setSpacing(15); // 设置左右分栏间距

    leftColumn = new QWidget();
    leftColumnLayout = new QVBoxLayout(leftColumn);
    leftColumnLayout->setSpacing(10); // 设置左侧列内间距

    rightColumn = new QWidget();
    rightColumnLayout = new QVBoxLayout(rightColumn);
    rightColumnLayout->setSpacing(10); // 设置右侧列内间距

    // 先构建控制面板（左侧）与图像显示（右侧）
    setupControlPanel();
    setupImageDisplay();

    // 左侧再添加日志输出
    QGroupBox *logGroup = new QGroupBox("日志输出");
    QVBoxLayout *logLayout = new QVBoxLayout(logGroup);
    QHBoxLayout *logControlsLayout = new QHBoxLayout();
    clearLogButton = new QPushButton("清空日志");
    // 连接清空日志按钮的信号到槽函数
    connect(clearLogButton, &QPushButton::clicked, this, &MainProcess::onClearLogClicked);
    logControlsLayout->addStretch();
    logControlsLayout->addWidget(clearLogButton);
    logLayout->addLayout(logControlsLayout);

    logTextEdit = new QTextEdit();
    logTextEdit->setReadOnly(true);
    logTextEdit->setMinimumHeight(160);
    logLayout->addWidget(logTextEdit);
    leftColumnLayout->addWidget(logGroup);

    // 左右分栏加入根水平布局，调整比例为1:1，让左侧有更多空间
    rootHL->addWidget(leftColumn, 1);
    rootHL->addWidget(rightColumn, 1);
    mainLayout->addLayout(rootHL);
}

void MainProcess::setupMenuBar()
{
    QMenu *fileMenu = menuBar()->addMenu("文件");
    QAction *loadConfigAction = fileMenu->addAction("加载配置");
    QAction *saveConfigAction = fileMenu->addAction("保存配置");
    fileMenu->addSeparator();
    QAction *exitAction = fileMenu->addAction("退出");
    connect(exitAction, &QAction::triggered, this, &QMainWindow::close);

    QMenu *viewMenu = menuBar()->addMenu("视图");
    viewMenu->addAction("重置视图");
    viewMenu->addAction("全屏显示");
    QAction *resetZoomAction = viewMenu->addAction("重置缩放");
    connect(resetZoomAction, &QAction::triggered, this, &MainProcess::resetZoom);

    QMenu *helpMenu = menuBar()->addMenu("帮助");
    helpMenu->addAction("用户手册");
    helpMenu->addSeparator();
    helpMenu->addAction("关于");
}

void MainProcess::setupToolBar()
{
    QToolBar *mainToolBar = addToolBar("主工具栏");
    connectAction = mainToolBar->addAction("连接设备");
    connect(connectAction, &QAction::triggered, this, &MainProcess::onConnectDeviceClicked);
    mainToolBar->addSeparator();
    mainToolBar->addAction("保存图像");
}

void MainProcess::setupStatusBar()
{
    statusBar()->showMessage("系统就绪 - 等待连接设备");

    // 添加状态栏图标
    QString iconPath = QCoreApplication::applicationDirPath() + "/huaxin.png";
    if (QFile::exists(iconPath)) {
        QLabel *statusIconLabel = new QLabel(this);
        QPixmap iconPixmap(iconPath);
        // 调整图标大小为合适尺寸
        QPixmap scaledPixmap = iconPixmap.scaled(24, 24, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        statusIconLabel->setPixmap(scaledPixmap);
        statusIconLabel->setAlignment(Qt::AlignVCenter);
        statusBar()->addPermanentWidget(statusIconLabel);
    }

    pixelValueLabel = new QLabel("像素值: --");
    zoomStatusLabel = new QLabel("缩放状态: 原始");
    statusBar()->addPermanentWidget(pixelValueLabel);
    statusBar()->addPermanentWidget(zoomStatusLabel);
}

void MainProcess::setupControlPanel()
{
    QGroupBox *controlGroup = new QGroupBox("探测器控制");
    controlGroup->setMinimumWidth(500); // 设置最小宽度
    QHBoxLayout *controlHL = new QHBoxLayout(controlGroup);
    controlHL->setSpacing(15); // 增加左右分栏间距
    controlHL->setContentsMargins(15, 15, 15, 15); // 增加内边距

    // 左侧：操作按钮列
    QWidget *leftPane = new QWidget();
    QVBoxLayout *leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setAlignment(Qt::AlignTop);
    leftLayout->setSpacing(8); // 增加按钮间距

    // 创建按钮并设置统一的最小宽度
    resetButton = new QPushButton("复位");
    resetButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed); // 设置水平方向可拉伸

    gateButton = new QPushButton("GATE");
    gateButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    workDebugButton = new QPushButton("工作/调试");
    workDebugButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    collectButton = new QPushButton("采集");
    collectButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    collectButton->setDisabled(true); // 初始禁用

    // writeConfigButton = new QPushButton("写入配置文件");
    // writeConfigButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    // writeBoardConfigButton = new QPushButton("写入面板配置文件");
    // writeBoardConfigButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    writeUdpDataButton = new QPushButton("写入配置信息");
    writeUdpDataButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    // 添加按钮和垂直间隔，使布局更美观
    leftLayout->addWidget(resetButton);
    leftLayout->addSpacerItem(new QSpacerItem(20, 20, QSizePolicy::Minimum, QSizePolicy::Fixed));
    // leftLayout->addWidget(gateButton);
    // leftLayout->addSpacerItem(new QSpacerItem(20, 20, QSizePolicy::Minimum, QSizePolicy::Fixed));
    // leftLayout->addWidget(workDebugButton);
    // leftLayout->addSpacerItem(new QSpacerItem(20, 20, QSizePolicy::Minimum, QSizePolicy::Fixed));
    leftLayout->addWidget(collectButton);
    leftLayout->addSpacerItem(new QSpacerItem(20, 20, QSizePolicy::Minimum, QSizePolicy::Fixed));
    // leftLayout->addWidget(writeConfigButton);
    // leftLayout->addSpacerItem(new QSpacerItem(20, 20, QSizePolicy::Minimum, QSizePolicy::Fixed));
    // leftLayout->addWidget(writeBoardConfigButton);
    // leftLayout->addSpacerItem(new QSpacerItem(20, 20, QSizePolicy::Minimum, QSizePolicy::Fixed));
    leftLayout->addWidget(writeUdpDataButton);
    leftLayout->addSpacerItem(new QSpacerItem(20, 20, QSizePolicy::Minimum, QSizePolicy::Fixed));

    // 添加查看指定帧按钮
    viewFrameButton = new QPushButton("查看指定帧");
    viewFrameButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    leftLayout->addWidget(viewFrameButton);
    leftLayout->addSpacerItem(new QSpacerItem(20, 20, QSizePolicy::Minimum, QSizePolicy::Fixed));

    // 添加多帧累积按钮
    accumulateFramesButton = new QPushButton("多帧计数值累积");
    accumulateFramesButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    leftLayout->addWidget(accumulateFramesButton);
    //leftLayout->addSpacerItem(new QSpacerItem(20, 20, QSizePolicy::Minimum, QSizePolicy::Fixed));//客户电脑布局和我的电脑的布局不一样

    // 添加连接状态指示区域
    QWidget *statusIndicatorWidget = new QWidget();
    QVBoxLayout *statusIndicatorLayout = new QVBoxLayout(statusIndicatorWidget);

    QLabel *statusTitleLabel = new QLabel("连接状态:");
    statusTitleLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    statusTitleLabel->setAlignment(Qt::AlignCenter);
    statusTitleLabel->setFont(QFont(statusTitleLabel->font().family(), statusTitleLabel->font().pointSize() - 1));
    statusTitleLabel->setWordWrap(true); // 启用文本换行
    statusIndicatorLayout->addWidget(statusTitleLabel);

    // 创建连接状态指示圆圈并调大尺寸
    connectionStatusLabel = new QLabel("");
    connectionStatusLabel->setPixmap(QPixmap(40, 40)); // 调大到40x40像素
    connectionStatusLabel->setMinimumSize(40, 40);
    connectionStatusLabel->setMaximumSize(40, 40);
    connectionStatusLabel->setAlignment(Qt::AlignCenter);
    statusIndicatorLayout->addWidget(connectionStatusLabel, 0, Qt::AlignCenter);

    leftLayout->addWidget(statusIndicatorWidget, 0, Qt::AlignCenter);

    // 连接查看指定帧按钮的信号和槽
    connect(viewFrameButton, &QPushButton::clicked, this, &MainProcess::onViewFrameClicked);

    // 连接多帧累积按钮的信号和槽
    connect(accumulateFramesButton, &QPushButton::clicked, this, &MainProcess::onAccumulateFramesClicked);
    leftLayout->addStretch();

    // 右侧：网络与参数配置
    QWidget *rightPane = new QWidget();
    QGridLayout *rightLayout = new QGridLayout(rightPane);
    rightLayout->setSpacing(10); // 增加网格间距
    rightLayout->setVerticalSpacing(12); // 增加垂直间距
    rightLayout->setAlignment(Qt::AlignTop); // 顶部对齐
    // 设置列的伸缩因子，确保标签所在的列能够自适应宽度
    rightLayout->setColumnStretch(0, 1); // 标签列
    rightLayout->setColumnStretch(1, 1); // 输入框列
    rightLayout->setColumnStretch(2, 1); // 其他列
    rightLayout->setColumnStretch(3, 1); // 其他列
    int row = 0;

// 创建参数标签
    QLabel *ipLabel = new QLabel("设备IP:");
    ipLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred); // 设置水平方向可拉伸
    ipLabel->setMinimumWidth(80);
    ipLabel->setFont(QFont(ipLabel->font().family(), ipLabel->font().pointSize() - 1));
    ipLabel->setWordWrap(true); // 启用文本换行
    rightLayout->addWidget(ipLabel, row, 0);
    ipEdit = new QLineEdit();
    ipEdit->setPlaceholderText("例如: 192.168.10.16 或 127.0.0.1");
    ipEdit->setText("127.0.0.1");
    ipEdit->setMinimumWidth(150);
    ipEdit->setMaximumWidth(200);
    rightLayout->addWidget(ipEdit, row, 1, 1, 2);
    row++;

    // Vth1_dac
    QLabel *vth1Label = new QLabel("Vth1_dac<0-3>:");
    vth1Label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    vth1Label->setMinimumWidth(80);
    vth1Label->setFont(QFont(vth1Label->font().family(), vth1Label->font().pointSize() - 1));
    vth1Label->setWordWrap(true); // 启用文本换行
    rightLayout->addWidget(vth1Label, row, 0);
    for (int i = 0; i < 4; i++) {
        vth1Dac[i] = new QLineEdit();
        vth1Dac[i]->setPlaceholderText("XX");
        vth1Dac[i]->setMinimumWidth(70);
        vth1Dac[i]->setMaximumWidth(80);
        vth1Dac[i]->setText("110");
        vth1Dac[i]->setAlignment(Qt::AlignCenter);
        rightLayout->addWidget(vth1Dac[i], row, i + 1);
    }
    row++;

    // Vth2_dac
    row++;
    QLabel *vth2Label = new QLabel("Vth2_dac<0-3>:");
    vth2Label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    vth2Label->setMinimumWidth(80);
    vth2Label->setFont(QFont(vth2Label->font().family(), vth2Label->font().pointSize() - 1));
    vth2Label->setWordWrap(true); // 启用文本换行
    rightLayout->addWidget(vth2Label, row, 0);
    for (int i = 0; i < 4; i++) {
        vth2Dac[i] = new QLineEdit();
        vth2Dac[i]->setPlaceholderText("XX");
        vth2Dac[i]->setMinimumWidth(70);
        vth2Dac[i]->setMaximumWidth(80);
        vth2Dac[i]->setText("110");
        vth2Dac[i]->setAlignment(Qt::AlignCenter);
        rightLayout->addWidget(vth2Dac[i], row, i + 1);
    }
// Vth_test
    row++;
    QLabel *vthTestLabel = new QLabel("Vth_test:");
    vthTestLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    vthTestLabel->setMinimumWidth(80);
    vthTestLabel->setFont(QFont(vthTestLabel->font().family(), vthTestLabel->font().pointSize() - 1));
    vthTestLabel->setWordWrap(true); // 启用文本换行
    rightLayout->addWidget(vthTestLabel, row, 0);
    vthTestEdit = new QLineEdit();
    vthTestEdit->setPlaceholderText("XX");
    vthTestEdit->setMinimumWidth(70);
    vthTestEdit->setMaximumWidth(80);
    vthTestEdit->setText("110");
    vthTestEdit->setAlignment(Qt::AlignCenter);
    rightLayout->addWidget(vthTestEdit, row, 1);

    QLabel *digitalTestLabel = new QLabel("数字测试码型:");
    digitalTestLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    digitalTestLabel->setMinimumWidth(100);
    digitalTestLabel->setFont(QFont(digitalTestLabel->font().family(), digitalTestLabel->font().pointSize() - 1));
    digitalTestLabel->setWordWrap(true); // 启用文本换行
    rightLayout->addWidget(digitalTestLabel, row, 2);
    digitalTestPattern = new QComboBox();
    digitalTestPattern->addItem("0x00");
    digitalTestPattern->addItem("0x08");
    digitalTestPattern->addItem("0x09");
    digitalTestPattern->addItem("0x0A");
    digitalTestPattern->addItem("0x0B");
    digitalTestPattern->setCurrentIndex(0);
    digitalTestPattern->setMinimumWidth(80);
    digitalTestPattern->setMaximumWidth(100);
    rightLayout->addWidget(digitalTestPattern, row, 3);
    row++;

    // 添加当前模式显示
    QLabel *currentModeTitleLabel = new QLabel("当前模式:");
    currentModeTitleLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    currentModeTitleLabel->setMinimumWidth(80);
    currentModeTitleLabel->setFont(QFont(currentModeTitleLabel->font().family(), currentModeTitleLabel->font().pointSize() - 1));
    currentModeTitleLabel->setWordWrap(true); // 启用文本换行
    rightLayout->addWidget(currentModeTitleLabel, row, 0);
    currentModeLabel = new QLabel("未设置");
    currentModeLabel->setStyleSheet("QLabel { border: 1px solid #ccc; padding: 5px; background-color: #f5f5f5; }");
    currentModeLabel->setMinimumWidth(200);
    currentModeLabel->setMaximumWidth(300);
    currentModeLabel->setFont(QFont(currentModeLabel->font().family(), currentModeLabel->font().pointSize() - 1));
    rightLayout->addWidget(currentModeLabel, row, 1, 1, 2);

    // 初始为红色（断开状态）
    updateConnectionStatus(false);
    row++;

    QLabel *ldacVth1Label = new QLabel("LDAC_Vth1:");
    ldacVth1Label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    ldacVth1Label->setMinimumWidth(80);
    ldacVth1Label->setFont(QFont(ldacVth1Label->font().family(), ldacVth1Label->font().pointSize() - 1));
    ldacVth1Label->setWordWrap(true); // 启用文本换行
    rightLayout->addWidget(ldacVth1Label, row, 0);
    ldacVth1Edit = new QLineEdit();
    ldacVth1Edit->setPlaceholderText("XX");
    ldacVth1Edit->setMinimumWidth(70);
    ldacVth1Edit->setMaximumWidth(80);
    ldacVth1Edit->setText("0");
    ldacVth1Edit->setAlignment(Qt::AlignCenter);
    rightLayout->addWidget(ldacVth1Edit, row, 1);

    QLabel *ldacVth2Label = new QLabel("LDAC_Vth2:");
    ldacVth2Label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    ldacVth2Label->setMinimumWidth(80);
    ldacVth2Label->setFont(QFont(ldacVth2Label->font().family(), ldacVth2Label->font().pointSize() - 1));
    ldacVth2Label->setWordWrap(true); // 启用文本换行
    rightLayout->addWidget(ldacVth2Label, row, 2);
    ldacVth2Edit = new QLineEdit();
    ldacVth2Edit->setPlaceholderText("XX");
    ldacVth2Edit->setMinimumWidth(70);
    ldacVth2Edit->setMaximumWidth(80);
    ldacVth2Edit->setText("0");
    ldacVth2Edit->setAlignment(Qt::AlignCenter);
    rightLayout->addWidget(ldacVth2Edit, row, 3);
    row++;

    QLabel *polLabel = new QLabel("POL:");
    polLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    polLabel->setMinimumWidth(80);
    polLabel->setFont(QFont(polLabel->font().family(), polLabel->font().pointSize() - 1));
    polLabel->setWordWrap(true); // 启用文本换行
    rightLayout->addWidget(polLabel, row, 0);
    polComboBox = new QComboBox();
    polComboBox->addItems({"2'b00", "2'b01", "2'b10", "2'b11"});
    polComboBox->setCurrentIndex(0);
    polComboBox->setMinimumWidth(100);
    polComboBox->setMaximumWidth(120);
    rightLayout->addWidget(polComboBox, row, 1);

    calEnableCheck = new QCheckBox("Cal Enable");
    calEnableCheck->setChecked(false);
    rightLayout->addWidget(calEnableCheck, row, 2);
    // 新增 test_counter 行：只能为0或1，初始为0
    row++;
    QLabel *testCounterLabel = new QLabel("需要写入的test_counter值");
    testCounterLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    testCounterLabel->setMinimumWidth(250);
    testCounterLabel->setFont(QFont(testCounterLabel->font().family(), testCounterLabel->font().pointSize() - 1));
    testCounterLabel->setWordWrap(true); // 启用文本换行
    rightLayout->addWidget(testCounterLabel, row, 0);
    testCounterEdit = new QLineEdit();
    testCounterEdit->setPlaceholderText("0或1");
    testCounterEdit->setMinimumWidth(70);
    testCounterEdit->setMaximumWidth(80);
    testCounterEdit->setText("0");
    testCounterEdit->setAlignment(Qt::AlignCenter);
    testCounterEdit->setValidator(new QIntValidator(0, 1, testCounterEdit));
    rightLayout->addWidget(testCounterEdit, row, 2); // 移到右侧一列，避免与标签重合

    // 新增工作/调试模式下拉框
    row++;
    QLabel *modeSelectLabel = new QLabel("工作/调试模式选择");
    modeSelectLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    modeSelectLabel->setMinimumWidth(250);
    modeSelectLabel->setFont(QFont(modeSelectLabel->font().family(), modeSelectLabel->font().pointSize() - 1));
    modeSelectLabel->setWordWrap(true);
    rightLayout->addWidget(modeSelectLabel, row, 0);
    modeSelectComboBox = new QComboBox();
    modeSelectComboBox->addItem("调试模式");
    modeSelectComboBox->addItem("工作模式");
    modeSelectComboBox->setCurrentIndex(0); // 默认调试模式
    modeSelectComboBox->setMinimumWidth(150);
    modeSelectComboBox->setMaximumWidth(200);
    rightLayout->addWidget(modeSelectComboBox, row, 2);

    controlHL->addWidget(leftPane, 1);
    controlHL->addWidget(rightPane, 2);

    // 控制面板加入左侧列
    leftColumnLayout->addWidget(controlGroup);

    // 信号连接
    connect(resetButton, &QPushButton::clicked, this, &MainProcess::onResetClicked);
    connect(gateButton, &QPushButton::clicked, this, &MainProcess::onGateClicked);
    connect(workDebugButton, &QPushButton::clicked, this, &MainProcess::onWorkDebugClicked);
    connect(collectButton, &QPushButton::clicked, this, &MainProcess::onCollectClicked);
    // connect(writeConfigButton, &QPushButton::clicked, this, &MainProcess::onWriteConfigClicked);
    // connect(writeBoardConfigButton, &QPushButton::clicked, this, &MainProcess::onWriteBoardConfigClicked);
    connect(writeUdpDataButton, &QPushButton::clicked, this, &MainProcess::onWriteUdpDataClicked);

    // 初始禁用状态
    writeUdpDataButton->setEnabled(false);
    collectButton->setEnabled(false);
}

// 生成Jet色图的colorbar图像（纵向），严格按照蓝→青→黄→红的渐变实现
QImage MainProcess::generateColorbar(int width, int height, const QVector<int> &ticks, const QStringList &tickLabels)
{
    QImage colorbar(width, height, QImage::Format_RGB32);
    colorbar.fill(Qt::white);

    // 绘制色带（纵向）
    const int colorBandWidth = width - 50; // 留出空间显示刻度标签
    for (int y = 0; y < height; ++y) {
        // 反向计算value，使0在底部，1在顶部
        double value = 1.0 - static_cast<double>(y) / (height - 1);
        QRgb color;

        // Jet色图实现：严格按照蓝→青→黄→红的渐变，与MATLAB/OpenCV完全一致
        double r, g, b;
        if (value < 0.25) {
            // 蓝→青: (0,0,1) → (0,1,1)
            r = 0.0;
            g = 4.0 * value;
            b = 1.0;
        } else if (value < 0.5) {
            // 青→黄: (0,1,1) → (1,1,0)
            r = 4.0 * (value - 0.25);
            g = 1.0;
            b = 1.0 - 4.0 * (value - 0.25);
        } else if (value < 0.75) {
            // 黄→橙: (1,1,0) → (1,0.5,0)
            r = 1.0;
            g = 1.0 - 4.0 * (value - 0.5);
            b = 0.0;
        } else {
            // 橙→红: (1,0.5,0) → (1,0,0)
            r = 1.0;
            g = 0.5 - 2.0 * (value - 0.75);
            b = 0.0;
        }
        color = qRgb(static_cast<int>(r * 255), static_cast<int>(g * 255), static_cast<int>(b * 255));

        // 填充垂直线
        for (int x = 0; x < colorBandWidth; ++x) {
            colorbar.setPixel(x, y, color);
        }
    }

    // 绘制刻度和标签
    QPainter painter(&colorbar);
    painter.setPen(Qt::black);
    QFont font = painter.font();
    font.setPointSize(8);
    painter.setFont(font);
    painter.drawLine(colorBandWidth, 0, colorBandWidth, height - 1); // 右侧线

    // 默认刻度（如果没有提供）
    QVector<int> finalTicks = ticks;
    QStringList finalLabels = tickLabels;
    if (ticks.isEmpty()) {
        // 使用实际计数值作为刻度，而不是百分比
        finalTicks.resize(5);
        finalTicks[0] = 0;
        finalTicks[1] = 4096;
        finalTicks[2] = 8192;
        finalTicks[3] = 12288;
        finalTicks[4] = 16383;

        // 标签与计数值相同
        finalLabels.clear();
        for (int tick : finalTicks) {
            finalLabels.append(QString::number(tick));
        }
    }

    // 绘制刻度和标签（纵向）
    // 首先计算数据范围，用于将计数值映射到colorbar位置
    int dataMin = finalTicks.first();
    int dataMax = finalTicks.last();
    double dataRange = dataMax - dataMin;

    for (int i = 0; i < finalTicks.size(); ++i) {
        int y;

        // 处理数据范围为0的情况（所有值相同）
        if (dataRange == 0) {
            // 将所有刻度放在中间位置
            y = height / 2;
        } else {
            // 将计数值映射到colorbar位置（0%对应底部，100%对应顶部）
            double normalizedValue = (finalTicks[i] - dataMin) / dataRange;
            y = static_cast<int>(height - 1 - (normalizedValue * (height - 1)));
        }

        painter.drawLine(colorBandWidth - 5, y, colorBandWidth + 5, y);

        if (i < finalLabels.size()) {
            // 调整文本矩形宽度为55像素，确保5位数标签完全可见
            int textY = y;

            // 对顶部标签进行特殊处理，确保不被截断
            if (i == 0) {
                // 第一个标签（最小值）显示在底部
                textY = height - 8;
            }
            // 对底部标签进行特殊处理，确保不被截断
            else if (i == finalLabels.size() - 1) {
                // 最后一个标签（最大值）显示在顶部
                textY = 8;
            }

            QRect textRect(colorBandWidth + 5, textY - 8, 55, 16);
            painter.drawText(textRect, Qt::AlignVCenter, finalLabels[i]);
        }
    }

    return colorbar;
}

// 获取自适应刻度，完全按照MATLAB代码实现
void MainProcess::getAdaptiveTicks(const QImage &image, int maxPixelVal, int minPixelVal, QVector<int> &ticks, QStringList &tickLabels)
{
    // 设置14位像素的最大值
    const int MAX_14BIT = 16383;
    int actualMin = MAX_14BIT;
    int actualMax = 0;

    // 遍历图像像素，计算实际数据范围
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            QRgb pixel = image.pixel(x, y);
            // 对于RGB图像，使用灰度值作为像素值
            int pixelValue = qGray(pixel);
            actualMin = std::min(actualMin, pixelValue);
            actualMax = std::max(actualMax, pixelValue);
        }
    }

    // 生成5个均匀刻度，严格按照MATLAB的linspace实现
    const int numTicks = 5;
    ticks.resize(numTicks);
    tickLabels.clear();

    // 如果没有有效数据或所有值都相同，使用传入的范围
    // if (actualMin > actualMax || actualMin == actualMax) {
    //     actualMin = minPixelVal;
    //     actualMax = maxPixelVal;
    // }

    // 转换为double类型进行计算，完全匹配MATLAB的实现
    double dataMin = static_cast<double>(actualMin);
    double dataMax = static_cast<double>(actualMax);// 使用实际计算的最小值，而不是传入的固定值
    double maxFullScale = static_cast<double>(MAX_14BIT);

    // 确保最大值不超过maxFullScale，完全按照MATLAB代码逻辑
    dataMax = std::min(static_cast<double>(maxPixelVal), maxFullScale);

    // 生成5个均匀分布的刻度，严格按照MATLAB的linspace(dataMin, min(dataMax, maxFullScale), 5)
    for (int i = 0; i < numTicks; ++i) {
        // 线性插值计算刻度值，直接对应MATLAB的linspace函数
        double tickValue = dataMin +  i * (dataMax - dataMin)/(numTicks-1);
         qDebug() << "tickValue: "<< tickValue ;
        // 四舍五入到整数，完全匹配MATLAB的取整方式
        tickValue = std::round(tickValue);

        // 直接存储实际计数值（与原始数据pixelAValues直接对应）
        ticks[i] = static_cast<int>(tickValue);

        // 生成整数标签
        tickLabels.append(QString::number(static_cast<int>(tickValue)));
    }
}

void MainProcess::setupImageDisplay()
{
    QGroupBox *imageGroup = new QGroupBox("图像显示区域");
    imageGroup->setMinimumHeight(300); // 设置最小高度
    QVBoxLayout *imageLayout = new QVBoxLayout(imageGroup);
    imageLayout->setSpacing(10); // 增加图像间距
    imageLayout->setContentsMargins(15, 15, 15, 15); // 增加内边距

    // 创建通道A的显示区域（图像 + 纵向colorbar）
    QWidget *channelAWidget = new QWidget();
    QHBoxLayout *channelALayout = new QHBoxLayout(channelAWidget); // 改为水平布局
    channelALayout->setSpacing(5);

    // 创建图像标签
    vth1ImageLabel = new QLabel();
    vth1ImageLabel->setFrameStyle(QFrame::Box);
    vth1ImageLabel->setAlignment(Qt::AlignCenter);
    vth1ImageLabel->setMinimumSize(300, 100);
    vth1ImageLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    vth1ImageLabel->setScaledContents(false);
    vth1ImageLabel->setMouseTracking(true);
    vth1ImageLabel->installEventFilter(this);
    vth1ImageLabel->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(vth1ImageLabel, &QLabel::customContextMenuRequested, this, &MainProcess::showImageContextMenu);
    channelALayout->addWidget(vth1ImageLabel, 1);

    // 创建纵向colorbar标签（放在图像右侧）
    vth1ColorbarLabel = new QLabel();
    vth1ColorbarLabel->setFrameStyle(QFrame::Box);
    vth1ColorbarLabel->setAlignment(Qt::AlignCenter);
    vth1ColorbarLabel->setMinimumSize(60, 100); // 固定宽度，适应高度
    vth1ColorbarLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    channelALayout->addWidget(vth1ColorbarLabel);

    // 创建通道B的显示区域（图像 + 纵向colorbar）
    QWidget *channelBWidget = new QWidget();
    QHBoxLayout *channelBLayout = new QHBoxLayout(channelBWidget); // 改为水平布局
    channelBLayout->setSpacing(5);

    // 创建图像标签
    vth2ImageLabel = new QLabel();
    vth2ImageLabel->setFrameStyle(QFrame::Box);
    vth2ImageLabel->setAlignment(Qt::AlignCenter);
    vth2ImageLabel->setMinimumSize(300, 100);
    vth2ImageLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    vth2ImageLabel->setScaledContents(false);
    vth2ImageLabel->setMouseTracking(true);
    vth2ImageLabel->installEventFilter(this);
    vth2ImageLabel->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(vth2ImageLabel, &QLabel::customContextMenuRequested, this, &MainProcess::showImageContextMenu);
    channelBLayout->addWidget(vth2ImageLabel, 1);

    // 创建纵向colorbar标签（放在图像右侧）
    vth2ColorbarLabel = new QLabel();
    vth2ColorbarLabel->setFrameStyle(QFrame::Box);
    vth2ColorbarLabel->setAlignment(Qt::AlignCenter);
    vth2ColorbarLabel->setMinimumSize(60, 100); // 固定宽度，适应高度
    vth2ColorbarLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    channelBLayout->addWidget(vth2ColorbarLabel);

    // 将通道A和通道B的显示区域添加到主布局
    imageLayout->addWidget(channelAWidget, 1);
    imageLayout->addWidget(channelBWidget, 1);

    // 图像显示加入右侧列
    rightColumnLayout->addWidget(imageGroup);

    // 创建橡皮筋选择区域的标签
    rubberBandLabel = new QLabel(imageGroup);
    rubberBandLabel->setStyleSheet("background-color: rgba(0, 255, 255, 0.3); border: 2px solid red; pointer-events: none;");
    rubberBandLabel->setVisible(false);
    rubberBandLabel->raise(); // 确保橡皮筋标签在图像标签上方，更加明显

    // 确保图像标签在顶层显示
    vth1ImageLabel->raise();
    vth2ImageLabel->raise();
}

bool MainProcess::eventFilter(QObject *obj, QEvent *event)
{
    QLabel *label = qobject_cast<QLabel*>(obj);
    bool isImageLabel = false;

    // 检查是否为标准图像标签或积分图像标签
    if (obj == vth1ImageLabel || obj == vth2ImageLabel ||
        (label && (label->objectName() == "pixelA_integral_label" || label->objectName() == "pixelB_integral_label"))) {
        isImageLabel = true;
    }

    // 处理图像标签的鼠标事件
    if (isImageLabel && event->type() == QEvent::MouseButtonPress) {
        QMouseEvent *mouseEvent = static_cast<QMouseEvent*>(event);
        if (mouseEvent->button() == Qt::LeftButton) {
            // 左键点击显示像素值
            handleLabelPixelClick(obj, mouseEvent->pos());

            // 准备拖动选择区域（仅对标准图像标签）
            if (obj == vth1ImageLabel || obj == vth2ImageLabel) {
                QLabel *imageLabel = static_cast<QLabel*>(obj);
                isDragging = true;
                // 计算鼠标位置相对于imageGroup的坐标
                dragStartPos = imageLabel->pos() + mouseEvent->pos();
                rubberBandRect = QRect(dragStartPos, QSize());
                rubberBandLabel->setGeometry(rubberBandRect);
                rubberBandLabel->setVisible(true);
            }
        }
        return true;
    }

    // 鼠标移动事件处理选择区域（仅对标准图像标签）
    if ((obj == vth1ImageLabel || obj == vth2ImageLabel) && event->type() == QEvent::MouseMove) {
        QMouseEvent *mouseEvent = static_cast<QMouseEvent*>(event);
        if (isDragging) {
            QLabel *imageLabel = static_cast<QLabel*>(obj);
            // 计算鼠标位置相对于imageGroup的坐标
            QPoint currentPos = imageLabel->pos() + mouseEvent->pos();
            // 更新橡皮筋选择区域
            rubberBandRect.setBottomRight(currentPos);
            rubberBandLabel->setGeometry(rubberBandRect.normalized());
        }
        return true;
    }

    // 鼠标释放事件处理缩放（仅对标准图像标签）
    if ((obj == vth1ImageLabel || obj == vth2ImageLabel) && event->type() == QEvent::MouseButtonRelease) {
        QMouseEvent *mouseEvent = static_cast<QMouseEvent*>(event);
        if (mouseEvent->button() == Qt::LeftButton && isDragging) {
            // 结束拖动，执行缩放
            isDragging = false;
            rubberBandLabel->setVisible(false);

            // 计算选择区域
            QRect selection = rubberBandRect.normalized();

            // 确保选择区域有一定大小
            if (selection.width() > 10 && selection.height() > 10) {
                // 将相对于imageGroup的坐标转换为相对于图像标签的坐标
                QLabel *imageLabel = static_cast<QLabel*>(obj);
                QRect labelSelection = selection.translated(-imageLabel->pos());

                // 将标签坐标转换为图像坐标
                QRect imageSelection = mapLabelToImage(obj, labelSelection);

                // 执行缩放
                zoomToRegion(imageSelection);
            }
        }
        return true;
    }



    // 继续处理其他事件
    return QMainWindow::eventFilter(obj, event);
}

void MainProcess::handleLabelPixelClick(QObject *labelObj, const QPoint &labelPos)
{
    QLabel *label = qobject_cast<QLabel*>(labelObj);
    if (!label) return;

    // 将标签坐标转换为图像坐标
    QPoint imagePos = mapLabelToImagePoint(label, labelPos);

    // 首先检查是否为积分图像标签，并尝试获取真实的32位积分值
    bool isIntegralImage = false;
    uint32_t integralValue = 0;
    QString channelType = "";

    // 检查是否为pixelA积分图像
    if (label->objectName() == "pixelA_integral_label" &&
        !this->integralAData32.isEmpty() &&
        imagePos.y() >= 0 && imagePos.y() < this->integralAData32.size() &&
        imagePos.x() >= 0 && imagePos.x() < this->integralAData32[0].size()) {
        integralValue = this->integralAData32[imagePos.y()][imagePos.x()];
        isIntegralImage = true;
        channelType = "A通道";
    }
    // 检查是否为pixelB积分图像
    else if (label->objectName() == "pixelB_integral_label" &&
             !this->integralBData32.isEmpty() &&
             imagePos.y() >= 0 && imagePos.y() < this->integralBData32.size() &&
             imagePos.x() >= 0 && imagePos.x() < this->integralBData32[0].size()) {
        integralValue = this->integralBData32[imagePos.y()][imagePos.x()];
        isIntegralImage = true;
        channelType = "B通道";
    }

    if (isIntegralImage) {
        // 更新状态栏和标签显示真实的32位积分值
        pixelValueLabel->setText(QString("像素值: (%1, %2) = %3")
                                 .arg(imagePos.x())
                                 .arg(imagePos.y())
                                 .arg(integralValue));

        statusBar()->showMessage(QString("点击像素位置: X=%1, Y=%2, %3真实积分值=%4")
                                 .arg(imagePos.x())
                                 .arg(imagePos.y())
                                 .arg(channelType)
                                 .arg(integralValue));
        return;
    }

    // 尝试从AppCore获取当前帧数据以显示真实像素值
    if (core && this->m_currentDisplayFrameId >= 0) {
        try {
            // 使用与onAccumulateFramesClicked相同的索引转换方式
            int frameNumber = this->m_currentDisplayFrameId;
            int frameIndexA = 2 * frameNumber - 1;  // A通道索引
            int frameIndexB = 2 * frameNumber;      // B通道索引

            // 获取总帧数进行验证
            int totalFrames = core->getProcessedFramesCount();

            // 检查是否是A通道还是B通道的标签
            bool isChannelA = (label == vth1ImageLabel);
            bool isChannelB = (label == vth2ImageLabel);

            const int width = 288;
            const int height = 256;

            // 检查坐标是否有效
            if (imagePos.x() >= 0 && imagePos.x() < width &&
                imagePos.y() >= 0 && imagePos.y() < height) {

                if (isChannelA && frameIndexA >= 0 && frameIndexA < totalFrames) {
                    // 获取A通道帧数据
                    QSharedPointer<Frame> frameA = core->getProcessedFrame(frameIndexA);
                    if (!frameA.isNull() && frameA->pixelData.size() >= (imagePos.y() * width + imagePos.x() + 1) * 2) {
                        // 计算像素索引
                        int pixelIndex = imagePos.y() * width + imagePos.x();
                        uint16_t pixelValue = frameA->pixelData[pixelIndex * 2] & 0x3FFF;  // 14位有效数据

                        // 更新状态栏和标签显示
                        pixelValueLabel->setText(QString("像素值: (%1, %2) = %3")
                                               .arg(imagePos.x())
                                               .arg(imagePos.y())
                                               .arg(pixelValue));

                        statusBar()->showMessage(QString("点击像素位置: X=%1, Y=%2, 帧ID=%3, A通道原始值=%4")
                                               .arg(imagePos.x())
                                               .arg(imagePos.y())
                                               .arg(frameNumber)
                                               .arg(pixelValue));
                        return;
                    }
                } else if (isChannelB && frameIndexA >= 0 && frameIndexA < totalFrames) {
                    // 获取B通道帧数据
                    QSharedPointer<Frame> frameB = core->getProcessedFrame(frameIndexA);
                    if (!frameB.isNull() && frameB->pixelData.size() >= (imagePos.y() * width + imagePos.x() + 1) * 2) {
                        // 计算像素索引
                        int pixelIndex = imagePos.y() * width + imagePos.x();
                        uint16_t pixelValue = frameB->pixelData[pixelIndex * 2 + 1] & 0x3FFF;  // 14位有效数据，B通道使用索引+1(可能修改点（删去之前的+1），目前客户未说明图像A和B出现问题)

                        // 更新状态栏和标签显示
                        pixelValueLabel->setText(QString("像素值: (%1, %2) = %3")
                                               .arg(imagePos.x())
                                               .arg(imagePos.y())
                                               .arg(pixelValue));

                        statusBar()->showMessage(QString("点击像素位置: X=%1, Y=%2, 帧ID=%3, B通道原始值=%4")
                                               .arg(imagePos.x())
                                               .arg(imagePos.y())
                                               .arg(frameNumber)
                                               .arg(pixelValue));
                        return;
                    }
                }
            }
        } catch (const std::exception &e) {
            qDebug() << "获取帧数据时发生异常:" << e.what();
        }
    }

    // 如果无法从AppCore获取数据，回退到原来的方式
    if (!originalImage.isNull()) {
        // 检查坐标是否有效
        if (imagePos.x() >= 0 && imagePos.x() < originalImage.width() &&
            imagePos.y() >= 0 && imagePos.y() < originalImage.height()) {

            // 获取真实像素值（根据图像格式）
            QRgb pixelRgb = originalImage.pixel(imagePos);
            int pixelValue = qGray(pixelRgb);

            // 如果是16位灰度图，需要特殊处理
            if (originalImage.depth() == 16) {
                // 对于16位灰度图，需要从QImage中提取原始值
                pixelValue = qRed(pixelRgb) | (qGreen(pixelRgb) << 8);
            }

            // 更新状态栏和标签显示
            pixelValueLabel->setText(QString("像素值: (%1, %2) = %3")
                                     .arg(imagePos.x())
                                     .arg(imagePos.y())
                                     .arg(pixelValue));

            statusBar()->showMessage(QString("点击像素位置: X=%1, Y=%2, 计数值=%3")
                                     .arg(imagePos.x())
                                     .arg(imagePos.y())
                                     .arg(pixelValue));
        }
    }
}

QPoint MainProcess::mapLabelToImagePoint(QLabel *label, const QPoint &labelPos)
{
    if (!label) return QPoint(-1, -1);
    const QPixmap *pixmap = label->pixmap();
    if (!pixmap || pixmap->isNull()) return QPoint(-1, -1);

    // 获取标签内图像的实际大小和位置
    QRect pixmapRect = QRect();

    // 根据QLabel的对齐方式计算图像在标签中的位置
    pixmapRect.setSize(pixmap->size());
    pixmapRect.moveCenter(label->rect().center());

    // 计算缩放比例
    double xRatio = 1.0;
    double yRatio = 1.0;
    
    // 检查当前模式，选择合适的图像来计算缩放比例
    if (!channelAImage.isNull() && !channelBImage.isNull()) {
        // 双通道模式
        // 检查是A通道还是B通道标签
        if (label == vth1ImageLabel) {
            // A通道标签
            xRatio = static_cast<double>(channelAImage.width()) / pixmap->width();
            yRatio = static_cast<double>(channelAImage.height()) / pixmap->height();
        } else if (label == vth2ImageLabel) {
            // B通道标签
            xRatio = static_cast<double>(channelBImage.width()) / pixmap->width();
            yRatio = static_cast<double>(channelBImage.height()) / pixmap->height();
        }
    } else if (!originalImage.isNull()) {
        // 单通道模式
        xRatio = static_cast<double>(originalImage.width()) / pixmap->width();
        yRatio = static_cast<double>(originalImage.height()) / pixmap->height();
    } else {
        // 没有可用图像，返回无效坐标
        return QPoint(-1, -1);
    }

    // 转换坐标
    int x = static_cast<int>((labelPos.x() - pixmapRect.left()) * xRatio);
    int y = static_cast<int>((labelPos.y() - pixmapRect.top()) * yRatio);

    return QPoint(x, y);
}

QRect MainProcess::mapLabelToImage(QObject *labelObj, const QRect &labelRect)
{
    QLabel *label = qobject_cast<QLabel*>(labelObj);
    if (!label) return QRect();
    const QPixmap *pixmap = label->pixmap();
    if (!pixmap || pixmap->isNull()) return QRect();

    // 获取标签内图像的实际大小和位置
    QRect pixmapRect = QRect();
    pixmapRect.setSize(pixmap->size());
    pixmapRect.moveCenter(label->rect().center());

    // 计算缩放比例
    double xRatio = 1.0;
    double yRatio = 1.0;
    
    // 检查当前模式，选择合适的图像来计算缩放比例
    if (!channelAImage.isNull() && !channelBImage.isNull()) {
        // 双通道模式
        // 检查是A通道还是B通道标签
        if (label == vth1ImageLabel) {
            // A通道标签
            xRatio = static_cast<double>(channelAImage.width()) / pixmap->width();
            yRatio = static_cast<double>(channelAImage.height()) / pixmap->height();
        } else if (label == vth2ImageLabel) {
            // B通道标签
            xRatio = static_cast<double>(channelBImage.width()) / pixmap->width();
            yRatio = static_cast<double>(channelBImage.height()) / pixmap->height();
        }
    } else if (!originalImage.isNull()) {
        // 单通道模式
        xRatio = static_cast<double>(originalImage.width()) / pixmap->width();
        yRatio = static_cast<double>(originalImage.height()) / pixmap->height();
    } else {
        // 没有可用图像，返回无效矩形
        return QRect();
    }

    // 转换矩形区域
    QPoint topLeft = QPoint(
        static_cast<int>((labelRect.left() - pixmapRect.left()) * xRatio),
        static_cast<int>((labelRect.top() - pixmapRect.top()) * yRatio)
    );

    QPoint bottomRight = QPoint(
        static_cast<int>((labelRect.right() - pixmapRect.left()) * xRatio),
        static_cast<int>((labelRect.bottom() - pixmapRect.top()) * yRatio)
    );

    // 确保坐标在有效范围内
    topLeft.setX(qMax(0, topLeft.x()));
    topLeft.setY(qMax(0, topLeft.y()));
    
    // 根据当前模式选择合适的图像宽度和高度来限制坐标范围
    int imageWidth = 0;
    int imageHeight = 0;
    
    if (!channelAImage.isNull() && !channelBImage.isNull()) {
        // 双通道模式
        if (label == vth1ImageLabel) {
            // A通道标签
            imageWidth = channelAImage.width();
            imageHeight = channelAImage.height();
        } else if (label == vth2ImageLabel) {
            // B通道标签
            imageWidth = channelBImage.width();
            imageHeight = channelBImage.height();
        }
    } else if (!originalImage.isNull()) {
        // 单通道模式
        imageWidth = originalImage.width();
        imageHeight = originalImage.height();
    } else {
        // 没有可用图像，返回无效矩形
        return QRect();
    }
    
    bottomRight.setX(qMin(imageWidth - 1, bottomRight.x()));
    bottomRight.setY(qMin(imageHeight - 1, bottomRight.y()));

    return QRect(topLeft, bottomRight);
}

void MainProcess::zoomToRegion(const QRect &imageRegion)
{
    if (imageRegion.isEmpty()) return;

    // 保存当前缩放区域
    currentZoomRect = imageRegion;
    isZoomed = true;

    // 更新缩放状态标签
    zoomStatusLabel->setText(QString("缩放状态: 区域(%1,%2,%3,%4)")
                           .arg(imageRegion.left())
                           .arg(imageRegion.top())
                           .arg(imageRegion.width())
                           .arg(imageRegion.height()));

    // 根据当前模式处理图像
    if (!originalImage.isNull() && channelAImage.isNull()) {
        // 单通道模式
        // 先裁剪原始图像
        QImage croppedImage = originalImage.copy(imageRegion);
        // 再添加标题
        QImage displayImage = createImageWithTitle(croppedImage, "pixelA", m_currentDisplayFrameId, 100.0, 0);
        // 更新显示
        updateImageDisplay(displayImage);
    } else if (!channelAImage.isNull() && !channelBImage.isNull()) {
        // 双通道模式
        // 先裁剪原始图像
        QImage croppedImageA = channelAImage.copy(imageRegion);
        QImage croppedImageB = channelBImage.copy(imageRegion);
        // 再添加标题
        QImage displayImageA = createImageWithTitle(croppedImageA, "pixelA", m_currentDisplayFrameId, 100.0, 0);
        QImage displayImageB = createImageWithTitle(croppedImageB, "pixelB", m_currentDisplayFrameId, 100.0, 0);
        // 更新显示
        if (vth1ImageLabel) {
            vth1ImageLabel->setPixmap(QPixmap::fromImage(displayImageA).scaled(vth1ImageLabel->size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
            vth1ImageLabel->raise(); // 确保图像标签在顶层显示
        }
        if (vth2ImageLabel) {
            vth2ImageLabel->setPixmap(QPixmap::fromImage(displayImageB).scaled(vth2ImageLabel->size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
            vth2ImageLabel->raise(); // 确保图像标签在顶层显示
        }
    }
}

void MainProcess::resetZoom()
{
    isZoomed = false;
    currentZoomRect = QRect(); // 清空当前缩放区域，显示完整图像
    zoomStatusLabel->setText("缩放状态: 原始");

    // 根据当前模式显示完整图像
    if (!originalImage.isNull() && channelAImage.isNull()) {
        // 单通道模式 - 显示完整图像，保持原始比例
        QImage displayImage = createImageWithTitle(originalImage, "pixelA", m_currentDisplayFrameId, 100.0, 0);
        vth1ImageLabel->setPixmap(QPixmap::fromImage(displayImage).scaled(vth1ImageLabel->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        vth1ImageLabel->raise(); // 确保图像标签在顶层显示
    } else if (!channelAImage.isNull() && !channelBImage.isNull()) {
        // 双通道模式 - 显示完整图像，保持原始比例
        QImage displayImageA = createImageWithTitle(channelAImage, "pixelA", m_currentDisplayFrameId, 100.0, 0);
        QImage displayImageB = createImageWithTitle(channelBImage, "pixelB", m_currentDisplayFrameId, 100.0, 0);
        vth1ImageLabel->setPixmap(QPixmap::fromImage(displayImageA).scaled(vth1ImageLabel->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        vth2ImageLabel->setPixmap(QPixmap::fromImage(displayImageB).scaled(vth2ImageLabel->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        vth1ImageLabel->raise(); // 确保图像标签在顶层显示
        vth2ImageLabel->raise(); // 确保图像标签在顶层显示
    }
}

// 修改updateImageDisplay函数，添加参数控制是否更新colorbar（此函数只在zoomToRegion中使用）
void MainProcess::updateImageDisplay(const QImage &image, bool updateColorbar) // 默认参数在声明中设置
{
    // 根据是否正在调整窗口大小选择合适的变换方式
    if (vth1ImageLabel) {
        vth1ImageLabel->setPixmap(QPixmap::fromImage(image).scaled(vth1ImageLabel->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        vth1ImageLabel->raise(); // 确保图像标签在顶层显示
    }
    if (vth2ImageLabel) {
        vth2ImageLabel->setPixmap(QPixmap::fromImage(image).scaled(vth2ImageLabel->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        vth2ImageLabel->raise(); // 确保图像标签在顶层显示
    }

    // 只有在需要更新colorbar时才生成和显示colorbar
    if (updateColorbar) {
        if (vth1ColorbarLabel) {
            QVector<int> ticks;
            QStringList tickLabels;
            getAdaptiveTicks(image, MAX_14BIT, 0, ticks, tickLabels);

            // 使用统一大小的colorbar
            QImage colorbar = generateColorbar(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT, ticks, tickLabels);
            vth1ColorbarLabel->setPixmap(QPixmap::fromImage(colorbar));
            // 设置固定大小
            vth1ColorbarLabel->setFixedSize(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT);
            // 添加工具提示
            vth1ColorbarLabel->setToolTip("计数值 (蓝→红: 小→大)");
        }

        if (vth2ColorbarLabel) {
            QVector<int> ticks;
            QStringList tickLabels;
            getAdaptiveTicks(image, MAX_14BIT, 0, ticks, tickLabels);

            // 使用统一大小的colorbar
            QImage colorbar = generateColorbar(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT, ticks, tickLabels);
            vth2ColorbarLabel->setPixmap(QPixmap::fromImage(colorbar));
            // 设置固定大小
            vth2ColorbarLabel->setFixedSize(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT);
            // 添加工具提示
            vth2ColorbarLabel->setToolTip("计数值 (蓝→红: 小→大)");
        }
    }
}

void MainProcess::showImageContextMenu(const QPoint &pos)
{
    QMenu menu(this);

    QAction *resetZoomAction = new QAction("重置缩放", this);
    connect(resetZoomAction, &QAction::triggered, this, &MainProcess::resetZoom);
    menu.addAction(resetZoomAction);

    menu.exec(QCursor::pos());
}

void MainProcess::onFrameUpdated(const QImage &img, int frameId, double validRatio, uint16_t fixedExpectedVal)
{
    // 更新当前显示的帧ID
    this->m_currentDisplayFrameId = frameId;

    // 保存原始图像用于缩放和像素值获取（仅通道A）
    originalImage = img;

    // 检查是否处于双通道模式（channelAImage和channelBImage不为空）
    // 如果是双通道模式，则不更新图像显示，避免与onDualFrameUpdated函数冲突
    if (!channelAImage.isNull() && !channelBImage.isNull()) {
        // 双通道模式下不更新图像显示，由onDualFrameUpdated函数负责
        return;
    }

    // 单通道模式下更新图像显示
    // 根据当前缩放状态决定显示内容
    QImage displayImage;
    
    // 检查是否需要显示特定区域（无论是否处于缩放状态）
    if (isZoomed || !currentZoomRect.isNull()) {
        // 确保currentZoomRect在图像范围内
        QRect validZoomRect = currentZoomRect.intersected(QRect(0, 0, originalImage.width(), originalImage.height()));
        
        // 如果validZoomRect为空或宽度高度太小，使用整个图像
        if (validZoomRect.isNull() || validZoomRect.width() < 10 || validZoomRect.height() < 10) {
            validZoomRect = QRect(0, 0, originalImage.width(), originalImage.height());
        }
        
        // 先裁剪原始图像
        QImage croppedImage = originalImage.copy(validZoomRect);
        // 再添加标题
        displayImage = createImageWithTitle(croppedImage, "pixelA", frameId, validRatio, fixedExpectedVal);
    } else {
        // 直接为原始图像添加标题
        displayImage = createImageWithTitle(originalImage, "pixelA", frameId, validRatio, fixedExpectedVal);
    }

    // 将图像显示到窗口（默认显示通道A）
    if (vth1ImageLabel) {
        vth1ImageLabel->setPixmap(QPixmap::fromImage(displayImage).scaled(vth1ImageLabel->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        vth1ImageLabel->raise(); // 确保图像标签在顶层显示
    }

    // 如果正在采集（按钮显示为"停止采集"），则显示当前帧数
    if (collectButton && collectButton->text() == "停止采集") {
        statusBar()->showMessage(QString("数据采集进行中，当前帧数: %1, 有效占比: %.4f").arg(frameId).arg(validRatio));
    } else {
        statusBar()->showMessage(QString("帧ID: %1, 有效占比: %.4f").arg(frameId).arg(validRatio));
    }

    // 更新日志显示
    //emit logMessage(QString("更新单通道图像显示: 帧ID %1, 有效占比: %.4f").arg(frameId).arg(validRatio));
}

// 创建带有标题的完整图像显示，类似MATLAB和OpenCV的实现
QImage MainProcess::createImageWithTitle(const QImage &originalImage, const QString &imageType, int frameId, double validRatio, uint16_t fixedExpectedVal)
{
    // 创建图像的副本，保持原始格式
    QImage displayImage = originalImage.copy();

    // 创建画家
    QPainter painter(&displayImage);

    // 设置标题字体（进一步增大字号，确保清晰可见）
    QFont font;
    font.setPointSize(8);  // 增大字体大小到36号
    font.setBold(true);
    font.setFamily("Arial");
    painter.setFont(font);

    // 设置文本颜色为黑色，直接叠加在图像上（水印效果）
    painter.setPen(QPen(Qt::black, 2));

    // 设置抗锯齿
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    // 准备标题文本
    QString title = QString("%1 frame: %2").arg(imageType).arg(frameId);

    // 在图像左上角明显位置直接绘制文本，不使用黑色背景（叠加水印效果）
    int x = 0;  // 左边距
    int y = 80;  // 上边距（考虑更大的字体ascent）
    painter.drawText(x, y, title);

    painter.end();

    return displayImage;
}

void MainProcess::onDualFrameUpdated(const QImage &channelA, const QImage &channelB, int frameId, double validRatioA, double validRatioB, uint16_t fixedExpectedVal, uint16_t maxPixelVal, uint16_t minPixelVal, const QVector<uint16_t> &ticksA, const QStringList &labelsA, const QVector<uint16_t> &ticksB, const QStringList &labelsB)
{
    // 更新当前显示的帧ID
    this->m_currentDisplayFrameId = frameId;

    // 保存两个通道的原始图像
    channelAImage = channelA;
    channelBImage = channelB;
    
    // 同时更新originalImage变量，用于坐标映射函数
    //originalImage = channelA;

    // 使用从AppCore传递的colorbar数据生成并显示colorbar
    if (vth1ColorbarLabel) {
        // 将uint16_t的ticks转换为int类型
        QVector<int> intTicksA;
        for (uint16_t tick : ticksA) {
            intTicksA << static_cast<int>(tick);
        }

        // 使用统一大小的colorbar
        QImage colorbarA = generateColorbar(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT, intTicksA, labelsA);
        vth1ColorbarLabel->setPixmap(QPixmap::fromImage(colorbarA));
        // 设置固定大小
        vth1ColorbarLabel->setFixedSize(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT);
        // 添加色标标签说明
        vth1ColorbarLabel->setToolTip("计数值 (蓝→红: 小→大)");
    }
    if (vth2ColorbarLabel) {
        // 将uint16_t的ticks转换为int类型
        QVector<int> intTicksB;
        for (uint16_t tick : ticksB) {
            intTicksB << static_cast<int>(tick);
        }

        // 使用统一大小的colorbar
        QImage colorbarB = generateColorbar(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT, intTicksB, labelsB);
        vth2ColorbarLabel->setPixmap(QPixmap::fromImage(colorbarB));
        // 设置固定大小
        vth2ColorbarLabel->setFixedSize(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT);
        // 添加色标标签说明
        vth2ColorbarLabel->setToolTip("计数值 (蓝→红: 小→大)");
    }

    // 根据当前缩放状态决定显示内容
    QImage displayImageA;
    QImage displayImageB;
    
    // 检查是否需要显示特定区域（无论是否处于缩放状态）
    if (isZoomed || !currentZoomRect.isNull()) {
        // 确保currentZoomRect在图像范围内
        QRect validZoomRect = currentZoomRect.intersected(QRect(0, 0, channelA.width(), channelA.height()));
        
        // 如果validZoomRect为空或宽度高度太小，使用整个图像
        if (validZoomRect.isNull() || validZoomRect.width() < 10 || validZoomRect.height() < 10) {
            validZoomRect = QRect(0, 0, channelA.width(), channelA.height());
        }
        
        // 先裁剪原始图像
        QImage croppedImageA = channelA.copy(validZoomRect);
        QImage croppedImageB = channelB.copy(validZoomRect);
        
        // 更新currentZoomRect为有效的裁剪区域
        currentZoomRect = validZoomRect;
        
        // 再添加标题
        displayImageA = createImageWithTitle(croppedImageA, "pixelA", frameId, validRatioA, fixedExpectedVal);
        displayImageB = createImageWithTitle(croppedImageB, "pixelB", frameId, validRatioB, fixedExpectedVal);
    } else {
        // 直接为原始图像添加标题
        displayImageA = createImageWithTitle(channelA, "pixelA", frameId, validRatioA, fixedExpectedVal);
        displayImageB = createImageWithTitle(channelB, "pixelB", frameId, validRatioB, fixedExpectedVal);
    }

    // 将两个通道的图像分别显示到不同的窗口（然后显示彩色图像）
    if (vth1ImageLabel) {
        vth1ImageLabel->setPixmap(QPixmap::fromImage(displayImageA).scaled(vth1ImageLabel->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        vth1ImageLabel->raise(); // 确保图像标签在顶层显示
    }
    if (vth2ImageLabel) {
        vth2ImageLabel->setPixmap(QPixmap::fromImage(displayImageB).scaled(vth2ImageLabel->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        vth2ImageLabel->raise(); // 确保图像标签在顶层显示
    }

    // 更新状态栏显示
    if (collectButton && collectButton->text() == "停止采集") {
        statusBar()->showMessage(QString("数据采集进行中，当前帧数: %1, pixelA有效占比: %.4f, pixelB有效占比: %.4f").arg(frameId).arg(validRatioA).arg(validRatioB));
    } else {
        statusBar()->showMessage(QString("帧ID: %1, pixelA有效占比: %.4f, pixelB有效占比: %.4f, 预期值: 0x%X").arg(frameId).arg(validRatioA).arg(validRatioB).arg(fixedExpectedVal, 0, 16));
    }

    // 更新日志显示
    //emit logMessage(QString("更新双通道图像显示: 帧ID %1, pixelA有效占比: %.4f, pixelB有效占比: %.4f").arg(frameId).arg(validRatioA).arg(validRatioB));
}

void MainProcess::resetFrameCounter() {
    m_currentFrameCount = 0;
    m_targetFrameCount = 0;
}

void MainProcess::onLogMessage(const QString &msg)
{
    // 输出到状态栏与控制台
    statusBar()->showMessage(msg, 5000);
    qDebug() << "[AppLog]" << msg;

    // 追加到日志文本框
    if (logTextEdit) {
        logTextEdit->append(msg);
        // 自动滚动到底部
        logTextEdit->moveCursor(QTextCursor::End);
    }
}

void MainProcess::onClearLogClicked()
{
    if (logTextEdit) {
        logTextEdit->clear();
        statusBar()->showMessage("日志已清空", 2000);
    }
}

//这个函数好像也没用上
void MainProcess::onColorbarDataUpdated(const QVector<uint16_t> &ticks, const QStringList &labels)
{
    // 保存当前的ticks和labels，用于后续colorbar生成
    m_currentTicks = ticks;
    m_currentTickLabels = labels;

    // 将uint16_t类型的ticks转换为int类型，用于generateColorbar函数
    QVector<int> intTicks;
    for (const auto &tick : ticks) {
        intTicks.append(static_cast<int>(tick));
    }

    // 更新通道1的colorbar（单通道模式）
    if (vth1ColorbarLabel && vth1ImageLabel && !originalImage.isNull()) {
        // 使用统一大小的colorbar
        QImage colorbar = generateColorbar(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT, intTicks, labels);
        vth1ColorbarLabel->setPixmap(QPixmap::fromImage(colorbar));
        // 设置固定大小
        vth1ColorbarLabel->setFixedSize(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT);
        // 添加工具提示
        vth1ColorbarLabel->setToolTip("计数值 (蓝→红: 小→大)");
    }

    // 更新通道2的colorbar（双通道模式）
    if (vth2ColorbarLabel && vth2ImageLabel && !channelBImage.isNull()) {
        // 使用统一大小的colorbar
        QImage colorbar = generateColorbar(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT, intTicks, labels);
        vth2ColorbarLabel->setPixmap(QPixmap::fromImage(colorbar));
        // 设置固定大小
        vth2ColorbarLabel->setFixedSize(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT);
        // 添加工具提示
        vth2ColorbarLabel->setToolTip("计数值 (蓝→红: 小→大)");
    }
}

void MainProcess::onResetClicked()
{
    statusBar()->showMessage("执行ASIC复位操作...");
    QMessageBox::information(this, "复位", "ASIC复位已完成");

    for (int i = 0; i < 4; i++) {
        vth1Dac[i]->setText("110");
        vth2Dac[i]->setText("110");
    }
    vthTestEdit->setText("42");
    digitalTestPattern->setCurrentIndex(0);

    // call core reset
    if (core) core->resetDevice();
}

void MainProcess::onGateClicked()
{
    if (!core) return;

    // 读取test_counterEdit中的数值，但不再自动更改
    int val = 0;
    bool ok = false;
    if (testCounterEdit) {
        val = testCounterEdit->text().trimmed().toInt(&ok, 10);
    }
    if (!ok || (val != 0 && val != 1)) {
        val = 0; // 非法输入时按0处理
    }

    // 根据读取的值设置Gate状态
    if (val == 0) {
        core->setGate(false);
        gateButton->setStyleSheet("QPushButton { background-color: #0969da; color: white; }");
        statusBar()->showMessage("test_counter=0 -> 执行 Gate=OFF");
    } else {
        core->setGate(true);
        gateButton->setStyleSheet("");
        statusBar()->showMessage("test_counter=1 -> 执行 Gate=ON");
    }
}

void MainProcess::onWorkDebugClicked()
{
    // 从下拉框中读取模式设置
    QString modeText = modeSelectComboBox ? modeSelectComboBox->currentText() : "调试模式";
    bool isWorkMode = (modeText == "工作模式");
    QString logText = isWorkMode ? "切换到工作模式" : "切换到调试模式";

    // 调用AppCore中的方法设置工作/调试模式
    if (core) {
        bool ok = core->setWorkDebugMode(isWorkMode);
        statusBar()->showMessage(logText + (ok ? " 成功" : " 失败"));
    }

    // 更新按钮状态
    workDebugButton->setText(modeText);
    workDebugButton->setStyleSheet(isWorkMode ?
        "QPushButton { background-color: #4CAF50; color: white; }" :
        "QPushButton { background-color: #FF9800; color: white; }"
    );

    // 更新当前模式显示标签
    if (currentModeLabel) {
        currentModeLabel->setText(modeText);
        currentModeLabel->setStyleSheet(isWorkMode ?
            "QLabel { border: 1px solid #4CAF50; padding: 5px; background-color: #e8f5e9; color: #2e7d32; }" :
            "QLabel { border: 1px solid #FF9800; padding: 5px; background-color: #fff3e0; color: #e65100; }"
        );
    }
}

void MainProcess::onCollectClicked()
{
    if (!core) return;

    if (collectButton->text() == "采集") {
        // 询问用户需要采集的帧数
        bool ok;
        int frameCount = QInputDialog::getInt(this, "输入采集帧数", "请输入需要采集的帧数:",
                                            10, 1, 99999, 1, &ok);

        if (!ok) return; // 用户取消操作

        // 重置计数器
        resetFrameCounter();
        m_targetFrameCount = frameCount;

        // 设置AppCore中的目标帧数
        core->setTargetFrameCount(frameCount);

        statusBar()->showMessage("开始TCP数据采集...");
        collectButton->setEnabled(false);

        // 确保TCP连接已建立并启动数据采集
        if (!core->isRunning()) {
            core->startAcquisition();
        }

        // 回到UI线程更新状态
        QMetaObject::invokeMethod(this, [this]() {
            statusBar()->showMessage(QString("数据采集已开始，目标帧数: %1，当前帧数: 0").arg(m_targetFrameCount));
            collectButton->setStyleSheet("QPushButton { background-color: #f44336; color: white; }");
            collectButton->setText("停止采集");
            collectButton->setEnabled(true);

            // 启动帧率更新定时器
            if (!fpsUpdateTimer) {
                fpsUpdateTimer = new QTimer(this);
                connect(fpsUpdateTimer, &QTimer::timeout, this, [this]() {
                    if (core && fpsStatusLabel) {
                        fpsStatusLabel->setText(QString("帧率: %1 fps").arg(core->getCurrentFrameRate()));
                    }
                });
            }
            fpsUpdateTimer->start(1000); // 每秒更新一次
        }, Qt::QueuedConnection);
    } else {
        // 停止采集
        core->stopAcquisition();
        statusBar()->showMessage(QString("数据采集已停止，实际采集帧数: %1").arg(core->getTotalProcessedFrames()));
        collectButton->setStyleSheet("QPushButton { background-color: #4CAF50; color: white; }");
        collectButton->setText("采集");

        // 停止帧率更新定时器
        if (fpsUpdateTimer) {
            fpsUpdateTimer->stop();
            fpsStatusLabel->setText("帧率: -- fps");
        }
    }
}
//此函数已废弃
void MainProcess::onWriteConfigClicked()
{
    if (!core) return;

    QString iniPath = QDir::current().filePath("configure.ini");
    if (!QFile::exists(iniPath)) {
        QByteArray ini;
        ini.append("[ChipReset]\n");
        ini.append("addr=0x00000003\n");
        ini.append("val=0x01\n");
        ini.append("delay_ms=500\n\n");

        ini.append("[ConfigReset]\n");
        ini.append("addr=0x00000001\n");
        ini.append("val=0x01\n");
        ini.append("delay_ms=100\n\n");

        ini.append("[DAC]\n");
        ini.append("addr1=0x00010000\nval1=0x82\n");
        ini.append("addr2=0x00010001\nval2=0x6E\n");
        ini.append("addr3=0x00010002\nval3=0x6E\n");
        ini.append("addr4=0x00010003\nval4=0x6E\n");
        ini.append("addr5=0x00010004\nval5=0x6E\n");
        ini.append("addr6=0x00010005\nval6=0x6E\n");
        ini.append("addr7=0x00010006\nval7=0x6E\n");
        ini.append("addr8=0x00010007\nval8=0x6E\n");
        ini.append("addr9=0x00010008\nval9=0x6E\n");
        ini.append("addr10=0x00010009\nval10=0x2A\n");
        ini.append("addr11=0x0001000A\nval11=0x2A\n");
        ini.append("addr12=0x0001000B\nval12=0x2A\n");
        ini.append("addr13=0x0001000C\nval13=0x2A\n");
        ini.append("addr14=0x0001000D\nval14=0x54\n");
        ini.append("addr15=0x0001000E\nval15=0x2A\n");
        ini.append("addr16=0x0001000F\nval16=0x2A\n");
        ini.append("addr17=0x00010010\nval17=0x2A\n");
        ini.append("addr18=0x00010011\nval18=0x05\n");
        ini.append("addr19=0x00010012\nval19=0x2A\n");
        ini.append("addr20=0x00010013\nval20=0x14\n");
        ini.append("addr21=0x00010014\nval21=0x2A\n");
        ini.append("addr22=0x00010015\nval22=0xFF\n");
        ini.append("addr23=0x00010016\nval23=0xFF\n");
        ini.append("addr24=0x00010017\nval24=0x08\n\n");

        ini.append("[DacCommit]\n");
        ini.append("addr=0x0001001F\n");
        ini.append("val=0x01\n\n");

        ini.append("[Array]\n");
        ini.append("rows=128\ncols=24\n");
        ini.append("reset_addr=0x0002001F\nreset_val=0x00\n");
        ini.append("start_addr=0x0002001F\nstart_val=0x02\n");
        ini.append("start_delay_ms=150\n");
        ini.append("per_pixel_addr1=0x00020003\nper_pixel_val1=0x00\n");
        ini.append("per_pixel_addr2=0x00020004\nper_pixel_val2=0x00\n");
        ini.append("per_pixel_addr3=0x00020005\nper_pixel_val3=0x00\n");
        ini.append("per_pixel_addr4=0x00020006\nper_pixel_val4=0x00\n");
        ini.append("commit_addr=0x0002001F\ncommit_val=0x03\n");
        ini.append("end_addr=0x0002001F\nend_val=0x00\n");
        ini.append("end_delay_ms=50\n\n");

        ini.append("[Gate]\n");
        ini.append("addr=0x00000002\n");
        ini.append("val=0x01\n");

        QFile f(iniPath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            f.write(ini);
            f.close();
            statusBar()->showMessage(QString("已生成默认配置文件: %1").arg(iniPath), 4000);
        } else {
            statusBar()->showMessage(QString("生成配置文件失败: %1").arg(iniPath), 4000);
        }
    }

    // 启动异步配置写入任务
    core->applyIniConfig(iniPath);
}

// onApplyVth1Clicked和onApplyVth2Clicked函数已被onWriteBoardConfigClicked功能包含，已移除

void MainProcess::updateConnectionStatus(bool connected) {
    if (!connectionStatusLabel) return;

    // 增大连接状态圆圈的尺寸
    QPixmap pixmap(40, 40);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(QBrush(connected ? Qt::green : Qt::red));
    painter.drawEllipse(0, 0, 39, 39);
    connectionStatusLabel->setPixmap(pixmap);
}

void MainProcess::onConnectDeviceClicked() {
    QString ip = ipEdit->text().trimmed();
    if (ip.isEmpty()) {
        statusBar()->showMessage("请输入设备IP地址");
        return;
    }

    // 使用默认端口并启用TCP客户端模式
    core->setTcpClientMode(true);
    core->configureNetwork(ip);

    // 直接启动TCP连接（只建立连接，不开始数据采集）
    bool connected = core->startAcquisition();

    if (connected) {
        // 连接成功后停止自动数据采集，等待用户点击采集按钮
        core->stopAcquisition();
        statusBar()->showMessage("TCP连接成功，请先点击'写入配置信息'按钮配置设备，然后点击'采集'按钮开始数据采集");
        updateConnectionStatus(true);
        writeUdpDataButton->setEnabled(true);
        collectButton->setEnabled(true);
        connectAction->setEnabled(false);
    } else {
        statusBar()->showMessage("TCP连接失败，请检查IP地址和网络连接");
        updateConnectionStatus(false);
    }
}

void MainProcess::onWriteUdpDataClicked()
{
    if (!core) return;

    statusBar()->showMessage("正在执行UDP配置...");
    writeUdpDataButton->setEnabled(false);
    // 解析值的辅助函数（输入为十进制，内部保持十六进制处理）
    auto parseValue = [](const QString &s) -> uint8_t {
        QString t = s.trimmed();
        bool ok = false;

        // 直接按十进制解析输入
        int v = t.toInt(&ok, 10);//后面的10/16这些是输入的数的进制

        return static_cast<uint8_t>(ok ? v : 0);//ok是判断解析是否成功
    };
    // 3. 32'h00020003 Cal_enable值
    uint8_t calEnable = calEnableCheck->isChecked() ? 0x01 : 0x00;

    // 4. 32'h00020004 POL值（从组合框索引转换为实际值）
    uint8_t pol = static_cast<uint8_t>(polComboBox->currentIndex());

    // 5. LDAC值（用于地址32'h00020005和32'h00020006）
    uint8_t ldacVth1 = parseValue(ldacVth1Edit->text());
    uint8_t ldacVth2 = parseValue(ldacVth2Edit->text());
    core->chipReset();
    QThread::msleep(200);
    core->configReset();
    QThread::msleep(100);
    onWriteBoardConfigClicked();//面板上参数＋writeDacDefaults
    onGateClicked();
    // 使用线程池异步入队任务，串行执行避免UI卡顿
    pool->enqueue([this,calEnable,pol,ldacVth1,ldacVth2]() {
        try {
            // 执行UDP配置前，提高日志限流阈值以应对runArrayConfigZero的大量日志
            // pool->setLogBatchSize(500); // 临时增加批次大小
            // pool->setLogThrottleRate(30); // 临时加快处理速度

            // 使用线程池的日志功能，避免直接emit导致的跨线程问题
            pool->logMessage("开始执行UDP配置...");
            //core->triggerDacCommit();

            pool->logMessage("执行数组配置零值...");
            core->runArrayConfigZero(calEnable,pol,ldacVth1,ldacVth2); // 这里会产生大量日志，现在已被限流

            // 延迟确保配置完成
            std::this_thread::sleep_for(std::chrono::milliseconds(200));

            // 恢复默认日志限流配置
            // pool->setLogBatchSize(200);
            // pool->setLogThrottleRate(50);

            // // 使用invokeMethod确保在主线程执行UI操作
            // QMetaObject::invokeMethod(this, [this]() {
            //     onGateClicked();
            // }, Qt::BlockingQueuedConnection);

            // statusBar()->showMessage("UDP配置完成");

        } catch (const std::exception &e) {
            // 异常处理并恢复默认配置
            pool->setLogBatchSize(200);
            pool->setLogThrottleRate(50);
            QString errorMsg = QString("UDP配置过程异常: %1").arg(e.what());
            pool->logMessage(errorMsg, true); // 强制发送错误日志
        }
    });

    // 回到UI线程更新状态
    statusBar()->showMessage("UDP配置完成");
    writeUdpDataButton->setEnabled(true);
}

void MainProcess::onViewFrameClicked()
{
    // 弹出输入框获取要查看的帧数
    bool ok;
    int frameIndex = QInputDialog::getInt(this, "查看指定帧",
                                         "请输入要查看的帧数:",
                                         1, 1, 999999, 1, &ok);

    if (ok) {
        // 构建图像文件名 (格式: frame_000001_A, frame_000001_B)
        QString frameNum = QString("%1").arg(frameIndex, 6, 10, QLatin1Char('0'));
        QString imageDir = "D:/Data/images/";

        QString channelAFilePath = imageDir + "frame_" + frameNum + "_A.tiff";
        QString channelBFilePath = imageDir + "frame_" + frameNum + "_B.tiff";

        // 构建colorbar文件路径 (格式: frame_000001_A_colorbar, frame_000001_B_colorbar)
        QString colorbarAFilePath = imageDir + "frame_" + frameNum + "_A_colorbar.tiff";
        QString colorbarBFilePath = imageDir + "frame_" + frameNum + "_B_colorbar.tiff";

        // 检查文件是否存在
        if (QFile::exists(channelAFilePath) && QFile::exists(channelBFilePath)) {
            // 加载图像
            QImage channelA = QImage(channelAFilePath);
            QImage channelB = QImage(channelBFilePath);

            if (!channelA.isNull() && !channelB.isNull()) {
                // 更新当前显示的帧ID
                this->m_currentDisplayFrameId = frameIndex;

                // 更新原始图像变量
                channelAImage = channelA;
                channelBImage = channelB;

                // 重置缩放状态
                isZoomed = false;
                currentZoomRect = QRect();
                zoomStatusLabel->setText("缩放状态: 原始");

                // 调用onDualFrameUpdated函数来显示图像，确保与采集时的显示方式一致
                onDualFrameUpdated(channelA, channelB, frameIndex, 100.0, 100.0, 0);

                // 加载colorbar图像或实时生成 - 使用统一的固定大小

                if (vth1ColorbarLabel) {
                    if (QFile::exists(colorbarAFilePath)) {
                        QImage colorbarA = QImage(colorbarAFilePath);
                        if (!colorbarA.isNull()) {
                            // 不使用scaled，确保colorbar大小固定
                            vth1ColorbarLabel->setPixmap(QPixmap::fromImage(colorbarA));
                        } else {
                            // 如果加载失败，实时生成colorbar
                            QVector<int> ticks;
                            QStringList tickLabels;
                            getAdaptiveTicks(channelA, MAX_14BIT, 0, ticks, tickLabels);
                            QImage colorbar = generateColorbar(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT, ticks, tickLabels);
                            vth1ColorbarLabel->setPixmap(QPixmap::fromImage(colorbar));
                        }
                    } else {
                        // 如果文件不存在，实时生成colorbar
                        QVector<int> ticks;
                        QStringList tickLabels;
                        getAdaptiveTicks(channelA, MAX_14BIT, 0, ticks, tickLabels);
                        QImage colorbar = generateColorbar(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT, ticks, tickLabels);
                        vth1ColorbarLabel->setPixmap(QPixmap::fromImage(colorbar));
                    }
                    // 设置固定大小
                    vth1ColorbarLabel->setFixedSize(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT);
                    // 添加工具提示
                    vth1ColorbarLabel->setToolTip("计数值 (蓝→红: 小→大)");
                }

                if (vth2ColorbarLabel) {
                    if (QFile::exists(colorbarBFilePath)) {
                        QImage colorbarB = QImage(colorbarBFilePath);
                        if (!colorbarB.isNull()) {
                            // 不使用scaled，确保colorbar大小固定
                            vth2ColorbarLabel->setPixmap(QPixmap::fromImage(colorbarB));
                        } else {
                            // 如果加载失败，实时生成colorbar
                            QVector<int> ticks;
                            QStringList tickLabels;
                            getAdaptiveTicks(channelB, MAX_14BIT, 0, ticks, tickLabels);
                            QImage colorbar = generateColorbar(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT, ticks, tickLabels);
                            vth2ColorbarLabel->setPixmap(QPixmap::fromImage(colorbar));
                        }
                    } else {
                        // 如果文件不存在，实时生成colorbar
                        QVector<int> ticks;
                        QStringList tickLabels;
                        getAdaptiveTicks(channelB, MAX_14BIT, 0, ticks, tickLabels);
                        QImage colorbar = generateColorbar(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT, ticks, tickLabels);
                        vth2ColorbarLabel->setPixmap(QPixmap::fromImage(colorbar));
                    }
                    // 设置固定大小
                    vth2ColorbarLabel->setFixedSize(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT);
                    // 添加工具提示
                    vth2ColorbarLabel->setToolTip("计数值 (蓝→红: 小→大)");
                }

                onLogMessage(QString("已加载并显示第 %1 帧的A、B通道图像及其colorbar").arg(frameIndex));
            } else {
                QMessageBox::warning(this, "加载失败", "图像文件格式错误或损坏！");
                onLogMessage(QString("警告：第 %1 帧图像格式错误或损坏").arg(frameIndex));
            }
        } else {
            QMessageBox::warning(this, "文件不存在", QString("未找到第 %1 帧的图像文件！").arg(frameIndex));
            onLogMessage(QString("错误：未找到第 %1 帧的图像文件").arg(frameIndex));
        }
    }
}

void MainProcess::onAccumulateFramesClicked()
{
    // 首先询问用户是否使用连续帧
    QMessageBox::StandardButton reply;
    reply = QMessageBox::question(this, "帧类型选择", "是否使用连续的帧进行累积？",
                                  QMessageBox::Yes | QMessageBox::No);

    // 存储要处理的帧列表
    QList<int> framesToProcess;

    // 检查core是否存在
    if (!core) {
        QMessageBox::warning(this, "错误", "核心模块未初始化！");
        onLogMessage("错误：核心模块未初始化");
        return;
    }

    // 获取已处理的帧数量
    int totalProcessedFrames = core->getProcessedFramesCount();
    if (totalProcessedFrames == 0) {
        QMessageBox::warning(this, "错误", "没有可处理的帧数据！");
        onLogMessage("错误：没有可处理的帧数据");
        return;
    }

    if (reply == QMessageBox::Yes) {
        // 使用连续帧的情况，保持原有的范围选择界面
        QDialog dialog(this);
        dialog.setWindowTitle("连续帧累积设置");
        QVBoxLayout *layout = new QVBoxLayout(&dialog);

        QHBoxLayout *formLayout = new QHBoxLayout();
        QSpinBox *startFrameSpinBox = new QSpinBox();
        startFrameSpinBox->setRange(1, totalProcessedFrames);
        startFrameSpinBox->setValue(1);
        QLabel *startFrameLabel = new QLabel("起始帧数:");
        formLayout->addWidget(startFrameLabel);
        formLayout->addWidget(startFrameSpinBox);
        formLayout->addStretch();

        QSpinBox *endFrameSpinBox = new QSpinBox();
        endFrameSpinBox->setRange(1, totalProcessedFrames);
        endFrameSpinBox->setValue(qMin(10, totalProcessedFrames));
        formLayout->addStretch();
        QLabel *endFrameLabel = new QLabel("结束帧数:");
        formLayout->addWidget(endFrameLabel);
        formLayout->addWidget(endFrameSpinBox);

        layout->addLayout(formLayout);

        QHBoxLayout *buttonLayout = new QHBoxLayout();
        QPushButton *okButton = new QPushButton("确定");
        QPushButton *cancelButton = new QPushButton("取消");
        buttonLayout->addWidget(okButton);
        buttonLayout->addWidget(cancelButton);
        layout->addLayout(buttonLayout);

        connect(okButton, &QPushButton::clicked, &dialog, &QDialog::accept);
        connect(cancelButton, &QPushButton::clicked, &dialog, &QDialog::reject);

        if (dialog.exec() != QDialog::Accepted) {
            return; // 用户取消操作
        }

        int startFrame = startFrameSpinBox->value();
        int endFrame = endFrameSpinBox->value();

        // 验证起始帧小于结束帧
        if (startFrame > endFrame) {
            QMessageBox::warning(this, "输入错误", "起始帧数必须小于或等于结束帧数！");
            return;
        }

        // 生成连续的帧列表
        for (int i = startFrame; i <= endFrame; ++i) {
            framesToProcess.append(i);
        }
    } else {
        // 使用非连续帧的情况，创建专门的输入界面
        QDialog dialog(this);
        dialog.setWindowTitle("非连续帧累积设置");
        dialog.resize(400, 300);

        QVBoxLayout *layout = new QVBoxLayout(&dialog);

        // 帧数显示列表
        QListWidget *frameListWidget = new QListWidget();
        frameListWidget->setSelectionMode(QAbstractItemView::SingleSelection);
        layout->addWidget(new QLabel("已添加的帧数:") , 0, Qt::AlignLeft);
        layout->addWidget(frameListWidget, 1);

        // 帧数输入区域
        QHBoxLayout *inputLayout = new QHBoxLayout();
        inputLayout->addWidget(new QLabel("帧数:"));

        QSpinBox *frameSpinBox = new QSpinBox();
        frameSpinBox->setRange(1, totalProcessedFrames);
        frameSpinBox->setValue(1);
        inputLayout->addWidget(frameSpinBox);

        QPushButton *addButton = new QPushButton("添加帧");
        inputLayout->addWidget(addButton);

        layout->addLayout(inputLayout);

        // 底部按钮区域
        QHBoxLayout *buttonLayout = new QHBoxLayout();
        QPushButton *removeButton = new QPushButton("移除选中帧");
        removeButton->setEnabled(false);
        buttonLayout->addWidget(removeButton);

        buttonLayout->addStretch();

        QPushButton *okButton = new QPushButton("完成");
        okButton->setEnabled(false); // 初始禁用，直到添加了帧数
        QPushButton *cancelButton = new QPushButton("取消");
        buttonLayout->addWidget(okButton);
        buttonLayout->addWidget(cancelButton);

        layout->addLayout(buttonLayout);

        // 连接信号和槽
        connect(addButton, &QPushButton::clicked, [&]() {
            int frameNum = frameSpinBox->value();
            // 检查是否已添加
            bool alreadyExists = false;
            for (int i = 0; i < frameListWidget->count(); ++i) {
                if (frameListWidget->item(i)->text().toInt() == frameNum) {
                    alreadyExists = true;
                    break;
                }
            }

            if (!alreadyExists) {
                frameListWidget->addItem(QString::number(frameNum));
                framesToProcess.append(frameNum);
                okButton->setEnabled(true);
                // 自动选择新添加的项
                frameListWidget->setCurrentRow(frameListWidget->count() - 1);
            } else {
                //QMessageBox::warning(&dialog, "提示", "该帧数已添加！");
            }
        });

        connect(frameListWidget, &QListWidget::itemSelectionChanged, [&]() {
            removeButton->setEnabled(!frameListWidget->selectedItems().isEmpty());
        });

        connect(removeButton, &QPushButton::clicked, [&]() {
            QListWidgetItem *selectedItem = frameListWidget->selectedItems().first();
            if (selectedItem) {
                int frameNum = selectedItem->text().toInt();
                framesToProcess.removeAll(frameNum);
                delete selectedItem;
                okButton->setEnabled(!framesToProcess.isEmpty());
            }
        });

        connect(okButton, &QPushButton::clicked, &dialog, &QDialog::accept);
        connect(cancelButton, &QPushButton::clicked, &dialog, &QDialog::reject);

        // 允许按Enter键添加帧
        connect(frameSpinBox, &QSpinBox::editingFinished, [addButton]() {
            addButton->animateClick(); // 调用无参版本的animateClick
        });

        if (dialog.exec() != QDialog::Accepted) {
            return; // 用户取消操作
        }

        if (framesToProcess.isEmpty()) {
            QMessageBox::warning(this, "操作失败", "请至少添加一个帧数！");
            return;
        }

        // 对非连续帧列表进行排序，方便后续处理
        std::sort(framesToProcess.begin(), framesToProcess.end());
    }

    // 重置累积图像
    accumulatedChannelA = QImage();
    accumulatedChannelB = QImage();

    QMessageBox::information(this, "处理中", "正在进行多帧累积，请稍候...");

    int loadedFrames = 0;

    // 安全检查：确保framesToProcess不为空
    if (framesToProcess.isEmpty()) {
        QMessageBox::warning(this, "操作失败", "没有需要处理的帧！");
        onLogMessage("错误：framesToProcess列表为空");
        return;
    }

    // 初始化基础积分图像存储
    QImage pixelA_integral;
    QImage pixelB_integral;
    QImage tempImageA, tempImageB; // 用于存储当前帧的临时图像

    // 清除之前的积分数据
    this->integralAData32.clear();
    this->integralBData32.clear();

    // 定义常量用于类型安全处理
    const uint16_t MAX_UINT16 = 65535; // std::numeric_limits<uint16_t>::max();
    const uint32_t MAX_UINT32 = 4294967295; // std::numeric_limits<uint32_t>::max();
    const uint16_t MAX_PIXEL_VALUE = 16383; // 根据用户提供的信息，单帧最大值为16383

    // 遍历指定的帧列表进行累积（适用于连续和非连续两种模式）
    // 遍历指定的帧列表进行累积（适用于连续和非连续两种模式）
    foreach (int frameNumber, framesToProcess) {
        // 从m_processedFrames获取帧数据（注意：索引从0开始，frameNumber从1开始）
        int frameIndex = 2*frameNumber - 1;
        int frameIndexB = 2*frameNumber;

        // 调试信息：记录正在处理的帧
        onLogMessage(QString("处理帧：%1（索引：%2）").arg(frameNumber).arg(frameIndex));

        // 获取帧数据
        QSharedPointer<Frame> frame = core->getProcessedFrame(frameIndex);
        if (!frame) {
            onLogMessage(QString("警告：第%1帧数据不存在或无效，已跳过").arg(frameNumber));
            continue;
        }

        // 图像尺寸定义（与MATLAB代码一致）
        const int width = 288;
        const int height = 256;

        // 如果是第一帧，初始化累积图像和32位积分数据
        if (pixelA_integral.isNull() || pixelB_integral.isNull()) {
            // 初始化QImage用于显示
            pixelA_integral = QImage(width, height, QImage::Format_Grayscale16);
            pixelB_integral = QImage(width, height, QImage::Format_Grayscale16);
            pixelA_integral.fill(0);
            pixelB_integral.fill(0);

            // 初始化32位积分数据（类似matlab中的uint32矩阵）
            this->integralAData32.resize(height);
            this->integralBData32.resize(height);
            for (int y = 0; y < height; ++y) {
                this->integralAData32[y].resize(width);
                this->integralBData32[y].resize(width);
                std::fill(this->integralAData32[y].begin(), this->integralAData32[y].end(), 0);
                std::fill(this->integralBData32[y].begin(), this->integralBData32[y].end(), 0);
            }
        }

        // 修正：按照交错存储的方式处理pixelA和pixelB数据
        for (int row = 0; row < height; ++row) {
            for (int col = 0; col < width; ++col) {
                // 计算在交错数据中的索引
                // 每个像素位置对应2个数据：pixelA和pixelB
                int pixelIndex = row * width + col;
                int baseIndex = pixelIndex * 2;  // pixelA的位置
                int baseIndexB = baseIndex + 1;  // pixelB的位置

                // 安全检查：确保索引不越界
                if (baseIndexB < frame->pixelData.size()) {
                    // 提取A/B通道像素值（14位）
                    uint16_t pixelA = frame->pixelData[baseIndex] & 0x3FFF;    // 偶数索引：pixelA
                    uint16_t pixelB = frame->pixelData[baseIndexB] & 0x3FFF;   // 奇数索引：pixelB

                    // 直接累加每帧的像素值到32位数据中（完全按照matlab实现：uint32累加）
                    uint32_t pixelAVal = static_cast<uint32_t>(pixelA);
                    uint32_t pixelBVal = static_cast<uint32_t>(pixelB);

                    // 溢出检查
                    if (this->integralAData32[row][col] > MAX_UINT32 - pixelAVal) {
                        this->integralAData32[row][col] = MAX_UINT32;
                        if (col % 100 == 0 && row % 100 == 0) {  // 减少日志频率
                            onLogMessage(QString("警告：第%1帧A通道像素位置(%2,%3)发生溢出，已截断").arg(frameNumber).arg(col).arg(row));
                        }
                    } else {
                        this->integralAData32[row][col] += pixelAVal;
                    }

                    if (this->integralBData32[row][col] > MAX_UINT32 - pixelBVal) {
                        this->integralBData32[row][col] = MAX_UINT32;
                        if (col % 100 == 0 && row % 100 == 0) {  // 减少日志频率
                            onLogMessage(QString("警告：第%1帧B通道像素位置(%2,%3)发生溢出，已截断").arg(frameNumber).arg(col).arg(row));
                          }
                      } else {
                          this->integralBData32[row][col] += pixelBVal;
                      }
                } else {
                    onLogMessage(QString("错误：第%1帧数据索引越界，位置(%2,%3)").arg(frameNumber).arg(col).arg(row));
                }
            }
        }

        loadedFrames++;
        onLogMessage(QString("成功处理第%1帧，像素数据大小：%2，交错存储格式").arg(frameNumber).arg(frame->pixelData.size()));
    }

    // 将32位积分数据转换回16位用于显示（类似matlab中的uint32到uint16的转换）
    if (loadedFrames > 0 && !pixelA_integral.isNull() && !pixelB_integral.isNull()) {
        uint32_t maxIntegralValA = 0, maxIntegralValB = 0;

        // 找到最大值并转换回16位图像（保持与matlab一致的积分值）
        for (int y = 0; y < pixelA_integral.height(); ++y) {
            ushort *integralAData = reinterpret_cast<ushort*>(pixelA_integral.scanLine(y));
            ushort *integralBData = reinterpret_cast<ushort*>(pixelB_integral.scanLine(y));

            for (int x = 0; x < pixelA_integral.width(); ++x) {
                // 更新最大值（与matlab中的maxIntegralVal逻辑一致）
                maxIntegralValA = std::max(maxIntegralValA, this->integralAData32[y][x]);
                maxIntegralValB = std::max(maxIntegralValB, this->integralBData32[y][x]);

                // 按照matlab的方式，我们需要保持积分值的真实比例
                // 对于显示，将32位值映射到16位范围，但在colorbar中显示真实的32位值
                // 这里直接截断到16位用于显示，但会在colorbar中显示真实值
                integralAData[x] = static_cast<ushort>(std::min(this->integralAData32[y][x], static_cast<uint32_t>(MAX_UINT16)));
                integralBData[x] = static_cast<ushort>(std::min(this->integralBData32[y][x], static_cast<uint32_t>(MAX_UINT16)));
            }
        }

        // 计算积分满量程（与matlab第686行逻辑完全一致）
        uint32_t maxPossibleIntegralVal = static_cast<uint32_t>(MAX_PIXEL_VALUE) * loadedFrames;
        onLogMessage(QString("基础积分模式（与matlab一致）：最大满量程值=%1，实际A通道最大值=%2，实际B通道最大值=%3")
                         .arg(maxPossibleIntegralVal).arg(maxIntegralValA).arg(maxIntegralValB));

        // 记录最大积分值（完全按照matlab实现）
        onLogMessage(QString("帧累积完成（基础积分）：处理了%1帧，A通道最大积分值=%2，B通道最大积分值=%3").arg(loadedFrames).arg(maxIntegralValA).arg(maxIntegralValB));
    }

    if (loadedFrames > 0 && !pixelA_integral.isNull() && !pixelB_integral.isNull()) {
        // 使用Jet色图转换图像为彩色
        auto convertToJetColor = [](const QImage &grayImage) -> QImage {
            QImage colorImage(grayImage.size(), QImage::Format_RGB32);

            // 找到最大值用于归一化
            ushort maxVal = 0;
            for (int y = 0; y < grayImage.height(); ++y) {
                const ushort *data = reinterpret_cast<const ushort*>(grayImage.scanLine(y));
                maxVal = qMax(maxVal, *std::max_element(data, data + grayImage.width()));
            }

            // Jet色图转换
            for (int y = 0; y < grayImage.height(); ++y) {
                const ushort *grayData = reinterpret_cast<const ushort*>(grayImage.scanLine(y));
                QRgb *colorData = reinterpret_cast<QRgb*>(colorImage.scanLine(y));

                for (int x = 0; x < grayImage.width(); ++x) {
                    double normalized = static_cast<double>(grayData[x]) / maxVal;
                    // Jet色图：蓝→青→黄→红
                    double r, g, b;
                    if (normalized < 0.25) {
                        r = 0;
                        g = 4 * normalized;
                        b = 1;
                    } else if (normalized < 0.5) {
                        r = 0;
                        g = 1;
                        b = 1 - 4 * (normalized - 0.25);
                    } else if (normalized < 0.75) {
                        r = 4 * (normalized - 0.5);
                        g = 1;
                        b = 0;
                    } else {
                        r = 1;
                        g = 1 - 4 * (normalized - 0.75);
                        b = 0;
                    }

                    colorData[x] = qRgb(static_cast<int>(r * 255), static_cast<int>(g * 255), static_cast<int>(b * 255));
                }
            }

            return colorImage;
        };

        // 转换为Jet彩色图像
        QImage pixelA_integral_color = convertToJetColor(pixelA_integral);
        QImage pixelB_integral_color = convertToJetColor(pixelB_integral);

        // 创建一个新窗口来显示累积结果
        QMainWindow *resultWindow = new QMainWindow(this);
        resultWindow->setWindowTitle(QString("所有帧累计显示（共%1帧，基础积分）").arg(loadedFrames));
        resultWindow->resize(1200, 600);

        // 创建一个网格布局的中央部件
        QWidget *centralWidget = new QWidget(resultWindow);
        QGridLayout *gridLayout = new QGridLayout(centralWidget);

        // 创建标签用于显示图像和colorbar
        QLabel *labelA_integral = new QLabel(centralWidget);
        QLabel *labelB_integral = new QLabel(centralWidget);

        // 设置标签的对象名称，用于识别积分图像
        labelA_integral->setObjectName("pixelA_integral_label");
        labelB_integral->setObjectName("pixelB_integral_label");

        // 关键修改：使用与主窗口相同的标签大小
       // if (vth1ImageLabel && vth2ImageLabel) {
            // 获取主窗口标签的当前大小
       //     QSize labelSize = vth1ImageLabel->size();

            // 如果主窗口标签有大小策略，使用sizeHint
            // if (labelSize.isEmpty() || labelSize.isNull()) {
            //     labelSize = vth1ImageLabel->sizeHint();
            // }

            // 确保大小有效，否则使用默认值
            // if (labelSize.isValid() && !labelSize.isEmpty()) {
            //     // 设置固定大小与主窗口一致
            //     labelA_integral->setFixedSize(labelSize);
            //     labelB_integral->setFixedSize(labelSize);
            // } else {
                // 使用默认图像尺寸
                // labelA_integral->setFixedSize(288, 256);
                // labelB_integral->setFixedSize(288, 256);
           // }
      //  } else {
            // 如果主窗口标签不可用，使用默认大小
            labelA_integral->setFixedSize(288, 256);
            labelB_integral->setFixedSize(288, 256);
      //  }

        // 创建colorbar标签
        QLabel *colorbarA_integral = new QLabel(centralWidget);
        QLabel *colorbarB_integral = new QLabel(centralWidget);

        // 设置标签的缩放和显示属性
        labelA_integral->setScaledContents(true);
        labelB_integral->setScaledContents(true);
        colorbarA_integral->setScaledContents(false); // colorbar不缩放，使用固定大小
        colorbarB_integral->setScaledContents(false); // colorbar不缩放，使用固定大小

        // 获取自适应刻度
        auto getTicksAndLabels = [this](const QImage &image, uint16_t maxVal) -> QPair<QVector<int>, QStringList> {
            QVector<int> ticks;
            QStringList labels;
            getAdaptiveTicks(image, static_cast<int>(maxVal), 0, ticks, labels);
            return {ticks, labels};
        };

        // 基础积分colorbar - 使用32位积分的最大值
        uint32_t maxIntegralValA = 0, maxIntegralValB = 0;
        for (int y = 0; y < pixelA_integral.height(); ++y) {
            maxIntegralValA = std::max(maxIntegralValA, *std::max_element(integralAData32[y].begin(), integralAData32[y].end()));
            maxIntegralValB = std::max(maxIntegralValB, *std::max_element(integralBData32[y].begin(), integralBData32[y].end()));
        }

        // 调整标签显示真实的32位积分值
        QVector<int> ticksA_integral;
        QStringList labelsA_integral;
        QVector<int> ticksB_integral;
        QStringList labelsB_integral;

        // 为32位积分值生成合适的刻度（与matlab第726-730行逻辑一致）
        if (maxIntegralValA > 0) {
            // 按照matlab的方式，生成5个均匀分布的刻度，显示真实的32位积分值
            for (int i = 0; i <= 5; ++i) {
                uint32_t tickValue = static_cast<uint32_t>((i / 5.0) * maxIntegralValA);
                ticksA_integral.append(static_cast<int>((i / 5.0) * 65535)); // 映射到0-65535范围用于colorbar生成
                labelsA_integral.append(QString::number(tickValue)); // 显示真实的32位积分值
            }
        }

        if (maxIntegralValB > 0) {
            // 按照matlab的方式，生成5个均匀分布的刻度，显示真实的32位积分值
            for (int i = 0; i <= 5; ++i) {
                uint32_t tickValue = static_cast<uint32_t>((i / 5.0) * maxIntegralValB);
                ticksB_integral.append(static_cast<int>((i / 5.0) * 65535)); // 映射到0-65535范围用于colorbar生成
                labelsB_integral.append(QString::number(tickValue)); // 显示真实的32位积分值
            }
        }

        // 如果没有生成刻度，使用默认值
        if (ticksA_integral.isEmpty()) {
            getAdaptiveTicks(pixelA_integral, 65535, 0, ticksA_integral, labelsA_integral);
        }
        if (ticksB_integral.isEmpty()) {
            getAdaptiveTicks(pixelB_integral, 65535, 0, ticksB_integral, labelsB_integral);
        }

        QImage colorbarImgA_integral = generateColorbar(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT, ticksA_integral, labelsA_integral);
        QImage colorbarImgB_integral = generateColorbar(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT, ticksB_integral, labelsB_integral);

        // 设置图像到标签
        labelA_integral->setPixmap(QPixmap::fromImage(pixelA_integral_color));
        labelB_integral->setPixmap(QPixmap::fromImage(pixelB_integral_color));

        colorbarA_integral->setPixmap(QPixmap::fromImage(colorbarImgA_integral));
        colorbarB_integral->setPixmap(QPixmap::fromImage(colorbarImgB_integral));

        // 设置colorbar固定大小
        colorbarA_integral->setFixedSize(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT);
        colorbarB_integral->setFixedSize(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT);

        // 添加工具提示
        colorbarA_integral->setToolTip("像素值颜色映射(由暗到亮)");
        colorbarB_integral->setToolTip("像素值颜色映射(由暗到亮)");

        // 创建标题标签，包含更多信息（与matlab第735-739行显示一致）
        QLabel *titleA_integral = new QLabel(
            QString("pixelA - 基础积分累加\n累计帧数: %1\n最大积分值: %2").arg(loadedFrames).arg(maxIntegralValA),
            centralWidget);
        QLabel *titleB_integral = new QLabel(
            QString("pixelB - 基础积分累加\n累计帧数: %1\n最大积分值: %2").arg(loadedFrames).arg(maxIntegralValB),
            centralWidget);

        // 设置字体为SimSun
        QFont font("SimSun", 9);
        titleA_integral->setFont(font);
        titleB_integral->setFont(font);
        titleA_integral->setAlignment(Qt::AlignCenter);
        titleB_integral->setAlignment(Qt::AlignCenter);

        // 布局：第一行是pixelA的基础积分，第二行是pixelB的基础积分
        // 每行：图像 + colorbar
        gridLayout->addWidget(titleA_integral, 0, 0, 1, 2, Qt::AlignCenter);
        gridLayout->addWidget(titleB_integral, 2, 0, 1, 2, Qt::AlignCenter);

        gridLayout->addWidget(labelA_integral, 1, 0);
        gridLayout->addWidget(colorbarA_integral, 1, 1);

        gridLayout->addWidget(labelB_integral, 3, 0);
        gridLayout->addWidget(colorbarB_integral, 3, 1);

        // 设置布局间距
        gridLayout->setHorizontalSpacing(10);
        gridLayout->setVerticalSpacing(20);

        // 设置中央部件
        resultWindow->setCentralWidget(centralWidget);

        // 显示结果窗口
        resultWindow->show();

        // 根据帧类型显示不同的日志消息
        if (framesToProcess.size() == 1) {
            // 单帧情况
            onLogMessage(QString("已完成第 %1 帧的处理，基础积分已显示").arg(framesToProcess.first()));
        } else if (framesToProcess.size() > 1 && framesToProcess.last() - framesToProcess.first() + 1 == framesToProcess.size()) {
            // 连续帧情况
            onLogMessage(QString("已完成 %1-%2 帧的累积，共成功加载 %3 帧，基础积分已显示").arg(framesToProcess.first()).arg(framesToProcess.last()).arg(loadedFrames));
        } else {
            // 非连续帧情况
            onLogMessage(QString("已完成 %1 个不连续帧的累积，共成功加载 %2 帧，基础积分已显示").arg(framesToProcess.size()).arg(loadedFrames));
        }
    } else {
        QMessageBox::warning(this, "操作失败", "未能加载到有效图像帧进行累积！");
        onLogMessage("错误：未能加载到有效图像帧进行累积");
    }
}

void MainProcess::onWriteBoardConfigClicked()
{
    if (!core) return;

    // 解析值的辅助函数（输入为十进制，内部保持十六进制处理）
    auto parseValue = [](const QString &s) -> uint8_t {
        QString t = s.trimmed();
        bool ok = false;

        // 直接按十进制解析输入
        int v = t.toInt(&ok, 10);//后面的10/16这些是输入的数的进制

        return static_cast<uint8_t>(ok ? v : 0);//ok是判断解析是否成功
    };

    // 读取UI值
    // 1. Vth1_dac 和 Vth2_dac（分别读取每个通道的值）
    QVector<uint8_t> vth1DacValues(4);
    QVector<uint8_t> vth2DacValues(4);
    for (int i = 0; i < 4; ++i) {
        vth1DacValues[i] = parseValue(vth1Dac[i]->text());
        vth2DacValues[i] = parseValue(vth2Dac[i]->text());
    }

    // 2. 数字测试码型（地址改为32'h00010017）
    QString patternText = digitalTestPattern->currentText();
    bool ok = false;
    uint8_t digitalPattern = static_cast<uint8_t>(patternText.toUInt(&ok, 16));

    // 3. 32'h00020003 Cal_enable值
    uint8_t calEnable = calEnableCheck->isChecked() ? 0x01 : 0x00;

    // 4. 32'h00020004 POL值（从组合框索引转换为实际值）
    uint8_t pol = static_cast<uint8_t>(polComboBox->currentIndex());

    // 5. LDAC值（用于地址32'h00020005和32'h00020006）
    uint8_t ldacVth1 = parseValue(ldacVth1Edit->text());
    uint8_t ldacVth2 = parseValue(ldacVth2Edit->text());

    // 6. Vth_test值
    uint8_t vthTest = parseValue(vthTestEdit->text());

    // 创建或写入configure_board.ini文件
    QString iniPath = QDir::current().filePath("configure_board.ini");
    QFile f(iniPath);

    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream out(&f);

        // 写入配置信息
        out << "[BoardConfig]" << endl;

        // Vth1_dac 通道值
        out << "# Vth1_dac 通道值" << endl;
        for (int i = 0; i < 4; ++i) {
            out << "addr_vth1_dac_" << i << "=0x0001000" << i << endl;
            out << "val_vth1_dac_" << i << "=0x" << QString::number(vth1DacValues[i], 16).toUpper().rightJustified(2, '0') << endl;
        }
        out << endl;

        // Vth2_dac 通道值
        out << "# Vth2_dac 通道值" << endl;
        for (int i = 0; i < 4; ++i) {
            out << "addr_vth2_dac_" << i << "=0x0001000" << (i + 4) << endl;
            out << "val_vth2_dac_" << i << "=0x" << QString::number(vth2DacValues[i], 16).toUpper().rightJustified(2, '0') << endl;
        }
        out << endl;

        // 使用ldacVth1和ldacVth2值配置地址32'h00020005和32'h00020006
        out << "# 使用LDAC值配置的参数" << endl;
        out << "addr_param1=0x00020005" << endl;
        out << "val_param1=0x" << QString::number(ldacVth1, 16).toUpper().rightJustified(2, '0') << endl << endl;

        out << "addr_param2=0x00020006" << endl;
        out << "val_param2=0x" << QString::number(ldacVth2, 16).toUpper().rightJustified(2, '0') << endl << endl;

        out << "# pol<1:0>，前放增益调节位" << endl;
        out << "addr_pol=0x00020004" << endl;
        out << "val_pol=0x" << QString::number(pol, 16).toUpper().rightJustified(2, '0') << endl << endl;

        out << "# Cal_enable，刻度使能信号" << endl;
        out << "addr_cal_enable=0x00020003" << endl;
        out << "val_cal_enable=0x" << QString::number(calEnable, 16).toUpper().rightJustified(2, '0') << endl << endl;

        out << "# 数字测试码型（地址改为32'h00010017）" << endl;
        out << "addr_digital_pattern=0x00010017" << endl;
        out << "val_digital_pattern=0x" << QString::number(digitalPattern, 16).toUpper().rightJustified(2, '0') << endl << endl;

        out << "# LDAC_Vth1" << endl;
        out << "addr_ldac_vth1=0x0001000D" << endl;
        out << "val_ldac_vth1=0x" << QString::number(ldacVth1, 16).toUpper().rightJustified(2, '0') << endl << endl;

        out << "# LDAC_Vth2" << endl;
        out << "addr_ldac_vth2=0x0001000E" << endl;
        out << "val_ldac_vth2=0x" << QString::number(ldacVth2, 16).toUpper().rightJustified(2, '0') << endl << endl;

        out << "# Vth_test" << endl;
        out << "addr_vth_test=0x00010010" << endl;
        out << "val_vth_test=0x" << QString::number(vthTest, 16).toUpper().rightJustified(2, '0') << endl << endl;

        out << "# DAC_test（控制DAC_test，功能检测）" << endl;
        out << "addr_dac_test=0x00010016" << endl;
        out << "val_dac_test=0x" << QString::number(vthTest, 16).toUpper().rightJustified(2, '0') << endl;

        f.close();
        statusBar()->showMessage(QString("已写入面板配置文件: %1").arg(iniPath), 4000);
    } else {
        statusBar()->showMessage(QString("写入面板配置文件失败: %1").arg(iniPath), 4000);
        return;
    }

    // 使用线程池异步入队任务，通过UDP写入配置
    statusBar()->showMessage("正在通过UDP写入面板配置...");

    // 将modeSelectComboBox的当前值捕获到lambda中，以便在线程池中使用
    QString modeText = modeSelectComboBox ? modeSelectComboBox->currentText() : "调试模式";
    bool isWorkMode = (modeText == "工作模式");

    pool->enqueue([this, vth1DacValues, vth2DacValues, ldacVth1, ldacVth2, pol, calEnable, digitalPattern, vthTest, isWorkMode, modeText]() {        // 按照地址顺序通过UDP写入配置
        // 1. 设置工作/调试模式（直接实现，不再调用onWorkDebugClicked函数）
        QString logText = isWorkMode ? "切换到工作模式" : "切换到调试模式";

        // 调用AppCore中的方法设置工作/调试模式（这是核心功能）
        if (core) {
            bool ok = core->setWorkDebugMode(isWorkMode);
            // 使用线程池日志功能而不是直接操作UI
            pool->logMessage(logText + (ok ? " 成功" : " 失败"));
        } else {
            pool->logMessage(logText + " 失败：core未初始化");
        }

        QThread::msleep(50);

        // UI更新部分需要通过invokeMethod回到主线程执行
        QMetaObject::invokeMethod(this, [this, isWorkMode, modeText]() {
            // 更新按钮状态
            if (workDebugButton) {
                workDebugButton->setText(modeText);
                workDebugButton->setStyleSheet(isWorkMode ?
                    "QPushButton { background-color: #4CAF50; color: white; }" :
                    "QPushButton { background-color: #FF9800; color: white; }"
                );
            }

            // 更新当前模式显示标签
            if (currentModeLabel) {
                currentModeLabel->setText(modeText);
                currentModeLabel->setStyleSheet(isWorkMode ?
                    "QLabel { border: 1px solid #4CAF50; padding: 5px; background-color: #e8f5e9; color: #2e7d32; }" :
                    "QLabel { border: 1px solid #FF9800; padding: 5px; background-color: #fff3e0; color: #e65100; }"
                );
            }
        }, Qt::QueuedConnection);

        // 2. 写入Vth1_dac值（融合onApplyVth1Clicked功能）
        // 注意：通道从0开始，对应寄存器地址0x00010001-0x00010004
        for (int i = 0; i < 4; ++i) {
            core->setVth1Dac(i, vth1DacValues[i]);
            QThread::msleep(50);
        }

        // 3. 写入Vth2_dac值（融合onApplyVth2Clicked功能）
        // 注意：通道从0开始，对应寄存器地址0x00010005-0x00010008
        for (int i = 0; i < 4; ++i) {
            core->setVth2Dac(i, vth2DacValues[i]);
            QThread::msleep(50);
        }

        // 4. 写入writeDacDefaults中缺失的地址范围（0x00010009-0x0001000C, 0x0001000F-0x00010015）
        // 保持与writeDacDefaults相同的默认值
        uint32_t defaultAddrs[] = {
            0x00010009, 0x0001000A, 0x0001000B, 0x0001000C,0x0001000D,0x0001000E,
            0x0001000F, 0x00010010, 0x00010011, 0x00010012,
            0x00010013, 0x00010014, 0x00010015, 0x00010016,0x00010017,0x0001001F
        };
        uint8_t defaultVals[] = {
            0x2A, 0x2A, 0x2A, 0x2A, 0x54, 0x2A,
            0x2A, 0x2A, 0x05, 0x2A,
            0x14, 0x2A, 0xFF, vthTest,digitalPattern,0x01
        };
        for (int i = 0; i < 16; ++i) {
            uint8_t val = defaultVals[i];
            core->rbcpWrite(defaultAddrs[i], val);
            QThread::msleep(50);
        }


        // 5. 写入其他配置参数
        // core->rbcpWrite(0x00010016, vthTest);
        // QThread::msleep(50);
        // core->rbcpWrite(0x00010017, digitalPattern); // 数字测试码型
        // QThread::msleep(50);
        // core->rbcpWrite(0x0001001F, 0x01); // Cal_enable
        // QThread::msleep(50);
        // core->rbcpWrite(0x00020003, calEnable); // Cal_enable
        // QThread::msleep(50);
        // core->rbcpWrite(0x00020004, pol);  // POL
        // QThread::msleep(50);
        // core->rbcpWrite(0x00020005, ldacVth1);
        // QThread::msleep(50);
        // core->rbcpWrite(0x00020006, ldacVth2);
        // QThread::msleep(50);

    });
}

void MainProcess::onIniConfigApplied(bool success)
{
    // 显示状态消息
    statusBar()->showMessage(success ? "已按configure.ini顺序写入配置" : "写入配置失败，请检查configure.ini", 5000);

    // 显示弹出消息框
    if (success) {
        QMessageBox::information(this, "配置", "已按configure.ini顺序写入配置");
    } else {
        QMessageBox::warning(this, "配置", "写入配置失败，请检查configure.ini内容或网络连接");
    }
}

void MainProcess::onDisconnectDeviceClicked()
{
    if (!core) return;

    // 停止采集
    core->stopAcquisition();

    // 更新UI状态
    statusBar()->showMessage("已断开设备连接并停止采集");
    updateConnectionStatus(false);
    collectButton->setEnabled(false);
    collectButton->setStyleSheet("QPushButton { background-color: #4CAF50; color: white; }");
    collectButton->setText("采集");

    // 更新工具栏按钮状态
    connectAction->setEnabled(true);
    writeUdpDataButton->setEnabled(false);
    writeBoardConfigButton->setEnabled(false);  // 断开连接后禁用写入面板配置文件按钮

    // 重置帧数计数器
    resetFrameCounter();
}
