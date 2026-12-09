/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef ESTAGIGRAM_UI_IPC_CLIENT_HPP
#define ESTAGIGRAM_UI_IPC_CLIENT_HPP

#include <QByteArray>
#include <QMap>
#include <QObject>
#include <QString>
#include <QTcpSocket>
#include <QTimer>
#include <QVariantMap>

namespace bb { namespace system { class InvokeManager; } }

class IpcClient : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool connected READ isConnected NOTIFY connectedChanged)

public:
    explicit IpcClient(const QString& role = "ui", QObject* parent = NULL);
    virtual ~IpcClient();

    bool isConnected() const { return m_authenticated; }

    Q_INVOKABLE void startConnection();
    Q_INVOKABLE QString sendCommand(const QString& method, const QVariantMap& params = QVariantMap());

signals:
    void connectedChanged(bool connected);
    void eventReceived(const QString& eventName, const QVariantMap& payload);
    void responseReceived(const QString& requestId, bool ok, const QVariantMap& result, const QVariantMap& error);

private slots:
    void onTryConnect();
    void onSocketConnected();
    void onSocketDisconnected();
    void onSocketReadyRead();
    void onSocketError();

private:
    QString m_role;
    QTcpSocket* m_socket;
    QTimer* m_retryTimer;
    QByteArray m_rxBuffer;
    bool m_authenticated;
    bool m_startInvoked;
    int m_nextId;
    QString m_helloId;
    QString m_token;
    bb::system::InvokeManager* m_invoke;

    void writeFrame(const QVariantMap& obj);
    void processJsonMessage(const QVariantMap& msg);
    void invokeHeadlessStart();
};

#endif
