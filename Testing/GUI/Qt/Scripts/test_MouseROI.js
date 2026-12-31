// Read the function library
include("Library");

// Test of dragging the snake region of interest in a slice view: an edge is
// moved by dragging it, and the whole region by dragging inside of it. We put
// an edge at the voxel under one point and drag it to another point.

openMainImage("MRIcrop-orig.gipl.gz");
var canvas = sliceCanvas("panel0");
var A = [0.4, 0.4], B = [0.6, 0.6];
var atA = voxelAt(canvas, A), atB = voxelAt(canvas, B);
var AX = ["X", "Y", "Z"], h = voxelAt(canvas, [B[0], A[1]]);
var ih = (h[0] != atA[0]) ? 0 : (h[1] != atA[1]) ? 1 : 2;
var iv = (h[0] != atB[0]) ? 0 : (h[1] != atB[1]) ? 1 : 2;
engine.print("Across is " + AX[ih] + ", down is " + AX[iv] + ", from " + atA + " to " + atB);

engine.trigger("actionSnake");
engine.sleep(500);
var roi = engine.findChild(mainwin, "pageSnakeTool");
function get(name, i) { return engine.getChildProperty(roi, name + AX[i], "value"); }
function set(name, i, v) { engine.setChildProperty(roi, name + AX[i], "value", v); engine.sleep(300); }
// First and last voxel of the region along an axis
function range(i) { return [get("inIndex", i), get("inIndex", i) + get("inSize", i) - 1]; }
function setRange(i, a, b)
{
    set("inSize", i, 1);
    set("inIndex", i, Math.min(a, b));
    set("inSize", i, Math.abs(b - a) + 1);
    engine.validateValue(range(i).join(), [Math.min(a, b), Math.max(a, b)].join());
}
engine.clickChild(roi, "btnResetROI");
engine.sleep(500);

//=== The region is between the two points. Drag its corner at B halfway to A
setRange(ih, atA[ih], atB[ih]);
setRange(iv, atA[iv], atB[iv]);
var mid = voxelAt(canvas, [0.5, 0.5]);
engine.trigger("actionSnake");
engine.sleep(300);
mouseHover(canvas, B);
mouseDrag(canvas, [B, [0.55, 0.55], [0.5, 0.5]], "left");
[ih, iv].forEach(function(i) {
    engine.print(AX[i] + " range " + range(i));
    validateNear(range(i), [Math.min(atA[i], mid[i]), Math.max(atA[i], mid[i])], 2);
});

//=== Drag the whole region from its middle, which keeps its size. The region is
//=== made larger again first, so that the middle is not close to an edge
setRange(ih, atA[ih], atB[ih]);
setRange(iv, atA[iv], atB[iv]);
var before = [range(ih), range(iv)];
mouseDrag(canvas, [[0.5, 0.5], [0.55, 0.5], [0.6, 0.5]], "left");
var after = [range(ih), range(iv)];
engine.print("Before " + before.join(" / ") + ", after " + after.join(" / "));
validateNear(after[1], before[1], 0);
engine.validateValue(after[0][1] - after[0][0], before[0][1] - before[0][0], 1);
engine.validateValue(after[0][0] - before[0][0], mid[ih] - atA[ih], 2);

//=== A click outside of the region goes to the crosshairs
mouseClick(canvas, [0.45, 0.7], "left");
var moved = cursorPosition();
engine.validateValue(moved.join() != mid.join(), true);
engine.print("Test MouseROI completed");
