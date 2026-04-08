QT       += core gui
QT       += core gui network
# Windows 平台链接 Winsock 库
win32 {
    LIBS += -lws2_32
}

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

CONFIG += c++17

# You can make your code fail to compile if it uses deprecated APIs.
# In order to do so, uncomment the following line.
#DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

SOURCES += \
    Module/config/configmanager.cpp \
    Module/dataprocessing/frameparser.cpp \
    Module/dataprocessing/imageprocessor.cpp \
    Module/network/SiTcpRbcpLib2.cpp \
    Module/network/tcpreceiver.cpp \
    Module/network/udpcontrol.cpp \
    Module/storage/storage.cpp \
    Module/utils/logger.cpp \
    Module/utils/threadpool.cpp \
    appcore.cpp \
    main.cpp \
    mainprocess.cpp

HEADERS += \
    Module/config/configmanager.h \
    Module/dataprocessing/frame.h \
    Module/dataprocessing/frameparser.h \
    Module/dataprocessing/imageprocessor.h \
    Module/network/SiTcpRbcpLib2.h \
    Module/network/tcpreceiver.h \
    Module/network/udpcontrol.h \
    Module/storage/storage.h \
    Module/utils/logger.h \
    Module/utils/singleton.h \
    Module/utils/threadpool.h \
    appcore.h \
    mainprocess.h

FORMS += \
    mainprocess.ui

# Default rules for deployment.
qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target
