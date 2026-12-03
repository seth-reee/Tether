#include "config.h"
#include "mainwindow.h"
#include "plainmessagebox.h"
#include "theme.h"
#include <QApplication>
#include <QIcon>

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  app.setApplicationName("Tether");
  app.setApplicationVersion(TETHER_VERSION);
  app.setDesktopFileName("tether");
  ThemeManager theme(&app);
  app.setWindowIcon(themedIcon(":/tether.png", 64));
  try {
    ConfigStore store;
    MainWindow window(store.load(), store);
    window.show();
    return app.exec();
  } catch (const std::exception &e) {
    PlainMessageBox::critical(nullptr, "Tether", e.what());
    return 1;
  }
}
