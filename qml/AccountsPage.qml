import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Page {
    id: page
    padding: 0
    background: Rectangle { color: "transparent" }

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            spacing: 4

            Label {
                text: "Accounts"
                font.pixelSize: 20
                font.bold: true
                Layout.leftMargin: 12
                Layout.fillWidth: true
            }

            Switch {
                id: writableSwitch
                text: "Writable"
                checked: app.writable
                onToggled: {
                    if (!app.setWritable(checked))
                        checked = app.writable
                }
            }

            Connections {
                target: app
                function onWritableChanged() {
                    writableSwitch.checked = app.writable
                }
            }

            ToolButton {
                text: "Add"
                enabled: app.writable
                onClicked: addDialog.open()
            }

            ToolButton {
                text: "Settings"
                onClicked: settingsDialog.open()
            }

            ToolButton {
                text: "Lock"
                onClicked: app.lock()
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ListView {
            id: accountList
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 12
            spacing: 8
            clip: true
            model: app.accounts
            boundsBehavior: Flickable.StopAtBounds

            delegate: Rectangle {
                id: card
                width: ListView.view.width
                height: 112
                radius: 10
                color: hotp ? "#222b34" : "#1b2026"

                MouseArea {
                    anchors.fill: parent
                    onClicked: app.copyCode(accountId)
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 2

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Label {
                            text: issuer.length > 0 ? issuer : name
                            font.bold: true
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        Label {
                            text: algorithm
                            color: "#8a939e"
                            font.pixelSize: 11
                        }

                        ToolButton {
                            text: "Delete"
                            flat: true
                            font.pixelSize: 11
                            enabled: app.writable
                            onClicked: {
                                deleteDialog.pendingId = accountId
                                deleteDialog.open()
                            }
                        }
                    }

                    Label {
                        text: name
                        visible: issuer.length > 0
                        color: "#9aa4af"
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    RowLayout {
                        Layout.fillWidth: true

                        Label {
                            text: app.formatCode(code)
                            font.family: "monospace"
                            font.pixelSize: 28
                            font.bold: true
                            Layout.fillWidth: true
                        }

                        Label {
                            text: hotp ? "HOTP" : secondsRemaining + "s"
                            color: secondsRemaining <= 5 && !hotp ? "#ffb4a9" : "#9aa4af"
                        }
                    }

                    ProgressBar {
                        visible: !hotp
                        from: 0
                        to: Math.max(1, period)
                        value: Math.max(0, secondsRemaining)
                        Layout.fillWidth: true
                    }
                }

            }
        }

        Label {
            text: accountList.count === 0
                  ? "No accounts yet. Use Add to import or create one."
                  : app.status
            visible: accountList.count === 0 || text.length > 0
            color: "#9aa4af"
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            Layout.fillWidth: true
            Layout.margins: 12
        }
    }

    Dialog {
        id: deleteDialog
        property string pendingId
        modal: true
        title: "Delete account"
        standardButtons: Dialog.Cancel | Dialog.Ok
        width: Math.min((Overlay.overlay ? Overlay.overlay.width : 420) * 0.9, 380)

        contentItem: Label {
            text: "Delete this account from the vault?"
            wrapMode: Text.WordWrap
            padding: 12
        }

        onAccepted: {
            if (pendingId.length > 0)
                app.deleteAccount(pendingId)
            pendingId = ""
        }
        onRejected: pendingId = ""
    }

    Dialog {
        id: settingsDialog
        modal: true
        title: "Settings"
        standardButtons: Dialog.Close
        width: Math.min((Overlay.overlay ? Overlay.overlay.width : 420) * 0.94, 460)

        contentItem: ColumnLayout {
            spacing: 8
            width: Math.min((Overlay.overlay ? Overlay.overlay.width : 420) * 0.86, 420)

            Label {
                text: "Vault"
                font.bold: true
            }

            Label {
                text: app.vaultPath
                color: "#9aa4af"
                wrapMode: Text.WrapAnywhere
                Layout.fillWidth: true
            }

            Label {
                text: "Change password"
                font.bold: true
                Layout.topMargin: 8
            }

            TextField {
                id: newPassword
                placeholderText: "New password"
                echoMode: TextInput.Password
                Layout.fillWidth: true
            }

            TextField {
                id: confirmPassword
                placeholderText: "Confirm new password"
                echoMode: TextInput.Password
                Layout.fillWidth: true
            }

            Label {
                id: passwordMismatch
                text: "Passwords do not match"
                color: "#ffb4a9"
                visible: false
            }

            Button {
                text: "Change password"
                Layout.fillWidth: true
                enabled: !app.busy && app.writable
                onClicked: {
                    if (newPassword.text !== confirmPassword.text) {
                        passwordMismatch.visible = true
                    } else {
                        passwordMismatch.visible = false
                        app.changePassword("", newPassword.text)
                        newPassword.text = ""
                        confirmPassword.text = ""
                    }
                }
            }

            Label {
                text: app.writableLockInfo().length > 0
                      ? "Writable lock: " + app.writableLockInfo()
                      : ""
                color: "#9aa4af"
                wrapMode: Text.WrapAnywhere
                Layout.fillWidth: true
            }

            Button {
                text: "Take over writable lock"
                Layout.fillWidth: true
                enabled: !app.writable
                onClicked: app.takeOverWritable()
            }

            Button {
                text: "Lock now"
                Layout.fillWidth: true
                onClicked: {
                    settingsDialog.close()
                    app.lock()
                }
            }

            Button {
                text: "Use a different vault"
                Layout.fillWidth: true
                onClicked: {
                    settingsDialog.close()
                    app.lock()
                    app.clearVaultPath()
                }
            }
        }
    }

    Dialog {
        id: addDialog
        modal: true
        title: "Add account"
        width: Math.min((Overlay.overlay ? Overlay.overlay.width : 420) * 0.96, 520)
        height: Math.min((Overlay.overlay ? Overlay.overlay.height : 780) * 0.92, 740)
        padding: 0

        contentItem: AddAccountPage {
            onDone: addDialog.close()
        }
    }
}
