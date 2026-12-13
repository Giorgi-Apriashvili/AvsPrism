#include "ui/MainWindow.h"
#include "ui/ThemeManager.h"
#include "version.h"

#include <QApplication>

#include <filesystem>
#include <iostream>
#include <string_view>

int main(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--version" || arg == "-v") {
            std::cout << avsprism::kAppName << ' ' << avsprism::kVersionString << '\n';
            return 0;
        }
    }

    QApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    QApplication app(argc, argv);
    app.setApplicationName(QString::fromUtf8(avsprism::kAppName.data(),
                                             static_cast<qsizetype>(avsprism::kAppName.size())));
    app.setApplicationVersion(
        QString::fromUtf8(avsprism::kVersionString.data(),
                          static_cast<qsizetype>(avsprism::kVersionString.size())));

    avsprism::ui::ThemeManager::apply(app, avsprism::ui::AppTheme::Dark);

    avsprism::ui::MainWindow window;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (!arg.empty() && arg[0] != '-') {
            window.openScriptFile(std::filesystem::path(
                std::u8string(reinterpret_cast<const char8_t*>(arg.data()), arg.size())));
        }
    }
    window.show();
    return app.exec();
}
