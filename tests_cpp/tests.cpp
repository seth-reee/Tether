#include "backends.h"
#include "config.h"
#include "fixtures.h"
#include "mainwindow.h"
#include "filetransaction.h"
#include "mountidentity.h"
#include "settingsdialog.h"
#include "systemdclient.h"
#include "theme.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFormLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QScopeGuard>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QtTest>
#include <cmath>

static qreal wcagContrast(const QColor &a, const QColor &b) {
  auto lum = [](const QColor &color) {
    auto ch = [](qreal v) {
      return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * ch(color.redF()) + 0.7152 * ch(color.greenF()) +
           0.0722 * ch(color.blueF());
  };
  const qreal l1 = lum(a), l2 = lum(b);
  return (qMax(l1, l2) + 0.05) / (qMin(l1, l2) + 0.05);
}

static QColor averageOpaqueColor(const QPixmap &pixmap) {
  const QImage img = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
  qint64 r = 0, g = 0, b = 0, count = 0;
  for (int y = 0; y < img.height(); ++y) {
    for (int x = 0; x < img.width(); ++x) {
      const QColor px = img.pixelColor(x, y);
      if (px.alpha() > 200) {
        r += px.red();
        g += px.green();
        b += px.blue();
        ++count;
      }
    }
  }
  return count > 0 ? QColor(int(r / count), int(g / count), int(b / count))
                   : QColor();
}

static void writeFile(const QString &path, const QByteArray &content) {
  QFile f(path);
  QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
  QCOMPARE(f.write(content), content.size());
  f.close();
}

class Tests : public QObject {
  Q_OBJECT
private slots:
  void protocolFields() {
    auto config = sampleConfig();
    auto smb = config.servers[0];
    smb.id = "smb-server";
    smb.protocol = Protocol::Smb;
    smb.smbUsername = "tester";
    config.servers.append(smb);
    SettingsDialog dialog(config);
    auto *protocol = dialog.findChild<QComboBox *>("serverProtocol");
    auto *nfs = dialog.findChild<QComboBox *>("nfsVersion");
    auto *user = dialog.findChild<QLineEdit *>("smbUsername");
    QVERIFY(nfs);
    auto *form = qobject_cast<QFormLayout *>(nfs->parentWidget()->layout());
    QVERIFY(form);
    QVERIFY(!nfs->isHidden());
    QVERIFY(!form->labelForField(nfs)->isHidden());
    for (auto name : {"smbUsername", "smbDomain", "smbVersion", "smbPassword"}) {
      auto *field = dialog.findChild<QWidget *>(name);
      QVERIFY(field);
      QVERIFY(field->isHidden());
      QVERIFY(form->labelForField(field)->isHidden());
    }
    protocol->setCurrentText("SMB");
    QVERIFY(nfs->isHidden());
    QVERIFY(form->labelForField(nfs)->isHidden());
    QVERIFY(!user->isHidden());
    user->setText("kept");
    protocol->setCurrentText("NFS");
    protocol->setCurrentText("SMB");
    QCOMPARE(user->text(), QString("kept"));
    dialog.findChild<QListWidget *>()->setCurrentRow(1);
    QVERIFY(nfs->isHidden());
    QCOMPARE(user->text(), QString("tester"));
    dialog.findChild<QListWidget *>()->setCurrentRow(0);
    QCOMPARE(user->text(), QString("kept"));
  }
  void removeAndSwitchEmptyServer() {
    SettingsDialog dialog(sampleConfig());
    auto *list = dialog.findChild<QListWidget *>();
    QCOMPARE(list->count(), 1);
    QVERIFY(QMetaObject::invokeMethod(&dialog, "addServer", Qt::DirectConnection));
    QCOMPARE(list->count(), 2);
    QCOMPARE(list->currentRow(), 1);
    // Switching away from an incomplete server should not trap the user.
    list->setCurrentRow(0);
    QCOMPARE(list->currentRow(), 0);
    // Switching back and deleting the empty server must succeed without errors.
    list->setCurrentRow(1);
    QVERIFY(
        QMetaObject::invokeMethod(&dialog, "removeServer", Qt::DirectConnection));
    QCOMPARE(list->count(), 1);
    QCOMPARE(dialog.config().servers.size(), 1);
  }
  void disabledSharesExcludedFromControlAll() {
    auto config = sampleConfig();
    Share disabled = config.shares[0];
    disabled.id = "disabled-share";
    disabled.name = "Archive";
    disabled.localPath = "/mnt/test/Archive";
    disabled.enabled = false;
    config.shares.append(disabled);
    MainWindow window(config, ConfigStore("/unused/test-config"));
    auto *table = window.findChild<QTableWidget *>();
    QCOMPARE(table->rowCount(), 2);
    auto *disabledCheck = qobject_cast<QCheckBox *>(table->cellWidget(1, 0));
    QVERIFY(disabledCheck);
    QVERIFY(!disabledCheck->isEnabled());
    QVERIFY(!disabledCheck->isChecked());
    QCOMPARE(table->item(1, 6)->text(), QString("Disabled"));

    QStringList allIds;
    QVERIFY(QMetaObject::invokeMethod(&window, "collectControlIds",
                                      Qt::DirectConnection,
                                      Q_RETURN_ARG(QStringList, allIds),
                                      Q_ARG(bool, true)));
    QCOMPARE(allIds, QStringList{"test-share"});

    // Polling refresh should preserve existing row widgets in place.
    auto *firstCheckBefore = table->cellWidget(0, 0);
    QVERIFY(QMetaObject::invokeMethod(&window, "refresh", Qt::DirectConnection));
    QCOMPARE(table->cellWidget(0, 0), firstCheckBefore);
  }
  void plainSettingsButtons() {
    SettingsDialog dialog(defaultConfig());
    auto *save = dialog.findChild<QPushButton *>("saveApplyButton");
    auto *cancel = dialog.findChild<QPushButton *>("cancelButton");
    QVERIFY(save);
    QVERIFY(cancel);
    QCOMPARE(save->text(), QString("Save && Apply"));
    QCOMPARE(cancel->text(), QString("Cancel"));
    QVERIFY(save->icon().isNull());
    QVERIFY(cancel->icon().isNull());
    QVERIFY(save->shortcut().isEmpty());
  }
  void removeAllShares() {
    auto config = sampleConfig();
    auto second = config.shares[0];
    second.id = "second";
    config.shares.append(second);
    SettingsDialog dialog(config);
    auto *table = dialog.findChild<QTableWidget *>();
    table->item(0, 3)->setText("invalid path");
    table->selectAll();
    QVERIFY(QMetaObject::invokeMethod(&dialog, "removeShare", Qt::DirectConnection));
    QCOMPARE(table->rowCount(), 0);
    QVERIFY(dialog.config().shares.isEmpty());
    bool collected = false;
    QVERIFY(QMetaObject::invokeMethod(&dialog, "collectSettings",
        Qt::DirectConnection, Q_RETURN_ARG(bool, collected)));
    QVERIFY(collected);
    QCOMPARE(dialog.config().servers.size(), 1);
    MainWindow window(dialog.config(), ConfigStore("/unused/test-config"));
    QVERIFY(!window.findChild<QWidget *>("welcome")->isHidden());
    QCOMPARE(window.findChild<QPushButton *>("addServer")->text(), QString("Add shares"));
  }
  void aboutPopup() {
    SettingsDialog dialog(defaultConfig());
    QCOMPARE(dialog.windowTitle(), QString("Tether Settings"));
    auto *button = dialog.findChild<QPushButton *>("aboutButton");
    QVERIFY(button);
    button->click();
    auto *popup = dialog.findChild<QDialog *>("aboutDialog");
    QVERIFY(popup);
    const auto labels = popup->findChildren<QLabel *>();
    QString aboutText;
    for (const auto *label : labels) aboutText += label->text();
    QVERIFY(aboutText.contains("seth-reee"));
    QVERIFY(aboutText.contains("https://github.com/seth-reee"));
    QVERIFY(aboutText.contains("NFS and SMB"));
    QVERIFY(aboutText.contains("Tether"));
    QVERIFY(aboutText.contains(TETHER_VERSION));
    auto *license = popup->findChild<QTextBrowser *>();
    QVERIFY(license);
    QVERIFY(license->toPlainText().contains("MIT License"));
    popup->accept();
    QVERIFY(dialog.config().servers.isEmpty());
  }
  void failedWriteRecovery() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto original = dir.filePath("unit.mount"),
               created = dir.filePath("new.mount");
    QFile file(original);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("original");
    file.close();
    FileTransaction transaction;
    transaction.capture(original);
    transaction.capture(created);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("changed");
    file.close();
    QFile added(created);
    QVERIFY(added.open(QIODevice::WriteOnly));
    added.write("new");
    added.close();
    transaction.rollback();
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("original"));
    QVERIFY(!QFile::exists(created));
  }
  void statusDistinguishesAutomounts() {
    const QByteArray waiting =
        "31 24 0:30 / /mnt/media rw - autofs systemd-1 rw\n";
    QCOMPARE(mountStatus(waiting, "/mnt/media", {"nas:/media"}, "nfs"),
             QString("Waiting for access"));
    QCOMPARE(mountStatus(
                 waiting + "32 31 0:31 / /mnt/media rw - nfs4 nas:/media rw\n",
                 "/mnt/media", {"nas:/media"}, "nfs"),
             QString("Mounted"));
    QCOMPARE(mountStatus("32 24 0:31 / /mnt/media rw - ext4 /dev/sdb rw\n",
                         "/mnt/media", {"nas:/media"}, "nfs"),
             QString("Conflicting filesystem"));
    QCOMPARE(mountStatus({}, "/mnt/media", {"nas:/media"}, "nfs"),
             QString("Unmounted"));
  }
  void settingsControlsPersist() {
    SettingsDialog dialog(sampleConfig());
    auto *table = dialog.findChild<QTableWidget *>();
    QVERIFY(table);
    auto *mode = qobject_cast<QComboBox *>(table->cellWidget(0, 4));
    auto *enabled = qobject_cast<QCheckBox *>(table->cellWidget(0, 5));
    QVERIFY(mode);
    QVERIFY(enabled);
    QCOMPARE(mode->currentText(), QString("Manual"));
    mode->setCurrentIndex(mode->findData("access"));
    enabled->setChecked(false);
    table->item(0, 3)->setText("/mnt/test-share");
    bool collected = false;
    QVERIFY(QMetaObject::invokeMethod(&dialog, "collectSettings",
                                      Qt::DirectConnection,
                                      Q_RETURN_ARG(bool, collected)));
    QVERIFY(collected);
    QCOMPARE(dialog.config().shares[0].automount, AutomountMode::Access);
    QVERIFY(!dialog.config().shares[0].enabled);
    QCOMPARE(dialog.config().shares[0].localPath, QString("/mnt/test-share"));
  }
  void mountIdentity() {
    const QByteArray mounted =
        "31 24 0:30 / /mnt/media rw - nfs4 nas:/media rw\n";
    QVERIFY(mountIdentityMatches(mounted, "/mnt/media", "nas:/media", "nfs",
                                 false));
    QVERIFY(!mountIdentityMatches(mounted, "/mnt/media", "other:/media", "nfs",
                                  false));
    QVERIFY(!mountIdentityMatches(mounted, "/mnt/media", "nas:/media", "cifs",
                                  false));
    QVERIFY(!mountIdentityMatches(
        mounted + "32 24 0:31 / /mnt/media rw - ext4 /dev/sdb rw\n",
        "/mnt/media", "nas:/media", "nfs", false));
    QVERIFY(!mountIdentityMatches("malformed\n", "/mnt/media", "nas:/media",
                                  "nfs", false));
    QVERIFY(!mountIdentityMatches(mounted, "", "", "", false));
  }
  void automountIdentity() {
    const QByteArray mounted =
        "31 24 0:30 / /mnt/media rw - autofs systemd-1 rw\n";
    QVERIFY(
        mountIdentityMatches(mounted, "/mnt/media", "nas:/media", "nfs", true));
    QVERIFY(!mountIdentityMatches(mounted, "/mnt/media", "nas:/media", "nfs",
                                  false));
    QVERIFY(mountIdentityMatches(
        "31 24 0:30 / /mnt/My\\040Share rw - cifs //nas/My\\040Share rw\n",
        "/mnt/My Share", "//nas/My Share", "cifs", false));
  }
  void defaults() {
    QTemporaryDir dir;
    ConfigStore store(dir.filePath("config.json"));
    auto c = store.load();
    QVERIFY(c.servers.isEmpty());
    QVERIFY(c.shares.isEmpty());
    QCOMPARE(c.mountRoot, QDir::homePath() + "/Mount");
    QVERIFY(!QFile::exists(store.path()));
    store.save(sampleConfig());
    QCOMPARE(toJson(store.load()), toJson(sampleConfig()));
    store.save(defaultConfig());
    QVERIFY(store.load().servers.isEmpty());
  }
  void firstRunPrompt() {
    QTemporaryDir dir;
    MainWindow window(defaultConfig(), ConfigStore(dir.filePath("config.json")));
    QVERIFY(!window.findChild<QWidget *>("welcome")->isHidden());
    QVERIFY(window.findChild<QPushButton *>("addServer"));
    SettingsDialog dialog(defaultConfig());
    dialog.beginAddServer();
    QCOMPARE(dialog.findChild<QTabWidget *>()->currentIndex(), 1);
    QCOMPARE(dialog.config().servers.size(), 1);
    QVERIFY(dialog.config().servers[0].hostname.isEmpty());
    QVERIFY(dialog.config().shares.isEmpty());
    dialog.reject();
    QVERIFY(!QFile::exists(dir.filePath("config.json")));
    MainWindow configured(sampleConfig(), ConfigStore(dir.filePath("config.json")));
    QVERIFY(configured.findChild<QWidget *>("welcome")->isHidden());
  }
  void protocolHelpersAndValidation() {
    QCOMPARE(smbMountVersion("default"), QString());
    QCOMPARE(smbMountVersion("SMB2"), QString("2.1"));
    QCOMPARE(smbMountVersion("SMB3"), QString("3"));
    QCOMPARE(smbMountVersion("3.1.1"), QString("3.1.1"));
    QCOMPARE(smbClientProtocol("default"), QString());
    QCOMPARE(smbClientProtocol("2.0"), QString("SMB2_02"));
    QCOMPARE(smbClientProtocol("3.0"), QString("SMB3_00"));
    QCOMPARE(smbClientProtocol("3.1.1"), QString("SMB3_11"));
    QCOMPARE(smbClientProtocol("SMB2"), QString("SMB2"));
    QCOMPARE(formatNfsSource("nas.example", "/exports/media"),
             QString("nas.example:/exports/media"));
    QCOMPARE(formatNfsSource("fd00::1", "/exports/media"),
             QString("[fd00::1]:/exports/media"));
    QCOMPARE(validateMountOptions("bypass=1,uid=1000"),
             QString("bypass=1,uid=1000"));
    QVERIFY_EXCEPTION_THROWN(validateMountOptions("pass=secret"),
                             std::invalid_argument);
    QVERIFY_EXCEPTION_THROWN(validateMountOptions("credentials=/etc/shadow"),
                             std::invalid_argument);
    QVERIFY_EXCEPTION_THROWN(validateMountOptions("cred=/etc/shadow"),
                             std::invalid_argument);
  }
  void previewMatchesHelperFormat() {
    auto c = sampleConfig();
    c.servers[0].hostname = "fd00::1";
    c.shares[0].localPath = "/mnt/100%media/";
    const auto text = previewUnits(c);
    QVERIFY(text.contains("What=[fd00::1]:/exports/media\n"));
    QVERIFY(text.contains("Where=/mnt/100%%media\n"));

    c.servers[0].protocol = Protocol::Smb;
    c.servers[0].hostname = "nas.example";
    c.servers[0].smbVersion = "SMB2";
    c.shares[0].remotePath = "Media";
    const auto smbText = previewUnits(c);
    QVERIFY(smbText.contains("vers=2.1"));
  }
  void parsers() {
    QCOMPARE(parseNfsExports("Export list for host:\n/exports/media *\n"),
             QStringList{"/exports/media"});
    QCOMPARE(parseSmbShares("Disk|Media|Films\nIPC|IPC$|\n"),
             QStringList{"Media"});
  }
  void escaping() {
    QCOMPARE(systemdEscapePath("/mnt/TV-Shows"), QString("mnt-TV\\x2dShows"));
    QCOMPARE(systemdEscapePath("/.hidden"), QString("\\x2ehidden"));
  }
  void configRoundTrip() {
    auto c = sampleConfig();
    auto r = fromJson(toJson(c));
    QCOMPARE(r.shares.size(), 1);
    QCOMPARE(r.servers[0].fallbackIp, QString("192.0.2.10"));
  }
  void win2kThemeAndLiveIconTinting() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString colorsFile = dir.filePath("colors.toml");
    writeFile(colorsFile,
              "mode = \"light\"\n"
              "accent = \"#0a246a\"\n"
              "selection = \"#0a246a\"\n"
              "selection_background = \"#0a246a\"\n"
              "selection_foreground = \"#ffffff\"\n"
              "muted = \"#808080\"\n"
              "background = \"#ffffff\"\n"
              "dark_background = \"#d4d0c8\"\n"
              "darker_background = \"#808080\"\n"
              "lighter_background = \"#d4d0c8\"\n"
              "foreground = \"#000000\"\n"
              "dark_foreground = \"#808080\"\n"
              "light_foreground = \"#404040\"\n");
    qputenv("TETHER_THEME_DIR", dir.path().toUtf8());
    auto cleanup = qScopeGuard([] { qunsetenv("TETHER_THEME_DIR"); });

    ThemeManager theme(qApp);
    QCOMPARE(theme.colorsPath(), colorsFile);

    const QPalette p = qApp->palette();
    QCOMPARE(p.color(QPalette::Base), QColor("#ffffff"));
    QCOMPARE(p.color(QPalette::Window), QColor("#d4d0c8"));
    QCOMPARE(p.color(QPalette::Button), QColor("#d4d0c8"));
    QCOMPARE(p.color(QPalette::WindowText), QColor("#000000"));
    QCOMPARE(p.color(QPalette::Text), QColor("#000000"));
    QCOMPARE(p.color(QPalette::Highlight), QColor("#0a246a"));
    QCOMPARE(p.color(QPalette::HighlightedText), QColor("#ffffff"));
    QCOMPARE(p.color(QPalette::BrightText), QColor("#ffffff"));
    QCOMPARE(p.color(QPalette::ToolTipBase), QColor("#ffffff"));
    QCOMPARE(p.color(QPalette::ToolTipText), QColor("#000000"));
    QCOMPARE(p.color(QPalette::Mid), QColor("#808080"));
    QCOMPARE(p.color(QPalette::Disabled, QPalette::WindowText), QColor("#808080"));
    QCOMPARE(p.color(QPalette::Disabled, QPalette::ButtonText), QColor("#808080"));
    QCOMPARE(p.color(QPalette::PlaceholderText), QColor("#808080"));

    MainWindow window(sampleConfig(), ConfigStore("/unused/test-config"));
    auto *titleIcon = window.findChild<QLabel *>("tetherTitleIcon");
    QVERIFY(titleIcon);
    const QPixmap pm = titleIcon->pixmap(Qt::ReturnByValue);
    QVERIFY(!pm.isNull());
    const QColor avgWin2k = averageOpaqueColor(pm);
    QVERIFY(avgWin2k.isValid());
    QVERIFY2(avgWin2k.lightness() < 30,
             qPrintable("Expected dark-tinted icon, got " + avgWin2k.name()));

    showTetherAbout(&window);
    auto *about = window.findChild<QDialog *>("aboutDialog");
    QVERIFY(about);
    auto *aboutIcon = about->findChild<QLabel *>("tetherAboutIcon");
    QVERIFY(aboutIcon);
    const QColor avgAbout =
        averageOpaqueColor(aboutIcon->pixmap(Qt::ReturnByValue));
    QVERIFY(avgAbout.isValid());
    QVERIFY(avgAbout.lightness() < 30);
    about->accept();

    // Switch live to a dark theme and confirm header icon re-tints light.
    QSignalSpy changedSpy(&theme, &ThemeManager::changed);
    writeFile(colorsFile,
              "mode = \"dark\"\n"
              "accent = \"#e68e0d\"\n"
              "selection = \"#2a2a2a\"\n"
              "muted = \"#333333\"\n"
              "background = \"#121212\"\n"
              "dark_background = \"#0d0d0d\"\n"
              "lighter_background = \"#1e1e1e\"\n"
              "foreground = \"#bebebe\"\n"
              "dark_foreground = \"#555555\"\n");
    theme.apply();
    QVERIFY(changedSpy.count() >= 1);
    QCOMPARE(qApp->palette().color(QPalette::Window), QColor("#0d0d0d"));
    QCOMPARE(qApp->palette().color(QPalette::Base), QColor("#121212"));
    QCOMPARE(qApp->palette().color(QPalette::Button), QColor("#1e1e1e"));
    const QColor avgDark =
        averageOpaqueColor(titleIcon->pixmap(Qt::ReturnByValue));
    QVERIFY(avgDark.isValid());
    QVERIFY2(avgDark.lightness() > 150,
             qPrintable("Expected light-tinted icon on dark theme, got " +
                        avgDark.name()));
  }
  void whiteThemeContrast() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString colorsFile = dir.filePath("colors.toml");
    writeFile(colorsFile,
              "mode = \"light\"\n"
              "accent = \"#6e6e6e\"\n"
              "selection = \"#c0c0c0\"\n"
              "muted = \"#808080\"\n"
              "background = \"#ffffff\"\n"
              "dark_background = \"#f5f5f5\"\n"
              "darker_background = \"#e8e8e8\"\n"
              "lighter_background = \"#c0c0c0\"\n"
              "foreground = \"#000000\"\n"
              "dark_foreground = \"#c0c0c0\"\n"
              "light_foreground = \"#000000\"\n");
    ThemeManager theme(qApp, colorsFile);
    const QPalette p = qApp->palette();
    QCOMPARE(p.color(QPalette::Base), QColor("#ffffff"));
    QCOMPARE(p.color(QPalette::Window), QColor("#f5f5f5"));
    QCOMPARE(p.color(QPalette::Button), QColor("#f5f5f5"));
    QCOMPARE(p.color(QPalette::Highlight), QColor("#c0c0c0"));
    QCOMPARE(p.color(QPalette::HighlightedText), QColor("#000000"));
    QVERIFY(wcagContrast(p.color(QPalette::Highlight), p.color(QPalette::Base)) >=
            1.35);
    QVERIFY(wcagContrast(p.color(QPalette::HighlightedText),
                         p.color(QPalette::Highlight)) >= 4.5);
    const QColor disabledText =
        p.color(QPalette::Disabled, QPalette::ButtonText);
    QVERIFY(disabledText != QColor("#c0c0c0"));
    QCOMPARE(disabledText, QColor("#808080"));
    QVERIFY(wcagContrast(disabledText, p.color(QPalette::Button)) >= 2.4);
    QVERIFY(wcagContrast(disabledText, p.color(QPalette::Window)) >= 2.4);
    const QColor placeholder = p.color(QPalette::PlaceholderText);
    QCOMPARE(placeholder, QColor("#808080"));
    QVERIFY(wcagContrast(placeholder, p.color(QPalette::Base)) >= 2.5);
    const QString qss = qApp->styleSheet();
    QVERIFY(qss.contains("QHeaderView::section"));
    QVERIFY(qss.contains("QTableWidget::item:selected"));
    QVERIFY(qss.contains("QListWidget::item:selected"));
    QVERIFY(qss.contains("QMenu::item:selected"));
    QVERIFY(qss.contains("QToolTip"));
  }
  void minimalLightThemeFallbacks() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString colorsFile = dir.filePath("colors.toml");
    // Exercise single-quoted, bare hex, and trailing comments with omitted keys.
    writeFile(colorsFile,
              "background = '#ffffff' # light background\n"
              "foreground = #111111 # dark text\n");
    ThemeManager theme(qApp, colorsFile);
    const QPalette p = qApp->palette();
    QCOMPARE(p.color(QPalette::Base), QColor("#ffffff"));
    QCOMPARE(p.color(QPalette::WindowText), QColor("#111111"));
    QVERIFY(p.color(QPalette::Window).lightnessF() > 0.85);
    QCOMPARE(p.color(QPalette::Button), p.color(QPalette::Window));
    QVERIFY(wcagContrast(p.color(QPalette::Mid), p.color(QPalette::Window)) >=
            1.4);
    QVERIFY(wcagContrast(p.color(QPalette::Highlight), p.color(QPalette::Base)) >=
            1.35);
    QVERIFY(wcagContrast(p.color(QPalette::HighlightedText),
                         p.color(QPalette::Highlight)) >= 4.5);
    QVERIFY(wcagContrast(p.color(QPalette::Disabled, QPalette::ButtonText),
                         p.color(QPalette::Button)) >= 2.4);
    QVERIFY(wcagContrast(p.color(QPalette::PlaceholderText),
                         p.color(QPalette::Base)) >= 2.2);
  }
};
QTEST_MAIN(Tests)
#include "tests.moc"
