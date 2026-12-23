// Read the function library
include("Library");

// Test of the shortcuts window (#327). The keys on the sheet are read from
// the actions that the rows of ShortcutsWindow.ui refer to by name. If an
// action is renamed or removed, its row is hidden and this test fails

function findShortcut(list, name)
{
    for (var i = 0; i < list.length; i++)
        if (list[i].indexOf(name + ": ") == 0)
            return list[i];
    return "";
}

//=== Show the shortcuts window
engine.trigger("actionShortcuts");
engine.sleep(500);
var win = engine.findChild(mainwin, "ShortcutsWindow");

//=== Every row that refers to an action must have found it
var unresolved = engine.getProperty(win, "unresolvedShortcuts");
if (unresolved.length > 0)
    engine.testFailed("Shortcuts not found: " + unresolved.join("; "));

//=== The sheet should have all of its rows
var list = engine.getProperty(win, "shortcutList");
engine.print("Shortcuts listed: " + list.length);
for (var i = 0; i < list.length; i++)
    engine.print("  " + list[i]);
if (list.length < 125)
    engine.testFailed("Only " + list.length + " shortcuts are listed");

//=== Check some keys that are the same on every platform
engine.validateValue(findShortcut(list, "SwitchPaintbrush"), "SwitchPaintbrush: Paintbrush = 4");
engine.validateValue(findShortcut(list, "LayersOpacity"), "LayersOpacity: Overlay opacity down / up = Q / E");
engine.validateValue(findShortcut(list, "LabelsPrev"), "LabelsPrev: Previous active label = < / ,");
engine.validateValue(findShortcut(list, "LabelsSelector"), "LabelsSelector: Open label selector = L");

//=== Keys of several actions drawn as one, and keys from buttons
var actual = findShortcut(list, "ZoomActual");
if (actual.indexOf("F, 1/2/4") < 0)
    engine.testFailed("Unexpected keys for actual size: " + actual);
var chase = findShortcut(list, "BrushChase");
if (chase.indexOf("B, C") < 0)
    engine.testFailed("Unexpected keys for cursor chase: " + chase);

//=== Go through the tabs
engine.setChildProperty(win, "tabWidget", "currentIndex", 1);
engine.sleep(300);
engine.setChildProperty(win, "tabWidget", "currentIndex", 2);
engine.sleep(300);

//=== Close the window
engine.close(win);
