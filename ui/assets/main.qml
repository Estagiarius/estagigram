import bb.cascades 1.4

NavigationPane {
    id: rootNav

    property int selectedChatIndex: 0
    property variant activeChatId: 0
    property string activeChatTitle: ""

    function openConversation(chatId, chatTitle) {
        activeChatId = chatId
        activeChatTitle = chatTitle
        messageModel.openChat(chatId)
        var page = conversationDef.createObject(rootNav)
        page.chatTitle = chatTitle
        page.chatId = chatId
        rootNav.push(page)
        keyFilter.currentScreen = "conversation"
    }

    function openSearch() {
        var page = searchDef.createObject(rootNav)
        rootNav.push(page)
        keyFilter.currentScreen = "other"
    }

    function openSettings() {
        var page = settingsDef.createObject(rootNav)
        rootNav.push(page)
        keyFilter.currentScreen = "other"
    }

    onTopChanged: {
        if (page === chatListPage) {
            keyFilter.currentScreen = "chat_list"
        } else if (page === loginPage) {
            keyFilter.currentScreen = "other"
        }
    }

    onCreationCompleted: {
        keyFilter.currentScreen = (authCtrl.state === "ready") ? "chat_list" : "other"
    }

    Connections {
        target: authCtrl
        onStateChanged: {
            if (authCtrl.state === "ready") {
                keyFilter.currentScreen = "chat_list"
                chatModel.refreshFromEngine()
            } else if (authCtrl.state === "closed" || authCtrl.state === "wait_phone") {
                rootNav.popTo(loginPage)
                keyFilter.currentScreen = "other"
            }
        }
    }

    Connections {
        target: appUI
        onOpenChatRequested: {
            var ch = chatModel.findChatById(chatId)
            var title = ch.title ? ch.title : ("Chat " + chatId)
            openConversation(chatId, title)
        }
        onShareSheetRequested: {
            shareSheet.open()
        }
    }

    attachedObjects: [
        ComponentDefinition {
            id: conversationDef
            source: "asset:///ConversationPage.qml"
        },
        ComponentDefinition {
            id: searchDef
            source: "asset:///SearchPage.qml"
        },
        ComponentDefinition {
            id: settingsDef
            source: "asset:///SettingsPage.qml"
        },
        Sheet {
            id: shareSheet
            ShareTargetPage {
                onDoneRequested: {
                    shareSheet.close()
                }
            }
        }
    ]

    Page {
        id: loginPage
        visible: authCtrl.state !== "ready"
        LoginPage {
            onOpenProxyRequested: {
                openSettings()
            }
        }
    }

    Page {
        id: chatListPage
        visible: authCtrl.state === "ready"
        ChatListPage {
            id: chatListView
            onChatSelected: {
                openConversation(chatId, chatTitle)
            }
            onSearchRequested: {
                openSearch()
            }
            onSettingsRequested: {
                openSettings()
            }
        }
    }
}
