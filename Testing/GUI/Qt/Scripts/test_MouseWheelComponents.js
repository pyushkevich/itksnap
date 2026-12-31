// Read the function library
include("Library");

// Test of the mouse wheel with Shift over an image that shows one of its
// components at a time: it goes through the components, not the slices.

openWorkspace("img4d_11f_volren.itksnap");
var panel = engine.findChild(mainwin, "panel0"), canvas = sliceCanvas("panel0");
var C = [0.5, 0.5];
function slice() { return engine.getChildProperty(panel, "inSlicePosition", "value"); }
function wheel(steps, mods)
{
    engine.postWheelEvent(canvas, C[0], C[1], steps, mods);
    engine.sleep(300);
}

//=== Load the 4D image as an image with a component for each time point
engine.trigger("actionLayerInspector");
var inspector = engine.findChild(mainwin, "dlgLayerInspector");
var row = engine.findChild(inspector, "wgtRowDelegate_0000");
engine.setProperty(row, "selected", true);
engine.trigger("actionReloadAsMultiComponent", row);
engine.invoke(inspector, "close");
engine.sleep(1000);

// The actions of the display menu for one component are named "1/11", etc.
row = engine.findChild(inspector, "wgtRowDelegate_0000");
var n = 11;
function shown()
{
    for (var i = 1; i <= n; i++)
        if (engine.getChildProperty(row, i + "/" + n, "checked"))
            return i;
    return 0;
}
var s0 = slice();
engine.trigger("3/11", row);
engine.sleep(500);
engine.validateValue(shown(), 3);
wheel(1, "shift");
engine.validateValue(shown(), 4);
wheel(-20, "shift");
engine.validateValue(shown(), 1);
engine.validateValue(slice(), s0);
engine.print("Test MouseWheelComponents completed");
