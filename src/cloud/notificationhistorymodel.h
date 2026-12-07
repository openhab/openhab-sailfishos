#ifndef NOTIFICATIONHISTORYMODEL_H
#define NOTIFICATIONHISTORYMODEL_H

#include <QAbstractListModel>
#include <QStringList>

#include "notificationstore.h"

/**
 * The notification history (NotificationStore) as a list for QML, newest
 * first. Reload it whenever the file changed, e.g. on
 * NotificationPoller::historyChanged().
 */
class NotificationHistoryModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int unreadCount READ unreadCount NOTIFY countChanged)

public:
    enum Role {
        NotificationIdRole = Qt::UserRole + 1,
        CreatedRole,
        TitleRole,
        MessageRole,
        IconRole,
        SeverityRole,
        TagRole,
        ReferenceIdRole,
        OnClickRole,
        MediaUrlRole,
        ActionsRole,
        CriticalRole,
        ReadRole,
        HiddenRole
    };

    explicit NotificationHistoryModel(NotificationStore *store, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_entries.size(); }
    int unreadCount() const;

    Q_INVOKABLE void reload();
    /** Ids of the unread entries, e.g. to keep them highlighted after markAllRead(). */
    Q_INVOKABLE QStringList unreadIds() const;
    Q_INVOKABLE void markAllRead();
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void clear();

signals:
    void countChanged();

private:
    NotificationStore *m_store;
    QList<NotificationStore::Entry> m_entries;
};

#endif // NOTIFICATIONHISTORYMODEL_H
