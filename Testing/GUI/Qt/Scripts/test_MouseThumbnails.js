// Read the function library
include("Library");

// Test of the thumbnails in a slice view: dragging in the zoom thumbnail pans
// the view, and a click on the thumbnail of a layer selects the layer. Neither
// moves the cursor.

openMainImage("MRIcrop-orig.gipl.gz");
var canvas = sliceCanvas("panel0");
var w = engine.getProperty(canvas, "width"), h = engine.getProperty(canvas, "height");
var C = [0.5, 0.5];

//=== The zoom thumbnail is in the bottom left corner, and shows when we zoom
//=== in. Its size depends on the window, but it is always larger than this
engine.trigger("actionZoomToFitInAllViews");
for (var i = 0; i < 4; i++)
    engine.trigger("actionZoomIn");
engine.sleep(500);
var atC = voxelAt(canvas, C);
mouseDrag(canvas, [[20 / w, 1 - 20 / h], [24 / w, 1 - 20 / h], [30 / w, 1 - 20 / h]], "left");
validateNear(cursorPosition(), atC, 0);
var panned = voxelAt(canvas, C);
engine.print("Voxel in the middle: " + atC + ", after dragging in the thumbnail " + panned);
var moved = 0;
for (var i = 0; i < 3; i++)
    moved += (panned[i] != atC[i]) ? 1 : 0;
engine.validateValue(moved, 1);

//=== Add a layer. The thumbnails of the layers are on the right, from the top
openOverlay("MRIcrop-orig.gipl.gz");
engine.trigger("actionZoomToFitInAllViews");
engine.trigger("actionLayerInspector");
engine.sleep(500);
var inspector = engine.findChild(mainwin, "dlgLayerInspector");
function isSelected(row)
{
    return engine.getChildProperty(inspector, "wgtRowDelegate_000" + row, "selected");
}
var before = voxelAt(canvas, [0.4, 0.5]);
var thumbs = [[0.92, 0.1], [0.92, 0.3]];
var order = [1, 0, 1];
for (var i = 0; i < order.length; i++)
{
    mouseHover(canvas, thumbs[order[i]]);
    mouseClick(canvas, thumbs[order[i]], "left");
    engine.validateValue(isSelected(order[i]), true);
    engine.validateValue(isSelected(1 - order[i]), false);
    validateNear(cursorPosition(), before, 0);
}
engine.invoke(inspector, "close");
engine.print("Test MouseThumbnails completed");
