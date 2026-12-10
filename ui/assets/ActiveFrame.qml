import bb.cascades 1.4

SceneCover {
    content: Container {
        layout: StackLayout {}
        background: Color.create("#15202B")
        leftPadding: 18
        rightPadding: 18
        topPadding: 18
        bottomPadding: 18

        Label {
            text: "Estagigram"
            textStyle.fontSize: FontSize.Large
            textStyle.fontWeight: FontWeight.Bold
            textStyle.color: Color.create("#2AABEE")
        }

        Label {
            text: activeFrameCtrl.totalUnread > 0
                  ? (activeFrameCtrl.totalUnread + " nao lida(s)")
                  : "Tudo em dia"
            textStyle.fontSize: FontSize.XXLarge
            textStyle.fontWeight: FontWeight.Bold
            textStyle.color: Color.White
            topMargin: 10
        }

        Label {
            text: "Priv: " + activeFrameCtrl.privateUnread +
                  " | Grp: " + activeFrameCtrl.groupUnread +
                  " | Canais: " + activeFrameCtrl.channelUnread
            textStyle.fontSize: FontSize.XSmall
            textStyle.color: Color.create("#8899A6")
            topMargin: 6
        }

        Label {
            text: activeFrameCtrl.lastChatTitle
            textStyle.fontWeight: FontWeight.Bold
            textStyle.color: Color.White
            topMargin: 18
            multiline: false
        }
        Label {
            text: activeFrameCtrl.lastPreview
            textStyle.color: Color.create("#CFD8DC")
            textStyle.fontSize: FontSize.Small
            autoSize.maxLineCount: 2
            multiline: true
        }
    }
}
