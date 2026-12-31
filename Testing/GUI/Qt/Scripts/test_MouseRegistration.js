// Read the function library
include("Library");

// Test of registering by hand in a slice view: dragging the moving image
// translates it, and dragging the ring around the center of rotation rotates
// it. Over the other images, the mouse moves the cursor.

openMainImage("MRIcrop-orig.gipl.gz");
openOverlay("MRIcrop-orig.gipl.gz");
var canvas = sliceCanvas("panel0");

//=== Show the overlay large (the thumbnails are on the right, from the top)
var thumbs = [[0.92, 0.1], [0.92, 0.3]];
mouseClick(canvas, thumbs[1], "left");
var A = [0.3, 0.35], B = [0.4, 0.45];
var atA = voxelAt(canvas, A), atB = voxelAt(canvas, B), cursor = cursorPosition();

engine.trigger("actionRegistration");
engine.sleep(1000);
var panel = engine.findChild(mainwin, "RegistrationDialog");
engine.setChildProperty(panel, "tabAutoManual", "currentIndex", 1);
if (!engine.getChildProperty(panel, "btnInteractiveTool", "checked"))
    engine.clickChild(panel, "btnInteractiveTool");
engine.sleep(500);
function get(name)
{
    return ["X", "Y", "Z"].map(function(a) { return engine.getChildProperty(panel, name + a, "value"); });
}
function changed(v) { return v.filter(function(x) { return Math.abs(x) > 1e-3; }).length; }
engine.print("Interactive tool on: " + engine.getChildProperty(panel, "btnInteractiveTool", "checked") +
             ", moving layer: " + engine.getChildProperty(panel, "inMovingLayer", "currentText"));
engine.validateValue(changed(get("inTran")) + changed(get("inRot")), 0);

//=== A drag translates along the two axes of the view
mouseHover(canvas, A);
mouseDrag(canvas, [A, [0.35, 0.4], B], "left");
engine.print("From " + atA + " to " + atB + ", translation " + get("inTran") + ", rotation " + get("inRot") +
             ", cursor from " + cursor + " to " + cursorPosition());
engine.validateValue(changed(get("inTran")), 2);
engine.validateValue(changed(get("inRot")), 0);
validateNear(cursorPosition(), cursor, 0);

//=== Look for the ring to the right of the middle, and drag it down
var rotated = 0;
for (var x = 0.44; x < 0.8 && !rotated; x += 0.01)
{
    mouseHover(canvas, [x, 0.5]);
    mouseDrag(canvas, [[x, 0.5], [x, 0.53], [x, 0.56]], "left");
    rotated = changed(get("inRot"));
}
engine.print("Ring at " + x + ", rotation " + get("inRot"));
engine.validateValue(rotated, 1);

//=== With the main image shown large, a click moves the cursor instead
var tran = get("inTran").join();
mouseClick(canvas, thumbs[0], "left");
mouseHover(canvas, A);
mouseClick(canvas, A, "left");
var clicked = cursorPosition();
engine.validateValue(get("inTran").join(), tran);

//=== The cursor should be where the crosshairs mode puts it for the same click
// (we click there again rather than use the voxel from the start of the test,
// since the registration panel can change the size of the slice view)
engine.validateValue(clicked.join() != cursor.join(), true);
voxelAt(canvas, B);
validateNear(voxelAt(canvas, A), clicked, 0);
engine.print("Test MouseRegistration completed");
