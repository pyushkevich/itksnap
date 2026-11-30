// Read the function library
include("Library");

// Test of picking labels by clicking in a slice view (#208): Ctrl+click (Cmd
// on the Mac) picks the active label and Ctrl+Shift+click the paint over
// label, in the crosshair, paintbrush and polygon modes. A pick should not
// move the cursor, paint or add a polygon point, and should say what it did.
// The cycling and other details are checked by the LabelPicking model test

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

function getActiveLabel()
{
  return engine.getChildProperty(mainwin, "inForeLabel", "currentText");
}

function getPaintOver()
{
  return engine.getChildProperty(mainwin, "inBackLabel", "currentText");
}

function getMessage()
{
  var row = engine.findChild(engine.findChild(mainwin, "progressReport"), "label-pick");
  return row ? engine.getChildProperty(row, "textLabel", "text") : "";
}

// The label at a point, found by moving the cursor there
function getLabelAt(p)
{
  engine.trigger("actionCrosshair");
  engine.sleep(300);
  click(p, "left");
  return engine.getChildProperty(mainwin, "outLabelText", "text");
}

function setMode(mode)
{
  engine.trigger(mode);
  engine.sleep(500);
}

//=== Load the image and the segmentation
openMainImage("MRIcrop-orig.gipl.gz");
openSegmentation("MRIcrop-seg.gipl.gz");
panel = engine.findChild(mainwin, "panel0");
canvas = engine.findChild(panel, "sliceViewCanvas");

//=== Find a point on a label and a point on background. Window sizes differ
//=== between platforms, so we look for them rather than fix them, starting
//=== from the middle so the background point is inside the image. We start
//=== each mode with label 1 active, so we look for another label
var cands = [];
for (var x = 0.2; x < 0.81; x += 0.1)
  for (var y = 0.2; y < 0.81; y += 0.1)
    cands.push([x, y]);
cands.sort(function(a, b) {
  return Math.hypot(a[0] - 0.5, a[1] - 0.5) - Math.hypot(b[0] - 0.5, b[1] - 0.5);
});
var P = null, B = null, PL = null;
for (var i = 0; i < cands.length && (P === null || B === null); i++)
{
  var label = getLabelAt(cands[i]);
  if (label != "Clear Label" && label != "Label 1" && P === null) { P = cands[i]; PL = label; }
  if (label == "Clear Label" && B === null) { B = cands[i]; }
}
engine.print("Label " + PL + " at " + P + ", background at " + B);
if (P === null || B === null)
  engine.testFailed("could not find a label and background in the slice view");

var modes = ["actionCrosshair", "actionPaintbrush", "actionPolygon"];
for (var i = 0; i < modes.length; i++)
{
  engine.print("Mode " + modes[i]);

  // Put the cursor on background, and remember where it is
  getLabelAt(B);
  setForegroundLabel("Label 1");
  setMode(modes[i]);
  var cursor = getCursor();

  //=== Pick the active label on a label and on background
  click(P, "ctrl+left");
  engine.validateValue(getActiveLabel(), PL);
  engine.validateValue(getMessage(), "Active label: " + PL);
  click(B, "ctrl+left");
  engine.validateValue(getActiveLabel(), "Clear Label");
  engine.validateValue(getMessage(), "Active label: Clear Label");

  //=== Pick the paint over label on a label, and go to all labels on background
  click(P, "ctrl+shift+left");
  engine.validateValue(getPaintOver(), PL);
  engine.validateValue(getMessage(), "Paint over: " + PL);
  click(B, "ctrl+shift+left");
  engine.validateValue(getPaintOver(), "All labels");
  engine.validateValue(getMessage(), "Paint over: All labels");

  //=== Picking the paint over label as the active label changes the paint over label
  click(P, "ctrl+shift+left");
  click(P, "ctrl+left");
  engine.validateValue(getPaintOver(), "All labels");
  engine.validateValue(getMessage(), "Active label: " + PL + ", paint over: All labels");

  //=== The cursor has not moved
  engine.validateValue(getCursor(), cursor);

  //=== No polygon was started
  if (modes[i] == "actionPolygon")
    engine.validateValue(engine.getChildProperty(panel, "btnUndoLast", "enabled"), false);

  //=== Nothing was painted
  engine.validateValue(getLabelAt(P), PL);
  engine.validateValue(getLabelAt(B), "Clear Label");
}

//=== A plain click in polygon mode does add a point (so the check above means something)
setMode("actionPolygon");
click(P, "left");
engine.validateValue(engine.getChildProperty(panel, "btnUndoLast", "enabled"), true);
engine.trigger("actionClearDrawing", panel);
engine.sleep(300);

//=== In crosshair mode, Ctrl+drag still zooms and does not pick. Linked zoom
//=== is turned on so that we can read the zoom level (it is a saved preference,
//=== so we put the user's setting back after)
setMode("actionCrosshair");
setForegroundLabel("Label 1");
var linkedZoomBefore = engine.getChildProperty(mainwin, "chkLinkedZoom", "checked");
engine.setChildProperty(mainwin, "chkLinkedZoom", "checked", true);
engine.sleep(500);
var zoom = engine.getChildProperty(mainwin, "inZoom", "value");
engine.postMouseEvent(canvas, P[0], P[1], "press", "ctrl+left");
engine.postMouseEvent(canvas, P[0], P[1] + 0.05, "move", "ctrl+left");
engine.postMouseEvent(canvas, P[0], P[1] + 0.15, "move", "ctrl+left");
engine.postMouseEvent(canvas, P[0], P[1] + 0.15, "release", "ctrl+left");
engine.sleep(500);
var zoomAfter = engine.getChildProperty(mainwin, "inZoom", "value");
engine.print("Zoom before the drag " + zoom + ", after " + zoomAfter);
engine.validateValue(zoomAfter != zoom, true);
engine.validateValue(getActiveLabel(), "Label 1");
engine.setChildProperty(mainwin, "chkLinkedZoom", "checked", linkedZoomBefore);

//=== Done
engine.print("Test LabelPickingClicks completed");
