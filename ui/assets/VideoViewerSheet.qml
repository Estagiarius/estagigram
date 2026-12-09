import bb.cascades 1.4
import bb.multimedia 1.4

Page {
    id: videoPage
    property string videoPath: ""
    property bool seekSupported: true
    property int probedDurationMs: 0
    signal closeRequested()

    onVideoPathChanged: {
        if (videoPath !== "") {
            var info = mediaCtrl.probeVideoFile(videoPath)
            seekSupported = info.seek_supported
            probedDurationMs = info.duration_ms
            player.sourceUrl = "file://" + videoPath
            player.play()
        }
    }

    titleBar: TitleBar {
        title: "Video"
        dismissAction: ActionItem {
            title: "Fechar"
            onTriggered: {
                player.stop()
                closeRequested()
            }
        }
        acceptAction: ActionItem {
            title: "Abrir no Player"
            onTriggered: {
                player.stop()
                mediaCtrl.openInSystemPlayer(videoPath)
            }
        }
    }

    attachedObjects: [
        MediaPlayer {
            id: player
            videoOutput: VideoOutput.PrimaryDisplay
            windowId: surface.windowId
            windowGroupId: surface.windowGroup
            statusInterval: 250
            onError: {
                mediaCtrl.openInSystemPlayer(videoPath)
            }
            onVideoDimensionsChanged: {
                if (videoDimensions.width > 0 && videoDimensions.height > 0) {
                    var ratio = videoDimensions.height / videoDimensions.width
                    surface.preferredWidth = 720
                    surface.preferredHeight = Math.min(580, Math.round(720 * ratio))
                }
            }
        }
    ]

    Container {
        layout: StackLayout {}
        background: Color.Black
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill

        ForeignWindowControl {
            id: surface
            windowId: "estagigramChatVideo"
            visible: boundToWindow
            updatedProperties: WindowProperty.Size | WindowProperty.Position | WindowProperty.Visible
            preferredWidth: 720
            preferredHeight: 420
            horizontalAlignment: HorizontalAlignment.Center
        }

        Container {
            layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
            leftPadding: 14
            rightPadding: 14
            topPadding: 12
            Button {
                text: player.mediaState === MediaState.Started ? "Pausar" : "Reproduzir"
                onClicked: {
                    if (player.mediaState === MediaState.Started) {
                        player.pause()
                    } else {
                        player.play()
                    }
                }
            }
            Label {
                text: seekSupported ? "Hardware H.264" : "MP4 Fragmentado (use Player do Sistema para seek)"
                textStyle.color: Color.White
                leftMargin: 12
                multiline: true
                layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            }
        }
    }
}
