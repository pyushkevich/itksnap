// Read the function library
include("Library");

// Test of moving the cursor, zooming and panning by dragging in a slice view,
// in the crosshairs and zoom/pan modes. In crosshairs mode the left, right and
// middle buttons move the cursor, zoom and pan. In zoom/pan mode, the left and
// middle buttons are swapped.

openMainImage("MRIcrop-orig.gipl.gz");
var canvas = sliceCanvas("panel0");
var A = [0.4, 0.4], M = [0.45, 0.5], B = [0.55, 0.6];

//=== Zoom is read from the zoom panel, which needs linked zoom. It is a saved
//=== preference, so we put the user's setting back after
var linkedZoomBefore = engine.getChildProperty(mainwin, "chkLinkedZoom", "checked");
engine.setChildProperty(mainwin, "chkLinkedZoom", "checked", true);
engine.sleep(500);
function zoom() { return engine.getChildProperty(mainwin, "inZoom", "value"); }

var modes = [ { action: "actionCrosshair", cursor: "left",   pan: "middle" },
              { action: "actionZoomPan",   cursor: "middle", pan: "left" } ];
for (var i = 0; i < modes.length; i++)
{
    var m = modes[i];
    engine.print("Mode " + m.action);
    engine.trigger("actionZoomToFitInAllViews");
    engine.sleep(500);
    var atA = voxelAt(canvas, A), atB = voxelAt(canvas, B);
    var differ = 0;
    for (var k = 0; k < 3; k++)
        differ += (atA[k] != atB[k]) ? 1 : 0;
    engine.validateValue(differ, 2);
    voxelAt(canvas, A);
    engine.trigger(m.action);
    engine.sleep(300);

    //=== Dragging with the cursor button takes the cursor along, no zoom
    var z0 = zoom();
    mouseDrag(canvas, [A, M, B], m.cursor);
    validateNear(cursorPosition(), atB, 0);
    engine.validateValue(zoom(), z0);

    //=== Dragging up with the right button zooms in, and down zooms out by as
    //=== much. The cursor stays
    mouseDrag(canvas, [B, M, A], "right");
    var z1 = zoom();
    engine.print("Zoom " + z0 + ", after dragging up " + z1);
    engine.validateValue(z1 > z0, true);
    mouseDrag(canvas, [A, M, B], "right");
    engine.validateValue(zoom(), z0, 0.02 * z0);
    validateNear(cursorPosition(), atB, 0);

    //=== Dragging with the pan button moves the image with the mouse: what was
    //=== at A is now at B. The cursor and the zoom stay
    mouseDrag(canvas, [A, M, B], m.pan);
    validateNear(cursorPosition(), atB, 0);
    engine.validateValue(zoom(), z0, 0.02 * z0);
    validateNear(voxelAt(canvas, B), atA, 1);
}

//=== A plain move without a button does nothing
var before = cursorPosition();
mouseHover(canvas, A);
validateNear(cursorPosition(), before, 0);

engine.setChildProperty(mainwin, "chkLinkedZoom", "checked", linkedZoomBefore);
engine.print("Test MouseZoomPan completed");
