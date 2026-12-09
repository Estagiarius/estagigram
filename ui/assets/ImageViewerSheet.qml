import bb.cascades 1.4

Page {
    property string imagePath: ""
    signal closeRequested()

    titleBar: TitleBar {
        title: "Visualizador de Imagem"
        dismissAction: ActionItem {
            title: "Fechar"
            onTriggered: { closeRequested() }
        }
    }

    Container {
        layout: DockLayout {}
        background: Color.Black
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill

        ScrollView {
            scrollViewProperties.pinchToZoomEnabled: true
            scrollViewProperties.minContentScale: 1.0
            scrollViewProperties.maxContentScale: 4.0
            horizontalAlignment: HorizontalAlignment.Fill
            verticalAlignment: VerticalAlignment.Fill

            ImageView {
                imageSource: imagePath !== "" ? ("file://" + imagePath) : ""
                scalingMethod: ScalingMethod.AspectFit
            }
        }
    }
}
