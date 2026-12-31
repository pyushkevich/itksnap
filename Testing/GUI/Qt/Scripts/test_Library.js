function setCursor(x, y, z)
{
  engine.print("Setting cursor position to " + x + ", " + y + ", " + z);
  engine.setChildProperty(mainwin, "inCursorX", "value", x);
  engine.setChildProperty(mainwin, "inCursorY", "value", y);
  engine.setChildProperty(mainwin, "inCursorZ", "value", z);
  engine.sleep(200);
}
function setCursor4D(x, y, z, t)
{
    engine.print("Setting cursor position to " + x + ", " + y + ", " + z + ", " + t);
    engine.setChildProperty(mainwin, "inCursorX_4D", "value", x);
    engine.setChildProperty(mainwin, "inCursorY_4D", "value", y);
    engine.setChildProperty(mainwin, "inCursorZ_4D", "value", z);
    engine.setChildProperty(mainwin, "inCursorT_4D", "value", t);
    engine.sleep(200);
}

function openMainImage(name)
{
    //=== Opening 'Open Main' Dialog
    engine.trigger("actionOpenMain");
    engine.sleep(2000);

    //=== Entering Filename
    var dialog = engine.findChild(mainwin, "wizImageIO");
    engine.setChildProperty(dialog, "inFilename", "text", datadir + "/" + name);

    //=== Pressing the 'next' button
    engine.clickChild(dialog, "qt_wizard_commit");
    engine.sleep(1000);

    //=== Pressing the 'finish' button
    engine.clickChild(dialog, "qt_wizard_finish");
    engine.sleep(1000);
}

function openOverlay(name)
{
    //=== Opening 'Add Image' (overlay) Dialog
    engine.trigger("actionAdd_Overlay");
    engine.sleep(2000);

    //=== Entering Filename
    var dialog = engine.findChild(mainwin, "wizImageIO");
    engine.setChildProperty(dialog, "inFilename", "text", datadir + "/" + name);

    //=== Pressing the 'next' button (this loads the image)
    engine.clickChild(dialog, "qt_wizard_commit");
    engine.sleep(1000);

    //=== Keeping the default on the 'How should the image be displayed' page
    engine.invoke(dialog, "next");
    engine.sleep(1000);

    //=== Pressing the 'finish' button
    engine.clickChild(dialog, "qt_wizard_finish");
    engine.sleep(1000);
}

function openMesh(name)
{
    //=== Opening 'Open Mesh' Dialog
    engine.trigger("actionAddMesh");
    engine.sleep(2000);

    //=== Entering Filename
    var dialog = engine.findChild(mainwin, "wizMeshImport");
    engine.print("file path=" + datadir + "/" + name);
    engine.setChildProperty(dialog, "inFilename", "text", datadir + "/" + name);
    engine.sleep(1000);

    //=== Pressing the 'finish' button
    engine.clickChild(dialog, "qt_wizard_finish");
    engine.sleep(1000);

    //=== Pressing the 'OK' button
    msgbox = engine.findChild(dialog, "msgboxNewLayer");
    engine.clickChild(msgbox, "btnOK");
    engine.sleep(1000);
}

function openWorkspace(name)
{
    //=== Opening 'Open Workspace' dialog
    engine.trigger("actionOpenWorkspace");
    engine.sleep(2000);

    //=== Entering workspace filename
    var dialog = engine.findChild(mainwin, "dlgSimpleFile");
    engine.setChildProperty(dialog, "inFilename", "text", datadir + "/" + name);

    //=== Accepting text
    engine.invoke(dialog, "accept");
    engine.sleep(4000);
}
function enterSnakeMode(pos_x, pos_y, pos_z, size_x, size_y, size_z)
{
    //=== Entering snake mode
    engine.trigger("actionSnake");

    var roipanel = engine.findChild(mainwin, "pageSnakeTool");

    //=== Setting ROI position
    engine.setChildProperty(roipanel, "inIndexX", "value", pos_x);
    engine.setChildProperty(roipanel, "inIndexY", "value", pos_y);
    engine.setChildProperty(roipanel, "inIndexZ", "value", pos_z);

    //=== Setting ROI size
    engine.setChildProperty(roipanel, "inSizeX", "value", size_x);
    engine.setChildProperty(roipanel, "inSizeY", "value", size_y);
    engine.setChildProperty(roipanel, "inSizeZ", "value", size_z);

    //=== Pushing the Segment3D button
    engine.clickChild(roipanel, "btnAuto");
    engine.sleep(2000);
}
function enterSnakeModeFullROI()
{
    //=== Entering snake mode
    engine.trigger("actionSnake");

    var roipanel = engine.findChild(mainwin, "pageSnakeTool");

    //=== Resetting ROI
    engine.clickChild(roipanel, "btnResetROI");

    //=== Pushing the Segment3D button
    engine.clickChild(roipanel, "btnAuto");
    engine.sleep(2000);
}
function readVoxelIntensity(layer_row)
{
    var voxtable = engine.findChild(mainwin, "tableVoxelUnderCursor");
    value = engine.tableItemText(voxtable, layer_row, 1);

    return value;
}
function setForegroundLabel(label_text)
{
    var combo = engine.findChild(mainwin,"inForeLabel");
    var index = engine.findItemRow(combo,label_text);
    engine.print("Setting foreground label to " + label_text + " at pos " + index)
    engine.callMethod(combo, "setCurrentIndex", [index]);
}
function setBackgroundLabel(label_text)
{
    var combo = engine.findChild(mainwin,"inBackLabel");
    var index = engine.findItemRow(combo,label_text);
    engine.print("Setting background label to " + label_text + " at pos " + index)
    engine.callMethod(combo, "setCurrentIndex", [index]);
}
function resetLabels(leave_open = false)
{
    //=== Open Label Editor dialog
    engine.trigger("actionLabel_Editor");
    engine.sleep(1000);

    var dialog = engine.findChild(mainwin, "LabelEditorDialog");
    engine.trigger("actionResetLabels", dialog);

    //=== Close the dialog
    if (!leave_open)
      engine.close(dialog);
}
function openSegmentation(name)
{
    //=== Opening 'Open Segmentation' Dialog (replaces the current segmentation set)
    engine.trigger("actionLoad_from_Image");
    engine.sleep(2000);

    //=== Entering Filename
    var dialog = engine.findChild(mainwin, "wizImageIO");
    engine.setChildProperty(dialog, "inFilename", "text", datadir + "/" + name);

    //=== Pressing the 'next' button
    engine.clickChild(dialog, "qt_wizard_commit");
    engine.sleep(1000);

    //=== Pressing the 'finish' button
    engine.clickChild(dialog, "qt_wizard_finish");
    engine.sleep(2500);
}
function openAdditionalSegmentation(name)
{
    //=== Opening 'Add Segmentation > Open' Dialog
    engine.trigger("actionAddSegmentation_Open");
    engine.sleep(2000);

    //=== Entering Filename
    var dialog = engine.findChild(mainwin, "wizImageIO");
    engine.setChildProperty(dialog, "inFilename", "text", datadir + "/" + name);

    //=== Pressing the 'next' button
    engine.clickChild(dialog, "qt_wizard_commit");
    engine.sleep(1000);

    //=== Pressing the 'finish' button
    engine.clickChild(dialog, "qt_wizard_finish");
    engine.sleep(2500);
}
function loadLabelDescriptions(name)
{
    //=== Opening 'Import Label Descriptions' dialog
    engine.trigger("actionLoadLabels");
    engine.sleep(1000);

    var dialog = engine.findChild(mainwin, "dlgSimpleFile");
    engine.setChildProperty(dialog, "inFilename", "text", datadir + "/" + name);

    //=== Accepting
    engine.invoke(dialog, "accept");
    engine.sleep(500);
}
function getLayerResolutionInfo(rowObjectName)
{
    //=== Open the Layer Inspector and select the given row
    engine.trigger("actionLayerInspector");
    engine.sleep(500);

    var dlg = engine.findChild(mainwin, "dlgLayerInspector");
    var row = engine.findChild(dlg, rowObjectName);
    engine.setProperty(row, "selected", true);
    engine.sleep(500);

    //=== Switch to the Info tab
    engine.callChildMethod(dlg, "tabWidget", "setCurrentWidget", [engine.findChild(dlg, "cmpInfo")]);
    engine.sleep(500);

    var info = {
        spacingX: parseFloat(engine.getChildProperty(dlg, "outSpacingX", "text")),
        spacingY: parseFloat(engine.getChildProperty(dlg, "outSpacingY", "text")),
        spacingZ: parseFloat(engine.getChildProperty(dlg, "outSpacingZ", "text")),
        dimX: engine.getChildProperty(dlg, "outDimX", "text"),
        dimY: engine.getChildProperty(dlg, "outDimY", "text"),
        dimZ: engine.getChildProperty(dlg, "outDimZ", "text"),
        orientation: engine.getChildProperty(dlg, "outRAI", "text")
    };

    //=== Close the inspector dialog
    engine.invoke(dlg, "close");
    return info;
}
function updateMeshAndCheck()
{
    //=== Click the 3D pane's 'Update' button and confirm the mesh is no longer dirty
    var btn = engine.findChild(mainwin, "btnUpdateMesh");
    engine.click(btn);
    engine.sleep(3000);
    engine.validateProperty(btn, "enabled", false);
}
function waitForMainImage(timeout_sec = 60)
{
    // For tests where ITK-SNAP was started with images on the command line
    // (e.g. URLs that are downloaded after the event loop starts): wait until
    // the main image has been loaded, i.e. saving a segmentation is possible
    var action = engine.findChild(mainwin, "actionSaveSegmentation");
    for (var i = 0; i < timeout_sec * 2; i++)
    {
        if (engine.getProperty(action, "enabled"))
            return;
        engine.sleep(500);
    }
    engine.testFailed("Timed out waiting for the main image to load");
}
function takeScreenshot(filename, widget)
{
    // Save a screenshot of the current window (the active dialog, if any, else
    // the main window), or of a specific widget, to filename (e.g. a .png).
    // Relative paths are resolved against the current directory. Pauses first
    // so that pending updates are drawn. Returns the saved file's path.
    engine.sleep(250);
    var path = (widget === undefined) ? engine.screenshot(filename)
                                      : engine.screenshot(filename, widget);
    engine.print("Saved screenshot: " + path);
    return path;
}
// Functions for tests that use the mouse in a slice view. Positions are
// [x, y], relative to the size of the canvas, with y pointing down
function sliceCanvas(panel)
{
    return engine.findChild(engine.findChild(mainwin, panel), "sliceViewCanvas");
}
function mouseClick(canvas, p, button)
{
    engine.postMouseEvent(canvas, p[0], p[1], "click", button);
    engine.sleep(300);
}
function mouseHover(canvas, p)
{
    // The view follows the mouse after it enters, as a real mouse would
    engine.postMouseEvent(canvas, p[0], p[1], "enter", "");
    engine.postMouseEvent(canvas, p[0], p[1], "move", "");
    engine.sleep(100);
}
function mouseDrag(canvas, points, button)
{
    // Press at the first point, move through the others, release at the last
    var last = points[points.length - 1];
    engine.postMouseEvent(canvas, points[0][0], points[0][1], "press", button);
    for (var i = 1; i < points.length; i++)
        engine.postMouseEvent(canvas, points[i][0], points[i][1], "move", button);
    engine.postMouseEvent(canvas, last[0], last[1], "release", button);
    engine.sleep(400);
}
function cursorPosition()
{
    return [engine.getChildProperty(mainwin, "inCursorX", "value"),
            engine.getChildProperty(mainwin, "inCursorY", "value"),
            engine.getChildProperty(mainwin, "inCursorZ", "value")];
}
function voxelAt(canvas, p)
{
    // The voxel at a point, found by clicking there in crosshairs mode
    engine.trigger("actionCrosshair");
    engine.sleep(200);
    mouseClick(canvas, p, "left");
    return cursorPosition();
}
function labelAt(canvas, p)
{
    voxelAt(canvas, p);
    return engine.getChildProperty(mainwin, "outLabelText", "text");
}
function validateNear(actual, expected, tolerance)
{
    // Compare voxels, which may differ a little when the mouse is near an edge
    for (var i = 0; i < expected.length; i++)
        engine.validateValue(actual[i], expected[i], tolerance);
}
