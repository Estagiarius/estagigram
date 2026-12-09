import bb.cascades 1.4

Page {
    signal doneRequested()

    titleBar: TitleBar {
        title: "Compartilhar no Estagigram"
        dismissAction: ActionItem {
            title: "Cancelar"
            onTriggered: { doneRequested() }
        }
    }

    Container {
        layout: StackLayout {}
        topPadding: 10
        leftPadding: 12
        rightPadding: 12

        Label {
            text: appUI.sharedFilePath !== "" ? ("Arquivo: " + appUI.sharedFilePath) : ("Texto: " + appUI.sharedText)
            multiline: true
            bottomMargin: 8
        }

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
                var target = chatModel.chatAt(indexPath[0])
                if (target && target.chat_id) {
                    if (appUI.sharedFilePath !== "") {
                        mediaCtrl.sendAttachment(target.chat_id, appUI.sharedFilePath, "")
                    } else {
                        messageModel.openChat(target.chat_id)
                        messageModel.sendText(appUI.sharedText, 0)
                    }
                    doneRequested()
                }
            }
        }
    }
}
