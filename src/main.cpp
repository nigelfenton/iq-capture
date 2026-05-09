// IQ Capture — entry point.
// Sets up the QApplication, applies the dark stylesheet, opens the main
// window.  Stylesheet is intentionally identical to TCI Monitor / ShackLog
// so the three tools feel like one suite.

#include "MainWindow.h"

#include <QApplication>

namespace {

constexpr const char* kAppStylesheet = R"(
QMainWindow, QDialog, QWidget {
    background-color: #0a1320;
    color: #dde6f0;
    font-family: "Segoe UI", "Helvetica Neue", sans-serif;
    font-size: 11px;
}
QStatusBar { background-color: #0d1e30; color: #6b8099; }
QStatusBar::item { border: none; }
QPushButton {
    background-color: #0f1e30;
    border: 1px solid #1c2a40;
    border-radius: 3px;
    padding: 4px 12px;
    color: #dde6f0;
}
QPushButton:hover { background-color: #0e1a2e; border: 1px solid #00d8ef; }
QPushButton:disabled { color: #3a4a60; border: 1px solid #1c2a40; }
QLineEdit, QSpinBox, QComboBox {
    background-color: #0b1220;
    border: 1px solid #1c2a40;
    border-radius: 3px;
    padding: 4px 6px;
    color: #dde6f0;
}
QLineEdit:focus, QSpinBox:focus, QComboBox:focus { border: 1px solid #00d8ef; }
QComboBox QAbstractItemView {
    background-color: #0b1220;
    color: #dde6f0;
    selection-background-color: #00475e;
    selection-color: #00d8ef;
    border: 1px solid #1c2a40;
}
QTableWidget {
    background-color: #0a1320;
    alternate-background-color: #0d1e30;
    gridline-color: #1c2a40;
    color: #dde6f0;
    selection-background-color: #00475e;
    selection-color: #00d8ef;
}
QHeaderView::section {
    background-color: #0d1e30;
    color: #6b8099;
    border: 1px solid #1c2a40;
    padding: 4px 6px;
    font-weight: bold;
}
QCheckBox { color: #dde6f0; }
QSplitter::handle { background-color: #1c2a40; }
QGroupBox {
    border: 1px solid #1c2a40;
    border-radius: 3px;
    margin-top: 10px;
    padding-top: 6px;
    color: #6b8099;
    font-weight: bold;
    font-size: 9px;
    letter-spacing: 0.08em;
}
QGroupBox::title {
    subcontrol-origin: margin;
    subcontrol-position: top left;
    padding: 0 6px;
}
QProgressBar {
    background-color: #0b1220;
    border: 1px solid #1c2a40;
    border-radius: 3px;
    text-align: center;
    color: #dde6f0;
}
QProgressBar::chunk {
    background-color: #00d8ef;
    border-radius: 2px;
}
)";

} // namespace

int main(int argc, char* argv[])
{
    QApplication::setOrganizationName("G0JKN");
    QApplication::setOrganizationDomain("g0jkn.uk");
    QApplication::setApplicationName("IQ Capture");
    QApplication::setApplicationVersion("0.1.0");

    QApplication app(argc, argv);
    app.setStyleSheet(kAppStylesheet);

    IqCap::MainWindow w;
    w.show();
    return app.exec();
}
