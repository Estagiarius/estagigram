import bb.cascades 1.4

Page {
    id: searchPage
    property variant chatId: 0
    signal chatSelected(variant chatId, string chatTitle)

    titleBar: TitleBar {
        title: chatId !== 0 ? "Buscar na Conversa" : "Busca Global e Local"
    }

    Container {
        layout: StackLayout {}
        leftPadding: 14
        rightPadding: 14
        topPadding: 12
        bottomPadding: 12

        Container {
            layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
            TextField {
                id: queryField
                hintText: "Buscar mensagens, @username ou canais..."
                layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                onFocusedChanged: { keyFilter.textInputFocused = focused }
                onTextChanging: {
                    if (searchPage.chatId !== 0) {
                        searchCtrl.searchInChat(searchPage.chatId, text)
                    } else {
                        searchCtrl.searchLocal(text)
                    }
                }
            }
            Button {
                text: "Global"
                preferredWidth: 120
                leftMargin: 8
                onClicked: { searchCtrl.searchGlobal(queryField.text) }
            }
        }

        Label {
            text: "Locais: " + (searchCtrl.localChats.length + searchCtrl.localMessages.length) +
                  " | Globais: " + searchCtrl.globalChats.length
            topMargin: 8
            bottomMargin: 6
            textStyle.fontSize: FontSize.Small
            opacity: 0.75
        }

        ListView {
            id: searchList
            dataModel: searchCtrl.resultsModel
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }

            listItemComponents: [
                ListItemComponent {
                    type: ""
                    StandardListItem {
                        title: ListItemData.title
                        description: ListItemData.subtitle
                        status: ListItemData.badge
                    }
                }
            ]

            onTriggered: {
                var item = searchCtrl.resultsModel.data(indexPath)
                if (item && item.chat_id) {
                    chatSelected(item.chat_id, item.title)
                }
            }
        }
    }
}
