import bb.cascades 1.4
import bb.cascades.pickers 1.0
import QtQuick 1.0

Page {
    id: convPage
    property variant chatId: 0
    property string chatTitle: "Conversa"
    property variant selectedMsg: ({})
    property variant replyToMsgId: 0
    property string replyBannerText: ""
    property variant editingMsgId: 0
    property string viewerImagePath: ""
    property string viewerVideoPath: ""

    signal searchInChatRequested(variant chatId)

    function submitComposer() {
        var txt = composerField.text
        if (!txt || txt.trim() === "") return
        if (editingMsgId > 0) {
            messageModel.editMessage(editingMsgId, txt)
            editingMsgId = 0
            replyBannerText = ""
        } else {
            messageModel.sendText(txt, replyToMsgId)
            replyToMsgId = 0
            replyBannerText = ""
        }
        composerField.text = ""
    }

    function openSelectedMedia(item) {
        if (!item) return
        if (item.media_local_path && item.media_local_path !== "") {
            if (item.content_type === "photo") {
                viewerImagePath = item.media_local_path
                imageSheet.open()
            } else if (item.content_type === "video") {
                viewerVideoPath = item.media_local_path
                videoSheet.open()
            } else if (item.content_type === "voice" || item.content_type === "document") {
                mediaCtrl.openInSystemPlayer(item.media_local_path)
            }
        } else if (item.media_file_id && item.media_file_id > 0) {
            mediaCtrl.downloadMedia(convPage.chatId, item.msg_id, item.media_file_id)
        }
    }

    titleBar: TitleBar {
        title: chatTitle
        acceptAction: ActionItem {
            title: "Busca"
            onTriggered: {
                searchInChatRequested(convPage.chatId)
            }
        }
    }

    attachedObjects: [
        FilePicker {
            id: attachmentPicker
            type: FileType.Other
            title: "Selecionar Arquivo"
            directories: ["/accounts/1000/shared", "/accounts/1000/removable/sdcard"]
            onFileSelected: {
                if (selectedFiles.length > 0) {
                    mediaCtrl.sendAttachment(convPage.chatId, selectedFiles[0], "")
                }
            }
        },
        Sheet {
            id: imageSheet
            ImageViewerSheet {
                imagePath: convPage.viewerImagePath
                onCloseRequested: { imageSheet.close() }
            }
        },
        Sheet {
            id: videoSheet
            VideoViewerSheet {
                videoPath: convPage.viewerVideoPath
                onCloseRequested: { videoSheet.close() }
            }
        },
        Sheet {
            id: forwardSheet
            ForwardPickerSheet {
                fromChatId: convPage.chatId
                msgId: convPage.selectedMsg.msg_id ? convPage.selectedMsg.msg_id : 0
                onCloseRequested: { forwardSheet.close() }
            }
        },
        Connections {
            target: messageModel
            onMessageAppended: {
                msgList.scrollToPosition(ScrollPosition.End, ScrollAnimation.Default)
            }
        },
        Connections {
            target: keyFilter
            onScrollTopRequested: {
                if (keyFilter.currentScreen === "conversation") {
                    messageModel.loadOlder()
                    msgList.scrollToPosition(ScrollPosition.Beginning, ScrollAnimation.Default)
                }
            }
            onScrollBottomRequested: {
                if (keyFilter.currentScreen === "conversation") {
                    msgList.scrollToPosition(ScrollPosition.End, ScrollAnimation.Default)
                }
            }
            onReplyRequested: {
                if (keyFilter.currentScreen === "conversation" && selectedMsg && selectedMsg.msg_id) {
                    msgList.triggerReply(selectedMsg)
                }
            }
            onEditRequested: {
                if (keyFilter.currentScreen === "conversation" && selectedMsg && selectedMsg.msg_id) {
                    msgList.triggerEdit(selectedMsg)
                }
            }
            onForwardRequested: {
                if (keyFilter.currentScreen === "conversation" && selectedMsg && selectedMsg.msg_id) {
                    msgList.triggerForward(selectedMsg)
                }
            }
            onDeleteRequested: {
                if (keyFilter.currentScreen === "conversation" && selectedMsg && selectedMsg.msg_id) {
                    msgList.triggerDelete(selectedMsg, false)
                }
            }
            onSendMessageRequested: {
                if (keyFilter.currentScreen === "conversation") {
                    submitComposer()
                }
            }
            onCancelOrBlurRequested: {
                if (keyFilter.currentScreen === "conversation") {
                    replyToMsgId = 0
                    editingMsgId = 0
                    replyBannerText = ""
                    composerField.loseFocus()
                }
            }
        }
    ]

    Container {
        layout: StackLayout {}
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill

        Button {
            text: messageModel.loadingOlder ? "Carregando historico..." : "Carregar mensagens anteriores"
            horizontalAlignment: HorizontalAlignment.Fill
            preferredHeight: 44
            onClicked: { messageModel.loadOlder() }
        }

        ListView {
            id: msgList
            dataModel: messageModel
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }

            listItemComponents: [
                ListItemComponent {
                    type: "message"
                    Container {
                        id: rowRoot
                        preferredWidth: 720
                        leftPadding: ListItemData.is_outgoing ? 84 : 12
                        rightPadding: ListItemData.is_outgoing ? 12 : 84
                        topPadding: 4
                        bottomPadding: 4

                        contextActions: [
                            ActionSet {
                                title: "Mensagem"
                                ActionItem {
                                    title: "Responder [R]"
                                    onTriggered: { rowRoot.ListItem.view.triggerReply(ListItemData) }
                                }
                                ActionItem {
                                    title: "Encaminhar [F]"
                                    onTriggered: { rowRoot.ListItem.view.triggerForward(ListItemData) }
                                }
                                ActionItem {
                                    title: "Editar [E]"
                                    enabled: ListItemData.is_outgoing
                                    onTriggered: { rowRoot.ListItem.view.triggerEdit(ListItemData) }
                                }
                                ActionItem {
                                    title: "Apagar (para todos)"
                                    onTriggered: { rowRoot.ListItem.view.triggerDelete(ListItemData, true) }
                                }
                            }
                        ]

                        Container {
                            layout: StackLayout {}
                            horizontalAlignment: ListItemData.is_outgoing ? HorizontalAlignment.Right : HorizontalAlignment.Left
                            background: ListItemData.is_outgoing ? Color.create("#1E5F8A") : Color.create("#242F3D")
                            leftPadding: 12
                            rightPadding: 12
                            topPadding: 8
                            bottomPadding: 8

                            Label {
                                visible: !ListItemData.is_outgoing && ListItemData.sender_name !== ""
                                text: ListItemData.sender_name
                                textStyle.fontWeight: FontWeight.Bold
                                textStyle.fontSize: FontSize.XSmall
                                textStyle.color: Color.create("#64B5F6")
                            }

                            Label {
                                visible: ListItemData.forward_from_name !== ""
                                text: "Encaminhada de " + ListItemData.forward_from_name
                                textStyle.fontStyle: FontStyle.Italic
                                textStyle.fontSize: FontSize.XSmall
                                textStyle.color: Color.create("#90CAF9")
                            }

                            Label {
                                visible: ListItemData.reply_to_msg_id > 0
                                text: "| Resposta #" + ListItemData.reply_to_msg_id + " " + ListItemData.reply_preview_text
                                textStyle.fontSize: FontSize.XSmall
                                opacity: 0.85
                                multiline: true
                            }

                            ImageView {
                                visible: (ListItemData.content_type === "sticker" || ListItemData.content_type === "photo") &&
                                         ((ListItemData.media_thumb_path && ListItemData.media_thumb_path !== "") ||
                                          (ListItemData.media_local_path && ListItemData.media_local_path !== ""))
                                imageSource: {
                                    var p = (ListItemData.media_thumb_path && ListItemData.media_thumb_path !== "")
                                        ? ListItemData.media_thumb_path
                                        : ListItemData.media_local_path
                                    return p ? ("file://" + p) : ""
                                }
                                scalingMethod: ScalingMethod.AspectFit
                                maxWidth: ListItemData.content_type === "sticker" ? 200 : 480
                                maxHeight: ListItemData.content_type === "sticker" ? 200 : 320
                            }

                            Label {
                                visible: ListItemData.content_type === "photo" && (!ListItemData.media_local_path || ListItemData.media_local_path === "")
                                text: "[Foto - toque para baixar em alta resolucao]"
                                textStyle.fontSize: FontSize.XSmall
                                textStyle.color: Color.create("#90CAF9")
                            }

                            Label {
                                visible: ListItemData.content_type === "voice"
                                text: (ListItemData.media_local_path && ListItemData.media_local_path !== "")
                                    ? ("[Mensagem de voz - " + ListItemData.media_duration_sec + "s (toque para ouvir)]")
                                    : ("[Mensagem de voz - " + ListItemData.media_duration_sec + "s (toque para baixar)]")
                                textStyle.fontWeight: FontWeight.Bold
                                textStyle.color: Color.White
                                multiline: true
                            }

                            Label {
                                visible: ListItemData.content_type === "video"
                                text: (ListItemData.media_local_path && ListItemData.media_local_path !== "")
                                    ? "[Video MP4/H.264 - toque para reproduzir]"
                                    : "[Video - toque para baixar]"
                                textStyle.fontWeight: FontWeight.Bold
                                textStyle.color: Color.create("#81D4FA")
                                multiline: true
                            }

                            Label {
                                visible: ListItemData.content_type === "document"
                                text: (ListItemData.media_local_path && ListItemData.media_local_path !== "")
                                    ? ("[Documento: " + (ListItemData.media_file_name ? ListItemData.media_file_name : "arquivo") + " (abrir)]")
                                    : ("[Documento: " + (ListItemData.media_file_name ? ListItemData.media_file_name : "arquivo") + " (toque para baixar)]")
                                textStyle.fontWeight: FontWeight.Bold
                                textStyle.color: Color.create("#A5D6A7")
                                multiline: true
                            }

                            Label {
                                visible: ListItemData.text_plain !== ""
                                text: ListItemData.html ? ListItemData.html : ListItemData.text_plain
                                textFormat: TextFormat.Html
                                multiline: true
                                textStyle.color: Color.White
                                activeTextHandler: ActiveTextHandler {
                                    onTriggered: {
                                        mediaCtrl.openUrlInBrowser(event.href.toString())
                                    }
                                }
                            }

                            Label {
                                visible: ListItemData.web_preview_url !== ""
                                text: ListItemData.web_preview_title + " — " + ListItemData.web_preview_url
                                textStyle.fontSize: FontSize.XSmall
                                textStyle.color: Color.create("#B0BEC5")
                                multiline: true
                            }

                            Label {
                                text: (ListItemData.is_edited ? "editada " : "") +
                                      (ListItemData.is_outgoing
                                          ? (ListItemData.send_state === "read" ? "vv" : (ListItemData.send_state === "sent" ? "v" : "..."))
                                          : "")
                                horizontalAlignment: HorizontalAlignment.Right
                                textStyle.fontSize: FontSize.XXSmall
                                opacity: 0.75
                                textStyle.color: Color.White
                            }
                        }
                    }
                }
            ]

            function triggerReply(item) {
                selectedMsg = item
                replyToMsgId = item.msg_id
                editingMsgId = 0
                replyBannerText = "Respondendo a " + item.sender_name + ": " + item.text_plain
                composerField.requestFocus()
            }

            function triggerEdit(item) {
                if (!item.is_outgoing) return
                selectedMsg = item
                editingMsgId = item.msg_id
                replyToMsgId = 0
                replyBannerText = "Editando mensagem"
                composerField.text = item.text_plain
                composerField.requestFocus()
            }

            function triggerForward(item) {
                selectedMsg = item
                forwardSheet.open()
            }

            function triggerDelete(item, everyone) {
                messageModel.deleteMessage(item.msg_id, everyone)
            }

            onTriggered: {
                var item = messageModel.messageAt(indexPath[0])
                selectedMsg = item
                openSelectedMedia(item)
            }
        }

        // Banner de Reply / Edicao
        Container {
            visible: replyBannerText !== ""
            layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
            background: Color.create("#18222D")
            leftPadding: 12
            rightPadding: 12
            topPadding: 6
            bottomPadding: 6
            horizontalAlignment: HorizontalAlignment.Fill

            Label {
                text: replyBannerText
                layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                multiline: false
                textStyle.color: Color.White
            }
            Button {
                text: "X"
                preferredWidth: 64
                onClicked: {
                    replyToMsgId = 0
                    editingMsgId = 0
                    replyBannerText = ""
                }
            }
        }

        // Barra do Compositor
        Container {
            layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
            leftPadding: 8
            rightPadding: 8
            topPadding: 6
            bottomPadding: 6
            background: Color.create("#17212B")
            horizontalAlignment: HorizontalAlignment.Fill

            Button {
                text: "+"
                preferredWidth: 64
                onClicked: { attachmentPicker.open() }
            }

            TextArea {
                id: composerField
                hintText: "Mensagem..."
                layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                minHeight: 44
                maxHeight: 130
                onFocusedChanged: {
                    keyFilter.textInputFocused = focused
                }
            }

            Button {
                text: mediaCtrl.recording ? "Enviar Voz" : "Voz"
                preferredWidth: 100
                onClicked: {
                    if (mediaCtrl.recording) {
                        mediaCtrl.stopAndSendVoice()
                    } else {
                        mediaCtrl.startVoiceRecord(convPage.chatId)
                    }
                }
            }

            Button {
                text: "Enviar"
                preferredWidth: 110
                onClicked: { submitComposer() }
            }
        }
    }
}
