#include <QApplication>

#include "industrialvision/ui/main_window.hpp"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("IndustrialVision");
    app.setApplicationDisplayName("IndustrialVision");

    industrialvision::ui::MainWindow window;
    window.showMaximized();

    return app.exec();
}
