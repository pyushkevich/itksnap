#include "VoxelChangeReportModel.h"
#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GenericImageData.h"

VoxelChangeReportModel::~VoxelChangeReportModel()
{
  this->ResetReportCache();
}

void VoxelChangeReportModel::SetParentModel(GlobalUIModel *parent)
{
  this->m_Parent = parent;
}

void VoxelChangeReportModel::setStartingPoint()
{
  this->PopulateReportCache(true);
}

VoxelChangeReportModel::VoxelChangeReportType&
VoxelChangeReportModel::getReport()
{
  this->PopulateReportCache(false);
  // this->PrintInfo();
  return this->m_ReportCache;
}

void VoxelChangeReportModel::PopulateReportCache(bool isStartingRun)
{
  // Clear old report data
  if (isStartingRun)
    this->ResetReportCache();

  // Iterate through frames to count label voxels
  LabelImageWrapper *liw = m_Parent->GetDriver()->GetSelectedSegmentationLayer();
  unsigned int dimT = liw->GetNumberOfTimePoints();
  SegmentationStatistics voxelCounter;

  typedef SegmentationStatistics::LabelVoxelCount CountResultType;
  CountResultType res;

  for (unsigned int i = 0; i < dimT; ++i)
    {
      res.clear();

      // Change current frame to target frame
      liw->SetTimePointIndex(i);

      // Count voxels
      voxelCounter.GetVoxelCount(res, m_Parent->GetDriver());

      // Get single voxel volume
      const double *spacing = liw->GetImageBase()->GetSpacing().GetDataPointer();
      const double volVoxel = spacing[0] * spacing[1] * spacing[2];

      LabelVoxelChangeType &lvc = m_ReportCache[i];
      if (isStartingRun)
        {
          // Remember the voxel count of each label before the change
          for (auto cit = res.cbegin(); cit != res.cend(); ++cit)
            {
              VoxelChange *ch = new VoxelChange();
              ch->cnt_before = cit->second;
              ch->vol_before_mm3 = ch->cnt_before * volVoxel;
              lvc[cit->first] = ch;
            }
        }
      else
        {
          // A label that was not there before starts from zero
          for (auto cit = res.cbegin(); cit != res.cend(); ++cit)
            if (!lvc.count(cit->first))
              lvc[cit->first] = new VoxelChange();

          // Update every label, including the ones that are gone now
          for (auto &lit : lvc)
            {
              VoxelChange *ech = lit.second;
              auto rit = res.find(lit.first);
              ech->cnt_after = (rit != res.end()) ? rit->second : 0;
              ech->vol_after_mm3 = ech->cnt_after * volVoxel;
              ech->vol_change_mm3 = ech->vol_after_mm3 - ech->vol_before_mm3;
              ech->cnt_change = (long long) ech->cnt_after - (long long) ech->cnt_before;

              // A percentage; there is none for a label that was not there before
              ech->vol_change_pct = ech->cnt_before > 0
                                      ? 100.0 * ech->vol_change_mm3 / ech->vol_before_mm3
                                      : 0.0;
            }
        }
    }

  // Restore the time point to where the cursor is pointing
  liw->SetTimePointIndex(m_Parent->GetDriver()->GetCursorTimePoint());
  liw->Modified();
}



void VoxelChangeReportModel::ResetReportCache()
{
  for (auto fit = m_ReportCache.begin(); fit != m_ReportCache.end(); ++fit)
    {
      // For each frame, delete VoxelChange struct for each label
      for (auto lit = fit->second.begin(); lit != fit->second.end(); ++lit)
        {
          delete lit->second;
        }
      // Then clear the map
      fit->second.clear();
    }
  // Clear the report cache
  m_ReportCache.clear();
}

SmartPtr<ColorLabelTable>
VoxelChangeReportModel::GetColorLabelTable()
{
  return m_Parent->GetDriver()->GetColorLabelTable();
}

/*
VoxelChangeReportModel::VoxelChangeReportType&
VoxelChangeReportModel::getReport()
{
  // Get current voxel counts

  // Calculate delta
}
*/

void VoxelChangeReportModel::PrintInfo() const
{
  std::cout << "Voxel Change Report ======================" << std::endl;
  for (auto fit = m_ReportCache.cbegin(); fit != m_ReportCache.cend(); ++fit)
    {
      std::cout << "Frame: " << fit->first << "--------" << std::endl;
      for (auto lit = fit->second.cbegin(); lit != fit->second.cend(); ++lit)
        {
          std::cout << "<Label "<< lit->first << "> ";
          lit->second->PrintInfo();
        }
    }
}
