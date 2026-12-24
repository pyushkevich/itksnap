/*=========================================================================

  Program:   ITK-SNAP
  Module:    $RCSfile: VTKMeshPipeline.h,v $
  Language:  C++
  Date:      $Date: 2009/01/23 20:09:38 $
  Version:   $Revision: 1.4 $
  Copyright (c) 2007 Paul A. Yushkevich
  
  This file is part of ITK-SNAP 

  ITK-SNAP is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.
 
  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.

  -----

  Copyright (c) 2003 Insight Software Consortium. All rights reserved.
  See ITKCopyright.txt or http://www.itk.org/HTML/Copyright.htm for details.

  This software is distributed WITHOUT ANY WARRANTY; without even
  the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR
  PURPOSE.  See the above copyright notices for more information. 

=========================================================================*/
#ifndef __VTKMeshPipeline_h_
#define __VTKMeshPipeline_h_

#include "SNAPCommon.h"
#include "AllPurposeProgressAccumulator.h"

// ITK includes (this file is not widely included in SNAP, so it's OK
// to include a bunch of headers here).
#include <itkImage.h>
#include <itkVTKImageExport.h>

// VTK includes
#include <vtkCellArray.h>
#include <vtkImageData.h>
#include <vtkImageImport.h>
#include <vtkImageGaussianSmooth.h>
#include <vtkImageThreshold.h>
#include <vtkImageToStructuredPoints.h>
#include <vtkPointData.h>
#include <vtkPolyData.h>
#include <vtkSmoothPolyDataFilter.h>
#include <vtkCallbackCommand.h>
#include <vtkFlyingEdges3D.h>
#include <vtkDecimatePro.h>
#include <vtkTransformPolyDataFilter.h>
#include <vtkTransform.h>
#include <vtkPolyDataNormals.h>
class vtkFlipPolyFaces;

#include <mutex>

#ifndef vtkFloatingPointType
# define vtkFloatingPointType vtkFloatingPointType
typedef float vtkFloatingPointType;
#endif

class MeshOptions;
class VTKProgressAccumulator;

/**
 * \class VTKMeshPipeline
 * \brief A small pipeline used to convert an ITK image with a level set into
 * a VTK contour, with optional blurring
 */
class VTKMeshPipeline 
{
public:
  /** Input image type */
  typedef itk::Image<float,3> ImageType;
  typedef itk::SmartPointer<ImageType> ImagePointer;
  typedef itk::SmartPointer<const ImageType> ImageConstPointer;

  /**
   * 16-bit input image type, used for the mask of a label. It takes half the
   * memory of a float image. vtkImageGaussianSmooth writes its output in the
   * type of its input, so the values of such an image should be large
   * (thousands, not -1 and 1) for the smoothed image to be precise.
   */
  typedef itk::Image<short,3> ShortImageType;
  typedef itk::SmartPointer<const ShortImageType> ShortImageConstPointer;

  /** Set the input image, of which the mesh is the zero level set */
  void SetImage(const ImageType *input);
  void SetImage(const ShortImageType *input);

  /** Set the mesh options for this filter */
  void SetMeshOptions(MeshOptions *options);

  /** Compute a mesh for a particular color label */
  void ComputeMesh(vtkPolyData *outData, long mesh_id, std::mutex *mutex = nullptr);

  /** Get the progress accumulator */
  AllPurposeProgressAccumulator *GetProgressAccumulator()
    { return m_Progress; }

  /** Constructor, which builds the pipeline */
  VTKMeshPipeline();

  /** Deallocate the pipeline filters */
  ~VTKMeshPipeline();

protected:
  // VTK-ITK Connection typedefs
  typedef itk::VTKImageExport<ImageType> VTKExportType;
  typedef itk::SmartPointer<VTKExportType> VTKExportPointer;
  typedef itk::VTKImageExport<ShortImageType> VTKShortExportType;
  typedef itk::SmartPointer<VTKShortExportType> VTKShortExportPointer;

  // Current set of mesh options
  SmartPtr<MeshOptions> m_MeshOptions;

  // The input image, which is of one of the two types
  ImageConstPointer m_InputImage;
  ShortImageConstPointer m_ShortInputImage;

  // The VTK exporters for the data, one for each type of input image
  VTKExportPointer m_VTKExporter;
  VTKShortExportPointer m_VTKShortExporter;

  // Set the transform from the VTK image to the physical space of the input
  void SetImageGeometry(const itk::ImageBase<3> *image);

  // The VTK importer for the data
  vtkSmartPointer<vtkImageImport> m_VTKImporter;

  // Normal orientation fixing filter
  vtkSmartPointer<vtkFlipPolyFaces> m_FlipPolyFaces;

  // VTK Gaussian (because we care about the speed and not so much about precision)
  vtkSmartPointer<vtkImageGaussianSmooth> m_VTKGaussianFilter;

  // The polygon smoothing filter
  vtkSmartPointer<vtkSmoothPolyDataFilter> m_PolygonSmoothingFilter;

  // Contour filter. Flying edges gives the same triangles as marching cubes,
  // several times faster, and uses threads when VTK's SMP backend has them
  vtkSmartPointer<vtkFlyingEdges3D> m_ContourFilter;

  // Transform filter used to map to RAS space
  vtkSmartPointer<vtkTransformPolyDataFilter> m_TransformFilter;

  // The transform used
  vtkSmartPointer<vtkTransform> m_Transform;

  // The triangle decimation driver
  vtkSmartPointer<vtkDecimatePro> m_DecimateFilter;

  // Progress event monitor
  AllPurposeProgressAccumulator::Pointer m_Progress;

  // Current pipeline - list of chained filters in order
  std::list<vtkAlgorithm *> m_Pipeline;
};

#endif // __VTKMeshPipeline_h_
