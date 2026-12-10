/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "ApplicationUI.hpp"
#include "ChatListModel.hpp"
#include "Controllers.hpp"
#include "IpcClient.hpp"
#include "KeyboardShortcutFilter.hpp"
#include "LocalDbReader.hpp"
#include "MessageListModel.hpp"

#include <bb/cascades/AbstractPane>
#include <bb/cascades/Application>
#include <bb/cascades/Container>
#include <bb/cascades/Label>
#include <bb/cascades/Page>
#include <bb/cascades/QmlDocument>
#include <bb/cascades/SceneCover>
#include <bb/data/JsonDataAccess>
#include <bb/system/ApplicationStartupMode>
#include <bb/system/CardDoneMessage>
#include <bb/system/InvokeManager>

#include <QDeclarativeError>
#include <QDir>
#include <QFile>
#include <QList>
#include <QTextStream>
#include <QUrl>

using namespace bb::cascades;

ApplicationUI::ApplicationUI(Application* app)
    : QObject(app)
    , m_app(app)
    , m_invoke(new bb::system::InvokeManager(this))
    , m_ipc(NULL)
    , m_db(new LocalDbReader(this))
    , m_chatModel(NULL)
    , m_msgModel(NULL)
    , m_auth(NULL)
    , m_search(NULL)
    , m_settings(NULL)
    , m_media(NULL)
    , m_activeFrame(NULL)
    , m_keys(new KeyboardShortcutFilter(this))
    , m_isCard(m_invoke->startupMode() == bb::system::ApplicationStartupMode::InvokeCard)
    , m_cardChatId(0)
{
    m_ipc = new IpcClient(m_isCard ? "hub_card" : "ui", this);
    m_chatModel = new ChatListModel(m_ipc, m_db, this);
    m_msgModel = new MessageListModel(m_ipc, m_db, this);
    m_auth = new AuthController(m_ipc, this);
    m_search = new SearchController(m_ipc, this);
    m_settings = new SettingsController(m_ipc, m_db, m_keys, this);
    m_media = new MediaController(m_ipc, this);
    m_activeFrame = new ActiveFrameController(m_ipc, m_db, this);

    app->installEventFilter(m_keys);

    connect(m_invoke, SIGNAL(invoked(const bb::system::InvokeRequest&)),
            this, SLOT(onInvoked(const bb::system::InvokeRequest&)));
    connect(m_ipc, SIGNAL(connectedChanged(bool)),
            this, SLOT(onIpcConnected(bool)));
    connect(m_ipc, SIGNAL(responseReceived(QString, bool, QVariantMap, QVariantMap)),
            this, SLOT(onIpcResponse(QString, bool, QVariantMap, QVariantMap)));
    connect(app, SIGNAL(thumbnail()),
            this, SLOT(onThumbnail()));

    m_settings->loadInitial();
    m_activeFrame->refreshSummary();

    if (!m_isCard) {
        m_chatModel->loadFromCache();
        loadScene("asset:///main.qml", true);
    }

    m_ipc->startConnection();
}

ApplicationUI::~ApplicationUI()
{
}

void ApplicationUI::loadScene(const QString& qmlAsset, bool installCover)
{
    QmlDocument* qml = QmlDocument::create(qmlAsset).parent(this);
    qml->setContextProperty("appUI", this);
    qml->setContextProperty("ipcClient", m_ipc);
    qml->setContextProperty("chatModel", m_chatModel);
    qml->setContextProperty("messageModel", m_msgModel);
    qml->setContextProperty("authCtrl", m_auth);
    qml->setContextProperty("searchCtrl", m_search);
    qml->setContextProperty("settingsCtrl", m_settings);
    qml->setContextProperty("mediaCtrl", m_media);
    qml->setContextProperty("activeFrameCtrl", m_activeFrame);
    qml->setContextProperty("keyFilter", m_keys);

    AbstractPane* root = qml->createRootObject<AbstractPane>();
    if (!root || qml->hasErrors()) {
        QString errText = "Erro ao carregar " + qmlAsset + ":\n";
        QList<QDeclarativeError> errs = qml->errors();
        for (int i = 0; i < errs.size(); ++i) {
            errText += errs.at(i).toString() + "\n";
        }
        QDir().mkpath(QDir::homePath() + "/logs");
        QFile logFile(QDir::homePath() + "/logs/ui.log");
        if (logFile.open(QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&logFile);
            ts << errText << "\n";
            logFile.close();
        }
        Page* fallback = Page::create();
        Container* box = Container::create().top(24.0f).left(24.0f).right(24.0f);
        Label* lbl = Label::create(errText).multiline(true);
        box->add(lbl);
        fallback->setContent(box);
        m_app->setScene(fallback);
        return;
    }
    m_app->setScene(root);

    if (installCover) {
        QmlDocument* coverQml = QmlDocument::create("asset:///ActiveFrame.qml").parent(this);
        coverQml->setContextProperty("activeFrameCtrl", m_activeFrame);
        SceneCover* cover = coverQml->createRootObject<SceneCover>();
        if (cover) {
            m_app->setCover(cover);
        }
    }
}

qint64 ApplicationUI::extractChatIdFromRequest(const bb::system::InvokeRequest& request)
{
    QByteArray raw = request.data();
    if (!raw.isEmpty()) {
        bb::data::JsonDataAccess jda;
        QVariant v = jda.loadFromBuffer(raw);
        if (!jda.hasError() && v.type() == QVariant::Map) {
            QVariantMap m = v.toMap();
            if (m.contains("chat_id")) return m.value("chat_id").toLongLong();
            QString src = m.value("sourceId").toString();
            if (src.startsWith("estg_chat_")) {
                return src.mid(10).toLongLong();
            }
        }
    }
    QString uri = request.uri().toString();
    int pos = uri.indexOf("estg_chat_");
    if (pos >= 0) {
        return uri.mid(pos + 10).toLongLong();
    }
    int qpos = uri.indexOf("chat_id=");
    if (qpos >= 0) {
        return uri.mid(qpos + 8).toLongLong();
    }
    return 0;
}

void ApplicationUI::onInvoked(const bb::system::InvokeRequest& request)
{
    QString target = request.target();
    QString action = request.action();

    if (target == "com.estagiarius.estagigram.card.reply" || action == "com.estagiarius.estagigram.QUICK_REPLY") {
        m_isCard = true;
        m_cardChatId = extractChatIdFromRequest(request);
        m_cardChatTitle = "Resposta Rapida";
        m_cardMessages.clear();
        if (m_db && m_cardChatId != 0) {
            m_cardMessages = m_db->loadCachedMessages(m_cardChatId, 5);
        }
        emit cardContextChanged();
        emit cardMessagesChanged();
        loadScene("asset:///cards/HubQuickReplyCard.qml", false);
        requestCardPeek(m_cardChatId);
        return;
    }

    if (target == "com.estagiarius.estagigram.card.chat") {
        m_isCard = true;
        m_cardChatId = extractChatIdFromRequest(request);
        m_cardChatTitle = "Conversa";
        m_cardMessages.clear();
        if (m_db && m_cardChatId != 0) {
            m_cardMessages = m_db->loadCachedMessages(m_cardChatId, 20);
        }
        emit cardContextChanged();
        emit cardMessagesChanged();
        loadScene("asset:///cards/HubChatCard.qml", false);
        requestCardPeek(m_cardChatId);
        return;
    }

    if (target == "com.estagiarius.estagigram.card.compose" || action == "bb.action.COMPOSE") {
        m_isCard = true;
        loadScene("asset:///cards/HubComposeCard.qml", false);
        return;
    }

    if (action == "bb.action.SHARE") {
        if (request.mimeType() == "text/plain") {
            m_sharedText = QString::fromUtf8(request.data());
            m_sharedFilePath.clear();
        } else {
            m_sharedFilePath = request.uri().toLocalFile();
            if (m_sharedFilePath.isEmpty()) m_sharedFilePath = request.uri().toString();
            m_sharedText.clear();
        }
        emit shareContextChanged();
        emit shareSheetRequested();
        return;
    }

    qint64 cid = extractChatIdFromRequest(request);
    if (cid != 0) {
        emit openChatRequested(cid);
    }
}

void ApplicationUI::requestCardPeek(qint64 chatId)
{
    if (chatId == 0 || !m_ipc || !m_ipc->isConnected()) return;
    QVariantMap p;
    p["chat_id"] = chatId;
    p["limit"] = 20;
    m_peekReqId = m_ipc->sendCommand("chats.peek", p);
}

void ApplicationUI::onIpcConnected(bool connected)
{
    if (!connected) return;
    if (m_isCard && m_cardChatId != 0) {
        requestCardPeek(m_cardChatId);
    } else {
        m_auth->requestState();
        m_chatModel->refreshFromEngine();
        m_settings->loadInitial();
        m_activeFrame->refreshSummary();
    }
}

void ApplicationUI::onIpcResponse(const QString& reqId, bool ok, const QVariantMap& result, const QVariantMap&)
{
    if (!ok) return;
    if (reqId == m_peekReqId) {
        QVariantMap ch = result.value("chat").toMap();
        if (!ch.isEmpty()) {
            m_cardChatTitle = ch.value("title", m_cardChatTitle).toString();
            emit cardContextChanged();
        }
        m_cardMessages = result.value("messages").toList();
        emit cardMessagesChanged();
    } else if (reqId == m_quickReplyReqId) {
        closeCardSuccess("Sent");
    }
}

void ApplicationUI::sendQuickReply(qint64 chatId, const QString& text)
{
    if (chatId == 0 || text.trimmed().isEmpty() || !m_ipc || !m_ipc->isConnected()) return;
    QVariantMap p;
    p["chat_id"] = chatId;
    p["text"] = text;
    p["mark_read"] = true;
    m_quickReplyReqId = m_ipc->sendCommand("hub.quick_reply", p);
}

void ApplicationUI::closeCardSuccess(const QString& reason)
{
    bb::system::CardDoneMessage msg;
    msg.setDataType("text/plain");
    msg.setData(reason);
    msg.setReason(reason);
    m_invoke->sendCardDone(msg);
}

void ApplicationUI::closeCardCancelled()
{
    bb::system::CardDoneMessage msg;
    msg.setReason("Cancelled");
    m_invoke->sendCardDone(msg);
}

void ApplicationUI::promoteCardToFullApp(qint64 chatId)
{
    bb::system::InvokeRequest req;
    req.setTarget("com.estagiarius.estagigram");
    req.setAction("bb.action.OPEN");
    req.setMimeType("application/vnd.estagiarius.estagigram.chat");
    req.setUri(QUrl(QString("pim:application/vnd.estagiarius.estagigram.chat?chat_id=%1").arg(chatId)));
    m_invoke->invoke(req);
    closeCardSuccess("Promoted");
}

void ApplicationUI::onThumbnail()
{
    m_activeFrame->refreshSummary();
}
