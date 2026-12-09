import bb.cascades 1.4

Container {
    signal openProxyRequested()

    layout: StackLayout {}
    topPadding: 24
    bottomPadding: 24
    leftPadding: 28
    rightPadding: 28
    horizontalAlignment: HorizontalAlignment.Fill
    verticalAlignment: VerticalAlignment.Fill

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
        bottomMargin: 24
    }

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
            enabled: !authCtrl.busy
            horizontalAlignment: HorizontalAlignment.Fill
            onClicked: {
                authCtrl.submitPhone(phoneField.text)
            }
        }
    }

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
            enabled: !authCtrl.busy
            horizontalAlignment: HorizontalAlignment.Fill
            onClicked: {
                authCtrl.submitCode(codeField.text)
            }
        }
    }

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
            enabled: !authCtrl.busy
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
        topMargin: 28
        horizontalAlignment: HorizontalAlignment.Fill
        onClicked: {
            openProxyRequested()
        }
    }
}
