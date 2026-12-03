#include "theme.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QPalette>
#include <QRegularExpression>
#include <cmath>

static QColor blendColor(const QColor &a, const QColor &b, qreal weightA) {
  const qreal weightB = 1.0 - weightA;
  return QColor::fromRgb(
      int(std::lround(a.red() * weightA + b.red() * weightB)),
      int(std::lround(a.green() * weightA + b.green() * weightB)),
      int(std::lround(a.blue() * weightA + b.blue() * weightB)));
}

static qreal relativeLuminance(const QColor &color) {
  auto channel = [](qreal c) {
    return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * channel(color.redF()) + 0.7152 * channel(color.greenF()) +
         0.0722 * channel(color.blueF());
}

static qreal contrastRatio(const QColor &a, const QColor &b) {
  const qreal l1 = relativeLuminance(a), l2 = relativeLuminance(b);
  return (qMax(l1, l2) + 0.05) / (qMin(l1, l2) + 0.05);
}

QPixmap themedPixmap(const QString &resource, int size, qreal dpr,
                     const QColor &color) {
  const qreal scale = dpr > 0.0 ? dpr : 1.0;
  const int pixelSize = qMax(1, int(std::lround(size * scale)));
  QImage source(resource);
  if (source.isNull())
    return {};
  QImage img = source
                   .scaled(pixelSize, pixelSize, Qt::KeepAspectRatio,
                           Qt::SmoothTransformation)
                   .convertToFormat(QImage::Format_ARGB32_Premultiplied);
  const QColor tint =
      color.isValid() ? color
                      : QApplication::palette().color(QPalette::WindowText);
  QPainter painter(&img);
  painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
  painter.fillRect(img.rect(), tint);
  painter.end();
  img.setDevicePixelRatio(scale);
  return QPixmap::fromImage(img);
}

QIcon themedIcon(const QString &resource, int size, qreal dpr,
                 const QColor &color) {
  QIcon icon;
  const QPixmap pm = themedPixmap(resource, size, dpr, color);
  if (!pm.isNull())
    icon.addPixmap(pm);
  return icon;
}

QString ThemeManager::resolveColorsPath() {
  const QString overrideDir = qEnvironmentVariable("TETHER_THEME_DIR").trimmed();
  if (!overrideDir.isEmpty()) {
    const QFileInfo info(overrideDir);
    if (info.isFile())
      return info.absoluteFilePath();
    const QString direct = QDir(overrideDir).filePath("colors.toml");
    if (QFile::exists(direct))
      return direct;
    const QString nested = QDir(overrideDir).filePath("theme/colors.toml");
    if (QFile::exists(nested))
      return nested;
    return direct;
  }
  const QString stateHome = qEnvironmentVariable("XDG_STATE_HOME").trimmed();
  const QString base =
      stateHome.isEmpty() ? QDir::homePath() + "/.local/state" : stateHome;
  return QDir(base).filePath("omarchy/current/theme/colors.toml");
}

ThemeManager::ThemeManager(QApplication *app, QString colorsPath)
    : QObject(app), m_app(app),
      m_path(colorsPath.isEmpty() ? resolveColorsPath()
                                  : std::move(colorsPath)) {
  connect(&m_watcher, &QFileSystemWatcher::fileChanged, this,
          &ThemeManager::apply);
  connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this,
          &ThemeManager::apply);
  armWatcher();
  apply();
}

void ThemeManager::armWatcher() {
  const QFileInfo colorsInfo(m_path);
  const QString themeDir = colorsInfo.absolutePath();
  const QString currentDir = QFileInfo(themeDir).absolutePath();
  const QString canonicalThemeDir = QFileInfo(themeDir).canonicalFilePath();
  const QString canonicalColors = colorsInfo.canonicalFilePath();

  QStringList wantedDirs;
  for (const auto &dir : {currentDir, themeDir, canonicalThemeDir}) {
    if (!dir.isEmpty() && QFileInfo::exists(dir) && !wantedDirs.contains(dir))
      wantedDirs << dir;
  }
  for (const auto &existing : m_watcher.directories()) {
    if (!wantedDirs.contains(existing))
      m_watcher.removePath(existing);
  }
  for (const auto &dir : wantedDirs) {
    if (!m_watcher.directories().contains(dir))
      m_watcher.addPath(dir);
  }

  QStringList wantedFiles;
  for (const auto &file : {m_path, canonicalColors}) {
    if (!file.isEmpty() && QFile::exists(file) && !wantedFiles.contains(file))
      wantedFiles << file;
  }
  for (const auto &existing : m_watcher.files()) {
    if (!wantedFiles.contains(existing))
      m_watcher.removePath(existing);
  }
  for (const auto &file : wantedFiles) {
    if (!m_watcher.files().contains(file))
      m_watcher.addPath(file);
  }
}

void ThemeManager::apply() {
  QHash<QString, QColor> c;
  QFile f(m_path);
  if (f.open(QIODevice::ReadOnly)) {
    static const QRegularExpression re(
        R"re(^([A-Za-z0-9_]+)\s*=\s*(?:"(#[0-9A-Fa-f]{6})"|'(#[0-9A-Fa-f]{6})'|(#[0-9A-Fa-f]{6}))(?:\s*(?:#.*)?)?$)re");
    for (const auto &line : QString::fromUtf8(f.readAll()).split('\n')) {
      const QString trimmed = line.trimmed();
      if (trimmed.isEmpty() || trimmed.startsWith('#'))
        continue;
      const auto m = re.match(trimmed);
      if (m.hasMatch()) {
        const QString hex = !m.captured(2).isEmpty()   ? m.captured(2)
                            : !m.captured(3).isEmpty() ? m.captured(3)
                                                       : m.captured(4);
        const QColor parsed(hex);
        if (parsed.isValid())
          c.insert(m.captured(1), parsed);
      }
    }
  }

  const QColor bg = c.value("background", QColor("#121212"));
  const bool isLight = bg.lightnessF() >= 0.5;
  const QColor fg =
      c.value("foreground", isLight ? QColor("#000000") : QColor("#bebebe"));
  const QColor accent =
      c.value("accent", isLight ? QColor("#1e66f5") : QColor("#e68e0d"));
  const QColor panel = c.value(
      "dark_background", isLight ? bg.darker(106) : bg.darker(125));
  const QColor surface =
      c.value("lighter_background",
              isLight ? bg.darker(108)
                      : (bg.value() < 16 ? QColor("#1e1e1e") : bg.lighter(135)));
  const QColor altBase = blendColor(fg, bg, 0.04);
  const QColor button = isLight ? panel : surface;
  const QColor muted = c.value("muted");
  const QColor darkFg = c.value("dark_foreground");

  QColor border;
  if (muted.isValid() && contrastRatio(muted, panel) >= 1.4)
    border = muted;
  else if (surface.isValid() && contrastRatio(surface, panel) >= 1.4)
    border = surface;
  else
    border = blendColor(fg, panel, 0.35);

  QColor rawSelection = c.value("selection");
  if (!rawSelection.isValid())
    rawSelection = c.value("selection_background");
  QColor selection =
      rawSelection.isValid() ? rawSelection : blendColor(accent, bg, 0.35);
  if (contrastRatio(selection, bg) < 1.35) {
    selection = blendColor(accent, bg, 0.35);
    if (contrastRatio(selection, bg) < 1.35)
      selection = blendColor(accent, bg, 0.55);
    if (contrastRatio(selection, bg) < 1.35)
      selection = blendColor(fg, bg, 0.25);
  }

  QColor selectionFg;
  const QColor rawSelectionFg = c.value("selection_foreground");
  if (rawSelectionFg.isValid() &&
      contrastRatio(rawSelectionFg, selection) >= 4.5) {
    selectionFg = rawSelectionFg;
  } else {
    qreal bestContrast = -1.0;
    for (const QColor &cand :
         {fg, bg, QColor("#ffffff"), QColor("#000000")}) {
      const qreal ratio = contrastRatio(cand, selection);
      if (ratio > bestContrast) {
        bestContrast = ratio;
        selectionFg = cand;
      }
    }
  }

  auto readableOnChrome = [&](const QColor &cand) {
    return cand.isValid() && contrastRatio(cand, button) >= 2.4 &&
           contrastRatio(cand, panel) >= 2.4;
  };
  QColor disabledFg;
  if (readableOnChrome(darkFg))
    disabledFg = darkFg;
  else if (readableOnChrome(muted))
    disabledFg = muted;
  else
    disabledFg = blendColor(fg, panel, 0.45);

  QColor placeholder;
  if (darkFg.isValid() && contrastRatio(darkFg, bg) >= 2.2)
    placeholder = darkFg;
  else if (muted.isValid() && contrastRatio(muted, bg) >= 2.5)
    placeholder = muted;
  else
    placeholder = blendColor(fg, bg, 0.55);

  m_foreground = fg;

  QPalette p(button, panel);
  p.setColor(QPalette::Window, panel);
  p.setColor(QPalette::WindowText, fg);
  p.setColor(QPalette::Base, bg);
  p.setColor(QPalette::AlternateBase, altBase);
  p.setColor(QPalette::Text, fg);
  p.setColor(QPalette::Button, button);
  p.setColor(QPalette::ButtonText, fg);
  p.setColor(QPalette::BrightText, selectionFg);
  p.setColor(QPalette::Light,
             isLight ? button.lighter(115) : button.lighter(140));
  p.setColor(QPalette::Midlight,
             isLight ? button.lighter(107) : button.lighter(120));
  p.setColor(QPalette::Mid, border);
  p.setColor(QPalette::Dark,
             isLight ? button.darker(135) : button.darker(150));
  p.setColor(QPalette::Shadow,
             isLight ? button.darker(180) : QColor("#000000"));
  p.setColor(QPalette::Highlight, selection);
  p.setColor(QPalette::HighlightedText, selectionFg);
  p.setColor(QPalette::PlaceholderText, placeholder);
  p.setColor(QPalette::ToolTipBase, bg);
  p.setColor(QPalette::ToolTipText, fg);
  p.setColor(QPalette::Link, accent);
  p.setColor(QPalette::LinkVisited, accent);
  p.setColor(QPalette::Disabled, QPalette::WindowText, disabledFg);
  p.setColor(QPalette::Disabled, QPalette::Text, disabledFg);
  p.setColor(QPalette::Disabled, QPalette::ButtonText, disabledFg);

  m_app->setPalette(p);
  m_app->setStyleSheet(
      QString("QWidget { font-size: 13px; } "
              "QDialogButtonBox { dialogbuttonbox-buttons-have-icons: 0; } "
              "QPushButton, QLineEdit, QComboBox { padding: 7px 10px; border: 1px solid %1; border-radius: 6px; } "
              "QPushButton { background: %4; color: %7; } "
              "QLineEdit, QComboBox { background: %8; color: %7; } "
              "QPushButton:hover { border-color: %2; } "
              "QPushButton:disabled, QLineEdit:disabled, QComboBox:disabled { color: %3; } "
              "QComboBox QAbstractItemView { background: %8; color: %7; selection-background-color: %5; selection-color: %6; } "
              "QTableWidget { border: 1px solid %1; border-radius: 6px; gridline-color: %1; background: %8; alternate-background-color: %9; color: %7; } "
              "QListWidget, QTextBrowser, QPlainTextEdit { border: 1px solid %1; border-radius: 6px; background: %8; color: %7; } "
              "QHeaderView::section { background: %4; color: %7; padding: 8px; border: none; border-bottom: 1px solid %1; } "
              "QTableCornerButton::section { background: %4; border: none; border-bottom: 1px solid %1; } "
              "QTableWidget::item { padding: 5px; } "
              "QTableWidget::item:selected, QListWidget::item:selected, QMenu::item:selected { background: %5; color: %6; } "
              "QToolTip { background: %8; color: %7; border: 1px solid %1; padding: 4px 6px; }")
          .arg(border.name(), accent.name(), disabledFg.name(), button.name(),
               selection.name(), selectionFg.name(), fg.name(), bg.name(),
               altBase.name()));

  const QIcon appIcon = themedIcon(":/tether.png", 64, 1.0, fg);
  if (!appIcon.isNull())
    m_app->setWindowIcon(appIcon);

  armWatcher();
  emit changed();
}
