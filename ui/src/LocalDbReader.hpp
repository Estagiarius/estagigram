/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef ESTAGIGRAM_UI_LOCAL_DB_READER_HPP
#define ESTAGIGRAM_UI_LOCAL_DB_READER_HPP

#include <QObject>
#include <QSqlDatabase>
#include <QVariantList>
#include <QVariantMap>

class LocalDbReader : public QObject {
    Q_OBJECT

public:
    explicit LocalDbReader(QObject* parent = NULL);
    virtual ~LocalDbReader();

    bool openReadOnly();
    QVariantList loadCachedChats(qint64 folderId = 0, int limit = 60);
    QVariantList loadCachedFolders();
    QVariantList loadCachedMessages(qint64 chatId, int limit = 40);
    QVariantMap computeActiveFrameSummary();
    QString getSetting(const QString& key, const QString& defVal);

private:
    QSqlDatabase m_db;
    bool m_opened;
};

#endif
