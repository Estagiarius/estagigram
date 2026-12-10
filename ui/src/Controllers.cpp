/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "Controllers.hpp"
#include "IpcClient.hpp"
#include "KeyboardShortcutFilter.hpp"
#include "LocalDbReader.hpp"
#include "estagigram/core/Mp4Probe.hpp"

#include <bb/cascades/Application>
#include <bb/cascades/ArrayDataModel>
#include <bb/cascades/DataModel>
#include <bb/cascades/ThemeSupport>
#include <bb/cascades/VisualStyle>
#include <bb/multimedia/AudioRecorder>
#include <bb/system/InvokeManager>
#include <bb/system/InvokeRequest>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QUrl>

// -------------------- AuthController --------------------

AuthController::AuthController(IpcClient* ipc, QObject* parent)
    : QObject(parent)
    , m_ipc(ipc)
    , m_state("wait_phone")
    , m_busy(false)
    , m_hasApiCredentials(false)
    , m_apiCredentialsEmbedded(false)
    , m_apiId(0)
    , m_useTestDc(false)
{
    connect(m_ipc, SIGNAL(eventReceived(QString, QVariantMap)),
            this, SLOT(onEvent(QString, QVariantMap)));
    connect(m_ipc, SIGNAL(responseReceived(QString, bool, QVariantMap, QVariantMap)),
            this, SLOT(onResponse(QString, bool, QVariantMap, QVariantMap)));
}

void AuthController::requestState()
{
    if (!m_ipc || !m_ipc->isConnected()) return;
    m_lastReqId = m_ipc->sendCommand("auth.get_state");
}

void AuthController::submitApiCredentials(const QString& apiIdText, const QString& apiHash, bool useTestDc)
{
    if (!m_ipc || !m_ipc->isConnected()) {
        m_errorMessage = "Aguarde a conexao com o servico em segundo plano.";
        emit errorMessageChanged();
        return;
    }
    bool okNum = false;
    qint64 parsedId = apiIdText.trimmed().toLongLong(&okNum);
    QString cleanHash = apiHash.trimmed();
    if (!okNum || parsedId <= 0 || cleanHash.length() < 16) {
        m_errorMessage = "Informe um API ID numerico valido e o API Hash de my.telegram.org.";
        emit errorMessageChanged();
        return;
    }

    m_errorMessage.clear();
    emit errorMessageChanged();
    m_busy = true;
    emit busyChanged();

    QVariantMap p;
    p["api_id"] = parsedId;
    p["api_hash"] = cleanHash;
    p["use_test_dc"] = useTestDc;
    m_credsReqId = m_ipc->sendCommand("auth.set_api_credentials", p);
}

void AuthController::resetApiCredentials()
{
    if (!m_ipc || !m_ipc->isConnected()) return;
    m_errorMessage.clear();
    emit errorMessageChanged();
    m_busy = true;
    emit busyChanged();
    m_credsReqId = m_ipc->sendCommand("auth.clear_api_credentials");
}

void AuthController::submitPhone(const QString& phone)
{
    if (!m_ipc || !m_ipc->isConnected()) return;
    m_errorMessage.clear();
    emit errorMessageChanged();
    m_busy = true;
    emit busyChanged();
    QVariantMap p;
    p["phone"] = phone.trimmed();
    m_lastReqId = m_ipc->sendCommand("auth.set_phone", p);
}

void AuthController::submitCode(const QString& code)
{
    if (!m_ipc || !m_ipc->isConnected()) return;
    m_errorMessage.clear();
    emit errorMessageChanged();
    m_busy = true;
    emit busyChanged();
    QVariantMap p;
    p["code"] = code.trimmed();
    m_lastReqId = m_ipc->sendCommand("auth.check_code", p);
}

void AuthController::submitPassword(const QString& password)
{
    if (!m_ipc || !m_ipc->isConnected()) return;
    m_errorMessage.clear();
    emit errorMessageChanged();
    m_busy = true;
    emit busyChanged();
    QVariantMap p;
    p["password"] = password;
    m_lastReqId = m_ipc->sendCommand("auth.check_password", p);
}

void AuthController::logout(bool clearCache)
{
    if (!m_ipc || !m_ipc->isConnected()) return;
    QVariantMap p;
    p["clear_cache"] = clearCache;
    m_lastReqId = m_ipc->sendCommand("auth.logout", p);
}

void AuthController::onEvent(const QString& eventName, const QVariantMap& payload)
{
    if (eventName == "auth.state_changed") {
        m_state = payload.value("state", "wait_phone").toString();
        m_hint = payload.value("hint").toString();
        if (payload.contains("has_api_credentials")) {
            m_hasApiCredentials = payload.value("has_api_credentials").toBool();
            m_apiCredentialsEmbedded = payload.value("api_credentials_embedded").toBool();
            m_apiId = payload.value("api_id").toInt();
            m_useTestDc = payload.value("use_test_dc").toBool();
            emit apiCredentialsChanged();
        }
        m_busy = false;
        emit busyChanged();
        emit stateChanged();
    } else if (eventName == "auth.error") {
        QString msg = payload.value("message", "Erro de autenticacao.").toString();
        int retry = payload.value("retry_after_sec").toInt();
        if (retry > 0) {
            m_errorMessage = QString("%1 (aguarde %2s)").arg(msg).arg(retry);
        } else {
            m_errorMessage = msg;
        }
        m_busy = false;
        emit busyChanged();
        emit errorMessageChanged();
    } else if (eventName == "network.state_changed" && payload.value("state").toString() == "flood_wait") {
        m_errorMessage = QString("Aguarde %1s (FloodWait)").arg(payload.value("retry_after_sec").toInt());
        m_busy = false;
        emit busyChanged();
        emit errorMessageChanged();
    }
}

void AuthController::onResponse(const QString& reqId, bool ok, const QVariantMap& result, const QVariantMap& error)
{
    if (reqId == m_credsReqId) {
        m_busy = false;
        emit busyChanged();
        if (!ok) {
            m_errorMessage = error.value("message", "Falha nas credenciais da API.").toString();
            emit errorMessageChanged();
            return;
        }
        if (result.value("cleared").toBool()) {
            m_hasApiCredentials = false;
            m_apiId = 0;
            m_useTestDc = false;
            m_state = "wait_api_credentials";
            emit apiCredentialsChanged();
            emit stateChanged();
        } else {
            m_hasApiCredentials = true;
            m_apiId = result.value("api_id").toInt();
            m_useTestDc = result.value("use_test_dc").toBool();
            if (result.contains("state")) {
                m_state = result.value("state").toString();
            }
            emit apiCredentialsChanged();
            emit stateChanged();
        }
        return;
    }

    if (reqId != m_lastReqId) return;
    m_busy = false;
    emit busyChanged();
    if (!ok) {
        m_errorMessage = error.value("message", "Erro de autenticacao.").toString();
        emit errorMessageChanged();
        return;
    }
    if (result.contains("has_api_credentials")) {
        m_hasApiCredentials = result.value("has_api_credentials").toBool();
        m_apiCredentialsEmbedded = result.value("api_credentials_embedded").toBool();
        m_apiId = result.value("api_id").toInt();
        m_useTestDc = result.value("use_test_dc").toBool();
        emit apiCredentialsChanged();
    }
    if (result.contains("state")) {
        m_state = result.value("state").toString();
        m_hint = result.value("hint").toString();
        emit stateChanged();
    }
}

// -------------------- SearchController --------------------

SearchController::SearchController(IpcClient* ipc, QObject* parent)
    : QObject(parent)
    , m_ipc(ipc)
    , m_resultsModel(new bb::cascades::ArrayDataModel(this))
{
    connect(m_ipc, SIGNAL(eventReceived(QString, QVariantMap)),
            this, SLOT(onEvent(QString, QVariantMap)));
    connect(m_ipc, SIGNAL(responseReceived(QString, bool, QVariantMap, QVariantMap)),
            this, SLOT(onResponse(QString, bool, QVariantMap, QVariantMap)));
}

bb::cascades::DataModel* SearchController::resultsModel() const
{
    return m_resultsModel;
}

void SearchController::searchLocal(const QString& query)
{
    if (!m_ipc || !m_ipc->isConnected()) return;
    QVariantMap p;
    p["query"] = query;
    p["limit"] = 40;
    m_localReqId = m_ipc->sendCommand("search.local", p);
}

void SearchController::searchInChat(qint64 chatId, const QString& query)
{
    if (!m_ipc || !m_ipc->isConnected()) return;
    QVariantMap p;
    p["chat_id"] = chatId;
    p["query"] = query;
    p["limit"] = 40;
    m_localReqId = m_ipc->sendCommand("search.in_chat", p);
}

void SearchController::searchGlobal(const QString& query)
{
    if (!m_ipc || !m_ipc->isConnected()) return;
    QVariantMap p;
    p["query"] = query;
    m_ipc->sendCommand("search.global", p);
}

void SearchController::clearResults()
{
    m_localChats.clear();
    m_localMessages.clear();
    m_globalChats.clear();
    m_resultsModel->clear();
    emit resultsChanged();
    emit globalResultsChanged();
}

void SearchController::rebuildResultsModel()
{
    m_resultsModel->clear();
    QVariantList rows;

    for (int i = 0; i < m_localChats.size(); ++i) {
        QVariantMap c = m_localChats.at(i).toMap();
        QVariantMap row;
        row["chat_id"] = c.value("chat_id");
        row["msg_id"] = static_cast<qint64>(0);
        row["title"] = c.value("title").toString();
        QString uname = c.value("username").toString();
        row["subtitle"] = uname.isEmpty() ? c.value("last_msg_preview").toString() : ("@" + uname);
        row["badge"] = "Chat local";
        rows.append(row);
    }
    for (int i = 0; i < m_globalChats.size(); ++i) {
        QVariantMap c = m_globalChats.at(i).toMap();
        QVariantMap row;
        row["chat_id"] = c.value("chat_id");
        row["msg_id"] = static_cast<qint64>(0);
        row["title"] = c.value("title").toString();
        QString uname = c.value("username").toString();
        row["subtitle"] = uname.isEmpty() ? c.value("chat_type").toString() : ("@" + uname);
        row["badge"] = "Global";
        rows.append(row);
    }
    for (int i = 0; i < m_localMessages.size(); ++i) {
        QVariantMap m = m_localMessages.at(i).toMap();
        QVariantMap row;
        row["chat_id"] = m.value("chat_id");
        row["msg_id"] = m.value("msg_id");
        QString sender = m.value("sender_name").toString();
        row["title"] = sender.isEmpty() ? QString("Mensagem #%1").arg(m.value("msg_id").toLongLong()) : sender;
        row["subtitle"] = m.value("text_plain").toString();
        row["badge"] = "Mensagem";
        rows.append(row);
    }

    if (!rows.isEmpty()) {
        m_resultsModel->append(rows);
    }
}

void SearchController::onEvent(const QString& eventName, const QVariantMap& payload)
{
    if (eventName == "search.global_results") {
        m_globalChats = payload.value("items").toList();
        rebuildResultsModel();
        emit globalResultsChanged();
    }
}

void SearchController::onResponse(const QString& reqId, bool ok, const QVariantMap& result, const QVariantMap&)
{
    if (!ok || reqId != m_localReqId) return;
    m_localChats = result.value("chats").toList();
    m_localMessages = result.value("messages").toList();
    rebuildResultsModel();
    emit resultsChanged();
}

// -------------------- SettingsController --------------------

SettingsController::SettingsController(IpcClient* ipc, LocalDbReader* db, KeyboardShortcutFilter* keys, QObject* parent)
    : QObject(parent)
    , m_ipc(ipc)
    , m_db(db)
    , m_keys(keys)
    , m_darkTheme(true)
    , m_powerMode("realtime")
    , m_downloadDir("/accounts/1000/shared/downloads/Estagigram")
    , m_cacheBytes(0)
    , m_cacheLimitMb(256)
    , m_enterSends(true)
{
    connect(m_ipc, SIGNAL(responseReceived(QString, bool, QVariantMap, QVariantMap)),
            this, SLOT(onResponse(QString, bool, QVariantMap, QVariantMap)));
}

void SettingsController::loadInitial()
{
    if (m_db) {
        m_darkTheme = (m_db->getSetting("theme_mode", "dark") != "bright");
        m_powerMode = m_db->getSetting("power_mode", "realtime");
        m_downloadDir = m_db->getSetting("download_base_dir", m_downloadDir);
        m_cacheLimitMb = m_db->getSetting("cache_limit_mb", "256").toLongLong();
        m_enterSends = (m_db->getSetting("enter_sends", "1") == "1");
    }
    applyThemeVisualStyle(m_darkTheme);
    if (m_keys) m_keys->setEnterSends(m_enterSends);

    emit themeChanged();
    emit powerModeChanged();
    emit storageChanged();
    emit enterSendsChanged();

    if (m_ipc && m_ipc->isConnected()) {
        m_statsReqId = m_ipc->sendCommand("storage.stats");
        refreshProxies();
    }
}

void SettingsController::applyThemeVisualStyle(bool dark)
{
    bb::cascades::Application* app = bb::cascades::Application::instance();
    if (app && app->themeSupport()) {
        app->themeSupport()->setVisualStyle(
            dark ? bb::cascades::VisualStyle::Dark : bb::cascades::VisualStyle::Bright);
    }
}

void SettingsController::setDarkTheme(bool dark)
{
    m_darkTheme = dark;
    applyThemeVisualStyle(dark);
    emit themeChanged();
}

void SettingsController::setPowerMode(const QString& mode)
{
    m_powerMode = mode;
    emit powerModeChanged();
    if (m_ipc && m_ipc->isConnected()) {
        QVariantMap p;
        p["mode"] = mode;
        m_ipc->sendCommand("settings.set_power_mode", p);
    }
}

void SettingsController::setStorageTarget(bool useSdCard, int limitMb)
{
    m_downloadDir = useSdCard
        ? "/accounts/1000/removable/sdcard/Estagigram"
        : "/accounts/1000/shared/downloads/Estagigram";
    m_cacheLimitMb = limitMb;
    emit storageChanged();

    if (m_ipc && m_ipc->isConnected()) {
        QVariantMap p;
        p["dir"] = m_downloadDir;
        p["cache_limit_mb"] = limitMb;
        m_ipc->sendCommand("storage.set_dir", p);
        m_statsReqId = m_ipc->sendCommand("storage.stats");
    }
}

void SettingsController::clearCacheNow(bool includePinned)
{
    if (!m_ipc || !m_ipc->isConnected()) return;
    QVariantMap p;
    p["include_pinned"] = includePinned;
    m_clearReqId = m_ipc->sendCommand("storage.clear_cache", p);
}

void SettingsController::setEnterSends(bool enabled)
{
    m_enterSends = enabled;
    if (m_keys) m_keys->setEnterSends(enabled);
    emit enterSendsChanged();
}

void SettingsController::refreshProxies()
{
    if (!m_ipc || !m_ipc->isConnected()) return;
    m_proxiesReqId = m_ipc->sendCommand("proxy.list");
}

void SettingsController::saveProxy(const QString& server, int port, const QString& proxyType,
                                   const QString& user, const QString& secret, bool enableNow)
{
    if (!m_ipc || !m_ipc->isConnected()) return;
    QVariantMap p;
    p["proxy_id"] = 1;
    p["server"] = server.trimmed();
    p["port"] = port;
    p["proxy_type"] = proxyType;
    p["username"] = user;
    p["secret_or_password"] = secret;
    p["is_enabled"] = enableNow;
    m_ipc->sendCommand("proxy.upsert", p);
    refreshProxies();
}

void SettingsController::disableProxy()
{
    if (!m_ipc || !m_ipc->isConnected()) return;
    QVariantMap p;
    p["proxy_id"] = 0;
    m_ipc->sendCommand("proxy.enable", p);
    refreshProxies();
}

void SettingsController::onResponse(const QString& reqId, bool ok, const QVariantMap& result, const QVariantMap&)
{
    if (!ok) return;
    if (reqId == m_statsReqId) {
        m_cacheBytes = result.value("total_bytes").toLongLong();
        m_downloadDir = result.value("download_base_dir", m_downloadDir).toString();
        emit storageChanged();
    } else if (reqId == m_proxiesReqId) {
        m_proxies = result.value("proxies").toList();
        emit proxiesChanged();
    } else if (reqId == m_clearReqId) {
        emit cacheCleared(result.value("removed").toInt());
        m_statsReqId = m_ipc->sendCommand("storage.stats");
    }
}

// -------------------- MediaController --------------------

MediaController::MediaController(IpcClient* ipc, QObject* parent)
    : QObject(parent)
    , m_ipc(ipc)
    , m_recorder(new bb::multimedia::AudioRecorder(this))
    , m_invoke(new bb::system::InvokeManager(this))
    , m_recording(false)
    , m_recordChatId(0)
{
}

void MediaController::startVoiceRecord(qint64 chatId)
{
    if (m_recording) return;
    m_recordChatId = chatId;
    m_recordPath = QDir::homePath() + QString("/voice_%1.wav").arg(QDateTime::currentMSecsSinceEpoch());
    m_recorder->setOutputUrl(QUrl::fromLocalFile(m_recordPath));
    if (m_recorder->record() == bb::multimedia::MediaError::None) {
        m_recording = true;
        emit recordingChanged();
    }
}

void MediaController::stopAndSendVoice()
{
    if (!m_recording) return;
    m_recorder->reset();
    m_recording = false;
    emit recordingChanged();

    if (m_ipc && m_ipc->isConnected() && QFile::exists(m_recordPath)) {
        QVariantMap p;
        p["chat_id"] = m_recordChatId;
        p["wav_path"] = m_recordPath;
        p["text"] = "";
        m_ipc->sendCommand("voice.send_wav", p);
    }
}

void MediaController::cancelVoiceRecord()
{
    if (!m_recording) return;
    m_recorder->reset();
    m_recording = false;
    emit recordingChanged();
    if (!m_recordPath.isEmpty()) QFile::remove(m_recordPath);
}

void MediaController::sendAttachment(qint64 chatId, const QString& filePath, const QString& caption)
{
    if (!m_ipc || !m_ipc->isConnected() || filePath.isEmpty()) return;
    QString cleanPath = filePath;
    if (cleanPath.startsWith("file://")) {
        cleanPath = cleanPath.mid(7);
    }
    QVariantMap p;
    p["chat_id"] = chatId;
    p["text"] = caption.trimmed();
    p["media_local_path"] = cleanPath;
    m_ipc->sendCommand("messages.send", p);
}

void MediaController::downloadMedia(qint64 chatId, qint64 msgId, qint64 fileId)
{
    if (!m_ipc || !m_ipc->isConnected() || fileId <= 0) return;
    QVariantMap p;
    p["chat_id"] = chatId;
    p["msg_id"] = msgId;
    p["file_id"] = fileId;
    p["priority"] = 24;
    m_ipc->sendCommand("media.download", p);
}

QVariantMap MediaController::probeVideoFile(const QString& localPath)
{
    estagigram::core::Mp4ProbeResult res = estagigram::core::Mp4Probe::probeFile(localPath.toUtf8().constData());
    QVariantMap out;
    out["valid"] = res.valid;
    out["is_fragmented"] = res.is_fragmented;
    out["seek_supported"] = res.seek_supported;
    out["duration_ms"] = static_cast<qint64>(res.duration_ms);
    return out;
}

void MediaController::openInSystemPlayer(const QString& localPath)
{
    bb::system::InvokeRequest req;
    req.setAction("bb.action.OPEN");
    req.setUri(QUrl::fromLocalFile(localPath));
    m_invoke->invoke(req);
}

void MediaController::openUrlInBrowser(const QString& url)
{
    bb::system::InvokeRequest req;
    req.setTarget("sys.browser");
    req.setAction("bb.action.OPEN");
    req.setUri(QUrl(url));
    m_invoke->invoke(req);
}

// -------------------- ActiveFrameController --------------------

ActiveFrameController::ActiveFrameController(IpcClient* ipc, LocalDbReader* db, QObject* parent)
    : QObject(parent)
    , m_ipc(ipc)
    , m_db(db)
    , m_totalUnread(0)
    , m_privateUnread(0)
    , m_groupUnread(0)
    , m_channelUnread(0)
    , m_lastChatTitle("Estagigram")
    , m_lastPreview("Nenhuma mensagem nova")
{
    connect(m_ipc, SIGNAL(eventReceived(QString, QVariantMap)),
            this, SLOT(onEvent(QString, QVariantMap)));
}

void ActiveFrameController::refreshSummary()
{
    if (!m_db) return;
    QVariantMap s = m_db->computeActiveFrameSummary();
    m_totalUnread = s.value("total_unread").toInt();
    m_privateUnread = s.value("private_unread").toInt();
    m_groupUnread = s.value("group_unread").toInt();
    m_channelUnread = s.value("channel_unread").toInt();
    m_lastChatTitle = s.value("last_chat_title").toString();
    m_lastPreview = s.value("last_preview").toString();
    emit summaryChanged();
}

void ActiveFrameController::onEvent(const QString& eventName, const QVariantMap&)
{
    if (eventName == "chat.updated" || eventName == "message.added" || eventName == "auth.state_changed") {
        refreshSummary();
    }
}
