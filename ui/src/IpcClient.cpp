/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "IpcClient.hpp"

#include <bb/data/JsonDataAccess>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QStringList>

#include <fcntl.h>
#include <unistd.h>

IpcClient::IpcClient(const QString& role, QObject* parent)
    : QObject(parent)
    , m_role(role)
    , m_socket(new QTcpSocket(this))
    , m_retryTimer(new QTimer(this))
    , m_authenticated(false)
    , m_startInvoked(false)
    , m_nextId(1)
    , m_engineProcess(NULL)
{
    m_retryTimer->setInterval(600);
    m_retryTimer->setSingleShot(true);

    connect(m_socket, SIGNAL(connected()), this, SLOT(onSocketConnected()));
    connect(m_socket, SIGNAL(disconnected()), this, SLOT(onSocketDisconnected()));
    connect(m_socket, SIGNAL(readyRead()), this, SLOT(onSocketReadyRead()));
    connect(m_socket, SIGNAL(error(QAbstractSocket::SocketError)), this, SLOT(onSocketError()));
    connect(m_retryTimer, SIGNAL(timeout()), this, SLOT(onTryConnect()));
}

IpcClient::~IpcClient()
{
    if (m_socket->state() != QAbstractSocket::UnconnectedState) {
        m_socket->abort();
    }
    if (m_engineProcess && m_engineProcess->state() != QProcess::NotRunning) {
        m_engineProcess->terminate();
        if (!m_engineProcess->waitForFinished(500)) {
            m_engineProcess->kill();
            m_engineProcess->waitForFinished(200);
        }
    }
}

void IpcClient::startConnection()
{
    onTryConnect();
}

void IpcClient::startChildEngine()
{
    if (m_engineProcess && m_engineProcess->state() != QProcess::NotRunning) {
        return;
    }
    if (m_startInvoked && m_engineProcess) {
        return;
    }
    m_startInvoked = true;

    // Impede heranca de FDs internos do Cascades/GPU/Screen pelo processo filho no BB10
    for (int fd = 3; fd < 256; ++fd) {
        int flags = ::fcntl(fd, F_GETFD);
        if (flags >= 0 && !(flags & FD_CLOEXEC)) {
            ::fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
        }
    }

    QString exePath = QCoreApplication::applicationDirPath() + "/estagigramd";
    if (!QFile::exists(exePath)) {
        exePath = "app/native/estagigramd";
    }

    if (!m_engineProcess) {
        m_engineProcess = new QProcess(this);
    }
    QStringList args;
    args << "--child";
    m_engineProcess->start(exePath, args);
}

void IpcClient::onTryConnect()
{
    if (m_socket->state() == QAbstractSocket::ConnectedState ||
        m_socket->state() == QAbstractSocket::ConnectingState) {
        return;
    }

    QString descPath = QDir::homePath() + "/engine.json";
    if (!QFile::exists(descPath)) {
        descPath = QDir::homePath() + "/data/engine.json";
    }
    QFile f(descPath);
    if (!f.open(QIODevice::ReadOnly)) {
        startChildEngine();
        m_retryTimer->start();
        return;
    }

    QByteArray raw = f.readAll();
    f.close();

    bb::data::JsonDataAccess jda;
    QVariant parsed = jda.loadFromBuffer(raw);
    if (jda.hasError() || parsed.type() != QVariant::Map) {
        startChildEngine();
        m_retryTimer->start();
        return;
    }

    QVariantMap m = parsed.toMap();
    int port = m.value("port").toInt();
    m_token = m.value("token").toString();
    QString host = m.value("host", "127.0.0.1").toString();
    if (port <= 0 || m_token.isEmpty()) {
        startChildEngine();
        m_retryTimer->start();
        return;
    }

    m_rxBuffer.clear();
    m_socket->connectToHost(QHostAddress(host), static_cast<quint16>(port));
}

void IpcClient::onSocketConnected()
{
    m_authenticated = false;
    m_helloId = QString("ui-hello-%1").arg(m_nextId++);
    QVariantMap params;
    params["token"] = m_token;
    params["role"] = m_role;

    QVariantMap req;
    req["id"] = m_helloId;
    req["type"] = "command";
    req["method"] = "auth.hello";
    req["params"] = params;
    writeFrame(req);
}

void IpcClient::onSocketDisconnected()
{
    bool was = m_authenticated;
    m_authenticated = false;
    if (was) emit connectedChanged(false);
    m_retryTimer->start();
}

void IpcClient::onSocketError()
{
    if (m_socket->state() != QAbstractSocket::ConnectedState) {
        startChildEngine();
        m_retryTimer->start();
    }
}

void IpcClient::writeFrame(const QVariantMap& obj)
{
    if (m_socket->state() != QAbstractSocket::ConnectedState) return;
    bb::data::JsonDataAccess jda;
    QByteArray json;
    jda.saveToBuffer(QVariant(obj), &json);
    if (json.isEmpty()) return;

    quint32 len = static_cast<quint32>(json.size());
    char hdr[4];
    hdr[0] = static_cast<char>((len >> 24) & 0xFF);
    hdr[1] = static_cast<char>((len >> 16) & 0xFF);
    hdr[2] = static_cast<char>((len >> 8) & 0xFF);
    hdr[3] = static_cast<char>(len & 0xFF);
    m_socket->write(hdr, 4);
    m_socket->write(json);
    m_socket->flush();
}

QString IpcClient::sendCommand(const QString& method, const QVariantMap& params)
{
    QString reqId = QString("ui-%1").arg(m_nextId++);
    if (!m_authenticated) {
        return reqId;
    }
    QVariantMap req;
    req["id"] = reqId;
    req["type"] = "command";
    req["method"] = method;
    req["params"] = params;
    writeFrame(req);
    return reqId;
}

void IpcClient::onSocketReadyRead()
{
    m_rxBuffer.append(m_socket->readAll());
    while (m_rxBuffer.size() >= 4) {
        const unsigned char* h = reinterpret_cast<const unsigned char*>(m_rxBuffer.constData());
        quint32 len = (static_cast<quint32>(h[0]) << 24) |
                      (static_cast<quint32>(h[1]) << 16) |
                      (static_cast<quint32>(h[2]) << 8) |
                      static_cast<quint32>(h[3]);
        if (len == 0 || len > 4U * 1024U * 1024U) {
            m_socket->abort();
            return;
        }
        if (m_rxBuffer.size() < static_cast<int>(4 + len)) {
            return;
        }
        QByteArray payload = m_rxBuffer.mid(4, static_cast<int>(len));
        m_rxBuffer.remove(0, static_cast<int>(4 + len));

        bb::data::JsonDataAccess jda;
        QVariant parsed = jda.loadFromBuffer(payload);
        if (!jda.hasError() && parsed.type() == QVariant::Map) {
            processJsonMessage(parsed.toMap());
        }
    }
}

void IpcClient::processJsonMessage(const QVariantMap& msg)
{
    QString type = msg.value("type").toString();
    if (type == "event") {
        emit eventReceived(msg.value("event").toString(), msg.value("payload").toMap());
        return;
    }
    if (type == "response") {
        QString reqId = msg.value("id").toString();
        bool ok = msg.value("ok").toBool();
        QVariantMap res = msg.value("result").toMap();
        QVariantMap err = msg.value("error").toMap();
        if (reqId == m_helloId) {
            if (ok) {
                m_authenticated = true;
                emit connectedChanged(true);
            } else {
                m_socket->abort();
            }
            return;
        }
        emit responseReceived(reqId, ok, res, err);
    }
}
