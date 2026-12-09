import bb.cascades 1.4

Page {
    property variant selectedChatId: 0

    onCreationCompleted: {
        keyFilter.currentScreen = "quick_reply"
    }

    titleBar: TitleBar {
        title: "Nova Mensagem (Estagigram)"
        dismissAction: ActionItem {
            title: "Cancelar"
            onTriggered: { appUI.closeCardCancelled() }
        }
    }

    Container {
        layout: StackLayout {}
        leftPadding: 14
        rightPadding: 14
        topPadding: 8
        bottomPadding: 10

        ListView {
            dataModel: chatModel
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            listItemComponents: [
                ListItemComponent {
                    type: "chat"
                    StandardListItem {
                        title: ListItemData.title
                    }
                }
            ]
            onTriggered: {
                var c = chatModel.chatAt(indexPath[0])
                if (c && c.chat_id) {
                    selectedChatId = c.chat_id
                    selectedLabel.text = "Para: " + c.title
                    composeField.requestFocus()
                }
            }
        }

        Label {
            id: selectedLabel
            text: "Selecione um contato acima"
            textStyle.fontWeight: FontWeight.Bold
        }

        Container {
            layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
            topPadding: 6
            TextArea {
                id: composeField
                hintText: "Digite a mensagem..."
                layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                maxHeight: 110
                onFocusedChanged: { keyFilter.textInputFocused = focused }
            }
            Button {
                text: "Enviar"
                preferredWidth: 120
                leftMargin: 8
                enabled: selectedChatId !== 0
                onClicked: { appUI.sendQuickReply(selectedChatId, composeField.text) }
            }
        }
    }
}
