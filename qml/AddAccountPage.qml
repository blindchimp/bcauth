import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import QtMultimedia

Page {
    id: page
    signal done()
    clip: true
    padding: 12
    background: Rectangle { color: "#151a20" }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        TabBar {
            id: tabBar
            Layout.fillWidth: true
            implicitWidth: 0
            TabButton {
                text: "Manual"
                width: tabBar.width / tabBar.count
            }
            TabButton {
                text: "Import"
                width: tabBar.width / tabBar.count
            }
        }

        StackLayout {
            currentIndex: tabBar.currentIndex
            Layout.fillWidth: true
            Layout.fillHeight: true

            ScrollView {
                id: manualScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth

                ColumnLayout {
                    width: manualScroll.availableWidth
                    spacing: 8

                    Label { text: "Issuer"; color: "#9aa4af" }
                    TextField {
                        id: issuer
                        placeholderText: "Example: GitHub"
                        Layout.fillWidth: true
                    }

                    Label { text: "Account name"; color: "#9aa4af" }
                    TextField {
                        id: accountName
                        placeholderText: "Example: dwight@example.com"
                        Layout.fillWidth: true
                    }

                    Label { text: "Base32 secret"; color: "#9aa4af" }
                    TextField {
                        id: secret
                        placeholderText: "JBSWY3DPEHPK3PXP"
                        Layout.fillWidth: true
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        ColumnLayout {
                            Layout.fillWidth: true
                            Label { text: "Type"; color: "#9aa4af" }
                            ComboBox {
                                id: typeCombo
                                Layout.fillWidth: true
                                model: ["TOTP", "HOTP"]
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Label { text: "Algorithm"; color: "#9aa4af" }
                            ComboBox {
                                id: algorithmCombo
                                Layout.fillWidth: true
                                model: ["SHA1", "SHA256", "SHA512", "MD5"]
                            }
                        }

                        ColumnLayout {
                            Label { text: "Digits"; color: "#9aa4af" }
                            ComboBox {
                                id: digitsCombo
                                model: ["6", "8"]
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        ColumnLayout {
                            Layout.fillWidth: true
                            Label { text: "Period (seconds)"; color: "#9aa4af" }
                            TextField {
                                id: period
                                text: "30"
                                inputMethodHints: Qt.ImhDigitsOnly
                                Layout.fillWidth: true
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Label { text: "HOTP counter"; color: "#9aa4af" }
                            TextField {
                                id: counter
                                text: "0"
                                inputMethodHints: Qt.ImhDigitsOnly
                                Layout.fillWidth: true
                            }
                        }
                    }

                    Button {
                        text: "Add account"
                        Layout.fillWidth: true
                        enabled: !app.busy && app.writable
                        onClicked: {
                            const added = app.addManualAccount(
                                    issuer.text,
                                    accountName.text,
                                    secret.text,
                                    typeCombo.currentText,
                                    algorithmCombo.currentText,
                                    parseInt(digitsCombo.currentText),
                                    parseInt(period.text),
                                    parseInt(counter.text))
                            secret.text = ""
                            if (added)
                                page.done()
                        }
                    }

                    Item { Layout.fillHeight: true }
                }
            }

            ScrollView {
                id: importScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth

                ColumnLayout {
                    width: importScroll.availableWidth
                    spacing: 8

                    Label {
                        text: "Paste a Google Authenticator export link, choose a "
                              + "screenshot of the export QR code, or scan it with the camera."
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                        color: "#9aa4af"
                    }

                    TextArea {
                        id: uriText
                        placeholderText: "otpauth-migration://offline?data=..."
                        wrapMode: TextArea.Wrap
                        Layout.fillWidth: true
                        Layout.preferredHeight: 100
                    }

                    Button {
                        text: "Import link"
                        Layout.fillWidth: true
                        enabled: !app.busy && app.writable
                        onClicked: {
                            app.importUri(uriText.text)
                            uriText.text = ""
                        }
                    }

                    Button {
                        text: "Choose QR image…"
                        Layout.fillWidth: true
                        enabled: app.writable
                        onClicked: {
                            // The system picker covers this activity; tell the
                            // controller so it does not lock the vault while we
                            // are waiting for the user to pick a file.
                            app.setExternalUiOpen(true)
                            qrFileDialog.open()
                        }
                    }

                    Button {
                        text: app.cameraActive ? "Stop camera" : "Scan with camera"
                        Layout.fillWidth: true
                        enabled: app.writable || app.cameraActive
                        onClicked: {
                            if (app.cameraActive)
                                app.stopCamera()
                            else
                                app.startCamera()
                        }
                    }

                    Rectangle {
                        visible: app.cameraActive
                        Layout.fillWidth: true
                        Layout.preferredHeight: 300
                        color: "#000000"
                        clip: true

                        VideoOutput {
                            id: videoPreview
                            anchors.fill: parent
                        }
                    }

                    Label {
                        text: app.status
                        visible: text.length > 0 && app.cameraActive
                        color: "#9aa4af"
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }

                    Item { Layout.fillHeight: true }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Button {
                text: "Done"
                Layout.fillWidth: true
                onClicked: page.done()
            }
        }
    }

    MediaDevices {
        id: mediaDevices
    }

    Camera {
        id: camera
        active: app.cameraActive

        // Phones often default to the selfie camera. The export QR code is
        // usually shown on another screen, so prefer the rear camera whenever
        // the device has one and keep the system default otherwise.
        function preferRearCamera() {
            for (let i = 0; i < mediaDevices.videoInputs.length; ++i) {
                const device = mediaDevices.videoInputs[i]
                if (device.position === CameraDevice.BackFace) {
                    if (camera.cameraDevice.id !== device.id)
                        camera.cameraDevice = device
                    return
                }
            }
        }

        Component.onCompleted: preferRearCamera()
    }

    Connections {
        target: mediaDevices
        function onVideoInputsChanged() {
            camera.preferRearCamera()
        }
    }

    CaptureSession {
        id: captureSession
        camera: camera
        videoOutput: videoPreview
    }

    Component.onCompleted: app.attachVideoSink(videoPreview.videoSink)
    Component.onDestruction: {
        app.stopCamera()
        app.attachVideoSink(null)
    }

    FileDialog {
        id: qrFileDialog
        title: "Choose QR image"
        fileMode: FileDialog.OpenFile
        nameFilters: ["Images (*.png *.jpg *.jpeg *.webp *.bmp)", "All files (*)"]
        onAccepted: {
            app.importImage(selectedFile.toString())
            app.setExternalUiOpen(false)
        }
        onRejected: app.setExternalUiOpen(false)
    }

    Connections {
        target: app
        function onQrScanned(uri) {
            app.stopCamera()
        }
    }

    onVisibleChanged: {
        if (!visible) {
            secret.text = ""
            uriText.text = ""
            app.stopCamera()
        }
    }
}
