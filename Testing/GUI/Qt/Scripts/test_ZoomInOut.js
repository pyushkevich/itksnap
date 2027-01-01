// Read the function library
include("Library");

// Test of the Zoom In and Zoom Out actions and of panning with Ctrl+arrow
// keys (#324). Where the cursor ends up on the screen is checked by the
// ZoomShortcuts test, this one checks that things are hooked up

function getCommonZoom()
{
    return engine.getChildProperty(mainwin, "inZoom", "value");
}

function getCursor()
{
    return engine.getChildProperty(mainwin, "inCursorX", "value") + "," +
           engine.getChildProperty(mainwin, "inCursorY", "value") + "," +
           engine.getChildProperty(mainwin, "inCursorZ", "value");
}

//=== Load the main image
openMainImage("MRIcrop-orig.gipl.gz");

//=== Turn on linked zoom so that the common zoom level can be read back
//=== (it is a saved preference, so remember the user's setting)
var linkedZoomBefore = engine.getChildProperty(mainwin, "chkLinkedZoom", "checked");
engine.setChildProperty(mainwin, "chkLinkedZoom", "checked", true);
engine.sleep(500);

//=== Set the zoom to a level on the series and step up and down from it
engine.setChildProperty(mainwin, "inZoom", "value", 3);
engine.sleep(500);
engine.trigger("actionZoomIn");
engine.sleep(300);
engine.validateValue(getCommonZoom(), 4, 1e-3);
engine.trigger("actionZoomIn");
engine.sleep(300);
engine.validateValue(getCommonZoom(), 5, 1e-3);
engine.trigger("actionZoomOut");
engine.trigger("actionZoomOut");
engine.trigger("actionZoomOut");
engine.sleep(300);
engine.validateValue(getCommonZoom(), 2.5, 1e-3);

//=== Ctrl+arrow keys pan the view and leave the cursor alone, plain arrow
//=== keys still move the cursor
var panel = engine.findChild(mainwin, "panel0");
var canvas = engine.findChild(panel, "sliceViewCanvas");
var before = getCursor();
engine.postKeyEvent(canvas, "Ctrl+Right");
engine.postKeyEvent(canvas, "Ctrl+Shift+Up");
engine.sleep(300);
engine.validateValue(getCursor(), before);
engine.postKeyEvent(canvas, "Right");
engine.sleep(300);
if (getCursor() == before)
    engine.testFailed("The Right arrow key should move the cursor");

//=== In polygon mode, the right button zooms and can also open a menu, which
//=== then gets the release of the button. Moving the mouse with no button down
//=== must not zoom after that, also after another click
engine.setProperty(canvas, "mouseTracking", true);
engine.trigger("actionPolygon");
engine.sleep(300);
engine.postMouseEvent(canvas, 0.5, 0.5, "press", "right");
engine.postMouseEvent(canvas, 0.5, 0.45, "move", "right");
engine.sleep(300);
var zoomed = getCommonZoom();
if (zoomed <= 2.5)
    engine.testFailed("Dragging with the right button should zoom in");
engine.postMouseEvent(canvas, 0.5, 0.4, "move", "");
engine.postMouseEvent(canvas, 0.5, 0.35, "move", "");
engine.sleep(300);
engine.validateValue(getCommonZoom(), zoomed, 1e-3);
engine.postMouseEvent(canvas, 0.45, 0.45, "click", "left");
engine.postMouseEvent(canvas, 0.5, 0.3, "move", "");
engine.sleep(300);
engine.validateValue(getCommonZoom(), zoomed, 1e-3);
engine.trigger("actionClearDrawing");
engine.trigger("actionCrosshair");
engine.sleep(300);

//=== Restore the user's linked zoom setting
engine.setChildProperty(mainwin, "chkLinkedZoom", "checked", linkedZoomBefore);
engine.sleep(500);
