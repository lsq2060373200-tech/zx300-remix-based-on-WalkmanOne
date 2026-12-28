import QtQuick 2.3
import QtQuick.Controls 1.2
import "qrc:/parts"

Item {
    id: base
    width: list.width
    property var model
    property real cell_height: p.cell_height
    property int visible_area_cell_count

    signal clicked(int index);
    signal menuChange(int index);
    function setWidth(){
        var width = 0
        var i = 0
        var iconWidth = 0
        var item_height = 0
        var horizontal_margin_2 = p.horizontal_text_margin * 2
        var is_exist_icon = false
        for (i = 0; i < model.count; i++) {
            if("" !== model.get(i).coverIcon){
                is_exist_icon = true
                break
            }
        }

        if (is_exist_icon) {
            list.width = p.icon_width + p.text_width_with_icon + p.horizontal_text_margin
        } else {
            list.width = p.text_width_without_icon + p.horizontal_text_margin * 2
        }

        for (i = 0; i < model.count; i++) {
            list.itemAt(0, item_height).width = list.width
            if (is_exist_icon) {
                list.itemAt(0, item_height).children[2].width = p.text_width_with_icon
                list.itemAt(0, item_height).children[3].width = p.icon_width
            } else {
                list.itemAt(0, item_height).children[2].width = p.text_width_without_icon
                list.itemAt(0, item_height).children[3].width = 0
            }
            item_height = item_height + p.list_item_height
        }
    }

    Component.onCompleted: {
        list.currentIndex = -1
        setWidth()
    }

    QtObject {
        id: p
        property real text_line_spacing: 33
        property int text_max_line: 2
        property real icon_width: 66
        property real icon_height: 88
        property real horizontal_text_margin: 20
        property real text_width_with_icon: 263
        property real text_width_without_icon: 309
        property real min_width: 308
        property real max_width: 349
        property real cell_height: 88
        property int image_border: 5
        property real list_vertical_margin: 5
        property real separator_height: 1
        property real list_item_height: cell_height + separator_height
        property real indicator_right_margin: 8
        property real indicator_width: 4

        property url option_background_parts: "qrc:/popup_option.png"
        property url option_button_normal_parts: "qrc:/list_option_4s_no_separator_normal.png"
        property url option_button_pressed_parts: "qrc:/list_option_4s_no_separator_pressed.png"
        property url option_separator_parts: "qrc:/separator_option.png"
    }
    BorderImage {
        id: backgroundImage
        anchors { top: parent.top; bottom: parent.bottom; right: parent.right; left: list.left; }
        source: p.option_background_parts
        border { top: p.image_border; bottom: p.image_border; right: p.image_border; left: p.image_border; }
        horizontalTileMode: BorderImage.Stretch
        verticalTileMode: BorderImage.Stretch
    }
    ListView {
        id: list
        anchors { top: parent.top; bottom: parent.bottom; right: parent.right;
                  topMargin: p.list_vertical_margin;
                  bottomMargin: (base.model && base.model.count > 0 &&
                                 base.model.get(base.model.count - 1).index === -7777)
                                ? 0 : p.list_vertical_margin; }
        model: base.model
        delegate: delegate
        highlightFollowsCurrentItem: false
        boundsBehavior: Flickable.StopAtBounds
        snapMode: ListView.SnapToItem
        clip: true
        focus: true
        cacheBuffer: (base.model.count > 0) ? (p.list_item_height * base.model.count) - p.separator_height : p.list_item_height
        displayMarginEnd: (base.model.count > 0) ? (p.list_item_height * base.model.count) - p.separator_height : p.list_item_height

        Item {
            id: scrollArea
            width: p.indicator_width
            anchors { top: parent.top; bottom: parent.bottom; right: parent.right;
                      rightMargin: p.indicator_right_margin; }
            SCmnScrollIndicator {
                id: indicator
                anchors { top: parent.top; bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; }
                flickable: list
                visible: base.model.count > base.visible_area_cell_count
            }
        }
    }
    Component {
        id: delegate
        Item {
            height: (base.model.count - 1 === index) ? p.cell_height : p.list_item_height
            width: childrenRect.width
            BorderImage {
                id: listImage
                anchors.fill: parent
                height: p.cell_height
                source: p.option_button_normal_parts
                border { left: p.image_border; right: p.image_border; }
                horizontalTileMode: BorderImage.Stretch
                verticalTileMode: BorderImage.Stretch
                smooth: false
            }
            BorderImage {
                id: highlightImage
                anchors.fill: parent
                height: p.cell_height
                visible: index === list.currentIndex
                source: p.option_button_pressed_parts
                border { left: p.image_border; right: p.image_border; }
                horizontalTileMode: BorderImage.Stretch
                verticalTileMode: BorderImage.Stretch
                smooth: false
            }
            Rectangle {
                id: listRect
                anchors { top: listImage.top; left: optionImage.right; bottom: listImage.bottom; }
                width: (0 === optionImage.width) ? listText.width + p.horizontal_text_margin * 2 : listText.width + p.horizontal_text_margin
                color: "transparent"
                SCmnLabel {
                    id: listText
                    anchors { verticalCenter: parent.verticalCenter; left: parent.left;
                              leftMargin: (0 === optionImage.width) ? p.horizontal_text_margin : 0; }
                    width: contentWidth
                    height: lineHeight * lineCount
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: Text.AlignLeft
                    font { pixelSize: viewstyle.textsize.L; weight: Font.Light; }
                    wrapMode: Text.WordWrap
                    maximumLineCount: p.text_max_line
                    lineHeightMode: Text.FixedHeight
                    lineHeight: p.text_line_spacing
                    color: viewstyle.textcolor.L1
                    text: list_data
                }
            }
            Image {
                id: optionImage
                width: 0
                height: p.icon_height
                anchors { verticalCenter: parent.verticalCenter; left: parent.left; }
                source: coverIcon
            }
            BorderImage {
                id: separator
                anchors { bottom: parent.bottom; left: parent.left; right: parent.right; }
                height: p.separator_height
                visible: (base.model.count - 1 > index)
                source: p.option_separator_parts
                border { left: p.image_border; right: p.image_border; }
                horizontalTileMode: BorderImage.Stretch
                verticalTileMode: BorderImage.Stretch
                smooth: false
            }

            MouseArea {
                anchors.fill: parent
                onPressedChanged: {
                    if (pressed) {
                        list.currentIndex = index
                    } else {
                        list.currentIndex = -1
                    }
                }
                onClicked: {
                    if (type==="true") {
                        base.menuChange(index);
                    } else {
                        base.clicked(index);
                    }
                }
            }
        }
    }

    BorderImage {
        z: 3
        visible: base.model && base.model.count > 0 &&
                 base.model.get(base.model.count - 1).index === -7777
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; }
        height: 10
        source: p.option_background_parts
        border { left: p.image_border; right: p.image_border; bottom: p.image_border; top: 0 }
        horizontalTileMode: BorderImage.Stretch
        verticalTileMode: BorderImage.Stretch
    }
}
