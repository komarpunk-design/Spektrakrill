/* GPL-3.0-only. NegPy 95003af: print_lut.py, papers.py, logic.py,
 * negpy_core/src/{print_curve,meter,stats}.rs. See docs/NEGPY_SCANNERS.md. */
#pragma once
#include "profiles/profile.h"
#include "model/gamut_compression.h"
#include "spektra.h"
#include <array>
#include <string>
#include <limits>
namespace spk::negpy {
using RGB=std::array<double,3>;
struct Model {const float* table;double e_max,d_max,shoulder,toe,midtone,width,v_star,slope,black,range;};
bool is_mode(const std::string&);
const Model& model(const std::string&);
RGB tetra(const Model&,RGB density);
RGB render_normalized(const Model&,const float input[3],double anchor=.46,double contrast=1);
double meter_anchor(const float* normalized,int width,int height);
void normalize_density(const Profile&,const Profile*,const float* density,int count,float* normalized);
extern thread_local double frame_anchor;
struct FrameAnchor {double old;explicit FrameAnchor(double v):old(frame_anchor){frame_anchor=v;}~FrameAnchor(){frame_anchor=old;}};
struct Options {
 bool automatic=true,encoded=true;double anchor=std::numeric_limits<double>::quiet_NaN(),exposure=0;
 RGB keys{};double contrast=1,black=0,white=1,blur=0,usm_sigma=0,usm_amount=0;
 spk_color_space color_space=SPK_CS_SRGB;OutputGamutCompress gamut=OutputGamutCompress::kLegacyClip;
 double knee=0,limit=1,power=6;
};
double scan(const Profile&,const Profile*,const std::string&,const float*,int,int,float*,const Options&);
}
