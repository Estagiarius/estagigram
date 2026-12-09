import bb.cascades 1.4

Page {
    id: fwdPage
    property variant fromChatId: 0
    property variant msgId: 0
    signal closeRequested()

    titleBar: TitleBar {
        title: "Encaminhar para..."
        dismissAction: ActionItem {
            title: "Cancelar"
            onTriggered: { closeRequested() }
        }
    }

    Container {
        layout: StackLayout {}
        ListView {
            dataModel: chatModel
            listItemComponents: [
                ListItemComponent {
                    type: "chat"
                    StandardListItem {
                        title: ListItemData.title
                        description: ListItemData.chat_type
                    }
                }
            ]
            onTriggered: {
                var target = chatModel.chatAt(indexPath[0])
                if (target && target.chat_id) {
                    messageModel.forwardMessage(fwdPage.fromChatId, target.chat_id, fwdPage.msgId)
                    closeRequested()
                }
            }
        }
    }
}
