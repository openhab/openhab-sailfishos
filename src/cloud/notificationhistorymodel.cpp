#include "notificationhistorymodel.h"

#include <QFileInfo>
#include <QVariantList>
#include <QVariantMap>

NotificationHistoryModel::NotificationHistoryModel(NotificationStore *store, QObject *parent)
    : QAbstractListModel(parent)
    , m_store(store)
{
    // The file is replaced on every write (QSaveFile): watch its directory.
    m_settle.setSingleShot(true);
    m_settle.setInterval(300);
    connect(&m_settle, &QTimer::timeout, this, &NotificationHistoryModel::onDirectoryChanged);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_settle,
            static_cast<void (QTimer::*)()>(&QTimer::start));
    reload();
}

void NotificationHistoryModel::onDirectoryChanged()
{
    // Polls also write the file (time, errors): reload only when the list
    // itself changed, so the view does not jump.
    const QList<NotificationStore::Entry> entries = m_store->entries();
    if (signature(entries) != signature(m_entries)) reload();
}

QString NotificationHistoryModel::signature(const QList<NotificationStore::Entry> &entries)
{
    QString s;
    for (const NotificationStore::Entry &entry : entries) {
        s += entry.message.id + (entry.read ? QLatin1Char('r') : QLatin1Char('u'))
                + (entry.hidden ? QLatin1Char('h') : QLatin1Char('v')) + QLatin1Char('\n');
    }
    return s;
}

int NotificationHistoryModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_entries.size();
}

QVariant NotificationHistoryModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size()) return QVariant();
    const NotificationStore::Entry &entry = m_entries.at(index.row());
    const CloudMessage &m = entry.message;
    switch (role) {
    case NotificationIdRole: return m.id;
    case CreatedRole:        return m.created.toLocalTime();
    case TitleRole:          return m.title;
    case MessageRole:        return m.message;
    case IconRole:           return m.icon;
    case SeverityRole:       return m.severity;
    case TagRole:            return m.tag;
    case ReferenceIdRole:    return m.referenceId;
    case OnClickRole:        return m.onClick;
    case MediaUrlRole:       return m.mediaUrl;
    case ActionsRole: {
        QVariantList list;
        for (const CloudAction &action : m.actions) {
            QVariantMap a;
            a.insert(QStringLiteral("label"), action.label);
            a.insert(QStringLiteral("action"), action.action);
            list.append(a);
        }
        return list;
    }
    case CriticalRole:       return m.isCritical();
    case ReadRole:           return entry.read;
    case HiddenRole:         return entry.hidden;
    }
    return QVariant();
}

QHash<int, QByteArray> NotificationHistoryModel::roleNames() const
{
    return {
        { NotificationIdRole, "notificationId" },
        { CreatedRole,        "created" },
        { TitleRole,          "title" },
        { MessageRole,        "message" },
        { IconRole,           "icon" },
        { SeverityRole,       "severity" },
        { TagRole,            "tag" },
        { ReferenceIdRole,    "referenceId" },
        { OnClickRole,        "onClick" },
        { MediaUrlRole,       "mediaUrl" },
        { ActionsRole,        "actions" },
        { CriticalRole,       "critical" },
        { ReadRole,           "read" },
        { HiddenRole,         "hidden" },
    };
}

int NotificationHistoryModel::unreadCount() const
{
    int unread = 0;
    for (const NotificationStore::Entry &entry : m_entries) {
        if (!entry.read && !entry.hidden) ++unread;
    }
    return unread;
}

void NotificationHistoryModel::reload()
{
    const QString file = m_store->filePath();
    const QString directory = file.isEmpty() ? QString() : QFileInfo(file).absolutePath();
    if (!m_watcher.directories().contains(directory)) {
        if (!m_watcher.directories().isEmpty()) m_watcher.removePaths(m_watcher.directories());
        if (!directory.isEmpty()) m_watcher.addPath(directory);
    }
    beginResetModel();
    m_entries = m_store->entries();
    endResetModel();
    emit countChanged();
}

QStringList NotificationHistoryModel::unreadIds() const
{
    QStringList ids;
    for (const NotificationStore::Entry &entry : m_entries) {
        if (!entry.read) ids.append(entry.message.id);
    }
    return ids;
}

void NotificationHistoryModel::markAllRead()
{
    if (m_store->markAllRead()) reload();
}

void NotificationHistoryModel::remove(const QString &id)
{
    if (m_store->remove(id)) reload();
}

void NotificationHistoryModel::clear()
{
    if (m_store->clear()) reload();
}
