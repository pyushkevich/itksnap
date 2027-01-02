// Read the function library
include("Library");

// Test of Option+click (Alt+click elsewhere) in the slice views. The tooltips
// of the zoom, polygon, paintbrush, snake and annotation modes say that it
// places and moves the 3D cursor, and it should do that without painting or
// starting a polygon, also when the mouse is dragged. In crosshair mode it
// pans instead, so the cursor should stay put there

var panel = null, canvas = null;

function click(p, button)
{
  engine.postMouseEvent(canvas, p[0], p[1], "click", button);
  engine.sleep(300);
}

function getCursor()
{
  return engine.getChildProperty(mainwin, "inCursorX", "value") + "," +
         engine.getChildProperty(mainwin, "inCursorY", "value") + "," +
         engine.getChildProperty(mainwin, "inCursorZ", "value");
}

function setMode(mode)
{
  engine.trigger(mode);
  engine.sleep(500);
}

// Move the cursor to a point with a plain click in crosshair mode, and return
// the cursor position and the label there
function goTo(p)
{
  setMode("actionCrosshair");
  click(p, "left");
  return [getCursor(), engine.getChildProperty(mainwin, "outLabelText", "text")];
}

//=== Load the image and the segmentation
openMainImage("MRIcrop-orig.gipl.gz");
openSegmentation("MRIcrop-seg.gipl.gz");
panel = engine.findChild(mainwin, "panel0");
canvas = engine.findChild(panel, "sliceViewCanvas");

//=== Two points on background, starting from the middle so they are inside
//=== the image (window sizes differ between platforms)
var cands = [];
for (var x = 0.2; x < 0.81; x += 0.1)
  for (var y = 0.2; y < 0.81; y += 0.1)
    cands.push([x, y]);
cands.sort(function(a, b) {
  return Math.hypot(a[0] - 0.5, a[1] - 0.5) - Math.hypot(b[0] - 0.5, b[1] - 0.5);
});
var A = null, B = null, cursorA = null, cursorB = null;
for (var i = 0; i < cands.length && B === null; i++)
{
  var here = goTo(cands[i]);
  if (here[1] != "Clear Label")
    continue;
  if (A === null) { A = cands[i]; cursorA = here[0]; }
  else if (here[0] != cursorA) { B = cands[i]; cursorB = here[0]; }
}
engine.print("Background at " + A + " (" + cursorA + ") and " + B + " (" + cursorB + ")");
if (A === null || B === null)
  engine.testFailed("could not find two background points in the slice view");
setForegroundLabel("Label 1");

//=== In crosshair mode, the cursor moves when the button is pressed. It should
//=== not wait for the release, or go to the place of the last click first
goTo(A);
engine.postMouseEvent(canvas, B[0], B[1], "press", "left");
engine.sleep(300);
engine.validateValue(getCursor(), cursorB);
engine.postMouseEvent(canvas, B[0], B[1], "release", "left");
engine.sleep(300);
engine.validateValue(getCursor(), cursorB);

//=== In each mode, Option+click at B moves the cursor there from A
var modes = ["actionZoomPan", "actionPaintbrush", "actionPolygon", "actionSnake", "actionAnnotation"];
for (var i = 0; i < modes.length; i++)
{
  engine.print("Mode " + modes[i]);
  goTo(A);
  setMode(modes[i]);
  click(B, "alt+left");
  engine.validateValue(getCursor(), cursorB);

  //=== No polygon was started
  if (modes[i] == "actionPolygon")
    engine.validateValue(engine.getChildProperty(panel, "btnUndoLast", "enabled"), false);
}

//=== Dragging with Option held moves the cursor along, and doesn't paint
goTo(A);
setMode("actionPaintbrush");
engine.postMouseEvent(canvas, A[0], A[1], "press", "alt+left");
engine.postMouseEvent(canvas, (A[0] + B[0]) / 2, (A[1] + B[1]) / 2, "move", "alt+left");
engine.postMouseEvent(canvas, B[0], B[1], "move", "alt+left");
engine.postMouseEvent(canvas, B[0], B[1], "release", "alt+left");
engine.sleep(500);
engine.validateValue(getCursor(), cursorB);

//=== Nothing was painted at either point
engine.validateValue(goTo(A)[1], "Clear Label");
engine.validateValue(goTo(B)[1], "Clear Label");

//=== A plain click in the paintbrush does paint (so the check above means something)
setMode("actionPaintbrush");
click(B, "left");
engine.validateValue(goTo(B)[1], "Label 1");

//=== In crosshair mode, Option+click pans, and the cursor stays put
goTo(A);
click(B, "alt+left");
engine.validateValue(getCursor(), cursorA);

//=== Done
engine.print("Test OptionClickCursor completed");
