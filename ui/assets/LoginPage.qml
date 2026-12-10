import bb.cascades 1.4

ScrollView {
    signal openProxyRequested()

    scrollViewProperties.scrollMode: ScrollMode.Vertical
    horizontalAlignment: HorizontalAlignment.Fill
    verticalAlignment: VerticalAlignment.Fill

    Container {
        layout: StackLayout {}
        topPadding: 24
        bottomPadding: 24
        leftPadding: 28
        rightPadding: 28
        horizontalAlignment: HorizontalAlignment.Fill

        Label {
            text: "Estagigram"
            textStyle.fontSize: FontSize.XXLarge
            textStyle.fontWeight: FontWeight.Bold
            horizontalAlignment: HorizontalAlignment.Center
        }

        Label {
            text: "Telegram Nativo para BlackBerry Q5"
            textStyle.fontSize: FontSize.Small
            opacity: 0.7
            horizontalAlignment: HorizontalAlignment.Center
            bottomMargin: 18
        }

        Label {
            visible: !ipcClient.connected
            text: "Conectando ao servico Estagigram..."
            textStyle.fontSize: FontSize.Small
            textStyle.color: Color.create("#64B5F6")
            horizontalAlignment: HorizontalAlignment.Center
            bottomMargin: 14
        }

        // Passo 0 (Caminho B): Credenciais da aplicacao (apenas se nao embutidas no build)
        Container {
            visible: authCtrl.state === "wait_api_credentials"
            horizontalAlignment: HorizontalAlignment.Fill

            Label {
                text: "Configuracao unica da API Telegram:\n1. Acesse my.telegram.org > API development tools\n2. Informe abaixo o App api_id e App api_hash."
                multiline: true
                textStyle.fontSize: FontSize.Small
                bottomMargin: 10
            }

            TextField {
                id: apiIdField
                hintText: "App api_id (somente numeros)"
                inputMode: TextFieldInputMode.NumbersAndPunctuation
                text: authCtrl.apiId > 0 ? authCtrl.apiId.toString() : ""
                onFocusedChanged: {
                    keyFilter.textInputFocused = focused
                }
            }

            TextField {
                id: apiHashField
                hintText: "App api_hash (32 caracteres)"
                onFocusedChanged: {
                    keyFilter.textInputFocused = focused
                }
            }

            CheckBox {
                id: testDcCheck
                text: "Usar Test DC (opcional)"
                checked: authCtrl.useTestDc
                topMargin: 6
                bottomMargin: 10
            }

            Button {
                text: authCtrl.busy ? "Salvando..." : "Salvar e Continuar"
                enabled: ipcClient.connected && !authCtrl.busy
                horizontalAlignment: HorizontalAlignment.Fill
                onClicked: {
                    authCtrl.submitApiCredentials(apiIdField.text, apiHashField.text, testDcCheck.checked)
                }
            }
        }

        // Passo 1: Login por telefone
        Container {
            visible: authCtrl.state === "wait_phone" || authCtrl.state === "uninitialized" || authCtrl.state === "closed"
            horizontalAlignment: HorizontalAlignment.Fill

            Label {
                text: "Numero de telefone (com DDI, ex: +5511999990000):"
                multiline: true
            }
            TextField {
                id: phoneField
                hintText: "+55..."
                inputMode: TextFieldInputMode.PhoneNumber
                onFocusedChanged: {
                    keyFilter.textInputFocused = focused
                }
            }
            Button {
                text: authCtrl.busy ? "Enviando..." : "Continuar"
                enabled: ipcClient.connected && !authCtrl.busy
                horizontalAlignment: HorizontalAlignment.Fill
                onClicked: {
                    authCtrl.submitPhone(phoneField.text)
                }
            }
            Button {
                visible: !authCtrl.apiCredentialsEmbedded
                text: "Alterar API ID / Hash"
                enabled: ipcClient.connected && !authCtrl.busy
                topMargin: 10
                horizontalAlignment: HorizontalAlignment.Fill
                onClicked: {
                    authCtrl.resetApiCredentials()
                }
            }
        }

        // Passo 2: Codigo SMS / Telegram
        Container {
            visible: authCtrl.state === "wait_code"
            horizontalAlignment: HorizontalAlignment.Fill

            Label {
                text: "Digite o codigo recebido via SMS ou outro dispositivo Telegram:"
                multiline: true
            }
            TextField {
                id: codeField
                hintText: "12345"
                inputMode: TextFieldInputMode.Pin
                onFocusedChanged: {
                    keyFilter.textInputFocused = focused
                }
            }
            Button {
                text: authCtrl.busy ? "Verificando..." : "Confirmar Codigo"
                enabled: ipcClient.connected && !authCtrl.busy
                horizontalAlignment: HorizontalAlignment.Fill
                onClicked: {
                    authCtrl.submitCode(codeField.text)
                }
            }
        }

        // Passo 3: Senha 2FA
        Container {
            visible: authCtrl.state === "wait_password"
            horizontalAlignment: HorizontalAlignment.Fill

            Label {
                text: "Verificacao em Duas Etapas (2FA)" + (authCtrl.hint !== "" ? (" — " + authCtrl.hint) : "")
                multiline: true
            }
            TextField {
                id: pwdField
                hintText: "Senha 2FA"
                inputMode: TextFieldInputMode.Password
                onFocusedChanged: {
                    keyFilter.textInputFocused = focused
                }
            }
            Button {
                text: authCtrl.busy ? "Autenticando..." : "Desbloquear Conta"
                enabled: ipcClient.connected && !authCtrl.busy
                horizontalAlignment: HorizontalAlignment.Fill
                onClicked: {
                    authCtrl.submitPassword(pwdField.text)
                }
            }
        }

        Label {
            visible: authCtrl.errorMessage !== ""
            text: authCtrl.errorMessage
            textStyle.color: Color.create("#FF5555")
            multiline: true
            topMargin: 16
        }

        Button {
            text: "Configurar Proxy (MTProto / SOCKS5)"
            enabled: ipcClient.connected
            topMargin: 24
            horizontalAlignment: HorizontalAlignment.Fill
            onClicked: {
                openProxyRequested()
            }
        }
    }
}
