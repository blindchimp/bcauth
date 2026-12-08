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

            // Label {
            //     text: "Accounts"
            //     font.pixelSize: 20
            //     font.bold: true
            //     Layout.leftMargin: 12
            //     Layout.fillWidth: true
            // }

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
                onClicked: app.openAddAccount()
            }

            ToolButton {
                text: "Settings"
                onClicked: app.openSettings()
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
                  ? "No accounts yet. Use Add to import or create one. Click \"Writable\" to enable vault changes."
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

}
