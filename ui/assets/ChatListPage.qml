import bb.cascades 1.4
import QtQuick 1.0

Container {
    signal chatSelected(variant chatId, string chatTitle)
    signal searchRequested()
    signal settingsRequested()

    property int cursorIndex: 0

    layout: StackLayout {}
    horizontalAlignment: HorizontalAlignment.Fill
    verticalAlignment: VerticalAlignment.Fill

    // Barra superior compacta 720x720
    Container {
        layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
        leftPadding: 14
        rightPadding: 14
        topPadding: 10
        bottomPadding: 8
        background: Color.create("#1E2C3A")
        horizontalAlignment: HorizontalAlignment.Fill

        Label {
            text: "Estagigram"
            textStyle.fontSize: FontSize.Large
            textStyle.fontWeight: FontWeight.Bold
            textStyle.color: Color.White
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            verticalAlignment: VerticalAlignment.Center
        }

        Button {
            text: "Busca [S]"
            preferredWidth: 135
            onClicked: { searchRequested() }
        }
        Button {
            text: "Ajustes"
            preferredWidth: 120
            leftMargin: 8
            onClicked: { settingsRequested() }
        }
    }

    // Abas de Pastas (RF-16)
    ScrollView {
        scrollViewProperties.scrollMode: ScrollMode.Horizontal
        preferredHeight: 56
        Container {
            id: folderBar
            layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
            leftPadding: 10
            rightPadding: 10
            topPadding: 6
            bottomPadding: 6

            Button {
                text: "Todas"
                preferredHeight: 42
                onClicked: { chatModel.activeFolderId = 0 }
            }
            Button {
                text: "Pasta seguinte [P]"
                leftMargin: 8
                preferredHeight: 42
                onClicked: { chatModel.cycleNextFolder() }
            }
        }
    }

    ListView {
        id: chatsList
        dataModel: chatModel
        layoutProperties: StackLayoutProperties { spaceQuota: 1 }

        listItemComponents: [
            ListItemComponent {
                type: "chat"
                Container {
                    id: chatRow
                    layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                    leftPadding: 14
                    rightPadding: 14
                    topPadding: 10
                    bottomPadding: 10
                    preferredWidth: 720

                    contextActions: [
                        ActionSet {
                            title: ListItemData.title
                            ActionItem {
                                title: ListItemData.is_pinned ? "Desafixar" : "Fixar no topo"
                                onTriggered: {
                                    chatRow.ListItem.view.togglePinAction(ListItemData.chat_id, ListItemData.is_pinned)
                                }
                            }
                            ActionItem {
                                title: ListItemData.is_muted ? "Ativar som" : "Silenciar"
                                onTriggered: {
                                    chatRow.ListItem.view.toggleMuteAction(ListItemData.chat_id, ListItemData.is_muted)
                                }
                            }
                            ActionItem {
                                title: "Marcar como lida"
                                onTriggered: {
                                    chatRow.ListItem.view.markReadAction(ListItemData.chat_id)
                                }
                            }
                        }
                    ]

                    Container {
                        layout: StackLayout {}
                        layoutProperties: StackLayoutProperties { spaceQuota: 1 }

                        Container {
                            layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                            Label {
                                text: (ListItemData.is_pinned ? "[PIN] " : "") + ListItemData.title + (ListItemData.is_muted ? " [Mudo]" : "")
                                textStyle.fontWeight: FontWeight.Bold
                                textStyle.fontSize: FontSize.Medium
                                layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                            }
                        }
                        Label {
                            text: ListItemData.last_msg_preview
                            textStyle.fontSize: FontSize.Small
                            opacity: 0.78
                            multiline: false
                        }
                    }

                    Container {
                        verticalAlignment: VerticalAlignment.Center
                        leftMargin: 8
                        visible: ListItemData.unread_count > 0
                        background: ListItemData.is_muted ? Color.create("#6C7A89") : Color.create("#2AABEE")
                        leftPadding: 10
                        rightPadding: 10
                        topPadding: 4
                        bottomPadding: 4
                        Label {
                            text: ListItemData.unread_count
                            textStyle.color: Color.White
                            textStyle.fontWeight: FontWeight.Bold
                            textStyle.fontSize: FontSize.XSmall
                        }
                    }
                }
            }
        ]

        function togglePinAction(chatId, pinned) {
            chatModel.togglePin(chatId, pinned)
        }
        function toggleMuteAction(chatId, muted) {
            chatModel.toggleMute(chatId, muted)
        }
        function markReadAction(chatId) {
            chatModel.markRead(chatId)
        }

        onTriggered: {
            cursorIndex = indexPath[0]
            var item = chatModel.chatAt(cursorIndex)
            if (item && item.chat_id) {
                chatSelected(item.chat_id, item.title)
            }
        }
    }

    attachedObjects: [
        Connections {
            target: keyFilter
            onScrollTopRequested: {
                if (keyFilter.currentScreen === "chat_list") {
                    chatsList.scrollToPosition(ScrollPosition.Beginning, ScrollAnimation.Default)
                }
            }
            onScrollBottomRequested: {
                if (keyFilter.currentScreen === "chat_list") {
                    chatsList.scrollToPosition(ScrollPosition.End, ScrollAnimation.Default)
                }
            }
            onSearchRequested: {
                if (keyFilter.currentScreen === "chat_list") {
                    searchRequested()
                }
            }
            onNextFolderRequested: {
                if (keyFilter.currentScreen === "chat_list") {
                    chatModel.cycleNextFolder()
                }
            }
            onOpenSelectedChatRequested: {
                if (keyFilter.currentScreen === "chat_list") {
                    var item = chatModel.chatAt(cursorIndex)
                    if (item && item.chat_id) {
                        chatSelected(item.chat_id, item.title)
                    }
                }
            }
        }
    ]
}
