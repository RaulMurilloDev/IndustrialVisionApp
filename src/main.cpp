#include <QApplication>

#include "industrialvision/ui/i18n.hpp"
#include "industrialvision/ui/main_window.hpp"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("IndustrialVision");
    app.setApplicationDisplayName("IndustrialVision");
    industrialvision::i18n::install(app);

    industrialvision::ui::MainWindow window(nullptr, true, {}, true);
    if (!window.signIn()) {
        return 0;
    }
    window.showMaximized();

    return app.exec();
}
