import bb.cascades 1.4

Page {
    onCreationCompleted: {
        keyFilter.currentScreen = "quick_reply"
    }

    titleBar: TitleBar {
        title: appUI.cardChatTitle
        dismissAction: ActionItem {
            title: "Voltar ao Hub"
            onTriggered: { appUI.closeCardCancelled() }
        }
        acceptAction: ActionItem {
            title: "Abrir App"
            onTriggered: { appUI.promoteCardToFullApp(appUI.cardChatId) }
        }
    }

    Container {
        layout: StackLayout {}
        leftPadding: 14
        rightPadding: 14
        topPadding: 8
        bottomPadding: 10

        ScrollView {
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            Container {
                Label {
                    text: appUI.cardMessages.length > 0
                          ? (appUI.cardMessages[appUI.cardMessages.length - 1].sender_name + ": " +
                             appUI.cardMessages[appUI.cardMessages.length - 1].text_plain)
                          : "Carregando mensagens do chat..."
                    multiline: true
                }
            }
        }

        Container {
            layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
            topPadding: 8
            TextArea {
                id: inlineReply
                hintText: "Responder direto do Hub..."
                layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                maxHeight: 120
                onFocusedChanged: { keyFilter.textInputFocused = focused }
            }
            Button {
                text: "Enviar"
                preferredWidth: 120
                leftMargin: 8
                onClicked: { appUI.sendQuickReply(appUI.cardChatId, inlineReply.text) }
            }
        }
    }
}
