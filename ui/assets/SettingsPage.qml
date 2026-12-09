import bb.cascades 1.4

Page {
    titleBar: TitleBar {
        title: "Configuracoes Estagigram"
    }

    ScrollView {
        Container {
            layout: StackLayout {}
            leftPadding: 18
            rightPadding: 18
            topPadding: 14
            bottomPadding: 20

            Label {
                text: "Aparencia e Teclado"
                textStyle.fontWeight: FontWeight.Bold
            }
            ToggleButton {
                checked: settingsCtrl.darkTheme
                onCheckedChanged: { settingsCtrl.setDarkTheme(checked) }
            }
            Label {
                text: settingsCtrl.darkTheme ? "Tema Escuro Nativo" : "Tema Claro Nativo"
                textStyle.fontSize: FontSize.Small
            }

            ToggleButton {
                checked: settingsCtrl.enterSends
                onCheckedChanged: { settingsCtrl.setEnterSends(checked) }
            }
            Label {
                text: "Enter envia mensagem (Shift+Enter quebra linha)"
                textStyle.fontSize: FontSize.Small
                bottomMargin: 14
            }

            Label {
                text: "Energia do Servico Headless"
                textStyle.fontWeight: FontWeight.Bold
            }
            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                topPadding: 6
                bottomPadding: 14
                Button {
                    text: "Tempo Real"
                    onClicked: { settingsCtrl.setPowerMode("realtime") }
                }
                Button {
                    text: "Economico"
                    leftMargin: 6
                    onClicked: { settingsCtrl.setPowerMode("eco") }
                }
                Button {
                    text: "Sob Demanda"
                    leftMargin: 6
                    onClicked: { settingsCtrl.setPowerMode("on_demand") }
                }
            }
            Label {
                text: "Modo ativo: " + settingsCtrl.powerMode
                textStyle.fontSize: FontSize.Small
                bottomMargin: 14
            }

            Label {
                text: "Armazenamento e Cache LRU"
                textStyle.fontWeight: FontWeight.Bold
            }
            Label {
                text: "Diretorio: " + settingsCtrl.downloadDir
                multiline: true
                textStyle.fontSize: FontSize.Small
            }
            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                topPadding: 6
                Button {
                    text: "Memoria Interna"
                    onClicked: { settingsCtrl.setStorageTarget(false, 256) }
                }
                Button {
                    text: "Cartao microSD"
                    leftMargin: 8
                    onClicked: { settingsCtrl.setStorageTarget(true, 512) }
                }
            }
            Button {
                text: "Limpar Cache de Midia (" + Math.round(settingsCtrl.cacheBytes / 1024) + " KB)"
                topMargin: 8
                bottomMargin: 16
                onClicked: { settingsCtrl.clearCacheNow(false) }
            }

            Label {
                text: "Proxy (MTProto / SOCKS5)"
                textStyle.fontWeight: FontWeight.Bold
            }
            TextField {
                id: proxyHost
                hintText: "Servidor (ex: 127.0.0.1)"
                onFocusedChanged: { keyFilter.textInputFocused = focused }
            }
            TextField {
                id: proxyPort
                hintText: "Porta (ex: 1080)"
                inputMode: TextFieldInputMode.Pin
                onFocusedChanged: { keyFilter.textInputFocused = focused }
            }
            TextField {
                id: proxySecret
                hintText: "Usuario/Senha ou Secret MTProto"
                onFocusedChanged: { keyFilter.textInputFocused = focused }
            }
            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                topPadding: 6
                bottomPadding: 18
                Button {
                    text: "Salvar SOCKS5"
                    onClicked: {
                        settingsCtrl.saveProxy(proxyHost.text, parseInt(proxyPort.text, 10) || 1080, "socks5", "", proxySecret.text, true)
                    }
                }
                Button {
                    text: "Desativar"
                    leftMargin: 8
                    onClicked: { settingsCtrl.disableProxy() }
                }
            }

            Button {
                text: "Encerrar Sessao (Logout Seguro)"
                onClicked: { authCtrl.logout(true) }
            }
        }
    }
}
