/******************************************************************************
 *
 * @file       main.cpp
 * @brief      程序入口与Qt应用启动
 *
 * @author     linermu
 * @date       2025/10/28
 * @history
 *****************************************************************************/
#include "mainprocess.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);

    // 应用统一样式表（美化控件外观，布局不变）
    a.setStyleSheet(R"(
    QWidget { background: #f6f8fa; font-family: "Microsoft YaHei", "Segoe UI"; font-size: 10pt; }
    QMainWindow { background: #f6f8fa; }

    /* 选项卡 */
    QTabWidget::pane { border: 1px solid #d0d7de; border-radius: 8px; background: #ffffff; }
    QTabBar::tab { background: #ffffff; border: 1px solid #d0d7de; border-bottom: none; padding: 8px 16px; margin: 4px; border-top-left-radius: 6px; border-top-right-radius: 6px; }
    QTabBar::tab:selected { color: #0969da; border-color: #0969da; }
    QTabBar::tab:hover { background: #f0f6ff; }

    /* 分组框 */
    QGroupBox { border: 1px solid #d0d7de; border-radius: 8px; margin-top: 12px; background: #ffffff; }
    QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; padding: 0 6px; margin-left: 8px; color: #24292f; font-weight: 600; }

    /* 文本编辑与输入框 */
    QTextEdit, QLineEdit { background: #f8fafc; border: 1px solid #d0d7de; border-radius: 6px; padding: 6px; }
    QTextEdit[readOnly="true"] { background: #f6f8fa; }

    /* 按钮 */
    QPushButton { background: #0969da; color: white; border: none; border-radius: 6px; padding: 8px 16px; }
    QPushButton:hover { background: #0b6bd6; }
    QPushButton:pressed { background: #0957b0; }
    QPushButton:disabled { background: #c6d2e3; color: #ffffff; }

    /* 标签与状态文字 */
    QLabel { color: #24292f; }

    /* 滚动条（更细、更现代） */
    QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }
    QScrollBar::handle:vertical { background: #c5d1e0; border-radius: 5px; min-height: 20px; }
    QScrollBar::handle:vertical:hover { background: #aab8c6; }
    QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }

    QScrollBar:horizontal { background: transparent; height: 10px; margin: 0; }
    QScrollBar::handle:horizontal { background: #c5d1e0; border-radius: 5px; min-width: 20px; }
    QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }
    )");

    MainProcess w;
    w.show();
    return a.exec();
}
