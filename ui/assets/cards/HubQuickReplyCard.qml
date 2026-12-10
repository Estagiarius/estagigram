import bb.cascades 1.4
import QtQuick 1.0

Page {
    id: replyCard

    onCreationCompleted: {
        keyFilter.currentScreen = "quick_reply"
        replyField.requestFocus()
    }

    titleBar: TitleBar {
        title: "Resposta Rapida: " + appUI.cardChatTitle
        dismissAction: ActionItem {
            title: "Cancelar"
            onTriggered: { appUI.closeCardCancelled() }
        }
        acceptAction: ActionItem {
            title: "Enviar"
            onTriggered: {
                appUI.sendQuickReply(appUI.cardChatId, replyField.text)
            }
        }
    }

    Container {
        layout: StackLayout {}
        leftPadding: 14
        rightPadding: 14
        topPadding: 10
        bottomPadding: 12

        Label {
            text: "Ultimas mensagens (" + appUI.cardMessages.length + "):"
            textStyle.fontSize: FontSize.XSmall
            opacity: 0.7
        }

        ScrollView {
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            Container {
                topPadding: 6
                Label {
                    text: appUI.cardMessages.length > 0
                          ? (appUI.cardMessages[appUI.cardMessages.length - 1].sender_name + ": " +
                             appUI.cardMessages[appUI.cardMessages.length - 1].text_plain)
                          : "Digite sua resposta abaixo usando o teclado do Q5."
                    multiline: true
                }
            }
        }

        TextArea {
            id: replyField
            hintText: "Resposta rapida pelo Hub..."
            preferredHeight: 150
            onFocusedChanged: { keyFilter.textInputFocused = focused }
        }

        Container {
            layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
            topPadding: 8
            Button {
                text: "Abrir Chat"
                onClicked: { appUI.promoteCardToFullApp(appUI.cardChatId) }
            }
            Button {
                text: "Enviar Resposta"
                leftMargin: 10
                layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                onClicked: { appUI.sendQuickReply(appUI.cardChatId, replyField.text) }
            }
        }
    }

    attachedObjects: [
        Connections {
            target: keyFilter
            onSendMessageRequested: {
                if (keyFilter.currentScreen === "quick_reply") {
                    appUI.sendQuickReply(appUI.cardChatId, replyField.text)
                }
            }
        }
    ]
}
