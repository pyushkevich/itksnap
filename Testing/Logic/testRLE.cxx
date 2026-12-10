#include "RLEImageRegionIterator.h"
#include "RLERegionOfInterestImageFilter.h"
#include "RLERowPieces.h"
#include <functional>
#include <iostream>
#include <set>
#include <string>
#include <itkImageFileReader.h>
#include <itkImageFileWriter.h>
#include <itkTimeProbe.h>
#include "IRISSlicer.h"
#include "itkTestingComparisonImageFilter.h"

//using namespace std;

typedef itk::Image<short, 3> Seg3DImageType;
typedef itk::Image<short, 2> Seg2DImageType;

typedef RLEImage<short> shortRLEImage;
typedef itk::RegionOfInterestImageFilter<shortRLEImage, shortRLEImage> roiType;

Seg3DImageType::Pointer loadImage(const std::string filename)
{
    typedef itk::ImageFileReader<Seg3DImageType> SegReaderType;
    SegReaderType::Pointer sr = SegReaderType::New();
    sr->SetFileName(filename);
    sr->Update();
    return sr->GetOutput();
}

void writeImage(Seg2DImageType::Pointer image, const std::string filename, bool compress = true)
{
    typedef itk::ImageFileWriter<Seg2DImageType> SegWriterType;
    SegWriterType::Pointer sw = SegWriterType::New();
    sw->SetInput(image);
    sw->SetFileName(filename);
    sw->SetUseCompression(compress);
    sw->Update();
}

void writeImage(Seg3DImageType::Pointer image, const std::string filename, bool compress = true)
{
    typedef itk::ImageFileWriter<Seg3DImageType> SegWriterType;
    SegWriterType::Pointer sw = SegWriterType::New();
    sw->SetInput(image);
    sw->SetFileName(filename);
    sw->SetUseCompression(compress);
    sw->Update();
}

inline char axisToLetter(unsigned axis)
{
    if (axis == 0)
        return 'X';
    else if (axis == 1)
        return 'Y';
    else if (axis == 2)
        return 'Z';
    else
        return '?';
}

// Number of comparisons that found differences
static int nFailures = 0;

//invokes IRISSlicer<itk> and IRISSlicer<rle> and compares results
void testIRISSlicer(shortRLEImage::Pointer rleImage, Seg3DImageType::Pointer itkImage,
    unsigned sliceIndex, unsigned sliceAxis, unsigned lineAxis, unsigned pixelAxis,
    bool lineForward, bool pixelForward)
{
    itk::TimeProbe tp;
    std::cout << "Axes (slice/line/pixel): " << axisToLetter(sliceAxis) << '/'
        << axisToLetter(lineAxis) << '/' << axisToLetter(pixelAxis)  << std::endl;
    std::cout << "Slice index: " << sliceIndex << ".  Line forward: " << lineForward
        << ".  Pixel forward: " << pixelForward << std::endl;;

    std::cout << "IRISSlicer<rle>: "; tp.Start();
    typedef IRISSlicer<shortRLEImage, Seg2DImageType, shortRLEImage> slicerTypeRLE;
    slicerTypeRLE::Pointer roiRLE = slicerTypeRLE::New();
    roiRLE->SetInput(rleImage);
    roiRLE->SetSliceIndex(sliceIndex);
    roiRLE->SetSliceDirectionImageAxis(sliceAxis);
    roiRLE->SetLineDirectionImageAxis(lineAxis);
    roiRLE->SetPixelDirectionImageAxis(pixelAxis);
    roiRLE->SetLineTraverseForward(lineForward);
    roiRLE->SetPixelTraverseForward(pixelForward);
    roiRLE->Update();
    Seg2DImageType::Pointer sliceRLE = roiRLE->GetOutput();
    tp.Stop(); std::cout << tp.GetMean() * 1000 << " ms " << std::endl; tp.Reset();

    std::cout << "IRISSlicer<itk>: "; tp.Start();
    typedef IRISSlicer<Seg3DImageType, Seg2DImageType, Seg3DImageType> slicerTypeITK;
    slicerTypeITK::Pointer roiITK = slicerTypeITK::New();
    roiITK->SetInput(itkImage);
    roiITK->SetSliceIndex(sliceIndex);
    roiITK->SetSliceDirectionImageAxis(sliceAxis);
    roiITK->SetLineDirectionImageAxis(lineAxis);
    roiITK->SetPixelDirectionImageAxis(pixelAxis);
    roiITK->SetLineTraverseForward(lineForward);
    roiITK->SetPixelTraverseForward(pixelForward);
    roiITK->Update();
    Seg2DImageType::Pointer sliceITK = roiITK->GetOutput();
    tp.Stop(); std::cout << tp.GetMean() * 1000 << " ms " << std::endl; tp.Reset();

    // Now compare the two images
    typedef itk::Testing::ComparisonImageFilter< Seg2DImageType, Seg2DImageType > DiffType;
    DiffType::Pointer diff = DiffType::New();
    diff->SetValidInput(sliceITK);
    diff->SetTestInput(sliceRLE);
    diff->UpdateLargestPossibleRegion();
    std::cout << "Number of pixels with difference: " <<
        diff->GetNumberOfPixelsWithDifferences() << std::endl << std::endl;
    if (diff->GetNumberOfPixelsWithDifferences() > 0)
        nFailures++;
}

//test all 4 combinations of bool parameters (lineForward and pixelForward)
void test4bools(shortRLEImage::Pointer rleImage, Seg3DImageType::Pointer itkImage,
    unsigned sliceIndex, unsigned sliceAxis, unsigned lineAxis, unsigned pixelAxis)
{
    testIRISSlicer(rleImage, itkImage, sliceIndex, sliceAxis, lineAxis, pixelAxis, true, true);
    testIRISSlicer(rleImage, itkImage, sliceIndex, sliceAxis, lineAxis, pixelAxis, true, false);
    testIRISSlicer(rleImage, itkImage, sliceIndex, sliceAxis, lineAxis, pixelAxis, false, true);
    testIRISSlicer(rleImage, itkImage, sliceIndex, sliceAxis, lineAxis, pixelAxis, false, false);
}

// Total number of runs in all lines of an RLE image
itk::SizeValueType countRuns(shortRLEImage *image)
{
    itk::SizeValueType n = 0;
    shortRLEImage::RLLine *lines = image->GetBuffer()->GetBufferPointer();
    for (itk::SizeValueType i = 0; i < image->GetBuffer()->GetPixelContainer()->Size(); i++)
        n += lines[i].size();
    return n;
}

// Paint a block of voxels one at a time. With on-the-fly cleanup off, this
// leaves runs of the same value next to each other; turning cleanup on must
// merge them (RLEImage::CleanUp) without changing any voxel.
int testCleanUp(shortRLEImage *source)
{
    shortRLEImage::Pointer copy[2];
    for (int k = 0; k < 2; k++)
    {
        roiType::Pointer roi = roiType::New();
        roi->SetInput(source);
        roi->SetRegionOfInterest(source->GetLargestPossibleRegion());
        roi->Update();
        copy[k] = roi->GetOutput();
        copy[k]->DisconnectPipeline();
    }
    copy[1]->SetOnTheFlyCleanup(false);

    shortRLEImage::RegionType block = source->GetLargestPossibleRegion();
    for (unsigned int d = 0; d < 3; d++)
    {
        block.SetIndex(d, block.GetIndex(d) + block.GetSize(d) / 4);
        block.SetSize(d, std::max<itk::SizeValueType>(1, block.GetSize(d) / 2));
    }
    for (int k = 0; k < 2; k++)
        for (itk::ImageRegionIterator<shortRLEImage> it(copy[k], block); !it.IsAtEnd(); ++it)
            it.Set(7);

    itk::SizeValueType runsMerged = countRuns(copy[0]), runsSplit = countRuns(copy[1]);
    copy[1]->SetOnTheFlyCleanup(true);
    itk::SizeValueType runsCleaned = countRuns(copy[1]);
    std::cout << "CleanUp: runs with on-the-fly merging " << runsMerged << ", without "
              << runsSplit << ", after CleanUp " << runsCleaned << std::endl;

    int failures = 0;
    if (runsSplit <= runsMerged || runsCleaned != runsMerged)
        failures++;

    itk::ImageRegionConstIterator<shortRLEImage> i0(copy[0], copy[0]->GetLargestPossibleRegion());
    itk::ImageRegionConstIterator<shortRLEImage> i1(copy[1], copy[1]->GetLargestPossibleRegion());
    itk::SizeValueType nDiff = 0;
    for (; !i0.IsAtEnd(); ++i0, ++i1)
        if (i0.Get() != i1.Get())
            nDiff++;
    std::cout << "CleanUp: voxels that differ " << nDiff << std::endl;
    if (nDiff > 0)
        failures++;

    return failures;
}

// The pieces of the rows of an RLE image where a test holds (RLERowPieces)
// should be the same as found voxel by voxel in the ITK image. We check the
// pieces of each label, an intersection, and pieces cut to the middle of the
// row
int testRowPieces(shortRLEImage *rle, Seg3DImageType *img)
{
    typedef RLERowPieces::Pieces Pieces;
    auto region = img->GetBufferedRegion();
    itk::IndexValueType x_lo = region.GetIndex(0), nx = region.GetSize(0);

    // The pieces of a row between x0 and x1 where a test holds, voxel by voxel
    auto by_voxel = [&](itk::IndexValueType y, itk::IndexValueType z, std::function<bool(short)> test,
                        itk::IndexValueType x0, itk::IndexValueType x1) {
        Pieces out;
        for (itk::IndexValueType x = x0; x < x1; x++)
        {
            if (!test(img->GetPixel({{ x, y, z }})))
                continue;
            if (!out.empty() && out.back().x1 == x)
                out.back().x1++;
            else
                out.push_back({ x, x + 1 });
        }
        return out;
    };
    auto same = [](const Pieces &a, const Pieces &b) {
        if (a.size() != b.size())
            return false;
        for (size_t i = 0; i < a.size(); i++)
            if (a[i].x0 != b[i].x0 || a[i].x1 != b[i].x1)
                return false;
        return true;
    };

    // The labels in the image
    std::set<short> labels;
    for (itk::ImageRegionConstIterator<Seg3DImageType> it(img, region); !it.IsAtEnd(); ++it)
        labels.insert(it.Get());

    int failures = 0;
    for (itk::IndexValueType z = region.GetIndex(2); z <= region.GetUpperIndex()[2]; z++)
        for (itk::IndexValueType y = region.GetIndex(1); y <= region.GetUpperIndex()[1]; y++)
        {
            for (short l : labels)
            {
                auto is_l = [l](short v) { return v == l; };
                if (!same(RLERowPieces::Find(rle, y, z, is_l), by_voxel(y, z, is_l, x_lo, x_lo + nx)))
                    failures++;
            }

            auto labeled = [](short v) { return v != 0; };
            auto odd = [](short v) { return v % 2 != 0; };
            Pieces both = RLERowPieces::Intersect(RLERowPieces::Find(rle, y, z, labeled),
                                                  RLERowPieces::Find(rle, y, z, odd));
            if (!same(both, by_voxel(y, z, [](short v) { return v != 0 && v % 2 != 0; }, x_lo, x_lo + nx)))
                failures++;
            Pieces first_only = RLERowPieces::Subtract(RLERowPieces::Find(rle, y, z, labeled),
                                                       RLERowPieces::Find(rle, y, z, odd));
            if (!same(first_only, by_voxel(y, z, [](short v) { return v != 0 && v % 2 == 0; }, x_lo, x_lo + nx)))
                failures++;

            itk::IndexValueType c0 = x_lo + nx / 4, c1 = x_lo + 3 * nx / 4;
            if (!same(RLERowPieces::Clip(RLERowPieces::Find(rle, y, z, labeled), c0, c1),
                      by_voxel(y, z, labeled, c0, c1)))
                failures++;
        }

    std::cout << "Row pieces of " << labels.size() << " labels, rows with differences: " << failures << std::endl;

    // Going through the pieces with lists (Find, Intersect, Clip) or with
    // iterators (Iterate, ForEachIntersection), the way the AI brush finds an
    // object's voxels: the voxels of a label that pass another test (here,
    // odd values), in the middle of the rows. Both should find the same
    // voxels; we time them over all the rows, for each label, many times
    itk::IndexValueType c0 = x_lo + nx / 8, c1 = x_lo + 7 * nx / 8;
    auto odd = [](short v) { return v % 2 != 0; };
    size_t n_lists = 0, n_iterators = 0;
    int repeats = 50;
    itk::TimeProbe t_lists, t_iterators;
    t_lists.Start();
    for (int r = 0; r < repeats; r++)
        for (short l : labels)
        {
            auto is_l = [l](short v) { return v == l; };
            for (itk::IndexValueType z = region.GetIndex(2); z <= region.GetUpperIndex()[2]; z++)
                for (itk::IndexValueType y = region.GetIndex(1); y <= region.GetUpperIndex()[1]; y++)
                {
                    Pieces p = RLERowPieces::Find(rle, y, z, is_l);
                    if (p.empty())
                        continue;
                    p = RLERowPieces::Intersect(p, RLERowPieces::Find(rle, y, z, odd));
                    for (const auto &q : RLERowPieces::Clip(p, c0, c1))
                        n_lists += q.x1 - q.x0;
                }
        }
    t_lists.Stop();
    t_iterators.Start();
    for (int r = 0; r < repeats; r++)
        for (short l : labels)
        {
            auto is_l = [l](short v) { return v == l; };
            for (itk::IndexValueType z = region.GetIndex(2); z <= region.GetUpperIndex()[2]; z++)
                for (itk::IndexValueType y = region.GetIndex(1); y <= region.GetUpperIndex()[1]; y++)
                    RLERowPieces::ForEachIntersection(RLERowPieces::Iterate(rle, y, z, is_l),
                                                      RLERowPieces::Iterate(rle, y, z, odd),
                                                      [&](itk::IndexValueType x0, itk::IndexValueType x1) {
                                                          x0 = std::max(x0, c0);
                                                          x1 = std::min(x1, c1);
                                                          if (x0 < x1)
                                                              n_iterators += x1 - x0;
                                                      });
        }
    t_iterators.Stop();
    std::cout << "Row pieces, " << repeats << " passes over all rows for each label: "
              << t_lists.GetTotal() * 1000 << " ms with lists, " << t_iterators.GetTotal() * 1000
              << " ms with iterators (" << n_lists / repeats << " and " << n_iterators / repeats
              << " voxels found per pass)" << std::endl;
    if (n_lists != n_iterators)
        failures++;

    return failures > 0 ? 1 : 0;
}

int main(int argc, char* argv[])
{
    if (argc < 2)
    {
        std::cerr << "Usage: " << argv[0] << " segmentation_image" << std::endl;
        return EXIT_FAILURE;
    }

    itk::TimeProbe tp;
    std::cout << "Loading image: "; tp.Start();
    Seg3DImageType::Pointer inImage = loadImage(argv[1]);
    tp.Stop(); std::cout << tp.GetMean() * 1000 << " ms " << std::endl; tp.Reset();
        
    std::cout << "itk->RLE conversion: "; tp.Start();
    shortRLEImage::Pointer test = shortRLEImage::New();
    typedef itk::RegionOfInterestImageFilter<Seg3DImageType, shortRLEImage> inConverterType;
    inConverterType::Pointer inConv = inConverterType::New();
    inConv->SetInput(inImage);
    inConv->SetRegionOfInterest(inImage->GetLargestPossibleRegion());
    inConv->Update();
    test = inConv->GetOutput();
    tp.Stop(); std::cout << tp.GetMean() * 1000 << " ms " << std::endl; tp.Reset();

    //Test all 6 permutations of axes
    test4bools(test, inImage, inImage->GetBufferedRegion().GetSize(2) / 2, 2, 1, 0);
    test4bools(test, inImage, inImage->GetBufferedRegion().GetSize(2) / 2, 2, 0, 1);
    test4bools(test, inImage, inImage->GetBufferedRegion().GetSize(1) / 2, 1, 2, 0);
    test4bools(test, inImage, inImage->GetBufferedRegion().GetSize(1) / 2, 1, 0, 2);
    test4bools(test, inImage, inImage->GetBufferedRegion().GetSize(0) / 2, 0, 2, 1);
    test4bools(test, inImage, inImage->GetBufferedRegion().GetSize(0) / 2, 0, 1, 2);

    // Convert back from RLE and compare the whole volume
    typedef itk::RegionOfInterestImageFilter<shortRLEImage, Seg3DImageType> outConverterType;
    outConverterType::Pointer outConv = outConverterType::New();
    outConv->SetInput(test);
    outConv->SetRegionOfInterest(test->GetLargestPossibleRegion());
    outConv->Update();

    typedef itk::Testing::ComparisonImageFilter< Seg3DImageType, Seg3DImageType > Diff3DType;
    Diff3DType::Pointer diff3D = Diff3DType::New();
    diff3D->SetValidInput(inImage);
    diff3D->SetTestInput(outConv->GetOutput());
    diff3D->UpdateLargestPossibleRegion();
    std::cout << "RLE->itk round trip, pixels with difference: "
        << diff3D->GetNumberOfPixelsWithDifferences() << std::endl;
    if (diff3D->GetNumberOfPixelsWithDifferences() > 0)
        nFailures++;

    // Merging of adjacent runs
    nFailures += testCleanUp(test);

    // Reading rows a run at a time
    nFailures += testRowPieces(test, inImage);

    std::cout << "All tests finished, " << nFailures << " comparison(s) with differences" << std::endl;
    return nFailures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
