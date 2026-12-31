// Read the function library
include("Library");

// Test of the mouse wheel in a slice view: it goes through the slices, and
// with Shift, through the time points of a 4D image. MouseWheelComponents tests
// images with several components.

openWorkspace("img4d_11f_volren.itksnap");
var panel = engine.findChild(mainwin, "panel0"), canvas = sliceCanvas("panel0");
var C = [0.5, 0.5];
function slice() { return engine.getChildProperty(panel, "inSlicePosition", "value"); }
function time() { return engine.getChildProperty(mainwin, "inCursorT_4D", "value"); }
function wheel(steps, mods)
{
    engine.postWheelEvent(canvas, C[0], C[1], steps, mods);
    engine.sleep(300);
}
setCursor4D(15, 19, 20, 5);

//=== Slices, one per step. The time point stays
var s0 = slice();
wheel(1, "");
var s1 = slice();
engine.validateValue(Math.abs(s1 - s0), 1);
wheel(-1, "");
engine.validateValue(slice(), s0);
engine.validateValue(time(), 5);

//=== Time points, up to the first and last one. The slice stays
wheel(1, "shift");
engine.validateValue(time(), 6);
wheel(-2, "shift");
engine.validateValue(time(), 4);
wheel(-20, "shift");
engine.validateValue(time(), 1);
wheel(20, "shift");
engine.validateValue(time(), 11);
engine.validateValue(slice(), s0);

engine.print("Test MouseWheel completed");
