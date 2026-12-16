#include "ui/MainWindow.h"
#include "ui/ThemeManager.h"
#include "version.h"

#include <QApplication>

#include <chrono>
#include <filesystem>
#include <iostream>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#endif

int main(int argc, char* argv[]) {
    avsprism::ui::MainWindowOptions options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--version" || arg == "-v") {
            std::cout << avsprism::kAppName << ' ' << avsprism::kVersionString << '\n';
            return 0;
        }
        if (arg == "--no-session") {
            options.enable_session_persistence = false;
        } else if (arg == "--light") {
            options.initial_theme = avsprism::ui::AppTheme::Light;
            options.theme_override = true;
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
    app.setWindowIcon(avsprism::ui::ThemeManager::makeAppIcon());

    avsprism::ui::ThemeManager::apply(app, options.initial_theme);

    avsprism::ui::MainWindow window(options);
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (!arg.empty() && arg[0] != '-') {
            window.openScriptFile(std::filesystem::path(
                std::u8string(reinterpret_cast<const char8_t*>(arg.data()), arg.size())));
        }
    }
    window.show();
    const int exit_code = app.exec();
    if (!window.shutdownForProcessExit(std::chrono::milliseconds(2000))) {
#ifdef _WIN32
        TerminateProcess(GetCurrentProcess(), static_cast<unsigned int>(exit_code));
#endif
    }
    return exit_code;
}
