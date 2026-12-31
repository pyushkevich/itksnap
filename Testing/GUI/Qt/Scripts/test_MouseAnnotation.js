// Read the function library
include("Library");

// Test of drawing annotations with the mouse: rulers by dragging or with two
// clicks, text annotations with their prompt, and selecting, moving and
// deleting annotations.

openMainImage("MRIcrop-orig.gipl.gz");
var panel = engine.findChild(mainwin, "panel0"), canvas = sliceCanvas("panel0");
var A = [0.4, 0.4], M = [0.5, 0.4], B = [0.6, 0.4];
var start = voxelAt(canvas, A);
engine.trigger("actionAnnotation");
engine.sleep(500);
var tools = engine.findChild(mainwin, "pageAnnotationTool");

function tool(button)
{
    engine.setChildProperty(tools, button, "checked", true);
    engine.sleep(300);
}
function anySelected() { return engine.getChildProperty(panel, "btnAnnotationDeleteSelected", "enabled"); }
function anyExist() { return engine.getChildProperty(panel, "btnAnnotationNext", "enabled"); }
function drawing() { return engine.getChildProperty(panel, "pageAnnotateLineActive", "visible"); }
function deleteAt(p)
{
    // Select what is at a point and delete it
    tool("btnSelect");
    mouseClick(canvas, p, "left");
    engine.validateValue(anySelected(), true);
    engine.trigger("actionAnnotationDelete", panel);
    engine.sleep(300);
}
function answerText(text, accept)
{
    var dialog = engine.activeDialog();
    if (!dialog)
        engine.testFailed("No prompt for the annotation text");
    engine.typeText(dialog, text);
    engine.invoke(dialog, accept ? "accept" : "reject");
    engine.sleep(500);
}

//=== A ruler drawn in one drag
engine.validateValue(anyExist(), false);
tool("btnRuler");
mouseDrag(canvas, [A, M, B], "left");
engine.validateValue(drawing(), false);
engine.validateValue(anyExist(), true);

//=== Select it, drag it down, and check that it is there and not where it was
tool("btnSelect");
mouseClick(canvas, [0.5, 0.7], "left");
engine.validateValue(anySelected(), false);
mouseDrag(canvas, [M, [0.5, 0.5], [0.5, 0.55]], "left");
engine.validateValue(anySelected(), true);
mouseClick(canvas, M, "left");
engine.validateValue(anySelected(), false);
deleteAt([0.5, 0.55]);
engine.validateValue(anyExist(), false);

//=== A ruler drawn with two clicks
tool("btnRuler");
mouseClick(canvas, A, "left");
engine.validateValue(drawing(), true);
mouseHover(canvas, M);
mouseClick(canvas, B, "left");
engine.validateValue(drawing(), false);
engine.validateValue(anyExist(), true);
deleteAt(M);
engine.validateValue(anyExist(), false);

//=== A text annotation is made when the prompt is accepted, and not when it
//=== is cancelled or left empty
tool("btnText");
mouseDrag(canvas, [A, M, B], "left");
answerText("lesion", false);
engine.validateValue(anyExist(), false);
mouseDrag(canvas, [A, M, B], "left");
answerText("", true);
engine.validateValue(anyExist(), false);
mouseDrag(canvas, [A, M, B], "left");
answerText("lesion", true);
engine.validateValue(anyExist(), true);
deleteAt(A);
engine.validateValue(anyExist(), false);

//=== The cursor has not moved
validateNear(cursorPosition(), start, 0);
engine.print("Test MouseAnnotation completed");
