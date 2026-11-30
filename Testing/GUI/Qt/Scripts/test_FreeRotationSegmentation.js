// Read the function library
include("Library");

// Test of a segmentation in Image Free Rotation mode (#176). The same image is
// loaded as the main image and as the segmentation, so wherever the
// segmentation is drawn in the right place, the label under the cursor is the
// same as the intensity under the cursor. In 4.4 and 4.6.0, a segmentation
// loaded while the main image was rotated was not rotated with it until the
// rotation was changed again. Also, the label under the cursor was read from
// the segmentation without its rotation.

// A few cursor positions, away from the center (the center of rotation)
var points = [[30, 50, 30], [50, 60, 36], [39, 40, 28], [45, 70, 40], [25, 65, 20]];

function readLabel()
{
    return engine.getChildProperty(mainwin, "outLabelId", "value");
}

// Intensities at the points, for comparing before and after rotating
function readIntensities()
{
    var values = [];
    for (var i = 0; i < points.length; i++)
    {
        setCursor(points[i][0], points[i][1], points[i][2]);
        values.push(Number(readVoxelIntensity(0)));
    }
    return values;
}

// The label under the cursor should match the intensity at all the points.
// The main image is interpolated and the segmentation is not, so we allow
// for a small difference
function validateLabelsMatchImage(what)
{
    for (var i = 0; i < points.length; i++)
    {
        setCursor(points[i][0], points[i][1], points[i][2]);
        var intensity = Number(readVoxelIntensity(0));
        var label = Number(readLabel());
        engine.print(what + ", " + points[i] + ": intensity " + intensity + ", label " + label);
        if (Math.abs(intensity - label) > 5)
            engine.testFailed(what + ": at " + points[i] + " the label under the cursor is " + label +
                              " but the intensity is " + intensity);
    }
}

// At least some intensities should be different from the unrotated ones,
// otherwise the test would not show anything
function validateRotated(unrotated, what)
{
    var rotated = readIntensities();
    var n_changed = 0;
    for (var i = 0; i < points.length; i++)
        if (Math.abs(rotated[i] - unrotated[i]) > 5)
            n_changed++;
    engine.print(what + ": " + n_changed + " of " + points.length + " intensities changed");
    if (n_changed < 3)
        engine.testFailed(what + ": the image does not seem to be rotated");
}

//=== Load the main image and read the intensities before any rotation
openMainImage("MRIcrop-orig.gipl.gz");
var unrotated = readIntensities();

//=== Rotate the main image in free rotation mode
engine.trigger("actionFree_Rotation_Mode");
engine.sleep(1000);
var regpanel = engine.findChild(mainwin, "RegistrationDialog");
engine.setChildProperty(regpanel, "tabAutoManual", "currentIndex", 1);
engine.setChildProperty(regpanel, "inRotX", "value", 90.0);
engine.sleep(1000);
validateRotated(unrotated, "Rotated 90 degrees");

//=== Load the segmentation while rotated. It should be rotated right away
openSegmentation("MRIcrop-orig.gipl.gz");
validateLabelsMatchImage("Segmentation loaded while rotated");

//=== Keep rotating, by a less round angle
engine.setChildProperty(regpanel, "inRotZ", "value", 30.0);
engine.sleep(1000);
validateRotated(unrotated, "Rotated again");
validateLabelsMatchImage("Rotated again");

//=== Reset to Identity undoes the rotation of both
engine.clickChild(regpanel, "pushButton_2");
engine.sleep(1000);
validateLabelsMatchImage("Rotation undone");
var restored = readIntensities();
for (var i = 0; i < points.length; i++)
    engine.validateValue(restored[i], unrotated[i]);
