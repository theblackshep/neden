import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1080
    height: 800
    minimumWidth: 760
    minimumHeight: 460
    visible: true
    title: "Neden"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    // Single keys belong to the search field while it has the keyboard.
    readonly property bool browsing: !search.activeFocus && !help.visible && !confirm.visible
    readonly property color quiet: Qt.alpha(theme.foreground, 0.65)
    readonly property color line: Qt.alpha(theme.foreground, 0.15)
    readonly property color warning: theme.colors.red || theme.accent

    function move(by) {
        if (list.count > 0)
            backend.current = Math.max(0, Math.min(list.count - 1, backend.current + by))
    }
    function copy() {
        if (backend.copyCommand())
            copied.restart()
    }

    Shortcut { sequence: "?"; enabled: !search.activeFocus && !confirm.visible; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: win.browsing; onActivated: Qt.quit() }
    Shortcut { sequence: "1"; enabled: win.browsing; onActivated: backend.mode = 0 }
    Shortcut { sequence: "2"; enabled: win.browsing; onActivated: backend.mode = 1 }
    Shortcut { sequence: "3"; enabled: win.browsing; onActivated: backend.mode = 2 }
    Shortcut { sequence: "/"; enabled: win.browsing; onActivated: search.forceActiveFocus() }
    Shortcut { sequence: "Up"; enabled: win.browsing; onActivated: win.move(-1) }
    Shortcut { sequence: "Down"; enabled: win.browsing; onActivated: win.move(1) }
    Shortcut { sequence: "PgUp"; enabled: win.browsing; onActivated: win.move(-10) }
    Shortcut { sequence: "PgDown"; enabled: win.browsing; onActivated: win.move(10) }
    Shortcut { sequence: "Space"; enabled: win.browsing; onActivated: backend.enter() }
    Shortcut { sequence: "Return"; enabled: win.browsing; onActivated: backend.enter() }
    Shortcut { sequence: "Backspace"; enabled: win.browsing; onActivated: backend.up() }
    Shortcut { sequence: "Escape"; enabled: win.browsing; onActivated: backend.query = "" }
    Shortcut { sequence: "A"; enabled: win.browsing; onActivated: backend.toggleAll() }
    Shortcut { sequence: "Delete"; enabled: win.browsing && backend.mode === 1; onActivated: win.askToTrash() }
    Shortcut { sequence: "C"; enabled: win.browsing; onActivated: win.copy() }
    Shortcut { sequence: "O"; enabled: win.browsing; onActivated: backend.showInFileManager() }
    Shortcut { sequence: "R"; enabled: win.browsing; onActivated: backend.rescan() }

    Connections {
        target: translator
        function onChanged() { backend.retranslate() }
    }
    Timer { id: copied; interval: 2000 }
    // What just happened, in place of the totals for a while.
    property string notice
    property bool failed: false
    Timer { id: noticed; interval: 8000; onTriggered: win.notice = "" }
    function tell(text, wrong) {
        notice = text
        failed = wrong
        noticed.restart()
    }
    function askToTrash() {
        if (backend.current < 0)
            return
        if (backend.detail.removable)
            confirm.ask(backend.detail)
        else if (backend.detail.command)
            tell(qsTr("Only root can remove it. Press C to copy the command."), false)
        else
            tell(qsTr("Nothing says what this is for, so Neden doesn't offer to remove it."), false)
    }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                Layout.topMargin: 12
                Layout.bottomMargin: 12
                spacing: 24

                Repeater {
                    model: [qsTr("Packages"), qsTr("Leftover files"), qsTr("All files")]
                    delegate: Label {
                        id: tab
                        required property int index
                        required property string modelData
                        readonly property bool chosen: backend.mode === index
                        objectName: "tab" + index
                        text: modelData
                        font.pixelSize: 15
                        font.bold: chosen
                        color: chosen ? theme.accent : win.quiet
                        topPadding: 6
                        bottomPadding: 6

                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 2
                            color: theme.accent
                            visible: tab.chosen
                        }
                        TapHandler { onTapped: backend.mode = tab.index }
                    }
                }
                Item { Layout.fillWidth: true }
                TextField {
                    id: search
                    objectName: "search"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 120
                    Layout.maximumWidth: 260
                    Layout.preferredHeight: 38
                    topPadding: 0
                    bottomPadding: 0
                    verticalAlignment: Text.AlignVCenter
                    color: theme.foreground
                    font.pixelSize: 14
                    onTextEdited: searching.restart()
                    Keys.onEscapePressed: { searching.stop(); backend.query = ""; focus = false }
                    Keys.onDownPressed: { searching.triggered(); focus = false }
                    Keys.onReturnPressed: { searching.triggered(); focus = false }
                    background: Rectangle {
                        color: Qt.alpha(theme.foreground, 0.06)
                        radius: Math.min(4, theme.radius)
                        border.color: search.activeFocus ? theme.accent : win.line
                    }
                    // Material floats a placeholder up as a label, which has
                    // no room in a field this low.
                    Label {
                        anchors.fill: parent
                        horizontalAlignment: Text.AlignLeft
                        leftPadding: search.leftPadding
                        rightPadding: search.rightPadding
                        verticalAlignment: Text.AlignVCenter
                        visible: search.text === ""
                        elide: Text.ElideRight
                        color: win.quiet
                        text: backend.package !== "" ? qsTr("Search its files") : backend.mode === 0 ? qsTr("Search all packages") : backend.mode === 1 ? qsTr("Search leftovers") : qsTr("Search all files")
                    }
                    Connections {
                        target: backend
                        function onChanged() { if (search.text !== backend.query && !searching.running) search.text = backend.query }
                    }
                    // A search goes through every file, so wait for a pause.
                    Timer {
                        id: searching
                        interval: 150
                        onTriggered: { stop(); backend.query = search.text }
                    }
                }
                Button {
                    id: rescanButton
                    objectName: "rescan"
                    Layout.leftMargin: -12
                    Layout.preferredHeight: 38
                    // Material insets a button's background; this one lines up
                    // with the search field.
                    topInset: 0
                    bottomInset: 0
                    text: qsTr("Scan again")
                    enabled: !backend.scanning
                    focusPolicy: Qt.NoFocus
                    onClicked: backend.rescan()
                    background: Rectangle {
                        color: Qt.alpha(theme.foreground, rescanButton.down ? 0.16 : rescanButton.hovered ? 0.1 : 0.06)
                        radius: Math.min(4, theme.radius)
                        border.color: win.line
                    }
                    contentItem: Label {
                        text: rescanButton.text
                        font.pixelSize: 14
                        color: theme.foreground
                        opacity: rescanButton.enabled ? 1 : 0.5
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: win.line }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.horizontalStretchFactor: 3
                    Layout.preferredWidth: 3
                    spacing: 0

                    Label {
                        objectName: "heading"
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignLeft
                        visible: text !== ""
                        leftPadding: 20
                        rightPadding: 20
                        topPadding: 12
                        bottomPadding: 4
                        text: backend.heading
                        elide: Text.ElideMiddle
                        color: win.quiet
                        TapHandler { onTapped: backend.mode === 0 && backend.package === "" ? backend.toggleAll() : backend.up() }
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        ListView {
                            id: list
                            objectName: "list"
                            anchors.fill: parent
                            anchors.margins: 8
                            clip: true
                            model: backend.rows
                            currentIndex: backend.current
                            highlightMoveDuration: 0
                            boundsBehavior: Flickable.StopAtBounds
                            ScrollBar.vertical: ScrollBar {}
                            delegate: Rectangle {
                                id: row
                                required property int index
                                required property string title
                                required property string note
                                required property string size
                                required property bool folder
                                required property bool leftover
                                width: ListView.view.width
                                height: 48
                                radius: Math.min(4, theme.radius)
                                color: ListView.isCurrentItem ? Qt.alpha(theme.accent, 0.18) : "transparent"

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 16
                                    spacing: 12
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 1
                                        Label {
                                            Layout.fillWidth: true
                                            horizontalAlignment: Text.AlignLeft
                                            text: row.folder ? row.title + "/" : row.title
                                            textFormat: Text.PlainText
                                            elide: Text.ElideMiddle
                                            font.pixelSize: 14
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            horizontalAlignment: Text.AlignLeft
                                            text: row.note
                                            textFormat: Text.PlainText
                                            elide: Text.ElideRight
                                            font.pixelSize: 12
                                            color: row.leftover ? win.warning : win.quiet
                                        }
                                    }
                                    Label {
                                        text: row.size
                                        font.pixelSize: 13
                                        color: win.quiet
                                    }
                                }
                                TapHandler {
                                    onTapped: { search.focus = false; backend.current = row.index }
                                    onDoubleTapped: backend.enter()
                                }
                            }
                        }
                        Label {
                            objectName: "empty"
                            anchors.centerIn: parent
                            width: parent.width - 64
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            visible: list.count === 0
                            color: backend.error !== "" ? win.warning : win.quiet
                            text: backend.error !== "" ? backend.error
                                : !backend.ready ? qsTr("Looking at every file…")
                                : backend.query !== "" ? qsTr("Nothing found")
                                : backend.package !== "" ? qsTr("This package has no files that can be read")
                                : backend.mode === 2 ? qsTr("This folder is empty, or only root can look inside")
                                : qsTr("Nothing left behind")
                        }
                    }
                }
                Rectangle { Layout.fillHeight: true; Layout.preferredWidth: 1; color: win.line }

                Flickable {
                    id: pane
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.horizontalStretchFactor: 2
                    Layout.preferredWidth: 2
                    contentHeight: facts.implicitHeight + 48
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}

                    ColumnLayout {
                        id: facts
                        visible: backend.current >= 0
                        x: 24
                        y: 24
                        width: pane.width - 48
                        spacing: 14

                        Label {
                            objectName: "detailTitle"
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignLeft
                            text: backend.detail.title || ""
                            textFormat: Text.PlainText
                            font.pixelSize: 22
                            wrapMode: Text.WrapAnywhere
                            maximumLineCount: 3
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignLeft
                            text: backend.detail.label || ""
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            font.bold: true
                            color: backend.detail.leftover ? win.warning : theme.accent
                        }
                        Label {
                            objectName: "why"
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignLeft
                            text: backend.detail.why || ""
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            font.pixelSize: 15
                            lineHeight: 1.2
                        }
                        Repeater {
                            model: backend.detail.facts || []
                            delegate: ColumnLayout {
                                id: fact
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignLeft
                                    text: fact.modelData.name
                                    textFormat: Text.PlainText
                                    font.pixelSize: 12
                                    color: win.quiet
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignLeft
                                    text: fact.modelData.value
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 6
                                    elide: Text.ElideRight
                                }
                            }
                        }
                        Label {
                            objectName: "showFiles"
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignLeft
                            visible: !!backend.detail.files
                            text: qsTr("Show its %Ln files", "", backend.detail.files || 0)
                            font.underline: true
                            color: theme.accent
                            TapHandler { onTapped: backend.enter() }
                        }
                        AccentButton {
                            objectName: "trashButton"
                            visible: !!backend.detail.removable
                            text: qsTr("Move to trash…")
                            onClicked: win.askToTrash()
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            visible: !!backend.detail.command
                            spacing: 8
                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignLeft
                                text: qsTr("To remove it, run this in a terminal")
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                                color: win.quiet
                            }
                            Label {
                                objectName: "command"
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignLeft
                                text: backend.detail.command || ""
                                textFormat: Text.PlainText
                                wrapMode: Text.WrapAnywhere
                                font.family: "monospace"
                                font.pixelSize: 13
                                padding: 12
                                background: Rectangle {
                                    color: Qt.alpha(theme.foreground, 0.06)
                                    radius: Math.min(4, theme.radius)
                                }
                            }
                            AccentButton {
                                text: copied.running ? qsTr("Copied") : qsTr("Copy")
                                onClicked: win.copy()
                            }
                        }
                    }
                }
            }
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: win.line }

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                Layout.topMargin: 8
                Layout.bottomMargin: 8
                spacing: 16
                Label {
                    objectName: "status"
                    visible: win.notice === ""
                    text: backend.scanning ? qsTr("Scanning… %Ln files so far", "", backend.scanned) : backend.summary
                    font.pixelSize: 12
                    color: win.quiet
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                    visible: backend.denied > 0 && !backend.scanning && win.notice === ""
                    text: qsTr("%Ln folders only root can read were skipped", "", backend.denied)
                    elide: Text.ElideRight
                    font.pixelSize: 12
                    color: win.quiet
                }
                Label {
                    objectName: "notice"
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                    visible: win.notice !== ""
                    text: win.notice
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    font.pixelSize: 12
                    color: win.failed ? win.warning : theme.foreground
                }
                Item { Layout.fillWidth: true; visible: win.notice === "" && (backend.denied === 0 || backend.scanning) }
                Label {
                    text: qsTr("%1 for shortcuts").arg("?")
                    font.pixelSize: 12
                    color: win.quiet
                    TapHandler { onTapped: help.open() }
                }
            }
        }
    }

    // Asks first, with the whole path. Escape, or a click outside, leaves it.
    Popup {
        id: confirm
        objectName: "confirm"
        property var leftover: ({})
        function ask(detail) {
            leftover = detail
            open()
        }
        function accept() {
            const path = leftover.id
            close()
            const problem = backend.moveToTrash(path)
            win.tell(problem !== "" ? problem : qsTr("Moved to the trash: %1").arg(path), problem !== "")
        }
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 14
            focus: true
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Keys.onReturnPressed: confirm.accept()
            Keys.onEnterPressed: confirm.accept()

            Label {
                Layout.fillWidth: true
                Layout.preferredWidth: 460
                horizontalAlignment: Text.AlignLeft
                text: qsTr("Move this to the trash?")
                font.pixelSize: 20
                wrapMode: Text.Wrap
            }
            Label {
                objectName: "confirmPath"
                Layout.fillWidth: true
                Layout.preferredWidth: 460
                horizontalAlignment: Text.AlignLeft
                text: (confirm.leftover.id || "") + "  ·  " + (confirm.leftover.size || "")
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                font.bold: true
            }
            Label {
                Layout.fillWidth: true
                Layout.preferredWidth: 460
                horizontalAlignment: Text.AlignLeft
                text: confirm.leftover.why || ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                Layout.preferredWidth: 460
                horizontalAlignment: Text.AlignLeft
                text: qsTr("You can put it back from the trash in the file manager.")
                wrapMode: Text.Wrap
                color: win.quiet
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 12
                Button {
                    text: qsTr("Cancel")
                    flat: true
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: theme.radius
                    onClicked: confirm.close()
                }
                AccentButton {
                    objectName: "confirmButton"
                    text: qsTr("Move to trash")
                    onClicked: confirm.accept()
                }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            // A popup is not an Item and doesn't inherit the window's
            // mirroring, so its content opts in.
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "1  2  3", action: qsTr("Packages, leftover files, all files") },
                    { keys: "↑  ↓", action: qsTr("Move through the list") },
                    { keys: "Space", action: qsTr("Open the folder, or list the package's files") },
                    { keys: "Backspace", action: qsTr("Back") },
                    { keys: "A", action: qsTr("All packages, or only possible leftovers") },
                    { keys: "/", action: qsTr("Search") },
                    { keys: "Delete", action: qsTr("Move the leftover to the trash") },
                    { keys: "C", action: qsTr("Copy the command that removes the package") },
                    { keys: "O", action: qsTr("Show in the file manager") },
                    { keys: "R", action: qsTr("Scan again") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 90
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }
}
