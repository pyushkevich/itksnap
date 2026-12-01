/*=========================================================================

  Program:   ITK-SNAP
  Module:    $RCSfile: SliceWindowCoordinator.cxx,v $
  Language:  C++
  Date:      $Date: 2010/10/12 17:57:11 $
  Version:   $Revision: 1.5 $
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
#include "SliceWindowCoordinator.h"

#include "GlobalState.h"
#include "IRISException.h"
#include "IRISApplication.h"
#include "IRISImageData.h"
#include "GlobalUIModel.h"
#include "DisplayLayoutModel.h"
#include <algorithm>
#include <cmath>
#include <limits>

SliceWindowCoordinator
::SliceWindowCoordinator()
{
  // Set up the zoom model
  m_CommonZoomFactorModel = wrapGetterSetterPairAsProperty(
        this, &Self::GetCommonZoomValueAndRange, &Self::SetCommonZoomValue,
        ZoomLevelUpdateEvent(), ZoomLevelUpdateEvent());

  m_CommonZoomFactorInLogicalPixelsModel = wrapGetterSetterPairAsProperty(
        this, &Self::GetCommonZoomInLogicalPixelsValueAndRange, &Self::SetCommonZoomInLogicalPixelsValue,
        ZoomLevelUpdateEvent(), ZoomLevelUpdateEvent());

  m_LinkedZoomModel = wrapGetterSetterPairAsProperty(
        this, &Self::GetLinkedZoomValue, &Self::SetLinkedZoomValue,
        ZoomLevelUpdateEvent(), ZoomLevelUpdateEvent());

  // Initialize to defaults
  m_SliceModel[0] = m_SliceModel[1] = m_SliceModel[2] = NULL;
  m_LinkedZoom = false;
  m_WindowsRegistered = false;
  m_ParentModel = NULL;
}

SliceWindowCoordinator
::~SliceWindowCoordinator()
{
}

void
SliceWindowCoordinator
::SetParentModel(GlobalUIModel *model)
{
  m_ParentModel = model;

  for(unsigned int i=0;i<3;i++)
    {
    m_SliceModel[i] = m_ParentModel->GetSliceModel(i);
    m_SliceModel[i]->SetManagedZoom(m_LinkedZoom);

    // Listen to updates to the viewport size. These require zoom factors to be
    // recomputed
    Rebroadcast(m_SliceModel[i], GenericSliceModel::ViewportResizeEvent(), ModelUpdateEvent());
    }

  m_WindowsRegistered = true;

  // Listen to image dimension change events
  Rebroadcast(m_ParentModel->GetDriver(), LayerChangeEvent(), ModelUpdateEvent());
  Rebroadcast(m_ParentModel->GetDriver(), WrapperPhysicalExtentsChangeEvent(), ModelUpdateEvent());

  // Listen to changes in the layout of the slice view into cells. When
  // this change occurs, we have to modify the size of the slice views
  DisplayLayoutModel *dlm = m_ParentModel->GetDisplayLayoutModel();
  Rebroadcast(dlm, DisplayLayoutModel::LayerLayoutChangeEvent(), ModelUpdateEvent());
  Rebroadcast(dlm, DisplayLayoutModel::ViewPanelLayoutChangeEvent(), ModelUpdateEvent());
}

void
SliceWindowCoordinator::OnUpdate()
{
  // Update each of the models before proceeding
  for (unsigned int i = 0; i < 3; i++)
    m_SliceModel[i]->Update();

  // Has a new main image been loaded
  if (this->m_EventBucket->HasEvent(MainImageDimensionsChangeEvent()))
  {
    // Reset the view to fit the whole scene (depending on linked zoom)
    if (m_ParentModel->GetDriver()->IsMainImageLoaded())
    {
      this->ResetFitTargets();
      this->ResetViewToFitInAllWindows();
    }
  }

  // Layer transform moved (e.g. registration drag): each slice model already
  // refreshed its own optimal zoom above via Update(); don't force-reset here

  if (this->m_EventBucket->HasEvent(GenericSliceModel::ViewportResizeEvent()) ||
      this->m_EventBucket->HasEvent(DisplayLayoutModel::DisplayLayoutChangeEvent()))
  {
    // If we are maintaining linked zoom, then this class is going to manage the
    // recomputation of optimal zoom in each window and resetting of the zoom.
    if (m_LinkedZoom && AreSliceModelsInitialized())
    {
      // Check if all windows still show their fit, in which case we will
      // reapply the optimal zoom to all windows (make them all fit)
      bool rezoom = true;
      for (unsigned int i = 0; i < 3; i++)
        if (!m_SliceModel[i]->GetViewIsFit())
          rezoom = false;

      // Recompute the optimal zoom in each of the views
      for (unsigned int i = 0; i < 3; i++)
        m_SliceModel[i]->ComputeOptimalZoom();

      // Optionally, reset the view
      if (rezoom)
        this->ResetViewToFitInAllWindows();
    }

    // Update each of the slice models. This will cause them to recompute their
    // optimal zoom.
  }
}

double
SliceWindowCoordinator
::ComputeSmallestOptimalZoomLevel(ZoomFitTarget target)
{
  assert(m_WindowsRegistered);

  // How this is computed depends on whether all four views are visible or not
  DisplayLayoutModel *dlm = m_ParentModel->GetDisplayLayoutModel();

  // Figure out what is the optimal zoom in each window
  bool foundVisible = false;
  double minoptzoom = 0;
  for(int i = 0; i < 3; i++)
    {
    if(dlm->GetViewPanelVisibilityModel(i)->GetValue())
      {
      ZoomFitTarget t = (target == FIT_TARGET_COUNT) ? m_SliceModel[i]->GetFitTarget() : target;
      double optzoom = m_SliceModel[i]->GetOptimalView(t).zoom;
      if(!foundVisible || minoptzoom > optzoom)
        {
        minoptzoom = optzoom;
        foundVisible = true;
        }
      }
    }

  // If nothing is visible, use the optimal zoom from the first window
  return minoptzoom;
}

void
SliceWindowCoordinator
::ResetViewToFitInAllWindows()
{
  // Only if initialized
  assert(m_WindowsRegistered);

  // Reset the view in all windows (center slices)
  for(unsigned int i=0;i<3;i++)
    {
    m_SliceModel[i]->ResetViewToFit();
    }

  // If linked zoom, use the smallest optimal zoom level
  if(m_LinkedZoom)
    {
    double optzoom = ComputeSmallestOptimalZoomLevel(FIT_TARGET_COUNT);
    if(optzoom > 0.0)
      SetZoomLevelAllWindows(optzoom);

    // The common zoom is part of the fit in each window
    for(unsigned int i = 0; i < 3; i++)
      m_SliceModel[i]->MarkViewAsFit();
    }
}

void
SliceWindowCoordinator
::CycleViewToFitInAllWindows()
{
  // Only if initialized
  assert(m_WindowsRegistered);
  DisplayLayoutModel *dlm = m_ParentModel->GetDisplayLayoutModel();

  // Advance to the next target only if all visible windows still show the
  // last fit (they have not been zoomed or panned since)
  bool at_fit = true;
  for (unsigned int i = 0; i < 3; i++)
  {
    if (!dlm->GetViewPanelVisibilityModel(i)->GetValue())
      continue;
    auto *sm = m_SliceModel[i];
    if (sm->GetFitTarget() != m_AllViewsFitTarget || !sm->GetViewIsFit())
      at_fit = false;
  }

  // The next target is the next one that looks different from the current
  // one in at least one visible window
  ZoomFitTarget target = m_AllViewsFitTarget;
  if (at_fit)
  {
    for (int k = 1; k < FIT_TARGET_COUNT; k++)
    {
      ZoomFitTarget t = (ZoomFitTarget)((m_AllViewsFitTarget + k) % FIT_TARGET_COUNT);
      bool differs = false;
      for (unsigned int i = 0; i < 3; i++)
      {
        auto *sm = m_SliceModel[i];
        if (dlm->GetViewPanelVisibilityModel(i)->GetValue() &&
            !sm->GetOptimalView(t).SameInPlane(sm->GetOptimalView(m_AllViewsFitTarget)))
          differs = true;
      }
      if (differs)
      {
        target = t;
        break;
      }
    }
  }

  // Apply the target in all windows
  m_AllViewsFitTarget = target;
  for (unsigned int i = 0; i < 3; i++)
    m_SliceModel[i]->ResetViewToFit(target);

  // If linked zoom, use the smallest optimal zoom level
  if (m_LinkedZoom)
  {
    double optzoom = ComputeSmallestOptimalZoomLevel(target);
    if (optzoom > 0.0)
      SetZoomLevelAllWindows(optzoom);

    // The common zoom is part of the fit in each window
    for (unsigned int i = 0; i < 3; i++)
      m_SliceModel[i]->MarkViewAsFit();
  }
}

void
SliceWindowCoordinator
::ResetFitTargets()
{
  m_AllViewsFitTarget = FIT_SCENE;
  for (unsigned int i = 0; i < 3; i++)
    m_SliceModel[i]->SetFitTarget(FIT_SCENE);
}

void SliceWindowCoordinator
::SetZoomPercentageInAllWindows(double x)
{
  // x screen pixels = smallest voxel dimension
  // zf = x / (smallest voxel dimension)
  SetZoomLevelAllWindows(x / m_SliceModel[0]->GetReferenceSpaceSpacing().min_value());
}

void SliceWindowCoordinator::SetZoomPercentageInLogicalPixelsInAllWindows(double x)
{
  // x screen pixels = smallest voxel dimension
  // zf = x / (smallest voxel dimension)
  SetZoomLevelInLogicalPixelsAllWindows(x / m_SliceModel[0]->GetReferenceSpaceSpacing().min_value());
}

void 
SliceWindowCoordinator
::SetZoomFactorAllWindows(double factor)
{
  // Only if initialized
  assert(m_WindowsRegistered);

  // If linked zoom, use the smallest optimal zoom level
  if(m_LinkedZoom)
    {
    SetZoomLevelAllWindows(ComputeSmallestOptimalZoomLevel() * factor);
    }
  else
    {
    for(unsigned int i=0;i<3;i++)
      {
      m_SliceModel[i]->SetViewZoom(
            m_SliceModel[i]->GetOptimalView(FIT_SCENE).zoom * factor);
      }
    }
}

void
SliceWindowCoordinator
::SetZoomLevelAllWindows(double level)
{
  // Now scale the zoom in each window
  for(unsigned int i=0;i<3;i++)
    {
    m_SliceModel[i]->SetViewZoom(level);
    }

  // Invoke event
  if(m_LinkedZoom)
    {
    InvokeEvent(ZoomLevelUpdateEvent());
    }
}

void
SliceWindowCoordinator
::SetZoomLevelInLogicalPixelsAllWindows(double level)
{
  // Now scale the zoom in each window
  for(unsigned int i=0;i<3;i++)
    {
    m_SliceModel[i]->SetViewZoomInLogicalPixels(level);
    }

  // Invoke event
  if(m_LinkedZoom)
    {
    InvokeEvent(ZoomLevelUpdateEvent());
    }
}



void
SliceWindowCoordinator
::ResetViewToFitInOneWindow(unsigned int window)
{
  // Only if initialized
  assert(m_WindowsRegistered);

  // Fit the next target in this window
  this->ResetViewToFitInOneWindow(window, m_SliceModel[window]->GetNextFitTarget());
}

void
SliceWindowCoordinator
::ResetViewToFitInOneWindow(unsigned int window, ZoomFitTarget target)
{
  // Only if initialized
  assert(m_WindowsRegistered);

  // Fit the target in this window
  GenericSliceModel *sm = m_SliceModel[window];
  sm->ResetViewToFit(target);

  // Reset zoom to fit in the current window
  if(m_LinkedZoom)
    {
    SetZoomLevelAllWindows(sm->GetOptimalView(target).zoom);
    }
}

double SliceWindowCoordinator::GetNextZoomLevel(double zoom, bool zoom_in)
{
  static const double steps[] = { 1, 1.25, 1.5, 2, 2.5, 3, 4, 5, 6, 8 };
  const int n = sizeof(steps) / sizeof(double);

  // A zoom that is (almost) on one of the levels goes to the next one, so we
  // allow for a little round-off
  const double tol = 1e-3;

  // The next level is in this decade or the one above (or below)
  int decade = (int) std::floor(std::log10(zoom));
  if(zoom_in)
    {
    for(int d = decade; d <= decade + 1; d++)
      for(int k = 0; k < n; k++)
        if(steps[k] * std::pow(10.0, d) > zoom * (1 + tol))
          return steps[k] * std::pow(10.0, d);
    }
  else
    {
    for(int d = decade; d >= decade - 1; d--)
      for(int k = n - 1; k >= 0; k--)
        if(steps[k] * std::pow(10.0, d) < zoom * (1 - tol))
          return steps[k] * std::pow(10.0, d);
    }
  return zoom;
}

void
SliceWindowCoordinator
::ZoomInOrOutInAllWindows(bool zoom_in)
{
  // Only if initialized
  assert(m_WindowsRegistered);

  // Each window goes to the next level from its own zoom. With linked zoom
  // the windows all have the same zoom, so they end up at the same level
  for(unsigned int i = 0; i < 3; i++)
    {
    GenericSliceModel *sm = m_SliceModel[i];
    double zoom = GetNextZoomLevel(sm->GetViewZoomInLogicalPixels(), zoom_in);

    // Keep the zoom within the allowed range
    double min_zoom, max_zoom;
    GetZoomRangeInLogicalPixels(i, min_zoom, max_zoom);
    zoom = std::max(min_zoom, std::min(max_zoom, zoom));

    sm->SetViewZoomInLogicalPixelsKeepingCursor(zoom);
    }

  if(m_LinkedZoom)
    InvokeEvent(ZoomLevelUpdateEvent());
}

void SliceWindowCoordinator::CenterViewOnCursorInAllWindows()
{
  for(int i = 0; i < 3; i++)
    m_SliceModel[i]->CenterViewOnCursor();
}

void
SliceWindowCoordinator
::OnZoomUpdateInWindow(unsigned int irisNotUsed(window), double zoom)
{
  // Only if initialized
  assert(m_WindowsRegistered);
  
  if(m_LinkedZoom)
    {
    SetZoomLevelAllWindows(zoom);
    }
}

void
SliceWindowCoordinator
::OnWindowResize()
{
  if(m_LinkedZoom)
    {
    SetCommonZoomToSmallestWindowZoom();
    }
}

void
SliceWindowCoordinator
::SetCommonZoomToSmallestWindowZoom()
{
  // Compute the minimum zoom
  double minZoom = 0;
  for(unsigned int i=0; i<3; i++)
    {
    if(i == 0 || minZoom > m_SliceModel[i]->GetViewZoom())
      minZoom = m_SliceModel[i]->GetViewZoom();
    }

  // If all windows were fit, they still are after taking the smallest of
  // their fit zooms (that is what fitting with linked zoom does)
  bool all_fit = true;
  for(unsigned int i=0; i<3; i++)
    if(!m_SliceModel[i]->GetViewIsFit())
      all_fit = false;

  // Assign the minimum zoom
  SetZoomLevelAllWindows(minZoom);

  if(all_fit)
    for(unsigned int i=0; i<3; i++)
      m_SliceModel[i]->MarkViewAsFit();
}


double SliceWindowCoordinator::GetCommonZoomLevel()
{
  if(m_LinkedZoom && m_WindowsRegistered)
    return m_SliceModel[0]->GetViewZoom();
  else return std::numeric_limits<double>::quiet_NaN();
}

double SliceWindowCoordinator::GetCommonZoomLevelInLogicalPixels()
{
  if(m_LinkedZoom && m_WindowsRegistered)
    return m_SliceModel[0]->GetViewZoomInLogicalPixels();
  else return std::numeric_limits<double>::quiet_NaN();
}

double SliceWindowCoordinator::GetCommonOptimalFitZoomLevel()
{
  assert(m_LinkedZoom && m_WindowsRegistered);
  return m_SliceModel[0]->GetOptimalView(FIT_SCENE).zoom;
}

void
SliceWindowCoordinator
::GetZoomRange(unsigned int window, double &minZoom, double &maxZoom)
{
  assert(m_WindowsRegistered);

  maxZoom = 0.0;
  minZoom = 0.0;

  for(unsigned int i=0;i<3;i++)
    {
    if(m_LinkedZoom || window == i)
      {
      double w = (double) m_SliceModel[i]->GetSize()[0];
      double h = (double) m_SliceModel[i]->GetSize()[1];

      // Maximum zoom is constrained by the requirement that at least four
      // pixels are visible in at least one dimensions
      double zMax1 = 0.25 * w / m_SliceModel[i]->GetReferenceSpaceSpacing()[0];
      double zMax2 = 0.25 * h / m_SliceModel[i]->GetReferenceSpaceSpacing()[1];
      double zMax = zMax1 > zMax2 ? zMax1 : zMax2;
      maxZoom = (maxZoom == 0.0 || maxZoom < zMax) ? zMax : maxZoom;

      // Minimum zoom is just 0.25 of the optimal zoom
      double zMin = 0.25 * m_SliceModel[i]->GetOptimalView(FIT_SCENE).zoom;
      minZoom = (minZoom == 0.0 || minZoom > zMin) ? zMin : minZoom;
      }
    }
}

void
SliceWindowCoordinator
::GetZoomRangeInLogicalPixels(unsigned int window, double &minZoom, double &maxZoom)
{
  assert(m_WindowsRegistered);

  maxZoom = 0.0;
  minZoom = 0.0;

  for(unsigned int i=0;i<3;i++)
    {
    if(m_LinkedZoom || window == i)
      {
      double w = (double) m_SliceModel[i]->GetSizeInLogicalPixels()[0];
      double h = (double) m_SliceModel[i]->GetSizeInLogicalPixels()[1];

      // Maximum zoom is constrained by the requirement that at least four
      // pixels are visible in at least one dimensions
      double zMax1 = 0.25 * w / m_SliceModel[i]->GetReferenceSpaceSpacing()[0];
      double zMax2 = 0.25 * h / m_SliceModel[i]->GetReferenceSpaceSpacing()[1];
      double zMax = zMax1 > zMax2 ? zMax1 : zMax2;
      maxZoom = (maxZoom == 0.0 || maxZoom < zMax) ? zMax : maxZoom;

      // Minimum zoom is just 0.25 of the optimal zoom
      double zMin = 0.25 * m_SliceModel[i]->GetOptimalView(FIT_SCENE).zoom;
      minZoom = (minZoom == 0.0 || minZoom > zMin) ? zMin : minZoom;
      }
    }
}


double SliceWindowCoordinator::ClampZoom(unsigned int window, double zoom)
{
  assert(m_WindowsRegistered);

  double minZoom, maxZoom;
  GetZoomRange(window, minZoom, maxZoom);

  // Apply the clamp
  if(zoom < minZoom)
    return minZoom;
  if(zoom > maxZoom)
    return maxZoom;
  return zoom;
}


/**
  Compute a round step size so that there are approximately
  n_steps steps between a and b
  */
double round_step_size(double a, double b, double nsteps)
{
  double delta = fabs(b-a);
  double k = pow(10, floor(log((delta) / nsteps) / log(10.0)));
  double s = floor(0.5 + delta / (nsteps * k)) * k;
  return s;
}

bool SliceWindowCoordinator::GetCommonZoomValueAndRange(
    double &zoom, NumericValueRange<double> *range)
{
  // Linked zoom required
  if(!GetLinkedZoom() || !m_ParentModel->GetDriver()->IsMainImageLoaded())
    return false;

  // Get the zoom
  zoom = GetCommonZoomLevel();

  // Get the range
  if(range)
    {
    double fmin, fmax;
    GetZoomRange(0, fmin, fmax);

    range->Minimum = fmin;
    range->Maximum = fmax;

    // Compute a reasonable step value. This is tricky, because zoom is not
    // really a linear variable, at high zoom levels, you want steps to be
    // larger than at small zoom levels. So how about a step that's just on
    // the order of one hundredth of the current level?
    range->StepSize = CalculatePowerOfTenStepSize(0, zoom, 10);
    }

  return true;
}

void SliceWindowCoordinator::SetCommonZoomValue(double zoom)
{
  this->SetZoomLevelAllWindows(zoom);
}

bool SliceWindowCoordinator
::GetCommonZoomInLogicalPixelsValueAndRange(double &zoom, NumericValueRange<double> *range)
{
  // Linked zoom required
  if(!GetLinkedZoom() || !m_ParentModel->GetDriver()->IsMainImageLoaded())
    return false;

  // Get the zoom
  zoom = GetCommonZoomLevelInLogicalPixels();

  // Get the range
  if(range)
    {
    double fmin, fmax;
    GetZoomRangeInLogicalPixels(0, fmin, fmax);

    range->Minimum = fmin;
    range->Maximum = fmax;

    // Compute a reasonable step value. This is tricky, because zoom is not
    // really a linear variable, at high zoom levels, you want steps to be
    // larger than at small zoom levels. So how about a step that's just on
    // the order of one hundredth of the current level?
    range->StepSize = CalculatePowerOfTenStepSize(0, zoom, 10);
    }

  return true;
}

void SliceWindowCoordinator::SetCommonZoomInLogicalPixelsValue(double zoom)
{
  this->SetZoomLevelInLogicalPixelsAllWindows(zoom);
}

bool SliceWindowCoordinator::GetLinkedZoomValue(bool &out_value)
{
  out_value = m_LinkedZoom;
  return true;
}

void SliceWindowCoordinator::SetLinkedZoomValue(bool value)
{
  if(m_LinkedZoom != value)
    {
    m_LinkedZoom = value;

    if(m_WindowsRegistered)
      {
      // Tell the windows whether they are managed or not
      for(unsigned int i=0;i<3;i++)
        m_SliceModel[i]->SetManagedZoom(m_LinkedZoom);

      // Set the common zoom if an image is loaded
      if(m_LinkedZoom && m_ParentModel->GetDriver()->IsMainImageLoaded())
        SetCommonZoomToSmallestWindowZoom();
      }

    // Fire the appropriate event
    InvokeEvent(LinkedZoomUpdateEvent());
    }
}

bool SliceWindowCoordinator::AreSliceModelsInitialized()
{
  if(!m_WindowsRegistered)
    return false;

  for(unsigned int i=0;i<3;i++)
    if(!m_SliceModel[i]->IsSliceInitialized())
      return false;

  return true;
}


