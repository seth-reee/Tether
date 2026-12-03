#pragma once
#include "config.h"
#include "systemdclient.h"
#include <QMainWindow>
class QEvent;
class QLabel;
class QTableWidget;

class MainWindow : public QMainWindow {
  Q_OBJECT
public:
  MainWindow(AppConfig config, ConfigStore store);
protected:
  void changeEvent(QEvent *event) override;
private slots:
  void refresh();
  void settings();
  void control(const QString &, bool);
  void updateThemeIcons();

private:
  AppConfig m_config;
  ConfigStore m_store;
  QLabel *m_titleIcon = nullptr;
  QTableWidget *m_table;
  QLabel *m_summary;
  QWidget *m_welcome;
  HelperClient m_helper;
  QStringList m_rowKeys;
  Q_INVOKABLE QStringList collectControlIds(bool all) const;
};
