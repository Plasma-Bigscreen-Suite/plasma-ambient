// One picture moving from one transform to another. The picture fades in once it has loaded,
// so a slow or failed load never shows a blank frame. The move is made of Animators: it runs on
// the render thread at the display's rate, so a busy moment elsewhere cannot make it judder.
import QtQuick

Item {
    id: pictureLayer

    property bool running: true
    property int pendingFade: 0

    signal failed

    function show(source, from, to, duration, fade, size) {
        move.stop();
        image.sourceSize = size;
        image.width = from.width;
        image.height = from.height;
        image.x = from.x;
        image.y = from.y;
        image.scale = from.scale;
        moveX.from = from.x;
        moveX.to = to.x;
        moveY.from = from.y;
        moveY.to = to.y;
        moveScale.from = from.scale;
        moveScale.to = to.scale;
        moveX.duration = duration;
        moveY.duration = duration;
        moveScale.duration = duration;
        pictureLayer.pendingFade = fade;
        image.source = source;
        if (image.status === Image.Ready)
            pictureLayer.begin();
    }

    // The view's size changed during the move: go on from `from` to `to` over `duration`.
    function retarget(from, to, duration, size) {
        const moving = move.running;
        move.stop();
        image.sourceSize = size;
        image.width = from.width;
        image.height = from.height;
        image.x = from.x;
        image.y = from.y;
        image.scale = from.scale;
        moveX.from = from.x;
        moveX.to = to.x;
        moveY.from = from.y;
        moveY.to = to.y;
        moveScale.from = from.scale;
        moveScale.to = to.scale;
        moveX.duration = duration;
        moveY.duration = duration;
        moveScale.duration = duration;
        if (moving)
            move.start();
    }

    function begin() {
        fadeIn.duration = pictureLayer.pendingFade;
        pictureLayer.pendingFade = 0;
        pictureLayer.z = 1;
        move.start();
        fadeOut.stop();
        fadeIn.start();
    }

    function hide(fade) {
        pictureLayer.z = 0;
        pictureLayer.pendingFade = 0;
        fadeIn.stop();
        fadeOut.duration = fade;
        fadeOut.start();
    }

    clip: true
    opacity: 0

    Image {
        id: image

        asynchronous: true
        // Originals carry their EXIF orientation; the sizes the bridge plans with follow it too.
        autoTransform: true
        cache: false
        smooth: true
        mipmap: true
        transformOrigin: Item.TopLeft
        fillMode: Image.Stretch
        onStatusChanged: {
            if (image.status === Image.Ready && pictureLayer.pendingFade > 0)
                pictureLayer.begin();
            else if (image.status === Image.Error)
                pictureLayer.failed();
        }
    }

    ParallelAnimation {
        id: move

        objectName: "move"
        paused: move.running && !pictureLayer.running

        XAnimator {
            id: moveX

            objectName: "moveX"
            target: image
        }

        YAnimator {
            id: moveY

            objectName: "moveY"
            target: image
        }

        ScaleAnimator {
            id: moveScale

            target: image
        }
    }

    NumberAnimation {
        id: fadeIn

        target: pictureLayer
        property: "opacity"
        to: 1
        easing.type: Easing.InOutQuad
    }

    NumberAnimation {
        id: fadeOut

        target: pictureLayer
        property: "opacity"
        to: 0
        easing.type: Easing.InOutQuad
        onFinished: image.source = ""
    }
}
