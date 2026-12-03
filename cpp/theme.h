#pragma once
#include <QApplication>
#include <QColor>
#include <QFileSystemWatcher>
#include <QIcon>
#include <QObject>
#include <QPixmap>

QPixmap themedPixmap(const QString &resource, int size, qreal dpr = 1.0,
                     const QColor &color = QColor());
QIcon themedIcon(const QString &resource, int size = 64, qreal dpr = 1.0,
                 const QColor &color = QColor());

class ThemeManager : public QObject {
  Q_OBJECT
public:
  explicit ThemeManager(QApplication *app, QString colorsPath = {});
  static QString resolveColorsPath();
  QString colorsPath() const { return m_path; }
  QColor foreground() const { return m_foreground; }
  void apply();

signals:
  void changed();

private:
  QApplication *m_app;
  QFileSystemWatcher m_watcher;
  QString m_path;
  QColor m_foreground;
  void armWatcher();
};
