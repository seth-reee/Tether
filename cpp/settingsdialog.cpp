#include "settingsdialog.h"
#include "backends.h"
#include "plainmessagebox.h"
#include "theme.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHostInfo>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QTextBrowser>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTableWidget>
#include <QTcpSocket>
#include <QTemporaryFile>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>
#include <QtConcurrent>
#include <memory>

void showTetherAbout(QWidget *parent) {
  auto *popup = new QDialog(parent);
  popup->setObjectName("aboutDialog");
  popup->setAttribute(Qt::WA_DeleteOnClose);
  popup->setWindowTitle("About Tether");
  popup->resize(580, 440);
  auto *layout = new QVBoxLayout(popup);
  layout->setContentsMargins(20, 20, 20, 20);
  layout->setSpacing(10);

  auto *icon = new QLabel;
  icon->setObjectName("tetherAboutIcon");
  auto refreshIcon = [icon, popup] {
    icon->setPixmap(
        themedPixmap(":/tether.png", 72, popup->devicePixelRatioF()));
  };
  refreshIcon();
  if (auto *theme = qApp->findChild<ThemeManager *>())
    QObject::connect(theme, &ThemeManager::changed, popup, refreshIcon);
  layout->addWidget(icon);
  auto *heading = new QLabel("Tether " TETHER_VERSION);
  QFont font = heading->font();
  font.setPointSize(17);
  font.setBold(true);
  heading->setFont(font);
  layout->addWidget(heading);
  layout->addWidget(new QLabel(
      "A lightweight desktop manager for NFS and SMB network shares on Omarchy Linux."));

  auto *github = new QLabel(
      "Created by seth-reee · <a href=\"https://github.com/seth-reee\">GitHub profile</a>");
  github->setOpenExternalLinks(true);
  layout->addWidget(github);
  layout->addWidget(new QLabel(
      "MIT License · Copyright © 2026 seth-reee"));

  QFile license(":/LICENSE");
  auto *licenseText = new QTextBrowser;
  if (license.open(QIODevice::ReadOnly))
    licenseText->setPlainText(QString::fromUtf8(license.readAll()));
  layout->addWidget(licenseText, 1);

  auto *close = new QPushButton("Close");
  auto *bottom = new QHBoxLayout;
  bottom->addStretch();
  bottom->addWidget(close);
  layout->addLayout(bottom);
  QObject::connect(close, &QPushButton::clicked, popup, &QDialog::accept);
  popup->open();
}

SettingsDialog::SettingsDialog(const AppConfig &c, QWidget *p,
                               ConfigStore store)
    : QDialog(p), m_config(c), m_store(std::move(store)), m_helper(this) {
  setWindowTitle("Tether Settings");
  resize(900, 600);
  auto *outer = new QVBoxLayout(this);
  auto *tabs = new QTabWidget;
  outer->addWidget(tabs);
  auto *g = new QWidget;
  auto *gf = new QFormLayout(g);
  m_root = new QLineEdit(c.mountRoot);
  gf->addRow("Default mount root", m_root);
  auto *review = new QPushButton("Advanced: preview system configuration");
  connect(review, &QPushButton::clicked, this, &SettingsDialog::preview);
  gf->addRow("System integration", review);
  tabs->addTab(g, "General");
  auto *sPage = new QWidget;
  auto *sl = new QHBoxLayout(sPage);
  m_servers = new QListWidget;
  connect(m_servers, &QListWidget::currentRowChanged, this,
          &SettingsDialog::loadServer);
  sl->addWidget(m_servers, 1);
  auto *formWidget = new QWidget;
  auto *f = new QFormLayout(formWidget);
  m_name = new QLineEdit;
  m_host = new QLineEdit;
  m_fallback = new QLineEdit;
  m_protocol = new QComboBox;
  m_protocol->setObjectName("serverProtocol");
  m_protocol->addItems({"NFS", "SMB"});
  m_nfs = new QComboBox;
  m_nfs->addItems(allowedNfsVersions());
  m_user = new QLineEdit;
  m_domain = new QLineEdit;
  m_smbver = new QComboBox;
  m_smbver->addItems(allowedSmbVersions());
  m_options = new QLineEdit;
  m_password = new QLineEdit;
  m_password->setEchoMode(QLineEdit::Password);
  m_nfs->setObjectName("nfsVersion");
  m_user->setObjectName("smbUsername");
  m_domain->setObjectName("smbDomain");
  m_smbver->setObjectName("smbVersion");
  m_password->setObjectName("smbPassword");
  for (auto row :
       QList<QPair<QString, QWidget *>>{{"Name", m_name},
                                        {"Hostname / IP", m_host},
                                        {"Fallback IP", m_fallback},
                                        {"Protocol", m_protocol},
                                        {"NFS version", m_nfs},
                                        {"SMB username", m_user},
                                        {"SMB domain", m_domain},
                                        {"SMB version", m_smbver},
                                        {"Mount options", m_options},
                                        {"SMB password", m_password}})
    f->addRow(row.first, row.second);
  auto updateProtocolFields = [this, f] {
    const bool smb = m_protocol->currentText() == "SMB";
    f->setRowVisible(m_nfs, !smb);
    for (QWidget *field : QList<QWidget *>{m_user, m_domain, m_smbver, m_password})
      f->setRowVisible(field, smb);
  };
  connect(m_protocol, &QComboBox::currentIndexChanged, this,
          [this, updateProtocolFields] {
            updateProtocolFields();
            syncServerForm();
          });
  connect(m_name, &QLineEdit::textEdited, this,
          [this] { syncServerForm(); });
  updateProtocolFields();
  auto *sb = new QHBoxLayout;
  for (auto pair : QList<QPair<QString, void (SettingsDialog::*)()>>{
           {"Add", &SettingsDialog::addServer},
           {"Remove", &SettingsDialog::removeServer},
           {"Test", &SettingsDialog::testConnection},
           {"Discover", &SettingsDialog::discover}}) {
    auto *b = new QPushButton(pair.first);
    connect(b, &QPushButton::clicked, this, pair.second);
    sb->addWidget(b);
  }
  f->addRow(sb);
  sl->addWidget(formWidget, 2);
  tabs->addTab(sPage, "Servers");
  auto *hPage = new QWidget;
  auto *hl = new QVBoxLayout(hPage);
  m_shares = new QTableWidget(0, 6);
  m_shares->setSelectionBehavior(QAbstractItemView::SelectRows);
  m_shares->setSelectionMode(QAbstractItemView::ExtendedSelection);
  m_shares->setHorizontalHeaderLabels(
      {"Server", "Name", "Remote path", "Local path", "Automount", "Enabled"});
  hl->addWidget(m_shares);
  auto *hb = new QHBoxLayout;
  auto *add = new QPushButton("Add manually");
  auto *remove = new QPushButton("Remove selected");
  connect(add, &QPushButton::clicked, this, &SettingsDialog::addShare);
  connect(remove, &QPushButton::clicked, this, &SettingsDialog::removeShare);
  hb->addWidget(add);
  hb->addWidget(remove);
  hb->addStretch();
  hl->addLayout(hb);
  tabs->addTab(hPage, "Shares");
  auto *buttons = new QDialogButtonBox;
  auto *save = buttons->addButton("Save && Apply", QDialogButtonBox::AcceptRole);
  save->setObjectName("saveApplyButton");
  auto *cancel = buttons->addButton("Cancel", QDialogButtonBox::RejectRole);
  cancel->setObjectName("cancelButton");
  auto *about = buttons->addButton("About", QDialogButtonBox::HelpRole);
  about->setObjectName("aboutButton");
  connect(about, &QPushButton::clicked, this, [this] { showTetherAbout(this); });
  connect(buttons, &QDialogButtonBox::accepted, this,
          &SettingsDialog::saveAndAccept);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  outer->addWidget(buttons);
  connect(&m_helper, &HelperClient::finished, this, [this](const QString &m) {
    if (m_acceptAfterApply) {
      m_acceptAfterApply = false;
      try {
        m_store.save(m_config);
        m_savedToDisk = true;
      } catch (const std::exception &error) {
        PlainMessageBox::warning(this, "Save failed", error.what());
        return;
      }
      accept();
      return;
    }
    PlainMessageBox::information(this, "Applied", m);
  });
  connect(&m_helper, &HelperClient::failed, this, [this](const QString &m) {
    const bool wasSaveApply = m_acceptAfterApply;
    m_acceptAfterApply = false;
    // If units were installed and only activation failed (e.g. offline server),
    // persist the configuration so mounting can be retried.
    if (wasSaveApply && m.contains("Configuration installed")) {
      try {
        m_store.save(m_config);
        m_savedToDisk = true;
      } catch (const std::exception &error) {
        PlainMessageBox::warning(this, "Save failed", error.what());
      }
    }
    PlainMessageBox::warning(this, "Apply failed", m);
  });
  rebuildServers();
  rebuildShares();
}
void SettingsDialog::rebuildServers() {
  QSignalBlocker blocker(m_servers);
  m_loadedServer = -1;
  int row = m_servers->currentRow();
  m_servers->clear();
  for (const auto &s : m_config.servers)
    m_servers->addItem(s.name + " (" + protocolName(s.protocol).toUpper() +
                       ")");
  if (!m_config.servers.isEmpty())
    m_servers->setCurrentRow(qBound(0, row, m_config.servers.size() - 1));
  loadServer(m_servers->currentRow());
}
void SettingsDialog::syncServerForm() {
  int row = m_loadedServer;
  if (row < 0 || row >= m_config.servers.size())
    return;
  auto &s = m_config.servers[row];
  s.name = m_name->text().trimmed();
  s.hostname = m_host->text().trimmed();
  s.fallbackIp = m_fallback->text().trimmed();
  s.protocol =
      m_protocol->currentText() == "SMB" ? Protocol::Smb : Protocol::Nfs;
  s.nfsVersion = m_nfs->currentText().trimmed();
  s.smbUsername = m_user->text().trimmed();
  s.smbDomain = m_domain->text().trimmed();
  s.smbVersion = m_smbver->currentText().trimmed();
  s.mountOptions = m_options->text().trimmed();
  if (s.protocol == Protocol::Smb && m_password->isModified()) {
    m_passwords[s.id] = m_password->text();
    m_passwordEdits.insert(s.id);
    m_password->setModified(false);
  }
  if (auto *item = m_servers->item(row))
    item->setText(s.name + " (" + protocolName(s.protocol).toUpper() + ")");
  for (int r = 0; r < m_shares->rowCount() && r < m_config.shares.size(); ++r)
    if (m_config.shares[r].serverId == s.id && m_shares->item(r, 0))
      m_shares->item(r, 0)->setText(s.name);
}
void SettingsDialog::loadServer(int row) {
  syncServerForm();
  if (row < 0 || row >= m_config.servers.size()) {
    m_loadedServer = -1;
    m_name->clear();
    m_host->clear();
    m_fallback->clear();
    m_user->clear();
    m_domain->clear();
    m_options->clear();
    m_password->clear();
    m_password->setModified(false);
    return;
  }
  m_loadedServer = row;
  const auto &s = m_config.servers[row];
  QSignalBlocker blockProtocol(m_protocol);
  m_name->setText(s.name);
  m_host->setText(s.hostname);
  m_fallback->setText(s.fallbackIp);
  m_protocol->setCurrentText(protocolName(s.protocol).toUpper());
  const int nfsIndex = m_nfs->findText(s.nfsVersion);
  m_nfs->setCurrentIndex(nfsIndex >= 0 ? nfsIndex : m_nfs->findText("4"));
  m_user->setText(s.smbUsername);
  m_domain->setText(s.smbDomain);
  const int smbIndex = m_smbver->findText(s.smbVersion);
  m_smbver->setCurrentIndex(smbIndex >= 0 ? smbIndex : 0);
  m_options->setText(s.mountOptions);
  m_password->clear();
  m_password->setPlaceholderText("Leave blank to keep saved password");
  if (m_passwords.contains(s.id))
    m_password->setText(m_passwords.value(s.id));
  m_password->setModified(false);
  if (auto *form = qobject_cast<QFormLayout *>(m_nfs->parentWidget()->layout())) {
    const bool smb = s.protocol == Protocol::Smb;
    form->setRowVisible(m_nfs, !smb);
    for (QWidget *field : QList<QWidget *>{m_user, m_domain, m_smbver, m_password})
      form->setRowVisible(field, smb);
  }
}
bool SettingsDialog::applyServer() {
  syncServerForm();
  int row = m_loadedServer;
  if (row < 0 || row >= m_config.servers.size())
    return true;
  try {
    auto s = m_config.servers[row];
    s.hostname = validateAddress(s.hostname);
    if (!s.fallbackIp.isEmpty())
      s.fallbackIp = validateAddress(s.fallbackIp);
    if (!allowedNfsVersions().contains(s.nfsVersion))
      throw std::invalid_argument("Unsupported NFS version");
    if (!allowedSmbVersions().contains(s.smbVersion))
      throw std::invalid_argument("Unsupported SMB version");
    s.mountOptions = validateMountOptions(s.mountOptions);
    m_config.servers[row] = s;
    return true;
  } catch (const std::exception &e) {
    PlainMessageBox::warning(this, "Invalid server", e.what());
    return false;
  }
}
void SettingsDialog::addServer() {
  syncServerForm();
  Server server;
  server.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
  server.name = "New server";
  server.protocol = Protocol::Nfs;
  m_config.servers.append(server);
  rebuildServers();
  m_servers->setCurrentRow(m_config.servers.size() - 1);
  m_host->setPlaceholderText("Hostname or IP address");
  m_host->setFocus();
}
void SettingsDialog::beginAddServer() {
  findChild<QTabWidget *>()->setCurrentIndex(1);
  addServer();
}
void SettingsDialog::removeServer() {
  int row = m_servers->currentRow();
  if (row < 0 || row >= m_config.servers.size())
    return;
  // Discard selected server before validating; empty or invalid servers must
  // also be removable.
  const auto id = m_config.servers[row].id;
  m_loadedServer = -1;
  m_config.servers.removeAt(row);
  m_config.shares.removeIf([&](const Share &s) { return s.serverId == id; });
  m_passwords.remove(id);
  m_passwordEdits.remove(id);
  rebuildServers();
  rebuildShares();
}
void SettingsDialog::rebuildShares() {
  m_shares->setRowCount(0);
  for (const auto &h : m_config.shares) {
    int r = m_shares->rowCount();
    m_shares->insertRow(r);
    auto it = std::find_if(m_config.servers.begin(), m_config.servers.end(),
                           [&](const Server &s) { return s.id == h.serverId; });
    QStringList v{it == m_config.servers.end() ? "Missing" : it->name,
                  h.name,
                  h.remotePath,
                  h.localPath,
                  automountName(h.automount),
                  h.enabled ? "yes" : "no"};
    for (int i = 0; i < v.size(); ++i)
      m_shares->setItem(r, i, new QTableWidgetItem(v[i]));
    m_shares->item(r, 0)->setFlags(m_shares->item(r, 0)->flags() &
                                   ~Qt::ItemIsEditable);
    auto *mode = new QComboBox;
    mode->addItem("Manual", "disabled");
    mode->addItem("At boot", "boot");
    mode->addItem("On first access", "access");
    mode->setCurrentIndex(mode->findData(automountName(h.automount)));
    m_shares->setCellWidget(r, 4, mode);
    auto *enabled = new QCheckBox;
    enabled->setChecked(h.enabled);
    m_shares->setCellWidget(r, 5, enabled);
  }
}
static QString safeMountLeaf(QString name, const QString &fallback) {
  name = name.trimmed();
  name.replace('/', '_');
  name.replace('\\', '_');
  if (name.isEmpty() || name == "." || name == "..") {
    name = fallback.trimmed();
    name.replace('/', '_');
    name.replace('\\', '_');
  }
  return (name.isEmpty() || name == "." || name == "..") ? "share" : name;
}

void SettingsDialog::addShare() {
  if (!collectSettings())
    return;
  if (m_config.servers.isEmpty())
    return;
  int row = qMax(0, m_servers->currentRow());
  if (m_config.servers.size() > 1) {
    QStringList choices;
    for (int i = 0; i < m_config.servers.size(); ++i)
      choices << QString("%1: %2 (%3)")
                     .arg(i + 1)
                     .arg(m_config.servers[i].name,
                          protocolName(m_config.servers[i].protocol).toUpper());
    bool picked = false;
    const auto choice = QInputDialog::getItem(
        this, "Add share", "Server", choices, row, false, &picked);
    if (!picked)
      return;
    row = choices.indexOf(choice);
    if (row < 0)
      return;
  }
  bool ok = false;
  auto name = QInputDialog::getText(this, "Add share", "Share name",
                                    QLineEdit::Normal, "", &ok)
                  .trimmed();
  if (!ok || name.isEmpty())
    return;
  auto &s = m_config.servers[row];
  auto remote = QInputDialog::getText(
                    this, "Add share", "Remote path / SMB share",
                    QLineEdit::Normal,
                    s.protocol == Protocol::Nfs ? "/" : name, &ok)
                    .trimmed();
  if (ok) {
    const QString localPath = QDir::cleanPath(
        m_root->text().trimmed() + "/" + safeMountLeaf(name, s.name));
    m_config.shares.append({QUuid::createUuid().toString(QUuid::WithoutBraces),
                            s.id, name, remote, localPath, "",
                            AutomountMode::Disabled, true});
  }
  rebuildShares();
}
void SettingsDialog::removeShare() {
  auto rows = m_shares->selectionModel()->selectedRows();
  if (rows.isEmpty())
    return;
  // Discard selected rows before validating; invalid entries must also be
  // removable. Descending order preserves the remaining row-to-share mapping.
  std::sort(rows.begin(), rows.end(), [](const QModelIndex &a, const QModelIndex &b) {
    return a.row() > b.row();
  });
  for (const auto &row : rows) {
    m_config.shares.removeAt(row.row());
    m_shares->removeRow(row.row());
  }
}
QString SettingsDialog::lookupPassword(const QString &id) {
  QProcess p;
  p.start("/usr/bin/secret-tool",
          {"lookup", "application", "tether", "server", id});
  if (!p.waitForFinished(3000) || p.exitCode() != 0)
    return {};
  auto bytes = p.readAllStandardOutput();
  if (bytes.endsWith('\n'))
    bytes.chop(1);
  return QString::fromUtf8(bytes);
}
bool SettingsDialog::storePassword(const QString &id, const QString &password) {
  QProcess p;
  p.start("/usr/bin/secret-tool", {"store", "--label=Tether SMB password",
                                   "application", "tether", "server", id});
  if (!p.waitForStarted(2000))
    return false;
  p.write(password.toUtf8());
  p.closeWriteChannel();
  return p.waitForFinished(5000) && p.exitCode() == 0;
}
void SettingsDialog::preview() {
  if (!collectSettings())
    return;
  QDialog d(this);
  d.setWindowTitle("System configuration preview");
  d.resize(760, 520);
  auto *l = new QVBoxLayout(&d);
  auto *text = new QPlainTextEdit(previewUnits(m_config));
  text->setReadOnly(true);
  l->addWidget(text);
  auto *b =
      new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Close);
  connect(b->button(QDialogButtonBox::Apply), &QPushButton::clicked, &d,
          [this] { applySystemd(); });
  connect(b, &QDialogButtonBox::rejected, &d, &QDialog::reject);
  l->addWidget(b);
  d.exec();
}
void SettingsDialog::applySystemd() {
  if (!collectSettings())
    return;
  withPasswords([this] { m_helper.apply(m_config, m_passwords); }, true);
}
void SettingsDialog::saveAndAccept() {
  if (!collectSettings())
    return;
  withPasswords(
      [this] {
        m_acceptAfterApply = true;
        m_helper.apply(m_config, m_passwords);
      },
      true);
}

void SettingsDialog::withPasswords(std::function<void()> next, bool persist) {
  if (m_secretBusy)
    return;
  QStringList ids;
  for (const auto &server : m_config.servers)
    if (server.protocol == Protocol::Smb &&
        (!persist || serverHasEnabledShares(m_config, server.id)))
      ids << server.id;
  if (ids.isEmpty()) {
    next();
    return;
  }
  m_secretBusy = true;
  setEnabled(false);
  using Result = QPair<QHash<QString, QString>, QString>;
  auto *watcher = new QFutureWatcher<Result>(this);
  connect(watcher, &QFutureWatcher<Result>::finished, this,
          [this, watcher, next, persist, ids] {
            const auto result = watcher->result();
            watcher->deleteLater();
            m_secretBusy = false;
            setEnabled(true);
            if (!result.second.isEmpty()) {
              PlainMessageBox::warning(this, "Password storage", result.second);
              return;
            }
            m_passwords = result.first;
            if (persist)
              for (const auto &id : ids)
                m_passwordEdits.remove(id);
            next();
          });
  watcher->setFuture(QtConcurrent::run([ids, cached = m_passwords,
                                        edits = m_passwordEdits,
                                        persist]() mutable -> Result {
    for (const auto &id : ids) {
      if (!cached.contains(id) || cached.value(id).isEmpty()) {
        const QString found = lookupPassword(id);
        if (!found.isEmpty())
          cached[id] = found;
      }
      if (persist && edits.contains(id) && !storePassword(id, cached.value(id)))
        return {cached, "Secret Service could not store the SMB password. "
                        "Unlock your keyring and try again."};
    }
    return {cached, {}};
  }));
}
bool SettingsDialog::collectSettings() {
  syncServerForm();
  auto next = m_config;
  next.mountRoot = m_root->text().trimmed();
  try {
    next.mountRoot = validateAbsolutePath(next.mountRoot);
    QHash<QString, Server> serversById;
    for (auto &s : next.servers) {
      s.hostname = validateAddress(s.hostname);
      if (!s.fallbackIp.isEmpty())
        s.fallbackIp = validateAddress(s.fallbackIp);
      if (!allowedNfsVersions().contains(s.nfsVersion))
        throw std::invalid_argument("Unsupported NFS version.");
      if (!allowedSmbVersions().contains(s.smbVersion))
        throw std::invalid_argument("Unsupported SMB version.");
      s.mountOptions = validateMountOptions(s.mountOptions);
      serversById.insert(s.id, s);
    }
    QSet<QString> enabledPaths;
    for (int r = 0; r < m_shares->rowCount() && r < next.shares.size(); ++r) {
      auto &h = next.shares[r];
      h.name = m_shares->item(r, 1)->text().trimmed();
      h.remotePath = m_shares->item(r, 2)->text().trimmed();
      h.localPath = validateAbsolutePath(m_shares->item(r, 3)->text().trimmed());
      auto mode = qobject_cast<QComboBox *>(m_shares->cellWidget(r, 4))
                      ->currentData()
                      .toString();
      if (mode != "boot" && mode != "access" && mode != "disabled")
        throw std::invalid_argument(
            "Mount mode must be disabled, boot, or access.");
      h.automount = mode == "boot"     ? AutomountMode::Boot
                    : mode == "access" ? AutomountMode::Access
                                       : AutomountMode::Disabled;
      h.enabled =
          qobject_cast<QCheckBox *>(m_shares->cellWidget(r, 5))->isChecked();
      if (h.enabled) {
        if (!serversById.contains(h.serverId))
          throw std::invalid_argument("Share references a missing server.");
        const auto &srv = serversById[h.serverId];
        if (srv.protocol == Protocol::Nfs) {
          h.remotePath = validateAbsolutePath(h.remotePath);
        } else {
          if (h.remotePath.isEmpty() ||
              h.remotePath.contains(
                  QRegularExpression("[\\\\/\\n\\r\\x00]")))
            throw std::invalid_argument("Invalid SMB share name.");
          if (srv.smbUsername.isEmpty())
            throw std::invalid_argument(
                "SMB username is required for enabled shares.");
        }
        if (enabledPaths.contains(h.localPath))
          throw std::invalid_argument(
              "Two enabled shares use the same mount destination.");
        enabledPaths.insert(h.localPath);
      }
    }
    m_config = next;
    return true;
  } catch (const std::exception &e) {
    PlainMessageBox::warning(this, "Invalid settings", e.what());
    return false;
  }
}

void SettingsDialog::testConnection() {
  if (!applyServer())
    return;
  int row = m_servers->currentRow();
  if (row < 0)
    return;
  Server server = m_config.servers[row];
  QHostInfo::lookupHost(
      server.hostname, this, [this, server](const QHostInfo &info) {
        QString address =
            info.addresses().isEmpty() ? server.fallbackIp : server.hostname;
        if (address.isEmpty()) {
          PlainMessageBox::warning(
              this, "Connection failed",
              "Hostname did not resolve and no fallback IP is configured.");
          return;
        }
        auto *socket = new QTcpSocket(this);
        auto done = std::make_shared<bool>(false);
        connect(socket, &QTcpSocket::connected, this,
                [this, socket, done, address] {
                  if (*done)
                    return;
                  *done = true;
                  PlainMessageBox::information(this, "Connection",
                                           "Connected to " + address + ".");
                  socket->deleteLater();
                });
        connect(socket, &QTcpSocket::errorOccurred, this,
                [this, socket, done](QAbstractSocket::SocketError) {
                  if (*done)
                    return;
                  *done = true;
                  PlainMessageBox::warning(this, "Connection failed",
                                       socket->errorString());
                  socket->deleteLater();
                });
        QTimer::singleShot(4000, this, [this, socket, done] {
          if (!*done) {
            *done = true;
            socket->abort();
            PlainMessageBox::warning(this, "Connection failed",
                                 "Connection timed out.");
            socket->deleteLater();
          }
        });
        socket->connectToHost(address,
                              server.protocol == Protocol::Nfs ? 2049 : 445);
      });
}

void SettingsDialog::discover() {
  if (!collectSettings())
    return;
  int row = m_servers->currentRow();
  if (row < 0)
    return;
  Server server = m_config.servers[row];
  QHostInfo::lookupHost(
      server.hostname, this, [this, server](const QHostInfo &info) {
        QString address =
            info.addresses().isEmpty() ? server.fallbackIp : server.hostname;
        if (address.isEmpty()) {
          PlainMessageBox::warning(
              this, "Discovery failed",
              "Hostname did not resolve and no fallback IP is configured.");
          return;
        }
        runDiscovery(server, address);
      });
}

void SettingsDialog::runDiscovery(const Server &server,
                                  const QString &address) {
  if (server.protocol == Protocol::Smb &&
      (!m_passwords.contains(server.id) ||
       m_passwords.value(server.id).isEmpty())) {
    withPasswords([this, server, address] { runDiscovery(server, address); },
                  false);
    return;
  }
  auto *process = new QProcess(this);
  QStringList arguments;
  QTemporaryFile *credentials = nullptr;
  const QString program = server.protocol == Protocol::Nfs
                              ? "/usr/bin/showmount"
                              : "/usr/bin/smbclient";
  if (server.protocol == Protocol::Nfs)
    arguments = {"--exports", address};
  else {
    auto password = m_passwords.value(server.id);
    if (password.isEmpty()) {
      PlainMessageBox::warning(this, "Discovery failed",
                               "Save an SMB password first.");
      process->deleteLater();
      return;
    }
    credentials = new QTemporaryFile(
        QDir::tempPath() + "/tether-XXXXXX.cred", process);
    if (!credentials->open() ||
        !credentials->setPermissions(QFileDevice::ReadOwner |
                                     QFileDevice::WriteOwner)) {
      PlainMessageBox::warning(this, "Discovery failed",
                               "Could not create private credentials file.");
      process->deleteLater();
      return;
    }
    credentials->write(
        ("username=" + server.smbUsername + "\npassword=" + password + "\n" +
         (server.smbDomain.isEmpty() ? QString()
                                     : "domain=" + server.smbDomain + "\n"))
            .toUtf8());
    credentials->flush();
    arguments = {"-L", address, "-g", "-A", credentials->fileName()};
    const QString maxProto = smbClientProtocol(server.smbVersion);
    if (!maxProto.isEmpty())
      arguments << "-m" << maxProto;
  }
  auto done = std::make_shared<bool>(false);
  connect(process, &QProcess::errorOccurred, this,
          [this, process, done, program](QProcess::ProcessError error) {
            if (*done || error != QProcess::FailedToStart)
              return;
            *done = true;
            PlainMessageBox::warning(
                this, "Discovery failed",
                QString("Could not start %1 (%2).\nMake sure the required "
                        "protocol tools are installed. You can still add "
                        "shares manually.")
                    .arg(program, process->errorString()));
            process->deleteLater();
          });
  QTimer::singleShot(15000, this, [this, process, done] {
    if (*done)
      return;
    *done = true;
    process->kill();
    PlainMessageBox::warning(
        this, "Discovery failed",
        "Discovery timed out.\nYou can still add shares manually.");
    process->deleteLater();
  });
  connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
          this, [this, process, server, done](int code, QProcess::ExitStatus) {
            if (*done)
              return;
            *done = true;
            if (code != 0) {
              PlainMessageBox::warning(
                  this, "Discovery failed",
                  QString::fromUtf8(process->readAllStandardError()) +
                      "\nYou can still add shares manually.");
              process->deleteLater();
              return;
            }
            auto found = server.protocol == Protocol::Nfs
                             ? parseNfsExports(process->readAllStandardOutput())
                             : parseSmbShares(process->readAllStandardOutput());
            if (found.isEmpty()) {
              PlainMessageBox::information(
                  this, "Discovery",
                  "No shares were enumerated. NFSv4 discovery is not always "
                  "available; manual entry remains supported.");
              process->deleteLater();
              return;
            }
            QDialog dialog(this);
            dialog.setWindowTitle("Select discovered shares");
            dialog.setObjectName("discoveredSharesDialog");
            dialog.resize(640, qBound(360, 220 + int(found.size()) * 32, 600));
            auto *layout = new QVBoxLayout(&dialog);
            auto *list = new QListWidget;
            for (const auto &remote : found) {
              auto *item = new QListWidgetItem(remote, list);
              item->setCheckState(Qt::Checked);
            }
            layout->addWidget(list);
            auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok |
                                                 QDialogButtonBox::Cancel);
            connect(buttons, &QDialogButtonBox::accepted, &dialog,
                    &QDialog::accept);
            connect(buttons, &QDialogButtonBox::rejected, &dialog,
                    &QDialog::reject);
            layout->addWidget(buttons);
            if (dialog.exec() == QDialog::Accepted)
              for (int i = 0; i < list->count(); ++i)
                if (list->item(i)->checkState() == Qt::Checked) {
                  const QString remote =
                      server.protocol == Protocol::Nfs
                          ? QDir::cleanPath(list->item(i)->text())
                          : list->item(i)->text().trimmed();
                  const QString leaf =
                      server.protocol == Protocol::Nfs
                          ? safeMountLeaf(QFileInfo(remote).fileName(),
                                          server.name.isEmpty() ? "root"
                                                                : server.name)
                          : safeMountLeaf(remote, server.name);
                  const QString localPath =
                      QDir::cleanPath(m_root->text().trimmed() + "/" + leaf);
                  bool exists =
                      std::any_of(m_config.shares.begin(),
                                  m_config.shares.end(), [&](const Share &s) {
                                    return s.serverId == server.id &&
                                           s.remotePath == remote;
                                  });
                  if (!exists)
                    m_config.shares.append(
                        {QUuid::createUuid().toString(QUuid::WithoutBraces),
                         server.id, leaf, remote, localPath, "",
                         AutomountMode::Disabled, true});
                }
            rebuildShares();
            process->deleteLater();
          });
  process->start(program, arguments);
}
