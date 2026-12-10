/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef ESTAGIGRAM_UI_CONTROLLERS_HPP
#define ESTAGIGRAM_UI_CONTROLLERS_HPP

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace bb { namespace cascades { class ArrayDataModel; class DataModel; } }
namespace bb { namespace multimedia { class AudioRecorder; } }
namespace bb { namespace system { class InvokeManager; } }

class IpcClient;
class LocalDbReader;
class KeyboardShortcutFilter;

class AuthController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString hint READ hint NOTIFY stateChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool hasApiCredentials READ hasApiCredentials NOTIFY apiCredentialsChanged)
    Q_PROPERTY(bool apiCredentialsEmbedded READ apiCredentialsEmbedded NOTIFY apiCredentialsChanged)
    Q_PROPERTY(int apiId READ apiId NOTIFY apiCredentialsChanged)
    Q_PROPERTY(bool useTestDc READ useTestDc NOTIFY apiCredentialsChanged)

public:
    explicit AuthController(IpcClient* ipc, QObject* parent = NULL);

    QString state() const { return m_state; }
    QString hint() const { return m_hint; }
    QString errorMessage() const { return m_errorMessage; }
    bool busy() const { return m_busy; }
    bool hasApiCredentials() const { return m_hasApiCredentials; }
    bool apiCredentialsEmbedded() const { return m_apiCredentialsEmbedded; }
    int apiId() const { return m_apiId; }
    bool useTestDc() const { return m_useTestDc; }

    Q_INVOKABLE void requestState();
    Q_INVOKABLE void submitApiCredentials(const QString& apiIdText, const QString& apiHash, bool useTestDc);
    Q_INVOKABLE void resetApiCredentials();
    Q_INVOKABLE void submitPhone(const QString& phone);
    Q_INVOKABLE void submitCode(const QString& code);
    Q_INVOKABLE void submitPassword(const QString& password);
    Q_INVOKABLE void logout(bool clearCache);

signals:
    void stateChanged();
    void errorMessageChanged();
    void busyChanged();
    void apiCredentialsChanged();

public slots:
    void onEvent(const QString& eventName, const QVariantMap& payload);
    void onResponse(const QString& reqId, bool ok, const QVariantMap& result, const QVariantMap& error);

private:
    IpcClient* m_ipc;
    QString m_state;
    QString m_hint;
    QString m_errorMessage;
    bool m_busy;
    bool m_hasApiCredentials;
    bool m_apiCredentialsEmbedded;
    int m_apiId;
    bool m_useTestDc;
    QString m_lastReqId;
    QString m_credsReqId;
};

class SearchController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList localChats READ localChats NOTIFY resultsChanged)
    Q_PROPERTY(QVariantList localMessages READ localMessages NOTIFY resultsChanged)
    Q_PROPERTY(QVariantList globalChats READ globalChats NOTIFY globalResultsChanged)
    Q_PROPERTY(bb::cascades::DataModel* resultsModel READ resultsModel CONSTANT)

public:
    explicit SearchController(IpcClient* ipc, QObject* parent = NULL);

    QVariantList localChats() const { return m_localChats; }
    QVariantList localMessages() const { return m_localMessages; }
    QVariantList globalChats() const { return m_globalChats; }
    bb::cascades::DataModel* resultsModel() const;

    Q_INVOKABLE void searchLocal(const QString& query);
    Q_INVOKABLE void searchInChat(qint64 chatId, const QString& query);
    Q_INVOKABLE void searchGlobal(const QString& query);
    Q_INVOKABLE void clearResults();

signals:
    void resultsChanged();
    void globalResultsChanged();

public slots:
    void onEvent(const QString& eventName, const QVariantMap& payload);
    void onResponse(const QString& reqId, bool ok, const QVariantMap& result, const QVariantMap& error);

private:
    IpcClient* m_ipc;
    QVariantList m_localChats;
    QVariantList m_localMessages;
    QVariantList m_globalChats;
    QString m_localReqId;
    bb::cascades::ArrayDataModel* m_resultsModel;

    void rebuildResultsModel();
};

class SettingsController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool darkTheme READ darkTheme NOTIFY themeChanged)
    Q_PROPERTY(QString powerMode READ powerMode NOTIFY powerModeChanged)
    Q_PROPERTY(QString downloadDir READ downloadDir NOTIFY storageChanged)
    Q_PROPERTY(qint64 cacheBytes READ cacheBytes NOTIFY storageChanged)
    Q_PROPERTY(qint64 cacheLimitMb READ cacheLimitMb NOTIFY storageChanged)
    Q_PROPERTY(bool enterSends READ enterSends NOTIFY enterSendsChanged)
    Q_PROPERTY(QVariantList proxies READ proxies NOTIFY proxiesChanged)

public:
    explicit SettingsController(IpcClient* ipc, LocalDbReader* db, KeyboardShortcutFilter* keys, QObject* parent = NULL);

    bool darkTheme() const { return m_darkTheme; }
    QString powerMode() const { return m_powerMode; }
    QString downloadDir() const { return m_downloadDir; }
    qint64 cacheBytes() const { return m_cacheBytes; }
    qint64 cacheLimitMb() const { return m_cacheLimitMb; }
    bool enterSends() const { return m_enterSends; }
    QVariantList proxies() const { return m_proxies; }

    Q_INVOKABLE void loadInitial();
    Q_INVOKABLE void setDarkTheme(bool dark);
    Q_INVOKABLE void setPowerMode(const QString& mode);
    Q_INVOKABLE void setStorageTarget(bool useSdCard, int limitMb);
    Q_INVOKABLE void clearCacheNow(bool includePinned);
    Q_INVOKABLE void setEnterSends(bool enabled);
    Q_INVOKABLE void refreshProxies();
    Q_INVOKABLE void saveProxy(const QString& server, int port, const QString& proxyType,
                               const QString& user, const QString& secret, bool enableNow);
    Q_INVOKABLE void disableProxy();

signals:
    void themeChanged();
    void powerModeChanged();
    void storageChanged();
    void enterSendsChanged();
    void proxiesChanged();
    void cacheCleared(int removedCount);

public slots:
    void onResponse(const QString& reqId, bool ok, const QVariantMap& result, const QVariantMap& error);

private:
    IpcClient* m_ipc;
    LocalDbReader* m_db;
    KeyboardShortcutFilter* m_keys;
    bool m_darkTheme;
    QString m_powerMode;
    QString m_downloadDir;
    qint64 m_cacheBytes;
    qint64 m_cacheLimitMb;
    bool m_enterSends;
    QVariantList m_proxies;
    QString m_statsReqId;
    QString m_proxiesReqId;
    QString m_clearReqId;

    void applyThemeVisualStyle(bool dark);
};

class MediaController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool recording READ isRecording NOTIFY recordingChanged)

public:
    explicit MediaController(IpcClient* ipc, QObject* parent = NULL);

    bool isRecording() const { return m_recording; }

    Q_INVOKABLE void startVoiceRecord(qint64 chatId);
    Q_INVOKABLE void stopAndSendVoice();
    Q_INVOKABLE void cancelVoiceRecord();
    Q_INVOKABLE void sendAttachment(qint64 chatId, const QString& filePath, const QString& caption);
    Q_INVOKABLE void downloadMedia(qint64 chatId, qint64 msgId, qint64 fileId);
    Q_INVOKABLE QVariantMap probeVideoFile(const QString& localPath);
    Q_INVOKABLE void openInSystemPlayer(const QString& localPath);
    Q_INVOKABLE void openUrlInBrowser(const QString& url);

signals:
    void recordingChanged();

private:
    IpcClient* m_ipc;
    bb::multimedia::AudioRecorder* m_recorder;
    bb::system::InvokeManager* m_invoke;
    bool m_recording;
    qint64 m_recordChatId;
    QString m_recordPath;
};

class ActiveFrameController : public QObject {
    Q_OBJECT
    Q_PROPERTY(int totalUnread READ totalUnread NOTIFY summaryChanged)
    Q_PROPERTY(int privateUnread READ privateUnread NOTIFY summaryChanged)
    Q_PROPERTY(int groupUnread READ groupUnread NOTIFY summaryChanged)
    Q_PROPERTY(int channelUnread READ channelUnread NOTIFY summaryChanged)
    Q_PROPERTY(QString lastChatTitle READ lastChatTitle NOTIFY summaryChanged)
    Q_PROPERTY(QString lastPreview READ lastPreview NOTIFY summaryChanged)

public:
    explicit ActiveFrameController(IpcClient* ipc, LocalDbReader* db, QObject* parent = NULL);

    int totalUnread() const { return m_totalUnread; }
    int privateUnread() const { return m_privateUnread; }
    int groupUnread() const { return m_groupUnread; }
    int channelUnread() const { return m_channelUnread; }
    QString lastChatTitle() const { return m_lastChatTitle; }
    QString lastPreview() const { return m_lastPreview; }

    Q_INVOKABLE void refreshSummary();

signals:
    void summaryChanged();

public slots:
    void onEvent(const QString& eventName, const QVariantMap& payload);

private:
    IpcClient* m_ipc;
    LocalDbReader* m_db;
    int m_totalUnread;
    int m_privateUnread;
    int m_groupUnread;
    int m_channelUnread;
    QString m_lastChatTitle;
    QString m_lastPreview;
};

#endif
