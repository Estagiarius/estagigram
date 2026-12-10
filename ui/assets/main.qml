import bb.cascades 1.4
import QtQuick 1.0

NavigationPane {
    id: rootNav

    property int selectedChatIndex: 0
    property variant activeChatId: 0
    property string activeChatTitle: ""

    function openConversation(chatId, chatTitle) {
        activeChatId = chatId
        activeChatTitle = chatTitle ? chatTitle : ("Chat " + chatId)
        messageModel.openChat(chatId)
        var page = conversationDef.createObject(rootNav)
        page.chatTitle = activeChatTitle
        page.chatId = chatId
        page.searchInChatRequested.connect(rootNav.openSearch)
        rootNav.push(page)
        keyFilter.currentScreen = "conversation"
    }

    function openSearch(targetChatId) {
        searchCtrl.clearResults()
        var page = searchDef.createObject(rootNav)
        page.chatId = targetChatId ? targetChatId : 0
        page.chatSelected.connect(rootNav.openConversation)
        rootNav.push(page)
        keyFilter.currentScreen = "other"
    }

    function openSettings() {
        var page = settingsDef.createObject(rootNav)
        rootNav.push(page)
        keyFilter.currentScreen = "other"
    }

    onTopChanged: {
        if (page === homePage) {
            keyFilter.currentScreen = (authCtrl.state === "ready") ? "chat_list" : "other"
        }
    }

    onCreationCompleted: {
        keyFilter.currentScreen = (authCtrl.state === "ready") ? "chat_list" : "other"
    }

    attachedObjects: [
        Connections {
            target: authCtrl
            onStateChanged: {
                if (authCtrl.state === "ready") {
                    keyFilter.currentScreen = "chat_list"
                    chatModel.refreshFromEngine()
                } else if (authCtrl.state === "closed" ||
                           authCtrl.state === "wait_phone" ||
                           authCtrl.state === "wait_api_credentials") {
                    rootNav.navigateTo(homePage)
                    keyFilter.currentScreen = "other"
                }
            }
        },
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
        },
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
        id: homePage
        Container {
            layout: DockLayout {}
            horizontalAlignment: HorizontalAlignment.Fill
            verticalAlignment: VerticalAlignment.Fill

            LoginPage {
                id: loginView
                visible: authCtrl.state !== "ready"
                horizontalAlignment: HorizontalAlignment.Fill
                verticalAlignment: VerticalAlignment.Fill
                onOpenProxyRequested: {
                    openSettings()
                }
            }

            ChatListPage {
                id: chatListView
                visible: authCtrl.state === "ready"
                horizontalAlignment: HorizontalAlignment.Fill
                verticalAlignment: VerticalAlignment.Fill
                onChatSelected: {
                    openConversation(chatId, chatTitle)
                }
                onSearchRequested: {
                    openSearch(0)
                }
                onSettingsRequested: {
                    openSettings()
                }
            }
        }
    }
}
