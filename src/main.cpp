#include "version.h"

#include <QApplication>
#include <QLabel>
#include <QMainWindow>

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

    QApplication app(argc, argv);
    app.setApplicationName(QString::fromUtf8(avsprism::kAppName.data(),
                                             static_cast<qsizetype>(avsprism::kAppName.size())));
    app.setApplicationVersion(
        QString::fromUtf8(avsprism::kVersionString.data(),
                          static_cast<qsizetype>(avsprism::kVersionString.size())));

    QMainWindow window;
    window.setWindowTitle(QStringLiteral("AvsPrism"));
    window.resize(1280, 720);

    auto* placeholder = new QLabel(QStringLiteral("AvsPrism — Phase 0 Shell"), &window);
    placeholder->setAlignment(Qt::AlignCenter);
    window.setCentralWidget(placeholder);
    window.show();

    return app.exec();
}
