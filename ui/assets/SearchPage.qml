import bb.cascades 1.4

Page {
    id: searchPage
    property variant chatId: 0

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
            text: "Resultados Locais (FTS4): " + searchCtrl.localMessages.length +
                  " msgs | Globais: " + searchCtrl.globalChats.length
            topMargin: 10
            textStyle.fontSize: FontSize.Small
            opacity: 0.75
        }

        ScrollView {
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            Container {
                id: resultsBox
                topPadding: 8
                Label {
                    text: "Use a barra acima para localizar chats locais, historico offline ou canais publicos."
                    multiline: true
                }
            }
        }
    }
}
