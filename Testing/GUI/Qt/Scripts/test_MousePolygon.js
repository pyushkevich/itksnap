// Read the function library
include("Library");

// Test of drawing and editing polygons with the mouse: clicks add points, a
// click on the first point closes the polygon, a drag draws freehand, and a
// point can be dragged when editing.

openMainImage("MRIcrop-orig.gipl.gz");
var panel = engine.findChild(mainwin, "panel0"), canvas = sliceCanvas("panel0");
var C = [0.5, 0.5];
var square = [[0.42, 0.42], [0.58, 0.42], [0.58, 0.58], [0.42, 0.58]];

function visible(page) { return engine.getChildProperty(panel, page, "visible"); }
function polygonMode(label)
{
    setForegroundLabel(label);
    engine.trigger("actionPolygon");
    engine.sleep(400);
    engine.validateValue(visible("pagePolygonInactive"), true);
}
function clickSquare()
{
    for (var i = 0; i < 4; i++)
    {
        mouseHover(canvas, square[i]);
        mouseClick(canvas, square[i], "left");
    }
    engine.validateValue(visible("pagePolygonDraw"), true);
    mouseHover(canvas, square[0]);
    mouseClick(canvas, square[0], "left");
    engine.validateValue(visible("pagePolygonEdit"), true);
}

//=== Clicks, closed on the first point. The corners outside stay clear
var out = [0.65, 0.65], start = voxelAt(canvas, out);
polygonMode("Label 1");
clickSquare();
validateNear(cursorPosition(), start, 0);
engine.trigger("actionAccept", panel);
engine.sleep(500);
engine.validateValue(visible("pagePolygonInactive"), true);
engine.validateValue(labelAt(canvas, C), "Label 1");
engine.validateValue(labelAt(canvas, out), "Clear Label");

//=== Drag the bottom right point out, so that the polygon takes in a point
//=== that was outside
polygonMode("Label 2");
clickSquare();
mouseDrag(canvas, [square[2], [0.65, 0.65], [0.72, 0.72]], "left");
engine.validateValue(visible("pagePolygonEdit"), true);
engine.trigger("actionAccept", panel);
engine.sleep(500);
engine.validateValue(labelAt(canvas, C), "Label 2");
engine.validateValue(labelAt(canvas, out), "Label 2");
engine.validateValue(labelAt(canvas, [0.42, 0.65]), "Clear Label");

//=== Freehand, in one drag, then closed and accepted from the toolbar
polygonMode("Label 3");
mouseDrag(canvas, [[0.45, 0.45], [0.5, 0.45], [0.55, 0.45], [0.55, 0.5], [0.55, 0.55],
                   [0.5, 0.55], [0.45, 0.55], [0.45, 0.5]], "left");
engine.validateValue(visible("pagePolygonDraw"), true);
engine.trigger("actionCompleteAndAccept", panel);
engine.sleep(500);
engine.validateValue(labelAt(canvas, C), "Label 3");
engine.validateValue(labelAt(canvas, out), "Label 2");

//=== The right button does not draw
polygonMode("Label 4");
mouseClick(canvas, C, "right");
engine.validateValue(visible("pagePolygonInactive"), true);
engine.print("Test MousePolygon completed");
