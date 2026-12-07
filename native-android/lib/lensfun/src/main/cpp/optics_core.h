/* GPL-3.0-only. Orientation, bounded sampling and matching over original Lensfun. */
#pragma once
#include <lensfun.h>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>
namespace sfoptics {
std::string camera_key(const lfCamera&);
std::string lens_key(const lfLens&);
std::string quote(const std::string&);
struct Database {
 lfDatabase data;
 mutable std::mutex searchMutex;
 explicit Database(const std::string& directory);
 const lfCamera* camera(const std::string&) const;
 const lfLens* lens(const std::string&) const;
 std::string cameras() const;
 std::string lenses(const std::string& cameraId) const;
 std::string resolve(const std::string& make,const std::string& model,const std::string& lensMake,const std::string& lensModel,const std::string& cameraId,const std::string& lensId) const;
};
// EXIF canonical sensor coordinates -> coordinates of the decoded, oriented image.
std::pair<double,double> orient(double x,double y,int width,int height,int orientation);
struct Plan {
 std::shared_ptr<Database> database;
 std::unique_ptr<lfModifier> modifier;
 int width=0,height=0,canonicalWidth=0,canonicalHeight=0,orientation=1,enabled=0;
 Plan(std::shared_ptr<Database>,const std::string& cameraId,const std::string& lensId,double focal,double aperture,double distance,int width,int height,int orientation,bool distortion,bool vignetting,bool autoCrop);
 void color_rows(float* image,int first,int count) const;
 void geometry_rows(const float* source,float* destination,int first,int count) const;
};
std::shared_ptr<Database> database(const std::string& path);
}
